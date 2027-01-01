## 8PM Mario Party 7 — 0.1.0-alpha.6: Selected Player Routing

- Route ordinary minigame participants by the character-to-seat mapping established on the board, not by assuming the guest pad is the original team's pad.
- Support partial human rosters, including solo DK/Bowser events and selected-teammate/duel scenarios. A selected character can be assigned to a different guest pad; CPU/unset rows and conflicting assignments do not automatically grant controller ownership.
- Neutralize unassigned guest ports once a valid partial selection is observed. Native eight-player split controls are restored automatically when the overlay changes; Back/Select handoff and F9 / Shift+F9 overrides remain available.
- Expanded pure-host tests for all eight seats on all four destination pads, ambiguous inputs, partial and changing rosters, split restoration, and an SDL virtual-controller solo routing fixture.
- New optional **Ctrl+F8** timing capture in the local game. Press just before a turn introduction starts and again when the dice/board controls become available. It ends automatically after 1,200 fields and writes sampled execution addresses (not game data or memory contents) to `user/Logs/host.log` with the prefix `[8pm-trace]`. This does **not** change game speed yet.

Use portable setup's **Update / Repair** to upgrade. Save files and matching compiled game modules are retained. No disc or game assets are distributed.

**Experimental:** The routing fix is tested with synthetic guest roster and controller fixtures. Natural board-to-DK/duel transitions, QR phone transport and exact intro timing still require an actual board session. Automatic intro shortening is deliberately deferred until a real capture identifies the animation safely.
