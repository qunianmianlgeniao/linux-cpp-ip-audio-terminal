#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <limits>
#include <ostream>
#include <string>
#include <vector>

namespace ip_audio
{

inline constexpr std::uint32_t kSampleRate = 48000U;
inline constexpr std::uint16_t kChannelCount = 1U;
inline constexpr std::uint16_t kBitsPerSample = 16U;

// 限制输入最长约 1 小时，防止异常 WAV 声明导致内存失控。
inline constexpr std::uint64_t kMaxPcmBytes =
    static_cast<std::uint64_t>(kSampleRate) *
    kChannelCount *
    (kBitsPerSample / 8U) *
    3600U;

inline std::uint16_t decode_u16_le(const std::uint8_t* bytes)
{
    return static_cast<std::uint16_t>(bytes[0]) |
           static_cast<std::uint16_t>(
               static_cast<std::uint16_t>(bytes[1]) << 8U);
}

inline std::uint32_t decode_u32_le(const std::uint8_t* bytes)
{
    return static_cast<std::uint32_t>(bytes[0]) |
           (static_cast<std::uint32_t>(bytes[1]) << 8U) |
           (static_cast<std::uint32_t>(bytes[2]) << 16U) |
           (static_cast<std::uint32_t>(bytes[3]) << 24U);
}

inline bool skip_bytes(std::istream& input, const std::uint64_t count)
{
    const auto max_offset =
        static_cast<std::uint64_t>(
            std::numeric_limits<std::streamoff>::max());

    if (count > max_offset)
    {
        return false;
    }

    input.seekg(
        static_cast<std::streamoff>(count),
        std::ios::cur);

    return static_cast<bool>(input);
}

inline bool read_pcm16_mono_wav(
    const std::string& path,
    std::vector<std::uint8_t>& pcm_data)
{
    pcm_data.clear();

    std::ifstream input(path, std::ios::binary);
    if (!input)
    {
        return false;
    }

    std::array<std::uint8_t, 12> riff_header{};
    input.read(
        reinterpret_cast<char*>(riff_header.data()),
        static_cast<std::streamsize>(riff_header.size()));

    if (!input ||
        std::memcmp(riff_header.data(), "RIFF", 4) != 0 ||
        std::memcmp(riff_header.data() + 8U, "WAVE", 4) != 0)
    {
        return false;
    }

    bool found_format = false;
    bool found_data = false;

    while (!found_format || !found_data)
    {
        std::array<std::uint8_t, 8> chunk_header{};

        input.read(
            reinterpret_cast<char*>(chunk_header.data()),
            static_cast<std::streamsize>(chunk_header.size()));

        if (!input)
        {
            return false;
        }

        const std::uint32_t chunk_size =
            decode_u32_le(chunk_header.data() + 4U);

        if (std::memcmp(chunk_header.data(), "fmt ", 4) == 0)
        {
            if (chunk_size < 16U)
            {
                return false;
            }

            std::array<std::uint8_t, 16> format{};

            input.read(
                reinterpret_cast<char*>(format.data()),
                static_cast<std::streamsize>(format.size()));

            if (!input)
            {
                return false;
            }

            const std::uint16_t audio_format =
                decode_u16_le(format.data());
            const std::uint16_t channel_count =
                decode_u16_le(format.data() + 2U);
            const std::uint32_t sample_rate =
                decode_u32_le(format.data() + 4U);
            const std::uint32_t byte_rate =
                decode_u32_le(format.data() + 8U);
            const std::uint16_t block_align =
                decode_u16_le(format.data() + 12U);
            const std::uint16_t bits_per_sample =
                decode_u16_le(format.data() + 14U);

            const std::uint16_t expected_block_align =
                kChannelCount * (kBitsPerSample / 8U);
            const std::uint32_t expected_byte_rate =
                kSampleRate * expected_block_align;

            if (audio_format != 1U ||
                channel_count != kChannelCount ||
                sample_rate != kSampleRate ||
                byte_rate != expected_byte_rate ||
                block_align != expected_block_align ||
                bits_per_sample != kBitsPerSample)
            {
                return false;
            }

            if (!skip_bytes(input, chunk_size - format.size()))
            {
                return false;
            }

            found_format = true;
        }
        else if (std::memcmp(chunk_header.data(), "data", 4) == 0)
        {
            if (chunk_size == 0U ||
                chunk_size % sizeof(std::int16_t) != 0U ||
                chunk_size > kMaxPcmBytes)
            {
                return false;
            }

            pcm_data.resize(chunk_size);

            input.read(
                reinterpret_cast<char*>(pcm_data.data()),
                static_cast<std::streamsize>(pcm_data.size()));

            if (!input)
            {
                return false;
            }

            found_data = true;
        }
        else
        {
            if (!skip_bytes(input, chunk_size))
            {
                return false;
            }
        }

        // RIFF 中奇数字节长度的 chunk 后面带一个填充字节。
        if ((chunk_size & 1U) != 0U &&
            !skip_bytes(input, 1U))
        {
            return false;
        }
    }

    return !pcm_data.empty();
}

inline void write_u16_le(std::ostream& output, const std::uint16_t value)
{
    const std::array<char, 2> bytes{
        static_cast<char>(value & 0xFFU),
        static_cast<char>((value >> 8U) & 0xFFU)};

    output.write(
        bytes.data(),
        static_cast<std::streamsize>(bytes.size()));
}

inline void write_u32_le(std::ostream& output, const std::uint32_t value)
{
    const std::array<char, 4> bytes{
        static_cast<char>(value & 0xFFU),
        static_cast<char>((value >> 8U) & 0xFFU),
        static_cast<char>((value >> 16U) & 0xFFU),
        static_cast<char>((value >> 24U) & 0xFFU)};

    output.write(
        bytes.data(),
        static_cast<std::streamsize>(bytes.size()));
}

inline bool write_pcm16_mono_wav(
    const std::string& path,
    const std::vector<std::uint8_t>& pcm_data)
{
    if (pcm_data.empty() ||
        pcm_data.size() % sizeof(std::int16_t) != 0U ||
        pcm_data.size() >
            std::numeric_limits<std::uint32_t>::max() - 36U)
    {
        return false;
    }

    const auto data_size =
        static_cast<std::uint32_t>(pcm_data.size());
    const std::uint16_t block_align =
        kChannelCount * (kBitsPerSample / 8U);
    const std::uint32_t byte_rate =
        kSampleRate * block_align;

    std::ofstream output(path, std::ios::binary);
    if (!output)
    {
        return false;
    }

    output.write("RIFF", 4);
    write_u32_le(output, 36U + data_size);
    output.write("WAVE", 4);

    output.write("fmt ", 4);
    write_u32_le(output, 16U);
    write_u16_le(output, 1U);
    write_u16_le(output, kChannelCount);
    write_u32_le(output, kSampleRate);
    write_u32_le(output, byte_rate);
    write_u16_le(output, block_align);
    write_u16_le(output, kBitsPerSample);

    output.write("data", 4);
    write_u32_le(output, data_size);
    output.write(
        reinterpret_cast<const char*>(pcm_data.data()),
        static_cast<std::streamsize>(pcm_data.size()));

    return output.good();
}

}  // namespace ip_audio
