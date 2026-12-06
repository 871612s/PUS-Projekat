#!/usr/bin/env python3

import errno
import math
import os
import socketserver
import struct
import threading


SOCKET_PATH = "/tmp/sensor_emulator.sock"
DEVICE_PATH = "/dev/tempsensor"

MIN_TEMPERATURE = -40.0
MAX_TEMPERATURE = 125.0


class TemperatureSensor:

    def __init__(self):
        self.temperature_millicelsius = 25000
        self.lock = threading.Lock()

    def write_to_driver(self, temperature_millicelsius):

        payload = struct.pack("<i", temperature_millicelsius)

        fd = os.open(DEVICE_PATH, os.O_WRONLY)

        try:

            written = os.write(fd, payload)

            if written != len(payload):
                raise OSError(
                    errno.EIO,
                    "Incomplete temperature write"
                )

        finally:
            os.close(fd)

    def initialize(self):

        with self.lock:
            self.write_to_driver(self.temperature_millicelsius)

    def get_temperature(self):

        with self.lock:
            return self.temperature_millicelsius / 1000.0

    def set_temperature(self, temperature):

        if not math.isfinite(temperature):
            return False

        if temperature < MIN_TEMPERATURE:
            return False

        if temperature > MAX_TEMPERATURE:
            return False

        new_temperature = round(temperature * 1000)

        with self.lock:

            self.write_to_driver(new_temperature)

            self.temperature_millicelsius = new_temperature

        return True


class SensorRequestHandler(socketserver.StreamRequestHandler):

    def handle(self):

        raw_request = self.rfile.readline(128)

        try:
            request = raw_request.decode("ascii").strip()

        except UnicodeDecodeError:
            self.wfile.write(b"ERROR Invalid encoding\n")
            return

        parts = request.split()

        if len(parts) == 1 and parts[0] == "GET":

            temperature = self.server.sensor.get_temperature()

            response = f"TEMP {temperature:.3f}\n"

        elif len(parts) == 2 and parts[0] == "SET":

            try:
                temperature = float(parts[1])

            except ValueError:
                response = "ERROR Invalid temperature\n"

            else:

                try:
                    accepted = self.server.sensor.set_temperature(
                        temperature
                    )

                except OSError as error:

                    response = f"ERROR Driver communication failed: {error}\n"

                else:

                    if accepted:
                        response = "OK\n"

                    else:
                        response = "ERROR Temperature out of range\n"

        else:

            response = "ERROR Invalid command\n"

        self.wfile.write(response.encode("ascii"))


class SensorServer(
    socketserver.ThreadingMixIn,
    socketserver.UnixStreamServer
):

    daemon_threads = True

    def __init__(self, socket_path, sensor):

        self.sensor = sensor

        super().__init__(socket_path, SensorRequestHandler)


def main():

    if os.path.exists(SOCKET_PATH):
        os.unlink(SOCKET_PATH)

    sensor = TemperatureSensor()

    try:
        sensor.initialize()

    except OSError as error:

        print(f"ERROR: Cannot initialize sensor driver: {error}")
        return

    server = SensorServer(SOCKET_PATH, sensor)

    print("Temperature sensor emulator started.")
    print(f"Socket: {SOCKET_PATH}")
    print(f"Driver: {DEVICE_PATH}")
    print(f"Initial temperature: {sensor.get_temperature():.3f} C")

    try:

        server.serve_forever()

    except KeyboardInterrupt:

        print("\nStopping sensor emulator...")

    finally:

        server.server_close()

        if os.path.exists(SOCKET_PATH):
            os.unlink(SOCKET_PATH)


if __name__ == "__main__":
    main()