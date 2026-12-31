#pragma once
#include <Geode/Geode.hpp>
#include <array>
#include <chrono>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <string>
#include <type_traits>
#include <vector>
#include "Mic.hpp"

struct PlayerFrame {
    float x = 0, y = 0, rot = 0;
    uint8_t mode = 0;   // cube, ship, ball, ufo, wave, robot, spider, swing
    uint8_t flags = 0;  // 1 = flipped, 2 = mini, 4 = visible
};

struct Frame {
    double time = 0;
    PlayerFrame p1, p2;
    uint8_t dual = 0;
    float camX = 0, camY = 0, layerX = 0, layerY = 0, zoom = 1;
    float base = 0;   // where this frame's attempt starts on a joined timeline
};

struct Attempt {
    std::vector<Frame> frames;
    Mic voice;
    int number = 0;
};

struct RecentAttempt {
    std::vector<Frame> frames;
    Mic voice;
    std::chrono::steady_clock::time_point ended;
};

struct Session {
    bool recording = false;
    bool replaying = false;
    bool hitboxes = true;
    bool songPending = false;
    bool iconsDirty = true;
    bool playing = true;
    bool exitRequested = false;
    double cursor = 0;            // playback position in seconds
    float speed = 1.f;
    std::vector<Frame> original;  // for undoing a trim
    int songID = 0;               // 0 = level's own song
    std::array<int, 8> icons{};   // 0 = your normal icon
    std::vector<Frame> frames;
    std::vector<Frame> attempt;    // attempt being played right now
    std::vector<Frame> lastAttempt;
    std::deque<Attempt> history;   // newest first
    int attemptNumber = 0;
    std::deque<RecentAttempt> recent;           // oldest first, for Clip +5min
    std::vector<std::pair<float, Mic>> voices;  // one per joined attempt
    float playBase = 0;
    bool exportRequested = false, exporting = false;
    bool attemptDone = false;      // set after death or completion until reset

    void commitAttempt() {
        if (!attempt.empty()) {
            lastAttempt = std::move(attempt);
            Mic::last().copy(Mic::attempt().compact());
            Mic::attempt().length = 0;
            if (Mic::last().sound) {
                while (lastAttempt.back().time < Mic::last().end()) {
                    Frame hold = lastAttempt.back();
                    hold.time += 1.0 / 60.0;
                    lastAttempt.push_back(hold);
                }
            }
            history.push_front({lastAttempt, Mic::last(), ++attemptNumber});
            auto limit = geode::Mod::get()->getSettingValue<int64_t>("attempt-history");
            while (history.size() > static_cast<size_t>(limit)) history.pop_back();

            using namespace std::chrono;
            auto now = steady_clock::now();
            auto length = duration_cast<steady_clock::duration>(duration<double>(lastAttempt.back().time));
            recent.push_back({lastAttempt, Mic::last(), now});
            // Keep the newest attempt and whatever ended in the 5 minutes before it
            while (recent.size() > 1 && recent.front().ended < now - length - minutes(5)) recent.pop_front();
        }
        attempt.clear();
    }
    void finishAttempt() {
        commitAttempt();
        attemptDone = true;
    }

    static Session& get();
};

// Works whether Geode hands us a std path or an asp::fs::Path (UTF-8)
template <class T>
std::filesystem::path toStdPath(T const& path) {
    if constexpr (std::is_convertible_v<T const&, std::filesystem::path>) {
        return path;
    }
    else {
        std::string text(path.string());
        return std::filesystem::path(std::u8string(text.begin(), text.end()));
    }
}

PlayerFrame capture(PlayerObject* player);
void apply(PlayerObject* player, PlayerFrame const& a, PlayerFrame const& b, float t);
void applyIcon(PlayerObject* player, int mode);
int normalIcon(int mode);
IconType iconType(int mode);
void saveReplay(int levelID);
void seekReplay(double time, bool reset);
bool loadReplay(int levelID);
bool writeReplay(std::filesystem::path const& path, int levelID, std::vector<Frame> const& frames);
bool readReplay(std::filesystem::path const& path, int levelID, std::vector<Frame>& frames);
