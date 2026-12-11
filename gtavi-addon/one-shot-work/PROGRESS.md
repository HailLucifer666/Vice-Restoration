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
