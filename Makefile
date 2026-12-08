# Makefile -- OS Project: multi-threaded file storage server
#
# Targets: all (default) | tsan | test | test-tsan | valgrind | demo | clean | check-queue

CC       = gcc
CFLAGS   = -std=c11 -D_DEFAULT_SOURCE -Wall -Wextra -Werror -g -O0 -pthread
INC      = -Iinclude

# ThreadSanitizer aborts with "unexpected memory mapping" on kernels with high
# ASLR entropy (vm.mmap_rnd_bits > 28). Run TSAN binaries with ASLR disabled.
TSAN_RUN = setarch $(shell uname -m) -R

SRV_SRC  = $(wildcard src/*.c)
SRV_OBJ  = $(SRV_SRC:.c=.o)

# The client reuses the socket helpers (net.c) and status texts (common.c).
CLI_SRC  = client/client.c src/net.c src/common.c

# The client binary is called fsclient, not client: the submission layout
# requires a directory named client/, and a file and a directory cannot share
# a name. Task 8's "./client" is therefore spelled "./fsclient" here.
CLI_BIN  = fsclient

all: server $(CLI_BIN)

server: $(SRV_OBJ)
	$(CC) $(CFLAGS) $(INC) -o $@ $^

# The client program (Task 8).
$(CLI_BIN): $(CLI_SRC)
	$(CC) $(CFLAGS) $(INC) -o $@ $^

%.o: %.c
	$(CC) $(CFLAGS) $(INC) -c $< -o $@

# ---- M1: standalone queue test -----------------------------------------
QT_SRC = tests/queue_test.c src/queue.c

queue_test: $(QT_SRC)
	$(CC) $(CFLAGS) $(INC) -o $@ $^

queue_test_tsan: $(QT_SRC)
	$(CC) $(CFLAGS) -fsanitize=thread $(INC) -o queue_test-tsan $^

# Runs the queue test three ways: plain, under ThreadSanitizer, under Valgrind.
check-queue: queue_test queue_test_tsan
	@echo "=== plain ===" && ./queue_test
	@echo "=== threadsanitizer ===" && $(TSAN_RUN) ./queue_test-tsan
	@echo "=== valgrind ===" && valgrind --leak-check=full \
	    --show-leak-kinds=all --errors-for-leak-kinds=all \
	    --error-exitcode=42 ./queue_test

# ---- auth module test ---------------------------------------------------
AT_SRC = tests/auth_test.c src/auth.c src/userdb.c src/storage.c src/common.c

auth_test: $(AT_SRC)
	$(CC) $(CFLAGS) $(INC) -o $@ $^

auth_test_tsan: $(AT_SRC)
	$(CC) $(CFLAGS) -fsanitize=thread $(INC) -o auth_test-tsan $^

# Runs the auth test plain and under ThreadSanitizer.
check-auth: auth_test auth_test_tsan
	@echo "=== plain ===" && ./auth_test
	@echo "=== threadsanitizer ===" && $(TSAN_RUN) ./auth_test-tsan

# ---- storage module test ------------------------------------------------
ST_SRC = tests/storage_test.c src/storage.c src/common.c

storage_test: $(ST_SRC)
	$(CC) $(CFLAGS) $(INC) -o $@ $^

storage_test_tsan: $(ST_SRC)
	$(CC) $(CFLAGS) -fsanitize=thread $(INC) -o storage_test-tsan $^

# Runs the storage test plain, under ThreadSanitizer and under Valgrind.
check-storage: storage_test storage_test_tsan
	@echo "=== plain ===" && ./storage_test
	@echo "=== threadsanitizer ===" && $(TSAN_RUN) ./storage_test-tsan
	@echo "=== valgrind ===" && valgrind --leak-check=full \
	    --show-leak-kinds=all --errors-for-leak-kinds=all \
	    --error-exitcode=42 ./storage_test

# ThreadSanitizer build: compiled straight from sources, never from the
# ordinary .o files -- mixing instrumented and uninstrumented objects
# produces false reports.
tsan:
	$(CC) $(CFLAGS) -fsanitize=thread $(INC) -o server-tsan $(SRV_SRC)

# ---- Task 9: test suite (tests/run_all.sh) ------------------------------
# make test        the 6 test scripts against the normal server
# make test-tsan   the same against the ThreadSanitizer server
# make valgrind    the same with the server running under Valgrind
# make demo        all three, with the TSAN and Valgrind summaries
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

clean:
	rm -f $(SRV_OBJ) server $(CLI_BIN) server-tsan fsclient-tsan *.log vg.log
	rm -f queue_test queue_test-tsan auth_test auth_test-tsan storage_test storage_test-tsan
	rm -rf storage/ test_storage/ test_logs/

.PHONY: all tsan valgrind test test-tsan demo clean check-queue queue_test_tsan check-auth auth_test_tsan check-storage storage_test_tsan