#pragma once
#include <Geode/Geode.hpp>
#include <Geode/ui/Popup.hpp>

class StudioPopup : public geode::Popup {
protected:
    cocos2d::CCLabelBMFont* m_hitboxLabel = nullptr;
    cocos2d::CCLabelBMFont* m_songLabel = nullptr;
    cocos2d::CCLabelBMFont* m_modeLabel = nullptr;
    cocos2d::CCLabelBMFont* m_iconLabel = nullptr;
    int m_mode = 0;

    bool init();
    cocos2d::CCLabelBMFont* addRow(float y, geode::Function<void(int)> onStep);
    void refresh();
    void stepSong(int dir);
    void stepIcon(int dir);

public:
    static StudioPopup* create();
};
