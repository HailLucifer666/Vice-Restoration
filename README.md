<div align="center">
  <img src="docs/media/vice-restoration-header.png" alt="Vice Restoration — VICE RESTORATION / CLASSIC SANDBOX / LEONIDA over a neon sunset grid" width="100%">

  <h1>Vice Restoration</h1>

  <p><b>Classic GTA sandbox rules for GTA VI.</b><br>
  An <b>F4 addon mod</b> for GTA VI (Xbox Series build 1.0.2.1) on PC via <b>Larp</b> or <b>Vodka</b>:
  instant car theft, classic wanted + Pay 'n' Spray, garages you own, a 12-model car shop with
  mechanic delivery and insurance, Blackjack, stocks and a Mod Wallet — on its own page in
  your <b>F4</b> menu host, dressed in the <b>Vice Neon</b> theme.</p>

  <p>
    <a href="https://discord.gg/ptHPBCvy"><img src="docs/media/badges/discord.svg" alt="discord: join the crew" height="28"></a>
    <img src="docs/media/badges/vi-release.svg" alt="release: v1.0.0" height="28">
    <img src="docs/media/badges/vi-game.svg" alt="game: GTA VI 1.0.2.1" height="28">
    <img src="docs/media/badges/vi-host.svg" alt="tested on: Larp + Vodka" height="28">
    <img src="docs/media/badges/vi-tests.svg" alt="addon tests: 217/217" height="28">
    <img src="docs/media/badges/vi-probes.svg" alt="probes: 105/105 caught" height="28">
    <img src="docs/media/badges/license.svg" alt="license: GPL-3.0" height="28">
  </p>
</div>

<p align="center"><sub>Unofficial fan project (GPL-3.0). Not affiliated with, endorsed by or sponsored by Rockstar Games or Take-Two Interactive. Story Mode / offline only · No game files · No ripped assets.</sub></p>

---

## What it is

**Vice Restoration** (`GTAVI-Restoration.asi`) is a native **C++ F4-menu addon** for GTA VI. It runs inside
your menu host as **F4 → Addons → Vice Restoration** and brings the classic GTA sandbox back to
GTA VI story mode:

- **Instant Car Theft** — unlock a parked car, silence its alarm, calm the driver. Never deletes a
  vehicle and never touches your own car.
- **Classic Wanted + Pay 'n' Spray** — stars decay after **20 seconds out of police sight**, or a
  **$500 Pay 'n' Spray bribe** clears your stars and Criminal Profile Heat on the spot.
- **Garages, car shop, delivery & insurance** — buy properties, buy from a 12-model catalogue, call
  your car to you, store it, save the one you're sitting in, and claim a destroyed car back.
- **Blackjack & stocks** — a rules-complete 21 table and a three-ticker market, both paid from the
  addon's own **Mod Wallet**.
- **Vice Neon theme** — our own menu header, wordmark, background, selection bar and palette under
  `<host>\themes\vice_neon\`.

The behaviour is written once in pure C++ and tested headlessly (no game, no menu host, no ViceHook);
only the thin adapter in `src/game/` talks to the game's natives through ViceHook.

---

## What's on the Vice Restoration page

**41 rows across 9 sections and 2 lists** — About, Switches, Actions, World, Garages, Blackjack,
Stocks, Mod Wallet and Diagnostics.

### Switches — saved across restarts

| Toggle | What it does |
| --- | --- |
| **Restoration Enabled** | Master gate. Off stops every effect immediately. |
| **Instant Car Theft** | Unlock a parked car, silence its alarm, calm the driver. Never deletes anything. |
| **Classic Wanted + Pay 'n' Spray** | Stars decay after 20 s out of police sight; a $500 bribe clears them. |
| **Pocket Arsenal + Safe-Zone** | Badged **N/A** on 1.0.2.1 — the build has no bulk weapon-grant or equip-all native; the row says why instead of refusing silently. |

### Actions & World

- **Pay 'n' Spray Bribe ($500)** — clears your stars and Criminal Profile Heat.
- **Grant Pocket Arsenal** — badged **N/A** on 1.0.2.1, reports the missing-native reason.
- **Set Morning (07:00)** / **Set Sunset (19:00)** — jump the in-game clock.

### Garages, car shop & personal vehicles

| Property (from `data/leonida/locations.csv`) | Slots | Price |
| --- | --: | --: |
| Banner Parking Garage | 6 | $30,000 |
| Paradise Garage | 4 | $34,900 |
| Vercetti Estate | 4 | $150,000 |

**Buy Vehicle** sells twelve models from `data/leonida/catalogue.csv`:

| Class | Models (price) |
| --- | --- |
| Classic | Futo ($9,000) · Blista Compact ($18,000) · Dominator ($45,000) · Dominator Classic ($55,000) · Comet Retro ($120,000) |
| Sports | Penumbra ($28,000) · Sultan ($35,000) · Elegy ($90,000) · Comet ($95,000) · Banshee ($105,000) |
| Motorcycle | Double-T ($12,000) · Sanchez ($15,000) |

An unknown model is refused before anything spawns. The rest of the section:

- **Garage Status** — garages owned, cars stored, whether one is out, the claim fee.
- **Call Personal Vehicle** — the mechanic delivers the first car stored in one of your garages,
  placed on a road node facing the road.
- **Store Personal Vehicle** — park the car you bought at a garage you own.
- **Save Current Vehicle** — save the car you are sitting in into a free garage slot.
- **Pay Insurance Claim** — restore a destroyed car for **10% of its price** (minimum $500).

### Blackjack, Stocks & Mod Wallet

- **Blackjack** — Deal **$100** or **$500**, Hit, Stand, Double Down. Rules-complete: soft aces,
  3:2 naturals, push and bust; stakes come from the Mod Wallet.
- **Stocks** — three tickers (**LCN1** Liberty City National $120, **LCN2** Leonida Holdings $75,
  **BETA** Beta Pharmaceuticals $240). Buy or sell **10 shares**, advance the market tick; prices
  are deterministic.
- **Mod Wallet** — the addon's own persisted balance, separate from story cash. Add $100,000 or
  $1,000,000, and every purchase, bribe, bet and share order is charged to it. Wallet, garage and stock
  ledgers (`wallet.dat`, `garage.dat`, `stocks.dat`) are written to the addon's data
  folder and survive a restart.
- **Diagnostics → Self-test** — reports which game seams are wired and why an effect would refuse
  right now.

---

## What you need

| Requirement | Version |
| --- | --- |
| Game | **GTA VI** Xbox Series build **1.0.2.1** (`game_scarlett_master.exe`) on PC |
| Host layer | **Vodka** (tested 0.7.5) or **Larp / LarpCity** (tested 1.3.0) |
| Hook | **ViceHook** 0.3.2 (shipped with the menu host zip) |
| Menu host | **F4 menu host** (tested 0.10.2-alpha; newer builds compatible) |

## Install

### Player install (release zip)

1. Download **`ViceRestoration-v1.0.0.zip`** from the
   [releases page](https://github.com/HailLucifer666/Vice-Restoration/releases) and extract it.
2. Close the game and your host layer.
3. Drag your `mods` folder (the one holding your menu host's `.asi` and `ViceHook.dll`) onto
   **`Install.cmd`**, or run:
   ```powershell
   powershell -ExecutionPolicy Bypass -File install.ps1 -Mods "<...>\mods"
   ```
   Add `-SkipTheme` to install the addon without the Vice Neon theme. The installer validates
   the host layout, copies the ASI, both CSVs and the theme, and hash-verifies every copy.
4. Start the game, load in, press **F4** → **Addons → Vice Restoration**.
   (**Insert** hot-reloads the plugins.)

The theme is installed by default: it writes `theme_file = vice_neon.ini` and
`holiday_2026=1` into the host's `settings.ini` (backup `settings.ini.bak`). If the header
still looks stock, pick it once under **Menu Settings → Accent Color → Vice Neon**
(**Reload Themes** if unlisted).

### Build from source and developer install

```bat
cd gtavi-addon
cmake\build.bat                :: build\dist\GTAVI-Restoration.asi
cmake\test.bat                 :: headless suite (exits 0 only on green)
sh cmake\mutation-probe.sh     :: break each guard, prove the suite catches it
cmake\deploy.bat --self-test   :: staging / rollback checks
powershell -NoProfile -ExecutionPolicy Bypass -File install.ps1 -SelfTest   :: installer self-test
cmake\package.bat              :: build\release\ViceRestoration-v1.0.0.zip + SHA-256
cmake\deploy.bat --install "<...>\mods" --yes
```

`cmake\deploy.bat --install` copies the ASI and both CSVs into `mods\` and
`mods\<host>\addons\com.classicgta.gtavi-restoration\` and verifies the hashes; the theme
script is `gtavi-addon\branding\install-branding.ps1`. The full deploy guide — staging,
hash checks, rollback, theme install — is
[`gtavi-addon/docs/DEPLOY.md`](gtavi-addon/docs/DEPLOY.md).

`cmake\toolchain-env.bat` sets up the MSVC + CMake + Ninja environment and the minimal Windows SDK
this project builds against; edit its `MSVC_ROOT`/`SDK_ROOT` if your paths differ.

---

## Verified

| Check | Result |
| --- | --- |
| Headless test suite | **217/217 tests (2,632 checks)** — behaviour, persistence, page layout, branding contract, brand rule, audit regressions |
| Mutation probes | **105/105 caught** — each guard broken on purpose, watched red, restored green |
| Deploy self-test | **PASS** — staging, tamper detection, wrong-root refusal, backup/rollback |
| Installer self-test | **PASS** — copy + hashes, missing-host-file refusal, locked refusal, theme settings write, `-SkipTheme` |
| Addon CI | green on `windows-latest`: `cmake\test.bat`, `cmake\build.bat`, `cmake\deploy.bat --self-test`, `powershell -NoProfile -ExecutionPolicy Bypass -File install.ps1 -SelfTest` |
| ASI contract | exports exactly the three addon entry points (`info`/`init`/`shutdown`); depends only on `ViceHook.dll` + `KERNEL32.dll` |
| Live session (Vodka 0.7.5, 2026-12-16) | on the pre-v1.0.0 build (`3c18c708…`): addon loaded and initialised cleanly in-world, `theme: Vice Neon (vice_neon.ini) applied`, **0 error lines** across a 3 h 36 min session; the v1.0.0 build's live run is still pending |

The scripted two-launch in-game acceptance trace (the six buy/call/store steps) is the next planned
check; its steps live in [`docs/DEPLOY.md`](gtavi-addon/docs/DEPLOY.md) and its state in
[`gtavi-addon/one-shot-work/PROGRESS.md`](gtavi-addon/one-shot-work/PROGRESS.md).

## Known limits on build 1.0.2.1

Some natives this game build does not expose. The menu badges the affected rows **N/A** and reports
the reason instead of failing silently.

| Missing native | Effect |
| --- | --- |
| `SET_PLAYER_WANTED_LEVEL` | stars can be cleared, never raised by the addon |
| `SET_CAN_PED_EQUIP_ALL_WEAPONS` | the equip-all invariant cannot be written |
| bulk give-weapon-by-hash | Pocket Arsenal cannot grant (badged N/A) |
| `IS_CUTSCENE_ACTIVE`, `IS_PAUSE_MENU_ACTIVE` | those gates cannot run |
| `NETWORK_IS_SESSION_STARTED` | Online is treated as offline (documented assumption) |
| ViceHook `spawnVehicle` lookup | a delivery may be refused on some 1.0.2.1 builds; the log names the cause and the player is told |

The addon logs the gap count at startup: `10/11 native gaps` today (`SET_MAX_WANTED_LEVEL` exists).

---

## Repo layout

```
gtavi-addon/           the GTA VI F4-menu addon (C++)
  src/features/        pure behaviour — no menu host, no ViceHook
  src/ (adapter)       addon ABI adapter + the Vice Restoration page layout
  src/game/            the only place ViceHook is included
  src/data/            model keys, locations and catalogue parsers
  tests/               headless suite + fake host/ViceHook
  branding/            Vice Neon theme pack + install/make scripts
  data/leonida/        locations.csv (3 properties) · catalogue.csv (12 models)
  docs/                DEPLOY.md · GTAVI_PORT_CONTRACT.md
  one-shot-work/       gate records (GATE.md, PROGRESS.md, contract.json)
src/  tests/  docs/    Classic GTA Overhaul — the GTA V Legacy C# sandbox (below)
production/release/    dated release-readiness reports
```

## Also in this repo — Classic GTA Overhaul (GTA V Legacy, C#)

The original sandbox mod for **GTA V Legacy** (`1.0.3889.0` verified) still lives here in `src/`,
`tests/` and `docs/`: the **F7 in-game hub** with Instant Car Theft, Classic Wanted & Bribes, Arcade
Freedom, Classic Sandbox Cheats, Gang Territory / Turf Wars, Taxi Shift, 911 Dispatch, Pocket
Arsenal + Safe Zones, LCN Stock Market, Casino Blackjack, Guard Dogs, and Money / Properties /
Kraken. It builds and passes **136/136 tests** (17/17 probes) on .NET Framework 4.8:

```powershell
.\build.ps1     # restores pinned packages, builds 5 projects, runs 136/136 tests
.\probe.ps1     # 17 sabotage probes: break a guard, watch the test go red, restore
```

Feature matrix: [`docs/FEATURES.md`](docs/FEATURES.md) · install & developer guide:
[`docs/BUILDING.md`](docs/BUILDING.md) · FAQ: [`docs/FAQ.md`](docs/FAQ.md).

Vice Restoration is the native C++ rewrite of the same ideas against GTA VI's own native API; the
C# suite remains the behaviour contract. See
[`gtavi-addon/docs/GTAVI_PORT_CONTRACT.md`](gtavi-addon/docs/GTAVI_PORT_CONTRACT.md).

## Data, credits & licence

- **Property data**: GTA VI Landmarks Data, gtadb.org contributors (map.gtadb.org), CC BY 4.0, via
  the host menu's locations data (`locations.txt`) — filtered to three rows; stable ledger ids,
  radii, slot counts and prices are this mod's own (illustrative). Source snapshot is recorded in
  `gtavi-addon/data/leonida/locations.csv`.
- **Vehicle model keys**: the host menu's `vehicles.txt` and the game's model hashes; catalogue
  prices are illustrative.
- **Host addon interface header** by NaVAWU (MIT) — see `gtavi-addon/include/`.
- **ViceHook SDK** — see `gtavi-addon/third_party/vicehook/LICENSE`.
- This project: **GPL-3.0** (`LICENSE`). Not affiliated with Rockstar Games or Take-Two Interactive.

<div align="center">
  <b>Free &amp; Open Source Forever (<a href="LICENSE">GPL-3.0</a>) · Story Mode Only · Built by the Community</b><br>
  <sub>⭐ Star the repo · 💬 <a href="https://discord.gg/ptHPBCvy">Join the Discord</a> · 🐞 Open an issue</sub>
</div>
