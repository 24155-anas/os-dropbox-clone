#!/bin/bash
# Test 6: Ctrl+C (SIGINT) while clients are connected.
# Two clients are logged in and silent, one is busy uploading.

source "$(dirname "$0")/common.sh"
echo "== test 6: shutdown with clients connected"
start_server 9706

client 'SIGNUP erin pw\nQUIT\n' > /dev/null

# two idle clients: log in, then send nothing
exec 3<>/dev/tcp/127.0.0.1/$PORT
exec 4<>/dev/tcp/127.0.0.1/$PORT
printf 'LOGIN erin pw\n' >&3
printf 'LOGIN erin pw\n' >&4
read -r reply3 <&3
read -r reply4 <&4
check "idle client 1 logged in" [ "$reply3" = "OK logged in" ]
check "idle client 2 logged in" [ "$reply4" = "OK logged in" ]

# one busy client: uploads and deletes the same file again and again
head -c 50000 /dev/urandom > data.bin
(echo "LOGIN erin pw"; for i in $(seq 1 300); do echo "UPLOAD data.bin"; echo "DELETE data.bin"; done) \
    | "$CLIENT" localhost $PORT > busy.txt 2>&1 &
BUSY=$!
sleep 1

echo "  sending Ctrl+C to the server"
stop_server
check "server printed 'shutting down'" grep -q "shutting down" "$LOG"

# the idle clients must see the connection closed (read gets end of file)
read -r -t 5 line <&3
code3=$?
read -r -t 5 line <&4
code4=$?
check "idle client 1 was disconnected" [ $code3 -eq 1 ]
check "idle client 2 was disconnected" [ $code4 -eq 1 ]
exec 3<&-
exec 4<&-

wait $BUSY
echo "  busy client uploaded $(grep -cx 'OK uploaded' busy.txt) times before the shutdown"

check "no temp file left on disk" [ -z "$(ls storage/erin | grep '~tmp')" ]

finish
