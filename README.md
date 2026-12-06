# TrashBot – Geode macro / replay mod

Record inputs in a level, save them, replay them. Opened via a small trash-can button that exists only
in the gameplay pause menu, placed below the eye icon.

## Build
```
export GEODE_SDK=/path/to/geode-sdk
geode sdk install-binaries   # once
cmake -B build-android64 -DCMAKE_TOOLCHAIN_FILE=... -DANDROID_ABI=arm64-v8a   # or use the CI workflow
cmake --build build-android64 --config RelWithDebInfo
```
Easiest: push to GitHub and run `.github/workflows/build.yml` (Android64 + Android32); the
artifact contains the `.geode`. Or use `geode build --platform android64` with the Geode CLI.
Install by copying the `.geode` into `Android/media/com.geode.launcher/game/geode/mods/`.

## Use
1. Pause a level, tap **TB**.
2. **Record** restarts the level from frame 0 and starts capturing; die = the dropped attempt is trimmed.
   Pause and **Stop** (or finish the level) to end it.
3. **Save** (optional name) / **Load** / **Delete** the macro selected with `< >`.
4. **Play** replays through the real input path (`handleButton`), **Restart** replays from the start,
   **Pause** holds the replay (resume with Play or the normal Resume button), **Stop** ends it.

Macros: `<save dir>/macros/*.tbm` – compact binary (magic, level id, frames, count, 5-byte inputs,
FNV-1a checksum). Stored in the mod's private save dir, so no Android storage permission is needed.
Timing is in physics steps (240/s), so it is independent of display FPS. Speed uses the scheduler time scale.

## Known limits / things to verify
- Record/replay must start from the level start (no checkpoints/start pos); the mod refuses otherwise.
- Eye icon placement: `src/Hooks.cpp` looks up the eye by node ID (list in `customSetup`), falling back to
  `right-button-menu`, then a fixed right-edge position. Confirm the real ID for your GD version.
- Hooked signatures (`GJBaseGameLayer::processCommands(float)`, `handleButton`, `PlayLayer::resetLevel`,
  `destroyPlayer`, `levelComplete`, `onQuit`, `PauseLayer::onResume`) and `m_gameState.m_currentProgress`
  must match your bindings; adjust if the compiler reports a mismatch.
- No physics-bypass: replay is exact only for deterministic levels (no RNG triggers).
