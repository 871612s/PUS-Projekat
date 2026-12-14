#!/usr/bin/env python3

import subprocess
import sys
import textwrap
from pathlib import Path


# =================================================
# CONFIGURATION
# =================================================

PROJECT_DIR = Path.home() / "embedded" / "mychardev"

CROSS_COMPILER = (
    Path.home()
    / "embedded"
    / "buildroot"
    / "output"
    / "host"
    / "bin"
    / "aarch64-buildroot-linux-gnu-gcc"
)

CFLAGS = ["-Wall", "-Wextra", "-O2"]

SENSOR_PROGRAMS = [
    ("sensor_writer.c", "sensor_writer"),
    ("sensor_reader.c", "sensor_reader"),
    ("sensor_raw_write.c", "sensor_raw_write"),
    ("sensor_poll_reader.c", "sensor_poll_reader"),
    ("sensor_poll_monitor.c", "sensor_poll_monitor"),
    ("sensor_burst_writer.c", "sensor_burst_writer"),
]


# =================================================
# ALL SHELL SCRIPTS FOR QEMU
# =================================================

SHELL_SCRIPTS = {

# -------------------------------------------------
# START KERNEL MODULE
# -------------------------------------------------

"start_kernel_module.sh": r'''
#!/bin/sh

set -eu

BASE_URL="http://10.0.2.2:8000"
ROOT_DIR="/root"

cd "$ROOT_DIR"

download_file()
{
    FILE="$1"

    echo ""
    echo "Downloading $FILE..."

    wget -O "$ROOT_DIR/$FILE" "$BASE_URL/$FILE"
}


echo "========================================"
echo " TEMPERATURE SENSOR SETUP"
echo "========================================"


echo ""
echo "[1] Downloading C programs..."

download_file sensor_writer
download_file sensor_reader
download_file sensor_raw_write
download_file sensor_poll_reader
download_file sensor_poll_monitor
download_file sensor_burst_writer


echo ""
echo "[2] Downloading kernel module..."

download_file mychardev.ko


echo ""
echo "[3] Downloading Python programs..."

download_file sensor_emulator.py
download_file sensor_control.py


echo ""
echo "[4] Downloading sensor management script..."

download_file sensor.sh


echo ""
echo "[5] Downloading all test scripts..."

download_file run_test.sh
download_file run_poll_test.sh
download_file run_burst_poll_test.sh
download_file run_full_system_test.sh
download_file run_sensor_tests.sh


echo ""
echo "[6] Setting permissions..."

chmod +x sensor_writer
chmod +x sensor_reader
chmod +x sensor_raw_write
chmod +x sensor_poll_reader
chmod +x sensor_poll_monitor
chmod +x sensor_burst_writer

chmod +x sensor_emulator.py
chmod +x sensor_control.py

chmod +x sensor.sh

chmod +x run_test.sh
chmod +x run_poll_test.sh
chmod +x run_burst_poll_test.sh
chmod +x run_full_system_test.sh
chmod +x run_sensor_tests.sh


echo ""
echo "[7] Reloading kernel module..."

if [ -d /sys/module/mychardev ]; then
    rmmod mychardev
fi

insmod /root/mychardev.ko


if [ ! -c /dev/tempsensor ]; then
    echo "ERROR: /dev/tempsensor does not exist."
    exit 1
fi


echo ""
echo "========================================"
echo " SETUP COMPLETED SUCCESSFULLY"
echo "========================================"

echo "Kernel module: LOADED"
echo "Device: /dev/tempsensor"

echo ""
echo "Run all tests:"
echo "  sh run_sensor_tests.sh"

echo ""
echo "Run tests 0 and 1:"
echo "  sh run_sensor_tests.sh 1"

echo ""
echo "Run full system test:"
echo "  sh run_sensor_tests.sh 3"

''',

# -------------------------------------------------
# SENSOR MANAGEMENT
# -------------------------------------------------

"sensor.sh": r'''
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
''',

# -------------------------------------------------
# BASIC TESTS
# -------------------------------------------------

"run_test.sh": r'''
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
''',

# -------------------------------------------------
# CONTINUOUS POLL TEST
# -------------------------------------------------

"run_poll_test.sh": r'''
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
''',

# -------------------------------------------------
# BURST TEST
# -------------------------------------------------

"run_burst_poll_test.sh": r'''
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
''',

# -------------------------------------------------
# FULL SYSTEM INTEGRATION TEST
# -------------------------------------------------

"run_full_system_test.sh": r'''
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
''',

# -------------------------------------------------
# TEST RUNNER
# -------------------------------------------------

"run_sensor_tests.sh": r'''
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
''',

}


# =================================================
# HELPER
# =================================================

def run_command(command, description):

    print()
    print("=" * 60)
    print(description)
    print("=" * 60)

    print("$", " ".join(map(str, command)))
    print()

    subprocess.run(
        command,
        cwd=PROJECT_DIR,
        check=True
    )


# =================================================
# GENERATE SHELL SCRIPTS
# =================================================

def generate_shell_scripts():

    print("\n[1] Generating QEMU shell scripts...")

    for filename, content in SHELL_SCRIPTS.items():

        path = PROJECT_DIR / filename

        path.write_text(
            textwrap.dedent(content).lstrip(),
            encoding="utf-8"
        )

        path.chmod(0o755)

        print(f"Generated: {filename}")


# =================================================
# CHECK ENVIRONMENT
# =================================================

def check_environment():

    print("\n[2] Checking build environment...")

    if not PROJECT_DIR.is_dir():
        raise FileNotFoundError(PROJECT_DIR)

    if not CROSS_COMPILER.is_file():
        raise FileNotFoundError(CROSS_COMPILER)

    if not (PROJECT_DIR / "Makefile").is_file():
        raise FileNotFoundError("Makefile not found")

    if not (PROJECT_DIR / "mychardev_ioctl.h").is_file():
        raise FileNotFoundError("mychardev_ioctl.h not found")

    print("Environment OK.")


# =================================================
# COMPILE USERSPACE PROGRAMS
# =================================================

def compile_userspace():

    print("\n[3] Compiling ARM64 userspace programs...")

    for source, output in SENSOR_PROGRAMS:

        source_path = PROJECT_DIR / source

        if not source_path.is_file():
            raise FileNotFoundError(
                f"Source file not found: {source}"
            )

        command = [
            str(CROSS_COMPILER),
            *CFLAGS,
            "-o",
            output,
            source,
        ]

        run_command(
            command,
            f"Compiling {source}"
        )

    print("\nAll sensor programs compiled successfully.")


# =================================================
# BUILD KERNEL MODULE
# =================================================

def build_kernel_module():

    print("\n[4] Building kernel module...")

    run_command(
        ["make", "clean"],
        "Cleaning previous kernel module build"
    )

    run_command(
        ["make"],
        "Building mychardev.ko"
    )

    module = PROJECT_DIR / "mychardev.ko"

    if not module.is_file():
        raise RuntimeError("mychardev.ko was not generated.")

    print(f"Kernel module ready: {module}")


# =================================================
# CHECK PYTHON FILES
# =================================================

def check_python_files():

    print("\n[5] Checking Python scripts...")

    python_files = [
        "sensor_emulator.py",
        "sensor_control.py",
    ]

    for filename in python_files:

        if not (PROJECT_DIR / filename).is_file():
            raise FileNotFoundError(filename)

    run_command(
        [
            sys.executable,
            "-m",
            "py_compile",
            *python_files,
        ],
        "Checking Python syntax"
    )


# =================================================
# VERIFY DOWNLOAD FILES
# =================================================

def verify_download_files():

    print("\n[6] Verifying all QEMU download files...")

    files = [
        "sensor_writer",
        "sensor_reader",
        "sensor_raw_write",
        "sensor_poll_reader",
        "sensor_poll_monitor",
        "sensor_burst_writer",

        "mychardev.ko",

        "sensor_emulator.py",
        "sensor_control.py",
    ]

    files.extend(SHELL_SCRIPTS.keys())

    missing = []

    for filename in files:

        path = PROJECT_DIR / filename

        if not path.is_file():
            missing.append(filename)
        else:
            print(f"OK: {filename}")

    if missing:
        raise RuntimeError(
            "Missing files: " + ", ".join(missing)
        )


# =================================================
# START HTTP SERVER
# =================================================

def start_http_server():

    print()
    print("=" * 60)
    print(" BUILD COMPLETED SUCCESSFULLY")
    print("=" * 60)

    print("\nFiles are ready for QEMU.")
    print("HTTP address: http://10.0.2.2:8000")
    print("\nStarting HTTP server...")
    print("Press Ctrl+C to stop.")
    print()

    subprocess.run(
        [
            sys.executable,
            "-m",
            "http.server",
            "8000",
            "--bind",
            "0.0.0.0",
        ],
        cwd=PROJECT_DIR,
        check=True
    )


# =================================================
# MAIN
# =================================================

def main():

    try:

        generate_shell_scripts()

        check_environment()

        compile_userspace()

        build_kernel_module()

        check_python_files()

        verify_download_files()

        start_http_server()

    except KeyboardInterrupt:

        print("\nInterrupted.")

    except subprocess.CalledProcessError as error:

        print("\nERROR: Build command failed.")
        print(f"Exit code: {error.returncode}")
        sys.exit(error.returncode)

    except (FileNotFoundError, RuntimeError, PermissionError) as error:

        print(f"\nERROR: {error}")
        sys.exit(1)


if __name__ == "__main__":
    main()#!/usr/bin/env python3

import os
import subprocess
import sys
from pathlib import Path


# -------------------------------------------------
# CONFIGURATION
# -------------------------------------------------

PROJECT_DIR = Path.home() / "embedded" / "mychardev"

CROSS_COMPILER = (
    Path.home()
    / "embedded"
    / "buildroot"
    / "output"
    / "host"
    / "bin"
    / "aarch64-buildroot-linux-gnu-gcc"
)

CFLAGS = [
    "-Wall",
    "-Wextra",
    "-O2",
]


# -------------------------------------------------
# HELPER FUNCTIONS
# -------------------------------------------------

def run_command(command, description):

    print()
    print("=" * 55)
    print(description)
    print("=" * 55)

    print("$", " ".join(map(str, command)))
    print()

    subprocess.run(
        command,
        cwd=PROJECT_DIR,
        check=True
    )


def compile_program(source, output):

    source_path = PROJECT_DIR / source

    if not source_path.is_file():
        raise FileNotFoundError(f"Source file not found: {source}")

    command = [
        str(CROSS_COMPILER),
        *CFLAGS,
        "-o",
        output,
        source,
    ]

    run_command(command, f"Compiling {source}")


# -------------------------------------------------
# 1. CHECK ENVIRONMENT
# -------------------------------------------------

def check_environment():

    print("\n[1] Checking build environment...")

    if not PROJECT_DIR.is_dir():
        raise FileNotFoundError(
            f"Project directory not found: {PROJECT_DIR}"
        )

    if not CROSS_COMPILER.is_file():
        raise FileNotFoundError(
            f"Cross compiler not found: {CROSS_COMPILER}"
        )

    if not os.access(CROSS_COMPILER, os.X_OK):
        raise PermissionError("Cross compiler is not executable.")

    print(f"Project directory: {PROJECT_DIR}")
    print(f"Cross compiler: {CROSS_COMPILER}")

    print("Environment OK.")


# -------------------------------------------------
# 2. COMPILE SENSOR PROGRAMS
# -------------------------------------------------

def compile_sensor_programs():

    print("\n[2] Compiling sensor programs...")

    programs = [
        ("sensor_writer.c", "sensor_writer"),
        ("sensor_reader.c", "sensor_reader"),
        ("sensor_raw_write.c", "sensor_raw_write"),
        ("sensor_poll_reader.c", "sensor_poll_reader"),
        ("sensor_poll_monitor.c", "sensor_poll_monitor"),
        ("sensor_burst_writer.c", "sensor_burst_writer"),
    ]

    for source, output in programs:
        compile_program(source, output)

# -------------------------------------------------
# 3. BUILD KERNEL MODULE
# -------------------------------------------------

def build_kernel_module():

    print("\n[4] Building kernel module...")

    run_command(
        ["make", "clean"],
        "Cleaning previous kernel module build"
    )

    run_command(
        ["make"],
        "Building mychardev.ko"
    )

    module_path = PROJECT_DIR / "mychardev.ko"

    if not module_path.is_file():
        raise RuntimeError("Kernel module was not generated.")

    print(f"Kernel module generated: {module_path}")


# -------------------------------------------------
# 4. CHECK PYTHON FILES
# -------------------------------------------------

def check_python_files():

    print("\n[5] Checking Python scripts...")

    python_files = [
        "sensor_emulator.py",
        "sensor_control.py",
    ]

    for filename in python_files:

        filepath = PROJECT_DIR / filename

        if not filepath.is_file():
            raise FileNotFoundError(
                f"Python file not found: {filename}"
            )

    run_command(
        [
            sys.executable,
            "-m",
            "py_compile",
            "sensor_emulator.py",
            "sensor_control.py",
        ],
        "Checking Python syntax"
    )

    print("Python scripts OK.")


# -------------------------------------------------
# 5. START HTTP SERVER
# -------------------------------------------------

def start_http_server():

    print()
    print("=" * 55)
    print(" BUILD COMPLETED SUCCESSFULLY")
    print("=" * 55)

    print("\nAvailable files for QEMU:")

    files = [
        "sensor_writer",
        "sensor_reader",
        "sensor_raw_write",
        "sensor_poll_reader",
        "sensor_poll_monitor",
        "sensor_burst_writer",
        "chardev_test",
        "chardev_poll_test",
        "mychardev.ko",
        "sensor_emulator.py",
        "sensor_control.py",
    ]

    for filename in files:
        print(f"  {filename}")

    print("\nStarting HTTP server...")
    print("Address: http://10.0.2.2:8000")
    print("Press Ctrl+C to stop the server.")
    print()

    subprocess.run(
        [
            sys.executable,
            "-m",
            "http.server",
            "8000",
            "--bind",
            "0.0.0.0",
        ],
        cwd=PROJECT_DIR,
        check=True
    )


# -------------------------------------------------
# MAIN
# -------------------------------------------------

def main():

    try:

        check_environment()

        compile_sensor_programs()

        build_kernel_module()

        check_python_files()

        start_http_server()

    except KeyboardInterrupt:

        print("\nBuild/server interrupted.")

    except subprocess.CalledProcessError as error:

        print()
        print("ERROR: Command failed.")
        print(f"Exit code: {error.returncode}")

        sys.exit(error.returncode)

    except (FileNotFoundError, PermissionError, RuntimeError) as error:

        print(f"\nERROR: {error}")

        sys.exit(1)


if __name__ == "__main__":
    main()
