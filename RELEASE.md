## 8PM Mario Party 7 — 0.1.0-alpha.3: Party Lobby and Smart Input

- Four color-coded teams, eight seats, live input activity and individual ready confirmation.
- Claim, swap, auto-assign and shuffle; start gate requires eight ready players.
- Region-aware runtime overlay observation: automatic split routing for native eight-player minigames, full-pad control for ordinary minigames, shared main-stick navigation in recognized menu overlays.
- Manual Back/Select handoff, F9 split override, Shift+F9 auto and explicit replacement of disconnected phones without moving the other players.
- Original 8PM-themed QR Controller HTML layout is bundled in `controllers/`.
- Retains 4K/120 Hz display output, HD texture pack support, portable setup and Playnite launch option.
- Synthetic DDS test now accounts for Null backend capability reporting; GPU support is not forced in the runtime.

**Experimental:** Local host-only tests and Windows CI do not establish real-disc gameplay, every overlay transition, support for the actual HD pack, real 4K120 output, or real-phone compatibility. Shared buttons remain shared per pair in native eight-player mode. Ordinary four-player minigames have not been converted to eight players.

Extract the complete Windows x64 archive; run **8PM-Mario-Party-7.exe** and supply your own supported disc. Install the QR layout using the README instructions. No game files or third-party textures are included.
