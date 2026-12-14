#!/bin/sh

MAX_TEST=3
LAST_TEST=3

TOTAL_TESTS=0
FAILED_TESTS=0


if [ "$#" -gt 1 ]; then
    echo "Usage: sh run_sensor_tests.sh [0-3]"
    exit 1
fi

if [ "$#" -eq 1 ]; then
    case "$1" in
        0|1|2|3)
            LAST_TEST="$1"
            ;;
        *)
            echo "Valid arguments: 0, 1, 2, 3"
            exit 1
            ;;
    esac
fi


run_test()
{
    NUMBER="$1"
    DESCRIPTION="$2"
    SCRIPT="$3"

    shift 3

    TOTAL_TESTS=$((TOTAL_TESTS + 1))

    echo ""
    echo "========================================"
    echo " TEST $NUMBER: $DESCRIPTION"
    echo "========================================"

    if [ ! -f "$SCRIPT" ]; then
        echo "ERROR: Missing script $SCRIPT"
        FAILED_TESTS=$((FAILED_TESTS + 1))
        return
    fi

    if sh "$SCRIPT" "$@"; then
        echo ""
        echo "TEST $NUMBER: PASS"
    else
        echo ""
        echo "TEST $NUMBER: FAIL"
        FAILED_TESTS=$((FAILED_TESTS + 1))
    fi
}


if [ "$LAST_TEST" -ge 0 ]; then
    run_test 0 "BASIC DRIVER TESTS" run_test.sh
fi

if [ "$LAST_TEST" -ge 1 ]; then
    run_test 1 "CONTINUOUS POLL TEST" run_poll_test.sh
fi

if [ "$LAST_TEST" -ge 2 ]; then
    run_test 2 "BURST POLL TEST" run_burst_poll_test.sh 10000
fi

if [ "$LAST_TEST" -ge 3 ]; then
    run_test 3 "FULL SYSTEM TEST" run_full_system_test.sh
fi


echo ""
echo "========================================"
echo " FINAL TEST SUMMARY"
echo "========================================"

echo "Tests executed: $TOTAL_TESTS"
echo "Tests passed:   $((TOTAL_TESTS - FAILED_TESTS))"
echo "Tests failed:   $FAILED_TESTS"

if [ "$FAILED_TESTS" -eq 0 ]; then
    echo "ALL TESTS PASSED"
    exit 0
fi

echo "SOME TESTS FAILED"
exit 1
