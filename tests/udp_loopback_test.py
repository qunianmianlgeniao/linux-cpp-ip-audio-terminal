#!/usr/bin/env python3

import hashlib
import math
import socket
import struct
import subprocess
import sys
import tempfile
import time
import wave
from pathlib import Path

SAMPLE_RATE = 48_000
DURATION_SECONDS = 5
SAMPLE_COUNT = SAMPLE_RATE * DURATION_SECONDS
EXPECTED_PACKETS = 500


def create_input_wav(path: Path) -> None:
    amplitude = int(0.25 * 32767)
    pcm = bytearray()

    for index in range(SAMPLE_COUNT):
        sample = round(
            amplitude
            * math.sin(2.0 * math.pi * 440.0 * index / SAMPLE_RATE)
        )
        pcm.extend(struct.pack("<h", sample))

    with wave.open(str(path), "wb") as wav_file:
        wav_file.setnchannels(1)
        wav_file.setsampwidth(2)
        wav_file.setframerate(SAMPLE_RATE)
        wav_file.writeframes(pcm)


def find_available_udp_port() -> int:
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
        sock.bind(("127.0.0.1", 0))
        return sock.getsockname()[1]


def stop_process(process: subprocess.Popen) -> None:
    if process.poll() is None:
        process.terminate()
        try:
            process.wait(timeout=1)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()


def require_text(output: str, expected: str) -> None:
    if expected not in output:
        raise RuntimeError(f"Missing expected output: {expected}")


def main() -> int:
    if len(sys.argv) != 3:
        print(
            "Usage: udp_loopback_test.py "
            "<audio_receiver> <audio_sender>",
            file=sys.stderr,
        )
        return 2

    receiver_path = Path(sys.argv[1]).resolve()
    sender_path = Path(sys.argv[2]).resolve()

    if not receiver_path.is_file() or not sender_path.is_file():
        print("Sender or receiver executable is missing.", file=sys.stderr)
        return 1

    with tempfile.TemporaryDirectory(
        prefix="ip_audio_loopback_"
    ) as temporary_directory:
        temporary_path = Path(temporary_directory)
        input_path = temporary_path / "input.wav"
        output_path = temporary_path / "output.wav"

        create_input_wav(input_path)
        port = find_available_udp_port()

        receiver = subprocess.Popen(
            [str(receiver_path), str(port), str(output_path)],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
        )

        try:
            time.sleep(0.25)

            if receiver.poll() is not None:
                receiver_output, _ = receiver.communicate()
                print(receiver_output, file=sys.stderr)
                raise RuntimeError("Receiver exited before transmission.")

            sender_result = subprocess.run(
                [
                    str(sender_path),
                    "127.0.0.1",
                    str(port),
                    str(input_path),
                ],
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                text=True,
                timeout=15,
                check=False,
            )

            receiver_output, _ = receiver.communicate(timeout=5)
        finally:
            stop_process(receiver)

        print("=== SENDER ===")
        print(sender_result.stdout, end="")
        print("=== RECEIVER ===")
        print(receiver_output, end="")

        if sender_result.returncode != 0:
            raise RuntimeError(
                f"Sender exit code: {sender_result.returncode}"
            )

        if receiver.returncode != 0:
            raise RuntimeError(
                f"Receiver exit code: {receiver.returncode}"
            )

        require_text(
            sender_result.stdout,
            f"Packets sent: {EXPECTED_PACKETS}",
        )

        for expected in (
            "UDP datagrams received: 500",
            "Packets expected: 500",
            "Packets received: 500",
            "Packets lost: 0",
            "Packet loss: 0.00%",
            "Out-of-order: 0",
            "Duplicates: 0",
            "Invalid packets: 0",
            "Output WAV: 5.00 s",
        ):
            require_text(receiver_output, expected)

        input_bytes = input_path.read_bytes()
        output_bytes = output_path.read_bytes()

        if input_bytes != output_bytes:
            raise RuntimeError("Input and output WAV files differ.")

        digest = hashlib.sha256(input_bytes).hexdigest()

        with wave.open(str(output_path), "rb") as wav_file:
            metadata = (
                wav_file.getframerate(),
                wav_file.getnchannels(),
                wav_file.getsampwidth() * 8,
                wav_file.getnframes(),
            )

        expected_metadata = (48_000, 1, 16, 240_000)
        if metadata != expected_metadata:
            raise RuntimeError(
                f"Unexpected WAV metadata: {metadata}"
            )

        print(f"sha256={digest}")
        print("wav_byte_equal=YES")
        print("udp_loopback_round_trip=PASS")

    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except Exception as error:
        print(f"udp_loopback_round_trip=FAIL: {error}", file=sys.stderr)
        raise SystemExit(1)
