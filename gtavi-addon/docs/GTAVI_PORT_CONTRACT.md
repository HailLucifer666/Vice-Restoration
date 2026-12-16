# GTA VI Restoration — port contract

Phase 0 deliverable. This freezes the decisions that must not drift while the
gameplay is rewritten: what we build against, what we port, what we refuse to
port, and which C# test each C++ behaviour must answer to.

Every number in this document was read off this machine, not copied from a plan.
Where a plan assumption turned out to be wrong, it says so.

---

## 1. Runtime decision

**An F4 menu host addon, a single `.asi` loaded by ViceHook inside the game process.**

| Piece | Pinned | Verified how |
|---|---|---|
| Menu host | `0.10.2-alpha` | Downloaded from the GitHub release; SHA-256 `09f676c91e06bfd9a51e638588f7f458307cdb94a07adc0d8b2ce0551d1b7c2b` matched the publisher's `SHA256SUMS.txt` |
| Addon ABI | `1.1` (major 1, minor 1) | the host addon interface header in `include/`, pinned in-repo |
| ViceHook | **0.3.2** — the `larp-support` build | `third_party/vicehook/ViceHook.def` header; the menu host's README states it "reports 0.3.2" |
| Game build | Xbox Series `1.0.2.1`, PE timestamp `1794606036` | `natives.h` header and ViceHook `getGameVersion()` |
| Host | LarpCity `v1.3.0` | `Larp\BUILD.txt`, commit `f2d29fe` |

> ⚠️ **Correction to the plan.** The plan says "pin ViceHook v0.6.0". No such
> version exists on this machine or in the menu host release: the SDK ships
> upstream **0.3.2** plus `getPadState` from the `larp-support` branch. This
> matters because `ViceHook.def` is what generates our import library — pinning a
> version that does not exist would have meant a link failure or, worse, a
> silently hand-written `.def` that drifts from the real exports.

### Why an addon and not a standalone plugin

We get pages, rows, input handling, controller support, themes, locales, saved
values and the event stream from the menu host for free. A standalone `.asi` would
have to reimplement all of it and would fight the menu host for the same keys.

### What this costs us

An addon's `.asi` links against `ViceHook.dll`, so it cannot load unless
ViceHook does. That is not a real risk — the menu host itself requires ViceHook — but
it does mean the deployed folder always has three files that must move together.

### The addon API does not touch the game

This is the single most important structural fact, and it is easy to get wrong.
The host addon interface header gives us **menu and data surfaces only** — `add_action`,
`add_toggle`, `add_int`, `add_list`, `add_info`, `add_text_input`, events, and a
tick. It has no weapon, vehicle, wanted-level or economy calls at all.

Every gameplay effect therefore goes through the **ViceHook SDK**
(`third_party/vicehook/inc/natives.h`, 13,831 generated wrappers) called from our
tick or from `post_job` work. That split is the whole architecture:

```
Host addon API      →  pages, rows, input, events, saved values   (UI)
ViceHook natives    →  everything that changes the game            (world)
```

Two consequences that shape the code:

- A row callback must return immediately. Anything that has to `WAIT` for the
  game (model loading, spawning) goes through `post_job`.
- Natives must only be called from a script fiber. Both the addon tick and jobs
  run on ViceHook fibers, so both are legal; nothing else is.

---

## 2. Feature matrix

### Port now

| Feature | C# source of truth | Direct C# tests |
|---|---|---|
| Instant Car Theft | `Arcade/ClassicCarTheftController.cs` | 117–119, +136 |
| Classic Wanted + Pay 'n' Spray | `Arcade/ClassicWantedController.cs` | 120–124, +136, +170 |
| Pocket Arsenal + Safe-Zone | `Module1/WeaponAndZoneController.cs` | 01–12, 91, 97, 104, 105, 137, 138, +136 |
| Garages, personal vehicle, mechanic, insurance | `Economy/PersonalVehicleGarageEngine.cs` | 139–156, 164–169, +170 |
| Legendary Motorsport + GPS waypoints | `Economy/PersonalVehicleGarageEngine.cs` §F | 157–163 |
| Sandbox Cheats | `Arcade/ClassicCheatEngine.cs` | 128–131, +136 |

### Needs GTA VI data we do not have yet

Properties and businesses, turf wars with real district geometry, taxi, 911
dispatch, stocks, blackjack. These are **not** blocked by the runtime — they are
blocked by content: Leonida district polygons, business coordinates, and a stock
market model have no counterpart in the firmware we can read.

Rule: any row that needs missing data ships **disabled with a one-line reason**
(the host's N/A badge plus the reason in its description). A fake
implementation behind a live-looking row is a defect, not a placeholder.

### Do not port

Boats, planes, helicopters, tennis, darts, bowling, cinema, rides, skateboarding,
prone, dual-wield, street companions, poker, mission replay. All need animation
or asset pipelines that do not exist in this stack.

---

## 3. The game seam

`src/ports/services.h` defines eight interfaces. They mirror the C# seams so the
behaviour can be tested exactly as it was in C#.

| Port | Mirrors | Methods |
|---|---|---|
| `IPlayerService` | `IGameContext` | `Snapshot()`, `SetWantedLevel`, `WantedLevel` |
| `IVehicleService` | `IPersonalVehicleAdapter` + `ICarTheftAdapter` | `NearestVehicle`, `PlayerVehicle`, `UnlockVehicle`, `DisableAlarm`, `Spawn` |
| `IWeaponService` | `IWeaponService` | `GiveAllAtMaxAmmo`, `HeldWeapon`, `GiveWeapon` |
| `IEconomyService` | `IEconomyService` | `Cash`, `TrySpend`, `Credit` |
| `IWorldService` | `IGameContext` (world half) | `IsInterior`, `SetClockHours` |
| `IBlipService` | `IPersonalVehicleAdapter.SetWaypoint` | `SetWaypoint` |
| `IPersistence` | `IPersistenceStore` | `Read`, `Write` |
| `INotify` | `INotificationService` | `Show`, `Log` |

`PlayerSnapshot` deliberately carries the whole C# gate set in one struct —
`exists`, `offline`, `paused`, `in_cutscene`, `in_interior`, position and
`game_hours` — because every C# module gated on the same handful of flags, and
reading them once per tick is cheaper than seven calls.

### Capability gate

`ports::Capabilities` has one bool per interface. `Restoration::Describe()`
renders `ports N/8`, and the self-test row logs the full breakdown.

**A port's flag flips in the same commit that installs the real object.** When a
port cannot be configured — the menu host refuses a data folder, or the build has no
native for the operation — its pointer stays `null` and its flag stays false,
and the feature says "No wallet available" instead of failing silently. This
exists because this repo has shipped a false green before: a `NoOp` adapter
wired in place of the real one made a whole phase look finished while doing
nothing. The guard is now executable: `Wiring_Build` is tested for
`pointer != nullptr` iff `capability == true`, over both the granted and refused
data-folder branches.

---

## 4. Data

`data/leonida/*.json` will hold vehicles, weapons, peds and locations. **No GTA V
model hashes.** GTA VI models are 64-bit keys, not the 32-bit hashes GTA V used,
and the names differ.

**Property data comes from `data/leonida/locations.csv`** (2026-12-14), deployed
beside the addon in `mods\<host>\addons\<id>\`. It is the only source of
purchasable properties: a missing or invalid file registers nothing and the
garage refuses with the file, line and reason in `ViceHook.log`. The old
hardcoded placeholder coordinates are gone.

| Column | Meaning |
| --- | --- |
| `id` | permanent ledger key; saves reference it, never rename a row |
| `source_id` | id in the menu host's `locations.txt`, for the upstream check |
| `name` | menu title |
| `x`, `y` | copied from the upstream row |
| `z_source` | `ground` (upstream z=0 means "find the ground") or a measured height |
| `radius_m` | store-proximity radius; horizontal always, vertical only when measured |
| `slots`, `price` | capacity and price; prices are illustrative |

**Attribution.** The coordinates and names are from *"GTA VI Landmarks Data"*,
gtadb.org contributors ([map.gtadb.org](https://map.gtadb.org)), delivered
through the menu host's `locations.txt`, licensed **CC BY 4.0**. Changes: three rows
selected, stable ledger ids added, radii, slot counts and prices chosen for this
mod. The bundled `tests/data/upstream_locations_pin.txt` records the three
upstream rows, and a test compares the CSV against it (and against the installed
file when `GTAVI_KEROSENE_LOCATIONS` is set).

Snapshot the pin was taken from, verified 2026-12-15: installed
`locations.txt` SHA-256
`e522c91b1dcfad41f8a5bf358ed011f378d6dfc12cf9811d56bb9da9d7138eb0`.

**Vehicle model keys are read from the menu host's own list at init** (Phase C,
2026-12-12). `mods\<host>\vehicles.txt` is found two levels up from the
addon's data folder (`mods\<host>\addons\<id>\`), parsed once, and exposed to
the garage and the game layer as `ports::IModelCatalog`:

- Format: `category|model name` or `category|model name|0xKEY`, with an optional
  fourth `name=...;presets=...` field describing a preset variant. Variants
  repeat a model name with a different key; the parser keeps the first (plain)
  row and drops the rest, because the ledger has nowhere to store a preset.
- A missing third column means the key is computed: the low 64 bits of
  `MurmurHash3_x64_128` (seed 0) of the lower-case name. That is the game's own
  convention, taken from the menu host's `util::modelKey`, whose published player
  vector (`0x6B13B6B43F959856` for `player_story000_00`) is pinned in the tests.
- No file: the catalogue stays empty, `DeliverySupported()` is false, the Call
  Personal Vehicle row is badged NA, and the Buy Vehicle description says the
  file was not found. Nothing silently falls back to a guessed key.

The catalogue is seeded one model per category the ledger has a kind for (Super,
Sports, Motorcycles & Bicycles, Coupes & Sedans), taking the first entry of that
category in the file — reproducible, not a hand-kept list. **Prices are still
placeholders**; pricing the real catalogue is the remaining data task. Without a
table the four historical placeholder names are registered instead, so the
ledger loop stays exercisable.

`weapons.txt`, `peds.txt`, `scenarios.txt` and `locations.txt` are not read yet.
Addon-supplied entries appear under the category `<addon name>: <category>` and
are removed when the addon stops, so they can never shadow the menu host's own.

The C# catalogue for reference (26 vehicles, exact prices) is in
`ClassicGTAHostController.SeedGarageDefaults`, lines 336–380. Those are GTA V
models and **prices transfer, model names do not**.

---

## 5. Test contract: 170 C# tests → C++

> **Correction, 2026-12-15 (release gate).** The suite at this commit registers
> **136** tests, not 170: `tests/ClassicGTA.Tests/Program.cs:43` guards
> `expectedMinTests = 136`, and the count is 124 `yield return Pair(...)` rows
> plus 12 direct tests. The README badge (`136/136`) is accurate; the paragraphs
> and mapping below were written against a planned 170-test target. Treat C#
> IDs above 136 as planned, not present.

Verified on this machine: 12 tests registered in `Program.cs` plus 158
`yield return Pair(...)` across the other files, IDs contiguous `01`–`170`, no
duplicates, no gaps. **170 is the real number.**

> ⚠️ **Pre-existing doc drift in the GTA V repo.** `README.md`,
> `PROGRESS_TRACKER.md` and `docs/media/badges/tests.svg` still say `163/163`,
> and test 116 *pins that string*. The runner's guard is
> `expectedMinTests = 163` — a floor, not the count. This is not something the
> port introduced and not something to "fix" while porting: changing those files
> turns test 116 red.

### Mapping

| C++ test group | Mirrors C# | Count |
|---|---|---|
| `weapons_*` | 01–12, 91, 97, 104, 105, 137, 138 | 19 |
| `wanted_*` | 120–124, 170 | 6 |
| `theft_*` | 117–119 | 3 |
| `gate_*` | 136 (every module Online-safe) | 1 |
| `garage_*` | 139–156, 164–169 | 24 |
| `shop_*` / `waypoint_*` | 157–163 | 7 |
| `cheats_*` | 128–131 | 4 |
| `infra_*` | 13–24, 92–93, 95, 107, 109, 115 | ~18 |
| not ported | taxi, dispatch, stocks, blackjack, turf, pets, companion, assets, decorator, arcade freedom | remainder |

Coverage already in place (Phase 0, 30 tests): identity, start-up, re-enable,
page structure, tick, three events, the master gate, and the fail-closed reasons.

### Quirks that must be reproduced, not "cleaned up"

These look like bugs and are pinned by tests. Normalising them breaks parity.

1. **`SetCanEquipAllWeapons(false)` is never called.** The 2026-11-29 weapon-wheel
   incident came from writing `false` here. Test 137 checks the full
   interior/exterior/vehicle/toggle/protagonist/stop matrix produces zero false
   writes. Test 138 additionally pins that `Stop()` writes `true` even in an
   Online session.
2. **The wanted timer does not re-anchor on loading or not-ready** (only on
   Online, no-wanted, spotted, or clock wrap). A long loading screen is added to
   elapsed hidden time on the next eligible tick. Pause and cutscene, by
   contrast, *do* discard the interval.
3. **Car theft latches on the vehicle the player is trying to enter** without
   checking whether it is locked, so standing beside an unlocked car suppresses
   the nearby-locked-car scan until the target changes.
4. **Two notifications per garage/shop/waypoint click** — the engine shows one
   and the menu handler shows `result.Message`.
5. **Insurance fee is read *after* the destroyed-state flip**, so the message
   names the real fee. `fee = max(500, price / 10)` with integer truncation.
6. **Garage `Stop()` releases entities but deletes blips**, and persists nothing,
   so an on-disk `Out` record normalises to `Stored` on the next load.
7. **Duplicate garage registration does not throw**; duplicate vehicle model and
   landmark do. `RegisterVehicleModel` rejects `|` because the ledger is
   pipe-delimited.
8. **Model-token rule** for saved vehicles: `[A-Za-z0-9_]{1,64}`. Arbitrary
   website models like `ignus` persist; anything with other characters is refused.
9. **`SetNeverWanted` records its flag without requiring player-ready**, and in
   Online returns false *without* assigning the flag, so the checkbox can look
   checked while the engine flag is false.
10. **Online is fail-closed everywhere.** If the session probe throws, it counts
    as Online. Zero gameplay writes, and the car-theft latch is the only state
    that resets.

### Units

Milliseconds for every scheduler, throttle and cooldown; seconds only for
`CooldownSeconds` config; hours for `AdvanceTime`; integer dollars for prices,
fees and wallet; metres (float) for distances.

---

## 6. Menu layout

The C# tree is frozen as a reference, verified from `ClassicGTAHostScript.BuildMenus`:

- **11 root-level submenus**, 17 submenus total, **103 leaf options** (93 actions
  + 10 checkboxes), 120 menu rows, 18 `NativeMenu` objects.
- `docs/FEATURES.md` in the GTA V repo says "8 F7 submenus"; that is stale.
- No test pins the leaf count, so it is a design reference rather than a
  behavioural contract.

The menu host gives us proper widgets, so the C++ menu should be **better shaped** than
the C# one, not a copy: lists for vehicle/bet/stock selection, ints/floats for
quantities, toggles for the booleans, headers per section, and a text input for
anything free-form. The 103 flat actions become far fewer rows with real controls.

### Input safety

Never bind: **F4** (ViceHook's menu), **F5–F10** (Larp's own), **Insert** (ViceHook
plugin reload), **F7** (first-person), **F9** (performance panel). All actions go
through host menu rows; we bind no hotkeys of our own.

---

## 7. Definition of done, per feature

A feature is done when all four hold:

1. A C++ test that answers a named C# test, and that was **seen failing** before
   the implementation landed.
2. A mutation probe showing the test catches a broken guard.
3. The row works in game, from a real save.
4. If it needs data we do not have, it ships disabled with a stated reason.

A green test and a working-looking row are not a live pass. Three launches
loading a save and exercising every page is.

---

## 8. Risks

| Risk | Mitigation |
|---|---|
| Native IDs change with a game build | Pinned to `1.0.2.1` / `1794606036`. `natives.h` is vendored, and the build is asserted in `ReadHostInfo()`. |
| Host addon API / ViceHook churn | Release and ABI pinned in this document. The API-size macro guards every call newer than 1.0, so we still load on older host builds. |
| A needed native is missing | Fallback order: `register_tick` + `post_job`, then an overlay drawn with `drawText`/`drawRect`, then a standalone ViceHook plugin. |
| Full rewrite loses C# behaviour | The 170-test contract plus the quirks list above. Each ported feature cites its C# test ids in the C++ test name. |
| False green from stub wiring | The pointer ⟺ capability invariant test over both data-folder branches, plus a self-test row showing `ports N/8`. |
| Larp's ~10 native fps and compile stalls | Upstream, out of scope. A feature that needs more than a few natives per tick is a design error and gets moved to a job. |

---

## 9. Addendum — the native audit (2026-12-11, Phase 1)

The plan assumed the GTA V gameplay surface could be re-expressed in GTA VI
natives. Reading `third_party/vicehook/inc/natives.h` (build `1.0.2.1`, PE
timestamp `1794606036`) shows the surface is **thinner** than GTA V's. Every
entry below was checked by parsing the vendored header, not remembered.

### Present, and wired

| Purpose | Native | Signature note |
|---|---|---|
| local player ped | `PLAYER::PLAYER_PED_ID()` | returns 16-byte `Entity` |
| player alive/playing | `ENTITY::DOES_ENTITY_EXIST`, `ENTITY::IS_ENTITY_DEAD` | |
| game clock | `MISC::GET_GAME_TIMER()` | int ms |
| loading screen | `DLC::GET_IS_LOADING_SCREEN_ACTIVE()` | |
| screen fade | `CAM::IS_SCREEN_FADED_OUT()` | |
| in vehicle | `PED::IS_PED_IN_ANY_VEHICLE(Entity,BOOL,BOOL,BOOL)` | four args, not one |
| target vehicle | `PED::GET_VEHICLE_PED_IS_ENTERING`, `..._IS_USING(Entity,BOOL)` | |
| lock state / unlock | `VEHICLE::GET_VEHICLE_DOOR_LOCK_STATUS(Entity)`, `SET_VEHICLE_DOORS_LOCKED(Entity,int)` | `1` = unlocked |
| alarm | `VEHICLE::SET_VEHICLE_ALARM(Entity,BOOL)` | |
| driver | `VEHICLE::GET_PED_IN_VEHICLE_SEAT(Entity,int)` | seat `-1` is the driver |
| pacify driver | `TASK::TASK_FLEE_PED(Entity,Entity,int,int)` | |
| wanted | `PLAYER::GET_PLAYER_WANTED_LEVEL(Entity)`, `CLEAR_PLAYER_WANTED_LEVEL(Entity)` | takes the **ped**, not a player index |
| interior | `INTERIOR::GET_INTERIOR_FROM_ENTITY(Entity)` | |
| weapons | `WEAPON::GET_CURRENT_PED_WEAPON`, `HAS_PED_GOT_WEAPON`, `SET_CURRENT_PED_WEAPON` | current-weapon out-param is arg **2**; arg 4 is a plain `BOOL` |

### Absent — and what it costs

| Missing native | Consequence |
|---|---|
| `SET_PLAYER_WANTED_LEVEL` | stars can only be cleared, never set. Phase 1 only ever clears, so Wanted works; anything needing a set level does not. |
| `SET_CAN_PED_EQUIP_ALL_WEAPONS` | the "never forbid equipping" invariant cannot be expressed as a native write. `WriteEquipAllow(true)` counts an *unsupported* write instead of pretending. |
| any bulk give-weapon-by-hash | **Pocket Arsenal cannot grant weapons.** `SupportsBulkGrant()` is false and the row refuses out loud. |
| `IS_CUTSCENE_ACTIVE` | cutscene gating cannot run. Car theft can fire during a cutscene. |
| `IS_PAUSE_MENU_ACTIVE` | pause gating cannot run. |
| `NETWORK_IS_SESSION_STARTED` / `IN_SESSION` | Online cannot be probed. Treated as offline because Larp is story-mode only and the menu host is offline-only, and reported as a gap. |
| `IS_MISSION_ACTIVE` | mission-based blip hiding is unavailable. |
| control hashes for combat controls | `EnableCombatControlsThisFrame` is a no-op. |

### Entity handles

GTA VI `Entity` is a 16-byte opaque reference (`static_assert(sizeof(Entity) == 16)`).
The port seam speaks `int` because the C# controllers did. `vicehook_game.cpp`
bridges with a fixed 8-slot table; a full table returns `0` ("no handle") rather
than a truncated or stale value. Anyone adding features must go through
`ToId`/`FromId`, never cast.

### What this changes in the plan

Phase 1's third feature, Pocket Arsenal, is **blocked on the engine**, not on our
code. The C++ state machine and its tests are complete and passing; the two
operations it exists for have no native. Options, in preference order:

1. Ship Arsenal as a **disabled row with the reason shown**, and keep the interior
   weapon-restore half if `SET_CURRENT_PED_WEAPON` alone turns out to be enough in
   live play.
2. Find the GTA VI equivalents by name pattern in a later native database; the
   header's own confidence tags (`verified-*`, `corroborated`, `inferred-*`,
   `guide`, `unnamed`) suggest unnamed `_0x...` natives may cover them.
3. Drop Arsenal from the port and say so.

This is a **user decision**, not an implementation detail.

---

## 10. Addendum — what shipped, and the second wave of gaps (2026-12-11)

### Feature status

| Feature | Logic | Tests | In-game |
|---|---|---|---|
| Instant Car Theft | complete | 6 | wired to natives |
| Classic Wanted + bribe | complete | 6 | wired; clears only |
| Pocket Arsenal + Safe-Zone | complete | 9 | **blocked** (see below) |
| Garage ledger + insurance | complete | 22 | logic live; delivery wired, first live spawn pending |
| Blackjack | complete | 6 | ready (Mod Wallet wired) |
| Stocks | complete | 4 | ready (Mod Wallet wired) |
| Sandbox Cheats, Taxi, Dispatch, Turf, Properties | not started | — | — |

106 tests, 1655 checks, 42 mutation probes all caught.

### Addendum — 2026-12-15 (gate fixes + Vice Restoration branding)

The counts above are historical records. At that 2026-12-15 commit the tree
ran 198 tests / 2477 checks and 89 probes. The v1.0.0 tree (2026-12-16) runs
**206 tests / 2563 checks** with **99** mutation probes, all caught — see the
v1.0.0 addendum at the end of this file.

### Addendum — 2026-12-15 (red-team hardening pass)

A six-lens read-only audit of the gate-fix tree produced 13 findings (1
critical, 7 high, 5 medium/low) and a BLOCK verdict. All are fixed on
`leonida/9-redteam-fixes`, one commit per slice:

- **Memory and concurrency:** Blackjack card storage is bounded (`Hand::AddCard`
  refuses the 13th card); dealer naturals resolve before total comparison.
  Delivery is split into UI prepare/reservation, worker wait/spawn only, and a
  UI-tick commit guarded by generation and token; stale/cancelled results
  release the spawned entity. The 8-slot handle table is mutex-protected and
  reset on teardown.
- **Money integrity:** SPENT/EARNED saturate at the parser ceiling and `Save`
  validates every field. `Credit` returns `CreditResult`; blackjack holds an
  unsettled win and stock sales keep shares when a credit fails. Refund cleanup
  writes terminal `STATE=REFUNDED`; failed claim refunds block further buying.
- **Lifecycle and vehicles:** ModelCatalog clears on reload/missing file;
  teardown unsubscribes events through the old API table and resets handles.
  Store checks alive-model before position/commit, uses a release-slot-only
  seam for stale paths, and deletes after a committed store. Save Current
  requires `ModelKnown` and rejects duplicate models. `SetMaxWantedLevel` calls
  `PLAYER::SET_MAX_WANTED_LEVEL`.
- **Hardening:** the host rejects any game build other than pinned
  `1.0.2.1`; `vh::invoke` checks `nativeExists` and a null result. All init
  file buffers are heap-allocated; ModelCatalog rejects oversized files, long
  lines and long categories instead of truncating, and garage tokens cap at 47
  bytes. `deploy.bat` backs up before touching the destination, fails closed on
  backup errors, uses environment-passed paths in PowerShell and verifies every
  rollback file hash.

The live two-launch acceptance remains the only unproven step; `observed:1`–
`observed:6` stay empty until the operator runs it.

### The second wave of gaps — closed 2026-12-12

The first audit covered what the three vertical-slice features needed. Building the
garage exposed two more, both about **model identity**, and both are now closed by
reading the menu host's `vehicles.txt` (section 4):

| Was missing | How it is closed |
|---|---|
| a model *name* to 64-bit key table | `data::ModelCatalog` parses the file at init; `SpawnPersonalVehicle` computes or looks up the key and calls ViceHook's `spawnVehicle`, waiting for the model on the menu host's worker fiber (the delivery is posted as a job). `SupportsSpawn()` is true; `GarageLedger::DeliverySupported()` additionally requires the table, so a delivery without data refuses instead of attempting a spawn it cannot build. |
| a model hash to name mapping | `IsVehicleAliveWithModel` reads `GET_ENTITY_MODEL` as a **uint64** (the SDK header's `Hash` is 32-bit and would truncate), compares it to the token's key, and the garage rejects a spawn that returned another model. Save-current maps a key back to the catalogue's name and takes the bike flag from the table's category. |

The one part not verified: whether ViceHook's `spawnVehicle` succeeds on this
build. The menu host documents it failing on some 1.0.2.1 builds because of the TLS
script-program lookup, and ships its own replacement. We call the SDK's path and
log every refusal with its cause; the first live delivery decides.

### Deliberate deviations from C#

Recorded so they are choices, not drift:

1. **Duplicate garage `ContentId` is rejected.** The C# engine allowed it; two
   garages sharing an id would share slots and corrupt the ledger.
2. **`TryCallPersonalVehicle` does not swap an existing out vehicle.** C# auto-stored
   the old one. Simplifying to "already out" removes a delete path; the swap
   returns when spawning works, because it cannot be tested before then.
3. **Garage ownership lives in the ledger** (`GARAGE=` lines) rather than in a
   separate asset engine. The asset engine is Phase 3 work; this keeps slots and
   ownership consistent in one file.
4. **Persistence keeps one `.bak`**, not three rotating backups.
5. **Catalogue: real models, placeholder prices.** One real model per ledger
   category comes from `vehicles.txt`; the prices are still the invented ones and
   the menu says so. Without a table the four older placeholder names are seeded
   so the ledger loop stays exercisable.

### Probe lessons from this pass

Three probes initially missed, and each was a different kind of defect:

- **Two probes targeted a site that was not the discriminator.** The refund string
  appeared twice and `if (!found) return false` was masked by a second
  unknown-garage check further down. A probe must remove the *only* guard that
  makes a test pass — otherwise it proves nothing and reads as a weak test.
- **One guard is unreachable.** The stock price floor cannot fire, because
  `(price * swing) / 100` truncates toward zero. The probe was removed and the
  property ("prices stay >= 1") is tested instead of the guard.

The lesson worth keeping: when a probe misses, decide first whether the *test* is
weak or the *guard* is redundant. Both happened here, and fixing the wrong one
would have hidden the problem.

**2026-12-12, Phase C: a mutation can be a no-op.** Two probes written as
`if (false) X` replaced a statement that never executed, so the decision under
test was untouched and both reported MISSED while the guards were fine. The
working versions disable the decision itself — the `strcmp` that selects a
catalogue entry, the `FindByKey` that maps a key to a name — and each now fails
exactly one named test. The rule is in `cmake/mutation-probe.sh`: if a mutation
does not change behaviour by inspection, it cannot prove anything by execution.


### Addendum — 2026-12-16 (v1.0.0 launch and reliability)

The v1.0.0 tree runs **206 tests / 2563 checks** at launch (and **217 tests / 2632 checks** with the post-launch audit fixes below), and
`cmake\mutation-probe.sh` carries **105** probes, all caught. This release adds:

- the reported addon version is **1.0.0**, pinned by `Info_FillsRequiredFields`;
- the stocks portfolio persists to `stocks.dat` with the wallet durability
  model (atomic write, `.bak` recovery, corrupt-ledger refusal, and rollback
  of buy/sell/tick state including the wallet reversal), loaded by
  `Restoration` after its tickers are seeded;
- user-facing docs, theme metadata, data comments and menu copy are
  host-neutral, guarded by `Docs_HaveNoHostBrand` and the page item check;
- the player installer (`install.ps1` / `Install.cmd`, `-SkipTheme`,
  `-SelfTest`) and `cmake\package.bat`, which builds
  `build\release\ViceRestoration-v1.0.0.zip` and prints its SHA-256;
- `.github/workflows/addon.yml` runs the addon tests, build, deploy self-test
  and installer self-test on `windows-latest`.

The live six-step two-launch acceptance (`observed:1`–`observed:6`) remains
deferred until the operator plays.


### Addendum — 2026-12-16 (post-release audit fixes)

A read-only audit of the v1.0.0 diff found and these fixes close:

- **Stocks overflow safety:** cost/proceeds and portfolio value are computed in
  64-bit with ceiling checks; the share cap uses subtraction, so a huge order or
  crafted price can no longer mint shares;
- **Wallet reversal exactness:** `IEconomyService::ReverseCredit` reverses income
  without touching `TotalSpent`, and `Refund`/`ReverseCredit` undo the exact
  lifetime-counter delta from a saturated spend/credit;
- **Stock trade intent journal (`stock_trade.dat`):** a pending trade intent is
  written before wallet movement and replayed on load (`DEBITED` buy refunded,
  `CREDITED` sell reversed, completed trades only cleaned), blocking further
  trading if a reversal cannot be persisted;
- **Validation and messages:** stored `RNG=0` is corrupt, Sell names a wallet
  refusal instead of a save failure, and the stock ledger clamps prices on tick;
- **Docs/packaging/CI:** control-character corruption removed from README and the
  port contract (`Docs_HaveNoControlCharacters` guard), the exact
  `kerosene_addon_init` log line and `GTAVI_KEROSENE_LOCATIONS` variable are
  documented (allowlisted in `Docs_HaveNoHostBrand`), installer backups/rollback
  added for partial installs, `-SkipTheme` no longer requires `themes\`, the
  addon CI path filter includes `docs/**`, and `toolchain-env.bat` names a
  missing standard-environment tool instead of falling back to this PC's paths.

Final tree: **217 tests / 2632 checks**, **105** mutation probes, all caught.
The live six-step acceptance remains deferred.
