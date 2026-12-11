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
