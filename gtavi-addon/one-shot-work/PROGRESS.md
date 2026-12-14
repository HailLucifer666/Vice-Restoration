Skill: one-shot | Rigor: STRICT | Output type: C++ addon fix | Gate: PASS

# Progress

Baseline 2026-12-12: `cmake\test.bat` = 72/73, one red:
`Init_CreatesOnePageWithTheDocumentedRows` (wallet rows added, pinned list not updated).

Step 0 verification: no NUL bytes, no `''` literals, no referenced-undefined
callbacks, no pages.cpp name missing from pages.h. The tree compiles.

Slices:
- [x] 1. Wiring seam: src/wiring.{h,cpp}, thin addon.cpp, delete both stubs
- [x] 2. Persistence .bak fallback + real-disk recovery test
- [x] 3. Page contract: wallet rows, SetSaved tests, badge tests, Buy Vehicle text
- [x] 4. Money message split at six sites + tests
- [x] 5. Six mutation probes red-then-restored (all 28 probes caught)
- [x] 6. Release build, dumpbin 3 exports / 2 dependents, deployed, SHA-256 match

Final: 92/92 tests, 1573 checks. Deployed SHA-256
`39a97fe7db3cfb39fc25149163d36bd07288e5551bc9b621079b7b253adaa9f1`.
Gate: PASS (live in-game run remains the operator's).

## 2026-12-12 — independent verification pass, then commit

Re-measured every Phase A claim rather than trusting this log. `cmake\test.bat`
rebuilt from source: **92/92 tests, 1573 checks**. `sh cmake/mutation-probe.sh`
re-run end to end: **28/28 probes caught, 0 missed** (the source tree was
restored and the suite re-run green afterwards). `dumpbin` on the deployed
`.asi`: exactly 3 exports, dependencies exactly `ViceHook.dll` + `KERNEL32.dll`.

One defect found: the comment above `ReadOneFile` still said "One file, no
fallback" after `Read` grew its `.bak` recovery — a comment that contradicted
the code below it. Fixed (comment only).

That rebuild (comment-only source change) produced a new artifact, so the
earlier hash above is historical, not current: rebuilt, redeployed and verified
at SHA-256 `09a2fbbe53fc452f165ba824e47047871b8db3064d96a3805cc1184eddfb4db6`
both sides, same 3 exports and same 2 dependents.

Committed as `e7c6fb7` on `fix/addon-wiring`, merged to `main` as `e640f9c`,
tagged `good-2026-12-12` (local; not pushed). The first live run remains the
operator's: Status row should read `ports 6/8`, and
`mods\Kerosene\addons\<id>\wallet.dat` should appear after the first wallet
action.

## 2026-12-12 — Phase C: the model-key table

Kerosene's `vehicles.txt` is read at init (`mods\Kerosene\vehicles.txt`, two
levels up from the addon data folder) and parsed into `ports::IModelCatalog`.
Keys are the game's 64-bit model keys: the file's optional third column, else
the low 64 bits of MurmurHash3_x64_128 (seed 0) of the lower-case name, ported
from Kerosene's `util::modelKey`. The published player vector
(`0x6B13B6B43F959856` for `player_story000_00`) is pinned in the tests, and an
independent implementation in `cmake/modelkey_reference.py` reproduces it.

What that closed:

- `SpawnPersonalVehicle` builds a key and calls ViceHook's `spawnVehicle`; the
  model is requested and waited for on Kerosene's worker fiber, because the
  delivery row now posts a job instead of blocking the menu.
- `IsVehicleAliveWithModel` compares 64-bit keys — the SDK header's 32-bit
  `Hash` would truncate them — and the garage rejects a spawn that returned
  another model.
- The catalogue is real: one model per ledger category from the file, first
  entry, reproducible. Prices remain placeholders and the menu says so.
- Delivery refuses with two distinct reasons: no `vehicles.txt` (data) versus a
  build that cannot spawn (engine). The Call row is badged NA unless both halves
  are present.

Evidence: 106/106 tests (1655 checks), 42/42 mutation probes caught (14 new; two
first drafts were no-op mutations, recorded in the contract), release build
exports 3 symbols and depends only on ViceHook.dll + KERNEL32.dll, deployed and
hash-matched at SHA-256
`2438e30b36e33ebf8663a0532a2207ad1aa020887c00ff25d465c6d2ca4e7cba`.

Not verified: whether `spawnVehicle` succeeds in game. Kerosene documents the SDK
path failing on some 1.0.2.1 builds (TLS script-program lookup) and ships a
replacement; every refusal logs its cause. The first live delivery is the Phase C
checkpoint.

---

## Leonida first-launch candidate — 2026-12-15

Baseline 2026-12-14: 106/106 tests (1655 checks), `main @ 4c37190`, branch
`leonida/0-harness`. Candidate: branch `leonida/7-review-fixes` @ `8b9589f`,
**164/164 tests (2127 checks)**, 54/54 scripted probes, `cmake\deploy.bat --self-test` PASS.

Artefacts (staged, never installed into the game folder):

| File | SHA-256 |
| --- | --- |
| `GTAVI-Restoration.asi` | `057d46d2ae4412f4b190fc3fc69ea544729da4f832eb35482c669941c9032e09` |
| `locations.csv` | `788bdde254d94f8a8d92898b65f523f66ec0fdf332b01336037d8dd84dd0de67` |
| `catalogue.csv` | `77caaf11a3abb49e3ca9998a03c7b463b272617ee38e622f11480cbe65e30de6` |

`dumpbin -exports`: exactly `kerosene_addon_info`, `kerosene_addon_init`,
`kerosene_addon_shutdown`. `-dependents`: `ViceHook.dll`, `KERNEL32.dll` only.

### Expected trace, computed from the CSVs

Wallet starts empty → *Add $100,000* once. Banner Parking Garage costs 30,000
→ 70,000. Futo costs 9,000 → **61,000**. Garage has 6 slots; Banner radius 40 m.
After a full restart the same 61,000, one owned property and one stored Futo
must return, and a second call must deliver that car once with no charge.

### Acceptance steps (full text in docs/DEPLOY.md)

1. Fresh wallet; log shows `garage ledger fresh`, `3 locations`, `12 models`.
2. Buy Banner then Futo; balance 61,000.
3. Call on a street: one car, facing the road node, not the player.
4. Store >40 m → refused; seated → refused; exit and store → stored.
5. Morning 07:00 and Sunset 19:00 both log `clock set to HH:MM`.
6. Quit fully, relaunch: `garage ledger loaded (ok); owned 1, stored 1`,
   balance 61,000.

### Observed lines (operator fills these; empty means unverified)

```
observed:1
observed:2
observed:3
observed:4
observed:5
observed:6
```

### Triage table, written before the run

| Symptom | First suspect | Check |
| --- | --- | --- |
| No page at all | addon never initialised | startup line absent → wiring, before any feature |
| Page, no money | wallet load | `wallet loaded` in the log; `wallet.dat` present? |
| Money returns, garage empty | ledger restore | `garage ledger` line; `.bak` present? |
| Garage owned, car gone | records / slot bounds | `RECORD_COUNT` vs rows in `garage.dat` |
| Call refused | road node or handle table | which refusal string; `handle table is full` means slots |
| Car spawned facing the player | heading plumbing | the adapter still reads the player heading |

### Review

Independent review (build-pr, three rounds) returned **PASS** on 2026-12-15 for
candidate `8b9589f`, ASI `057d46d2...032e09`. Round 1 blocked on four defects
(intent could mint money, wallet poison primary, destination-derived manifest,
install docs); round 2 blocked on a stale artefact lineage caused by the probe
harness's mtime restoration. Both mechanisms are fixed and re-verified from the
build timestamps, not just from the commit messages. Accepted debt unchanged:
`garage.cpp` size.

### Status

**Live run: NOT RUN.** Everything above is headless proof plus a staged tree.
The in-game run and the release gate follow; nothing was merged, pushed, tagged
or copied into `F:\GTA VI\...`.

### Known limit, stated

A crash after the wallet write but before the purchase intent is rewritten as
DEBITED loses that charge. Recovering it is out of scope; the first acceptance
run uses disposable data. The opposite failure (refunding a debit that never
happened) is closed by the two-phase record.

### Accepted debt, named

`src/features/garage.cpp` is about 1,300 lines, over the 800-line house rule.
Splitting persistence (Serialize/Parse/LoadState/intent) from operations is the
right move and is deliberately not smuggled into the review-fix commit. Until
then, the file's sections are labelled and the tests cover both halves.
