# 8PM Mario Party 7

<img src="assets/8pm-logo.svg" width="180" alt="8PM">

An experimental portable Windows recompilation frontend and local eight-controller bridge for Mario Party 7, built on [mp7-recomp](https://github.com/Vyzroh/mp7-recomp). **No game data is included.** You supply your own supported game dump; setup recompiles it locally. This is not a standalone recreation of the game.

## Getting started

1. Download and extract the Windows x64 ZIP from [Releases](https://github.com/The-Power-0/8PM-Mario-Party-7/releases).
2. Open **8PM-Mario-Party-7.exe**, select your own supported disc image (USA Rev 1, Europe Rev 0, or Japan Rev 0; check the upstream compatibility notes), and choose a writable installation folder. Click Setup. The compiler and dependencies are included.
3. Connect eight QR Controller phones as distinct virtual gamepads before pressing Play.
4. In the team lobby, select a seat and press Cross/A on that player's device. Click any occupied seat and press another assigned player's Cross/A to swap them. Press F2 to fill vacant seats in SDL detection order. Click Play once eight are assigned.
5. Select a native eight-player mode in the game. Team 1–4 are GameCube ports; each has a left and right human.

For regular four-player games, click Standard 4P before starting. During an eight-seat session, Back/Select takes full control of that team's GameCube pad for menus or ordinary four-player minigames; a second press restores split input. F9 resets all teams to split input. This is an explicit handoff, not automatic minigame detection.

## Portable installation

Keep the entire folder together. The setup program, native host, runtime libraries, compiler, and local `user/` directory are relative to that folder. Locally generated game files, compiled modules, settings and saves stay in `user/`. Copy or move the complete directory after closing the game; do not distribute the compiled game folder. A desktop shortcut, if opted into, needs recreating after moving. For Playnite, use the copied **8PM-Mario-Party-7.exe** with argument `--play` to go directly to the team lobby and launch fullscreen.

## 4K / 120 Hz and HD texture packs

In the game's startup settings, choose **Display → Internal Resolution → 6x (3840x2160)** and **Fullscreen Output → 4K / 120 Hz**, then start in Fullscreen. This requests an exclusive 3840×2160 mode at 120 or 119.88 Hz when the connected display/GPU supports it. Otherwise the runtime uses the current desktop mode and logs the fallback. You can also set Windows to 3840×2160 at 120 Hz and choose Desktop (current refresh). F11 toggles fullscreen.

The display refresh does not double the game's simulation or animation rate: NTSC gameplay remains at native ~59.94 Hz (PAL 50 Hz), and suitable hardware can output that on a 120 Hz display. A true 120 FPS rendering/interpolation mod is not implemented.

For HD textures, download the Mario Party 7 portion of the [Mario Party 4–7 HD AI texture pack by Venomalia](https://forums.dolphin-emu.org/Thread-mario-party-4-7-hd-ai-24-11-2022) separately. It is not bundled or downloaded by this project.

1. Run setup once. Open **Quality → Open Texture Folder**, or navigate to the installation's `user/Load/Textures/GP7/`.
2. Extract the pack's **GP7 folder contents** into that folder, retaining the original file names and nested directories. Avoid creating a second GP7 folder inside it. Dolphin-format `tex1_*.png` and `tex1_*.dds` are recognized. A region-specific folder such as `GP7E01` beside GP7 takes priority for that region.
3. Turn on **HD Texture Pack** in Quality. Prefetch is optional: it trades additional RAM and startup time for fewer first-use loads.
4. Save settings and start the game. The renderer logs the game ID, texture folder and enabled preferences. When enabled, it searches for matching texture hashes and falls back to the original game textures when no replacement exists.

All settings and user-installed packs stay inside the portable installation. For advanced startup overrides: `--display-output 4k120 --hd-textures`; add `--prefetch-hd-textures` if desired. These options target the native host. Actual pack/gameplay and a physical 4K120 display still need end-to-end validation.

## Alpha scope

- Eight distinct physical/virtual SDL controllers with arbitrary host-side pairings and swap logic.
- Independent main/C-stick and L/R action inputs in native eight-player minigames.
- Shared A/B/X/Y/Z/Start/D-pad within each pair, as in the original four-port controller interface.
- Single vacant seat recovery via confirm on a replacement device. Restart the lobby if multiple seats disconnect.
- No new eight-player conversions of standard four-player minigames; those are backlogged.
- 8PM mode is local-only; mic and network multiplayer are not supported in this mode.
- Full original-game behavior, QR Controller interoperability, and portability after actual local recompilation need real-disc validation. This is a pre-release, not a claim of all-minigame compatibility.

Read [architecture and QA](docs/8PM-ARCHITECTURE.md) for implementation details, [upstream documentation](docs/UPSTREAM.md) for supported versions, and [the upstream project](https://github.com/Vyzroh/mp7-recomp) for original runtime history.

## License and credits

GPL-3.0, as inherited from Vyzroh/mp7-recomp. Retains upstream and third-party notices; see LICENSE and bundled notices. Research reference: [Mario Party 7 decompilation](https://github.com/mariopartyrd/marioparty7). The 8PM changes are host-side original controller and portability infrastructure, not distributed decompiled game assets or game binaries. Mario Party is the property of its respective owners. This project is unofficial.
