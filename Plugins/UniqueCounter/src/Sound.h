// Sound.h - the sounds of a listed drop: .wav / .mp3 files in config/sounds, played on a thread of
// its own, so the game's frame never waits for a file. A .wav needs nothing but Windows' wave
// output (a Windows without its media components plays it too); an .mp3 is decoded by Media
// Foundation, else played by the old MCI player, else the built-in sound stands in for it. What
// became of each is told (TakeReports). Three short sounds are written there on the first run.
#pragma once

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace UniqueCounter {

struct SoundReport {
    std::string file;
    std::string error;    // "": played as asked
    bool played = true;   // false: nothing was heard
};

// Samples ready for the wave output.
struct Pcm {
    std::vector<int16_t> samples;
    int channels = 1, rate = 44100;
};
// A RIFF wave of 8, 16, 24 or 32 bits or float; false with the reason else.
bool ReadWave(const std::filesystem::path& file, Pcm& out, std::string& error);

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
    std::vector<SoundReport> TakeReports();

private:
    struct Job { std::filesystem::path file; int volume = 100; };
    void Run();
    SoundReport PlayFile(const Job& job);
    bool PlayPcm(Pcm pcm, int volume, std::string& error);
    bool PlayMci(const std::filesystem::path& file, int volume, std::string& error);
    bool Stopped(double seconds);   // waits that long; true: Stop was asked

    std::filesystem::path m_folder;
    mutable std::mutex m_mutex;
    std::condition_variable m_wake;
    std::deque<Job> m_jobs;
    std::thread m_thread;
    bool m_stop = false;
    std::vector<SoundReport> m_reports;
};

} // namespace UniqueCounter
