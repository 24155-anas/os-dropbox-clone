#!/bin/bash
# Test 4: 8 sessions of one user upload 200000 bytes each at the same time.
# Quota is 1 MB (1048576), so exactly 5 fit (1000000) and 3 must be refused.

source "$(dirname "$0")/common.sh"
echo "== test 4: quota race, 8 uploads at once, only 5 fit"
start_server 9704

SESSIONS=8
QUOTA=1048576

client 'SIGNUP carol pw\nQUIT\n' > /dev/null

for i in $(seq 1 $SESSIONS); do
    mkdir s$i
    head -c 200000 /dev/urandom > s$i/part$i.bin
done

# all uploads at the same time
pids=""
for i in $(seq 1 $SESSIONS); do
    (cd s$i && client "LOGIN carol pw\nUPLOAD part$i.bin\nQUIT\n" > out.txt) &
    pids="$pids $!"
done
wait $pids

ok=$(cat s*/out.txt | grep -cx "OK uploaded")
refused=$(cat s*/out.txt | grep -cx "ERR QUOTA")
used=$(cat storage/carol/* | wc -c)
files=$(ls storage/carol | wc -l)
echo "  $ok uploads succeeded, $refused refused, $files files on disk, $used bytes used"

check "exactly 5 uploads succeeded" [ $ok -eq 5 ]
check "the other 3 got ERR QUOTA" [ $refused -eq 3 ]
check "5 files on disk" [ $files -eq 5 ]
check "disk use is not over quota" [ $used -le $QUOTA ]

stop_server
finish
