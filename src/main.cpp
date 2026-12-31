#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/EndLevelLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/binding/FMODAudioEngine.hpp>
#include <Geode/binding/MusicDownloadManager.hpp>
#include <algorithm>
#include <cmath>
#include "Replay.hpp"
#include "StudioPopup.hpp"
#include "Mic.hpp"
#include "Export.hpp"
#include <Geode/modify/CCEGLView.hpp>
#include <Geode/loader/GameEvent.hpp>
#include <Geode/loader/SettingV3.hpp>

using namespace geode::prelude;

static void notify(char const* text) {
    Notification::create(text, NotificationIcon::Info)->show();
}

class $modify(StudioPlayLayer, PlayLayer) {
    struct Fields {
        CCDrawNode* hitboxes = nullptr;
        CCLabelBMFont* micLabel = nullptr;
    };

    bool init(GJGameLevel* level, bool dontCreateObjects) {
        auto& s = Session::get();
        s.recording = s.replaying = false;
        s.frames.clear();
        s.attempt.clear();
        s.lastAttempt.clear();
        s.history.clear();
        s.recent.clear();
        s.voices.clear();
        s.attemptNumber = 0;
        s.original.clear();
        for (int i = 0; i < 4; i++) Mic::slot(i).clear();
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        loadReplay(level->m_levelID.value());

        auto draw = CCDrawNode::create();
        m_objectLayer->addChild(draw, 10000);
        m_fields->hitboxes = draw;

        auto mic = CCLabelBMFont::create("MIC", "bigFont.fnt");
        mic->setScale(.35f);
        mic->setColor({255, 60, 60});
        mic->setPosition({24.f, CCDirector::sharedDirector()->getWinSize().height - 12.f});
        mic->setVisible(false);
        this->addChild(mic, 1000);
        m_fields->micLabel = mic;
        return true;
    }

    void rs_startRecording() {
        auto& s = Session::get();
        rs_stopReplay();
        s.frames.clear();
        s.voices.clear();
        this->resetLevel();
        s.recording = true;
        notify("Recording");
    }

    void rs_stopRecording() {
        auto& s = Session::get();
        if (!s.recording) return;
        s.recording = false;
        if (Mic::attempt().recording) {
            Mic::attempt().stop();
            Mic::get().copy(Mic::attempt());
        }
        else Mic::get().copy(Mic::last());
        saveReplay(m_level->m_levelID.value());
        notify("Recording saved");
    }

    void rs_openStudio() {
        rs_startReplay();
        if (Session::get().replaying) StudioPopup::create()->show();
    }

    void rs_clipAttempt(size_t index) {
        auto& s = Session::get();
        rs_stopRecording();
        rs_stopReplay();
        if (index >= s.history.size()) return;
        auto picked = s.history[index];  // copy: resets can change the list
        Mic::attempt().stop();
        s.frames = picked.frames;
        Mic::get().copy(picked.voice);
        s.voices.clear();
        s.original.clear();
        saveReplay(m_level->m_levelID.value());
        rs_openStudio();
    }

    void rs_clipFiveMinutes() {
        auto& s = Session::get();
        // Take the running attempt too, right up to this button press
        if (!s.replaying) {
            s.commitAttempt();
            s.attemptDone = true;
        }
        rs_stopRecording();
        rs_stopReplay();
        auto list = s.recent;  // copy: resets can change it
        if (list.empty()) return notify("Nothing to clip yet");

        s.frames.clear();
        s.voices.clear();
        s.original.clear();
        Mic::attempt().stop();
        Mic::get().clear();
        double base = 0;
        for (auto const& part : list) {
            for (auto frame : part.frames) {
                frame.base = static_cast<float>(base);
                frame.time += frame.base;
                s.frames.push_back(frame);
            }
            if (part.voice.sound) {
                Mic voice = part.voice;
                voice.start += static_cast<float>(base);
                for (auto& gap : voice.gaps) gap.first += static_cast<float>(base);
                s.voices.push_back({static_cast<float>(base), voice});
            }
            base = s.frames.back().time + .05;
        }
        saveReplay(m_level->m_levelID.value());
        rs_openStudio();
    }

    // The voice that belongs to the attempt being shown
    void rs_useVoice(float base) {
        auto& s = Session::get();
        if (s.voices.empty() || Mic::get().recording) return;
        for (auto const& [start, voice] : s.voices)
            if (start == base) return Mic::get().copy(voice);
        Mic::get().clear();
    }

    void rs_clipLastAttempt() {
        auto& s = Session::get();
        rs_stopRecording();
        rs_stopReplay();
        // No finished attempt yet: clip what you have played so far
        auto const& clip = s.lastAttempt.empty() ? s.attempt : s.lastAttempt;
        if (clip.empty()) return notify("Nothing to clip yet");
        Mic::attempt().stop();
        Mic::get().copy(s.lastAttempt.empty() ? Mic::attempt() : Mic::last());
        s.frames = clip;
        s.voices.clear();
        s.original.clear();
        saveReplay(m_level->m_levelID.value());
        rs_openStudio();
    }

    void rs_quietReset() {
        int attempts = m_attempts;
        int total = m_level->m_attempts.value();
        PlayLayer::resetLevel();
        m_attempts = attempts;
        m_level->m_attempts = total;
        if (m_attemptLabel) m_attemptLabel->setString(fmt::format("Attempt {}", attempts).c_str());
    }

    void resetLevel() {
        auto& s = Session::get();
        if (!s.replaying) s.commitAttempt();
        s.attemptDone = false;
        if (s.replaying) rs_quietReset();
        else PlayLayer::resetLevel();
    }

    void rs_startReplay() {
        auto& s = Session::get();
        rs_stopRecording();
        if (s.frames.empty()) return notify("Record something first");
        // Test mode stays on until you leave, so replays never save progress
        m_isTestMode = true;
        s.attempt.clear();
        Mic::attempt().stop();
        Mic::attempt().length = 0;
        s.replaying = true;
        s.playing = true;
        s.exitRequested = false;
        s.speed = 1.f;
        s.cursor = s.frames.front().time;
        s.playBase = s.frames.front().base;
        rs_useVoice(s.playBase);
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
        channel->setVolume(FMODAudioEngine::sharedEngine()->m_musicVolume);
        for (auto p : {m_player1, m_player2}) {
            if (!p) continue;
            auto saved = s.icons;
            s.icons = {};
            applyIcon(p, capture(p).mode);
            s.icons = saved;
        }
        rs_quietReset();
    }

    // Rebuild the wave trail from the recording, one point per turn
    void rs_waveTrail(PlayerObject* player, int index, bool second) {
        auto trail = player->m_waveTrail;
        auto& frames = Session::get().frames;
        auto at = [&](int i) -> PlayerFrame const& { return second ? frames[i].p2 : frames[i].p1; };
        if (!trail || at(index).mode != 4) return;

        std::vector<CCPoint> points{{at(index).x, at(index).y}};
        for (int i = index - 1; i >= 0 && at(i).mode == 4 && frames[i].base == frames[index].base; i--) {
            CCPoint next{at(i).x, at(i).y};
            auto last = points.back();
            if (std::abs(last.x - next.x) > 60.f || std::abs(last.y - next.y) > 60.f) break;
            if (points.size() > 1) {
                auto before = points[points.size() - 2];
                float cross = (last.x - before.x) * (next.y - before.y) - (last.y - before.y) * (next.x - before.x);
                if (std::abs(cross) < 2.f) points.pop_back();  // still a straight line
            }
            points.push_back(next);
            if (at(index).x - next.x > 700.f) break;
        }
        trail->m_pointArray->removeAllObjects();
        for (auto it = points.rbegin(); it + 1 != points.rend(); ++it) trail->addPoint(*it);
        trail->m_currentPoint = points.front();
        trail->updateStroke(0.f);
    }

    void rs_playbackStep() {
        auto& s = Session::get();
        if (s.exitRequested) {
            s.exitRequested = false;
            return rs_stopReplay();
        }
        double end = s.frames.back().time;
        if (s.playing) s.cursor = std::min(end, s.cursor + (s.exporting ? 1.0 / 60 : CCDirector::sharedDirector()->getDeltaTime() * s.speed));
        if (s.cursor >= end) s.playing = false;
        double time = s.cursor;
        auto next = std::upper_bound(s.frames.begin(), s.frames.end(), time,
            [](double t, Frame const& f) { return t < f.time; });
        auto const& b = next == s.frames.end() ? s.frames.back() : *next;
        auto const& a = next == s.frames.begin() ? s.frames.front() : *(next - 1);
        float t = b.time > a.time ? std::clamp((time - a.time) / (b.time - a.time), 0.0, 1.0) : 0.f;
        if (a.base != b.base) t = 0.f;
        // A new attempt on a joined timeline: restart the level like it did
        if (a.base != s.playBase) {
            s.playBase = a.base;
            rs_quietReset();
            rs_useVoice(a.base);
            s.songPending = true;
            s.iconsDirty = true;
        }

        apply(m_player1, a.p1, b.p1, t);
        if (m_player2) {
            if (a.dual) apply(m_player2, a.p2, b.p2, t);
            else m_player2->setVisible(false);
        }
        s.iconsDirty = false;

        CCPoint camera{a.camX + (b.camX - a.camX) * t, a.camY + (b.camY - a.camY) * t};
        CCPoint layer{a.layerX + (b.layerX - a.layerX) * t, a.layerY + (b.layerY - a.layerY) * t};
        m_gameState.m_cameraPosition = camera;
        m_objectLayer->setPosition(layer);
        m_objectLayer->setScale(a.zoom);

        int index = static_cast<int>(&a - s.frames.data());
        rs_waveTrail(m_player1, index, false);
        if (m_player2 && a.dual) rs_waveTrail(m_player2, index, true);

        auto audio = FMODAudioEngine::sharedEngine();
        if (s.songPending && m_gameState.m_levelTime > 0) {
            s.songPending = false;
            if (s.songID) {
                std::string path = MusicDownloadManager::sharedState()->pathForSong(s.songID);
                audio->playMusic(path, false, 0.f, 0);
            }
            float offset = m_levelSettings->m_songOffset + static_cast<float>(time - a.base);
            audio->setMusicTimeMS(static_cast<unsigned>(std::max(0.f, offset) * 1000), true, 0);
        }
        audio->m_backgroundMusicChannel->setPaused(!s.playing);
        audio->m_backgroundMusicChannel->setPitch(s.speed);
        float level = Mod::get()->getSavedValue<int64_t>("level-volume", 100) / 100.f;
        audio->m_backgroundMusicChannel->setVolume(s.exporting ? 0.f : audio->m_musicVolume * level);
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

    void rs_drawSlope(GameObject* obj, ccColor4F color) {
        auto r = obj->getObjectRect();
        float angle = -obj->getRotation() * 0.0174533f, c = std::cos(angle), n = std::sin(angle);
        CCPoint v[3] = {{-1, -1}, {1, -1}, {1, 1}};
        for (auto& p : v) {
            float x = obj->isFlipX() ? -p.x : p.x, y = obj->isFlipY() ? -p.y : p.y;
            p = ccp(r.getMidX() + (x * c - y * n) * r.size.width / 2,
                    r.getMidY() + (x * n + y * c) * r.size.height / 2);
        }
        m_fields->hitboxes->drawPolygon(v, 3, {0, 0, 0, 0}, .5f, color);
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
            else if (type == GameObjectType::Slope) rs_drawSlope(obj, color);
            else rs_drawBox(obj->getObjectRect(), color);
        }
        if (!Mod::get()->getSettingValue<bool>("show-player")) return;
        rs_drawPlayer(m_player1);
        if (m_player2 && m_player2->isVisible()) rs_drawPlayer(m_player2);
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        auto& s = Session::get();
        if (!s.replaying && !s.attemptDone && m_gameState.m_levelTime > 0 && !m_player1->m_isDead) {
            Frame f;
            f.time = m_gameState.m_levelTime;
            f.camX = m_gameState.m_cameraPosition.x;
            f.camY = m_gameState.m_cameraPosition.y;
            f.layerX = m_objectLayer->getPositionX();
            f.layerY = m_objectLayer->getPositionY();
            f.zoom = m_objectLayer->getScale();
            if (Mod::get()->getSettingValue<bool>("mic-record")) {
                if (s.attempt.empty()) Mic::attempt().record(f.time);
                else Mic::attempt().resume(f.time);
            }
            f.p1 = capture(m_player1);
            f.dual = m_gameState.m_isDualMode && m_player2;
            if (f.dual) f.p2 = capture(m_player2);
            if (s.attempt.size() < 2'000'000) s.attempt.push_back(f);
            if (s.recording && s.frames.size() < 2'000'000) s.frames.push_back(f);
        }
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        // Replayed players follow the recording, so they can't die
        if (Session::get().replaying && object != m_anticheatSpike) return;
        PlayLayer::destroyPlayer(player, object);
        if (object != m_anticheatSpike && player->m_isDead) {
            Session::get().attemptDone = true;
            rs_stopRecording();
        }
    }

    void levelComplete() {
        if (Session::get().replaying) return;
        Session::get().attemptDone = true;
        rs_stopRecording();
        PlayLayer::levelComplete();
    }

    void onQuit() {
        auto& s = Session::get();
        rs_stopRecording();
        if (s.replaying) {
            auto audio = FMODAudioEngine::sharedEngine();
            audio->m_backgroundMusicChannel->setPitch(1.f);
            audio->m_backgroundMusicChannel->setVolume(audio->m_musicVolume);
        }
        s.replaying = false;
#ifdef GEODE_IS_WINDOWS
        if (s.exporting) exporter::finish(m_level, m_levelSettings->m_songOffset);
#endif
        Mic::attempt().stop();
        PlayLayer::onQuit();
    }
};

class $modify(GJBaseGameLayer) {
    void update(float dt) {
        auto play = PlayLayer::get();
        if (!play || static_cast<GJBaseGameLayer*>(play) != this) return GJBaseGameLayer::update(dt);
        auto& s = Session::get();
        // Paused in Studio means the whole level stands still
        if (s.exportRequested) {
            s.exportRequested = false;
#ifdef GEODE_IS_WINDOWS
            if (s.replaying && exporter::begin(play->m_level->m_levelID.value())) {
                s.speed = 1.f;
                s.playing = true;
                seekReplay(s.frames.front().time, true);
                s.exporting = true;
            }
#endif
        }
        GJBaseGameLayer::update(s.exporting ? 1.f / 60 : s.replaying ? (s.playing ? dt * s.speed : 0.f) : dt);
        auto layer = static_cast<StudioPlayLayer*>(play);
        if (s.replaying) layer->rs_playbackStep();
        if (layer->m_fields->hitboxes) layer->rs_drawHitboxes();
        if (layer->m_fields->micLabel) layer->m_fields->micLabel->setVisible(Mic::attempt().recording);
    }

    void handleButton(bool down, int button, bool isPlayer1) {
        if (Session::get().replaying) return;
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }
};

class AttemptsMenu : public geode::Popup {
    CCMenu* m_list = nullptr;
    PauseLayer* m_pause = nullptr;
    int m_page = 0;

    void addRow(std::string const& text, CCPoint pos, geode::Function<void()> action) {
        auto sprite = ButtonSprite::create(text.c_str());
        sprite->setScale(.55f);
        auto button = CCMenuItemExt::createSpriteExtra(sprite,
            [action = std::move(action)](auto) mutable { action(); });
        button->setPosition(pos);
        m_list->addChild(button);
    }

    void fill() {
        // Rebuilt one frame later, never while one of its buttons is running
        m_list->removeAllChildren();
        auto& history = Session::get().history;
        int count = history.size();
        int pages = std::max(1, (count + 4) / 5);
        m_page = (m_page + pages) % pages;
        for (int i = m_page * 5; i < count && i < m_page * 5 + 5; i++) {
            auto const& a = history[i];
            double seconds = a.frames.back().time - a.frames.front().time;
            auto text = fmt::format("Attempt {}  -  {:.1f}s{}", a.number, seconds, a.voice.sound ? "  MIC" : "");
            addRow(text, {150.f, 185.f - (i % 5) * 30.f}, [this, i] {
                auto pause = m_pause;
                auto game = static_cast<StudioPlayLayer*>(PlayLayer::get());
                this->onClose(nullptr);
                pause->onResume(nullptr);
                if (game) game->rs_clipAttempt(i);
            });
        }
        if (!count) addRow("No attempts yet", {150.f, 125.f}, [] {});
        if (pages > 1) {
            addRow("<", {60.f, 28.f}, [this] { m_page--; this->scheduleOnce(schedule_selector(AttemptsMenu::redraw), 0.f); });
            addRow(">", {240.f, 28.f}, [this] { m_page++; this->scheduleOnce(schedule_selector(AttemptsMenu::redraw), 0.f); });
        }
    }
    void redraw(float) { fill(); }

    bool setup(PauseLayer* pause) {
        if (!Popup::init(300.f, 240.f)) return false;
        m_pause = pause;
        this->setTitle("Recent Attempts");
        m_list = CCMenu::create();
        m_list->setPosition({0, 0});
        m_mainLayer->addChild(m_list);
        fill();
        handleTouchPriority(this);
        return true;
    }
public:
    static AttemptsMenu* create(PauseLayer* pause) {
        auto ret = new AttemptsMenu();
        if (ret->setup(pause)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

#ifdef GEODE_IS_WINDOWS
class $modify(CCEGLView) {
    void swapBuffers() {
        auto& s = Session::get();
        auto play = PlayLayer::get();
        if (s.exporting && play) {
            bool ok = exporter::capture();
            if (!ok || s.cursor >= s.frames.back().time)
                exporter::finish(play->m_level, play->m_levelSettings->m_songOffset);
        }
        CCEGLView::swapBuffers();
    }
};
#endif

class $modify(StudioPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        Mic::attempt().pause();
#ifdef GEODE_IS_WINDOWS
        if (Session::get().exporting && PlayLayer::get())
            exporter::finish(PlayLayer::get()->m_level, PlayLayer::get()->m_levelSettings->m_songOffset);
#endif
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
        add("Clip +5min", [this, layer] {
            auto game = layer;
            this->onResume(nullptr);
            game->rs_clipFiveMinutes();
        });
        add("Attempts", [this] { AttemptsMenu::create(this)->show(); });
        add("Mic Setup", [] { showMicMenu(); });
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

class $modify(EndLevelLayer) {
    void customSetup() {
        EndLevelLayer::customSetup();
        auto win = CCDirector::sharedDirector()->getWinSize();
        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        m_mainLayer->addChild(menu, 20);

        auto sprite = ButtonSprite::create("Clip +5min");
        sprite->setScale(.55f);
        auto button = CCMenuItemExt::createSpriteExtra(sprite, [this](auto) {
            auto game = static_cast<StudioPlayLayer*>(PlayLayer::get());
            if (!game) return;
            this->onReplay(nullptr);  // closes the end screen
            game->rs_clipFiveMinutes();
        });
        button->setPosition({win.width - 55, win.height / 2});
        menu->addChild(button);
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
