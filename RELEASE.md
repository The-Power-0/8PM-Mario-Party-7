## 8PM Mario Party 7 — 0.1.0-alpha.4: Smart Handoff & Portable Updates

- Experimental game-aware teammate selection for ordinary minigames: remembers eight board characters and resolves the four active characters by port. Falls back to the left seat (or available partner) when the roster cannot be matched; manual HANDOFF and split override remain available.
- Background SDL gamepad input is enabled by default, including QR Controller virtual pads; keyboard still requires focus.
- **Update / Repair** in the existing setup executable: choose the existing folder, leave the disc blank, and preserve local data. Unchanged release files are reused; compatible compiled modules and shader caches are retained. Changed recompilation inputs trigger the existing rebuild checks.
- Added synthetic coverage for roster bounds, participant ownership, handoff, disconnect, scene transitions, and incremental copy/cache rules.
- Retains the eight-seat lobby, QR layout, 4K/120 Hz output option and local HD texture support.

**Experimental:** Actual per-minigame guest roster semantics and background input with real QR Controller phones must still be verified with an owned disc. Standard four-player minigames have not been converted to eight-player games. All game data and textures remain local.

Extract the complete Windows x64 archive. For an existing installation, use **Update / Repair** as described above (back up first). For a fresh installation, select your own supported disc.
