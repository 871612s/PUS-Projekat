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

