#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/CCScheduler.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include "Manager.hpp"
#include "Panel.hpp"
#include "Hud.hpp"

using namespace geode::prelude;

static bool isPlay(GJBaseGameLayer* l) {
    return static_cast<GJBaseGameLayer*>(PlayLayer::get()) == l;
}

// ---------------------------------------------------------------- input capture / injection
class $modify(TBGameLayer, GJBaseGameLayer) {
    void handleButton(bool down, int button, bool isPlayer1) {
        auto& m = tb::Manager::get();
        if (m.state != tb::State::Idle && isPlay(this)) {
            if (!m.onButton(this, down, button, isPlayer1)) return;
        }
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }

    // Runs once per physics step: inject the macro's inputs for this step.
    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        auto& m = tb::Manager::get();
        bool mine = isPlay(this);
        if (mine) {
            m.beginCommands();
            if (m.state == tb::State::Recording) m.recordSync(this);
            if (m.state == tb::State::Replaying) m.dispatch(this);
        }
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
        if (mine) m.endCommands();
    }
};

// ---------------------------------------------------------------- speed multiplier
// Scales the time every scheduled update receives while a level is running (not in menus/pause).
class $modify(TBScheduler, CCScheduler) {
    void update(float dt) {
        CCScheduler::update(dt * tb::Manager::get().timeFactor());
    }
};

// ---------------------------------------------------------------- level lifecycle
class $modify(TBPlayLayer, PlayLayer) {
    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();
        tb::Manager::get().applyScale();
        if (m_uiLayer) m_uiLayer->addChild(tb::Hud::create(), 50);
    }

    void resetLevel() {
        // Respawning from a practice checkpoint cannot be reproduced exactly from frame 0, so while
        // a macro is being recorded/replayed every respawn goes back to the start instead.
        auto& m = tb::Manager::get();
        bool exact = m.pendingMode != tb::State::Idle || m.state == tb::State::Replaying ||
                     m.state == tb::State::ReplayPaused ||
                     (m.state == tb::State::Recording && !m.flag("practiceCp"));
        if (exact) this->removeAllCheckpoints();
        PlayLayer::resetLevel();
        tb::Manager::get().onReset(m_gameState.m_currentProgress);
    }

    void destroyPlayer(PlayerObject* p, GameObject* o) {
        auto& m = tb::Manager::get();
        if (m.state == tb::State::Replaying) m.died = true;
        PlayLayer::destroyPlayer(p, o);
    }

    void levelComplete() {
        PlayLayer::levelComplete();
        auto& m = tb::Manager::get();
        m.onComplete();
        if (m.wantRestart) {
            m.wantRestart = false;
            this->scheduleOnce(schedule_selector(TBPlayLayer::tbRestart), 1.5f);
        }
    }

    void tbRestart(float) {
        auto& m = tb::Manager::get();
        if (m.state != tb::State::Replaying || !m.armReplay()) return;
        auto* end = this->getChildByType<EndLevelLayer>(0);
        if (!end) end = CCDirector::get()->getRunningScene()->getChildByType<EndLevelLayer>(0);
        if (end) end->onReplay(nullptr);
        else this->resetLevel();
    }

    void onQuit() {
        tb::Manager::get().reset();
        PlayLayer::onQuit();
    }
};

// ---------------------------------------------------------------- pause menu button
class $modify(TBPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        if (!PlayLayer::get()) return;
        tb::Manager::get().enterPause();

        CCNode* icon = CCSprite::create("trashbot-icon.png"_spr);
        bool isSprite = icon != nullptr;
        if (isSprite) static_cast<CCSprite*>(icon)->setOpacity(tb::ICON_OPACITY);  // faint on purpose
        if (!icon) {
            auto box = tb::makeBox(28.f, 20.f, {0, 0, 0, 180});
            auto l = CCLabelBMFont::create("TB", "bigFont.fnt");
            l->setScale(0.4f);
            l->setColor(tb::ACCENT);
            l->setPosition({14.f, 10.f});
            box->addChild(l, 3);
            icon = box;
        }
        auto item = CCMenuItemSpriteExtra::create(icon, this, menu_selector(TBPauseLayer::onTrashBot));
        item->setID("trashbot-button");

        // Right-hand column of the pause menu: gear, eye, <-- TrashBot goes here.
        auto* right = typeinfo_cast<CCMenu*>(this->getChildByID("right-button-menu"));
        if (right && right->getChildrenCount() > 0) {
            // Match the size of the existing round buttons.
            CCNode* ref = static_cast<CCNode*>(right->getChildren()->objectAtIndex(0));
            float refH = ref->getContentSize().height * ref->getScale();
            if (isSprite) icon->setScale(refH * 1.25f / icon->getContentSize().height);
            item->setContentSize(icon->getContentSize() * icon->getScale());
            icon->setPosition(item->getContentSize() / 2);

            right->addChild(item);
            if (false) {
                right->updateLayout();  // layout stacks it under the eye
            } else {
                // No layout: put it one slot below the lowest button, same x and spacing.
                CCNode* low = nullptr;
                CCNode* prev = nullptr;
                for (auto* c : CCArrayExt<CCNode*>(right->getChildren())) {
                    if (c == item || !c->isVisible()) continue;
                    if (!low || c->getPositionY() < low->getPositionY()) { prev = low; low = c; }
                    else if (!prev || c->getPositionY() < prev->getPositionY()) prev = c;
                }
                float step = prev ? prev->getPositionY() - low->getPositionY() : refH + 14.f;
                item->setPosition({low->getPositionX(), low->getPositionY() - step - 18.f});
            }
            return;
        }

        // Fallback: find the eye by ID and sit directly under it.
        auto menu = CCMenu::create();
        menu->setID("trashbot-menu");
        menu->setPosition({0, 0});
        this->addChild(menu, 10);
        CCNode* eye = nullptr;
        for (auto id : {"hide-button", "hide-ui-button", "eye-button", "hide-menu-button", "hide-layer-button"}) {
            if ((eye = this->getChildByIDRecursive(id))) break;
        }
        if (eye && eye->getParent()) {
            auto lp = this->convertToNodeSpace(eye->getParent()->convertToWorldSpace(eye->getPosition()));
            float eyeH = eye->boundingBox().size.height * eye->getParent()->getScale();
            if (isSprite) icon->setScale(eyeH * 1.25f / icon->getContentSize().height);
            item->setPosition({lp.x, lp.y - eyeH - 14.f});
        } else {
            auto win = CCDirector::get()->getWinSize();
            item->setPosition({win.width - 30.f, win.height / 2 - 40.f});
        }
        menu->addChild(item);
    }

    void onTrashBot(CCObject*) {
        if (this->getChildByID("trashbot-panel")) return;
        if (auto p = tb::Panel::create(this)) this->addChild(p, 500);
    }

    void onResume(CCObject* s) {
        tb::Manager::get().resumeReplay();
        PauseLayer::onResume(s);
    }
};

// Safety net: never leave the game running at a changed speed once back in the menus.
class $modify(TBMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        tb::Manager::get().reset();
        return true;
    }
};
