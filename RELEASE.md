## 8PM Mario Party 7 — 0.1.0-alpha.2: 4K display and HD textures

### New in this alpha
- Explicit 3840×2160 fullscreen output at 60 or 120 Hz (including fractional rates), with safe desktop-mode fallback, mode logging and F11 toggling.
- Existing 6x / 4K internal render scale is independent of output refresh. Original 59.94/50 Hz game timing is preserved; this is not a 120 FPS game patch.
- Dolphin native PNG/DDS texture replacement support, portable `user/Load/Textures/GP7/`, region-aware matching, optional prefetch and Open Texture Folder.
- Settings UI and CLI support, no bundled third-party textures.
- Corrected the virtual gamepad test's expected negative-axis value; retains the existing mapper behavior.
- Additional release gates for display mode validation, relocated settings, and synthetic replacement texture lookup/decoding.

### Carried forward from first alpha
- Eight-seat controller assignment lobby with arbitrary pairing and swapping.
- Independent stick and L/R action routing for native two-person-per-port controls.
- Explicit full-pad handoff for ordinary menus/minigames; F9 restores split.
- Portable folder-based launcher, local saves and Playnite `--play` option.

**Experimental:** Full gameplay with a real disc and eight QR Controller phones, the actual HD AI pack, and physical 4K120 output have not been verified. Shared face buttons remain shared per pair. Network play is not supported in 8PM mode; four-player minigame expansion is backlogged.

Extract the complete Windows x64 archive, then run **8PM-Mario-Party-7.exe**. See README for setup and [HD pack instructions](https://github.com/The-Power-0/8PM-Mario-Party-7#4k--120-hz-and-hd-texture-packs). No game files or texture pack included; supply your own supported disc and pack.
