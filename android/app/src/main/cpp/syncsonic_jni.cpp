#include <jni.h>
#include "syncsonic/calibrator.hpp"
#include "syncsonic/codec.hpp"
#include "syncsonic/dsp.hpp"
#include "syncsonic/jitter_buffer.hpp"
#include "syncsonic/sync_protocol.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <mutex>
#include <vector>

using namespace syncsonic;

namespace {

struct ReceiverHandle {
    std::mutex mtx;
    ClockSyncEstimator clock_sync;
    // Low-latency 20 ms gaming jitter buffer (matches host PTS +20 ms window).
    SyncJitterBuffer jitter{kDefaultSampleRate, kDefaultChannels, 20.0f};
    ListenerDsp dsp{kDefaultSampleRate, kDefaultChannels};
    std::vector<float> decode_buf;
    std::vector<float> pull_buf;
    std::vector<float> dsp_buf;
    float last_peak = 0.0f;
};

inline int16_t float_to_pcm16(float x) {
    if (!std::isfinite(x)) return 0;
    return static_cast<int16_t>(std::lrintf(std::clamp(x, -1.0f, 1.0f) * 32767.0f));
}

} // namespace

extern "C" {

JNIEXPORT jlong JNICALL
Java_com_syncsonic_app_audio_NativeEngine_nativeCreateReceiver(JNIEnv*, jobject) {
    try {
        return reinterpret_cast<jlong>(new ReceiverHandle());
    } catch (...) {
        return 0L;
    }
}

JNIEXPORT void JNICALL
Java_com_syncsonic_app_audio_NativeEngine_nativeDestroyReceiver(JNIEnv*, jobject, jlong ptr) {
    delete reinterpret_cast<ReceiverHandle*>(ptr);
}

JNIEXPORT void JNICALL
Java_com_syncsonic_app_audio_NativeEngine_nativeResetReceiver(JNIEnv*, jobject, jlong ptr) {
    auto* r = reinterpret_cast<ReceiverHandle*>(ptr);
    if (!r) return;
    std::lock_guard<std::mutex> lk(r->mtx);
    r->clock_sync.reset();
    r->jitter.reset();
}

JNIEXPORT void JNICALL
Java_com_syncsonic_app_audio_NativeEngine_nativeRecordClockPong(
    JNIEnv*, jobject, jlong ptr, jlong t1, jlong t2, jlong t3, jlong t4) {
    auto* r = reinterpret_cast<ReceiverHandle*>(ptr);
    if (!r) return;
    std::lock_guard<std::mutex> lk(r->mtx);
    r->clock_sync.add_sample(t1, t2, t3, t4);
}

JNIEXPORT jboolean JNICALL
Java_com_syncsonic_app_audio_NativeEngine_nativePushAudioPacket(
    JNIEnv* env, jobject, jlong ptr, jbyteArray packet, jint len) {
    auto* r = reinterpret_cast<ReceiverHandle*>(ptr);
    if (!r || !packet || len <= 0) return JNI_FALSE;
    const jsize arr_len = env->GetArrayLength(packet);
    if (len > arr_len) return JNI_FALSE;

    std::vector<uint8_t> bytes(static_cast<size_t>(len));
    env->GetByteArrayRegion(packet, 0, len, reinterpret_cast<jbyte*>(bytes.data()));
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        return JNI_FALSE;
    }

    PacketHeader hdr{};
    if (!parse_packet_header(bytes.data(), bytes.size(), hdr)) return JNI_FALSE;
    if (static_cast<PacketType>(hdr.type) != PacketType::AudioFrame) return JNI_FALSE;
    if (hdr.payload_size < sizeof(AudioFrameHeader)) return JNI_FALSE;

    AudioFrameHeader fhdr{};
    std::memcpy(&fhdr, bytes.data() + sizeof(PacketHeader), sizeof(AudioFrameHeader));
    if (fhdr.channels != kDefaultChannels || fhdr.sample_rate != kDefaultSampleRate) {
        return JNI_FALSE;
    }
    if (fhdr.codec != static_cast<uint8_t>(AudioCodecType::Pcm16) &&
        fhdr.codec != static_cast<uint8_t>(AudioCodecType::ImaAdpcm)) {
        return JNI_FALSE;
    }
    const uint8_t* enc_ptr = bytes.data() + sizeof(PacketHeader) + sizeof(AudioFrameHeader);
    const size_t enc_len = hdr.payload_size - sizeof(AudioFrameHeader);

    std::lock_guard<std::mutex> lk(r->mtx);
    uint32_t frames = AudioCodec::decode(
        static_cast<AudioCodecType>(fhdr.codec),
        enc_ptr,
        enc_len,
        fhdr.channels,
        r->decode_buf);
    if (frames == 0 || r->decode_buf.size() < static_cast<size_t>(frames) * kDefaultChannels) {
        return JNI_FALSE;
    }

    r->jitter.push_frame(fhdr.seq, fhdr.presentation_time_us, r->decode_buf.data(), frames);
    return JNI_TRUE;
}

JNIEXPORT jfloat JNICALL
Java_com_syncsonic_app_audio_NativeEngine_nativePullAudio(
    JNIEnv* env, jobject, jlong ptr, jshortArray out_pcm, jint frames, jlong local_now_us) {
    auto* r = reinterpret_cast<ReceiverHandle*>(ptr);
    if (!r || !out_pcm || frames <= 0) return 0.0f;
    const jsize out_len = env->GetArrayLength(out_pcm);
    if (frames > out_len / static_cast<jint>(kDefaultChannels)) return 0.0f;

    const size_t samples = static_cast<size_t>(frames) * kDefaultChannels;
    std::vector<int16_t> pcm16(samples, 0);
    float peak = 0.0f;

    {
        std::lock_guard<std::mutex> lk(r->mtx);
        r->pull_buf.resize(samples);
        r->dsp_buf.resize(samples);
        const int64_t host_now_us = r->clock_sync.is_synchronized()
            ? r->clock_sync.local_to_host_us(local_now_us)
            : local_now_us;

        r->jitter.pull_audio(host_now_us, r->pull_buf.data(), static_cast<uint32_t>(frames));
        peak = r->dsp.process(r->pull_buf.data(), r->dsp_buf.data(), static_cast<uint32_t>(frames));
        r->last_peak = peak;

        for (size_t i = 0; i < samples; ++i) {
            pcm16[i] = float_to_pcm16(r->dsp_buf[i]);
        }
    }

    env->SetShortArrayRegion(out_pcm, 0, static_cast<jsize>(samples), pcm16.data());
    if (env->ExceptionCheck()) env->ExceptionClear();
    return peak;
}

JNIEXPORT void JNICALL
Java_com_syncsonic_app_audio_NativeEngine_nativeUpdateProfile(
    JNIEnv*, jobject, jlong ptr, jfloat volume, jfloat delay_ms, jboolean muted, jboolean mono, jint eq_preset) {
    auto* r = reinterpret_cast<ReceiverHandle*>(ptr);
    if (!r) return;
    ListenerProfile p;
    p.volume = volume;
    p.delay_ms = delay_ms;
    p.muted = (muted == JNI_TRUE);
    p.mono_downmix = (mono == JNI_TRUE);
    p.eq_preset = static_cast<EqPreset>(std::clamp(eq_preset, 0, 5));
    std::lock_guard<std::mutex> lk(r->mtx);
    r->dsp.update_profile(p);
}

JNIEXPORT jdoubleArray JNICALL
Java_com_syncsonic_app_audio_NativeEngine_nativeGetStats(JNIEnv* env, jobject, jlong ptr) {
    jdoubleArray arr = env->NewDoubleArray(5);
    if (!arr) return nullptr;
    double vals[5] = {0, 0, 0, 0, 0};
    auto* r = reinterpret_cast<ReceiverHandle*>(ptr);
    if (r) {
        std::lock_guard<std::mutex> lk(r->mtx);
        vals[0] = r->clock_sync.rtt_ms();
        vals[1] = r->jitter.current_drift_ms();
        vals[2] = static_cast<double>(r->jitter.queued_frames());
        vals[3] = static_cast<double>(r->jitter.packets_received());
        vals[4] = static_cast<double>(r->last_peak);
    }
    env->SetDoubleArrayRegion(arr, 0, 5, vals);
    return arr;
}

JNIEXPORT jbyteArray JNICALL
Java_com_syncsonic_app_audio_NativeEngine_nativeEncodeAudioFrame(
    JNIEnv* env, jobject, jshortArray pcm16_in, jint frames, jint seq, jlong pts_us, jint codec_type) {
    if (!pcm16_in || frames <= 0 || frames > std::numeric_limits<uint16_t>::max()) return nullptr;
    const jsize in_len = env->GetArrayLength(pcm16_in);
    if (frames > in_len / static_cast<jint>(kDefaultChannels)) return nullptr;

    const size_t samples = static_cast<size_t>(frames) * kDefaultChannels;
    std::vector<int16_t> in_s(samples);
    env->GetShortArrayRegion(pcm16_in, 0, static_cast<jsize>(samples), in_s.data());
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        return nullptr;
    }

    std::vector<float> flt(samples);
    for (size_t i = 0; i < samples; ++i) {
        flt[i] = static_cast<float>(in_s[i]) / 32768.0f;
    }

    auto codec = (codec_type == 0) ? AudioCodecType::Pcm16 : AudioCodecType::ImaAdpcm;
    std::vector<uint8_t> encoded;
    AudioCodec::encode(codec, flt.data(), static_cast<uint32_t>(frames), kDefaultChannels, encoded);

    AudioFrameHeader fhdr{};
    fhdr.seq = static_cast<uint32_t>(seq);
    fhdr.presentation_time_us = pts_us;
    fhdr.sample_rate = kDefaultSampleRate;
    fhdr.channels = kDefaultChannels;
    fhdr.frame_samples = static_cast<uint16_t>(frames);
    fhdr.codec = static_cast<uint8_t>(codec);

    std::vector<uint8_t> payload(sizeof(AudioFrameHeader) + encoded.size());
    std::memcpy(payload.data(), &fhdr, sizeof(AudioFrameHeader));
    if (!encoded.empty()) {
        std::memcpy(payload.data() + sizeof(AudioFrameHeader), encoded.data(), encoded.size());
    }
    auto pkt = serialize_packet(PacketType::AudioFrame, payload.data(), static_cast<uint32_t>(payload.size()));
    if (pkt.empty()) return nullptr;

    jbyteArray out = env->NewByteArray(static_cast<jsize>(pkt.size()));
    if (!out) return nullptr;
    env->SetByteArrayRegion(out, 0, static_cast<jsize>(pkt.size()), reinterpret_cast<const jbyte*>(pkt.data()));
    return out;
}

JNIEXPORT jshortArray JNICALL
Java_com_syncsonic_app_audio_NativeEngine_nativeGenerateChirpPcm16(JNIEnv* env, jobject) {
    auto mono = AcousticCalibrator::generate_chirp(kDefaultSampleRate, 0.25f, 800.0f, 6000.0f, 0.70f);
    std::vector<int16_t> out(mono.size());
    for (size_t i = 0; i < mono.size(); ++i) {
        out[i] = float_to_pcm16(mono[i]);
    }
    jshortArray arr = env->NewShortArray(static_cast<jsize>(out.size()));
    if (!arr) return nullptr;
    env->SetShortArrayRegion(arr, 0, static_cast<jsize>(out.size()), out.data());
    return arr;
}

JNIEXPORT jfloatArray JNICALL
Java_com_syncsonic_app_audio_NativeEngine_nativeDetectLatency(
    JNIEnv* env, jobject, jshortArray recorded_mono_pcm16, jint playback_start_sample) {
    if (!recorded_mono_pcm16) return nullptr;
    auto chirp = AcousticCalibrator::generate_chirp(kDefaultSampleRate, 0.25f, 800.0f, 6000.0f, 0.70f);
    const jsize len = env->GetArrayLength(recorded_mono_pcm16);
    if (len <= 0) return nullptr;
    std::vector<int16_t> rec_s(static_cast<size_t>(len));
    env->GetShortArrayRegion(recorded_mono_pcm16, 0, len, rec_s.data());
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        return nullptr;
    }

    std::vector<float> rec_f(rec_s.size());
    for (size_t i = 0; i < rec_s.size(); ++i) {
        rec_f[i] = static_cast<float>(rec_s[i]) / 32768.0f;
    }

    auto res = AcousticCalibrator::detect_latency(
        chirp, rec_f, kDefaultSampleRate, static_cast<size_t>(std::max(0, playback_start_sample)), 600.0f);

    float out_vals[3] = {res.success ? 1.0f : 0.0f, res.measured_latency_ms, res.confidence};
    jfloatArray arr = env->NewFloatArray(3);
    if (!arr) return nullptr;
    env->SetFloatArrayRegion(arr, 0, 3, out_vals);
    return arr;
}

} // extern "C"
