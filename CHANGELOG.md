# Changelog

All notable changes to Vice Restoration are recorded here.
The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/).

## [1.0.0] - 2026-12-16

First public release of Vice Restoration, the native C++ sandbox addon for
GTA VI 1.0.2.1.

### Added

- **Instant Car Theft** — unlocks a parked car, silences its alarm and calms
  the driver; never deletes a vehicle and never targets your own car.
- **Classic Wanted + Pay 'n' Spray** — stars decay after 20 seconds out of
  police sight, or a $500 bribe clears stars and Criminal Profile Heat.
- **Garages, personal vehicle, mechanic and insurance** — three properties from
  `data/leonida/locations.csv`, a persisted garage ledger with `.bak` recovery
  and rollback, a 12-model catalogue from `data/leonida/catalogue.csv`,
  road-aligned delivery, store/save proximity rules, and a 10% insurance claim
  fee (minimum $500).
- **Blackjack** — a rules-complete 21 table with 3:2 naturals, push and bust,
  charged to the addon's Mod Wallet.
- **Stocks** — three deterministic tickers (`LCN1`, `LCN2`, `BETA`), buy/sell
  in tens, advance-tick, and a persisted portfolio in `stocks.dat` with `.bak`
  recovery and write-failure rollback.
- **Mod Wallet** — a separate persisted balance with rollback on failed writes
  and a corrupt-file refusal.
- **Vice Neon theme** — six generated PNGs plus `vice_neon.ini`; hides host
  marks and preselects the theme via `theme_file` and `holiday_2026=1`.
- **Player installer and release zip** — `Install.cmd` / `install.ps1` (drag
  your `mods` folder onto it, validates the host files, hash-verifies every
  copy, installs the theme with a `-SkipTheme` opt-out, and has `-SelfTest`)
  and a release zip assembled by `cmake\package.bat`.
- **Addon CI** — `.github/workflows/addon.yml` runs the addon test suite,
  build, deploy self-test and installer self-test on Windows runners.
- **41-row menu page** across 9 sections and 2 lists: About, Switches,
  Actions, World, Garages, Blackjack, Stocks, Mod Wallet, Diagnostics.
- **Persistence and safety hardening** — strict parsers, bounded buffers,
  atomic writes with `.bak` fallback, purchase-intent refund reconciliation,
  and fail-closed Online gating.
- **Brand-neutral docs and copy** — the host is described generically ("your
  F4 menu host", `<host>`); `Docs_HaveNoHostBrand` guards the user-facing docs
  and menu strings.

### Fixed

- **Red-team hardening set** (2026-12-15): bounded blackjack hand storage and
  dealer-natural order; generation/token-guarded delivery pipeline; a
  mutex-protected handle table reset at teardown; saturating lifetime totals
  and validated saves; `CreditResult` propagation so failed payouts never
  report success; refund cleanup writes terminal `STATE=REFUNDED`; claim-refund
  failure blocks buying; model-catalog reload clears prior entries; host
  rejects builds other than the pinned 1.0.2.1; `nativeExists` and null-result
  guards; deploy script backup/rollback hash verification.
- **Vice Neon branding fixes** (2026-12-16): the wordmark lives in the logo
  slot at the header's aspect; `holiday_2026=1` is written by the installer so
  a fresh install is not replaced by the host's holiday accent.
- **Weapon equip ban** — stop banning all weapon equipping after interior
  visits (equip-allow writes are never false).
- **Post-release audit fixes** (2026-12-16, replaced build): stock
  cost/proceeds/portfolio math uses 64-bit arithmetic with ceiling and
  share-cap guards; a `stock_trade.dat` intent journal reconciles interrupted
  trades on load; the wallet gains `ReverseCredit` and saturation-aware
  refund/reversal counter restoration; stored `RNG=0` is rejected as corrupt;
  Sell reports a wallet refusal accurately; README/contract control-byte
  corruption removed and guarded by `Docs_HaveNoControlCharacters`; the exact
  `kerosene_addon_init` log line and `GTAVI_KEROSENE_LOCATIONS` variable are
  documented and allowlisted in the brand guard; the installer backs up and
  restores a partial payload and `-SkipTheme` no longer requires a `themes`
  folder; addon CI watches `docs/**`; `toolchain-env.bat` names missing
  standard-environment tools clearly.

### Known limits on build 1.0.2.1

- `SET_PLAYER_WANTED_LEVEL`, `SET_CAN_PED_EQUIP_ALL_WEAPONS`, bulk
  give-weapon-by-hash, `IS_CUTSCENE_ACTIVE`, `IS_PAUSE_MENU_ACTIVE` and
  `NETWORK_IS_SESSION_STARTED` are absent; affected rows are badged N/A and
  state the reason. Pocket Arsenal cannot grant on this build.
- ViceHook's `spawnVehicle` script-program lookup may refuse delivery on some
  builds; the log names the cause and the player is told.
- The legacy GTA V C# sandbox in this repository remains at 136/136 tests.

### Previous known-good state

- `good-2026-12-16` (`021a07d`): 198/198 tests, 2,477 checks, 89/89 mutation
  probes caught, ASI verified in a 3 h 36 min Vodka 0.7.5 live session with
  zero error lines. The live two-launch acceptance (`observed:1`–`observed:6`)
  remains deferred until the operator plays.

[1.0.0]: https://github.com/HailLucifer666/Vice-Restoration/releases/tag/v1.0.0
