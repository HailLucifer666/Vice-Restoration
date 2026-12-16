# Vice Restoration (GTA VI F4-menu addon)

An F4 menu addon for GTA VI (Xbox Series build 1.0.2.1) running under Larp or Vodka.
It is a C++ rewrite of the gameplay systems in the GTA V overhaul in this repo —
car theft, wanted/heat, pocket arsenal, garages, personal vehicle, insurance, the
car shop, properties, taxi, dispatch, stocks — rebuilt against the GTA VI native
API, not ported line by line.

The GTA V behavioural suite (136 registered tests at this commit,
`../tests/ClassicGTA.Tests`) is the contract: every C++ behaviour is expected
to mirror a C# test. See [`docs/GTAVI_PORT_CONTRACT.md`](docs/GTAVI_PORT_CONTRACT.md).

## Status

All the pure-logic work in the plan is written and tested. Two features are
blocked on natives this game build does not have; both refuse with a stated
reason rather than half-working, and both are recorded in the contract.

| What | State |
|---|---|
| Addon version | 1.0.0 |
| Builds to `GTAVI-Restoration.asi` | yes |
| Headless test suite | 217 tests, 2632 checks |
| Mutation probes proving the suite can fail | 105 scripted probes, all caught; the remaining one-off probes are listed in the test comments |
| Menu page | Vice Restoration — 41 rows across 9 sections, 2 lists |
| Menu theme | Vice Neon pack in [`branding/`](branding/README.md): own banner, logo, background and palette; host marks turned off |
| Car Theft | wired to real natives |
| Wanted + Pay 'n' Spray | wired; decay clears only (no setter exists) |
| Garages + insurance ledger | logic, persistence and reconciliation complete |
| Personal-vehicle delivery | wired: model keys, road-node position and the node's heading; the spawn itself awaits its first live run |
| Blackjack | complete rules, 3:2 naturals, push and bust |
| Stocks | buy/sell/tick, deterministic prices, persisted portfolio (`stocks.dat`) |
| Arsenal bulk grant / equip-allow | **blocked: natives absent on 1.0.2.1** |
| Game seams wired | 6 of 8 |

### What is blocked, and why

| Need | Reality on build 1.0.2.1 | Effect |
|---|---|---|
| `SET_PLAYER_WANTED_LEVEL` | absent; only `CLEAR_*` exists | stars can be cleared, never raised |
| `SET_CAN_PED_EQUIP_ALL_WEAPONS` | absent | the equip-all invariant cannot be written as a native |
| bulk give-weapon-by-hash | absent | Pocket Arsenal cannot grant |
| `IS_CUTSCENE_ACTIVE`, `IS_PAUSE_MENU_ACTIVE` | absent | those gates cannot run |
| `NETWORK_IS_SESSION_STARTED` | absent | Online treated as offline (documented assumption) |
| ViceHook `spawnVehicle` script-program lookup | The menu host documents it failing on some 1.0.2.1 builds and ships its own replacement | a delivery may be refused; the log names the cause and the player is told the engine refused it |

Every primitive the addon expects is enumerated in `game::NativeGaps` and
logged at startup as `N/11 native gaps` (10/11 today: `SET_MAX_WANTED_LEVEL`
exists). The count is not in the self-test row; `tests/test_main.cpp` pins it
against the bundled header. Nothing fails silently.

## Layout

```
gtavi-addon/
├── src/
│   ├── addon.cpp            the three addon exports (thin shell)
│   ├── addon_core.cpp       lifecycle: init, re-init, teardown
│   ├── data/                model keys: MurmurHash3 + vehicles.txt parser
│   ├── features/            pure behaviour — no menu host, no ViceHook
│   ├── <host>/              adapter over the host addon API table + the page layout
│   ├── game/                the only place ViceHook is included
│   └── ports/services.h     the eight game seams the behaviour talks to
├── tests/                   fake host API table + the behavioural suite
├── include/                 pinned host addon interface header (MIT)
├── third_party/vicehook/    pinned ViceHook SDK (headers + .def)
└── cmake/                   toolchain, build, test, mutation probes
```

The rule that makes testing possible: `src/features` and the host-adapter layer
(`src/<host>`) may not include ViceHook. Only `src/game` does. The tests link
`restoration_core`, which contains none of it.

## Build

```bat
cd gtavi-addon
cmake\build.bat          :: builds build\dist\GTAVI-Restoration.asi
cmake\test.bat           :: builds and runs the test suite, exits 0 only on green
sh cmake\mutation-probe.sh   :: breaks each guard and checks the suite catches it
cmake\build.bat clean    :: wipe build\ first
```

### Read this before you wonder why the build fails

**This PC has no Windows SDK.** `C:\Program Files (x86)\Windows Kits\10` has no
`Include` or `Lib`, so a normal "x64 Native Tools" prompt cannot compile even
`stddef.h`. A previous session solved it for Rust builds by extracting a minimal
SDK to `E:\xcl-toolchain\sdk\c` and documenting it in `E:\xcl-toolchain\env.sh`.
`cmake\toolchain-env.bat` reuses exactly that SDK and points `INCLUDE`, `LIB`,
`PATH`, `CMAKE_RC_COMPILER` and `CMAKE_MT` at it.

Two consequences worth knowing:

1. Never invoke CMake directly. Run `cmake\build.bat` or `cmake\test.bat`; they
   set the environment first. A bare `cmake -S . -B build` will fail at the
   compiler probe.
2. CMake's MSVC link wrapper runs `rc.exe` and `mt.exe`, which are not where it
   looks for them. That is why the two paths are passed explicitly, and why they
   are passed with forward slashes — a Windows path written into a CMake file
   unescaped turns `\xcl-toolchain` into an invalid `\x` escape.

## Deploy

See [`docs/DEPLOY.md`](docs/DEPLOY.md). Short version: run
`cmake\deploy.bat`, then `cmake\deploy.bat --install "<...>\Larp\mods" --yes`
(the `mods` folder holding the menu host's `.asi` and `ViceHook.dll`, not the Larp root). It copies the ASI
**and** `locations.csv`/`catalogue.csv` and verifies their hashes; the ASI
alone leaves the garage and shop disabled. Install the theme with
`branding\install-branding.ps1` (game closed). Then press **Insert** in game.

## Licences

`third_party/vicehook` is the ViceHook SDK, redistributed under its own licence —
see `LICENSE` and `NOTICE.md` there. The addon interface header in `include/` is
the host's addon ABI, MIT, by NaVAWU. This project's own code follows the parent repo's
GPL-3.0.
