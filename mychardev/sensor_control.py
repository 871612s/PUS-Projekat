#!/usr/bin/env python3

import socket
import sys

SOCKET_PATH = "/tmp/sensor_emulator.sock"


def send_command(command):

    try:

        with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as client:

            client.connect(SOCKET_PATH)

            client.sendall((command + "\n").encode("ascii"))

            response = client.makefile("r").readline().strip()

            print(response)

            if response.startswith("ERROR"):
                return 1

            return 0

    except FileNotFoundError:

        print("ERROR: Sensor emulator is not running.")
        return 1

    except ConnectionRefusedError:

        print("ERROR: Cannot connect to sensor emulator.")
        return 1

    except OSError as error:

        print(f"ERROR: {error}")
        return 1


def main():

    if len(sys.argv) < 2:

        print("Usage:")
        print("  sensor_control.py get")
        print("  sensor_control.py set <temperature>")

        return 1

    command = sys.argv[1]

    if command == "get" and len(sys.argv) == 2:

        return send_command("GET")

    elif command == "set" and len(sys.argv) == 3:

        return send_command(f"SET {sys.argv[2]}")

    else:

        print("Invalid command.")
        return 1


if __name__ == "__main__":
    sys.exit(main())
    