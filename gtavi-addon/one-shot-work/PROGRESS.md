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
