#include "StudioPopup.hpp"
#include "Replay.hpp"
#include <Geode/binding/MusicDownloadManager.hpp>
#include <Geode/binding/SongInfoObject.hpp>
#include <memory>

using namespace geode::prelude;

StudioPopup* StudioPopup::create() {
    auto ret = new StudioPopup();
    if (ret->init()) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}

bool StudioPopup::init() {
    if (!Popup::init(340.f, 220.f)) return false;
    this->setTitle("Replay Studio");

    m_hitboxLabel = addRow(160.f, [this](int) {
        Session::get().hitboxes = !Session::get().hitboxes;
        refresh();
    });
    m_songLabel = addRow(120.f, [this](int d) { stepSong(d); });
    m_modeLabel = addRow(80.f, [this](int d) { m_mode = (m_mode + d + 8) % 8; refresh(); });
    m_iconLabel = addRow(40.f, [this](int d) { stepIcon(d); });
    refresh();
    return true;
}

CCLabelBMFont* StudioPopup::addRow(float y, geode::Function<void(int)> onStep) {
    auto label = CCLabelBMFont::create("", "bigFont.fnt");
    label->setPosition({170.f, y});
    m_mainLayer->addChild(label);

    auto shared = std::make_shared<geode::Function<void(int)>>(std::move(onStep));
    for (int dir : {-1, 1}) {
        auto button = CCMenuItemExt::createSpriteExtra(
            ButtonSprite::create(dir < 0 ? "<" : ">"),
            [shared, dir](auto) { (*shared)(dir); }
        );
        button->setPosition({dir < 0 ? 35.f : 305.f, y});
        m_buttonMenu->addChild(button);
    }
    return label;
}

void StudioPopup::stepSong(int dir) {
    auto songs = MusicDownloadManager::sharedState()->getDownloadedSongs();
    std::vector<int> ids{0};
    if (songs) {
        for (auto song : CCArrayExt<SongInfoObject*>(songs)) ids.push_back(song->m_songID);
    }
    auto& s = Session::get();
    int size = ids.size(), index = 0;
    for (int i = 0; i < size; i++) if (ids[i] == s.songID) index = i;
    s.songID = ids[(index + dir + size) % size];
    refresh();
}

void StudioPopup::stepIcon(int dir) {
    auto gm = GameManager::sharedState();
    auto type = iconType(m_mode);
    int count = gm->countForType(type);
    int id = Session::get().icons[m_mode];
    // 0 means "normal"; skip icons you haven't unlocked
    do {
        id = (id + dir + count + 1) % (count + 1);
    } while (id != 0 && !gm->isIconUnlocked(id, type));
    Session::get().icons[m_mode] = id;
    Session::get().iconsDirty = true;
    refresh();
}

void StudioPopup::refresh() {
    static constexpr char const* names[] = {"Cube", "Ship", "Ball", "UFO", "Wave", "Robot", "Spider", "Swing"};
    auto& s = Session::get();
    std::string song = "Level song";
    if (s.songID) {
        auto info = MusicDownloadManager::sharedState()->getSongInfoObject(s.songID);
        song = info ? std::string(info->m_songName) : fmt::format("Song {}", s.songID);
    }
    m_hitboxLabel->setString(s.hitboxes ? "Hitboxes: ON" : "Hitboxes: OFF");
    m_songLabel->setString(song.c_str());
    m_modeLabel->setString(fmt::format("Mode: {}", names[m_mode]).c_str());
    m_iconLabel->setString(s.icons[m_mode]
        ? fmt::format("Icon: #{}", s.icons[m_mode]).c_str() : "Icon: Normal");
    for (auto label : {m_hitboxLabel, m_songLabel, m_modeLabel, m_iconLabel}) {
        label->limitLabelWidth(210.f, .55f, .1f);
    }
}
