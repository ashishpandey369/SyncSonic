#include "media_player.hpp"
#include "syncsonic/types.hpp"

#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <propvarutil.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <limits>
#include <vector>

namespace syncsonic::win {

namespace {

std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    if (len <= 1) return {};
    std::wstring out(static_cast<size_t>(len - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, out.data(), len);
    return out;
}

template <typename T>
void safe_rel(T*& p) {
    if (p) {
        p->Release();
        p = nullptr;
    }
}

struct MfSessionGuard {
    HRESULT com_hr = E_FAIL;
    HRESULT mf_hr = E_FAIL;
    MfSessionGuard() {
        com_hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        mf_hr = MFStartup(MF_VERSION, MFSTARTUP_FULL);
    }
    ~MfSessionGuard() {
        if (SUCCEEDED(mf_hr)) MFShutdown();
        if (SUCCEEDED(com_hr)) CoUninitialize();
    }
};

} // namespace

MediaPlayer::MediaPlayer() = default;

MediaPlayer::~MediaPlayer() {
    stop();
}

void MediaPlayer::set_pcm_callback(MediaPcmCallback cb) {
    std::lock_guard<std::mutex> lk(cb_mtx_);
    pcm_cb_ = std::move(cb);
}

bool MediaPlayer::play(const std::string& url_or_path) {
    if (url_or_path.empty()) return false;
    std::lock_guard<std::mutex> life_lk(lifecycle_mtx_);
    ++play_gen_;
    stop_flag_.store(true);
    paused_flag_.store(false);
    if (worker_.joinable()) {
        worker_.join();
    }

    const uint64_t gen = ++play_gen_;
    stop_flag_.store(false);
    paused_flag_.store(false);
    seek_request_ms_.store(-1);

    {
        std::lock_guard<std::mutex> lk(state_mtx_);
        status_ = MediaStatus{};
        status_.active = true;
        status_.loading = true;
        status_.url = url_or_path;
    }

    worker_ = std::thread(&MediaPlayer::playback_loop, this, url_or_path, gen);
    return true;
}

void MediaPlayer::pause() {
    paused_flag_.store(true);
    std::lock_guard<std::mutex> lk(state_mtx_);
    if (status_.active) status_.paused = true;
}

void MediaPlayer::resume() {
    paused_flag_.store(false);
    std::lock_guard<std::mutex> lk(state_mtx_);
    if (status_.active) status_.paused = false;
}

void MediaPlayer::stop() {
    std::lock_guard<std::mutex> life_lk(lifecycle_mtx_);
    ++play_gen_;
    stop_flag_.store(true);
    paused_flag_.store(false);
    if (worker_.joinable()) {
        worker_.join();
    }
    std::lock_guard<std::mutex> lk(state_mtx_);
    status_.active = false;
    status_.paused = false;
    status_.loading = false;
}

void MediaPlayer::seek(int64_t position_ms) {
    const int64_t max_ms = std::numeric_limits<int64_t>::max() / 10000LL;
    seek_request_ms_.store(std::clamp<int64_t>(position_ms, 0, max_ms));
}

MediaStatus MediaPlayer::status() const {
    std::lock_guard<std::mutex> lk(state_mtx_);
    return status_;
}

void MediaPlayer::playback_loop(std::string target_url, uint64_t gen) {
    MfSessionGuard mf;
    if (FAILED(mf.mf_hr)) {
        std::lock_guard<std::mutex> lk(state_mtx_);
        status_.active = false;
        status_.loading = false;
        status_.error = "Media Foundation failed to initialize";
        return;
    }

    IMFAttributes* attrs = nullptr;
    IMFSourceReader* reader = nullptr;
    IMFMediaType* out_type = nullptr;
    IMFMediaType* actual_type = nullptr;

    auto cleanup = [&]() {
        safe_rel(actual_type);
        safe_rel(out_type);
        safe_rel(reader);
        safe_rel(attrs);
    };

    MFCreateAttributes(&attrs, 1);
    if (attrs) {
        attrs->SetUINT32(MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING, FALSE);
    }

    std::wstring wurl = utf8_to_wide(target_url);
    if (target_url.find("://") == std::string::npos) {
        wchar_t full_buf[MAX_PATH * 4]{};
        const DWORD full_len = GetFullPathNameW(wurl.c_str(), MAX_PATH * 4, full_buf, nullptr);
        if (full_len > 0 && full_len < MAX_PATH * 4) {
            wurl = full_buf;
        }
    }
    HRESULT hr = MFCreateSourceReaderFromURL(wurl.c_str(), attrs, &reader);
    if (FAILED(hr) || !reader) {
        cleanup();
        std::lock_guard<std::mutex> lk(state_mtx_);
        status_.active = false;
        status_.loading = false;
        char buf[128]{};
        std::snprintf(buf, sizeof(buf), "Unable to open audio stream or file (0x%08lX)", static_cast<unsigned long>(hr));
        status_.error = buf;
        return;
    }

    reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
    reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), TRUE);

    if (SUCCEEDED(MFCreateMediaType(&out_type)) && out_type) {
        out_type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        out_type->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
        out_type->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, kDefaultChannels);
        out_type->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, kDefaultSampleRate);
        out_type->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 32);
        out_type->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, kDefaultChannels * sizeof(float));
        out_type->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, kDefaultSampleRate * kDefaultChannels * sizeof(float));
        hr = reader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), nullptr, out_type);
    }

    if (FAILED(hr)) {
        cleanup();
        std::lock_guard<std::mutex> lk(state_mtx_);
        status_.active = false;
        status_.loading = false;
        status_.error = "Unsupported audio format";
        return;
    }

    // Query duration if finite track
    int64_t duration_ms = 0;
    PROPVARIANT var;
    PropVariantInit(&var);
    if (SUCCEEDED(reader->GetPresentationAttribute(static_cast<DWORD>(MF_SOURCE_READER_MEDIASOURCE),
                                                 MF_PD_DURATION, &var))) {
        if (var.vt == VT_UI8) {
            duration_ms = static_cast<int64_t>(var.uhVal.QuadPart / 10000ULL);
        }
    }
    PropVariantClear(&var);

    {
        std::lock_guard<std::mutex> lk(state_mtx_);
        status_.loading = false;
        status_.duration_ms = duration_ms;
    }

    std::vector<float> accum;
    accum.reserve(kDefaultFrameSamples * 8);
    const std::vector<float> silence(kDefaultFrameSamples * kDefaultChannels, 0.0f);
    auto next_tick = std::chrono::steady_clock::now();

    while (!stop_flag_.load() && play_gen_.load() == gen) {
        const int64_t req_seek = seek_request_ms_.exchange(-1);
        if (req_seek >= 0) {
            PROPVARIANT spos;
            PropVariantInit(&spos);
            spos.vt = VT_I8;
            spos.hVal.QuadPart = req_seek * 10000LL;
            if (SUCCEEDED(reader->SetCurrentPosition(GUID_NULL, spos))) {
                accum.clear();
                std::lock_guard<std::mutex> lk(state_mtx_);
                status_.position_ms = req_seek;
            }
            PropVariantClear(&spos);
            next_tick = std::chrono::steady_clock::now();
        }

        if (paused_flag_.load()) {
            MediaPcmCallback cb;
            {
                std::lock_guard<std::mutex> clk(cb_mtx_);
                cb = pcm_cb_;
            }
            if (cb) cb(silence.data(), kDefaultFrameSamples);
            next_tick = std::chrono::steady_clock::now() + std::chrono::milliseconds(kFrameDurationMs);
            std::this_thread::sleep_until(next_tick);
            continue;
        }

        DWORD stream_idx = 0;
        DWORD flags = 0;
        LONGLONG timestamp_hns = 0;
        IMFSample* sample = nullptr;
        hr = reader->ReadSample(
            static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM),
            0,
            &stream_idx,
            &flags,
            &timestamp_hns,
            &sample);

        if (FAILED(hr) || (flags & MF_SOURCE_READERF_ERROR)) {
            safe_rel(sample);
            std::lock_guard<std::mutex> lk(state_mtx_);
            status_.error = "Stream interrupted";
            break;
        }

        if (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) {
            reader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), nullptr, out_type);
        }

        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
            safe_rel(sample);
            // Flush remaining frames
            while (accum.size() >= static_cast<size_t>(kDefaultFrameSamples) * kDefaultChannels && !stop_flag_.load()) {
                MediaPcmCallback cb;
                {
                    std::lock_guard<std::mutex> clk(cb_mtx_);
                    cb = pcm_cb_;
                }
                if (cb) cb(accum.data(), kDefaultFrameSamples);
                accum.erase(accum.begin(), accum.begin() + static_cast<size_t>(kDefaultFrameSamples) * kDefaultChannels);
                next_tick += std::chrono::milliseconds(kFrameDurationMs);
                std::this_thread::sleep_until(next_tick);
            }
            std::lock_guard<std::mutex> lk(state_mtx_);
            status_.eof = true;
            break;
        }

        if (sample) {
            {
                std::lock_guard<std::mutex> lk(state_mtx_);
                if (timestamp_hns >= 0) {
                    status_.position_ms = static_cast<int64_t>(timestamp_hns / 10000LL);
                }
            }

            IMFMediaBuffer* media_buf = nullptr;
            if (SUCCEEDED(sample->ConvertToContiguousBuffer(&media_buf)) && media_buf) {
                BYTE* raw = nullptr;
                DWORD raw_len = 0;
                if (SUCCEEDED(media_buf->Lock(&raw, nullptr, &raw_len)) && raw && raw_len >= sizeof(float) * kDefaultChannels) {
                    const size_t flt_count = (raw_len / (sizeof(float) * kDefaultChannels)) * kDefaultChannels;
                    const auto* flt_ptr = reinterpret_cast<const float*>(raw);
                    accum.insert(accum.end(), flt_ptr, flt_ptr + flt_count);
                    media_buf->Unlock();
                }
                safe_rel(media_buf);
            }
            safe_rel(sample);
        } else {
            // Avoid 100% CPU busy-spin on null samples (stream tick / format change)
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }

        while (accum.size() >= static_cast<size_t>(kDefaultFrameSamples) * kDefaultChannels &&
               !stop_flag_.load() && play_gen_.load() == gen) {
            if (paused_flag_.load()) break;
            MediaPcmCallback cb;
            {
                std::lock_guard<std::mutex> clk(cb_mtx_);
                cb = pcm_cb_;
            }
            if (cb) {
                cb(accum.data(), kDefaultFrameSamples);
            }
            accum.erase(accum.begin(), accum.begin() + static_cast<size_t>(kDefaultFrameSamples) * kDefaultChannels);
            next_tick += std::chrono::milliseconds(kFrameDurationMs);
            auto now = std::chrono::steady_clock::now();
            if (now - next_tick > std::chrono::milliseconds(150)) {
                next_tick = now;
            }
            std::this_thread::sleep_until(next_tick);
        }
    }

    cleanup();
    std::lock_guard<std::mutex> lk(state_mtx_);
    if (play_gen_.load() == gen) {
        status_.active = false;
        status_.loading = false;
    }
}

} // namespace syncsonic::win
