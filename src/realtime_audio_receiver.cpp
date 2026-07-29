#include "ip_audio/alsa_pcm.hpp"
#include "ip_audio/packet.hpp"
#include "ip_audio/wav.hpp"

#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <iomanip>
#include <iostream>
#include <optional>
#include <unordered_set>

namespace
{

inline constexpr std::uint32_t kMaxPackets = 360000U;
inline constexpr std::uint32_t kMaxConcealableGapPackets = 100U;
inline constexpr long kIdleTimeoutSeconds = 2L;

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

bool same_endpoint(
    const sockaddr_in& left,
    const sockaddr_in& right)
{
    return left.sin_addr.s_addr == right.sin_addr.s_addr &&
           left.sin_port == right.sin_port;
}

}  // namespace

int main(int argc, char* argv[])
{
    if (argc != 3)
    {
        std::cerr
            << "Usage: " << argv[0]
            << " <port> <playback_device>\n";
        return 2;
    }

    std::uint16_t port = 0U;
    if (!parse_port(argv[1], port))
    {
        std::cerr << "Invalid UDP port: " << argv[1] << '\n';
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

    sockaddr_in local_address{};
    local_address.sin_family = AF_INET;
    local_address.sin_addr.s_addr = htonl(INADDR_ANY);
    local_address.sin_port = htons(port);

    if (::bind(
            socket.get(),
            reinterpret_cast<const sockaddr*>(&local_address),
            sizeof(local_address)) < 0)
    {
        std::cerr
            << "bind failed: "
            << std::strerror(errno) << '\n';
        return 1;
    }

    timeval receive_timeout{};
    receive_timeout.tv_sec = kIdleTimeoutSeconds;
    receive_timeout.tv_usec = 0;

    if (::setsockopt(
            socket.get(),
            SOL_SOCKET,
            SO_RCVTIMEO,
            &receive_timeout,
            sizeof(receive_timeout)) < 0)
    {
        std::cerr
            << "setsockopt(SO_RCVTIMEO) failed: "
            << std::strerror(errno) << '\n';
        return 1;
    }

    std::uint64_t datagrams_received = 0U;
    std::uint64_t packets_played = 0U;
    std::uint64_t packets_lost = 0U;
    std::uint64_t invalid_packets = 0U;
    std::uint64_t duplicate_packets = 0U;
    std::uint64_t out_of_order_packets = 0U;
    bool received_last_packet = false;
    bool idle_timeout = false;

    try
    {
        ip_audio::PcmConfig config{};
        config.sample_rate = ip_audio::kSampleRate;
        config.channels = ip_audio::kChannelCount;

        ip_audio::AlsaPcm playback(
            argv[2],
            ip_audio::PcmDirection::Playback,
            config);

        std::cout
            << "Listening on UDP port " << port << '\n'
            << std::flush;
        std::cout << "Playback device: " << argv[2] << '\n';

        std::array<
            std::uint8_t,
            ip_audio::kDatagramBytes> buffer{};

        std::array<
            std::int16_t,
            ip_audio::kSamplesPerFrame> samples{};

        std::array<
            std::int16_t,
            ip_audio::kSamplesPerFrame> silence{};

        std::uint32_t expected_sequence = 0U;
        std::optional<sockaddr_in> source_endpoint;
        std::unordered_set<std::uint32_t> seen_sequences;
        seen_sequences.reserve(1024U);

        while (!received_last_packet)
        {
            sockaddr_in source_address{};
            socklen_t source_size = sizeof(source_address);

            const ssize_t received = ::recvfrom(
                socket.get(),
                buffer.data(),
                buffer.size(),
                MSG_TRUNC,
                reinterpret_cast<sockaddr*>(&source_address),
                &source_size);

            if (received < 0)
            {
                if (errno == EINTR)
                {
                    continue;
                }

                if (errno == EAGAIN || errno == EWOULDBLOCK)
                {
                    idle_timeout = true;
                    break;
                }

                std::cerr
                    << "recvfrom failed: "
                    << std::strerror(errno) << '\n';
                return 1;
            }

            ++datagrams_received;
            const auto datagram_size =
                static_cast<std::size_t>(received);

            if (datagram_size != ip_audio::kDatagramBytes)
            {
                ++invalid_packets;
                continue;
            }

            ip_audio::PacketHeader header;
            if (!ip_audio::deserialize_header(
                    buffer.data(),
                    datagram_size,
                    header) ||
                !ip_audio::header_is_valid(header) ||
                header.payload_size !=
                    ip_audio::kPcmBytesPerFrame ||
                header.sequence >= kMaxPackets)
            {
                ++invalid_packets;
                continue;
            }

            const std::uint32_t expected_timestamp =
                header.sequence *
                static_cast<std::uint32_t>(
                    ip_audio::kSamplesPerFrame);

            if (header.timestamp_samples != expected_timestamp)
            {
                ++invalid_packets;
                continue;
            }

            if (source_endpoint.has_value() &&
                !same_endpoint(
                    *source_endpoint,
                    source_address))
            {
                ++invalid_packets;
                continue;
            }

            if (!source_endpoint.has_value())
            {
                source_endpoint = source_address;
            }

            if (!seen_sequences.insert(header.sequence).second)
            {
                ++duplicate_packets;
                continue;
            }

            if (header.sequence < expected_sequence)
            {
                ++out_of_order_packets;
                continue;
            }

            const std::uint32_t gap =
                header.sequence - expected_sequence;

            if (gap > kMaxConcealableGapPackets)
            {
                std::cerr
                    << "Sequence gap exceeds concealment limit: "
                    << gap << '\n';
                return 1;
            }

            for (std::uint32_t missing = 0U;
                 missing < gap;
                 ++missing)
            {
                playback.write_frames(
                    silence.data(),
                    silence.size());
                ++packets_lost;
            }

            std::memcpy(
                samples.data(),
                buffer.data() + ip_audio::kHeaderSize,
                ip_audio::kPcmBytesPerFrame);

            playback.write_frames(
                samples.data(),
                samples.size());

            ++packets_played;
            expected_sequence = header.sequence + 1U;
            received_last_packet =
                (header.flags &
                 ip_audio::kFlagLastPacket) != 0U;
        }

        playback.drain();
    }
    catch (const std::exception& error)
    {
        std::cerr
            << "Realtime playback failed: "
            << error.what() << '\n';
        return 1;
    }

    std::cout << "UDP datagrams received: "
              << datagrams_received << '\n';
    std::cout << "Packets played: "
              << packets_played << '\n';
    std::cout << "Packets lost: "
              << packets_lost << '\n';

    const std::uint64_t expected_packets =
        packets_played + packets_lost;

    const double loss_percent =
        expected_packets == 0U
            ? 0.0
            : 100.0 *
                  static_cast<double>(packets_lost) /
                  static_cast<double>(expected_packets);

    std::cout << std::fixed << std::setprecision(2);
    std::cout << "Packet loss: "
              << loss_percent << "%\n";
    std::cout << "Out-of-order: "
              << out_of_order_packets << '\n';
    std::cout << "Duplicates: "
              << duplicate_packets << '\n';
    std::cout << "Invalid packets: "
              << invalid_packets << '\n';
    std::cout << "Termination: "
              << (idle_timeout
                      ? "IDLE_TIMEOUT"
                      : "LAST_PACKET")
              << '\n';

    return idle_timeout ? 3 : 0;
}
