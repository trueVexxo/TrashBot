#pragma once
#include <Geode/Geode.hpp>
#include <array>
#include <cmath>
#include <cstdint>
#include <deque>
#include <memory>
#include <new>
#include <string>
#include <vector>

namespace tb {

struct Input {
    uint32_t frame;   // physics step index (FPS independent)
    uint8_t button;   // 1 = jump, 2 = left, 3 = right
    bool down;
    bool p1;
    uint8_t sub = 0;  // which processCommands call inside this step (0..7)
    // "frame fix": player state when the input happened (x is NaN when unknown)
    float x = NAN, y = 0.f, rot = 0.f, yv = 0.f;
};

// Chunked storage: no big reallocations/copies, 24 bytes per input, no fixed limit.
class InputStore {
public:
    static constexpr size_t CHUNK = 1 << 15;  // 32768 inputs = 256 KB per chunk

    size_t size() const { return m_size; }
    bool empty() const { return m_size == 0; }
    void clear() { m_chunks.clear(); m_chunks.shrink_to_fit(); m_size = 0; }
    void push_back(Input const& in) {
        if (m_size == m_chunks.size() * CHUNK) m_chunks.push_back(std::make_unique<Input[]>(CHUNK));
        m_chunks[m_size / CHUNK][m_size % CHUNK] = in;
        ++m_size;
    }
    void pop_back() { if (m_size) --m_size; }
    Input const& operator[](size_t i) const { return m_chunks[i / CHUNK][i % CHUNK]; }
    Input const& back() const { return (*this)[m_size - 1]; }
    // index of the first input whose frame >= frame
    size_t lowerBound(uint32_t frame) const {
        size_t lo = 0, hi = m_size;
        while (lo < hi) {
            size_t mid = lo + (hi - lo) / 2;
            if ((*this)[mid].frame < frame) lo = mid + 1; else hi = mid;
        }
        return lo;
    }
    void swap(InputStore& o) noexcept { m_chunks.swap(o.m_chunks); std::swap(m_size, o.m_size); }

private:
    std::vector<std::unique_ptr<Input[]>> m_chunks;
    size_t m_size = 0;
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
    InputStore inputs;
    std::string macroName = "(unsaved)";
    uint32_t macroLevel = 0;
    size_t replayIndex = 0;
    bool injecting = false;
    bool died = false;
    bool wantRestart = false;
    size_t syncs = 0;  // sync-only entries (button 0) inside `inputs`
    bool pauseOpen = false;
    bool fixOn = true;  // apply recorded player state during replay
    bool scaledByUs = false;
    bool inCommands = false;
    int lastProgress = -1;
    uint32_t callsAtProgress = 0;
    uint32_t curSub = 0;
    std::array<bool, 4> held1{}, held2{};

    // settings (persisted)
    double speed() const;
    void setSpeed(double s);
    bool flag(char const* key) const;
    void setFlag(char const* key, bool v);
    void applyScale(bool force1 = false);
    void enforceScale() {}  // (kept for compatibility; speed is applied in the scheduler hook)
    float timeFactor();     // multiplier applied to game time by the CCScheduler hook
    void rebuildHeld();
    void trimFrom(uint32_t frame);
    void recordSync(GJBaseGameLayer* gl);
    size_t inputCount() const { return inputs.size() - syncs; }
    void enterPause();
    void beginCommands();
    void endCommands() { inCommands = false; }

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
    bool onButton(GJBaseGameLayer* gl, bool down, int button, bool p1);  // false = swallow the input
    void onReset(int frame);
    void onComplete();
    void dispatch(GJBaseGameLayer* gl);

    // storage
    bool saveMacro(std::string const& name, std::string* savedAs = nullptr);
    bool loadMacro(std::string const& name);
    bool deleteMacro(std::string const& name);
    int deleteAllMacros();
    std::vector<MacroInfo> list();

    static void error(std::string const& msg);
    static void info(std::string const& msg);

private:
    void stopReplay();
    void releaseHeld();
};

} // namespace tb
