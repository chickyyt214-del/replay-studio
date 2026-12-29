#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/binding/FMODAudioEngine.hpp>
#include <Geode/binding/MusicDownloadManager.hpp>
#include <algorithm>
#include <cmath>
#include "Replay.hpp"
#include "StudioPopup.hpp"
#include "Mic.hpp"
#include <Geode/loader/GameEvent.hpp>
#include <Geode/loader/SettingV3.hpp>

using namespace geode::prelude;

static void notify(char const* text) {
    Notification::create(text, NotificationIcon::Info)->show();
}

class $modify(StudioPlayLayer, PlayLayer) {
    struct Fields {
        CCDrawNode* hitboxes = nullptr;
    };

    bool init(GJGameLevel* level, bool dontCreateObjects) {
        auto& s = Session::get();
        s.recording = s.replaying = false;
        s.frames.clear();
        s.attempt.clear();
        s.lastAttempt.clear();
        s.original.clear();
        Mic::get().clear();
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        loadReplay(level->m_levelID.value());

        auto draw = CCDrawNode::create();
        m_objectLayer->addChild(draw, 10000);
        m_fields->hitboxes = draw;
        return true;
    }

    void rs_startRecording() {
        auto& s = Session::get();
        rs_stopReplay();
        s.frames.clear();
        this->resetLevel();
        s.recording = true;
        notify("Recording");
    }

    void rs_stopRecording() {
        auto& s = Session::get();
        if (!s.recording) return;
        s.recording = false;
        saveReplay(m_level->m_levelID.value());
        notify("Recording saved");
    }

    void rs_openStudio() {
        rs_startReplay();
        if (Session::get().replaying) StudioPopup::create()->show();
    }

    void rs_clipLastAttempt() {
        auto& s = Session::get();
        rs_stopRecording();
        rs_stopReplay();
        // No finished attempt yet: clip what you have played so far
        auto const& clip = s.lastAttempt.empty() ? s.attempt : s.lastAttempt;
        if (clip.empty()) return notify("Nothing to clip yet");
        s.frames = clip;
        s.original.clear();
        saveReplay(m_level->m_levelID.value());
        rs_openStudio();
    }

    void resetLevel() {
        auto& s = Session::get();
        if (!s.replaying) s.commitAttempt();
        s.attemptDone = false;
        PlayLayer::resetLevel();
    }

    void rs_startReplay() {
        auto& s = Session::get();
        rs_stopRecording();
        if (s.frames.empty()) return notify("Record something first");
        // Test mode stays on until you leave, so replays never save progress
        m_isTestMode = true;
        s.attempt.clear();
        s.replaying = true;
        s.playing = true;
        s.exitRequested = false;
        s.speed = 1.f;
        s.cursor = s.frames.front().time;
        s.iconsDirty = true;
        s.songPending = true;
        this->resetLevel();
    }

    void rs_stopReplay() {
        auto& s = Session::get();
        if (!s.replaying) return;
        s.replaying = false;
        auto channel = FMODAudioEngine::sharedEngine()->m_backgroundMusicChannel;
        channel->setPaused(false);
        channel->setPitch(1.f);
        for (auto p : {m_player1, m_player2}) {
            if (!p) continue;
            auto saved = s.icons;
            s.icons = {};
            applyIcon(p, capture(p).mode);
            s.icons = saved;
        }
        this->resetLevel();
    }

    void rs_playbackStep() {
        auto& s = Session::get();
        if (s.exitRequested) {
            s.exitRequested = false;
            return rs_stopReplay();
        }
        double end = s.frames.back().time;
        if (s.playing) s.cursor = std::min(end, s.cursor + CCDirector::sharedDirector()->getDeltaTime() * s.speed);
        if (s.cursor >= end) s.playing = false;
        double time = s.cursor;
        auto next = std::upper_bound(s.frames.begin(), s.frames.end(), time,
            [](double t, Frame const& f) { return t < f.time; });
        auto const& b = next == s.frames.end() ? s.frames.back() : *next;
        auto const& a = next == s.frames.begin() ? s.frames.front() : *(next - 1);
        float t = b.time > a.time ? std::clamp((time - a.time) / (b.time - a.time), 0.0, 1.0) : 0.f;

        apply(m_player1, a.p1, b.p1, t);
        if (m_player2) {
            if (a.dual) apply(m_player2, a.p2, b.p2, t);
            else m_player2->setVisible(false);
        }
        s.iconsDirty = false;

        auto audio = FMODAudioEngine::sharedEngine();
        if (s.songPending && m_gameState.m_levelTime > 0) {
            s.songPending = false;
            if (s.songID) {
                std::string path = MusicDownloadManager::sharedState()->pathForSong(s.songID);
                audio->playMusic(path, false, 0.f, 0);
            }
            float offset = m_levelSettings->m_songOffset + static_cast<float>(time);
            audio->setMusicTimeMS(static_cast<unsigned>(std::max(0.f, offset) * 1000), true, 0);
        }
        audio->m_backgroundMusicChannel->setPaused(!s.playing);
        audio->m_backgroundMusicChannel->setPitch(s.speed);
    }

    void rs_drawQuad(CCPoint center, float w, float h, float degrees, ccColor4F color) {
        float angle = -degrees * 0.0174533f, c = std::cos(angle), n = std::sin(angle);
        CCPoint v[4] = {{-w / 2, -h / 2}, {w / 2, -h / 2}, {w / 2, h / 2}, {-w / 2, h / 2}};
        for (auto& p : v) p = center + ccp(p.x * c - p.y * n, p.x * n + p.y * c);
        m_fields->hitboxes->drawPolygon(v, 4, {0, 0, 0, 0}, .5f, color);
    }

    void rs_drawBox(CCRect const& r, ccColor4F color) {
        rs_drawQuad({r.getMidX(), r.getMidY()}, r.size.width, r.size.height, 0, color);
    }

    void rs_drawPlayer(PlayerObject* p) {
        auto r = p->getObjectRect();
        CCPoint mid{r.getMidX(), r.getMidY()};
        rs_drawQuad(mid, r.size.width, r.size.height, p->getRotation(), {.55f, 0, 0, 1});  // rotates
        rs_drawBox(r, {1, 0, 0, 1});                                                      // never rotates
        rs_drawQuad(mid, r.size.width * .3f, r.size.height * .3f, 0, {0, .2f, 1, 1});
    }

    void rs_drawHitboxes() {
        auto draw = m_fields->hitboxes;
        draw->clear();
        if (!Session::get().replaying || !Session::get().hitboxes) return;

        float px = m_player1->getPositionX();
        for (auto obj : CCArrayExt<GameObject*>(m_objects)) {
            if (std::abs(obj->getPositionX() - px) > 600.f) continue;
            auto type = obj->m_objectType;
            int id = obj->m_objectID;
            bool speedPortal = (id >= 200 && id <= 203) || id == 1334;
            if (type == GameObjectType::Decoration) continue;
            if (type == GameObjectType::Modifier && !speedPortal) continue;  // triggers
            bool isHazard = type == GameObjectType::Hazard || type == GameObjectType::AnimatedHazard;
            bool isSolid = type == GameObjectType::Solid || type == GameObjectType::Slope;
            char const* toggle = isHazard ? "show-hazards" : isSolid ? "show-solids" : "show-interactables";
            if (!Mod::get()->getSettingValue<bool>(toggle)) continue;
            bool hazard = type == GameObjectType::Hazard || type == GameObjectType::AnimatedHazard;
            bool solid = type == GameObjectType::Solid || type == GameObjectType::Slope;
            ccColor4F color = hazard ? ccColor4F{1, 0, 0, 1}
                            : solid ? ccColor4F{0, .4f, 1, 1} : ccColor4F{0, 1, 0, 1};
            if (obj->m_objectRadius > 0) {
                CCPoint v[24];
                float radius = obj->m_objectRadius * std::max(obj->getScaleX(), obj->getScaleY());
                for (int i = 0; i < 24; i++) {
                    float angle = i * 6.2831853f / 24;
                    v[i] = obj->getPosition() + ccp(std::cos(angle), std::sin(angle)) * radius;
                }
                draw->drawPolygon(v, 24, {0, 0, 0, 0}, .5f, color);
            }
            else rs_drawBox(obj->getObjectRect(), color);
        }
        if (!Mod::get()->getSettingValue<bool>("show-player")) return;
        rs_drawPlayer(m_player1);
        if (m_player2 && m_player2->isVisible()) rs_drawPlayer(m_player2);
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        auto& s = Session::get();
        if (s.replaying) rs_playbackStep();
        else if (!s.attemptDone && m_gameState.m_levelTime > 0 && !m_player1->m_isDead) {
            Frame f;
            f.time = m_gameState.m_levelTime;
            f.p1 = capture(m_player1);
            f.dual = m_gameState.m_isDualMode && m_player2;
            if (f.dual) f.p2 = capture(m_player2);
            if (s.attempt.size() < 2'000'000) s.attempt.push_back(f);
            if (s.recording && s.frames.size() < 2'000'000) s.frames.push_back(f);
        }
        if (m_fields->hitboxes) rs_drawHitboxes();
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        // Replayed players follow the recording, so they can't die
        if (Session::get().replaying && object != m_anticheatSpike) return;
        PlayLayer::destroyPlayer(player, object);
        if (object != m_anticheatSpike && player->m_isDead) {
            Session::get().finishAttempt();
            rs_stopRecording();
        }
    }

    void levelComplete() {
        if (Session::get().replaying) return;
        Session::get().finishAttempt();
        rs_stopRecording();
        PlayLayer::levelComplete();
    }

    void onQuit() {
        auto& s = Session::get();
        rs_stopRecording();
        s.replaying = false;
        PlayLayer::onQuit();
    }
};

class $modify(GJBaseGameLayer) {
    void handleButton(bool down, int button, bool isPlayer1) {
        if (Session::get().replaying) return;
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }
};

class $modify(StudioPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        auto win = CCDirector::sharedDirector()->getWinSize();
        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        this->addChild(menu, 10);

        float y = win.height / 2 + 45;
        auto add = [&](char const* text, geode::Function<void()> action) {
            auto sprite = ButtonSprite::create(text);
            sprite->setScale(.55f);
            auto button = CCMenuItemExt::createSpriteExtra(sprite,
                [action = std::move(action)](auto) mutable { action(); });
            button->setPosition({win.width - 45, y});
            menu->addChild(button);
            y -= 30;
        };
        auto& s = Session::get();
        auto layer = static_cast<StudioPlayLayer*>(PlayLayer::get());
        if (!layer) return;

        // Copy what we need first: onResume destroys this menu and its callbacks
        add(s.recording ? "Stop Rec" : "Record", [this, layer] {
            auto game = layer;
            bool was = Session::get().recording;
            this->onResume(nullptr);
            was ? game->rs_stopRecording() : game->rs_startRecording();
        });
        add("Clip Last", [this, layer] {
            auto game = layer;
            this->onResume(nullptr);
            game->rs_clipLastAttempt();
        });
        add("Studio", [this, layer] {
            auto game = layer;
            this->onResume(nullptr);
            game->rs_openStudio();
        });
        if (s.replaying) add("Exit", [this, layer] {
            auto game = layer;
            this->onResume(nullptr);
            game->rs_stopReplay();
        });
    }
};

$on_game(Loaded) {
    char const* keys[] = {"key-play", "key-in", "key-out", "key-trim", "key-undo", "key-back", "key-forward", "key-mic"};
    for (int i = 0; i < 8; i++) {
        listenForKeybindSettingPresses(keys[i], [i](Keybind const&, bool down, bool repeat, double) {
            if (down && !repeat && StudioPopup::s_open) StudioPopup::s_open->key(i);
        });
    }
}
