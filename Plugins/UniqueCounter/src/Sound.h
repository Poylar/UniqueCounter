// Sound.h - the sounds of a listed drop: .wav / .mp3 files in config/sounds, played by Windows
// itself (MCI) on a thread of its own, so the game's frame never waits for a file. Three short
// sounds are written there on the first run; the player's own files lie beside them.
#pragma once

#include <condition_variable>
#include <deque>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace UniqueCounter {

class SoundPlayer {
public:
    ~SoundPlayer() { Stop(); }
    // The folder, made with the built-in sounds when they are missing.
    void SetFolder(const std::filesystem::path& folder);
    const std::filesystem::path& Folder() const { return m_folder; }
    // The .wav and .mp3 files there (UTF-8 names, sorted).
    std::vector<std::string> List() const;
    // Queued; one already waiting is not queued twice. A file that is gone: the built-in sound.
    // volume: 0 to 100. Returns at once.
    void Play(const std::string& name, int volume);
    void Stop();   // silence, and the thread ends
    int Failures() const;
    int Played() const;

private:
    struct Job { std::filesystem::path file; int volume = 100; };
    void Run();
    bool PlayFile(const Job& job);

    std::filesystem::path m_folder;
    mutable std::mutex m_mutex;
    std::condition_variable m_wake;
    std::deque<Job> m_jobs;
    std::thread m_thread;
    bool m_stop = false;
    int m_failures = 0, m_played = 0;
};

} // namespace UniqueCounter
