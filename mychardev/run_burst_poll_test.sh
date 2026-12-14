#!/bin/sh

COUNT=${1:-10000}
LOG="/tmp/sensor_poll_burst.log"

echo "========================================"
echo " BURST POLL TEST"
echo "========================================"

rm -f "$LOG"

./sensor_poll_monitor > "$LOG" 2>&1 &
PID=$!

sleep 1

if ! ./sensor_burst_writer "$COUNT"; then
    kill -TERM "$PID" 2>/dev/null || true
    wait "$PID" 2>/dev/null || true
    exit 1
fi

sleep 1

kill -TERM "$PID" 2>/dev/null || true
wait "$PID" 2>/dev/null || true

echo ""
echo "========================================"
echo " READER RESULTS"
echo "========================================"

cat "$LOG"

SAMPLES=$(sed -n 's/^Total samples received: //p' "$LOG")

LAST=$((20000 + COUNT - 1))

echo ""
echo "========================================"
echo " BURST SUMMARY"
echo "========================================"

echo "Measurements written: $COUNT"
echo "Measurements read:    $SAMPLES"
echo "Expected last value:  $LAST mC"

if [ -z "$SAMPLES" ]; then
    echo "ERROR: Reader result unavailable."
    exit 1
fi

if [ "$SAMPLES" -lt "$COUNT" ]; then
    echo "COALESCING OBSERVED"
else
    echo "All measurements received."
fi

LAST_SAMPLE=$(grep '\[Sample #' "$LOG" | tail -1)

echo "Last reader sample: $LAST_SAMPLE"

case "$LAST_SAMPLE" in
    *"$LAST mC"*)
        echo "Final value: PASS"
        ;;
    *)
        echo "Final value: WARNING - check reader output."
        ;;
esac

echo "BURST TEST FINISHED"
