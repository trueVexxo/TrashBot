#include "Hud.hpp"
#include "Manager.hpp"
#include "Panel.hpp"

using namespace geode::prelude;

namespace tb {

Hud* Hud::create() {
    auto r = new Hud();
    if (r->init()) { r->autorelease(); return r; }
    delete r;
    return nullptr;
}

bool Hud::init() {
    if (!CCNode::init()) return false;
    auto win = CCDirector::get()->getWinSize();
    m_label = CCLabelBMFont::create("", "chatFont.fnt");
    m_label->setScale(0.5f);
    m_label->setAnchorPoint({0.f, 0.5f});
    m_label->setPosition({8.f, win.height - 10.f});
    m_label->setColor(ACCENT);
    m_label->setOpacity(190);
    m_label->setVisible(false);
    this->addChild(m_label);

    m_k1 = CCLayerColor::create({40, 40, 40, 160}, 10.f, 10.f);
    m_k1->setPosition({8.f, win.height - 26.f});
    m_k1->setVisible(false);
    this->addChild(m_k1);
    m_k2 = CCLayerColor::create({40, 40, 40, 160}, 10.f, 10.f);
    m_k2->setPosition({22.f, win.height - 26.f});
    m_k2->setVisible(false);
    this->addChild(m_k2);

    this->schedule(schedule_selector(Hud::tick), 0.05f);
    return true;
}

void Hud::tick(float) {
    auto& m = Manager::get();
    bool active = m.state != State::Idle;
    bool info = active && m.flag("recInfo");
    bool viz = active && m.flag("inputViz");
    m_label->setVisible(info);
    m_k1->setVisible(viz);
    m_k2->setVisible(viz);

    if (info) {
        std::string s;
        uint32_t f = Manager::frame();
        if (m.state == State::Recording)
            s = fmt::format("REC {:.1f}s | {} inputs", f / Manager::TPS, m.inputs.size());
        else {
            uint32_t t = m.totalFrames();
            s = fmt::format("{} {}%", m.state == State::ReplayPaused ? "PAUSED" : "REPLAY",
                            t ? std::min<uint32_t>(100, uint32_t(uint64_t(f) * 100 / t)) : 0);
        }
        if (s != m_last) { m_label->setString(s.c_str()); m_last = std::move(s); }
    }
    if (viz) {
        auto any = [](std::array<bool, 4> const& h) { return h[1] || h[2] || h[3]; };
        m_k1->setColor(any(m.held1) ? ACCENT : ccColor3B{40, 40, 40});
        m_k2->setColor(any(m.held2) ? ACCENT : ccColor3B{40, 40, 40});
    }
}

} // namespace tb
