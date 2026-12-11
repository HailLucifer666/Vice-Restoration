# SPEC — four wiring defects (plus two they exposed)

Acceptance criteria, each checkable yes/no. Source: the operator's plan of
2026-12-12; the plan wins any conflict.

## Wiring

1. YES/NO `restoration_core` contains `src/wiring.{h,cpp}` defining
   `addon::Wiring` with `ports::Services Build(const KeroseneApiV1*, ports::Services)`.
2. YES/NO `Build` calls `Api::GetDataDir`, points `FilePersistence` at it,
   attaches and loads `Wallet`, then sets `base.persistence` and `base.economy`.
3. YES/NO when Kerosene refuses a data dir, `Build` leaves persistence and
   economy null, both capability flags false, and logs why.
4. YES/NO `src/addon.cpp` performs no service assembly itself; it calls `Build`.
5. YES/NO `EconomyStub` and `PersistenceStub` no longer exist in
   `src/game/vicehook_game.cpp`; the game layer returns `nullptr` for both.
6. YES/NO a test asserts `services.persistence != nullptr` iff
   `capabilities.persistence`, and the same for economy, over both data-dir
   granted and refused configurations.

## Wallet

7. YES/NO `Wallet` implements `IEconomyService`; `TrySpend` and `Credit` roll
   back when the write fails.
8. YES/NO a wallet that cannot persist is never installed as the economy service.

## Saved values and badges

9. YES/NO `SetSaved(item, true)` is called on the master toggle and all three
   feature toggles.
10. YES/NO a test proves both replay orders (master first, feature first) end
    with the feature enabled.
11. YES/NO Arsenal toggle, Grant action and Call Personal Vehicle are badged
    `KEROSENE_BADGE_NA` when the engine cannot support them.
12. YES/NO with support present the same rows stay `KEROSENE_BADGE_NONE`
    (false-positive test).

## Money messages

13. YES/NO a spent attempt is reported `InsufficientFunds` only when the
    balance is actually short.
14. YES/NO a sufficient balance with a failed `TrySpend` is reported
    `PersistenceFailed` / "wallet could not be saved" at all six sites:
    garage 281/338/568, blackjack 84/153, stocks 91, wanted 120.
15. YES/NO tests cover the split on a sufficient-but-failing wallet.

## Persistence recovery

16. YES/NO `FilePersistence::Read` falls back to `<name>.bak` when the primary
    is missing or yields 0 bytes.
17. YES/NO a real-disk test writes a file twice, proves the `.bak` exists,
    deletes the primary, and reads the backup contents.

## Description

18. YES/NO the Buy Vehicle row stays enabled and its description states that
    delivery is unavailable until the model-key table exists.

## Verification

19. YES/NO `cmake\test.bat` is green with at least 81 tests.
20. YES/NO each of the six required probes was seen red, then restored green.
21. YES/NO release build exports exactly three symbols and depends only on
    `ViceHook.dll` + `KERNEL32.dll`.
22. YES/NO the deployed `.asi` SHA-256 matches the build output.
