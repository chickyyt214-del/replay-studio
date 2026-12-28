#pragma once
#include <Geode/Geode.hpp>
#include <array>
#include <cstdint>
#include <vector>

struct PlayerFrame {
    float x = 0, y = 0, rot = 0;
    uint8_t mode = 0;   // cube, ship, ball, ufo, wave, robot, spider, swing
    uint8_t flags = 0;  // 1 = flipped, 2 = mini, 4 = visible
};

struct Frame {
    double time = 0;
    PlayerFrame p1, p2;
    uint8_t dual = 0;
};

struct Session {
    bool recording = false;
    bool replaying = false;
    bool hitboxes = false;
    bool songPending = false;
    bool iconsDirty = true;
    bool finished = false;
    int songID = 0;               // 0 = level's own song
    std::array<int, 8> icons{};   // 0 = your normal icon
    std::vector<Frame> frames;

    static Session& get();
};

PlayerFrame capture(PlayerObject* player);
void apply(PlayerObject* player, PlayerFrame const& a, PlayerFrame const& b, float t);
void applyIcon(PlayerObject* player, int mode);
int normalIcon(int mode);
IconType iconType(int mode);
void saveReplay(int levelID);
bool loadReplay(int levelID);
