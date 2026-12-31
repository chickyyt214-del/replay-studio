#pragma once
// MP4 export (Windows). Video frames are piped to ffmpeg, audio is added afterwards.
#include <Geode/Geode.hpp>
#include <Geode/binding/MusicDownloadManager.hpp>
#include <Geode/binding/LevelTools.hpp>
#include <Geode/utils/file.hpp>
#include <algorithm>
#include <chrono>
#include <fstream>
#include "Replay.hpp"

#ifdef GEODE_IS_WINDOWS
namespace exporter {
    using namespace geode::prelude;
    inline HANDLE process = nullptr, input = nullptr;
    inline int width = 0, height = 0;
    inline std::vector<unsigned char> pixels;
    inline std::filesystem::path folder, video, output;

    inline void toast(char const* text) {
        Notification::create(text, NotificationIcon::Info)->show();
    }
    inline std::wstring quoted(std::filesystem::path const& path) {
        return L"\"" + path.wstring() + L"\"";
    }
    inline std::filesystem::path ffmpeg() {
        return toStdPath(Mod::get()->getConfigDir()) / "ffmpeg.exe";
    }

    inline HANDLE run(std::wstring const& args, HANDLE stdIn) {
        std::wstring command = quoted(ffmpeg()) + L" -y -loglevel error " + args;
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        startup.dwFlags = STARTF_USESTDHANDLES;
        startup.hStdInput = stdIn;
        PROCESS_INFORMATION info{};
        if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                            nullptr, nullptr, &startup, &info)) return nullptr;
        CloseHandle(info.hThread);
        return info.hProcess;
    }

    inline bool wait(HANDLE handle) {
        if (!handle) return false;
        WaitForSingleObject(handle, INFINITE);
        DWORD code = 1;
        GetExitCodeProcess(handle, &code);
        CloseHandle(handle);
        return code == 0;
    }

    inline bool begin(int levelID) {
        if (!std::filesystem::exists(ffmpeg())) {
            toast("Put ffmpeg.exe in the mod's config folder first");
            file::openFolder(Mod::get()->getConfigDir());
            return false;
        }
        folder = toStdPath(Mod::get()->getConfigDir()) / "videos";
        std::error_code error;
        std::filesystem::create_directories(folder, error);
        auto stamp = std::chrono::system_clock::now().time_since_epoch() / std::chrono::seconds(1);
        video = folder / "temp.mp4";
        output = folder / fmt::format("level_{}_{}.mp4", levelID, stamp);

        auto size = CCDirector::sharedDirector()->getOpenGLView()->getFrameSize();
        width = static_cast<int>(size.width);
        height = static_cast<int>(size.height);
        pixels.resize(static_cast<size_t>(width) * height * 3);

        SECURITY_ATTRIBUTES attributes{sizeof(attributes), nullptr, TRUE};
        HANDLE read = nullptr;
        if (!CreatePipe(&read, &input, &attributes, 0)) return false;
        SetHandleInformation(input, HANDLE_FLAG_INHERIT, 0);
        auto args = L"-f rawvideo -pix_fmt rgb24 -s " + std::to_wstring(width) + L"x" + std::to_wstring(height) +
            L" -r 60 -i - -vf vflip,scale=trunc(iw/2)*2:trunc(ih/2)*2 -c:v libx264 -preset veryfast "
            L"-crf 20 -pix_fmt yuv420p " + quoted(video);
        process = run(args, read);
        CloseHandle(read);
        if (!process) CloseHandle(input);
        return process != nullptr;
    }

    // Call just before the buffers are swapped. False if ffmpeg stopped.
    inline bool capture() {
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
        DWORD written = 0;
        return WriteFile(input, pixels.data(), static_cast<DWORD>(pixels.size()), &written, nullptr)
            && written == pixels.size();
    }

    // Puts every voice on the video's timeline, with pauses, delay and volume
    inline bool writeMic(std::filesystem::path const& path, double from, double seconds) {
        auto& s = Session::get();
        std::vector<Mic> voices;
        for (auto const& [base, voice] : s.voices) voices.push_back(voice);
        if (s.voices.empty()) voices.push_back(Mic::get());
        std::erase_if(voices, [](Mic const& v) { return !v.sound || v.length <= 0; });
        if (voices.empty()) return false;

        int rate = voices[0].rate, channels = voices[0].channels;
        float volume = Mod::get()->getSavedValue<int64_t>("mic-volume", 100) / 100.f;
        double delay = Mod::get()->getSavedValue<int64_t>("mic-delay", 0) / 1000.0;
        size_t frames = static_cast<size_t>(seconds * rate);
        std::vector<int16_t> mix(frames * channels, 0);

        for (auto& voice : voices) {
            if (voice.rate != rate || voice.channels != channels) continue;
            size_t total = static_cast<size_t>(voice.length * rate);
            void *data = nullptr, *extra = nullptr;
            unsigned int size = 0, extraSize = 0;
            if (voice.sound->lock(0, total * channels * 2, &data, &extra, &size, &extraSize) != FMOD_OK) continue;
            auto samples = static_cast<int16_t const*>(data);
            size_t gap = 0;
            double skipped = 0;
            for (size_t i = 0; i < frames; i++) {
                double time = from + static_cast<double>(i) / rate;
                while (gap < voice.gaps.size() && voice.gaps[gap].first <= time) skipped += voice.gaps[gap++].second;
                double offset = time - voice.start - delay + skipped;
                if (time < voice.start || offset < 0) continue;
                size_t at = static_cast<size_t>(offset * rate);
                if (at >= size / (2u * channels)) continue;
                for (int c = 0; c < channels; c++) {
                    int value = mix[i * channels + c] + static_cast<int>(samples[at * channels + c] * volume);
                    mix[i * channels + c] = static_cast<int16_t>(std::clamp(value, -32768, 32767));
                }
            }
            voice.sound->unlock(data, extra, size, extraSize);
        }

        std::ofstream out(path, std::ios::binary);
        auto put = [&out](uint32_t value, int bytes) { out.write(reinterpret_cast<char const*>(&value), bytes); };
        uint32_t dataSize = mix.size() * 2;
        out << "RIFF"; put(36 + dataSize, 4); out << "WAVEfmt ";
        put(16, 4); put(1, 2); put(channels, 2); put(rate, 4); put(rate * channels * 2, 4);
        put(channels * 2, 2); put(16, 2); out << "data"; put(dataSize, 4);
        out.write(reinterpret_cast<char const*>(mix.data()), dataSize);
        return static_cast<bool>(out);
    }

    // songOffset is the level's own start offset. Blocks while ffmpeg finishes.
    inline void finish(GJGameLevel* level, float songOffset) {
        auto& s = Session::get();
        s.exporting = false;
        CloseHandle(input);
        if (!wait(process)) return toast("Video export failed");

        double from = s.frames.front().time, to = std::min(s.cursor, s.frames.back().time);
        std::filesystem::path song;
        int songID = s.songID ? s.songID : level->m_songID;
        std::string name = songID
            ? std::string(MusicDownloadManager::sharedState()->pathForSong(songID))
            : std::string(CCFileUtils::sharedFileUtils()->fullPathForFilename(
                std::string(LevelTools::getAudioFileName(level->m_audioTrack)).c_str(), false));
        song = std::filesystem::path(std::u8string(name.begin(), name.end()));

        std::wstring inputs = L"-i " + quoted(video), filter, labels;
        int count = 0;
        // One piece of music for each joined attempt
        for (size_t first = 0, i = 1; std::filesystem::exists(song) && i <= s.frames.size(); i++) {
            if (i < s.frames.size() && s.frames[i].base == s.frames[first].base) continue;
            double start = std::max(from, s.frames[first].time);
            double length = std::min(to, s.frames[i - 1].time) - start;
            if (length > 0) {
                count++;
                inputs += L" -i " + quoted(song);
                auto tag = L"[a" + std::to_wstring(count) + L"]";
                filter += L"[" + std::to_wstring(count) + L":a]atrim=start=" +
                    std::to_wstring(std::max(0.0, songOffset + start - s.frames[first].base)) +
                    L":duration=" + std::to_wstring(length) + L",asetpts=PTS-STARTPTS,adelay=" +
                    std::to_wstring(static_cast<int>((start - from) * 1000)) + L":all=1,volume=" +
                    std::to_wstring(Mod::get()->getSavedValue<int64_t>("level-volume", 100) / 100.0) +
                    tag + L";";
                labels += tag;
            }
            first = i;
        }
        auto wav = folder / "temp.wav";
        if (writeMic(wav, from, to - from)) {
            count++;
            inputs += L" -i " + quoted(wav);
            labels += L"[" + std::to_wstring(count) + L":a]";
        }

        std::error_code error;
        bool done = false;
        if (count) {
            filter += labels + L"amix=inputs=" + std::to_wstring(count) + L":duration=longest:normalize=0,apad[out]";
            done = wait(run(inputs + L" -filter_complex \"" + filter +
                L"\" -map 0:v -map [out] -c:v copy -c:a aac -shortest " + quoted(output), nullptr));
        }
        if (done) std::filesystem::remove(video, error);
        else std::filesystem::rename(video, output, error);
        std::filesystem::remove(wav, error);
        toast(done || !count ? "Video saved" : "Saved without audio");
        file::openFolder(Mod::get()->getConfigDir());  // videos is inside
    }
}
#endif
