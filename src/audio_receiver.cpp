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
#include <iomanip>
#include <iostream>
#include <map>
#include <optional>
#include <utility>
#include <vector>

namespace
{

// 10 ms/包时对应最长约 1 小时，防止异常序号导致内存失控。
inline constexpr std::uint32_t kMaxPackets = 360000U;
inline constexpr long kIdleTimeoutSeconds = 1L;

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
    if (argc != 3)
    {
        std::cerr
            << "Usage: " << argv[0]
            << " <port> <output.wav>\n";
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
            << "socket failed: " << std::strerror(errno) << '\n';
        return 1;
    }

    sockaddr_in local_address{};
    local_address.sin_family = AF_INET;
    local_address.sin_addr.s_addr = htonl(INADDR_ANY);
    local_address.sin_port = htons(port);

    if (::bind(
            socket_fd,
            reinterpret_cast<const sockaddr*>(&local_address),
            sizeof(local_address)) < 0)
    {
        std::cerr
            << "bind failed: " << std::strerror(errno) << '\n';
        ::close(socket_fd);
        return 1;
    }

    timeval receive_timeout{};
    receive_timeout.tv_sec = kIdleTimeoutSeconds;
    receive_timeout.tv_usec = 0;

    if (::setsockopt(
            socket_fd,
            SOL_SOCKET,
            SO_RCVTIMEO,
            &receive_timeout,
            sizeof(receive_timeout)) < 0)
    {
        std::cerr
            << "setsockopt(SO_RCVTIMEO) failed: "
            << std::strerror(errno) << '\n';
        ::close(socket_fd);
        return 1;
    }

    std::cout << "Listening on UDP port " << port << '\n';
    std::cout << "Output file: " << argv[2] << '\n';

    std::array<std::uint8_t, ip_audio::kDatagramBytes> buffer{};
    std::map<std::uint32_t, std::vector<std::uint8_t>> frames;

    std::uint64_t datagrams_received = 0U;
    std::uint64_t invalid_packets = 0U;
    std::uint64_t duplicate_packets = 0U;
    std::uint64_t out_of_order_packets = 0U;

    std::optional<std::uint32_t> highest_sequence;
    std::optional<std::uint32_t> final_sequence;
    bool idle_timeout = false;

    while (!final_sequence.has_value())
    {
        sockaddr_in source_address{};
        socklen_t source_size = sizeof(source_address);

        const ssize_t received = ::recvfrom(
            socket_fd,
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
                if (highest_sequence.has_value())
                {
                    idle_timeout = true;
                    break;
                }

                continue;
            }

            std::cerr
                << "recvfrom failed: "
                << std::strerror(errno) << '\n';
            ::close(socket_fd);
            return 1;
        }

        ++datagrams_received;
        const auto datagram_size =
            static_cast<std::size_t>(received);

        if (datagram_size < ip_audio::kHeaderSize ||
            datagram_size > buffer.size())
        {
            ++invalid_packets;
            continue;
        }

        ip_audio::PacketHeader header;
        if (!ip_audio::deserialize_header(
                buffer.data(), datagram_size, header) ||
            !ip_audio::header_is_valid(header))
        {
            ++invalid_packets;
            continue;
        }

        const std::size_t received_payload_size =
            datagram_size - ip_audio::kHeaderSize;
        const bool is_last =
            (header.flags & ip_audio::kFlagLastPacket) != 0U;

        if (header.payload_size != received_payload_size ||
            header.payload_size % ip_audio::kBytesPerSample != 0U ||
            (!is_last &&
             header.payload_size != ip_audio::kPcmBytesPerFrame) ||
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

        std::vector<std::uint8_t> payload(
            buffer.data() + ip_audio::kHeaderSize,
            buffer.data() + ip_audio::kHeaderSize +
                header.payload_size);

        const bool inserted =
            frames.emplace(
                header.sequence,
                std::move(payload)).second;

        if (!inserted)
        {
            ++duplicate_packets;
            continue;
        }

        if (highest_sequence.has_value() &&
            header.sequence < *highest_sequence)
        {
            ++out_of_order_packets;
        }

        if (!highest_sequence.has_value() ||
            header.sequence > *highest_sequence)
        {
            highest_sequence = header.sequence;
        }

        if (is_last)
        {
            final_sequence = header.sequence;
        }
    }

    ::close(socket_fd);

    if (!final_sequence.has_value())
    {
        final_sequence = *highest_sequence;
    }

    const std::uint64_t expected_packets =
        static_cast<std::uint64_t>(*final_sequence) + 1U;

    std::uint64_t packets_received = 0U;
    std::uint64_t packets_lost = 0U;

    std::vector<std::uint8_t> pcm_data;
    pcm_data.reserve(
        static_cast<std::size_t>(expected_packets) *
        ip_audio::kPcmBytesPerFrame);

    for (std::uint32_t sequence = 0U;
         sequence <= *final_sequence;
         ++sequence)
    {
        const auto frame = frames.find(sequence);

        if (frame == frames.end())
        {
            ++packets_lost;

            // 用静音填补缺失帧，保持后续音频时间位置不偏移。
            pcm_data.insert(
                pcm_data.end(),
                ip_audio::kPcmBytesPerFrame,
                0U);
            continue;
        }

        ++packets_received;
        pcm_data.insert(
            pcm_data.end(),
            frame->second.begin(),
            frame->second.end());
    }

    if (!ip_audio::write_pcm16_mono_wav(argv[2], pcm_data))
    {
        std::cerr
            << "Failed to write WAV file: "
            << argv[2] << '\n';
        return 1;
    }

    const double loss_percent =
        100.0 * static_cast<double>(packets_lost) /
        static_cast<double>(expected_packets);

    const double duration_seconds =
        static_cast<double>(pcm_data.size()) /
        static_cast<double>(
            ip_audio::kSampleRate *
            ip_audio::kChannelCount *
            (ip_audio::kBitsPerSample / 8U));

    std::cout << "UDP datagrams received: "
              << datagrams_received << '\n';
    std::cout << "Packets expected: "
              << expected_packets << '\n';
    std::cout << "Packets received: "
              << packets_received << '\n';
    std::cout << "Packets lost: "
              << packets_lost << '\n';

    std::cout << std::fixed << std::setprecision(2);
    std::cout << "Packet loss: "
              << loss_percent << "%\n";
    std::cout << "Out-of-order: "
              << out_of_order_packets << '\n';
    std::cout << "Duplicates: "
              << duplicate_packets << '\n';
    std::cout << "Invalid packets: "
              << invalid_packets << '\n';
    std::cout << "Output WAV: "
              << duration_seconds << " s\n";

    std::cout << "Termination: "
              << (idle_timeout ? "IDLE_TIMEOUT" : "LAST_PACKET") << '\n';

    return idle_timeout ? 3 : 0;
}
