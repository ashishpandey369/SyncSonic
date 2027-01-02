#pragma once

#include <cstdint>
#include <cstddef>
#include <vector>

namespace syncsonic {

// Ultra-low-latency audio framing codec supporting:
// 1. PCM16 (lossless, zero CPU)
// 2. Stereo IMA-ADPCM (~4:1 compression: 384 kbps @ 48kHz stereo, <0.2ms latency)
enum class AudioCodecType : uint8_t {
    Pcm16 = 0,
    ImaAdpcm = 1
};

struct AdpcmChannelState {
    int32_t predictor = 0;
    int8_t index = 0;
};
// Wire size per channel state: 4-byte predictor + 1-byte index (no padding).
inline constexpr size_t kAdpcmStateWireBytes = sizeof(int32_t) + sizeof(int8_t);

class AudioCodec {
public:
    // Encodes interleaved float32 [-1.0, 1.0] frames into bytes.
    // Returns encoded byte count.
    static size_t encode(
        AudioCodecType codec,
        const float* interleaved_pcm,
        uint32_t frame_count,
        uint16_t channels,
        std::vector<uint8_t>& out_bytes);

    // Decodes encoded bytes back into interleaved float32 [-1.0, 1.0].
    // Returns decoded frame_count (per channel).
    static uint32_t decode(
        AudioCodecType codec,
        const uint8_t* bytes,
        size_t byte_len,
        uint16_t channels,
        std::vector<float>& out_pcm);
};

} // namespace syncsonic
