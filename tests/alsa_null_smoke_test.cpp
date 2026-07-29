#include "ip_audio/alsa_pcm.hpp"
#include "ip_audio/packet.hpp"
#include "ip_audio/wav.hpp"

#include <array>
#include <cstdint>
#include <exception>
#include <iostream>

int main() {
    try {
        ip_audio::PcmConfig config{};
        config.sample_rate = ip_audio::kSampleRate;
        config.channels = ip_audio::kChannelCount;

        constexpr std::size_t sample_count =
            ip_audio::kSamplesPerFrame * ip_audio::kChannelCount;
        std::array<std::int16_t, sample_count> samples{};

        {
            ip_audio::AlsaPcm capture(
                "null", ip_audio::PcmDirection::Capture, config);
            capture.read_frames(samples.data(), ip_audio::kSamplesPerFrame);
        }

        {
            ip_audio::AlsaPcm playback(
                "null", ip_audio::PcmDirection::Playback, config);
            playback.write_frames(samples.data(), ip_audio::kSamplesPerFrame);
            playback.drain();
        }

        const std::size_t transferred_bytes = sizeof(samples);
        if (transferred_bytes != ip_audio::kPcmBytesPerFrame) {
            std::cerr << "Unexpected PCM frame size: "
                      << transferred_bytes << '\n';
            return 1;
        }

        std::cout << "ALSA null smoke test passed\n"
                  << "Sample rate: " << config.sample_rate << '\n'
                  << "Channels: " << config.channels << '\n'
                  << "Frames transferred: "
                  << ip_audio::kSamplesPerFrame << '\n'
                  << "PCM bytes transferred: "
                  << transferred_bytes << '\n'
                  << "Frame duration: 10 ms\n";

        return 0;
    } catch (const std::exception& error) {
        std::cerr << "ALSA null smoke test failed: "
                  << error.what() << '\n';
        return 1;
    }
}
