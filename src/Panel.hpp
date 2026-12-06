#pragma once
#include <Geode/Geode.hpp>
#include <string>
#include <vector>
#include "Manager.hpp"

namespace tb {

inline const cocos2d::ccColor3B ACCENT{154, 205, 50};  // yellow-green

// Flat rectangle with a thin accent border. Anchored at its centre.
cocos2d::CCNode* makeBox(float w, float h, cocos2d::ccColor4B fill, cocos2d::ccColor3B border = ACCENT);

// Opacity of the pause-menu icon (0-255). Low on purpose so it is hard to notice.
inline constexpr unsigned char ICON_OPACITY = 40;

class SettingsPanel;

class Panel : public cocos2d::CCLayerColor {
public:
    static Panel* create(PauseLayer* pause);

protected:
    friend class SettingsPanel;
    bool init(PauseLayer* pause);
    void registerWithTouchDispatcher() override;
    bool ccTouchBegan(cocos2d::CCTouch*, cocos2d::CCEvent*) override { return true; }

    void onButton(cocos2d::CCObject* sender);
    void refresh(float dt);
    void refreshList(std::string const& select = "");
    void closeAndResume();
    void startReplay();

    PauseLayer* m_pause = nullptr;
    cocos2d::CCNode* m_root = nullptr;
    cocos2d::CCMenu* m_menu = nullptr;
    geode::TextInput* m_input = nullptr;
    cocos2d::CCLabelBMFont* m_status = nullptr;
    cocos2d::CCLabelBMFont* m_name = nullptr;
    cocos2d::CCLabelBMFont* m_time = nullptr;
    cocos2d::CCLabelBMFont* m_count = nullptr;
    cocos2d::CCLabelBMFont* m_speedVal = nullptr;
    cocos2d::CCLabelBMFont* m_sel = nullptr;
    cocos2d::CCLabelBMFont* m_selInfo = nullptr;
    cocos2d::CCLayerColor* m_dot = nullptr;
    cocos2d::CCLayerColor* m_bar = nullptr;
    std::vector<MacroInfo> m_list;
    int m_idx = 0;
};

// Gear menu: toggles + "delete all macros" + credit line.
class SettingsPanel : public cocos2d::CCLayerColor {
public:
    static SettingsPanel* create(Panel* owner);

protected:
    bool init(Panel* owner);
    void registerWithTouchDispatcher() override;
    bool ccTouchBegan(cocos2d::CCTouch*, cocos2d::CCEvent*) override { return true; }
    void onButton(cocos2d::CCObject* sender);
    void onToggle(cocos2d::CCObject* sender);

    Panel* m_owner = nullptr;
};

} // namespace tb
