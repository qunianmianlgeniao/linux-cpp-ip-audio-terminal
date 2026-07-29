#ifndef IP_AUDIO_ALSA_PCM_HPP
#define IP_AUDIO_ALSA_PCM_HPP

#include <alsa/asoundlib.h>

#include <cstddef>
#include <cstdint>
#include <string>

namespace ip_audio {

enum class PcmDirection {
    Capture,
    Playback
};

struct PcmConfig {
    unsigned int sample_rate = 48000U;
    unsigned int channels = 1U;
    unsigned int latency_microseconds = 40000U;
};

class AlsaPcm {
public:
    AlsaPcm(const std::string& device_name,
            PcmDirection direction,
            PcmConfig config = {});

    ~AlsaPcm();

    AlsaPcm(const AlsaPcm&) = delete;
    AlsaPcm& operator=(const AlsaPcm&) = delete;
    AlsaPcm(AlsaPcm&&) = delete;
    AlsaPcm& operator=(AlsaPcm&&) = delete;

    void read_frames(std::int16_t* samples, std::size_t frame_count);

    void write_frames(const std::int16_t* samples, std::size_t frame_count);

    void drain();

private:
    snd_pcm_t* handle_ = nullptr;
    PcmDirection direction_;
    PcmConfig config_;
};

}  // namespace ip_audio

#endif
