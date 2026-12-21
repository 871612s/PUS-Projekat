#!/usr/bin/env python3

from decimal import Decimal, InvalidOperation, ROUND_HALF_UP
import errno
import mmap
import os
import signal
import socket
import socketserver
import stat
import struct
import threading
import time


# ---------------------------------------------------------
# CONFIGURATION
# ---------------------------------------------------------

SOCKET_PATH = "/tmp/sensor_emulator.sock"
SHARED_MEMORY_PATH = "/dev/shm/tempsensor_shm"
SHARED_MEMORY_SIZE = 4096

INT32_MIN = -2147483648
INT32_MAX = 2147483647
INITIAL_TEMPERATURE_MILLICELSIUS = 25000

# Shared-memory protocol
SHARED_MAGIC = 0x54454D50
SHARED_VERSION = 1

MAGIC_OFFSET = 0x00
VERSION_OFFSET = 0x04
SEQUENCE_OFFSET = 0x08
TEMPERATURE_OFFSET = 0x0C

UINT32_MASK = 0xFFFFFFFF


# ---------------------------------------------------------
# SHARED MEMORY
# ---------------------------------------------------------

class SharedMemorySensor:

    def __init__(self):
        self.lock = threading.Lock()
        self.fd = None
        self.memory = None

        try:
            # Open the existing 4 KiB backing file.
            # Do not create or truncate it here.
            self.fd = os.open(
                SHARED_MEMORY_PATH,
                os.O_RDWR | os.O_CLOEXEC
            )

            actual_size = os.fstat(self.fd).st_size

            if actual_size != SHARED_MEMORY_SIZE:
                raise RuntimeError(
                    f"Shared memory has size {actual_size}; "
                    f"expected {SHARED_MEMORY_SIZE} bytes"
                )

            # Map the shared-memory file.
            self.memory = mmap.mmap(
                self.fd,
                SHARED_MEMORY_SIZE,
                access=mmap.ACCESS_WRITE
            )

            self.initialize_if_needed()

        except Exception:
            self.close()
            raise

    def close(self):

        if self.memory is not None:
            self.memory.close()
            self.memory = None

        if self.fd is not None:
            os.close(self.fd)
            self.fd = None

    # -----------------------------------------------------
    # Basic memory access
    # -----------------------------------------------------

    def read_u32(self, offset):

        return struct.unpack_from(
            "<I",
            self.memory,
            offset
        )[0]

    def read_s32(self, offset):

        return struct.unpack_from(
            "<i",
            self.memory,
            offset
        )[0]

    # -----------------------------------------------------
    # Initialization
    # -----------------------------------------------------

    def initialize_region(self):

        # Clear all 4096 bytes.
        self.memory[:] = b"\x00" * SHARED_MEMORY_SIZE

        # Mark update in progress.
        struct.pack_into(
            "<I",
            self.memory,
            SEQUENCE_OFFSET,
            1
        )

        # Initial temperature: 25 C = 25000 mC.
        struct.pack_into(
            "<i",
            self.memory,
            TEMPERATURE_OFFSET,
            INITIAL_TEMPERATURE_MILLICELSIUS
        )

        struct.pack_into(
            "<I",
            self.memory,
            VERSION_OFFSET,
            SHARED_VERSION
        )

        struct.pack_into(
            "<I",
            self.memory,
            MAGIC_OFFSET,
            SHARED_MAGIC
        )

        # Publish completed initialization.
        struct.pack_into(
            "<I",
            self.memory,
            SEQUENCE_OFFSET,
            2
        )

    def initialize_if_needed(self):

        with self.lock:

            magic = self.read_u32(MAGIC_OFFSET)
            version = self.read_u32(VERSION_OFFSET)

            # Initialize only if the region is invalid.
            if magic != SHARED_MAGIC or version != SHARED_VERSION:
                self.initialize_region()
                return

            sequence = self.read_u32(SEQUENCE_OFFSET)

            # Recover if the previous producer stopped
            # during an update.
            if sequence & 1:

                sequence = (sequence + 1) & UINT32_MASK

                struct.pack_into(
                    "<I",
                    self.memory,
                    SEQUENCE_OFFSET,
                    sequence
                )

    # -----------------------------------------------------
    # Consistent shared-memory read
    # -----------------------------------------------------

    def read_snapshot(self):

        for _ in range(1000):

            sequence_before = self.read_u32(
                SEQUENCE_OFFSET
            )

            # Odd sequence means update in progress.
            if sequence_before & 1:
                time.sleep(0.0001)
                continue

            temperature = self.read_s32(
                TEMPERATURE_OFFSET
            )

            sequence_after = self.read_u32(
                SEQUENCE_OFFSET
            )

            # Accept only an unchanged, even sequence.
            if (
                sequence_before == sequence_after
                and not (sequence_after & 1)
            ):
                return sequence_after, temperature

        raise RuntimeError(
            "Could not read a consistent shared-memory sample"
        )

    # -----------------------------------------------------
    # GET temperature
    # -----------------------------------------------------

    def get_temperature(self):

        with self.lock:

            _sequence, temperature = self.read_snapshot()

            return temperature

    # -----------------------------------------------------
    # SET temperature
    # -----------------------------------------------------

    def set_temperature(self, new_temperature):

        # Shared memory uses signed 32-bit temperature.
        if not INT32_MIN <= new_temperature <= INT32_MAX:
            raise ValueError(
                "Temperature cannot be represented as signed 32-bit millidegrees"
            )

        with self.lock:

            sequence, _old_temperature = self.read_snapshot()

            # Step 1: mark update in progress.
            odd_sequence = (sequence + 1) & UINT32_MASK

            # Step 2: calculate completed sequence.
            even_sequence = (sequence + 2) & UINT32_MASK

            struct.pack_into(
                "<I",
                self.memory,
                SEQUENCE_OFFSET,
                odd_sequence
            )

            # Step 3: write new temperature.
            struct.pack_into(
                "<i",
                self.memory,
                TEMPERATURE_OFFSET,
                new_temperature
            )

            # Step 4: publish completed update.
            struct.pack_into(
                "<I",
                self.memory,
                SEQUENCE_OFFSET,
                even_sequence
            )

    # -----------------------------------------------------
    # RESET entire shared memory region
    # -----------------------------------------------------
    def reset(self):
        with self.lock:
            self.initialize_region()


# ---------------------------------------------------------
# TEMPERATURE CONVERSION
# ---------------------------------------------------------

def parse_temperature(text):

    try:
        value = Decimal(text)

    except (InvalidOperation, ValueError):
        raise ValueError(
            "Temperature must be a number"
        ) from None

    if not value.is_finite():
        raise ValueError(
            "Temperature must be finite"
        )

    millicelsius = int(
        (value * Decimal(1000)).to_integral_value(
            rounding=ROUND_HALF_UP
        )
    )

    if not INT32_MIN <= millicelsius <= INT32_MAX:
        raise ValueError(
            "Temperature cannot be represented as signed 32-bit millidegrees"
        )

    return millicelsius


def format_temperature(millicelsius):

    sign = "-" if millicelsius < 0 else ""

    whole, fraction = divmod(
        abs(millicelsius),
        1000
    )

    return f"{sign}{whole}.{fraction:03d}"


# ---------------------------------------------------------
# UNIX SOCKET SERVER
# ---------------------------------------------------------

class SensorRequestHandler(socketserver.StreamRequestHandler):

    def handle(self):

        raw_request = self.rfile.readline(128)

        if not raw_request:
            return

        try:
            request = raw_request.decode("ascii").strip()

        except UnicodeDecodeError:
            self.wfile.write(
                b"ERROR Invalid encoding\n"
            )
            return

        parts = request.split()

        # GET
        if len(parts) == 1 and parts[0].upper() == "GET":

            try:
                temperature = (
                    self.server.sensor.get_temperature()
                )

            except RuntimeError as error:
                response = (
                    f"ERROR Shared-memory read failed: {error}\n"
                )

            else:
                response = (
                    f"TEMP {format_temperature(temperature)}\n"
                )

        # SET
        elif len(parts) == 2 and parts[0].upper() == "SET":

            try:
                temperature = parse_temperature(parts[1])

                self.server.sensor.set_temperature(
                    temperature
                )

            except ValueError as error:
                response = f"ERROR {error}\n"

            except RuntimeError as error:
                response = (
                    f"ERROR Shared-memory write failed: {error}\n"
                )

            else:
                response = "OK\n"

        # RESET
        elif len(parts) == 1 and parts[0].upper() == "RESET":
            try:
                self.server.sensor.reset()
            except RuntimeError as error:
                response = (
                    f"ERROR Shared-memory reset failed: {error}\n"
                )
            else:
                response = "OK\n"

        else:
            response = "ERROR Invalid command\n"

        self.wfile.write(
            response.encode("ascii")
        )


class SensorServer(
    socketserver.ThreadingMixIn,
    socketserver.UnixStreamServer
):

    daemon_threads = True
    allow_reuse_address = True

    def __init__(self, socket_path, sensor):

        self.sensor = sensor

        super().__init__(
            socket_path,
            SensorRequestHandler
        )


# ---------------------------------------------------------
# SOCKET MANAGEMENT
# ---------------------------------------------------------

def prepare_socket_path():

    if not os.path.lexists(SOCKET_PATH):
        return

    # Do not remove an arbitrary file.
    if not stat.S_ISSOCK(os.lstat(SOCKET_PATH).st_mode):
        raise RuntimeError(
            f"{SOCKET_PATH} exists and is not a Unix socket"
        )

    # Check whether another producer is already running.
    with socket.socket(
        socket.AF_UNIX,
        socket.SOCK_STREAM
    ) as probe:

        probe.settimeout(0.25)

        try:
            probe.connect(SOCKET_PATH)

        except FileNotFoundError:
            return

        except OSError as error:

            if error.errno in (
                errno.ECONNREFUSED,
                errno.ENOENT
            ):
                try:
                    os.unlink(SOCKET_PATH)
                except FileNotFoundError:
                    pass

                return

            raise RuntimeError(
                f"Cannot check existing socket: {error}"
            ) from error

        else:
            raise RuntimeError(
                "Sensor producer is already running"
            )


# ---------------------------------------------------------
# MAIN
# ---------------------------------------------------------

def main():

    try:
        prepare_socket_path()

    except (OSError, RuntimeError) as error:
        print(f"ERROR: {error}")
        return 1

    try:
        sensor = SharedMemorySensor()

    except (OSError, RuntimeError) as error:

        print(f"ERROR: {error}")

        print("Create the backing file first with:")
        print(
            f"  truncate -s {SHARED_MEMORY_SIZE} "
            f"{SHARED_MEMORY_PATH}"
        )

        return 1

    try:
        server = SensorServer(
            SOCKET_PATH,
            sensor
        )

        os.chmod(
            SOCKET_PATH,
            0o600
        )

    except OSError as error:

        sensor.close()

        print(
            f"ERROR: Cannot create control socket: {error}"
        )

        return 1

    print(
        "Temperature sensor shared-memory producer started.",
        flush=True
    )

    print(
        f"Shared memory: {SHARED_MEMORY_PATH} "
        f"({SHARED_MEMORY_SIZE} bytes)",
        flush=True
    )

    print(
        f"Control socket: {SOCKET_PATH}",
        flush=True
    )

    print(
        "Current temperature: "
        + format_temperature(sensor.get_temperature())
        + " C",
        flush=True
    )

    # Allow clean shutdown using SIGTERM.
    def request_shutdown(_signum, _frame):

        threading.Thread(
            target=server.shutdown,
            daemon=True
        ).start()

    signal.signal(
        signal.SIGTERM,
        request_shutdown
    )

    try:
        server.serve_forever(
            poll_interval=0.2
        )

    except KeyboardInterrupt:
        print(
            "\nStopping temperature sensor producer...",
            flush=True
        )

    finally:

        server.server_close()
        sensor.close()

        try:
            os.unlink(SOCKET_PATH)

        except FileNotFoundError:
            pass

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
