# FusPvP fork of SkyMP

This repository is the modified version of [SkyMP](https://github.com/skyrim-multiplayer/skymp)
used by **FusPvP** (https://fuspvp.org), a free, non-commercial Skyrim PvP community server.

It is published to comply with the licenses of SkyMP:

| Component | License | Why the source is published |
|---|---|---|
| `skymp5-server` | GNU AGPL v3 | Players interact with the modified server over the network (AGPL section 13). |
| `skyrim-platform`, `skymp5-client`, `skymp5-front`, `skymp5-scripts`, `savefile` | GNU GPL v3 | Binaries built from them are distributed to players by the FusPvP launcher. |
| `libespm`, `papyrus-vm`, `skymp5-functions-lib`, `viet` | MIT | Unchanged. |

Each component keeps its original `LICENSE` file. Third-party licenses are listed in
[THIRD_PARTY_LICENSES](THIRD_PARTY_LICENSES).

## Branch

`fuspvp/main` contains the upstream history followed by the FusPvP commits. The source
corresponding to the binaries distributed by FusPvP is always the latest commit of this branch.

To see every change made by FusPvP:

```
git log --oneline <upstream base>..fuspvp/main
git diff <upstream base>..fuspvp/main
```

where `<upstream base>` is the last upstream SkyMP commit (the parent of the first commit
whose message starts with "FusPvP" or "FusRP"; the project was called FusRP until 2026-11-26).

## Summary of the modifications (2026-11)

- **Server** (`skymp5-server`): protected players neither take nor deal damage, admin god
  mode, arrows blocked by a shield deal no damage, player-to-NPC damage multiplier, PvE
  ("clear zone") NPC rules (listed references only, stay dead, no auto-respawn), equipment
  sync fix, character selection / reset hooks, crash fix on host attempt for never-moved
  forms, a network load-test bot (`cpp/loadbot`).
- **Skyrim Platform** (`skyrim-platform`): menus no longer pause the game (multiplayer
  anti-freeze, as in Skyrim Souls RE) with the matching favorites hotkeys and local map
  fixes, skills menu and vanilla tutorials disabled, native functions for favorites and map
  markers, keyboard / browser focus fixes, microphone and secure origin for the FusPvP UI,
  VS 2026 build fix.
- **Client** (`skymp5-client`): FusPvP services (blocked menus, no Havok physics on world
  objects, character selection before spawning, nicknames with voice indicator, closing the
  game after a lost connection), saved play session login, development-mode login refusal,
  NPC hosting fixes.

Changed files carry the date and nature of the change in the commit history, which is part
of this repository.

## Not part of this repository

The FusPvP game mode, launcher, account server, website and game data (`FusPvP.esp`) are
separate works that use SkyMP through its public interfaces; they are not published here.

## Contact

contact@fuspvp.org
