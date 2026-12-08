#!/bin/bash
# Test 2: 10 clients at once, each with its own user, doing a mix of operations.

source "$(dirname "$0")/common.sh"
echo "== test 2: 10 clients at once, each with its own user"
start_server 9702

CLIENTS=10

# each client gets its own folder with two files
for i in $(seq 1 $CLIENTS); do
    mkdir c$i
    head -c $((RANDOM % 20000 + 1000)) /dev/urandom > c$i/keep.bin
    head -c $((RANDOM % 20000 + 1000)) /dev/urandom > c$i/temp.bin
    cp c$i/keep.bin c$i/keep.orig
done

# run all clients at the same time
pids=""
for i in $(seq 1 $CLIENTS); do
    (cd c$i && client "SIGNUP user$i pw\nLOGIN user$i pw\nUPLOAD keep.bin\nUPLOAD temp.bin\nLIST\nDOWNLOAD keep.bin\nDELETE temp.bin\nLIST\nQUIT\n" > out.txt) &
    pids="$pids $!"
done
wait $pids

echo "  replies of client 1:"
sed 's/^/    /' c1/out.txt

# one check per client
for i in $(seq 1 $CLIENTS); do
    out=c$i/out.txt
    ok=1
    if [ $(grep -cx "OK uploaded" $out) -ne 2 ]; then ok=0; fi
    if ! grep -qx "OK 2" $out; then ok=0; fi                  # first LIST: 2 files
    if ! cmp -s c$i/keep.orig c$i/keep.bin; then ok=0; fi    # download identical
    if ! grep -qx "OK deleted" $out; then ok=0; fi
    if ! grep -qx "OK 1" $out; then ok=0; fi                  # last LIST: 1 file
    if [ "$(ls storage/user$i)" != "keep.bin" ]; then ok=0; fi
    check "client $i: uploads, list, download identical, delete, disk ok" [ $ok -eq 1 ]
done

stop_server
finish
