#!/bin/sh

MONITOR_LOG="/tmp/sensor_full_system_poll.log"

MONITOR_PID=""
STARTED_EMULATOR=0


cleanup()
{
    if [ -n "$MONITOR_PID" ]; then
        kill -TERM "$MONITOR_PID" 2>/dev/null || true
        wait "$MONITOR_PID" 2>/dev/null || true
        MONITOR_PID=""
    fi

    if [ "$STARTED_EMULATOR" -eq 1 ]; then
        sh ./sensor.sh stop
    fi
}

trap cleanup 0
trap 'exit 130' INT
trap 'exit 143' TERM


echo "========================================"
echo " FULL SYSTEM INTEGRATION TEST"
echo "========================================"


echo ""
echo "[1] Checking emulator..."

if sh ./sensor.sh status >/dev/null 2>&1; then
    echo "Emulator already running."
else
    sh ./sensor.sh start || exit 1
    STARTED_EMULATOR=1
fi


echo ""
echo "[2] Setting alarm threshold to 30 C..."

./sensor_reader --set-threshold 30 || exit 1


echo ""
echo "[3] Starting poll monitor..."

rm -f "$MONITOR_LOG"

./sensor_poll_monitor > "$MONITOR_LOG" 2>&1 &
MONITOR_PID=$!

sleep 1


echo ""
echo "[4] Setting temperatures through Python control interface..."

FAILED=0

for TEMP in 15.5 29.999 30 30.001 60 -20; do

    echo ""
    echo "Setting $TEMP C..."

    if ! sh ./sensor.sh set "$TEMP"; then
        FAILED=$((FAILED + 1))
        continue
    fi

    sh ./sensor.sh get

    sleep 1

done


echo ""
echo "[5] Testing invalid temperature 130 C..."

if sh ./sensor.sh set 130; then
    echo "FAIL: Invalid temperature was accepted."
    FAILED=$((FAILED + 1))
else
    echo "PASS: Invalid temperature rejected."
fi

sh ./sensor.sh get


echo ""
echo "[6] Stopping poll monitor..."

kill -TERM "$MONITOR_PID" 2>/dev/null || true
wait "$MONITOR_PID" 2>/dev/null || true
MONITOR_PID=""


echo ""
echo "========================================"
echo " POLL MONITOR RESULTS"
echo "========================================"

cat "$MONITOR_LOG"

SAMPLES=$(sed -n 's/^Total samples received: //p' "$MONITOR_LOG")

echo ""
echo "Expected measurements: 6"
echo "Received measurements: $SAMPLES"

if [ "$SAMPLES" != "6" ]; then
    FAILED=$((FAILED + 1))
fi


echo ""
echo "========================================"
echo " FINAL DRIVER STATE"
echo "========================================"

./sensor_reader || FAILED=$((FAILED + 1))


echo ""
echo "========================================"
echo " FULL SYSTEM SUMMARY"
echo "========================================"

echo "Failed checks: $FAILED"

if [ "$FAILED" -eq 0 ]; then
    echo "FULL SYSTEM TEST: PASS"
else
    echo "FULL SYSTEM TEST: FAIL"
fi

[ "$FAILED" -eq 0 ]
