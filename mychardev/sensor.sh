#!/bin/sh

SOCKET_PATH="/tmp/sensor_emulator.sock"
PID_FILE="/tmp/sensor_emulator.pid"
LOG_FILE="/tmp/sensor_emulator.log"

ROOT_DIR="/root"

cd "$ROOT_DIR" || exit 1


start_sensor()
{
    if [ ! -c /dev/tempsensor ]; then
        echo "ERROR: /dev/tempsensor does not exist."
        exit 1
    fi

    if [ -f "$PID_FILE" ]; then

        PID=$(cat "$PID_FILE")

        if kill -0 "$PID" 2>/dev/null; then
            echo "Sensor emulator is already running (PID=$PID)."
            return 0
        fi

        rm -f "$PID_FILE"
    fi

    rm -f "$SOCKET_PATH"

    echo "Starting temperature sensor emulator..."

    python3 -u sensor_emulator.py >> "$LOG_FILE" 2>&1 &

    PID=$!

    echo "$PID" > "$PID_FILE"

    ATTEMPT=0

    while [ "$ATTEMPT" -lt 10 ]; do

        if [ -S "$SOCKET_PATH" ]; then
            echo "Sensor emulator started successfully."
            echo "PID: $PID"
            echo "Socket: $SOCKET_PATH"
            echo "Log: $LOG_FILE"
            return 0
        fi

        if ! kill -0 "$PID" 2>/dev/null; then
            echo "ERROR: Emulator failed to start."
            cat "$LOG_FILE"
            rm -f "$PID_FILE"
            return 1
        fi

        sleep 1
        ATTEMPT=$((ATTEMPT + 1))
    done

    echo "ERROR: Emulator startup timeout."
    return 1
}


stop_sensor()
{
    if [ ! -f "$PID_FILE" ]; then
        echo "Sensor emulator is not running."
        return 0
    fi

    PID=$(cat "$PID_FILE")

    echo "Stopping sensor emulator..."

    kill -TERM "$PID" 2>/dev/null || true

    ATTEMPT=0

    while kill -0 "$PID" 2>/dev/null && [ "$ATTEMPT" -lt 5 ]; do
        sleep 1
        ATTEMPT=$((ATTEMPT + 1))
    done

    if kill -0 "$PID" 2>/dev/null; then
        kill -KILL "$PID" 2>/dev/null || true
    fi

    rm -f "$PID_FILE"
    rm -f "$SOCKET_PATH"

    echo "Sensor emulator stopped."
}


sensor_status()
{
    if [ -f "$PID_FILE" ]; then

        PID=$(cat "$PID_FILE")

        if kill -0 "$PID" 2>/dev/null && [ -S "$SOCKET_PATH" ]; then
            echo "Sensor emulator is RUNNING (PID=$PID)."
            return 0
        fi
    fi

    echo "Sensor emulator is NOT RUNNING."
    return 1
}


case "$1" in

    start)
        start_sensor
        ;;

    stop)
        stop_sensor
        ;;

    restart)
        stop_sensor
        start_sensor
        ;;

    status)
        sensor_status
        ;;

    get)
        python3 sensor_control.py get
        ;;

    set)
        if [ -z "$2" ]; then
            echo "Usage: $0 set <temperature>"
            exit 1
        fi

        python3 sensor_control.py set "$2"
        ;;

    logs)
        cat "$LOG_FILE"
        ;;

    *)
        echo "Temperature Sensor Management"
        echo ""
        echo "Usage:"
        echo "  $0 start"
        echo "  $0 stop"
        echo "  $0 restart"
        echo "  $0 status"
        echo "  $0 get"
        echo "  $0 set <temperature>"
        echo "  $0 logs"
        exit 1
        ;;

esac
