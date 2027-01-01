#include "StudioPopup.hpp"
#include "Replay.hpp"
#include <Geode/binding/MusicDownloadManager.hpp>
#include <Geode/binding/SongInfoObject.hpp>
#include <memory>
#include <Geode/binding/PlayLayer.hpp>
#include <Geode/utils/file.hpp>
#include <Geode/utils/async.hpp>

using namespace geode::prelude;

static void toast(char const* text) {
    Notification::create(text, NotificationIcon::Info)->show();
}

static int currentLevel() {
    auto layer = PlayLayer::get();
    return layer ? layer->m_level->m_levelID.value() : -1;
}

static file::FilePickOptions pickOptions() {
    file::FilePickOptions options;
    options.filters = {{"Replay Studio recording", {"*.rstudio"}}};
    return options;
}

static void exportReplay() {
    auto frames = Session::get().frames;
    int level = currentLevel();
    if (frames.empty()) return toast("Record or clip something first");
    async::spawn(
        file::pick(file::PickMode::SaveFile, pickOptions()),
        [frames = std::move(frames), level](Result<std::optional<asp::fs::Path>> result) {
            if (result.isErr()) return toast("Could not open the file picker");
            auto chosen = result.unwrap();
            if (!chosen) return;
            auto path = toStdPath(*chosen);
            if (path.extension().empty()) path += ".rstudio";
            toast(writeReplay(path, level, frames) ? "File saved" : "Could not save file");
        }
    );
}

static void importReplay() {
    int level = currentLevel();
    async::spawn(
        file::pick(file::PickMode::OpenFile, pickOptions()),
        [level](Result<std::optional<asp::fs::Path>> result) {
            if (result.isErr()) return toast("Could not open the file picker");
            auto chosen = result.unwrap();
            if (!chosen || currentLevel() != level) return;
            auto& s = Session::get();
            if (s.recording) return toast("Stop recording first");
            toast(readReplay(toStdPath(*chosen), level, s.frames)
                ? "Loaded" : "Bad file or different level");
            s.voices.clear();
            s.original.clear();
            seekReplay(0, true);
        }
    );
}

#include <Geode/binding/SimplePlayer.hpp>
#include "Mic.hpp"
#include <Geode/ui/GeodeUI.hpp>
#include <Geode/binding/PlatformToolbox.hpp>

static void addButton(CCMenu* menu, char const* text, float x, float y, geode::Function<void()> action) {
    auto sprite = ButtonSprite::create(text);
    sprite->setScale(.5f);
    auto button = CCMenuItemExt::createSpriteExtra(sprite,
        [action = std::move(action)](auto) mutable { action(); });
    button->setPosition({x, y});
    menu->addChild(button);
}

template <class T>
static T* make() {
    auto ret = new T();
    if (ret->init()) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}

class SongMenu : public Popup {
    CCMenu* m_list = nullptr;
    int m_page = 0;

    void fill() {
        m_list->removeAllChildren();
        std::vector<std::pair<int, std::string>> songs{{0, "Level song"}};
        if (auto saved = MusicDownloadManager::sharedState()->getDownloadedSongs()) {
            for (auto song : CCArrayExt<SongInfoObject*>(saved))
                songs.push_back({song->m_songID, std::string(song->m_songName)});
        }
        int pages = (songs.size() + 4) / 5;
        m_page = (m_page + pages) % pages;
        for (int i = 0; i < 5 && m_page * 5 + i < static_cast<int>(songs.size()); i++) {
            auto [id, name] = songs[m_page * 5 + i];
            if (name.size() > 28) name = name.substr(0, 28) + "...";
            if (id == Session::get().songID) name = "> " + name;
            addButton(m_list, name.c_str(), 150.f, 180.f - i * 30.f, [id] {
                Session::get().songID = id;
                seekReplay(Session::get().cursor, true);
                toast("Song swapped");
            });
        }
    }
public:
    bool init() {
        if (!Popup::init(300.f, 240.f)) return false;
        this->setTitle("Swap Song");
        m_list = CCMenu::create();
        m_list->setPosition({0, 0});
        m_mainLayer->addChild(m_list);
        addButton(m_buttonMenu, "<", 60.f, 25.f, [this] { m_page--; fill(); });
        addButton(m_buttonMenu, ">", 240.f, 25.f, [this] { m_page++; fill(); });
        fill();
        handleTouchPriority(this);
        return true;
    }
};

class IconMenu : public Popup {
    CCMenu* m_grid = nullptr;
    int m_mode = 0;
    int m_page = 0;

    void fill() {
        static constexpr char const* names[] = {"Cube", "Ship", "Ball", "UFO", "Wave", "Robot", "Spider", "Swing"};
        auto gm = GameManager::sharedState();
        auto type = iconType(m_mode);
        std::vector<int> ids;
        for (int id = 1; id <= gm->countForType(type); id++)
            if (gm->isIconUnlocked(id, type)) ids.push_back(id);
        int pages = std::max<int>(1, (ids.size() + 23) / 24);
        m_page = (m_page + pages) % pages;
        this->setTitle(fmt::format("{} {}/{}", names[m_mode], m_page + 1, pages));
        m_grid->removeAllChildren();
        for (int i = 0; i < 24 && m_page * 24 + i < static_cast<int>(ids.size()); i++) {
            int id = ids[m_page * 24 + i];
            auto icon = SimplePlayer::create(0);
            icon->updatePlayerFrame(id, type);
            icon->setScale(.75f);
            if (Session::get().icons[m_mode] != id) icon->setColor({130, 130, 130});
            auto holder = CCNode::create();
            holder->setContentSize({36, 36});
            icon->setPosition({18, 18});
            holder->addChild(icon);
            auto button = CCMenuItemExt::createSpriteExtra(holder, [this, id](auto) {
                Session::get().icons[m_mode] = id;
                Session::get().iconsDirty = true;
                // Rebuild next frame, not while this button is still running
                this->scheduleOnce(schedule_selector(IconMenu::redraw), 0.f);
            });
            button->setPosition({40.f + (i % 8) * 40.f, 160.f - (i / 8) * 40.f});
            m_grid->addChild(button);
        }
    }
    void redraw(float) { fill(); }
public:
    bool init() {
        if (!Popup::init(360.f, 240.f)) return false;
        m_grid = CCMenu::create();
        m_grid->setPosition({0, 0});
        m_mainLayer->addChild(m_grid);
        addButton(m_buttonMenu, "Mode", 180.f, 25.f, [this] { m_mode = (m_mode + 1) % 8; m_page = 0; fill(); });
        addButton(m_buttonMenu, "<", 50.f, 25.f, [this] { m_page--; fill(); });
        addButton(m_buttonMenu, ">", 310.f, 25.f, [this] { m_page++; fill(); });
        addButton(m_buttonMenu, "Normal", 110.f, 25.f, [this] {
            Session::get().icons[m_mode] = 0;
            Session::get().iconsDirty = true;
            fill();
        });
        fill();
        handleTouchPriority(this);
        return true;
    }
};

static constexpr float LEFT = 60.f, WIDTH = 365.f;

static int saved(char const* key, int fallback) {
    return static_cast<int>(Mod::get()->getSavedValue<int64_t>(key, fallback));
}

class VolumeMenu : public Popup {
    void addSetting(char const* name, char const* key, char const* unit,
                    int fallback, int step, int low, int high, float y) {
        auto label = CCLabelBMFont::create("", "bigFont.fnt");
        label->setPosition({150.f, y});
        m_mainLayer->addChild(label);
        auto show = [label, name, key, unit, fallback] {
            label->setString(fmt::format("{}: {}{}", name, saved(key, fallback), unit).c_str());
            label->limitLabelWidth(180.f, .45f, .1f);
        };
        for (int dir : {-1, 1}) {
            addButton(m_buttonMenu, dir < 0 ? "-" : "+", dir < 0 ? 35.f : 265.f, y, [=] {
                int value = std::clamp(saved(key, fallback) + dir * step, low, high);
                Mod::get()->setSavedValue<int64_t>(key, value);
                show();
            });
        }
        show();
    }
public:
    bool init() override {
        if (!Popup::init(300.f, 180.f)) return false;
        this->setTitle("Volume");
        addSetting("Mic", "mic-volume", "%", 100, 10, 0, 300, 120.f);
        addSetting("Level", "level-volume", "%", 100, 10, 0, 200, 80.f);
        addSetting("Mic delay", "mic-delay", " ms", 0, 10, -500, 500, 40.f);
        return true;
    }
};
static constexpr float PREVIEW = .52f, LIFT = 74.f;  // size and height of the video window

static void shrinkGame(float scale, float lift) {
    if (auto game = PlayLayer::get()) {
        game->setScale(scale);
        game->setPosition({0, lift});
    }
}

class MicMenu : public Popup {
    CCMenu* m_list = nullptr;
    CCDrawNode* m_meter = nullptr;
    CCLabelBMFont* m_status = nullptr;
    int m_page = 0;
    float m_time = 0;
    int m_state = 0;  // 0 idle, 1 recording, 2 playing back

    void fill() {
        m_list->removeAllChildren();
        auto devices = Mic::devices();
        int current = Mic::chosenDriver();
        int count = devices.size();
        int pages = std::max(1, (count + 3) / 4);
        m_page = (m_page + pages) % pages;
        for (int i = m_page * 4; i < count && i < m_page * 4 + 4; i++) {
            auto [id, name] = devices[i];
            std::string text = name.size() > 34 ? name.substr(0, 34) + "..." : name;
            if (id == current) text = "> " + text;
            addButton(m_list, text.c_str(), 180.f, 190.f - (i % 4) * 27.f, [this, name] {
                stopAll();
                Mod::get()->setSavedValue<std::string>("mic-name", name);
                // Rebuild next frame, not while this button is still running
                this->scheduleOnce(schedule_selector(MicMenu::redraw), 0.f);
            });
        }
        if (!count) addButton(m_list, "No microphone (Windows only)", 180.f, 150.f, [] {});
    }
    void redraw(float) { fill(); }

    // Only one recording per device, so end the others first
    void stopAll() {
        Mic::attempt().stop();
        Mic::get().stop();
        Mic::test().halt();
        Mic::test().stop();
        m_state = 0;
    }
    void test() {
        stopAll();
        if (!Mic::test().record(0)) return m_status->setString("Could not open the microphone");
        m_state = 1;
        m_time = 0;
    }
    void update(float dt) override {
        auto& mic = Mic::test();
        float level = 0;
        if (m_state == 1) {
            m_time += dt;
            level = mic.level();
            m_status->setString("Speak or click...");
            if (m_time >= 3.f) {
                mic.stop();
                m_state = 2;
                m_time = 0;
            }
        }
        else if (m_state == 2) {
            mic.sync(m_time, true, 1.f);
            m_time += dt;
            m_status->setString("Playing back");
            if (m_time >= mic.length) {
                mic.halt();
                m_state = 0;
                m_status->setString("Press Test again if needed");
            }
        }
        m_meter->clear();
        auto bar = [this](float width, ccColor4F color) {
            if (width < 1) return;
            CCPoint v[] = {{80, 55}, {80 + width, 55}, {80 + width, 65}, {80, 65}};
            m_meter->drawPolygon(v, 4, color, 0, color);
        };
        bar(200.f, {0, 0, 0, .5f});
        bar(200.f * std::min(level, 1.f), {.2f, .9f, .3f, 1});
    }
    void onClose(CCObject* sender) override {
        stopAll();
        Popup::onClose(sender);
    }
public:
    bool init() override {
        if (!Popup::init(360.f, 250.f)) return false;
        this->setTitle("Microphone");
        m_list = CCMenu::create();
        m_list->setPosition({0, 0});
        m_mainLayer->addChild(m_list);
        m_meter = CCDrawNode::create();
        m_mainLayer->addChild(m_meter);
        m_status = CCLabelBMFont::create("Pick a device, then press Test", "bigFont.fnt");
        m_status->setScale(.35f);
        m_status->setPosition({180.f, 80.f});
        m_mainLayer->addChild(m_status);
        addButton(m_buttonMenu, "Test (3s)", 180.f, 28.f, [this] { test(); });
        addButton(m_buttonMenu, "<", 40.f, 28.f, [this] { m_page--; fill(); });
        addButton(m_buttonMenu, ">", 320.f, 28.f, [this] { m_page++; fill(); });
        fill();
        this->scheduleUpdate();
        handleTouchPriority(this);
        return true;
    }
};

void showMicMenu() {
    make<MicMenu>()->show();
}

StudioPopup* StudioPopup::create() {
    return make<StudioPopup>();
}

bool StudioPopup::init() {
    if (!Popup::init(440.f, 170.f)) return false;
    m_noElasticity = true;
    auto win = CCDirector::sharedDirector()->getWinSize();
    m_mainLayer->setScale(.85f);
    m_mainLayer->setPositionY(m_mainLayer->getPositionY() - win.height / 2 + 75.f);

    // Cover everything outside the video window
    auto frame = CCDrawNode::create();
    float w = win.width * PREVIEW, h = win.height * PREVIEW;
    float x1 = (win.width - w) / 2, x2 = x1 + w;
    float y1 = win.height / 2 + LIFT - h / 2, y2 = y1 + h;
    auto cover = [frame](float left, float bottom, float right, float top) {
        CCPoint v[] = {{left, bottom}, {right, bottom}, {right, top}, {left, top}};
        ccColor4F dark{.1f, .1f, .12f, 1};
        frame->drawPolygon(v, 4, dark, 0, dark);
    };
    cover(0, 0, win.width, y1);
    cover(0, y2, win.width, win.height);
    cover(0, y1, x1, y2);
    cover(x2, y1, win.width, y2);
    this->addChild(frame, -1);
    shrinkGame(PREVIEW, LIFT);

    auto label = [this](char const* text, float x, float y) {
        auto node = CCLabelBMFont::create(text, "bigFont.fnt");
        node->setPosition({x, y});
        node->setScale(.3f);
        m_mainLayer->addChild(node, 2);
        return node;
    };
    m_info = label("", 220, 155);
    label("VIDEO", 32, 130);
    label("AUDIO", 32, 105);
    m_tracks = CCDrawNode::create();
    m_mainLayer->addChild(m_tracks, 1);
    m_song = label("", 242, 110);
    
    auto gear = CCSprite::createWithSpriteFrameName("GJ_optionsBtn_001.png");
    gear->setScale(.35f);
    auto gearButton = CCMenuItemExt::createSpriteExtra(gear, [](auto) {
        openSettingsPopup(Mod::get());
    });
    gearButton->setPosition({395.f, 14.f});
    m_buttonMenu->addChild(gearButton);

    auto row = [this](char const* text, float x, float y, geode::Function<void()> f) {
        addButton(m_buttonMenu, text, x, y, std::move(f));
    };
    row("Play", 45, 70, [this] { key(0); });
    row("In", 95, 70, [this] { key(1); });
    row("Out", 140, 70, [this] { key(2); });
    row("Trim", 195, 70, [this] { key(3); });
    row("Undo", 255, 70, [this] { key(4); });
    row("Mic", 310, 70, [this] { key(7); });
    row("Speed", 375, 70, [] {
        auto& v = Session::get().speed;
        v = v >= 2.f ? .25f : v * 2.f;
    });
    row("Songs", 60, 38, [] { make<SongMenu>()->show(); });
    row("Icons", 130, 38, [] { make<IconMenu>()->show(); });
    row("Hitbox", 205, 38, [] { Session::get().hitboxes = !Session::get().hitboxes; });
    row("Save", 275, 38, [] { exportReplay(); });
    row("Load", 335, 38, [] { importReplay(); });
    row("Exit", 395, 38, [this] {
        Session::get().exitRequested = true;
        this->onClose(nullptr);
    });

    row("Mic Setup", 70, 13, [this] {
        Session::get().playing = false;
        showMicMenu();
    });

    row("Volume", 340, 13, [] { make<VolumeMenu>()->show(); });

    row("Export Video", 210, 13, [this] {
#ifdef GEODE_IS_WINDOWS
        Mic::get().stop();
        Mic::get().halt();
        Session::get().exportRequested = true;
        this->onClose(nullptr);
#else
        toast("Windows only");
#endif
    });

    s_open = this;
    m_last = Session::get().cursor;
#ifdef GEODE_IS_DESKTOP
    PlatformToolbox::showCursor();
#endif
    this->scheduleUpdate();
    return true;
}

void StudioPopup::show() {
    Popup::show();
    this->stopAllActions();
    this->setOpacity(0);
}

void StudioPopup::key(int action) {
    auto& s = Session::get();
    auto& mic = Mic::get();
    if (s.frames.empty()) return;
    switch (action) {
        case 0:
            if (!s.playing && s.cursor >= s.frames.back().time) seekReplay(0, true);
            s.playing = !s.playing;
            s.songPending = true;
            if (!s.playing) mic.stop();
            break;
        case 1: m_in = s.cursor; break;
        case 2: m_out = s.cursor; break;
        case 3: {
            std::vector<Frame> cut;
            for (auto const& f : s.frames)
                if (f.time >= m_in && f.time <= m_out) cut.push_back(f);
            if (cut.size() < 2) return toast("Set In must be before Set Out");
            if (s.original.empty()) s.original = s.frames;
            s.frames = std::move(cut);
            m_in = 0;
            m_out = 1e9;
            saveReplay(currentLevel());
            seekReplay(0, true);
            break;
        }
        case 4:
            if (s.original.empty()) return;
            s.frames = std::move(s.original);
            s.original.clear();
            saveReplay(currentLevel());
            seekReplay(0, true);
            break;
        case 5: seekReplay(s.cursor - Mod::get()->getSettingValue<double>("step-seconds"), false); break;
        case 6: seekReplay(s.cursor + Mod::get()->getSettingValue<double>("step-seconds"), false); break;
        case 7:
            if (mic.recording) {
                mic.stop();
                s.playing = false;
                toast("Voiceover added");
            }
            else if (mic.record(s.cursor)) {
                s.speed = 1.f;
                s.playing = true;
                toast("Mic recording");
            }
            else toast("No microphone (Windows only)");
            break;
    }
}

bool StudioPopup::scrub(CCTouch* touch, bool dragging) {
    auto pos = m_mainLayer->convertToNodeSpace(touch->getLocation());
    if (!dragging && (pos.x < LEFT || pos.x > LEFT + WIDTH || pos.y < 95 || pos.y > 140)) return false;
    auto& s = Session::get();
    if (s.frames.empty() || Mic::get().recording) return false;
    double start = s.frames.front().time, length = s.frames.back().time - start;
    s.playing = false;
    seekReplay(start + length * std::clamp((pos.x - LEFT) / WIDTH, 0.f, 1.f), false);
    return true;
}

bool StudioPopup::ccTouchBegan(CCTouch* touch, CCEvent* event) {
    return scrub(touch, false) || Popup::ccTouchBegan(touch, event);
}

void StudioPopup::ccTouchMoved(CCTouch* touch, CCEvent*) {
    scrub(touch, true);
}

void StudioPopup::update(float) {
    auto& s = Session::get();
    auto& mic = Mic::get();
    shrinkGame(PREVIEW, LIFT);
    if (s.frames.empty()) return;
    double start = s.frames.front().time, length = std::max(.001, s.frames.back().time - start);
    if (mic.recording && !s.playing) mic.stop();
    if (std::abs(s.cursor - m_last) > .25) mic.halt();
    m_last = s.cursor;
    mic.sync(s.cursor, s.playing, s.speed, saved("mic-volume", 100) / 100.f,
        saved("mic-delay", 0) / 1000.0);

    auto x = [&](double t) {
        return LEFT + WIDTH * static_cast<float>(std::clamp((t - start) / length, 0.0, 1.0));
    };
    auto bar = [&](float x1, float y1, float x2, float y2, ccColor4F color) {
        if (x2 - x1 < 1) return;
        CCPoint v[] = {{x1, y1}, {x2, y1}, {x2, y2}, {x1, y2}};
        m_tracks->drawPolygon(v, 4, color, 0, color);
    };
    m_tracks->clear();
    bar(LEFT, 121, LEFT + WIDTH, 139, {.2f, .4f, .65f, 1});         // footage
    bar(x(m_in), 135, x(m_out), 139, {1, .85f, .2f, 1});            // in/out selection
    for (size_t i = 1; i < s.frames.size(); i++)                    // attempt borders
        if (s.frames[i].base != s.frames[i - 1].base)
            bar(x(s.frames[i].time), 121, x(s.frames[i].time) + 1.5f, 135, {1, 1, 1, .8f});
    bar(LEFT, 103, LEFT + WIDTH, 117, {.2f, .55f, .35f, 1});        // song
    double micEnd = mic.recording ? s.cursor : mic.end();
    if (mic.sound) bar(x(mic.start), 95, x(micEnd), 102, {1, .5f, .1f, 1});
    bar(x(s.cursor) - 1, 93, x(s.cursor) + 1, 142, {1, .1f, .1f, 1});  // playhead

    std::string song = "Level song";
    if (s.songID) {
        auto info = MusicDownloadManager::sharedState()->getSongInfoObject(s.songID);
        if (info) song = std::string(info->m_songName);
    }
    m_song->setString(song.c_str());
    m_info->setString(fmt::format("{:.2f} / {:.2f}s   x{}   Hitbox {}{}", s.cursor - start, length,
        s.speed, s.hitboxes ? "on" : "off", mic.recording ? "   REC" : "").c_str());
}

void StudioPopup::onClose(CCObject* sender) {
    Mic::get().stop();
    Mic::get().halt();
    s_open = nullptr;
    shrinkGame(1.f, 0.f);
#ifdef GEODE_IS_DESKTOP
    PlatformToolbox::hideCursor();
#endif
    Popup::onClose(sender);
}
