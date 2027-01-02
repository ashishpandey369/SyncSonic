#include "syncsonic/codec.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>

namespace syncsonic {

namespace {

constexpr int kIndexTable[16] = {
    -1, -1, -1, -1, 2, 4, 6, 8,
    -1, -1, -1, -1, 2, 4, 6, 8
};

constexpr int kStepTable[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17,
    19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
    50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
    130, 143, 157, 173, 190, 209, 230, 253, 279, 307,
    337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
    876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
    2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358,
    5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
    15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767
};

inline int16_t float_to_pcm16(float x) {
    if (!std::isfinite(x)) return 0;
    float c = std::clamp(x, -1.0f, 1.0f);
    return static_cast<int16_t>(std::lrintf(c * 32767.0f));
}

inline float pcm16_to_float(int16_t s) {
    return std::clamp(static_cast<float>(s) / 32767.0f, -1.0f, 1.0f);
}

uint8_t encode_adpcm_nibble(int16_t sample, AdpcmChannelState& state) {
    int32_t diff = static_cast<int32_t>(sample) - state.predictor;
    uint8_t nibble = 0;
    if (diff < 0) {
        nibble = 8;
        diff = -diff;
    }

    int step = kStepTable[state.index];
    int32_t delta = step >> 3;

    if (diff >= step) {
        nibble |= 4;
        diff -= step;
        delta += step;
    }
    step >>= 1;
    if (diff >= step) {
        nibble |= 2;
        diff -= step;
        delta += step;
    }
    step >>= 1;
    if (diff >= step) {
        nibble |= 1;
        delta += step;
    }

    if (nibble & 8) {
        state.predictor -= delta;
    } else {
        state.predictor += delta;
    }
    state.predictor = std::clamp(state.predictor, -32768, 32767);

    int idx = static_cast<int>(state.index) + kIndexTable[nibble];
    state.index = static_cast<int8_t>(std::clamp(idx, 0, 88));
    return nibble & 0x0F;
}

int16_t decode_adpcm_nibble(uint8_t nibble, AdpcmChannelState& state) {
    int step = kStepTable[state.index];
    int32_t delta = step >> 3;
    if (nibble & 4) delta += step;
    if (nibble & 2) delta += (step >> 1);
    if (nibble & 1) delta += (step >> 2);

    if (nibble & 8) {
        state.predictor -= delta;
    } else {
        state.predictor += delta;
    }
    state.predictor = std::clamp(state.predictor, -32768, 32767);

    int idx = static_cast<int>(state.index) + kIndexTable[nibble & 0x0F];
    state.index = static_cast<int8_t>(std::clamp(idx, 0, 88));
    return static_cast<int16_t>(state.predictor);
}

#pragma pack(push, 1)
struct AdpcmBlockHeader {
    uint32_t frame_count;
};
#pragma pack(pop)

} // namespace

size_t AudioCodec::encode(
    AudioCodecType codec,
    const float* interleaved_pcm,
    uint32_t frame_count,
    uint16_t channels,
    std::vector<uint8_t>& out_bytes) {
    if (frame_count == 0 || channels == 0 || !interleaved_pcm) {
        out_bytes.clear();
        return 0;
    }

    if (static_cast<uint64_t>(frame_count) > std::numeric_limits<size_t>::max() / (static_cast<size_t>(channels) * sizeof(int16_t))) {
        out_bytes.clear();
        return 0;
    }

    const size_t total_samples = static_cast<size_t>(frame_count) * channels;
    if (codec == AudioCodecType::Pcm16) {
        out_bytes.resize(total_samples * sizeof(int16_t));
        for (size_t i = 0; i < total_samples; ++i) {
            const int16_t s = float_to_pcm16(interleaved_pcm[i]);
            std::memcpy(out_bytes.data() + i * sizeof(int16_t), &s, sizeof(int16_t));
        }
        return out_bytes.size();
    }

    if (codec != AudioCodecType::ImaAdpcm) {
        out_bytes.clear();
        return 0;
    }

    // IMA-ADPCM: header + initial predictor states (first frame) + nibbles for remaining frames
    std::vector<AdpcmChannelState> states(channels);
    for (uint16_t ch = 0; ch < channels; ++ch) {
        states[ch].predictor = float_to_pcm16(interleaved_pcm[ch]);
        states[ch].index = 0;
    }

    const uint32_t rem_frames = frame_count - 1;
    const uint64_t total_nibbles_u64 = static_cast<uint64_t>(rem_frames) * channels;
    const uint64_t nibble_bytes_u64 = (total_nibbles_u64 / 2) + (total_nibbles_u64 & 1);
    const size_t header_bytes = sizeof(AdpcmBlockHeader) + static_cast<size_t>(channels) * kAdpcmStateWireBytes;
    if (nibble_bytes_u64 > std::numeric_limits<size_t>::max() - header_bytes) {
        out_bytes.clear();
        return 0;
    }
    const size_t nibble_bytes = static_cast<size_t>(nibble_bytes_u64);

    out_bytes.assign(header_bytes + nibble_bytes, 0);
    AdpcmBlockHeader hdr{frame_count};
    std::memcpy(out_bytes.data(), &hdr, sizeof(hdr));
    uint8_t* state_ptr = out_bytes.data() + sizeof(hdr);
    for (uint16_t ch = 0; ch < channels; ++ch) {
        std::memcpy(state_ptr + static_cast<size_t>(ch) * kAdpcmStateWireBytes, &states[ch].predictor, sizeof(int32_t));
        std::memcpy(state_ptr + static_cast<size_t>(ch) * kAdpcmStateWireBytes + sizeof(int32_t), &states[ch].index, sizeof(int8_t));
    }

    uint8_t* nibble_ptr = out_bytes.data() + header_bytes;
    size_t nib_idx = 0;
    for (uint32_t f = 1; f < frame_count; ++f) {
        for (uint16_t ch = 0; ch < channels; ++ch) {
            int16_t s = float_to_pcm16(interleaved_pcm[static_cast<size_t>(f) * channels + ch]);
            uint8_t nib = encode_adpcm_nibble(s, states[ch]);
            if ((nib_idx & 1) == 0) {
                nibble_ptr[nib_idx >> 1] = nib;
            } else {
                nibble_ptr[nib_idx >> 1] |= static_cast<uint8_t>(nib << 4);
            }
            ++nib_idx;
        }
    }

    return out_bytes.size();
}

uint32_t AudioCodec::decode(
    AudioCodecType codec,
    const uint8_t* bytes,
    size_t byte_len,
    uint16_t channels,
    std::vector<float>& out_pcm) {
    if (!bytes || byte_len == 0 || channels == 0) {
        out_pcm.clear();
        return 0;
    }

    if (codec == AudioCodecType::Pcm16) {
        const size_t total_samples = byte_len / sizeof(int16_t);
        const size_t frames_sz = total_samples / channels;
        if (frames_sz > std::numeric_limits<uint32_t>::max()) {
            out_pcm.clear();
            return 0;
        }
        const uint32_t frame_count = static_cast<uint32_t>(frames_sz);
        out_pcm.resize(frames_sz * channels);
        for (size_t i = 0; i < out_pcm.size(); ++i) {
            int16_t s = 0;
            std::memcpy(&s, bytes + i * sizeof(int16_t), sizeof(int16_t));
            out_pcm[i] = pcm16_to_float(s);
        }
        return frame_count;
    }

    if (codec != AudioCodecType::ImaAdpcm) {
        out_pcm.clear();
        return 0;
    }

    const size_t header_bytes = sizeof(AdpcmBlockHeader) + static_cast<size_t>(channels) * kAdpcmStateWireBytes;
    if (byte_len < header_bytes) {
        out_pcm.clear();
        return 0;
    }

    AdpcmBlockHeader hdr{};
    std::memcpy(&hdr, bytes, sizeof(hdr));
    if (hdr.frame_count == 0) {
        out_pcm.clear();
        return 0;
    }

    const uint32_t rem_frames = hdr.frame_count - 1;
    const uint64_t avail_payload = static_cast<uint64_t>(byte_len - header_bytes);
    const uint64_t needed_nibbles = static_cast<uint64_t>(rem_frames) * channels;
    const uint64_t needed_payload = (needed_nibbles / 2) + (needed_nibbles & 1);
    if (avail_payload < needed_payload ||
        static_cast<uint64_t>(hdr.frame_count) > std::numeric_limits<size_t>::max() / channels) {
        out_pcm.clear();
        return 0;
    }

    std::vector<AdpcmChannelState> states(channels);
    const uint8_t* state_ptr = bytes + sizeof(hdr);
    for (uint16_t ch = 0; ch < channels; ++ch) {
        std::memcpy(&states[ch].predictor, state_ptr + static_cast<size_t>(ch) * kAdpcmStateWireBytes, sizeof(int32_t));
        std::memcpy(&states[ch].index, state_ptr + static_cast<size_t>(ch) * kAdpcmStateWireBytes + sizeof(int32_t), sizeof(int8_t));
    }

    out_pcm.resize(static_cast<size_t>(hdr.frame_count) * channels);
    for (uint16_t ch = 0; ch < channels; ++ch) {
        states[ch].predictor = std::clamp(states[ch].predictor, -32768, 32767);
        states[ch].index = static_cast<int8_t>(std::clamp(static_cast<int>(states[ch].index), 0, 88));
        out_pcm[ch] = pcm16_to_float(static_cast<int16_t>(states[ch].predictor));
    }

    const uint8_t* nibble_ptr = bytes + header_bytes;
    size_t nib_idx = 0;
    for (uint32_t f = 1; f < hdr.frame_count; ++f) {
        for (uint16_t ch = 0; ch < channels; ++ch) {
            uint8_t byte = nibble_ptr[nib_idx >> 1];
            uint8_t nib = ((nib_idx & 1) == 0) ? (byte & 0x0F) : ((byte >> 4) & 0x0F);
            int16_t decoded = decode_adpcm_nibble(nib, states[ch]);
            out_pcm[static_cast<size_t>(f) * channels + ch] = pcm16_to_float(decoded);
            ++nib_idx;
        }
    }

    return hdr.frame_count;
}

} // namespace syncsonic
