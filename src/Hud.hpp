#pragma once
#include <Geode/Geode.hpp>

namespace tb {

// Tiny in-level overlay: recording/replay info + input indicator.
// Only visible while recording/replaying and when enabled in settings.
class Hud : public cocos2d::CCNode {
public:
    static Hud* create();
protected:
    bool init() override;
    void tick(float dt);
    cocos2d::CCLabelBMFont* m_label = nullptr;
    cocos2d::CCLayerColor* m_k1 = nullptr;
    cocos2d::CCLayerColor* m_k2 = nullptr;
    std::string m_last;
};

} // namespace tb
