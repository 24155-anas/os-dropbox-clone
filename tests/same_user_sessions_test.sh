#!/bin/bash
# Task 5 test: every reply must reach the session that asked for it.
#
# 5 sessions of the SAME user run at the same time. Each session uploads
# its own files (random content) and downloads them again. Every session
# must get back exactly its own bytes. If a result went to the wrong
# session, a downloaded file would not match what that session uploaded.
#
# Run from the project folder, after make:
#     ./tests/same_user_sessions_test.sh
#
# The server runs in a temporary folder, so the real storage/ is not touched.

PROJECT=$(pwd)
PORT=9500
SESSIONS=5
ROUNDS=10          # files uploaded and downloaded by each session

if [ ! -x "$PROJECT/server" ] || [ ! -x "$PROJECT/fsclient" ]; then
    echo "run make first"
    exit 1
fi

WORK=$(mktemp -d)
cd "$WORK"

# start the server
"$PROJECT/server" -p $PORT -c 8 -w 3 > server.log 2>&1 &
SERVER_PID=$!
sleep 0.5

# create the user once
printf 'SIGNUP alice pw1\nQUIT\n' | "$PROJECT/fsclient" localhost $PORT > /dev/null

# prepare one folder per session with its own files and command list
for i in $(seq 1 $SESSIONS); do
    mkdir -p s$i/orig
    echo "LOGIN alice pw1" > s$i/commands.txt

    for j in $(seq 1 $ROUNDS); do
        name="s${i}_file$j.bin"
        size=$((RANDOM % 50000 + 1000))
        head -c $size /dev/urandom > s$i/$name
        cp s$i/$name s$i/orig/$name          # keep the original to compare later

        echo "UPLOAD $name" >> s$i/commands.txt
        echo "DOWNLOAD $name" >> s$i/commands.txt
    done
    echo "QUIT" >> s$i/commands.txt
done

# run all sessions at the same time
echo "running $SESSIONS sessions of user alice at once, $ROUNDS files each"
pids=""
for i in $(seq 1 $SESSIONS); do
    (cd s$i && "$PROJECT/fsclient" localhost $PORT < commands.txt > output.txt 2>&1) &
    pids="$pids $!"
done
wait $pids

# check the results
failures=0

for i in $(seq 1 $SESSIONS); do
    uploaded=$(grep -c "^OK uploaded$" s$i/output.txt)
    if [ "$uploaded" -ne $ROUNDS ]; then
        echo "  FAIL: session $i: $uploaded of $ROUNDS uploads succeeded"
        failures=$((failures + 1))
    fi

    # the downloaded file replaced the local one; it must equal the original
    for j in $(seq 1 $ROUNDS); do
        name="s${i}_file$j.bin"
        if ! cmp -s s$i/orig/$name s$i/$name; then
            echo "  FAIL: session $i got wrong bytes for $name"
            failures=$((failures + 1))
        fi
    done
done

# all files of all sessions must be there, and LIST must agree with the disk
printf 'LOGIN alice pw1\nLIST\nQUIT\n' | "$PROJECT/fsclient" localhost $PORT > list.txt
listed=$(grep -c "^s[0-9]*_file" list.txt)
on_disk=$(ls storage/alice | wc -l)
expected=$((SESSIONS * ROUNDS))
if [ "$listed" -ne $expected ] || [ "$on_disk" -ne $expected ]; then
    echo "  FAIL: expected $expected files, LIST shows $listed, disk has $on_disk"
    failures=$((failures + 1))
fi

# stop the server and clean up
kill $SERVER_PID
wait $SERVER_PID 2>/dev/null
cd "$PROJECT"
rm -rf "$WORK"

if [ $failures -eq 0 ]; then
    echo "ALL TESTS PASSED"
    exit 0
fi
echo "$failures TESTS FAILED"
exit 1
