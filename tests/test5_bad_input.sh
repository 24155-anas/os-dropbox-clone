#!/bin/bash
# Test 5: unknown commands, bad names, oversized files, commands before
# login, and a client that disconnects in the middle of an upload.

source "$(dirname "$0")/common.sh"
echo "== test 5: bad input"
start_server 9705

head -c 100 /dev/zero > small.bin
head -c 300000 /dev/zero > big.bin      # bigger than MAX_FILE_SIZE (256 KB)

# each line: the command, then the reply we expect
tests=(
    "LIST|ERR NOAUTH"
    "DELETE a.txt|ERR NOAUTH"
    "UPLOAD small.bin|ERR NOAUTH"
    "HELLO|ERR BADCMD"
    "SIGNUP dan pw|OK signed up"
    "LOGIN dan pw|OK logged in"
    "DELETE ../x|ERR BADCMD"
    "DOWNLOAD a/b|ERR BADCMD"
    "DOWNLOAD nothere.txt|ERR NOTFOUND"
    "UPLOAD big.bin|ERR SIZE"
    "LIST|OK 0"
    "FOO bar|ERR BADCMD"
    "QUIT|OK bye"
)

commands=""
for t in "${tests[@]}"; do
    commands="$commands${t%%|*}\n"
done
client "$commands" > out.txt

# compare reply number i with the expected one
i=1
for t in "${tests[@]}"; do
    cmd=${t%%|*}
    want=${t#*|}
    got=$(sed -n "${i}p" out.txt)
    check "$cmd -> $want (got: $got)" [ "$got" = "$want" ]
    i=$((i + 1))
done

# a client that disconnects in the middle of an upload:
# says 5000 bytes, sends only a few, then closes the connection
exec 3<>/dev/tcp/127.0.0.1/$PORT
printf 'LOGIN dan pw\nUPLOAD half.bin 5000\nonly a few bytes' >&3
read -r line <&3
exec 3<&-
sleep 1

client 'LOGIN dan pw\nLIST\nQUIT\n' > after.txt
check "server still works after a client left mid-upload" grep -qx "OK logged in" after.txt
check "the half upload was not stored" grep -qx "OK 0" after.txt
check "no file or temp file left on disk" [ -z "$(ls storage/dan 2>/dev/null)" ]

stop_server
finish
