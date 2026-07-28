# Linux C++ IP Audio Terminal

A Linux C++17 UDP audio transmission project built with POSIX Socket and CMake.

## Current MVP target

- Input: 48 kHz, 16-bit, mono PCM WAV
- Frame duration: 10 ms
- PCM payload: 960 bytes per packet
- Transport: one audio frame per UDP datagram
- Demo duration: 5 seconds, 500 UDP packets
