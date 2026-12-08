#!/bin/bash
# common.sh -- helpers used by every test script. Not run on its own.
#
# MODE decides how the server runs: plain (default), tsan or valgrind.
# Server logs (and the Valgrind report) are kept in test_logs/<mode>/
# so run_all.sh can summarize them.

PROJECT=$(cd "$(dirname "$0")/.." && pwd)
CLIENT="$PROJECT/fsclient"
MODE=${MODE:-plain}
LOG_DIR="$PROJECT/test_logs/$MODE"
TEST_NAME=$(basename "$0" .sh)
PASSED=0
FAILED=0

# check "message" command...
# Runs the command (usually [ ... ] or grep) and prints PASS or FAIL.
check() {
    local msg=$1
    shift
    if "$@"; then
        echo "  PASS: $msg"
        PASSED=$((PASSED + 1))
    else
        echo "  FAIL: $msg"
        FAILED=$((FAILED + 1))
    fi
}

# client "commands": sends the commands (with \n) through fsclient
client() {
    printf '%b' "$1" | "$CLIENT" localhost $PORT
}

# start_server PORT [options]: starts the server in a new empty folder
start_server() {
    PORT=$1
    shift
    WORK=$(mktemp -d)
    cd "$WORK"
    mkdir -p "$LOG_DIR"
    LOG="$LOG_DIR/$TEST_NAME.log"

    if [ "$MODE" = "tsan" ]; then
        setarch "$(uname -m)" -R "$PROJECT/server-tsan" -p $PORT "$@" > "$LOG" 2>&1 &
    elif [ "$MODE" = "valgrind" ]; then
        valgrind --leak-check=full --show-leak-kinds=all --errors-for-leak-kinds=all \
            --track-fds=yes --error-exitcode=42 \
            "$PROJECT/server" -p $PORT "$@" > "$LOG" 2>&1 &
    else
        "$PROJECT/server" -p $PORT "$@" > "$LOG" 2>&1 &
    fi
    SERVER_PID=$!

    # wait until the server accepts connections (valgrind starts slowly)
    for i in $(seq 1 100); do
        if (exec 3<>/dev/tcp/127.0.0.1/$PORT) 2>/dev/null; then
            return 0
        fi
        sleep 0.2
    done
    echo "  FAIL: server did not start"
    exit 1
}

# stop_server: sends Ctrl+C (SIGINT) and checks the server stopped cleanly
stop_server() {
    kill -INT $SERVER_PID

    # give it up to 20 seconds
    for i in $(seq 1 100); do
        if ! kill -0 $SERVER_PID 2>/dev/null; then
            break
        fi
        sleep 0.2
    done
    if kill -0 $SERVER_PID 2>/dev/null; then
        echo "  server still running, killing it"
        kill -9 $SERVER_PID
    fi
    wait $SERVER_PID
    local code=$?
    check "server stopped on Ctrl+C with exit code 0 (got $code)" [ $code -eq 0 ]

    if [ "$MODE" = "tsan" ]; then
        local warnings=$(grep -c "WARNING: ThreadSanitizer" "$LOG")
        check "ThreadSanitizer: $warnings warnings" [ $warnings -eq 0 ]
    fi
    if [ "$MODE" = "valgrind" ]; then
        check "Valgrind: no leaks" grep -q "All heap blocks were freed" "$LOG"
        check "Valgrind: no errors" grep -q "ERROR SUMMARY: 0 errors" "$LOG"
        # fds left open by the server = all open fds minus the ones it got from
        # its parent (e.g. VS Code's terminal passes one of its own files)
        local open=$(grep -c "Open file descriptor" "$LOG")
        local inherited=$(grep -c "<inherited from parent>" "$LOG")
        check "Valgrind: no fds left open by the server ($((open - inherited)))" [ $((open - inherited)) -eq 0 ]
    fi
}

# finish: removes the temp folder, prints the score, sets the exit code
finish() {
    cd "$PROJECT"
    rm -rf "$WORK"
    echo "  $TEST_NAME: $PASSED passed, $FAILED failed"
    if [ $FAILED -ne 0 ]; then
        exit 1
    fi
    exit 0
}
