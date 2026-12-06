#include "Panel.hpp"
#include <algorithm>

using namespace geode::prelude;

namespace tb {
namespace {

constexpr float W = 380.f, H = 290.f, BAR_W = W - 16.f;
const ccColor3B DIM{70, 95, 25};

enum Tag { REC = 1, STOP, PLAY, PAUSE, SAVE, LOAD, DEL, RESTART, PREV, NEXT, SPD_DN, SPD_UP, CLOSE };

constexpr char const* TOGGLE_KEYS[] = {"autoRestart", "loop", "inputViz", "recInfo", "confirm"};
constexpr double SPEEDS[] = {0.1, 0.25, 0.5, 0.75, 1.0, 1.25, 1.5, 2.0, 3.0, 4.0};

CCLabelBMFont* makeLabel(CCNode* parent, char const* text, float scale, CCPoint pos,
                         CCPoint anchor = {0.f, 0.5f}, char const* font = "chatFont.fnt") {
    auto l = CCLabelBMFont::create(text, font);
    l->setScale(scale);
    l->setAnchorPoint(anchor);
    l->setPosition(pos);
    parent->addChild(l, 3);
    return l;
}

void setTxt(CCLabelBMFont* l, std::string const& s, float maxW, float scale) {
    if (s == l->getString()) return;
    l->setString(s.c_str());
    l->setScale(scale);
    l->limitLabelWidth(maxW, scale, 0.2f);
}

CCLayerColor* makeRect(CCNode* parent, float x, float y, float w, float h, ccColor4B c, int z = 0) {
    auto r = CCLayerColor::create(c, w, h);
    r->setPosition({x, y});
    parent->addChild(r, z);
    return r;
}

CCMenuItemSpriteExtra* addBtn(CCMenu* menu, CCObject* target, SEL_MenuHandler sel, char const* text,
                              float w, float h, CCPoint pos, int tag,
                              ccColor4B fill = {0, 0, 0, 170}, ccColor3B border = ACCENT) {
    auto box = makeBox(w, h, fill, border);
    auto l = CCLabelBMFont::create(text, "bigFont.fnt");
    l->limitLabelWidth(w - 6.f, 0.4f, 0.1f);
    l->setPosition({w / 2, h / 2});
    box->addChild(l, 3);
    auto item = CCMenuItemSpriteExtra::create(box, target, sel);
    item->setTag(tag);
    item->setPosition(pos);
    menu->addChild(item);
    return item;
}

} // namespace

CCNode* makeBox(float w, float h, ccColor4B fill, ccColor3B border) {
    auto n = CCNode::create();
    n->setContentSize({w, h});
    n->setAnchorPoint({0.5f, 0.5f});
    n->addChild(CCLayerColor::create({border.r, border.g, border.b, 255}, w, h), 0);
    auto inner = CCLayerColor::create(fill, w - 2.f, h - 2.f);
    inner->setPosition({1.f, 1.f});
    n->addChild(inner, 1);
    return n;
}

Panel* Panel::create(PauseLayer* pause) {
    auto r = new Panel();
    if (r->init(pause)) { r->autorelease(); return r; }
    delete r;
    return nullptr;
}

void Panel::registerWithTouchDispatcher() {
    // Swallow everything behind the panel (pause menu buttons are at about -500).
    CCTouchDispatcher::get()->addTargetedDelegate(this, -590, true);
}

bool Panel::init(PauseLayer* pause) {
    if (!CCLayerColor::initWithColor({0, 0, 0, 120})) return false;
    m_pause = pause;
    this->setID("trashbot-panel");
    this->setTouchEnabled(true);

    auto win = CCDirector::get()->getWinSize();
    float s = std::min({1.f, (win.height - 8.f) / H, (win.width - 8.f) / W});

    m_root = CCNode::create();
    m_root->setContentSize({W, H});
    m_root->setAnchorPoint({0.5f, 0.5f});
    m_root->setPosition(win / 2);
    m_root->setScale(s * 0.92f);
    m_root->runAction(CCEaseOut::create(CCScaleTo::create(0.12f, s), 2.f));  // tiny pop-in
    this->addChild(m_root);

    auto bg = makeBox(W, H, {0, 0, 0, 225});
    bg->setPosition({W / 2, H / 2});
    m_root->addChild(bg, 0);

    m_menu = CCMenu::create();
    m_menu->setPosition({0, 0});
    m_menu->setContentSize({W, H});
    m_root->addChild(m_menu, 5);
    m_menu->setTouchPriority(-600);

    // title bar
    makeRect(m_root, 1, H - 29, W - 2, 28, {ACCENT.r, ACCENT.g, ACCENT.b, 45}, 1);
    makeRect(m_root, 1, H - 29, W - 2, 1, {ACCENT.r, ACCENT.g, ACCENT.b, 200}, 2);
    auto title = makeLabel(m_root, "TrashBot", 0.5f, {12, H - 15}, {0.f, 0.5f}, "bigFont.fnt");
    title->setColor(ACCENT);
    m_dot = makeRect(m_root, 114, H - 19, 8, 8, {120, 120, 120, 255}, 3);
    addBtn(m_menu, this, menu_selector(Panel::onButton), "X", 22, 20, {W - 18, H - 15}, CLOSE);

    // info block
    auto inset = makeBox(W - 16, 62, {0, 0, 0, 130}, DIM);
    inset->setPosition({W / 2, 226});
    m_root->addChild(inset, 1);
    m_status = makeLabel(m_root, "", 0.55f, {16, 244});
    m_name = makeLabel(m_root, "", 0.55f, {16, 228});
    m_time = makeLabel(m_root, "", 0.55f, {16, 212});
    m_count = makeLabel(m_root, "", 0.55f, {205, 244});
    m_progress = makeLabel(m_root, "", 0.55f, {205, 228});
    m_speed = makeLabel(m_root, "", 0.55f, {205, 212});

    // progress bar
    makeRect(m_root, 8, 184, BAR_W, 4, {35, 45, 18, 255}, 1);
    m_bar = makeRect(m_root, 8, 184, 0.1f, 4, {ACCENT.r, ACCENT.g, ACCENT.b, 255}, 2);

    // main controls
    ccColor4B red{85, 20, 20, 210}, green{25, 75, 25, 210}, dark{0, 0, 0, 170};
    float xs[] = {54, 146, 238, 330};
    char const* rowA[] = {"Record", "Stop", "Play", "Pause"};
    int tagsA[] = {REC, STOP, PLAY, PAUSE};
    ccColor4B fillA[] = {red, dark, green, dark};
    char const* rowB[] = {"Save", "Load", "Delete", "Restart"};
    int tagsB[] = {SAVE, LOAD, DEL, RESTART};
    ccColor4B fillB[] = {dark, dark, red, dark};
    for (int i = 0; i < 4; i++) {
        addBtn(m_menu, this, menu_selector(Panel::onButton), rowA[i], 84, 26, {xs[i], 160}, tagsA[i], fillA[i]);
        addBtn(m_menu, this, menu_selector(Panel::onButton), rowB[i], 84, 26, {xs[i], 128}, tagsB[i], fillB[i]);
    }

    // name input
    m_input = TextInput::create(250.f, "Macro name (optional)", "chatFont.fnt");
    m_input->setFilter("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_- ");
    m_input->setMaxCharCount(24);
    m_input->setScale(0.85f);
    m_input->setPosition({12 + 250 * 0.85f / 2, 98});
    m_root->addChild(m_input, 4);
    if (auto node = m_input->getChildByType<CCTextInputNode>(0)) node->setTouchPriority(-600);

    // macro selector
    addBtn(m_menu, this, menu_selector(Panel::onButton), "<", 24, 24, {24, 68}, PREV);
    addBtn(m_menu, this, menu_selector(Panel::onButton), ">", 24, 24, {W - 24, 68}, NEXT);
    m_sel = makeLabel(m_root, "", 0.55f, {W / 2, 74}, {0.5f, 0.5f});
    m_selInfo = makeLabel(m_root, "", 0.45f, {W / 2, 62}, {0.5f, 0.5f});
    m_selInfo->setColor(ACCENT);

    // settings
    makeRect(m_root, 8, 46, W - 16, 1, {ACCENT.r, ACCENT.g, ACCENT.b, 90}, 1);
    addBtn(m_menu, this, menu_selector(Panel::onButton), "-", 22, 20, {18, 33}, SPD_DN);
    addBtn(m_menu, this, menu_selector(Panel::onButton), "+", 22, 20, {82, 33}, SPD_UP);
    m_speedVal = makeLabel(m_root, "", 0.5f, {50, 33}, {0.5f, 0.5f});

    struct T { int idx; char const* text; float x, y; };
    T toggles[] = {
        {0, "Auto restart", 125, 33}, {1, "Loop", 235, 33},
        {2, "Input viz", 20, 11},     {3, "Rec info", 120, 11}, {4, "Confirm replay", 220, 11},
    };
    for (auto const& t : toggles) {
        auto tg = CCMenuItemToggler::createWithStandardSprites(this, menu_selector(Panel::onToggle), 0.5f);
        tg->setTag(t.idx);
        tg->toggle(Manager::get().flag(TOGGLE_KEYS[t.idx]));
        tg->setPosition({t.x, t.y});
        m_menu->addChild(tg);
        makeLabel(m_root, t.text, 0.45f, {t.x + 12, t.y});
    }

    refreshList();
    refresh(0.f);
    this->schedule(schedule_selector(Panel::refresh), 0.1f);
    return true;
}

void Panel::refreshList(std::string const& select) {
    m_list = Manager::get().list();
    if (!select.empty()) {
        for (size_t i = 0; i < m_list.size(); i++)
            if (m_list[i].name == select) m_idx = static_cast<int>(i);
    }
    m_idx = std::clamp(m_idx, 0, std::max(0, static_cast<int>(m_list.size()) - 1));
}

void Panel::refresh(float) {
    auto& m = Manager::get();
    char const* st = "Idle";
    switch (m.state) {
        case State::Recording: st = "Recording"; break;
        case State::Replaying: st = "Replaying"; break;
        case State::ReplayPaused: st = "Replay paused"; break;
        default: break;
    }
    bool replay = m.state == State::Replaying || m.state == State::ReplayPaused;
    uint32_t f = Manager::frame();
    uint32_t total = m.totalFrames();

    setTxt(m_status, fmt::format("Status: {}", st), 180, 0.55f);
    setTxt(m_name, fmt::format("Macro: {}", m.macroName), 185, 0.55f);
    if (m.state == State::Recording)
        setTxt(m_time, fmt::format("Duration: {:.1f}s", f / Manager::TPS), 180, 0.55f);
    else if (replay)
        setTxt(m_time, fmt::format("Time: {:.1f} / {:.1f}s", f / Manager::TPS, total / Manager::TPS), 180, 0.55f);
    else
        setTxt(m_time, fmt::format("Duration: {:.1f}s", total / Manager::TPS), 180, 0.55f);
    setTxt(m_count, fmt::format("Inputs: {}", m.inputs.size()), 165, 0.55f);
    if (replay && total > 0)
        setTxt(m_progress, fmt::format("Progress: {}%", std::min<uint32_t>(100, uint32_t(uint64_t(f) * 100 / total))), 165, 0.55f);
    else
        setTxt(m_progress, "Progress: -", 165, 0.55f);
    setTxt(m_speed, fmt::format("Speed: {:.2f}x", m.speed()), 165, 0.55f);
    setTxt(m_speedVal, fmt::format("{:.2f}x", m.speed()), 40, 0.5f);

    ccColor3B dc{120, 120, 120};
    if (m.state == State::Recording) dc = {230, 60, 60};
    else if (m.state == State::Replaying) dc = ACCENT;
    else if (m.state == State::ReplayPaused) dc = {240, 200, 50};
    m_dot->setColor(dc);
    float frac = (replay && total > 0) ? std::min(1.f, f / static_cast<float>(total)) : 0.f;
    m_bar->setContentSize({std::max(0.1f, BAR_W * frac), 4.f});

    if (m_list.empty()) {
        setTxt(m_sel, "No saved macros", 260, 0.55f);
        setTxt(m_selInfo, "", 260, 0.45f);
    } else {
        auto const& mi = m_list[m_idx];
        setTxt(m_sel, fmt::format("{}/{}  {}", m_idx + 1, m_list.size(), mi.name), 260, 0.55f);
        setTxt(m_selInfo, mi.valid ? fmt::format("{:.1f}s  |  {} inputs", mi.frames / Manager::TPS, mi.count)
                                   : std::string("unreadable file"), 260, 0.45f);
    }
}

void Panel::closeAndResume() {
    if (m_pause) m_pause->onResume(nullptr);
}

void Panel::startReplay() {
    if (Manager::get().beginReplay()) this->closeAndResume();
}

void Panel::onToggle(CCObject* sender) {
    int idx = static_cast<CCNode*>(sender)->getTag();
    if (idx < 0 || idx > 4) return;
    auto& m = Manager::get();
    m.setFlag(TOGGLE_KEYS[idx], !m.flag(TOGGLE_KEYS[idx]));
}

void Panel::onButton(CCObject* sender) {
    auto& m = Manager::get();
    int tag = static_cast<CCNode*>(sender)->getTag();
    switch (tag) {
        case CLOSE:
            this->removeFromParent();
            return;
        case REC:
            if (m.beginRecord()) this->closeAndResume();
            return;
        case STOP:
            m.stop();
            break;
        case PAUSE:
            if (m.pauseReplay()) Manager::info("Replay paused");
            break;
        case PLAY:
            if (m.state == State::ReplayPaused) {
                m.resumeReplay();
                this->closeAndResume();
                return;
            }
            [[fallthrough]];
        case RESTART: {
            if (m.state == State::Recording) { Manager::error("Stop recording first"); break; }
            if (m.inputs.empty()) { Manager::error("No macro loaded"); break; }
            if (tag == PLAY && m.flag("confirm")) {
                Ref<Panel> self = this;
                createQuickPopup("TrashBot", fmt::format("Replay <cy>{}</c> from the start?", m.macroName),
                                 "Cancel", "Play", [self](FLAlertLayer*, bool ok) {
                                     if (ok && self->getParent()) self->startReplay();
                                 });
            } else {
                this->startReplay();
            }
            return;
        }
        case SAVE: {
            std::string saved;
            if (m.saveMacro(m_input->getString(), &saved)) {
                m_input->setString("");
                refreshList(saved);
            }
            break;
        }
        case LOAD:
            if (m_list.empty()) { Manager::error("No saved macros"); break; }
            m.loadMacro(m_list[m_idx].name);
            break;
        case DEL: {
            if (m_list.empty()) { Manager::error("No saved macros"); break; }
            std::string name = m_list[m_idx].name;
            Ref<Panel> self = this;
            createQuickPopup("TrashBot", fmt::format("Delete macro <cr>{}</c>?", name), "Cancel", "Delete",
                             [self, name](FLAlertLayer*, bool ok) {
                                 if (!ok) return;
                                 Manager::get().deleteMacro(name);
                                 self->refreshList();
                             });
            break;
        }
        case PREV:
            if (!m_list.empty()) m_idx = (m_idx + static_cast<int>(m_list.size()) - 1) % static_cast<int>(m_list.size());
            break;
        case NEXT:
            if (!m_list.empty()) m_idx = (m_idx + 1) % static_cast<int>(m_list.size());
            break;
        case SPD_DN:
        case SPD_UP: {
            int n = sizeof(SPEEDS) / sizeof(SPEEDS[0]);
            int cur = 0;
            for (int i = 0; i < n; i++)
                if (std::abs(SPEEDS[i] - m.speed()) < std::abs(SPEEDS[cur] - m.speed())) cur = i;
            cur = std::clamp(cur + (tag == SPD_UP ? 1 : -1), 0, n - 1);
            m.setSpeed(SPEEDS[cur]);
            break;
        }
        default: break;
    }
    refresh(0.f);
}

} // namespace tb
