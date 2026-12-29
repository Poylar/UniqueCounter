// Sound.cpp - see Sound.h.
#include "Sound.h"
#include "Currency.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "user32.lib")

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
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

bool Mci(const std::wstring& command, std::wstring* answer = nullptr) {
    wchar_t buf[128] = {};
    const bool ok = ::mciSendStringW(command.c_str(), buf, 127, nullptr) == 0;
    if (answer) *answer = buf;
    return ok;
}

std::filesystem::path FromUtf8(const std::string& s) {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size()));
}

} // namespace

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

int SoundPlayer::Failures() const { const std::lock_guard lock(m_mutex); return m_failures; }
int SoundPlayer::Played() const { const std::lock_guard lock(m_mutex); return m_played; }

void SoundPlayer::Run() {
    for (;;) {
        Job job;
        {
            std::unique_lock lock(m_mutex);
            m_wake.wait(lock, [this] { return m_stop || !m_jobs.empty(); });
            if (m_stop) return;
            job = m_jobs.front();
            m_jobs.pop_front();
        }
        const bool ok = PlayFile(job);
        const std::lock_guard lock(m_mutex);
        ++(ok ? m_played : m_failures);
    }
}

// Opened, played and closed on this thread: an MCI device belongs to the one that opened it.
bool SoundPlayer::PlayFile(const Job& job) {
    std::wstring path = job.file.wstring();
    wchar_t brief[MAX_PATH] = {};   // MCI refuses long paths
    if (path.size() > 100 && ::GetShortPathNameW(path.c_str(), brief, MAX_PATH) != 0) path = brief;
    if (!Mci(L"open \"" + path + L"\" type mpegvideo alias ucsound")) return false;
    Mci(L"setaudio ucsound volume to " + std::to_wstring(job.volume * 10));
    const bool ok = Mci(L"play ucsound");
    const auto until = std::chrono::steady_clock::now() + std::chrono::duration<double>(kLongestSec);
    while (ok && std::chrono::steady_clock::now() < until) {
        MSG msg;
        while (::PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) ::DispatchMessageW(&msg);
        std::wstring mode;
        if (!Mci(L"status ucsound mode", &mode) || mode != L"playing") break;
        std::unique_lock lock(m_mutex);
        if (m_wake.wait_for(lock, std::chrono::milliseconds(40), [this] { return m_stop; })) break;
    }
    Mci(L"close ucsound");
    return ok;
}

} // namespace UniqueCounter
