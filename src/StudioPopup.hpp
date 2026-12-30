#pragma once
#include <Geode/Geode.hpp>
#include <Geode/ui/Popup.hpp>

void showMicMenu();

class StudioPopup : public geode::Popup {
    cocos2d::CCDrawNode* m_tracks = nullptr;
    cocos2d::CCLabelBMFont* m_info = nullptr;
    cocos2d::CCLabelBMFont* m_song = nullptr;
    double m_in = 0, m_out = 1e9, m_last = 0;

    void update(float dt) override;
    void onClose(cocos2d::CCObject*) override;
    bool ccTouchBegan(cocos2d::CCTouch*, cocos2d::CCEvent*) override;
    void ccTouchMoved(cocos2d::CCTouch*, cocos2d::CCEvent*) override;
    bool scrub(cocos2d::CCTouch*, bool dragging);
public:
    static inline StudioPopup* s_open = nullptr;
    bool init() override;
    void show() override;
    static StudioPopup* create();
    void key(int action);  // 0 play, 1 in, 2 out, 3 trim, 4 undo, 5 back, 6 forward, 7 mic
};
