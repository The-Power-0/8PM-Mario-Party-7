## 8PM Mario Party 7 — 0.1.0-alpha.5: Automated Validation

- New `8PM-Validate.bat` and `8PM-Validate.ps1` in the portable install. Run the quick or default 19-case suite without any phones or manual gameplay.
- Eight SDL virtual gamepads pass through the real lobby and routing system. Checks cover seat assignment and readiness, stick/trigger/face-button isolation, synthetic participant selection, manual handoff, reconnect and split restoration.
- Direct-start runs now require the real requested guest overlay to load and remain loaded, with all eight seat probes observed at the guest PADRead boundary. The instruction-screen driver attempts START and A rather than assuming menu selection starts gameplay.
- Each case uses a fresh local test profile, a bounded runtime, explicit pass/fail and a compact ZIP report. Existing compiled game modules and saves are retained.
- The Windows release workflow runs the game-independent routing and SDL virtual-device fixture tests before publishing.

**Experimental:** These diagnostics do not prove natural board-to-minigame transitions, full minigame completion, graphics/audio, or real QR phone transport. The validator uses a Null renderer and direct-start guest scenarios. Standard four-player minigames still use one active partner per team.

Update existing installations with the portable setup's **Update / Repair** option. Do not recompile identical game inputs unnecessarily. Run setup to finish missing overlay packs before validation; no disc, game files or textures are shipped.
