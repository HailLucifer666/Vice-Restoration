# PLAN — vertical slices

## Slice 1 — the seam
Files: new `src/wiring.h`, `src/wiring.cpp`; `src/addon.cpp`;
`src/game/vicehook_game.cpp`; `CMakeLists.txt`; `tests/fake_kerosene.{h,cpp}`;
`tests/test_main.cpp`.
Tests first: wiring-installs-real-services, refused-data-dir, invariant over
both configurations, wallet save/load/rollback/corrupt.
Risk: `Wiring` owns services by address; the object must outlive `Services`.
Mitigation: `Build` is called on a global in the shell and on a stack object in
tests that outlives the assertions.

## Slice 2 — backup recovery
Files: `src/kerosene/persistence.cpp`; test in `tests/test_main.cpp`.
Test first: real-disk write-twice/delete-primary/read-backup.
Risk: test leaves temp files. Mitigation: `std::filesystem::remove_all` with
`error_code` before and after.

## Slice 3 — page contract
Files: `src/kerosene/pages.cpp` (Buy Vehicle text only; SetSaved and badges are
already on disk); `tests/test_main.cpp` (update pinned row list, add saved,
replay-order, badge and false-positive tests).
Risk: the pinned list is a contract; update it once, to the page actually built.

## Slice 4 — money messages
Files: `src/features/garage.cpp`, `blackjack.cpp`, `stocks.cpp` (+ `stocks.h`
for the new `PersistenceFailed` status), `wanted.cpp`; tests.
Tests first: sufficient cash + failing wallet reports persistence at each site;
insufficient cash still reports funds.

## Slice 5 — probes
Files: `cmake/mutation-probe.sh`.
Six probes, each run red then restored.

## Slice 6 — release
`cmake\build.bat`; `dumpbin` exports and dependents; deploy to
`Larp\mods`; SHA-256 compare.
