#include "Manager.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <cstdio>

using namespace geode::prelude;
namespace fs = std::filesystem;

namespace tb {
namespace {

constexpr char MAGIC[4] = {'T', 'B', 'M', '2'};
constexpr size_t HEADER = 16;  // magic + level + frames + count
constexpr size_t ENTRY = 21;   // frame(u32) + code(u8) + x,y,rot,yvel (4 floats)

void put32(std::vector<uint8_t>& b, uint32_t v) {
    for (int i = 0; i < 4; i++) b.push_back((v >> (8 * i)) & 0xFF);
}
float getF(uint8_t const* p);
void putF(std::vector<uint8_t>& b, float v);
uint32_t get32(uint8_t const* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
float getF(uint8_t const* p) {
    uint32_t u = get32(p);
    float f;
    std::memcpy(&f, &u, 4);
    return f;
}
void putF(std::vector<uint8_t>& b, float v) {
    uint32_t u;
    std::memcpy(&u, &v, 4);
    put32(b, u);
}
uint32_t fnvUpdate(uint32_t h, uint8_t const* p, size_t n) {
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
    return h;
}
uint32_t fnv(uint8_t const* p, size_t n) { return fnvUpdate(2166136261u, p, n); }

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
    return !std::strcmp(k, "autoRestart") || !std::strcmp(k, "recInfo") || !std::strcmp(k, "confirm") || !std::strcmp(k, "frameFix");
}

uint32_t levelId(PlayLayer* pl) {
    if (!pl || !pl->m_level) return 0;
    int id = pl->m_level->m_levelID.value();
    return id < 0 ? 0u : static_cast<uint32_t>(id);
}

// Plain C stdio wrapper. C++ iostream file classes crash on Android here: the game's libc++ and
// the mod's libc++ disagree about iostream internals, so iostreams are avoided completely.
struct CFile {
    FILE* f = nullptr;
    CFile(fs::path const& p, char const* mode) { f = std::fopen(p.string().c_str(), mode); }
    ~CFile() { if (f) std::fclose(f); }
    CFile(CFile const&) = delete;
    CFile& operator=(CFile const&) = delete;
    explicit operator bool() const { return f != nullptr; }
    bool read(void* b, size_t n) { return std::fread(b, 1, n, f) == n; }
    bool write(void const* b, size_t n) { return std::fwrite(b, 1, n, f) == n; }
    bool close() {
        if (!f) return true;
        int r = std::fclose(f);
        f = nullptr;
        return r == 0;
    }
};

// Streaming loader: reads the file in small chunks, so memory use is just the stored inputs.
bool loadFile(fs::path const& path, InputStore& out, uint32_t& level, uint32_t& frames, std::string& err) {
    std::error_code ec;
    auto size = fs::file_size(path, ec);
    if (ec || size < HEADER + 4) { err = "Bad file size"; return false; }
    CFile f(path, "rb");
    if (!f) { err = "Could not open file"; return false; }
    uint8_t h[HEADER];
    if (!f.read(h, HEADER)) { err = "Short header"; return false; }
    if (std::memcmp(h, MAGIC, 4) != 0) { err = "Not a TrashBot macro"; return false; }
    level = get32(h + 4);
    frames = get32(h + 8);
    uint32_t count = get32(h + 12);
    if (uint64_t(HEADER) + uint64_t(count) * ENTRY + 4 != uint64_t(size)) { err = "Invalid size"; return false; }

    uint32_t hash = fnvUpdate(2166136261u, h, HEADER);
    constexpr size_t PER_READ = 8192;
    std::vector<uint8_t> buf(PER_READ * ENTRY);
    uint32_t prev = 0;
    uint64_t done = 0;
    while (done < count) {
        size_t n = static_cast<size_t>(std::min<uint64_t>(PER_READ, count - done));
        if (!f.read(buf.data(), n * ENTRY)) {
            err = "Read error";
            return false;
        }
        hash = fnvUpdate(hash, buf.data(), n * ENTRY);
        for (size_t i = 0; i < n; i++) {
            uint8_t const* p = &buf[i * ENTRY];
            uint32_t fr = get32(p);
            uint8_t code = p[4];
            uint8_t btn = code & 7;
            if (btn > 3 || fr < prev) { err = "Invalid input data"; return false; }
            prev = fr;
            out.push_back({fr, btn, bool((code >> 3) & 1), bool((code >> 4) & 1), uint8_t((code >> 5) & 7),
                           getF(p + 5), getF(p + 9), getF(p + 13), getF(p + 17)});
        }
        done += n;
    }
    uint8_t tail[4];
    if (!f.read(tail, 4)) { err = "Missing checksum"; return false; }
    if (get32(tail) != hash) { err = "Checksum mismatch"; return false; }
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
void Manager::applyScale(bool) {
    // Nothing to do: the speed multiplier is applied by the CCScheduler::update hook (Hooks.cpp),
    // which calls timeFactor() every frame. The game's own time-scale value is left untouched.
}

float Manager::timeFactor() {
    if (!PlayLayer::get()) return 1.f;
    auto* scene = CCDirector::get()->getRunningScene();
    if (scene && scene->getChildByType<PauseLayer>(0)) return 1.f;  // menus stay at normal speed
    return static_cast<float>(speed());
}

void Manager::enterPause() { pauseOpen = true; }

void Manager::rebuildHeld() {
    held1.fill(false);
    held2.fill(false);
    for (size_t i = 0; i < inputs.size(); i++) {
        auto const& in = inputs[i];
        if (in.button > 0 && in.button < 4) (in.p1 ? held1 : held2)[in.button] = in.down;
    }
}

void Manager::beginCommands() {
    int f = static_cast<int>(frame());
    if (f != lastProgress) { lastProgress = f; callsAtProgress = 0; }
    curSub = callsAtProgress++;
    inCommands = true;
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
    fixOn = flag("frameFix");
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
        if (inputCount() == 0) error("Empty recording");
        else info(fmt::format("Recorded {} inputs", inputCount()));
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
    applyScale(true);
}

// ---------------------------------------------------------------- game hooks
bool Manager::onButton(GJBaseGameLayer* gl, bool down, int button, bool p1) {
    bool replaying = state == State::Replaying || state == State::ReplayPaused;
    if (replaying && !injecting) return false;  // user input is ignored while a macro drives the player
    if (button < 0 || button > 3) return true;
    auto& h = p1 ? held1 : held2;
    if (state == State::Recording && !injecting) {  // record exactly what the game receives
        try {
            uint32_t f = frame();
            uint32_t sub = inCommands ? curSub : (static_cast<int>(f) == lastProgress ? callsAtProgress : 0u);
            Input in{f, static_cast<uint8_t>(button), down, p1, static_cast<uint8_t>(std::min<uint32_t>(sub, 7))};
            PlayerObject* pl = gl ? (p1 ? gl->m_player1 : gl->m_player2) : nullptr;
            if (pl) {
                auto pos = pl->getPosition();
                in.x = pos.x;
                in.y = pos.y;
                in.rot = pl->getRotation();
                in.yv = static_cast<float>(pl->m_yVelocity);
            }
            inputs.push_back(in);
        } catch (std::bad_alloc const&) {
            state = State::Idle;
            error("Out of memory - recording stopped (you can still save)");
        }
    }
    h[button] = down;
    return true;
}

void Manager::trimFrom(uint32_t fr) {
    while (!inputs.empty() && inputs.back().frame >= fr) {
        if (inputs.back().button == 0 && syncs) syncs--;
        inputs.pop_back();
    }
}

// Every 16 physics steps while recording: store the player state (no button). During replay it keeps
// the player on the recorded path even in long stretches with no inputs.
void Manager::recordSync(GJBaseGameLayer* gl) {
    if (state != State::Recording || !gl || !gl->m_player1) return;
    uint32_t f = frame();
    if (f % 16 != 0 || curSub != 0) return;
    try {
        Input in{f, 0, false, true, 0};
        auto pos = gl->m_player1->getPosition();
        in.x = pos.x;
        in.y = pos.y;
        in.rot = gl->m_player1->getRotation();
        in.yv = static_cast<float>(gl->m_player1->m_yVelocity);
        inputs.push_back(in);
        syncs++;
    } catch (std::bad_alloc const&) {
        state = State::Idle;
        error("Out of memory - recording stopped (you can still save)");
    }
}

void Manager::onReset(int f) {
    held1.fill(false);
    held2.fill(false);
    lastProgress = -1;
    callsAtProgress = 0;
    inCommands = false;
    uint32_t fr = f < 0 ? 0u : static_cast<uint32_t>(f);

    if (pendingMode != State::Idle) {
        auto mode = pendingMode;
        pendingMode = State::Idle;
        uint32_t lvl = levelId(PlayLayer::get());
        if (mode == State::Recording) {
            if (fr == 0) {
                // fresh recording from the level start
                inputs.clear();
                syncs = 0;
                macroName = "(unsaved)";
                macroLevel = lvl;
            } else {
                // practice mode: continue the current macro from this checkpoint (checkpoints untouched)
                if (inputs.empty()) { error("Record from the start first, then continue from checkpoints"); return; }
                if (macroLevel && macroLevel != lvl) { error("Macro belongs to another level"); return; }
                trimFrom(fr);
                rebuildHeld();
            }
        }
        state = mode;
        replayIndex = inputs.lowerBound(fr);  // replay can also start from a practice checkpoint
        died = false;
        applyScale();
        return;
    }
    if (state == State::Recording) {
        // dropped attempt: discard inputs that belong to the rewound timeline
        trimFrom(fr);
        rebuildHeld();  // button state at the checkpoint = state after the kept inputs
        return;
    }
    if (state == State::Replaying || state == State::ReplayPaused) {
        if (died && !flag("autoRestart")) {
            stopReplay();
            info("Replay stopped (player died)");
        } else {
            state = State::Replaying;
            replayIndex = inputs.lowerBound(fr);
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
    uint64_t cur = (uint64_t(frame()) << 8) | curSub;
    injecting = true;
    while (replayIndex < inputs.size()) {
        auto const& in = inputs[replayIndex];
        if (((uint64_t(in.frame) << 8) | in.sub) > cur) break;
        replayIndex++;
        if (fixOn && !std::isnan(in.x)) {
            // snap the player back to the recorded state when it drifted (checkpoint/practice drift)
            PlayerObject* pl = in.p1 ? gl->m_player1 : gl->m_player2;
            if (pl) {
                auto cur = pl->getPosition();
                if (std::fabs(cur.x - in.x) > 0.0005f || std::fabs(cur.y - in.y) > 0.0005f) pl->setPosition({in.x, in.y});
                if (std::fabs(pl->getRotation() - in.rot) > 0.01f) pl->setRotation(in.rot);
                if (std::fabs(static_cast<float>(pl->m_yVelocity) - in.yv) > 1e-4f) pl->m_yVelocity = in.yv;
            }
        }
        if (in.button != 0) gl->handleButton(in.down, in.button, in.p1);
    }
    injecting = false;
}

// ---------------------------------------------------------------- storage
bool Manager::saveMacro(std::string const& rawName, std::string* savedAs) {
    if (state == State::Recording) { error("Stop recording first"); return false; }
    if (inputCount() == 0) { error("Empty recording, nothing to save"); return false; }
    std::string name = sanitize(rawName);
    if (name.empty()) name = fmt::format("macro_{}", static_cast<unsigned>(std::time(nullptr) % 100000));

    if (inputs.size() > UINT32_MAX) { error("Too many inputs to save"); return false; }

    auto dir = macroDir();
    auto path = dir / (name + ".tbm");
    auto tmp = dir / (name + ".tmp");
    {
        CFile f(tmp, "wb");
        if (!f) { error("Could not create macro file"); return false; }

        // stream in small chunks so no huge temporary buffer is needed
        std::vector<uint8_t> chunk;
        chunk.reserve(65536 + 16);
        uint32_t hash = 2166136261u;
        auto flush = [&]() {
            hash = fnvUpdate(hash, chunk.data(), chunk.size());
            bool w = f.write(chunk.data(), chunk.size());
            chunk.clear();
            return w;
        };
        bool ok = true;
        chunk.insert(chunk.end(), MAGIC, MAGIC + 4);
        put32(chunk, macroLevel);
        put32(chunk, inputs.back().frame);
        put32(chunk, static_cast<uint32_t>(inputs.size()));
        for (size_t i = 0; i < inputs.size(); i++) {
            auto const& in = inputs[i];
            put32(chunk, in.frame);
            chunk.push_back(uint8_t((in.button & 7) | (in.down ? 8 : 0) | (in.p1 ? 16 : 0) | ((in.sub & 7) << 5)));
            putF(chunk, in.x);
            putF(chunk, in.y);
            putF(chunk, in.rot);
            putF(chunk, in.yv);
            if (chunk.size() >= 65536 && !(ok = flush())) break;
        }
        if (ok) ok = flush();
        if (ok) {
            put32(chunk, hash);  // checksum itself is not hashed
            ok = f.write(chunk.data(), chunk.size());
            if (!f.close()) ok = false;
        }
        if (!ok) {
            f.close();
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
    InputStore parsed;
    uint32_t level = 0, frames = 0;
    std::string err;
    bool ok = false;
    try {
        ok = loadFile(path, parsed, level, frames, err);
    } catch (std::bad_alloc const&) {
        error("Out of memory while loading macro");
        return false;
    }
    if (!ok) { error("Corrupted macro: " + err); return false; }
    if (parsed.empty()) { error("Macro is empty"); return false; }
    if (state != State::Idle) stopReplay();
    inputs.swap(parsed);
    syncs = 0;
    for (size_t i = 0; i < inputs.size(); i++) if (inputs[i].button == 0) syncs++;
    macroName = name;
    macroLevel = level;
    info(fmt::format("Loaded '{}' ({} inputs)", name, inputCount()));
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

int Manager::deleteAllMacros() {
    int n = 0;
    std::error_code ec;
    for (auto const& e : fs::directory_iterator(macroDir(), ec)) {
        if (ec) break;
        auto ext = e.path().extension();
        if (e.is_regular_file() && (ext == ".tbm" || ext == ".tmp")) {
            std::error_code rec;
            if (fs::remove(e.path(), rec) && !rec) n++;
        }
    }
    macroName = "(unsaved)";
    info(fmt::format("Deleted {} macro(s)", n));
    return n;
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
        CFile f(e.path(), "rb");
        if (f && f.read(h, HEADER) && std::memcmp(h, MAGIC, 4) == 0) {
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
