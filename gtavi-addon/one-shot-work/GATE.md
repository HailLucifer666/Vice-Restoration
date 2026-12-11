# GATE — release readiness

Result: **PASS** (all verifiable items met; the live in-game run remains the
operator's, as the plan states).

| # | Item | Result | Evidence |
|---|---|---|---|
| G1 | Deliverable files exist | PASS | `src/wiring.{h,cpp}`, updated `src/addon.cpp`, `cmake/mutation-probe.sh`, tests; `build/dist/GTAVI-Restoration.asi` = 215,552 bytes |
| G2 | Release build succeeds | PASS | `cmake\build.bat` |
| G3 | Test suite green | PASS | `92/92 tests passed (1573 checks)` |
| G4 | Executable check drives the real path | PASS | tests call `Wiring::Build` and the real `FilePersistence` on disk, not a copy |
| G5 | Mutation probes | PASS | `probes caught: 28, missed: 0` |
| G6 | Exports | PASS | exactly `kerosene_addon_info/init/shutdown` |
| G7 | Dependents | PASS | exactly `ViceHook.dll`, `KERNEL32.dll` |
| G8 | Deployed file matches build | PASS | SHA-256 `39a97fe7...adaa9f1` both sides |
| G9 | Live in-game run | N/A | requires launching Larp; left to the operator per the plan |

## SPEC acceptance criteria

| # | Criterion | Result |
|---|---|---|
| 1 | `Wiring::Build(api, base)` in restoration_core | PASS |
| 2 | Build asks GetDataDir, loads wallet, installs both | PASS |
| 3 | Refusal leaves both null/false and logs | PASS |
| 4 | addon.cpp does no assembly | PASS |
| 5 | Both stubs deleted; game layer returns nullptr | PASS |
| 6 | Pointer ⟺ capability invariant, both branches | PASS |
| 7 | Wallet rolls back failed spend/credit | PASS |
| 8 | Unpersistable wallet never installed | PASS |
| 9 | SetSaved on all four toggles | PASS |
| 10 | Both replay orders end enabled | PASS |
| 11 | N/A badges on unsupported rows | PASS |
| 12 | False-positive badge test | PASS |
| 13 | Insufficient funds only when short | PASS |
| 14 | Six sites split to PersistenceFailed | PASS |
| 15 | Tests cover sufficient-but-failing wallet | PASS |
| 16 | Read falls back to `.bak` | PASS |
| 17 | Real-disk recovery test with `.bak` assertion | PASS |
| 18 | Buy Vehicle stays enabled, says delivery unavailable | PASS |
| 19 | ≥81 tests green | PASS (92) |
| 20 | Six probes red then restored | PASS |
| 21 | Three exports, two dependents | PASS |
| 22 | Deployed SHA-256 matches | PASS |

## Known limitations
- Model-key table (`vehicles.txt`) still blocks actual delivery.
- Arsenal natives still missing; rows remain N/A.
- Corrupt wallet + corrupt backup has no reset path (explicitly out of scope).
- Nothing has been exercised in game yet; the first live run should show
  `ports 6/8` and log the data folder plus wallet load result.
