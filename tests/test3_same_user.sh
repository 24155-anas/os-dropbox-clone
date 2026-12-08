#!/bin/bash
# Test 3: 5 sessions of ONE user hammer the same 3 file names with uploads,
# downloads and deletes. At the end LIST, the disk and the quota must agree.

source "$(dirname "$0")/common.sh"
echo "== test 3: 5 sessions of one user on the same 3 file names"
start_server 9703

SESSIONS=5
OPS=40                  # commands per session
QUOTA=1048576           # USER_QUOTA in common.h
MAX_FILE=262144         # MAX_FILE_SIZE in common.h
names=(a.bin b.bin c.bin)

client 'SIGNUP bob pw\nQUIT\n' > /dev/null

# each session: its own folder, its own copies of a.bin b.bin c.bin,
# and a random list of commands on those names
for i in $(seq 1 $SESSIONS); do
    mkdir s$i
    for name in "${names[@]}"; do
        head -c $((RANDOM % 50000 + 1000)) /dev/urandom > s$i/$name
    done

    echo "LOGIN bob pw" > s$i/commands.txt
    for j in $(seq 1 $OPS); do
        name=${names[$((RANDOM % 3))]}
        case $((RANDOM % 3)) in
            0) echo "UPLOAD $name" >> s$i/commands.txt ;;
            1) echo "DOWNLOAD $name" >> s$i/commands.txt ;;
            2) echo "DELETE $name" >> s$i/commands.txt ;;
        esac
    done
    echo "QUIT" >> s$i/commands.txt
done

# run all sessions at the same time
pids=""
for i in $(seq 1 $SESSIONS); do
    (cd s$i && "$CLIENT" localhost $PORT < commands.txt > out.txt 2>&1) &
    pids="$pids $!"
done
wait $pids

cat s*/out.txt > all.txt
echo "  replies of all sessions:"
echo "    OK uploaded:  $(grep -cx 'OK uploaded' all.txt)"
echo "    OK <size>:    $(grep -cx 'OK [0-9]*' all.txt)  (downloads)"
echo "    OK deleted:   $(grep -cx 'OK deleted' all.txt)"
echo "    ERR EXISTS:   $(grep -cx 'ERR EXISTS' all.txt)  (another session uploaded it first)"
echo "    ERR NOTFOUND: $(grep -cx 'ERR NOTFOUND' all.txt)  (another session deleted it first)"

# only these replies are normal here; anything else (ERR IO, ...) is a bug
bad=$(grep -vxE 'OK logged in|OK uploaded|OK [0-9]+|OK deleted|ERR EXISTS|ERR NOTFOUND|OK bye' all.txt | wc -l)
check "every reply is a normal one ($bad unexpected)" [ $bad -eq 0 ]

# LIST must show exactly the files on disk, with the same sizes
client 'LOGIN bob pw\nLIST\nQUIT\n' > list.txt
listed=$(grep -E '^[abc]\.bin ' list.txt | sort)
on_disk=$(cd storage/bob && stat -c '%n %s' * 2>/dev/null | sort)
echo "  LIST:    " $listed
echo "  on disk: " $on_disk
check "LIST matches the files on disk" [ "$listed" = "$on_disk" ]

# quota used must equal the bytes on disk: then the free space can be
# filled exactly, and one more byte is refused
used=0
for f in storage/bob/*; do
    if [ -f "$f" ]; then
        used=$((used + $(stat -c %s "$f")))
    fi
done
left=$((QUOTA - used))

commands="LOGIN bob pw\n"
n=0
while [ $left -gt 0 ]; do
    size=$left
    if [ $size -gt $MAX_FILE ]; then
        size=$MAX_FILE
    fi
    n=$((n + 1))
    head -c $size /dev/zero > fill$n.bin
    commands="${commands}UPLOAD fill$n.bin\n"
    left=$((left - size))
done
client "${commands}QUIT\n" > fill.txt
check "free space ($((QUOTA - used)) bytes) can be filled exactly" [ $(grep -cx "OK uploaded" fill.txt) -eq $n ]

head -c 1 /dev/zero > one.bin
client 'LOGIN bob pw\nUPLOAD one.bin\nQUIT\n' > one.txt
check "one more byte is refused with ERR QUOTA" grep -qx "ERR QUOTA" one.txt

stop_server
finish
