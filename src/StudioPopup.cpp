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
            std::filesystem::path path = chosen->native();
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
            toast(readReplay(chosen->native(), level, s.frames)
                ? "Loaded" : "Bad file or different level");
            s.original.clear();
            seekReplay(0, true);
        }
    );
}

#include <Geode/binding/SimplePlayer.hpp>
#include <Geode/binding/Slider.hpp>
#include <Geode/binding/SliderThumb.hpp>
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

StudioPopup* StudioPopup::create() {
    return make<StudioPopup>();
}

bool StudioPopup::init() {
    if (!Popup::init(440.f, 130.f)) return false;
    m_noElasticity = true;
    auto win = CCDirector::sharedDirector()->getWinSize();
    // Dock at the bottom so the replay stays visible
    m_mainLayer->setPositionY(m_mainLayer->getPositionY() - win.height / 2 + 70.f);

    m_info = CCLabelBMFont::create("", "bigFont.fnt");
    m_info->setPosition({220.f, 115.f});
    m_info->setScale(.35f);
    m_mainLayer->addChild(m_info);

    m_slider = Slider::create(this, menu_selector(StudioPopup::onSlider), 1.4f);
    m_slider->setPosition({220.f, 92.f});
    m_mainLayer->addChild(m_slider);

    auto& s = Session::get();
    m_in = 0;
    m_out = 1e9;
    auto row = [this](char const* text, float x, float y, geode::Function<void()> f) {
        addButton(m_buttonMenu, text, x, y, std::move(f));
    };
    row("Play/Pause", 55, 60, [] {
        auto& s = Session::get();
        if (s.cursor >= s.frames.back().time) seekReplay(0, true);
        s.playing = !s.playing;
        s.songPending = true;
    });
    row("-1s", 125, 60, [] { seekReplay(Session::get().cursor - 1, false); });
    row("+1s", 170, 60, [] { seekReplay(Session::get().cursor + 1, false); });
    row("Speed", 225, 60, [] {
        auto& v = Session::get().speed;
        v = v >= 2.f ? .25f : v * 2.f;
    });
    row("Set In", 290, 60, [this] { m_in = Session::get().cursor; });
    row("Set Out", 355, 60, [this] { m_out = Session::get().cursor; });
    row("Trim", 410, 60, [this] {
        auto& s = Session::get();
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
    });
    row("Undo", 40, 25, [] {
        auto& s = Session::get();
        if (s.original.empty()) return;
        s.frames = std::move(s.original);
        s.original.clear();
        saveReplay(currentLevel());
        seekReplay(0, true);
    });
    row("Songs", 100, 25, [] { make<SongMenu>()->show(); });
    row("Icons", 160, 25, [] { make<IconMenu>()->show(); });
    row("Hitbox", 220, 25, [] {
        auto& s = Session::get();
        s.hitboxMode = (s.hitboxes() + 1) % (hasQOLMod() ? 3 : 2);
    });
    row("Save", 280, 25, [] { exportReplay(); });
    row("Load", 335, 25, [] { importReplay(); });
    row("Exit", 395, 25, [this] {
        Session::get().exitRequested = true;
        this->onClose(nullptr);
    });

    PlatformToolbox::showCursor();
    this->scheduleUpdate();
    return true;
}

void StudioPopup::show() {
    Popup::show();
    this->stopAllActions();
    this->setOpacity(0);
}

void StudioPopup::onSlider(CCObject*) {
    auto& frames = Session::get().frames;
    if (frames.empty()) return;
    double start = frames.front().time, length = frames.back().time - start;
    Session::get().playing = false;
    seekReplay(start + length * m_slider->getThumb()->getValue(), false);
}

void StudioPopup::update(float) {
    auto& s = Session::get();
    if (s.frames.empty()) return;
    double start = s.frames.front().time, length = std::max(.001, s.frames.back().time - start);
    m_slider->setValue(static_cast<float>((s.cursor - start) / length));
    m_slider->updateBar();
    static constexpr char const* boxes[] = {"off", "built-in", "QOLMod"};
    auto mark = [&](double t) { return std::clamp(t - start, 0.0, length); };
    m_info->setString(fmt::format("{:.2f}/{:.2f}s  x{}  In {:.2f}  Out {:.2f}  Hitbox {}",
        s.cursor - start, length, s.speed, mark(m_in), mark(m_out), boxes[s.hitboxes()]).c_str());
}

void StudioPopup::onClose(CCObject* sender) {
    PlatformToolbox::hideCursor();
    Popup::onClose(sender);
}
