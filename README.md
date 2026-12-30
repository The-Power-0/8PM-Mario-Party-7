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
