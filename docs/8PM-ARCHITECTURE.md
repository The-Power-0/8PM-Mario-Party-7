# 8PM architecture and validation

## Controller boundary

The decompilation symbols for HuPadRead and HuPad input arrays expose the original four GameCube pad interfaces. Native eight-player minigames already interpret two independent stick/trigger sets on each port. Rather than expand guest memory layouts or patch all game states, the host maps eight independent SDL gamepad instance IDs to eight seats, then composes four pad samples. Each person's left stick is routed to their team's main stick (left seat) or C-stick (right seat); either mapped shoulder action becomes L (left) or R (right). Shared face/menu buttons are OR-combined. This preserves the guest ABI and existing assets.

The lobby selects arbitrary pairings using stable instance IDs for the session. Swapping an assigned controller swaps the two occupants. The runtime retains the device handles across lobby/game transition. The lobby has per-seat readiness and activity meters, shuffle, swaps, and a start gate. Full-pad ownership is scene-aware, with Back/Select handoff and F9 split overrides. The original game remains responsible for characters, team/mode rules and gameplay. No guest code or decompilation source is embedded.

## Portable distribution

The setup GUI uses the upstream disc extraction and static recompilation pipeline with the bundled compiler. Root-relative paths are resolved from the executable's current folder. Both the GUI and command-line launch routes explicitly set the game and save directories. Readiness requires the extracted game and upstream setup/module stamps. A release archive contains the host/tools only; the generated game folder remains local. Move the directory as a unit, not the executable alone.

## Automated gates

- Pure C++: eight seat isolation, swaps, duplicate prevention, independent stick/trigger routing, full-pad handoff, disconnect neutrality.
- Save path suite: portable precedence, backup and migration behavior.
- SDL virtual controller test: eight virtual gamepads, per-seat input isolation, ownership and reconnect.
- Build, clean-repo audit, package audit, clean PATH startup checks after moving the extracted release to a different directory.

## Real-game acceptance (not yet completed)

1. Use a supported personal disc dump; compile, launch, restart and relocate entire installation to another drive.
2. Connect eight QR Controller virtual DS4 devices. Assign deliberately out of order; swap players and observe the intended teams. Test each seat's stick and action.
3. Navigate main menus, character selection, team selection, all available eight-player modes and rules, each native eight-player minigame (including shared face-button actions), results, next round and pause.
4. Verify automatic full-pad ownership in ordinary four-player minigames, both partners navigating known menu overlays, and manual ownership handoff. Test disconnect/reconnect, menu control with arbitrary pairing, saves after restart, and Playnite fullscreen launch.
5. Record any minigame-specific mapping exceptions. Refine overlay classification using real-game testing. Upgrading ordinary four-player minigames to eight distinct players remains subsequent work.

No real-disc or eight-phone test has been completed for this alpha. Passing the host tests does not prove guest compatibility.


## Graphics upgrade (alpha.2)

Host display mode resolution and physical refresh are distinct from the native guest VI rate. SDL requests an exact UHD mode (with fractional-rate tolerance); unsupported modes use desktop fullscreen. The host does not change guest timing, input scheduling or port mapping. The inherited 6x internal scale remains independent of display mode.

The renderer uses the pinned Dolphin texture replacement subsystem rather than converting pack assets. The native host passes the active game ID and portable user path to the renderer; after initialization, the GPU owner thread indexes local texture files. Opt-in caching and full texture hash sampling are enabled only with replacements enabled. Shader precompile does not load packs.

Release gates check supported/fallback mode matching and portable config round trips, PNG/DDS decoding, and region-free hashed replacement lookup with generated synthetic textures. They do not certify physical display mode switching or the actual third-party pack.


## Party lobby and input management (alpha.3)

The host reads the active region's overlay table/current overlay with bounded, big-endian reads from guest MEM1. It recognizes the native eight-player minigame overlay names from the [public debug menu documentation](https://tcrf.net/Mario_Party_7/Debug_Menu). Three consecutive identical observations establish the scene; transient loading observations do not remove manual overrides. Standard numbered minigames use a full pad (left player first), known front-end menus arbitrate the main stick between partners, and uncertain names preserve split input. No guest memory is written. Explicit handoffs and forced split expire with a stable new scene.

Controller identity is session-local, and an unassigned device cannot evict an occupied seat. Reconnecting explicitly fills a selected vacant slot. The lobby retains existing SDL handles across launch. The QR layout uses a PlayStation virtual gamepad with default SDL bindings and requires no change to per-game or driver profiles.

Local synthetic tests cover the overlay table, invalid pointers, classification, debounce, ownership, readiness and swaps. Windows CI exercises real SDL virtual gamepads and verifies the HTML command contract. These tests are not substitutes for live game/phone acceptance.

## Selected-player routing (alpha.6)

A standard minigame's leading four configuration rows may include CPU or unset
entries or a human participant assigned to a different guest pad. The host now
resolves each human character against the original eight board seats, independent
of the destination pad. Unique matches take full-pad ownership; after a valid
partial selection, unmapped ports are neutral. Conflicting assignments do not
confer ownership, and completely unresolved snapshots retain the last reliable
selection. The split ABI is restored at stable overlay transitions. Manual
Back/Select handoff applies to the source team; the F9 split override restores the
original four physical team ports. If both teammates occupy separate guest pads,
automatic or manual handoff cannot make one controller drive both.

Synthetic tests cover all eight physical seats at every guest destination,
two-participant rosters, conflicting rows and scene restoration. The SDL
preflight exercises all eight selected seats compacted to guest pad zero. These
fixtures test host routing, not the retail game's natural selection behavior.

### Live turn-intro timing capture

In a local eight-seat session, press **Ctrl+F8** immediately before the turn
introduction, then again as soon as board/dice controls are available. The host
logs a bounded sample of guest execution addresses every four fields, including
scene, module pointer, and field number, to `user/Logs/host.log` (look for
`[8pm-trace]`). It stops automatically after 1,200 fields (about 20–24 seconds
of guest time), or upon loading a save state. No RAM dumps, game assets, or
input contents are logged by this capture. It does not alter pacing or guest
state. A real trace is needed before targeting the turn-intro animation.
