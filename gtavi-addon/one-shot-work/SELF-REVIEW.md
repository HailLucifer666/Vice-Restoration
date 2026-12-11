# SELF-REVIEW — four lenses

## Senior engineer
- Service assembly now has one home (`Wiring::Build`); the .asi shell cannot
  install a half-wired pair. The previous inline version set both capability
  flags true even when `GetDataDir` failed — the exact lie the plan named.
- `EconomyStub` and `PersistenceStub` are gone. A base-layer stub cannot ship
  through `Build`: the success branch overwrites both pointers, and the refusal
  branch nulls both.
- Dead code removed: `Wallet::CopyReason`, `Wallet::ClearCorruptionForTests`.
- Stale claims corrected: CMake's "no Kerosene in restoration_core", the
  contract's `ports N/7`, two "economy port unwired" rows, README counts.

## QA
- State matrix exercised: data folder granted/refused; wallet fresh/loaded/
  corrupt; write succeeds/fails; primary missing/zero-byte; balance short/
  sufficient. Each has a test.
- Negative controls present: insufficient funds still reports
  `InsufficientFunds` (stocks test plus pre-existing garage/blackjack tests);
  supported weapon/vehicle rows stay `KEROSENE_BADGE_NONE`.
- Red evidence: the first run of the new tests failed 10 for the stated reasons
  before the fixes; all 28 probes then turned their named test red and were
  restored green.

## Security
- No secrets or user input in the changed paths. File names are internal
  constants; paths come from Kerosene and are length-bounded (`snprintf`,
  400-byte path buffers, 260-byte dir). Reads are capped at 256 KiB.

## Designer
- N/A: no visual layout change. The only player-facing text change states why
  delivery is unavailable, which is the plan's requirement.

## Residual risk
- A corrupt wallet with a corrupt backup leaves money features refusing; the
  plan deliberately excludes a "wipe my money" reset.
- Live in-game verification is the operator's; nothing here has run under
  ViceHook yet.
