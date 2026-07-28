#!/usr/bin/env python3

import socket
import struct
import subprocess
import sys
import tempfile
import time
import wave
from pathlib import Path

MAGIC = 0x41554450
VERSION = 1
FLAG_LAST = 0x01
SAMPLE_RATE = 48_000
SAMPLES_PER_FRAME = 480


def pcm_frame(value: int) -> bytes:
    return struct.pack("<h", value) * SAMPLES_PER_FRAME


def packet(sequence: int, value: int, last: bool = False) -> bytes:
    payload = pcm_frame(value)
    flags = FLAG_LAST if last else 0

    header = struct.pack(
        "!IIIHBB",
        MAGIC,
        sequence,
        sequence * SAMPLES_PER_FRAME,
        len(payload),
        VERSION,
        flags,
    )
    return header + payload


def available_port() -> int:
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
        raise RuntimeError(f"Missing receiver output: {expected}")


def run_receiver(
    receiver_path: Path,
    datagrams: list[bytes],
    timeout_seconds: float,
):
    with tempfile.TemporaryDirectory(
        prefix="receiver_robustness_"
    ) as temporary_directory:
        output_path = Path(temporary_directory) / "output.wav"
        port = available_port()

        receiver = subprocess.Popen(
            [str(receiver_path), str(port), str(output_path)],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
        )

        try:
            time.sleep(0.25)

            if receiver.poll() is not None:
                early_output, _ = receiver.communicate()
                raise RuntimeError(
                    f"Receiver exited before injection:\n{early_output}"
                )

            with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
                for datagram in datagrams:
                    sock.sendto(datagram, ("127.0.0.1", port))

            try:
                receiver_output, _ = receiver.communicate(
                    timeout=timeout_seconds
                )
            except subprocess.TimeoutExpired as error:
                raise RuntimeError(
                    "Receiver did not exit after the LAST packet was lost."
                ) from error
        finally:
            stop_process(receiver)

        if not output_path.is_file():
            raise RuntimeError("Receiver did not create an output WAV.")

        with wave.open(str(output_path), "rb") as wav_file:
            metadata = (
                wav_file.getframerate(),
                wav_file.getnchannels(),
                wav_file.getsampwidth() * 8,
                wav_file.getnframes(),
            )
            pcm = wav_file.readframes(wav_file.getnframes())

        return receiver.returncode, receiver_output, metadata, pcm


def test_mixed_faults(receiver_path: Path) -> None:
    datagrams = [
        packet(0, 100),
        packet(2, 300),
        packet(2, 300),       # 重复包
        b"bad",                # 非法短包
        packet(1, 200),       # 乱序到达
        packet(4, 500, True), # 序号 3 丢失
    ]

    code, output, metadata, pcm = run_receiver(
        receiver_path, datagrams, 2.0
    )

    print("=== MIXED FAULTS ===")
    print(output, end="")

    if code != 0:
        raise RuntimeError(f"Mixed-fault receiver exit code: {code}")

    for expected in (
        "UDP datagrams received: 6",
        "Packets expected: 5",
        "Packets received: 4",
        "Packets lost: 1",
        "Packet loss: 20.00%",
        "Out-of-order: 1",
        "Duplicates: 1",
        "Invalid packets: 1",
        "Output WAV: 0.05 s",
    ):
        require_text(output, expected)

    if metadata != (48_000, 1, 16, 2_400):
        raise RuntimeError(f"Unexpected mixed-fault metadata: {metadata}")

    expected_pcm = (
        pcm_frame(100)
        + pcm_frame(200)
        + pcm_frame(300)
        + pcm_frame(0)
        + pcm_frame(500)
    )

    if pcm != expected_pcm:
        raise RuntimeError("Mixed-fault WAV reconstruction is incorrect.")

    print("mixed_fault_injection=PASS")


def test_missing_last(receiver_path: Path) -> None:
    datagrams = [
        packet(0, 100),
        packet(1, 200),
        # 故意不发送 LAST 包
    ]

    code, output, metadata, pcm = run_receiver(
        receiver_path, datagrams, 2.5
    )

    print("=== MISSING LAST ===")
    print(output, end="")

    # 修复后约定：写出已收到的数据，并以 3 表示流不完整。
    if code != 3:
        raise RuntimeError(
            f"Expected incomplete-stream exit code 3, got {code}"
        )

    require_text(output, "Termination: IDLE_TIMEOUT")

    if metadata != (48_000, 1, 16, 960):
        raise RuntimeError(f"Unexpected timeout metadata: {metadata}")

    if pcm != pcm_frame(100) + pcm_frame(200):
        raise RuntimeError("Timeout WAV reconstruction is incorrect.")

    print("last_packet_loss_timeout=PASS")


def main() -> int:
    if len(sys.argv) != 2:
        print(
            "Usage: receiver_robustness_test.py <audio_receiver>",
            file=sys.stderr,
        )
        return 2

    receiver_path = Path(sys.argv[1]).resolve()
    if not receiver_path.is_file():
        raise RuntimeError("Receiver executable is missing.")

    test_mixed_faults(receiver_path)
    test_missing_last(receiver_path)

    print("receiver_protocol_robustness=PASS")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except Exception as error:
        print(f"receiver_protocol_robustness=FAIL: {error}", file=sys.stderr)
        raise SystemExit(1)
