# Multi-Threaded File Storage Server

A Dropbox-like TCP file server in C. Users sign up, log in, then upload,
download, delete and list their own files under a 1 MB per-user quota.

Operating Systems course project, Fall 2026. The design is explained in
`report.pdf`.

## Requirements

- gcc with C11 and pthreads (built and tested on Ubuntu 24.04)
- `valgrind` for the Valgrind run
- `setarch` (from util-linux, installed by default) for the ThreadSanitizer run

## Build

    make            # builds ./server and ./fsclient
    make tsan       # ThreadSanitizer build of the server -> ./server-tsan
    make clean      # removes objects, binaries, storage/ and test_logs/

The client binary is called `fsclient`, not `client`, because the submission
layout already needs a folder called `client/`, and a file and a folder
cannot have the same name.

## Run

Start the server (terminal 1):

    ./server [-p port] [-c client_threads] [-w workers] [-q queue_cap]

| Flag | Meaning | Default |
| ---- | ------- | ------- |
| `-p` | TCP port to listen on | 9000 |
| `-c` | number of client threads | 16 |
| `-w` | number of worker threads | 4 |
| `-q` | capacity of each queue | 64 |

Files are stored in `storage/` in the folder where the server is started.
Stop the server with Ctrl+C: it shuts down cleanly and prints `server stopped`.

Connect a client (terminal 2):

    ./fsclient <host> <port>          # e.g. ./fsclient localhost 9000

The client reads commands from standard input, one per line, and prints
every reply. It can be used by hand or from a script:

    printf 'SIGNUP alice pw1\nLOGIN alice pw1\nLIST\nQUIT\n' | ./fsclient localhost 9000

`UPLOAD <file>` sends a file from the current folder; `DOWNLOAD <file>`
saves the file into the current folder.

### Example session

    SIGNUP alice pw1      -> OK signed up
    LOGIN alice pw1       -> OK logged in
    UPLOAD notes.txt      -> OK uploaded
    LIST                  -> OK 1
                             notes.txt 2048
    DOWNLOAD notes.txt    -> OK 2048
    DELETE notes.txt      -> OK deleted
    QUIT                  -> OK bye

## Test

    make test         # the 6 test scenarios with the normal server
    make test-tsan    # the same with the ThreadSanitizer server
    make valgrind     # the same with the server running under Valgrind
    make demo         # all three, with the ThreadSanitizer and Valgrind summaries

Each test starts its own server in a temporary folder (the real `storage/`
is not touched), runs its clients, stops the server with Ctrl+C (SIGINT),
and prints one PASS/FAIL line per check. Server logs are kept in
`test_logs/<mode>/`.

| Script | Scenario |
| ------ | -------- |
| `tests/test1_single_client.sh` | signup, login, upload, list, download (compared with `cmp`), delete |
| `tests/test2_many_clients.sh`  | 10 clients at once, each with its own user |
| `tests/test3_same_user.sh`     | 5 sessions of one user on the same 3 file names; LIST, disk and quota must agree |
| `tests/test4_quota_race.sh`    | 8 uploads at once where only 5 fit the quota |
| `tests/test5_bad_input.sh`     | unknown commands, bad names, oversized files, commands before login, disconnect mid-upload |
| `tests/test6_shutdown.sh`      | Ctrl+C while clients are connected |

In ThreadSanitizer mode every test also checks for 0 warnings; in Valgrind
mode it checks for no leaks, no errors and only the 3 standard file
descriptors open at exit.

One test can be run on its own, e.g. `bash tests/test4_quota_race.sh`
(add `MODE=tsan` or `MODE=valgrind` in front to change the server).

Unit tests for single modules:

    make check-queue      # queue: plain, ThreadSanitizer, Valgrind
    make check-auth       # signup/login: plain, ThreadSanitizer
    make check-storage    # storage layer: plain, ThreadSanitizer, Valgrind
    bash tests/same_user_sessions_test.sh   # results reach the right session

ThreadSanitizer binaries are run with `setarch $(uname -m) -R` (the Makefile
and the scripts do this). Without it, TSAN stops with "unexpected memory
mapping" on kernels with high address randomisation.

### Running the checks by hand

    valgrind --leak-check=full --show-leak-kinds=all --track-fds=yes ./server
    # use some clients, press Ctrl+C, expect:
    #   All heap blocks were freed -- no leaks are possible
    #   FILE DESCRIPTORS: 3 open (3 std) at exit.

    setarch $(uname -m) -R ./server-tsan
    # use some clients, press Ctrl+C, expect no "WARNING: ThreadSanitizer"

## Protocol

Every command is one line ending in `\n`. Replies are one line, except where
noted.

| Client sends | Server replies |
| ------------ | -------------- |
| `SIGNUP <user> <password>` | `OK signed up` or `ERR EXISTS` |
| `LOGIN <user> <password>` | `OK logged in` or `ERR AUTH` |
| `UPLOAD <file> <size>` + `<size>` bytes | `OK uploaded`, `ERR QUOTA`, `ERR EXISTS` or `ERR SIZE` |
| `DOWNLOAD <file>` | `OK <size>` followed by exactly `<size>` bytes, or `ERR NOTFOUND` |
| `DELETE <file>` | `OK deleted` or `ERR NOTFOUND` |
| `LIST` | `OK <n>` followed by `n` lines `<file> <size>` |
| `QUIT` | `OK bye` |

Other replies: `ERR NOAUTH` (file command before login), `ERR BADCMD`
(unknown command, wrong arguments, bad user or file name), `ERR IO` (server
error), `ERR SHUTDOWN` (server is stopping).

NOTE: `UPLOAD` carries the size on the command line:
`UPLOAD <file> <size>\n` followed by exactly `<size>` raw bytes. The
manual's command table omits the size, but TCP gives no message boundary,
so the server must be told where the file ends. `fsclient` adds the size
automatically; a user only types `UPLOAD <file>`.

## Limits and assumptions

- User names: 3 to 31 letters or digits. File names: 1 to 63 characters
  of letters, digits, `.`, `_` and `-` (no `/`, no `..`).
- At most 1 MB per user and 256 KB per file (`include/common.h`).
- Users are saved in `storage/users.db` (one `name password` line each,
  passwords in plain text as the manual allows; the file has mode 0600).
- File lists and quotas are kept in memory and rebuilt at startup by
  reading `storage/<user>/` for every user in `users.db`.
- The server is assumed to stop with Ctrl+C, not to crash: a crash during
  a write could leave a broken line in `users.db` or a temp file behind.

## Project layout

    Makefile
    README.md
    report.pdf          design report
    include/            headers (common.h holds all limits and status codes)
    src/                server: main, net, queue, session, auth, userdb,
                        task, worker, storage, registry
    client/client.c     the fsclient program
    tests/              test scripts, run_all.sh, unit tests
