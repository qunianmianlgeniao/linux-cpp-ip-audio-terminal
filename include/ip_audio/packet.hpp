#pragma once

#include <arpa/inet.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace ip_audio
{

inline constexpr std::uint32_t kMagic = 0x41554450U;  // "AUDP"
inline constexpr std::uint8_t kProtocolVersion = 1U;
inline constexpr std::uint8_t kFlagLastPacket = 0x01U;

inline constexpr std::size_t kHeaderSize = 16U;
inline constexpr std::size_t kSamplesPerFrame = 480U;
inline constexpr std::size_t kBytesPerSample = 2U;
inline constexpr std::size_t kPcmBytesPerFrame =
    kSamplesPerFrame * kBytesPerSample;
inline constexpr std::size_t kDatagramBytes =
    kHeaderSize + kPcmBytesPerFrame;

struct PacketHeader
{
    std::uint32_t magic{kMagic};
    std::uint32_t sequence{0U};
    std::uint32_t timestamp_samples{0U};
    std::uint16_t payload_size{0U};
    std::uint8_t version{kProtocolVersion};
    std::uint8_t flags{0U};
};

inline std::array<std::uint8_t, kHeaderSize>
serialize_header(const PacketHeader& header)
{
    std::array<std::uint8_t, kHeaderSize> bytes{};

    const std::uint32_t magic_network = htonl(header.magic);
    const std::uint32_t sequence_network = htonl(header.sequence);
    const std::uint32_t timestamp_network =
        htonl(header.timestamp_samples);
    const std::uint16_t payload_network = htons(header.payload_size);

    std::memcpy(bytes.data(), &magic_network, sizeof(magic_network));
    std::memcpy(bytes.data() + 4U,
                &sequence_network,
                sizeof(sequence_network));
    std::memcpy(bytes.data() + 8U,
                &timestamp_network,
                sizeof(timestamp_network));
    std::memcpy(bytes.data() + 12U,
                &payload_network,
                sizeof(payload_network));

    bytes[14] = header.version;
    bytes[15] = header.flags;

    return bytes;
}

inline bool deserialize_header(
    const std::uint8_t* data,
    const std::size_t size,
    PacketHeader& header)
{
    if (data == nullptr || size < kHeaderSize)
    {
        return false;
    }

    std::uint32_t magic_network = 0U;
    std::uint32_t sequence_network = 0U;
    std::uint32_t timestamp_network = 0U;
    std::uint16_t payload_network = 0U;

    std::memcpy(&magic_network, data, sizeof(magic_network));
    std::memcpy(&sequence_network, data + 4U, sizeof(sequence_network));
    std::memcpy(&timestamp_network, data + 8U, sizeof(timestamp_network));
    std::memcpy(&payload_network, data + 12U, sizeof(payload_network));

    header.magic = ntohl(magic_network);
    header.sequence = ntohl(sequence_network);
    header.timestamp_samples = ntohl(timestamp_network);
    header.payload_size = ntohs(payload_network);
    header.version = data[14];
    header.flags = data[15];

    return true;
}

inline bool header_is_valid(const PacketHeader& header)
{
    return header.magic == kMagic &&
           header.version == kProtocolVersion &&
           header.payload_size > 0U &&
           header.payload_size <= kPcmBytesPerFrame &&
           (header.flags == 0U ||
            header.flags == kFlagLastPacket);
}

}  // namespace ip_audio
