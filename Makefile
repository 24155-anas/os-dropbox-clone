# Makefile for the file storage server
#
#   make               build ./server and ./fsclient
#   make tsan          build ./server-tsan (ThreadSanitizer)
#   make test          run the test suite
#   make test-tsan     run the test suite on ./server-tsan
#   make valgrind      run the test suite with the server under Valgrind
#   make demo          all three, with the TSAN and Valgrind summaries
#   make check-queue / check-auth / check-storage    unit tests
#   make clean         delete everything that was built, storage/ and test_logs/

CC     = gcc
CFLAGS = -std=c11 -D_DEFAULT_SOURCE -Wall -Wextra -Werror -g -O0 -pthread -Iinclude

# server sources and object files
SRC = $(wildcard src/*.c)
OBJ = $(SRC:.c=.o)

# the client is called fsclient, because the folder client/ already uses the name "client"
CLIENT_SRC = client/client.c src/net.c src/common.c

# TSAN programs must run with address randomisation off on this machine
TSAN_RUN = setarch $(shell uname -m) -R
VALGRIND = valgrind --leak-check=full --show-leak-kinds=all --errors-for-leak-kinds=all --error-exitcode=42


all: server fsclient

server: $(OBJ)
	$(CC) $(CFLAGS) -o $@ $^

fsclient: $(CLIENT_SRC)
	$(CC) $(CFLAGS) -o $@ $^

# "make client" also works
client: fsclient

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

# built from the .c files, not the .o files: TSAN needs everything compiled with -fsanitize
tsan:
	$(CC) $(CFLAGS) -fsanitize=thread -o server-tsan $(SRC)


# test suite (tests/run_all.sh)
test: all
	./tests/run_all.sh

test-tsan: all tsan
	./tests/run_all.sh tsan

valgrind: all
	./tests/run_all.sh valgrind

demo: all tsan
	-./tests/run_all.sh
	-./tests/run_all.sh tsan
	-./tests/run_all.sh valgrind


# unit tests: each one is built normally and with TSAN
QUEUE_TEST   = tests/queue_test.c src/queue.c
AUTH_TEST    = tests/auth_test.c src/auth.c src/userdb.c src/storage.c src/common.c
STORAGE_TEST = tests/storage_test.c src/storage.c src/common.c

check-queue:
	$(CC) $(CFLAGS) -o queue_test $(QUEUE_TEST)
	$(CC) $(CFLAGS) -fsanitize=thread -o queue_test-tsan $(QUEUE_TEST)
	./queue_test
	$(TSAN_RUN) ./queue_test-tsan
	$(VALGRIND) ./queue_test

check-auth:
	$(CC) $(CFLAGS) -o auth_test $(AUTH_TEST)
	$(CC) $(CFLAGS) -fsanitize=thread -o auth_test-tsan $(AUTH_TEST)
	./auth_test
	$(TSAN_RUN) ./auth_test-tsan

check-storage:
	$(CC) $(CFLAGS) -o storage_test $(STORAGE_TEST)
	$(CC) $(CFLAGS) -fsanitize=thread -o storage_test-tsan $(STORAGE_TEST)
	./storage_test
	$(TSAN_RUN) ./storage_test-tsan
	$(VALGRIND) ./storage_test


clean:
	rm -f $(OBJ) server fsclient server-tsan
	rm -f queue_test queue_test-tsan auth_test auth_test-tsan storage_test storage_test-tsan
	rm -rf storage/ test_storage/ test_logs/

# these are command names, not files
.PHONY: all client tsan test test-tsan valgrind demo check-queue check-auth check-storage clean
