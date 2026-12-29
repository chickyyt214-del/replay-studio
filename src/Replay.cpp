#include "Replay.hpp"
#include <fstream>
#include <cmath>

using namespace geode::prelude;

Session& Session::get() {
    static Session session;
    return session;
}

PlayerFrame capture(PlayerObject* p) {
    PlayerFrame f;
    f.x = p->getPositionX();
    f.y = p->getPositionY();
    f.rot = p->getRotation();
    f.mode = p->m_isShip ? 1 : p->m_isBall ? 2 : p->m_isBird ? 3 : p->m_isDart ? 4
           : p->m_isRobot ? 5 : p->m_isSpider ? 6 : p->m_isSwing ? 7 : 0;
    f.flags = (p->m_isUpsideDown ? 1 : 0) | (p->m_vehicleSize < 1.f ? 2 : 0)
            | (p->isVisible() ? 4 : 0);
    return f;
}

static void setMode(PlayerObject* p, int mode, bool on) {
    switch (mode) {
        case 1: p->toggleFlyMode(on, true); break;
        case 2: p->toggleRollMode(on, true); break;
        case 3: p->toggleBirdMode(on, true); break;
        case 4: p->toggleDartMode(on, true); break;
        case 5: p->toggleRobotMode(on, true); break;
        case 6: p->toggleSpiderMode(on, true); break;
        case 7: p->toggleSwingMode(on, true); break;
        default: break;
    }
}

void apply(PlayerObject* p, PlayerFrame const& a, PlayerFrame const& b, float t) {
    auto& s = Session::get();
    auto now = capture(p);
    bool changed = now.mode != a.mode;
    if (changed) {
        setMode(p, now.mode, false);
        setMode(p, a.mode, true);
    }
    bool flipped = a.flags & 1, mini = a.flags & 2;
    if (p->m_isUpsideDown != flipped) p->flipGravity(flipped, true);
    if ((p->m_vehicleSize < 1.f) != mini) p->togglePlayerScale(mini, true);

    // Don't interpolate across teleports
    if (std::abs(b.x - a.x) > 60.f || std::abs(b.y - a.y) > 60.f) t = 0.f;
    CCPoint pos{ a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t };
    p->m_position = pos;
    p->setPosition(pos);
    p->setRotation(a.rot + std::remainder(b.rot - a.rot, 360.f) * t);
    p->setVisible(a.flags & 4);

    if (changed || s.iconsDirty) applyIcon(p, a.mode);
}

IconType iconType(int mode) {
    static constexpr IconType types[] = {
        IconType::Cube, IconType::Ship, IconType::Ball, IconType::Ufo,
        IconType::Wave, IconType::Robot, IconType::Spider, IconType::Swing
    };
    return types[mode];
}

int normalIcon(int mode) {
    auto gm = GameManager::sharedState();
    switch (mode) {
        case 1: return gm->getPlayerShip();
        case 2: return gm->getPlayerBall();
        case 3: return gm->getPlayerBird();
        case 4: return gm->getPlayerDart();
        case 5: return gm->getPlayerRobot();
        case 6: return gm->getPlayerSpider();
        case 7: return gm->getPlayerSwing();
        default: return gm->getPlayerFrame();
    }
}

void applyIcon(PlayerObject* p, int mode) {
    auto& icons = Session::get().icons;
    auto pick = [&](int m) { return icons[m] ? icons[m] : normalIcon(m); };
    switch (mode) {
        case 1: p->updatePlayerShipFrame(pick(1)); p->updatePlayerFrame(pick(0)); break;
        case 2: p->updatePlayerRollFrame(pick(2)); break;
        case 3: p->updatePlayerBirdFrame(pick(3)); p->updatePlayerFrame(pick(0)); break;
        case 4: p->updatePlayerDartFrame(pick(4)); break;
        case 5: p->createRobot(pick(5)); break;
        case 6: p->createSpider(pick(6)); break;
        case 7: p->updatePlayerSwingFrame(pick(7)); break;
        default: p->updatePlayerFrame(pick(0)); break;
    }
}

// One replay per level. Online/main levels only have a stable ID.
static std::filesystem::path replayPath(int levelID) {
    return (Mod::get()->getSaveDir() / fmt::format("{}.rstudio", levelID)).native();
}

void saveReplay(int levelID) {
    auto& frames = Session::get().frames;
    if (levelID <= 0 || frames.empty()) return;  // local levels stay in memory
    std::ofstream out(replayPath(levelID), std::ios::binary);
    uint32_t count = frames.size();
    out.write(reinterpret_cast<char const*>(&count), sizeof(count));
    out.write(reinterpret_cast<char const*>(frames.data()), count * sizeof(Frame));
    if (!out) log::error("Could not save replay");
}

bool loadReplay(int levelID) {
    if (levelID <= 0) return false;
    std::ifstream in(replayPath(levelID), std::ios::binary);
    uint32_t count = 0;
    if (!in.read(reinterpret_cast<char*>(&count), sizeof(count))) return false;
    if (count == 0 || count > 2'000'000) return false;
    std::vector<Frame> frames(count);
    if (!in.read(reinterpret_cast<char*>(frames.data()), count * sizeof(Frame))) return false;
    Session::get().frames = std::move(frames);
    return true;
}
