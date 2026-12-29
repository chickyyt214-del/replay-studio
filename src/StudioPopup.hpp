#pragma once
#include <Geode/Geode.hpp>
#include <Geode/ui/Popup.hpp>

class Slider;

class StudioPopup : public geode::Popup {
    Slider* m_slider = nullptr;
    cocos2d::CCLabelBMFont* m_info = nullptr;
    double m_in = 0, m_out = 0;

    void onSlider(cocos2d::CCObject*);
    void update(float dt) override;
    void onClose(cocos2d::CCObject*) override;
public:
    bool init();
    void show() override;
    static StudioPopup* create();
};
