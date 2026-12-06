#pragma once
#include <Geode/Geode.hpp>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace tb {

struct Input {
    uint32_t frame;   // physics step index (FPS independent)
    uint8_t button;   // 1 = jump, 2 = left, 3 = right
    bool down;
    bool p1;
};

struct MacroInfo {
    std::string name;
    uint32_t frames = 0;
    uint32_t count = 0;
    bool valid = true;
};

enum class State { Idle, Recording, Replaying, ReplayPaused };

class Manager {
public:
    static constexpr double TPS = 240.0;
    static Manager& get();

    // runtime state
    State state = State::Idle;
    State pendingMode = State::Idle;
    std::vector<Input> inputs;
    std::string macroName = "(unsaved)";
    uint32_t macroLevel = 0;
    size_t replayIndex = 0;
    bool injecting = false;
    bool died = false;
    bool wantRestart = false;
    std::array<bool, 4> held1{}, held2{};

    // settings (persisted)
    double speed() const;
    void setSpeed(double s);
    bool flag(char const* key) const;
    void setFlag(char const* key, bool v);
    void applyScale();

    // helpers
    static uint32_t frame();
    uint32_t totalFrames() const;

    // actions
    bool beginRecord();
    bool armReplay();
    bool beginReplay();
    void stop();
    bool pauseReplay();
    void resumeReplay();
    void reset();

    // game hooks
    bool onButton(bool down, int button, bool p1);  // false = swallow the input
    void onReset(int frame);
    void onComplete();
    void dispatch(GJBaseGameLayer* gl);

    // storage
    bool saveMacro(std::string const& name, std::string* savedAs = nullptr);
    bool loadMacro(std::string const& name);
    bool deleteMacro(std::string const& name);
    std::vector<MacroInfo> list();

    static void error(std::string const& msg);
    static void info(std::string const& msg);

private:
    void stopReplay();
    void releaseHeld();
};

} // namespace tb
