#!/usr/bin/env python3

import socket
import subprocess
import sys


PACKET_COUNT = 20


def fail(message, sender_output="", receiver_output=""):
    print(f"FAIL: {message}", file=sys.stderr)
    if sender_output:
        print("--- sender output ---", file=sys.stderr)
        print(sender_output, file=sys.stderr)
    if receiver_output:
        print("--- receiver output ---", file=sys.stderr)
        print(receiver_output, file=sys.stderr)
    raise SystemExit(1)


def choose_udp_port():
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
        sock.bind(("127.0.0.1", 0))
        return sock.getsockname()[1]


def stop_process(process):
    if process.poll() is not None:
        return
    process.terminate()
    try:
        process.wait(timeout=1)
    except subprocess.TimeoutExpired:
        process.kill()
        process.wait(timeout=1)


def main():
    if len(sys.argv) != 3:
        fail(
            "usage: realtime_null_loopback_test.py "
            "<receiver> <sender>"
        )

    receiver_path, sender_path = sys.argv[1:]
    port = choose_udp_port()

    receiver = subprocess.Popen(
        [receiver_path, str(port), "null"],
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        bufsize=1,
    )

    sender_output = ""
    receiver_output = ""

    try:
        if receiver.stdout is None:
            fail("receiver stdout pipe was not created")

        ready_line = receiver.stdout.readline()
        receiver_output += ready_line

        if not ready_line.startswith("Listening on UDP port "):
            receiver_output += receiver.stdout.read()
            fail(
                "receiver did not report readiness",
                receiver_output=receiver_output,
            )

        sender = subprocess.run(
            [
                sender_path,
                "127.0.0.1",
                str(port),
                "null",
                str(PACKET_COUNT),
            ],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            timeout=5,
            check=False,
        )
        sender_output = sender.stdout

        if sender.returncode != 0:
            fail(
                f"sender exited with {sender.returncode}",
                sender_output=sender_output,
                receiver_output=receiver_output,
            )

        remaining_output, _ = receiver.communicate(timeout=5)
        receiver_output += remaining_output
    except subprocess.TimeoutExpired:
        fail(
            "realtime loopback timed out",
            sender_output=sender_output,
            receiver_output=receiver_output,
        )
    finally:
        stop_process(receiver)

    if receiver.returncode != 0:
        fail(
            f"receiver exited with {receiver.returncode}",
            sender_output=sender_output,
            receiver_output=receiver_output,
        )

    sender_expectations = [
        "Capture device: null",
        f"Packets sent: {PACKET_COUNT}",
        "PCM bytes per packet: 960",
    ]
    receiver_expectations = [
        "Playback device: null",
        f"Packets played: {PACKET_COUNT}",
        "Packets lost: 0",
        "Packet loss: 0.00%",
        "Out-of-order: 0",
        "Duplicates: 0",
        "Invalid packets: 0",
        "Termination: LAST_PACKET",
    ]

    for expected in sender_expectations:
        if expected not in sender_output:
            fail(
                f"missing sender output: {expected}",
                sender_output=sender_output,
                receiver_output=receiver_output,
            )

    for expected in receiver_expectations:
        if expected not in receiver_output:
            fail(
                f"missing receiver output: {expected}",
                sender_output=sender_output,
                receiver_output=receiver_output,
            )

    print(sender_output, end="")
    print(receiver_output, end="")
    print("Realtime ALSA null UDP loopback passed")


if __name__ == "__main__":
    main()
