#include "Manager.hpp"
#include <algorithm>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>

using namespace geode::prelude;
namespace fs = std::filesystem;

namespace tb {
namespace {

constexpr char MAGIC[4] = {'T', 'B', 'M', '1'};
constexpr size_t HEADER = 16;  // magic + level + frames + count
constexpr size_t ENTRY = 5;    // frame(u32) + code(u8)
constexpr uint32_t MAX_INPUTS = 2000000;

void put32(std::vector<uint8_t>& b, uint32_t v) {
    for (int i = 0; i < 4; i++) b.push_back((v >> (8 * i)) & 0xFF);
}
uint32_t get32(uint8_t const* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
uint32_t fnv(uint8_t const* p, size_t n) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
    return h;
}
fs::path macroDir() {
fs::path d = fs::path([](auto const& p) { if constexpr (requires { p.string(); }) return std::string(p.string()); else if constexpr (requires { p.str(); }) return std::string(p.str()); else return std::string(p.c_str()); }(Mod::get()->getSaveDir())) / "macros";
    std::error_code ec;
    fs::create_directories(d, ec);
    return d;
}

std::string sanitize(std::string const& in) {
    std::string out;
    for (char c : in) {
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == ' ') out += c;
        if (out.size() >= 24) break;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    size_t s = out.find_first_not_of(' ');
    return s == std::string::npos ? std::string() : out.substr(s);
}

bool defFlag(char const* k) {
    return !std::strcmp(k, "autoRestart") || !std::strcmp(k, "recInfo") || !std::strcmp(k, "confirm");
}

uint32_t levelId(PlayLayer* pl) {
    if (!pl || !pl->m_level) return 0;
    int id = pl->m_level->m_levelID.value();
    return id < 0 ? 0u : static_cast<uint32_t>(id);
}

bool parseMacro(std::vector<uint8_t> const& b, uint32_t& level, uint32_t& frames,
                std::vector<Input>& out, std::string& err) {
    if (b.size() < HEADER + 4) { err = "File too small"; return false; }
    if (std::memcmp(b.data(), MAGIC, 4) != 0) { err = "Not a TrashBot macro"; return false; }
    level = get32(&b[4]);
    frames = get32(&b[8]);
    uint32_t count = get32(&b[12]);
    if (count > MAX_INPUTS || b.size() != HEADER + size_t(count) * ENTRY + 4) { err = "Invalid size"; return false; }
    if (get32(&b[b.size() - 4]) != fnv(b.data(), b.size() - 4)) { err = "Checksum mismatch"; return false; }
    out.clear();
    out.reserve(count);
    uint32_t prev = 0;
    for (uint32_t i = 0; i < count; i++) {
        uint8_t const* p = &b[HEADER + size_t(i) * ENTRY];
        uint32_t fr = get32(p);
        uint8_t code = p[4];
        uint8_t btn = code & 7;
        if (btn < 1 || btn > 3 || fr < prev) { err = "Invalid input data"; return false; }
        prev = fr;
        out.push_back({fr, btn, bool((code >> 3) & 1), bool((code >> 4) & 1)});
    }
    if (count && frames != prev) { err = "Frame count mismatch"; return false; }
    return true;
}

} // namespace

Manager& Manager::get() {
    static Manager m;
    return m;
}

void Manager::error(std::string const& msg) {
    Notification::create(msg, NotificationIcon::Error, 2.5f)->show();
}
void Manager::info(std::string const& msg) {
    Notification::create(msg, NotificationIcon::Success, 2.0f)->show();
}

// ---------------------------------------------------------------- settings
double Manager::speed() const {
    return std::clamp(Mod::get()->getSavedValue<double>("speed", 1.0), 0.1, 4.0);
}
void Manager::setSpeed(double s) {
    Mod::get()->setSavedValue<double>("speed", std::clamp(s, 0.1, 4.0));
    (void)Mod::get()->saveData();
    applyScale();
}
bool Manager::flag(char const* k) const {
    return Mod::get()->getSavedValue<bool>(k, defFlag(k));
}
void Manager::setFlag(char const* k, bool v) {
    Mod::get()->setSavedValue<bool>(k, v);
    (void)Mod::get()->saveData();
}
void Manager::applyScale() {
    bool replaying = state == State::Replaying || state == State::ReplayPaused;
    CCDirector::get()->getScheduler()->setTimeScale(replaying ? static_cast<float>(speed()) : 1.f);
}

// ---------------------------------------------------------------- helpers
uint32_t Manager::frame() {
    auto pl = PlayLayer::get();
    if (!pl) return 0;
    int f = pl->m_gameState.m_currentProgress;
    return f < 0 ? 0u : static_cast<uint32_t>(f);
}
uint32_t Manager::totalFrames() const {
    return inputs.empty() ? 0u : inputs.back().frame;
}

// ---------------------------------------------------------------- actions
bool Manager::beginRecord() {
    auto pl = PlayLayer::get();
    if (!pl) { error("Open a level first"); return false; }
    if (state == State::Recording) { error("Already recording"); return false; }
    if (state != State::Idle) stopReplay();
    inputs.clear();
    inputs.reserve(4096);
    macroName = "(unsaved)";
    macroLevel = levelId(pl);
    pendingMode = State::Recording;
    pl->resetLevel();
    if (state != State::Recording) { pendingMode = State::Idle; return false; }
    return true;
}

bool Manager::armReplay() {
    auto pl = PlayLayer::get();
    if (!pl) { error("Open a level first"); return false; }
    if (state == State::Recording) { error("Stop recording first"); return false; }
    if (inputs.empty()) { error("No macro loaded"); return false; }
    if (macroLevel && macroLevel != levelId(pl)) { error("Macro belongs to another level"); return false; }
    pendingMode = State::Replaying;
    return true;
}

bool Manager::beginReplay() {
    if (!armReplay()) return false;
    PlayLayer::get()->resetLevel();
    if (state != State::Replaying) { pendingMode = State::Idle; return false; }
    return true;
}

void Manager::stop() {
    if (state == State::Recording) {
        state = State::Idle;
        if (inputs.empty()) error("Empty recording");
        else info(fmt::format("Recorded {} inputs", inputs.size()));
    } else if (state == State::Replaying || state == State::ReplayPaused) {
        stopReplay();
        info("Replay stopped");
    }
}

bool Manager::pauseReplay() {
    if (state != State::Replaying) { error("No replay running"); return false; }
    state = State::ReplayPaused;
    return true;
}
void Manager::resumeReplay() {
    if (state == State::ReplayPaused) state = State::Replaying;
}

void Manager::stopReplay() {
    state = State::Idle;
    applyScale();
    releaseHeld();
}

void Manager::releaseHeld() {
    auto pl = PlayLayer::get();
    if (!pl) return;
    injecting = true;
    for (int p = 0; p < 2; p++) {
        auto& h = p == 0 ? held1 : held2;
        for (int b = 1; b < 4; b++) {
            if (h[b]) pl->handleButton(false, b, p == 0);
        }
    }
    injecting = false;
    held1.fill(false);
    held2.fill(false);
}

void Manager::reset() {
    state = State::Idle;
    pendingMode = State::Idle;
    injecting = died = wantRestart = false;
    held1.fill(false);
    held2.fill(false);
    applyScale();
}

// ---------------------------------------------------------------- game hooks
bool Manager::onButton(bool down, int button, bool p1) {
    bool replaying = state == State::Replaying || state == State::ReplayPaused;
    if (replaying && !injecting) return false;  // user input is ignored while a macro drives the player
    if (button < 0 || button > 3) return true;
    auto& h = p1 ? held1 : held2;
    if (state == State::Recording && !injecting && h[button] != down) {
        inputs.push_back({frame(), static_cast<uint8_t>(button), down, p1});
    }
    h[button] = down;
    return true;
}

void Manager::onReset(int f) {
    held1.fill(false);
    held2.fill(false);
    uint32_t fr = f < 0 ? 0u : static_cast<uint32_t>(f);

    if (pendingMode != State::Idle) {
        auto mode = pendingMode;
        pendingMode = State::Idle;
        if (fr != 0) {
            error("Start from the level beginning (no checkpoint/start pos)");
            return;
        }
        state = mode;
        replayIndex = 0;
        died = false;
        applyScale();
        return;
    }
    if (state == State::Recording) {
        // dropped attempt: discard inputs that belong to the rewound timeline
        while (!inputs.empty() && inputs.back().frame >= fr) inputs.pop_back();
        return;
    }
    if (state == State::Replaying || state == State::ReplayPaused) {
        if (died && !flag("autoRestart")) {
            stopReplay();
            info("Replay stopped (player died)");
        } else {
            state = State::Replaying;
            replayIndex = std::lower_bound(inputs.begin(), inputs.end(), fr,
                              [](Input const& i, uint32_t v) { return i.frame < v; }) - inputs.begin();
        }
        died = false;
    }
}

void Manager::onComplete() {
    if (state == State::Recording) {
        stop();
    } else if (state == State::Replaying || state == State::ReplayPaused) {
        if (flag("loop")) wantRestart = true;
        else { stopReplay(); info("Replay finished"); }
    }
}

void Manager::dispatch(GJBaseGameLayer* gl) {
    uint32_t f = frame();
    injecting = true;
    while (replayIndex < inputs.size() && inputs[replayIndex].frame <= f) {
        auto const& in = inputs[replayIndex++];
        gl->handleButton(in.down, in.button, in.p1);
    }
    injecting = false;
}

// ---------------------------------------------------------------- storage
bool Manager::saveMacro(std::string const& rawName, std::string* savedAs) {
    if (state == State::Recording) { error("Stop recording first"); return false; }
    if (inputs.empty()) { error("Empty recording, nothing to save"); return false; }
    std::string name = sanitize(rawName);
    if (name.empty()) name = fmt::format("macro_{}", static_cast<unsigned>(std::time(nullptr) % 100000));

    std::vector<uint8_t> buf;
    buf.reserve(HEADER + inputs.size() * ENTRY + 4);
    buf.insert(buf.end(), MAGIC, MAGIC + 4);
    put32(buf, macroLevel);
    put32(buf, inputs.back().frame);
    put32(buf, static_cast<uint32_t>(inputs.size()));
    for (auto const& in : inputs) {
        put32(buf, in.frame);
        buf.push_back(uint8_t((in.button & 7) | (in.down ? 8 : 0) | (in.p1 ? 16 : 0)));
    }
    put32(buf, fnv(buf.data(), buf.size()));

    auto dir = macroDir();
    auto path = dir / (name + ".tbm");
    auto tmp = dir / (name + ".tmp");
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) { error("Could not create macro file"); return false; }
        f.write(reinterpret_cast<char const*>(buf.data()), static_cast<std::streamsize>(buf.size()));
        f.flush();
        if (!f) {
            std::error_code ec;
            fs::remove(tmp, ec);
            error("Failed to save macro");
            return false;
        }
    }
    std::error_code ec;
    fs::rename(tmp, path, ec);
    if (ec) {
        ec.clear();
        fs::remove(path, ec);
        ec.clear();
        fs::rename(tmp, path, ec);
        if (ec) { error("Failed to finalize macro file"); return false; }
    }
    macroName = name;
    if (savedAs) *savedAs = name;
    info("Saved '" + name + "'");
    return true;
}

bool Manager::loadMacro(std::string const& name) {
    if (state == State::Recording) { error("Stop recording first"); return false; }
    auto path = macroDir() / (name + ".tbm");
    std::error_code ec;
    if (!fs::exists(path, ec)) { error("Macro file not found"); return false; }
    std::ifstream f(path, std::ios::binary);
    if (!f) { error("Could not open macro"); return false; }
    std::vector<uint8_t> buf((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    std::vector<Input> parsed;
    uint32_t level = 0, frames = 0;
    std::string err;
    if (!parseMacro(buf, level, frames, parsed, err)) { error("Corrupted macro: " + err); return false; }
    if (parsed.empty()) { error("Macro is empty"); return false; }
    if (state != State::Idle) stopReplay();
    inputs = std::move(parsed);
    macroName = name;
    macroLevel = level;
    info(fmt::format("Loaded '{}' ({} inputs)", name, inputs.size()));
    return true;
}

bool Manager::deleteMacro(std::string const& name) {
    auto path = macroDir() / (name + ".tbm");
    std::error_code ec;
    if (!fs::exists(path, ec)) { error("Macro file not found"); return false; }
    if (!fs::remove(path, ec) || ec) { error("Could not delete macro"); return false; }
    if (macroName == name) macroName = "(unsaved)";
    info("Deleted '" + name + "'");
    return true;
}

std::vector<MacroInfo> Manager::list() {
    std::vector<MacroInfo> out;
    std::error_code ec;
    for (auto const& e : fs::directory_iterator(macroDir(), ec)) {
        if (ec) break;
        if (!e.is_regular_file() || e.path().extension() != ".tbm") continue;
        MacroInfo mi;
        mi.name = e.path().stem().string();
        uint8_t h[HEADER];
        std::ifstream f(e.path(), std::ios::binary);
        if (f.read(reinterpret_cast<char*>(h), HEADER) && std::memcmp(h, MAGIC, 4) == 0) {
            mi.frames = get32(h + 8);
            mi.count = get32(h + 12);
        } else {
            mi.valid = false;
        }
        out.push_back(std::move(mi));
    }
    std::sort(out.begin(), out.end(), [](auto const& a, auto const& b) { return a.name < b.name; });
    return out;
}

} // namespace tb
