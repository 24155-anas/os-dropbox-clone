#!/bin/bash
# Test 1: one client does signup, login, upload, list, download, delete.

source "$(dirname "$0")/common.sh"
echo "== test 1: single client"
start_server 9701

head -c 5000 /dev/urandom > photo.bin
mkdir down

# upload from this folder
client 'SIGNUP alice pw1\nLOGIN alice pw1\nUPLOAD photo.bin\nLIST\nQUIT\n' > out1.txt

# download into another folder, so it can be compared with the original
(cd down && client 'LOGIN alice pw1\nDOWNLOAD photo.bin\nDELETE photo.bin\nLIST\nQUIT\n') > out2.txt

echo "  replies:"
cat out1.txt out2.txt | sed 's/^/    /'

check "signup" grep -qx "OK signed up" out1.txt
check "login" grep -qx "OK logged in" out1.txt
check "upload" grep -qx "OK uploaded" out1.txt
check "LIST shows the file and its size" grep -qx "photo.bin 5000" out1.txt
check "download sends 5000 bytes" grep -qx "OK 5000" out2.txt
check "downloaded file is identical (cmp)" cmp -s photo.bin down/photo.bin
check "delete" grep -qx "OK deleted" out2.txt
check "LIST is empty after delete" grep -qx "OK 0" out2.txt
check "file is gone from disk" [ ! -e storage/alice/photo.bin ]

stop_server
finish
