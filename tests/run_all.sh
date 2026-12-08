#!/bin/bash
# Runs the whole test suite.
#
#   ./tests/run_all.sh            normal server
#   ./tests/run_all.sh tsan       ThreadSanitizer server (make tsan first)
#   ./tests/run_all.sh valgrind   server under Valgrind
#
# Run from the project folder after make (or use make test / make demo).

cd "$(dirname "$0")/.."
export MODE=${1:-plain}
rm -rf test_logs/$MODE

echo "########## test suite, mode: $MODE ##########"
echo

failed=0
for t in tests/test[1-6]_*.sh; do
    if ! bash "$t"; then
        failed=$((failed + 1))
    fi
    echo
done

# the Task 5 test only runs with the normal server
if [ "$MODE" = "plain" ]; then
    echo "== same user sessions test (Task 5)"
    if ! bash tests/same_user_sessions_test.sh; then
        failed=$((failed + 1))
    fi
    echo
fi

if [ "$MODE" = "tsan" ]; then
    echo "ThreadSanitizer summary:"
    for log in test_logs/tsan/*.log; do
        echo "  $(basename $log .log): $(grep -c 'WARNING: ThreadSanitizer' $log) warnings"
    done
    echo
fi

if [ "$MODE" = "valgrind" ]; then
    echo "Valgrind summary:"
    for log in test_logs/valgrind/*.log; do
        echo "  $(basename $log .log):"
        grep -E "in use at exit|ERROR SUMMARY|FILE DESCRIPTORS" $log | sed 's/==[0-9]*==/   /'
    done
    echo
fi

if [ $failed -eq 0 ]; then
    echo "mode $MODE: ALL TEST SCRIPTS PASSED"
    exit 0
fi
echo "mode $MODE: $failed TEST SCRIPTS FAILED"
exit 1
