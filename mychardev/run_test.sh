#!/bin/sh

FAILED=0

run()
{
    echo ""
    echo "========================================"
    echo "$1"
    echo "========================================"

    shift

    if "$@"; then
        echo "PASS"
    else
        echo "FAIL"
        FAILED=$((FAILED + 1))
    fi
}


echo "TEMPERATURE SENSOR BASIC TESTS"


run "Initial state" ./sensor_reader

run "Write 15 C" ./sensor_writer 15
run "Read 15 C" ./sensor_reader

run "Write -20 C" ./sensor_writer -20
run "Read -20 C" ./sensor_reader

run "Write 60 C" ./sensor_writer 60
run "Read 60 C" ./sensor_reader

run "Set threshold 30 C" ./sensor_reader --set-threshold 30

run "Write 25 C" ./sensor_writer 25
run "Read 25 C" ./sensor_reader

run "Reset statistics" ./sensor_reader --reset-stats

run "Write 40 C" ./sensor_writer 40
run "Read 40 C" ./sensor_reader

run "Maximum temperature" ./sensor_writer 125
run "Minimum temperature" ./sensor_writer -40


echo ""
echo "Testing userspace rejection of invalid values..."

if ./sensor_writer 130; then
    echo "FAIL: 130 C was accepted."
    FAILED=$((FAILED + 1))
else
    echo "PASS: 130 C rejected."
fi

if ./sensor_writer -50; then
    echo "FAIL: -50 C was accepted."
    FAILED=$((FAILED + 1))
else
    echo "PASS: -50 C rejected."
fi


echo ""
echo "========================================"
echo " BASIC TEST SUMMARY"
echo "========================================"

echo "Failed tests: $FAILED"

[ "$FAILED" -eq 0 ]
