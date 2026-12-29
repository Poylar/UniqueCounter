// Sound.cpp - see Sound.h.
#include "Sound.h"
#include "Currency.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "mfuuid.lib")   // ids only: mfplat.dll and mfreadwrite.dll may be missing

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <initializer_list>

namespace UniqueCounter {

namespace {

constexpr double kLongestSec = 10.0;   // a whole song is cut here
constexpr size_t kMostWaiting = 3;

struct Note { double at, hz, length; };

// 16-bit mono PCM: struck notes with an overtone, fading out.
void WriteWav(const std::filesystem::path& file, std::initializer_list<Note> notes) {
    constexpr int kRate = 44100;
    double end = 0.0;
    for (const Note& n : notes) end = (std::max)(end, n.at + n.length);
    std::vector<int16_t> pcm(static_cast<size_t>(end * kRate));
    for (size_t i = 0; i < pcm.size(); ++i) {
        double v = 0.0;
        for (const Note& n : notes) {
            const double t = static_cast<double>(i) / kRate - n.at;
            if (t < 0.0 || t > n.length) continue;
            const double fade = (std::min)(1.0, t / 0.004) * std::exp(-5.0 * t / n.length) * (std::min)(1.0, (n.length - t) / 0.02);
            const double w = 6.283185307179586 * n.hz * t;
            v += fade * (std::sin(w) + 0.35 * std::sin(2.0 * w) + 0.12 * std::sin(3.01 * w));
        }
        pcm[i] = static_cast<int16_t>(std::clamp(v * 0.33, -1.0, 1.0) * 32000.0);
    }
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    const auto put = [&](uint32_t v, int bytes) { for (int i = 0; i < bytes; ++i) out.put(static_cast<char>(v >> (8 * i) & 255)); };
    const uint32_t size = static_cast<uint32_t>(pcm.size() * 2);
    out.write("RIFF", 4); put(36 + size, 4); out.write("WAVEfmt ", 8);
    put(16, 4); put(1, 2); put(1, 2); put(kRate, 4); put(kRate * 2, 4); put(2, 2); put(16, 2);
    out.write("data", 4); put(size, 4);
    out.write(reinterpret_cast<const char*>(pcm.data()), size);
}

MCIERROR Mci(const std::wstring& command, std::wstring* answer = nullptr) {
    wchar_t buf[128] = {};
    const MCIERROR r = ::mciSendStringW(command.c_str(), buf, 127, nullptr);
    if (answer) *answer = buf;
    return r;
}

std::filesystem::path FromUtf8(const std::string& s) {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size()));
}

std::string Utf8(const std::filesystem::path& p) {
    const std::u8string s = p.u8string();
    return std::string(reinterpret_cast<const char*>(s.data()), s.size());
}

template <class T>
struct Com {
    T* p = nullptr;
    ~Com() { if (p) p->Release(); }
    T* operator->() const { return p; }
};

std::string Hr(const char* what, HRESULT hr) {
    char buf[80];
    std::snprintf(buf, sizeof(buf), "%s 0x%08lX", what, static_cast<unsigned long>(hr));
    return buf;
}

// An .mp3 (or whatever this Windows knows) as samples. The libraries are loaded here, so that the
// plugin itself runs on a Windows without them.
bool Decode(const std::filesystem::path& file, Pcm& out, std::string& error) {
    struct Lib {
        HMODULE plat = ::LoadLibraryExW(L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        HMODULE read = ::LoadLibraryExW(L"mfreadwrite.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        ~Lib() { if (read) ::FreeLibrary(read); if (plat) ::FreeLibrary(plat); }
    } lib;
    if (!lib.plat || !lib.read) { error = "no Media Foundation"; return false; }
    const auto start = reinterpret_cast<decltype(&MFStartup)>(::GetProcAddress(lib.plat, "MFStartup"));
    const auto stop = reinterpret_cast<decltype(&MFShutdown)>(::GetProcAddress(lib.plat, "MFShutdown"));
    const auto type = reinterpret_cast<decltype(&MFCreateMediaType)>(::GetProcAddress(lib.plat, "MFCreateMediaType"));
    const auto open = reinterpret_cast<decltype(&MFCreateSourceReaderFromURL)>(::GetProcAddress(lib.read, "MFCreateSourceReaderFromURL"));
    if (!start || !stop || !type || !open) { error = "no Media Foundation"; return false; }
    HRESULT hr = start(MF_VERSION, MFSTARTUP_LITE);
    if (FAILED(hr)) { error = Hr("MFStartup", hr); return false; }
    {
        const DWORD audio = static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM);
        Com<IMFSourceReader> reader;
        Com<IMFMediaType> want, got;
        hr = open(file.c_str(), nullptr, &reader.p);
        if (SUCCEEDED(hr)) hr = type(&want.p);
        if (SUCCEEDED(hr)) hr = want->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        if (SUCCEEDED(hr)) hr = want->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
        if (SUCCEEDED(hr)) hr = want->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        if (SUCCEEDED(hr)) hr = reader->SetCurrentMediaType(audio, nullptr, want.p);
        if (SUCCEEDED(hr)) hr = reader->GetCurrentMediaType(audio, &got.p);
        UINT32 channels = 0, rate = 0;
        if (SUCCEEDED(hr)) hr = got->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &channels);
        if (SUCCEEDED(hr)) hr = got->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate);
        if (SUCCEEDED(hr) && (channels == 0 || rate == 0)) hr = E_FAIL;
        while (SUCCEEDED(hr) && out.samples.size() < static_cast<size_t>(kLongestSec * rate) * channels) {
            Com<IMFSample> sample;
            Com<IMFMediaBuffer> buffer;
            DWORD flags = 0;
            hr = reader->ReadSample(audio, 0, nullptr, &flags, nullptr, &sample.p);
            if (FAILED(hr) || (flags & MF_SOURCE_READERF_ENDOFSTREAM)) break;
            if (!sample.p) continue;
            BYTE* data = nullptr;
            DWORD size = 0;
            hr = sample->ConvertToContiguousBuffer(&buffer.p);
            if (SUCCEEDED(hr)) hr = buffer->Lock(&data, nullptr, &size);
            if (FAILED(hr)) break;
            const size_t at = out.samples.size();
            out.samples.resize(at + size / 2);
            std::memcpy(out.samples.data() + at, data, size / 2 * 2);
            buffer->Unlock();
        }
        out.channels = static_cast<int>(channels);
        out.rate = static_cast<int>(rate);
    }
    stop();
    if (!out.samples.empty()) return true;
    error = Hr("not decoded", hr);
    return false;
}

} // namespace

bool ReadWave(const std::filesystem::path& file, Pcm& out, std::string& error) {
    std::ifstream in(file, std::ios::binary);
    if (!in.is_open()) { error = "cannot open the file"; return false; }
    const std::vector<char> b((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const auto num = [&](size_t at, int bytes) {
        uint32_t v = 0;
        for (int i = 0; i < bytes; ++i) v |= static_cast<uint32_t>(static_cast<unsigned char>(b[at + static_cast<size_t>(i)])) << (8 * i);
        return v;
    };
    if (b.size() < 12 || std::memcmp(b.data(), "RIFF", 4) != 0 || std::memcmp(b.data() + 8, "WAVE", 4) != 0) {
        error = "not a wave file";
        return false;
    }
    uint32_t format = 0, bits = 0;
    for (size_t at = 12; at + 8 <= b.size();) {
        const size_t size = num(at + 4, 4), from = at + 8, to = (std::min)(b.size(), from + size);
        if (std::memcmp(b.data() + at, "fmt ", 4) == 0 && to - from >= 16) {
            format = num(from, 2);
            out.channels = static_cast<int>(num(from + 2, 2));
            out.rate = static_cast<int>(num(from + 4, 4));
            bits = num(from + 14, 2);
            if (format == 0xFFFE && to - from >= 26) format = num(from + 24, 2);
        } else if (std::memcmp(b.data() + at, "data", 4) == 0) {
            const size_t wide = bits / 8;
            const bool known = (format == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32)) || (format == 3 && bits == 32);
            if (!known || out.channels < 1 || out.channels > 8 || out.rate < 4000 || out.rate > 384000) {
                error = "wave format " + std::to_string(format) + ", " + std::to_string(bits) + " bits";
                return false;
            }
            const size_t count = (std::min)((to - from) / wide, static_cast<size_t>(kLongestSec * out.rate) * static_cast<size_t>(out.channels));
            out.samples.resize(count);
            for (size_t i = 0; i < count; ++i) {
                const size_t p = from + i * wide;
                if (format == 3) {
                    float v = 0.0f;
                    std::memcpy(&v, b.data() + p, 4);
                    out.samples[i] = static_cast<int16_t>(v > 1.0f ? 32767 : v > -1.0f ? static_cast<int>(v * 32767.0f) : -32767);   // a NaN too
                } else if (bits == 8) {
                    out.samples[i] = static_cast<int16_t>((static_cast<int>(num(p, 1)) - 128) * 256);
                } else {
                    out.samples[i] = static_cast<int16_t>(num(p + wide - 2, 2));   // the upper 16 bits
                }
            }
            return true;
        }
        at = from + size + (size & 1);
    }
    error = "no sound in the file";
    return false;
}

void SoundPlayer::SetFolder(const std::filesystem::path& folder) {
    m_folder = folder;
    if (folder.empty()) return;
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    const auto make = [&](const char* name, std::initializer_list<Note> notes) {
        if (!std::filesystem::exists(folder / name, ec)) WriteWav(folder / name, notes);
    };
    make(kDefaultSound, { { 0.0, 880.0, 0.5 }, { 0.11, 1318.5, 0.9 } });
    make("bell.wav", { { 0.0, 1046.5, 1.6 }, { 0.0, 1567.98, 1.0 } });
    make("fanfare.wav", { { 0.0, 523.25, 0.4 }, { 0.12, 659.26, 0.4 }, { 0.24, 783.99, 0.4 }, { 0.36, 1046.5, 1.2 } });
}

std::vector<std::string> SoundPlayer::List() const {
    std::vector<std::string> out;
    if (m_folder.empty()) return out;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(m_folder, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code type;
        if (!it->is_regular_file(type)) continue;
        const std::u8string name = it->path().filename().u8string();
        const std::string s(reinterpret_cast<const char*>(name.data()), name.size());
        const std::string low = LowerAscii(s);
        if (low.size() > 4 && (low.ends_with(".wav") || low.ends_with(".mp3"))) out.push_back(s);
    }
    std::sort(out.begin(), out.end());
    return out;
}

void SoundPlayer::Play(const std::string& name, int volume) {
    if (name.empty() || volume <= 0 || m_folder.empty()) return;
    Job job{ m_folder / FromUtf8(name), (std::min)(volume, 100) };
    std::error_code ec;
    if (!std::filesystem::exists(job.file, ec)) job.file = m_folder / kDefaultSound;
    {
        const std::lock_guard lock(m_mutex);
        if (m_jobs.size() >= kMostWaiting ||
            std::any_of(m_jobs.begin(), m_jobs.end(), [&](const Job& j) { return j.file == job.file; })) return;
        m_jobs.push_back(std::move(job));
    }
    if (!m_thread.joinable()) m_thread = std::thread([this] { Run(); });
    m_wake.notify_all();
}

void SoundPlayer::Stop() {
    {
        const std::lock_guard lock(m_mutex);
        m_stop = true;
        m_jobs.clear();
    }
    m_wake.notify_all();
    if (m_thread.joinable()) m_thread.join();
    m_stop = false;
}

std::vector<SoundReport> SoundPlayer::TakeReports() {
    const std::lock_guard lock(m_mutex);
    std::vector<SoundReport> out;
    out.swap(m_reports);
    return out;
}

void SoundPlayer::Run() {
    const HRESULT com = ::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    for (;;) {
        Job job;
        {
            std::unique_lock lock(m_mutex);
            m_wake.wait(lock, [this] { return m_stop || !m_jobs.empty(); });
            if (m_stop) break;
            job = m_jobs.front();
            m_jobs.pop_front();
        }
        SoundReport report = PlayFile(job);
        const std::lock_guard lock(m_mutex);
        if (m_reports.size() < 20) m_reports.push_back(std::move(report));
    }
    if (SUCCEEDED(com)) ::CoUninitialize();
}

bool SoundPlayer::Stopped(double seconds) {
    std::unique_lock lock(m_mutex);
    return m_wake.wait_for(lock, std::chrono::duration<double>(seconds), [this] { return m_stop; });
}

SoundReport SoundPlayer::PlayFile(const Job& job) {
    SoundReport r;
    r.file = Utf8(job.file.filename());
    Pcm pcm;
    const bool wave = LowerAscii(r.file).ends_with(".wav");
    if (wave ? ReadWave(job.file, pcm, r.error) : Decode(job.file, pcm, r.error)) {
        r.played = PlayPcm(std::move(pcm), job.volume, r.error);
        if (r.played) r.error.clear();
        return r;
    }
    std::string mci;
    if (PlayMci(job.file, job.volume, mci)) {
        r.error.clear();
        return r;
    }
    r.error += "; " + mci;
    std::string own;
    r.played = ReadWave(m_folder / kDefaultSound, pcm, own) && PlayPcm(std::move(pcm), job.volume, own);
    if (!r.played) r.error += "; " + own;
    return r;
}

bool SoundPlayer::PlayPcm(Pcm pcm, int volume, std::string& error) {
    const size_t channels = static_cast<size_t>((std::max)(1, pcm.channels));
    pcm.samples.resize((std::min)(pcm.samples.size() / channels, static_cast<size_t>(kLongestSec * pcm.rate)) * channels);
    if (pcm.samples.empty()) { error = "no samples"; return false; }
    const double gain = volume / 100.0;
    for (int16_t& v : pcm.samples) v = static_cast<int16_t>(v * gain);
    WAVEFORMATEX f{};
    f.wFormatTag = WAVE_FORMAT_PCM;
    f.nChannels = static_cast<WORD>(channels);
    f.nSamplesPerSec = static_cast<DWORD>(pcm.rate);
    f.wBitsPerSample = 16;
    f.nBlockAlign = static_cast<WORD>(channels * 2);
    f.nAvgBytesPerSec = f.nSamplesPerSec * f.nBlockAlign;
    HWAVEOUT out = nullptr;
    if (const MMRESULT r = ::waveOutOpen(&out, WAVE_MAPPER, &f, 0, 0, CALLBACK_NULL); r != MMSYSERR_NOERROR) {
        error = "waveOutOpen " + std::to_string(r) + (::waveOutGetNumDevs() == 0 ? " (no sound device)" : "");
        return false;
    }
    WAVEHDR h{};
    h.lpData = reinterpret_cast<LPSTR>(pcm.samples.data());
    h.dwBufferLength = static_cast<DWORD>(pcm.samples.size() * 2);
    MMRESULT r = ::waveOutPrepareHeader(out, &h, sizeof(h));
    if (r == MMSYSERR_NOERROR) r = ::waveOutWrite(out, &h, sizeof(h));
    if (r == MMSYSERR_NOERROR) {
        const double length = static_cast<double>(pcm.samples.size() / channels) / pcm.rate;
        const auto until = std::chrono::steady_clock::now() + std::chrono::duration<double>(length + 2.0);
        while ((static_cast<volatile WAVEHDR&>(h).dwFlags & WHDR_DONE) == 0 && std::chrono::steady_clock::now() < until)
            if (Stopped(0.02)) break;
    } else {
        error = "waveOutWrite " + std::to_string(r);
    }
    ::waveOutReset(out);
    ::waveOutUnprepareHeader(out, &h, sizeof(h));
    ::waveOutClose(out);
    return r == MMSYSERR_NOERROR;
}

// Opened, played and closed on this thread: an MCI device belongs to the one that opened it.
bool SoundPlayer::PlayMci(const std::filesystem::path& file, int volume, std::string& error) {
    std::wstring path = file.wstring();
    wchar_t brief[MAX_PATH] = {};   // MCI refuses long paths
    if (path.size() > 100 && ::GetShortPathNameW(path.c_str(), brief, MAX_PATH) != 0) path = brief;
    if (const MCIERROR e = Mci(L"open \"" + path + L"\" type mpegvideo alias ucsound"); e != 0) {
        error = "MCI " + std::to_string(e);
        return false;
    }
    Mci(L"setaudio ucsound volume to " + std::to_wstring(volume * 10));
    const MCIERROR played = Mci(L"play ucsound");
    if (played != 0) error = "MCI play " + std::to_string(played);
    const auto until = std::chrono::steady_clock::now() + std::chrono::duration<double>(kLongestSec);
    while (played == 0 && std::chrono::steady_clock::now() < until) {
        MSG msg;
        while (::PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) ::DispatchMessageW(&msg);
        std::wstring mode;
        if (Mci(L"status ucsound mode", &mode) != 0 || mode != L"playing" || Stopped(0.04)) break;
    }
    Mci(L"close ucsound");
    return played == 0;
}

} // namespace UniqueCounter
