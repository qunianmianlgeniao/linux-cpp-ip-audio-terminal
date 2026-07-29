#include "ip_audio/alsa_pcm.hpp"
#include "ip_audio/packet.hpp"
#include "ip_audio/wav.hpp"

#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <iomanip>
#include <iostream>

namespace
{

inline constexpr std::uint32_t kMaxPackets = 360000U;
inline constexpr std::uint32_t kFrameDurationMilliseconds = 10U;

static_assert(
    ip_audio::kSampleRate *
        kFrameDurationMilliseconds /
        1000U ==
    ip_audio::kSamplesPerFrame);

class SocketHandle
{
public:
    explicit SocketHandle(const int fd) noexcept
        : fd_(fd)
    {
    }

    ~SocketHandle()
    {
        if (fd_ >= 0)
        {
            ::close(fd_);
        }
    }

    SocketHandle(const SocketHandle&) = delete;
    SocketHandle& operator=(const SocketHandle&) = delete;

    int get() const noexcept
    {
        return fd_;
    }

private:
    int fd_;
};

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

bool parse_packet_count(
    const char* text,
    std::uint32_t& packet_count)
{
    if (text == nullptr || *text == '\0' || *text == '-')
    {
        return false;
    }

    char* end = nullptr;
    errno = 0;
    const unsigned long value = std::strtoul(text, &end, 10);

    if (errno != 0 || end == text || *end != '\0' ||
        value == 0UL || value > kMaxPackets)
    {
        return false;
    }

    packet_count = static_cast<std::uint32_t>(value);
    return true;
}

}  // namespace

int main(int argc, char* argv[])
{
    if (argc != 5)
    {
        std::cerr
            << "Usage: " << argv[0]
            << " <destination_ipv4> <port>"
            << " <capture_device> <packet_count>\n";
        return 2;
    }

    std::uint16_t port = 0U;
    if (!parse_port(argv[2], port))
    {
        std::cerr << "Invalid UDP port: " << argv[2] << '\n';
        return 2;
    }

    std::uint32_t packet_count = 0U;
    if (!parse_packet_count(argv[4], packet_count))
    {
        std::cerr
            << "Invalid packet count: " << argv[4]
            << " (expected 1-" << kMaxPackets << ")\n";
        return 2;
    }

    in_addr destination_ipv4{};
    if (::inet_pton(AF_INET, argv[1], &destination_ipv4) != 1)
    {
        std::cerr
            << "Invalid destination IPv4 address: "
            << argv[1] << '\n';
        return 2;
    }

    const int socket_fd = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (socket_fd < 0)
    {
        std::cerr
            << "socket failed: "
            << std::strerror(errno) << '\n';
        return 1;
    }

    SocketHandle socket(socket_fd);

    sockaddr_in destination{};
    destination.sin_family = AF_INET;
    destination.sin_port = htons(port);
    destination.sin_addr = destination_ipv4;

    try
    {
        ip_audio::PcmConfig config{};
        config.sample_rate = ip_audio::kSampleRate;
        config.channels = ip_audio::kChannelCount;

        ip_audio::AlsaPcm capture(
            argv[3],
            ip_audio::PcmDirection::Capture,
            config);

        std::array<
            std::int16_t,
            ip_audio::kSamplesPerFrame> samples{};

        std::array<
            std::uint8_t,
            ip_audio::kDatagramBytes> datagram{};

        for (std::uint32_t sequence = 0U;
             sequence < packet_count;
             ++sequence)
        {
            capture.read_frames(
                samples.data(),
                samples.size());

            ip_audio::PacketHeader header;
            header.sequence = sequence;
            header.timestamp_samples =
                sequence *
                static_cast<std::uint32_t>(
                    ip_audio::kSamplesPerFrame);
            header.payload_size =
                static_cast<std::uint16_t>(
                    ip_audio::kPcmBytesPerFrame);
            header.flags =
                sequence + 1U == packet_count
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
                samples.data(),
                ip_audio::kPcmBytesPerFrame);

            ssize_t sent = -1;

            do
            {
                sent = ::sendto(
                    socket.get(),
                    datagram.data(),
                    datagram.size(),
                    0,
                    reinterpret_cast<const sockaddr*>(
                        &destination),
                    sizeof(destination));
            }
            while (sent < 0 && errno == EINTR);

            if (sent < 0 ||
                static_cast<std::size_t>(sent) !=
                    datagram.size())
            {
                std::cerr
                    << "sendto failed at sequence "
                    << sequence << ": "
                    << std::strerror(errno) << '\n';
                return 1;
            }
        }

        const double duration_seconds =
            static_cast<double>(packet_count) *
            static_cast<double>(kFrameDurationMilliseconds) /
            1000.0;

        std::cout << std::fixed << std::setprecision(2);
        std::cout << "Capture device: " << argv[3] << '\n';
        std::cout << "Capture duration: "
                  << duration_seconds << " s\n";
        std::cout << "Frame duration: "
                  << kFrameDurationMilliseconds << " ms\n";
        std::cout << "PCM bytes per packet: "
                  << ip_audio::kPcmBytesPerFrame << '\n';
        std::cout << "Packets sent: "
                  << packet_count << '\n';
        std::cout << "Destination: "
                  << argv[1] << ':' << port << '\n';
    }
    catch (const std::exception& error)
    {
        std::cerr
            << "Realtime capture failed: "
            << error.what() << '\n';
        return 1;
    }

    return 0;
}
