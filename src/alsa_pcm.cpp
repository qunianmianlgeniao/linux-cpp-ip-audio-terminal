#include "ip_audio/alsa_pcm.hpp"

#include <stdexcept>
#include <string>

namespace {

void check_alsa(const int result, const char* operation) {
    if (result < 0) {
        throw std::runtime_error(
            std::string(operation) + " failed: " + ::snd_strerror(result));
    }
}

void validate_config(const std::string& device_name,
                     const ip_audio::PcmConfig& config) {
    if (device_name.empty()) {
        throw std::invalid_argument("ALSA device name must not be empty");
    }
    if (config.sample_rate == 0U ||
        config.channels == 0U ||
        config.latency_microseconds == 0U) {
        throw std::invalid_argument(
            "ALSA PCM configuration values must be positive");
    }
}

void verify_config(snd_pcm_t* handle, const ip_audio::PcmConfig& requested) {
    snd_pcm_hw_params_t* parameters = nullptr;
    snd_pcm_hw_params_alloca(&parameters);

    check_alsa(
        ::snd_pcm_hw_params_current(handle, parameters),
        "snd_pcm_hw_params_current");

    snd_pcm_format_t format{};
    unsigned int channels = 0U;
    unsigned int sample_rate = 0U;
    int direction = 0;

    check_alsa(
        ::snd_pcm_hw_params_get_format(parameters, &format),
        "snd_pcm_hw_params_get_format");
    check_alsa(
        ::snd_pcm_hw_params_get_channels(parameters, &channels),
        "snd_pcm_hw_params_get_channels");
    check_alsa(
        ::snd_pcm_hw_params_get_rate(parameters, &sample_rate, &direction),
        "snd_pcm_hw_params_get_rate");

    if (format != SND_PCM_FORMAT_S16_LE ||
        channels != requested.channels ||
        sample_rate != requested.sample_rate) {
        throw std::runtime_error(
            "ALSA device did not accept the requested PCM configuration");
    }
}

template <typename Transfer>
void transfer_all(snd_pcm_t* handle,
                  const std::size_t frame_count,
                  const char* operation,
                  Transfer transfer) {
    std::size_t completed_frames = 0U;

    while (completed_frames < frame_count) {
        const snd_pcm_sframes_t result =
            transfer(completed_frames, frame_count - completed_frames);

        if (result > 0) {
            completed_frames += static_cast<std::size_t>(result);
            continue;
        }
        if (result == 0) {
            throw std::runtime_error(
                std::string(operation) + " returned zero frames");
        }

        check_alsa(
            ::snd_pcm_recover(handle, static_cast<int>(result), 1),
            "snd_pcm_recover");
    }
}

}  // namespace

namespace ip_audio {

AlsaPcm::AlsaPcm(const std::string& device_name,
                 const PcmDirection direction,
                 const PcmConfig config)
    : direction_(direction), config_(config) {
    validate_config(device_name, config_);

    const snd_pcm_stream_t stream =
        direction_ == PcmDirection::Capture
            ? SND_PCM_STREAM_CAPTURE
            : SND_PCM_STREAM_PLAYBACK;

    check_alsa(
        ::snd_pcm_open(&handle_, device_name.c_str(), stream, 0),
        "snd_pcm_open");

    try {
        check_alsa(
            ::snd_pcm_set_params(
                handle_,
                SND_PCM_FORMAT_S16_LE,
                SND_PCM_ACCESS_RW_INTERLEAVED,
                config_.channels,
                config_.sample_rate,
                0,
                config_.latency_microseconds),
            "snd_pcm_set_params");

        verify_config(handle_, config_);
    } catch (...) {
        ::snd_pcm_close(handle_);
        handle_ = nullptr;
        throw;
    }
}

AlsaPcm::~AlsaPcm() {
    if (handle_ != nullptr) {
        ::snd_pcm_close(handle_);
    }
}

void AlsaPcm::read_frames(std::int16_t* samples,
                          const std::size_t frame_count) {
    if (direction_ != PcmDirection::Capture) {
        throw std::logic_error("read_frames requires a capture PCM");
    }
    if (samples == nullptr && frame_count != 0U) {
        throw std::invalid_argument("capture buffer must not be null");
    }

    transfer_all(
        handle_, frame_count, "snd_pcm_readi",
        [this, samples](const std::size_t offset,
                        const std::size_t remaining) {
            return ::snd_pcm_readi(
                handle_,
                samples + offset * config_.channels,
                static_cast<snd_pcm_uframes_t>(remaining));
        });
}

void AlsaPcm::write_frames(const std::int16_t* samples,
                           const std::size_t frame_count) {
    if (direction_ != PcmDirection::Playback) {
        throw std::logic_error("write_frames requires a playback PCM");
    }
    if (samples == nullptr && frame_count != 0U) {
        throw std::invalid_argument("playback buffer must not be null");
    }

    transfer_all(
        handle_, frame_count, "snd_pcm_writei",
        [this, samples](const std::size_t offset,
                        const std::size_t remaining) {
            return ::snd_pcm_writei(
                handle_,
                samples + offset * config_.channels,
                static_cast<snd_pcm_uframes_t>(remaining));
        });
}

void AlsaPcm::drain() {
    if (direction_ != PcmDirection::Playback) {
        throw std::logic_error("drain requires a playback PCM");
    }
    check_alsa(::snd_pcm_drain(handle_), "snd_pcm_drain");
}

}  // namespace ip_audio
