#include "ip_audio/packet.hpp"
#include "ip_audio/wav.hpp"

#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <thread>
#include <vector>

namespace
{

inline constexpr std::uint32_t kMaxPackets = 360000U;
inline constexpr std::uint32_t kFrameDurationMilliseconds = 10U;

static_assert(
    ip_audio::kSampleRate *
        kFrameDurationMilliseconds /
        1000U ==
    ip_audio::kSamplesPerFrame);

bool parse_port(const char* text, std::uint16_t& port)
{
    if (text == nullptr || *text == '\0')
    {
        return false;
    }

    char* end = nullptr;
    errno = 0;
    const long value = std::strtol(text, &end, 10);

    if (errno != 0 || end == text || *end != '\0' ||
        value < 1L || value > 65535L)
    {
        return false;
    }

    port = static_cast<std::uint16_t>(value);
    return true;
}

}  // namespace

int main(int argc, char* argv[])
{
    if (argc != 4)
    {
        std::cerr
            << "Usage: " << argv[0]
            << " <destination_ipv4> <port> <input.wav>\n";
        return 2;
    }

    std::uint16_t port = 0U;
    if (!parse_port(argv[2], port))
    {
        std::cerr << "Invalid UDP port: " << argv[2] << '\n';
        return 2;
    }

    in_addr destination_ipv4{};
    if (::inet_pton(
            AF_INET,
            argv[1],
            &destination_ipv4) != 1)
    {
        std::cerr
            << "Invalid destination IPv4 address: "
            << argv[1] << '\n';
        return 2;
    }

    std::vector<std::uint8_t> pcm_data;
    if (!ip_audio::read_pcm16_mono_wav(argv[3], pcm_data))
    {
        std::cerr
            << "Failed to read WAV file. Expected "
            << "48 kHz, 16-bit PCM, mono: "
            << argv[3] << '\n';
        return 1;
    }

    const std::size_t packet_count =
        (pcm_data.size() +
         ip_audio::kPcmBytesPerFrame - 1U) /
        ip_audio::kPcmBytesPerFrame;

    if (packet_count == 0U ||
        packet_count > kMaxPackets)
    {
        std::cerr
            << "Unsupported packet count: "
            << packet_count << '\n';
        return 1;
    }

    const int socket_fd = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (socket_fd < 0)
    {
        std::cerr
            << "socket failed: "
            << std::strerror(errno) << '\n';
        return 1;
    }

    sockaddr_in destination{};
    destination.sin_family = AF_INET;
    destination.sin_port = htons(port);
    destination.sin_addr = destination_ipv4;

    std::array<std::uint8_t, ip_audio::kDatagramBytes> datagram{};
    std::uint64_t packets_sent = 0U;

    const auto transmission_start =
        std::chrono::steady_clock::now();

    for (std::size_t sequence = 0U;
         sequence < packet_count;
         ++sequence)
    {
        const std::size_t pcm_offset =
            sequence * ip_audio::kPcmBytesPerFrame;

        const std::size_t payload_size =
            std::min(
                ip_audio::kPcmBytesPerFrame,
                pcm_data.size() - pcm_offset);

        const bool is_last =
            sequence + 1U == packet_count;

        ip_audio::PacketHeader header;
        header.sequence =
            static_cast<std::uint32_t>(sequence);
        header.timestamp_samples =
            header.sequence *
            static_cast<std::uint32_t>(
                ip_audio::kSamplesPerFrame);
        header.payload_size =
            static_cast<std::uint16_t>(payload_size);
        header.flags =
            is_last
                ? ip_audio::kFlagLastPacket
                : 0U;

        const auto serialized_header =
            ip_audio::serialize_header(header);

        std::memcpy(
            datagram.data(),
            serialized_header.data(),
            serialized_header.size());

        std::memcpy(
            datagram.data() + ip_audio::kHeaderSize,
            pcm_data.data() + pcm_offset,
            payload_size);

        const std::size_t datagram_size =
            ip_audio::kHeaderSize + payload_size;

        ssize_t sent = -1;

        do
        {
            sent = ::sendto(
                socket_fd,
                datagram.data(),
                datagram_size,
                0,
                reinterpret_cast<const sockaddr*>(
                    &destination),
                sizeof(destination));
        }
        while (sent < 0 && errno == EINTR);

        if (sent < 0 ||
            static_cast<std::size_t>(sent) != datagram_size)
        {
            std::cerr
                << "sendto failed at sequence "
                << sequence << ": "
                << std::strerror(errno) << '\n';
            ::close(socket_fd);
            return 1;
        }

        ++packets_sent;

        if (!is_last)
        {
            const auto next_deadline =
                transmission_start +
                std::chrono::milliseconds(
                    static_cast<std::int64_t>(
                        (sequence + 1U) *
                        kFrameDurationMilliseconds));

            std::this_thread::sleep_until(next_deadline);
        }
    }

    ::close(socket_fd);

    const double duration_seconds =
        static_cast<double>(pcm_data.size()) /
        static_cast<double>(
            ip_audio::kSampleRate *
            ip_audio::kChannelCount *
            (ip_audio::kBitsPerSample / 8U));

    std::cout << std::fixed << std::setprecision(2);
    std::cout << "Source WAV: "
              << duration_seconds << " s\n";
    std::cout << "Frame duration: "
              << kFrameDurationMilliseconds << " ms\n";
    std::cout << "PCM bytes per packet: "
              << ip_audio::kPcmBytesPerFrame << '\n';
    std::cout << "Packets sent: "
              << packets_sent << '\n';
    std::cout << "Destination: "
              << argv[1] << ':' << port << '\n';

    return 0;
}
