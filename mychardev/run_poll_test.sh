#!/bin/sh

LOG="/tmp/sensor_poll_test.log"

echo "========================================"
echo " CONTINUOUS POLL TEST"
echo "========================================"

rm -f "$LOG"

./sensor_poll_monitor > "$LOG" 2>&1 &
PID=$!

cleanup()
{
    kill -TERM "$PID" 2>/dev/null || true
    wait "$PID" 2>/dev/null || true
}

trap cleanup 0
trap 'exit 130' INT

sleep 1

FAILED=0

for TEMP in 15 29.999 30 30.001 60 -20; do

    echo ""
    echo "Writing $TEMP C..."

    if ! ./sensor_writer "$TEMP"; then
        FAILED=$((FAILED + 1))
    fi

    sleep 1

done

sleep 1

cleanup
trap - 0

echo ""
echo "========================================"
echo " POLL RESULTS"
echo "========================================"

cat "$LOG"

SAMPLES=$(sed -n 's/^Total samples received: //p' "$LOG")

echo ""
echo "Expected: 6"
echo "Received: $SAMPLES"

if [ "$FAILED" -ne 0 ] || [ "$SAMPLES" != "6" ]; then
    echo "POLL TEST: FAILED"
    exit 1
fi

echo "POLL TEST: PASSED"
