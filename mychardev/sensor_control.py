#!/usr/bin/env python3

import socket
import sys


SOCKET_PATH = "/tmp/sensor_emulator.sock"


def send_command(command):

    try:

        with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as client:

            client.connect(SOCKET_PATH)

            client.sendall((command + "\n").encode("ascii"))

            response = client.makefile("r").readline()

            print(response.strip())

    except FileNotFoundError:

        print("ERROR: Sensor emulator is not running.")

    except ConnectionRefusedError:

        print("ERROR: Cannot connect to sensor emulator.")


def main():

    if len(sys.argv) < 2:

        print("Usage:")
        print("  sensor_control.py get")
        print("  sensor_control.py set <temperature>")

        return

    command = sys.argv[1]

    if command == "get" and len(sys.argv) == 2:

        send_command("GET")

    elif command == "set" and len(sys.argv) == 3:

        send_command(f"SET {sys.argv[2]}")

    else:

        print("Invalid command.")


if __name__ == "__main__":
    main()