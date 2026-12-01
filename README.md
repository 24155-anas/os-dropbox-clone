# Multi-Threaded File Storage Server

A Dropbox-like TCP file server in C. Users sign up, log in, then upload,
download, delete and list their own files under a fixed per-user quota.

Operating Systems course project, Fall 2026.

## Build

    make            # builds ./server (and ./client from M8 onwards)
    make tsan       # ThreadSanitizer build -> ./server-tsan
    make clean      # removes objects, binaries and storage/

Requires gcc with C11 and pthreads. Built and tested on Ubuntu 24.04.

## Run

    ./server [-p port] [-c client_threads] [-w workers] [-q queue_cap]

| Flag | Meaning | Default |
| ---- | ------- | ------- |
| `-p` | TCP port to listen on | 9000 |
| `-c` | size of the client thread pool | 16 |
| `-w` | size of the worker thread pool | 4 |
| `-q` | capacity of each queue | 64 |

Stop the server with Ctrl+C; it shuts down gracefully.

## Test

    make test       # runs tests/run_all.sh
    make valgrind   # same suite, server under Valgrind
    make demo       # suite + ThreadSanitizer and Valgrind summaries

## Protocol

Commands are one `\n`-terminated line. See the report for the full table.

NOTE: `UPLOAD` carries the size on the command line --
`UPLOAD <filename> <size>\n` followed by exactly `<size>` raw bytes. The
manual's command table omits the size, but its sequence diagram
(`UPLOAD notes.txt 2048`) and the footnote under the table both require it,
since TCP gives no message boundary.

## Assumptions

- Quota: 1 MB per user; max 256 KB per file. Both are `#define`d in
  `include/common.h`.
- File names are flat, 1-63 chars, `[A-Za-z0-9._-]` only. Names containing
  `/` or `..` are rejected in the parser.
- User names are 3-31 alphanumeric characters.
- Passwords are stored as received, as the manual permits, and are never
  written to the log.
- Metadata lives in memory and is rebuilt by scanning `storage/` at startup.

## Build status

| Milestone | State |
| --------- | ----- |
| M0 skeleton, Makefile, constants, logging | done |
| M1 thread-safe queue | next |
| M2 accept loop + client thread pool | |
| M3 protocol and auth | |
| M4 task queue, workers, result delivery | |
| M5 storage, single lock | |
| M6 fine-grained locking | |
| M7 graceful shutdown | |
| M8 client program | |
| M9 test suite, TSAN, Valgrind | |
| M10 report and bonuses | |
