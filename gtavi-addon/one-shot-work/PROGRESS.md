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

---

## Release gate — 2026-12-15

Six auditors (code, security, gap, CI/CD, E2E wiring, performance) ran
read-only against `leonida/7-review-fixes @ 973497b` (code `8b9589f`, ASI
`057d46d2…032e09`). Verdict: **BLOCK**, on two BLOCKERs and three HIGHs. All
five are fixed on `leonida/8-gate-fixes` in `2c20582`, `02d46af`, `4d88979`
and the records commit that follows them.

What they found, and what was done:

| Severity | Finding | Disposition |
| --- | --- | --- |
| BLOCKER | `DEPLOY.md` passed the Larp root to `--install`; the script writes the ASI relative to that argument, so it landed one level above `Larp\mods` where ViceHook never loads it — and still printed PASS. The manual `copy` lines in the same doc were correct, which hid it. | Doc command now `…\Larp\mods`; the script refuses a folder with no `Kerosene.asi` or `ViceHook.dll`; self-test proves the refusal. |
| BLOCKER | `VEH=` field splitter checked its bound only at the delimiter, so a 63+ character field wrote past `parts[5]` before refusing. Two auditors found it independently; reproduced from source. | Per-character bound in `SplitVehicleFields`; regression test surrounds the buffer with canaries and fails on the old code. |
| HIGH | Heading conversion inverted: a 3.14 rad node was multiplied by π/180 and became 0.05, so every delivered car faced ~north (acceptance step 3). | `NormalizeHeadingToRadians` converts only degree-shaped values; both branches pinned, source guard pins the call. |
| HIGH | Every distinct car the player entered took one of eight handle slots and never returned it; ordinary car theft killed delivery for the session. | `HandleTable::Find/Allocate`; the adapter releases only slots it owns. Test pins that Find never allocates. |
| HIGH | Post-spawn identity hashed the model name, while spawn used the catalogue key. 25 rows in the live `vehicles.txt` carry explicit keys; a catalogue model among them would be delivered once then deleted as "a different vehicle". None of the twelve shipped models is among them. | `ResolveExpectedKey` prefers the table; test pins hash-vs-explicit. |
| HIGH | No test read `src/addon.cpp`, although `CMakeLists.txt` claimed one did: deleting the `Build`→`Init` calls could ship with a green suite. | Source guard test asserts the exported shell installs services, Build, SetModelCatalog, Init and Shutdown. |

Notes accepted, with owners:

- Four synchronous fsyncs per purchase. The 176–232 ms measurement was taken on
  the E: HDD, not the F: NVMe the game and saves live on; unmeasured on F:. Owner:
  operator, observe one purchase in the live run; coalescing intent+wallet into
  one ledger write is the follow-up.
- `CI` (`.github/workflows/build.yml`) builds only the C# solution; the addon
  gate is local by contract. Adding an addon job is follow-up, not a release
  blocker.
- Persistence: a failed `.bak` copy is ignored, a failed write retries every
  250 ms without a log line, and two BOM checks read before checking length.
  All are in the shipped binary's error path, none is reachable in the
  acceptance flow.
- `model_catalog.cpp` puts a 512 KiB zeroed buffer on the init fiber's stack.
  It has run in game on the Phase C build without a stack fault; moving it to
  the heap is the follow-up.
- `docs/GTAVI_PORT_CONTRACT.md` §5 claimed 170 C# tests; the suite at this
  commit registers 136 (`Program.cs:43`, 124 pairs + 12 direct). Corrected in
  place. The README badge's 136/136 is accurate.

New artefact after fixes:

| File | SHA-256 |
| --- | --- |
| `GTAVI-Restoration.asi` | `82e49470c30162f7a628c5a89dfd0d4de74952e0cc8a2f0910d5dc573dc8600e` |
| `locations.csv` | `788bdde254d94f8a8d92898b65f523f66ec0fdf332b01336037d8dd84dd0de67` |
| `catalogue.csv` | `77caaf11a3abb49e3ca9998a03c7b463b272617ee38e622f11480cbe65e30de6` |

346,624 bytes; exports `kerosene_addon_info/init/shutdown`; dependencies
`ViceHook.dll` + `KERNEL32.dll`. The ASI hash is not reproducible across links
(the PE carries a timestamp), so this is the hash of the staged artefact, not a
reproducible identity.

Evidence after fixes: `cmake\test.bat` **170/170 (2226 checks)**; six new
regression tests, each watched red under a one-line mutation of the code it
guards, then green again; `cmake\deploy.bat --self-test` PASS including the new
wrong-root and half-root refusals; staged tree hash-matches the table above.
A full mutation run on the fixed tree caught **54/54**; the five probes added
for these fixes (field store, heading direction, expected key, shell order,
spawned-car allocator) were each re-run alone and caught, so the guard set is
**59 probes, none missed**.

**Live run: STILL NOT RUN.** Install with the command in `docs/DEPLOY.md`
(`--install "…\Larp\mods" --yes`, game closed), then the six steps. The
`observed:` lines above stay empty until it runs.

---

## Red-team hardening pass — 2026-12-15

Branch `leonida/9-redteam-fixes` from `leonida/8-gate-fixes` @ `937caf4`.
All 13 audit findings were addressed in one commit per slice:

| Slice | Commit | Scope |
| --- | --- | --- |
| 1 | `94fd91e` | Blackjack card bound, dealer natural rule, delivery worker→UI split with generation/token guard, mutexed handle table |
| 2 | `7445c7b` | Wallet SPENT/EARNED ceilings, result-returning Credit, blackjack/stock rollback on credit failure, terminal REFUNDED intent + blocked claim refund |
| 3 | `9fdbd2e` | Catalog reload clear, teardown unsubscribes events and resets handles, stale-handle release seam, delete-after-store, save-current validation/dedupe, wired SET_MAX_WANTED_LEVEL |
| 4 | `2b381b1` | Pinned 1.0.2.1 build gate, nativeExists/null-result guard, heap init buffers, strict catalog/file/token bounds, deploy backup/rollback/quote hardening |
| 5 | this commit | Probe repairs (stale targets, safe VEH canary, duplicate-guard removal), truthful records, release build and hashes |

Evidence on the final tree:

- `cmake\test.bat`: **198/198 tests passed (2477 checks)**.
- `sh cmake/mutation-probe.sh`: **probes caught: 89, missed: 0**, final suite green.
- `cmake\deploy.bat --self-test`: **PASS** (backup failure, apostrophe path, rollback verification and all prior cases).
- Release ASI: `build\dist\GTAVI-Restoration.asi`, 358,400 bytes, SHA-256
  `3c18c708ddc39a3b4a6a1440b58c409c8b347eeba2f6a8e349c60d67d1027455`;
  staged copy identical; `dumpbin -exports` = exactly
  `kerosene_addon_info/init/shutdown`; `-dependents` = `ViceHook.dll` +
  `KERNEL32.dll`.
- CSVs unchanged: `locations.csv` `788bdde2…84dd0de67`, `catalogue.csv`
  `77caaf11…e65e30de6`.

**Live two-launch acceptance: NOT RUN.** Nothing has been installed into
`F:\GTA VI\larp-v1.3.0-windows-FULL\Larp\mods` or `F:\GTA VI\VODKA-073\mods`
from this branch. The `observed:1`–`observed:6` lines above stay empty until
the operator installs and runs the game. No merge, tag, or push has been done;
each needs the operator's explicit click.

### Live theme finding — 2026-12-16

The first Vodka play session loaded the new addon cleanly, but the F4 menu
showed Kerosene's own banner and palette. Root cause in Kerosene 0.10.2
(`src/settings.cpp:60`): after resolving `theme_file`, it forces the built-in
Christmas accent whenever `holiday_2026` is absent, and a hand-installed
`settings.ini` had no such key. Kerosene only writes `holiday_2026=1` when its
own settings are saved. Fixed in `branding\install-branding.ps1`, both installed
`settings.ini` files now carry `holiday_2026=1`, and
`Branding_ThemeReferencesExist` pins the installer line. `cmake\test.bat`:
198/198 (2477 checks). The next launch should log `theme: Vice Neon
(vice_neon.ini) applied` when the menu opens.

### Release check and 3 h 36 min play session — 2026-12-16

Gate re-run on `658191e`: 198/198 (2477 checks), 89/89 probes caught, deploy
self-test PASS, `cmake\deploy.bat` stage manifest `bcfde5df…6a23ce` equals
dist, exports/dependents unchanged. Live under Vodka 0.7.5 (`VODKA-073\mods`
ASI `3c18c708…`, same source): 02:10:59 → 05:46:58, init clean at 02:14:02,
`theme: Vice Neon (vice_neon.ini) applied` at 02:15:03 with no `banner.png
loaded` fallback, 0 error lines across the session. No addon page action was
logged (addon data folder still only `catalogue.csv` + `locations.csv`), so
`observed:1`–`observed:6` above remain empty. `main` merged `leonida/9-redteam-fixes`
(merge commit, not squash), tagged `good-2026-12-16`, pushed to `origin` on
the operator's go-ahead.


---

## v1.0.0 launch and reliability — 2026-12-16

Coding complete on stacked branches off `docs/vice-restoration-readme` (`83934fb`):
repo rename + brand-neutral docs/copy (host described as "your F4 menu host" /
`<host>`; `Docs_HaveNoHostBrand` guard), version 1.0.0 + `CHANGELOG.md`,
stocks portfolio persistence (`stocks.dat`, `.bak` recovery, corrupt refusal,
buy/sell/tick rollback), player installer (`install.ps1` / `Install.cmd`,
`-SkipTheme`, `-SelfTest`), release zip packager (`cmake\package.bat`),
addon CI (`.github/workflows/addon.yml`), GTA VI bug template and PR template
updates.

Evidence: `cmake\test.bat` 206/206 (2563 checks); `sh cmake/mutation-probe.sh`
99/99 caught, 0 missed; `cmake\deploy.bat --self-test` PASS; `install.ps1 -SelfTest`
PASS; release ASI `4821584706d12a4be3347c8c7baeb9bc7272573802037ee35275ef557c02ba7f`
(362,496 bytes); `ViceRestoration-v1.0.0.zip`
`59a76f67197997c909b31e2be85d2167be0ca638d00a417d4ed39c0e84568154`
(449,541 bytes); C# `.\build.ps1` 136/136.

**Live two-launch acceptance: NOT RUN.** The `observed:1`–`observed:6` lines
above remain empty until the operator plays the six steps on the v1.0.0 build.

---

## Post-release audit fixes — 2026-12-16

A read-only audit of the v1.0.0 diff found 14 findings (stock overflow /
free-share math, wallet lifetime-counter drift on rollback, no trade intent
journal, control-byte corruption in README and the port contract, installer
missing backup/rollback, CI path-filter gap, toolchain diagnostics, and docs
accuracy). All are fixed on `fix/v1.0.0-audit-findings` `127b118`, merged into
`main`; tag `v1.0.0` and the release asset were replaced with the corrected
build.

Final tree: `cmake\test.bat` **217/217 (2632 checks)**; `sh cmake/mutation-probe.sh`
**105/105 caught, 0 missed**; `cmake\deploy.bat --self-test` PASS;
`install.ps1 -SelfTest` PASS (including new partial-install rollback and
`-SkipTheme` cases); ASI
`6c88427a44508a3a814490d7f45a1b370e889439bb0918239af92ded6d131f71` (369,152
bytes); `ViceRestoration-v1.0.0.zip` 453,285 bytes, SHA-256
`623ebdec0b14079a896711f264af3071a0892a6f04ded95812877b28a898a337`; C#
`.\build.ps1` 136/136; `dumpbin` 3 exports / `ViceHook.dll` + `KERNEL32.dll`.

**Live two-launch acceptance: still NOT RUN.** `observed:1`–`observed:6` remain
empty.
