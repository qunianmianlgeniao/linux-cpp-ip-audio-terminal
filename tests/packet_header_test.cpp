#include "ip_audio/packet.hpp"

#include <cstdint>
#include <iostream>

namespace
{

bool expect(const bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << "FAIL: " << message << '\n';
        return false;
    }

    return true;
}

}  // namespace

int main()
{
    ip_audio::PacketHeader original;
    original.sequence = 42U;
    original.timestamp_samples =
        42U * static_cast<std::uint32_t>(
            ip_audio::kSamplesPerFrame);
    original.payload_size =
        static_cast<std::uint16_t>(
            ip_audio::kPcmBytesPerFrame);

    const auto bytes = ip_audio::serialize_header(original);

    ip_audio::PacketHeader decoded;
    if (!ip_audio::deserialize_header(
            bytes.data(), bytes.size(), decoded))
    {
        std::cerr << "FAIL: cannot deserialize header\n";
        return 1;
    }

    bool passed = true;
    passed &= expect(decoded.magic == original.magic, "magic");
    passed &= expect(decoded.sequence == original.sequence, "sequence");
    passed &= expect(
        decoded.timestamp_samples == original.timestamp_samples,
        "timestamp_samples");
    passed &= expect(
        decoded.payload_size == original.payload_size,
        "payload_size");
    passed &= expect(decoded.version == original.version, "version");
    passed &= expect(decoded.flags == original.flags, "flags");
    passed &= expect(
        ip_audio::header_is_valid(decoded),
        "header validation");

    if (!passed)
    {
        return 1;
    }

    std::cout << "Header bytes: "
              << ip_audio::kHeaderSize << '\n';
    std::cout << "PCM bytes: "
              << ip_audio::kPcmBytesPerFrame << '\n';
    std::cout << "UDP datagram payload bytes: "
              << ip_audio::kDatagramBytes << '\n';
    std::cout << "packet_header_test: PASS\n";

    return 0;
}
