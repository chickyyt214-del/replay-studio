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

using namespace geode::prelude;

static void notify(char const* text) {
    Notification::create(text, NotificationIcon::Info)->show();
}

class $modify(StudioPlayLayer, PlayLayer) {
    struct Fields {
        CCDrawNode* hitboxes = nullptr;
    };

    bool init(GJGameLevel* level, bool useReplay, bool dontCreateObjects) {
        auto& s = Session::get();
        s.recording = s.replaying = false;
        s.frames.clear();
        if (!PlayLayer::init(level, useReplay, dontCreateObjects)) return false;
        loadReplay(level->m_levelID.value());

        auto draw = CCDrawNode::create();
        m_objectLayer->addChild(draw, 10000);
        m_fields->hitboxes = draw;
        return true;
    }

    void studioStartRec() {
        auto& s = Session::get();
        studioStopReplay();
        s.frames.clear();
        this->resetLevel();
        s.recording = true;
        notify("Recording");
    }

    void studioStopRec() {
        auto& s = Session::get();
        if (!s.recording) return;
        s.recording = false;
        saveReplay(m_level->m_levelID.value());
        notify("Recording saved");
    }

    void studioStartReplay() {
        auto& s = Session::get();
        studioStopRec();
        if (s.frames.empty()) return notify("Record something first");
        // Test mode stays on until you leave, so replays never save progress
        m_isTestMode = true;
        s.replaying = true;
        s.finished = false;
        s.iconsDirty = true;
        this->resetLevel();
        s.songPending = s.songID != 0;
    }

    void studioStopReplay() {
        auto& s = Session::get();
        if (!s.replaying) return;
        s.replaying = false;
        for (auto p : {m_player1, m_player2}) {
            if (!p) continue;
            auto saved = s.icons;
            s.icons = {};
            applyIcon(p, capture(p).mode);
            s.icons = saved;
        }
        this->resetLevel();
    }

    void playbackStep() {
        auto& s = Session::get();
        double time = m_gameState.m_levelTime;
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

        if (s.songPending && time > 0) {
            s.songPending = false;
            std::string path = MusicDownloadManager::sharedState()->pathForSong(s.songID);
            auto audio = FMODAudioEngine::sharedEngine();
            audio->playMusic(path, false, 0.f, 0);
            float offset = m_levelSettings->m_songOffset + static_cast<float>(time);
            audio->setMusicTimeMS(static_cast<unsigned>(std::max(0.f, offset) * 1000), true, 0);
        }
        if (!s.finished && time >= s.frames.back().time) {
            s.finished = true;
            notify("Replay finished");
        }
    }

    void drawBox(CCRect const& r, ccColor4F color) {
        CCPoint v[] = {
            {r.getMinX(), r.getMinY()}, {r.getMaxX(), r.getMinY()},
            {r.getMaxX(), r.getMaxY()}, {r.getMinX(), r.getMaxY()}
        };
        m_fields->hitboxes->drawPolygon(v, 4, {0, 0, 0, 0}, .5f, color);
    }

    void drawHitboxes() {
        auto draw = m_fields->hitboxes;
        draw->clear();
        if (!Session::get().replaying || !Session::get().hitboxes) return;

        float px = m_player1->getPositionX();
        for (auto obj : CCArrayExt<GameObject*>(m_objects)) {
            if (std::abs(obj->getPositionX() - px) > 600.f) continue;
            auto type = obj->m_objectType;
            if (type == GameObjectType::Decoration) continue;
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
            else drawBox(obj->getObjectRect(), color);
        }
        drawBox(m_player1->getObjectRect(), {1, 1, 0, 1});
        if (m_player2 && m_player2->isVisible()) drawBox(m_player2->getObjectRect(), {1, 1, 0, 1});
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        auto& s = Session::get();
        if (s.replaying) playbackStep();
        else if (s.recording && m_gameState.m_levelTime > 0 && !m_player1->m_isDead) {
            Frame f;
            f.time = m_gameState.m_levelTime;
            f.p1 = capture(m_player1);
            f.dual = m_gameState.m_isDualMode && m_player2;
            if (f.dual) f.p2 = capture(m_player2);
            s.frames.push_back(f);
        }
        if (m_fields->hitboxes) drawHitboxes();
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        // Replayed players follow the recording, so they can't die
        if (Session::get().replaying && object != m_anticheatSpike) return;
        PlayLayer::destroyPlayer(player, object);
        if (object != m_anticheatSpike && player->m_isDead) studioStopRec();
    }

    void levelComplete() {
        if (Session::get().replaying) return;
        studioStopRec();
        PlayLayer::levelComplete();
    }

    void onQuit() {
        auto& s = Session::get();
        studioStopRec();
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

        add(s.recording ? "Stop Rec" : "Record", [this, layer] {
            bool was = Session::get().recording;
            this->onResume(nullptr);
            was ? layer->studioStopRec() : layer->studioStartRec();
        });
        add("Replay", [this, layer] {
            this->onResume(nullptr);
            layer->studioStartReplay();
        });
        if (s.replaying) add("Exit", [this, layer] {
            this->onResume(nullptr);
            layer->studioStopReplay();
        });
        add("Studio", [] { StudioPopup::create()->show(); });
    }
};
