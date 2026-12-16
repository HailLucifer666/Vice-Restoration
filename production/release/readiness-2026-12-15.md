# Release readiness — GTA VI Restoration addon, Leonida first launch

Date: 2026-12-15
Mode: CHECK (the gate performed no install and no deploy)
Audited candidate: branch `leonida/7-review-fixes` at `973497b`, code `8b9589f`,
ASI `057d46d2…032e09`, 164/164 tests.
Fix branch: `leonida/8-gate-fixes` (`2c20582`, `02d46af`, `4d88979`, the probe
harness change `c87137b`, plus the records commit), ASI `82e4947…dc8600e`,
170/170 tests.

## Verdict

**BLOCK.**

One blocker remains, and it is operator-owned: the two-launch acceptance
(contract A12) has not been run. Nothing in this report proves the addon works
in the game; it proves the code is ready to be tried. The gate found two other
BLOCKERs and three HIGHs, all fixed and mutation-proven on the fix branch. No
unfixed blocker remains.

The verdict becomes PASS once the six observations are recorded and a re-audit
of the changed scope sees the same tree.

## What was executed before the panel

All of it against the audited commit, on this machine:

- `cmake\test.bat` rebuilt from source: 164 tests, 2,127 checks, exit 0.
- ASI SHA-256 matched in `build\dist` and `build\stage`;
  `locations.csv` and `catalogue.csv` matched their pinned hashes.
- `dumpbin -exports`: exactly `kerosene_addon_info`, `kerosene_addon_init`,
  `kerosene_addon_shutdown`; `-dependents`: `ViceHook.dll`, `KERNEL32.dll`.
- `cmake\deploy.bat --self-test`: PASS (sentinel kept, repeat staging, tamper
  caught, stale refused, missing refused, rollback leaves nothing behind).
- Recorded probe run: 54/54 mutations caught, 0 missed.
- ASI mtime newer than every file under `src/` and `data/`.

## Findings and disposition

| # | Severity | Finding | Disposition |
| --- | --- | --- | --- |
| B-1 | BLOCKER | `docs/DEPLOY.md` passed the Larp root to `--install`; `deploy.bat` writes the ASI relative to that argument, so it landed one level above `Larp\mods` where ViceHook never loads it, and the script still printed PASS. The manual `copy` lines in the same doc were correct, which hid the mismatch. | Fixed: documented command is `…\Larp\mods`; the script refuses a destination with no `Kerosene.asi` or `ViceHook.dll` before creating anything; self-test proves the refusal, including that nothing is left behind. |
| B-2 | BLOCKER | The `VEH=` field splitter bounded `field` only at a delimiter; a 63+ character field was written past `parts[5]` before the function refused. A corrupted `garage.dat` or `.bak` is re-parsed every launch, so this was a memory-corruption path in the code whose job is to reject malformed saves. Two auditors found it independently; confirmed from source. | Fixed: `SplitVehicleFields` bounds the store per character. Regression test surrounds the buffer with canaries; proven red on the old code, green on the fix. |
| B-3 | BLOCKER (open) | A12, the two-launch acceptance, is unrun. `observed:1`–`observed:6` are empty. | Operator step. Exact commands and expected numbers below. |
| H-1 | HIGH | The degree/radian conversion was inverted: a 3.14 rad node heading became 0.05 rad, so every delivered car faced roughly north. Acceptance step 3 ("nose along the road") would have failed. | Fixed: `NormalizeHeadingToRadians` converts only a degree-shaped value; both branches pinned; a source guard pins the call. Direction is still an in-game fact. |
| H-2 | HIGH | Every distinct car the player entered took one of eight handle slots and never returned it. Car theft is on by default, so after roughly seven cars the table filled and personal-vehicle delivery refused for the rest of the session. | Fixed: `HandleTable::Find` never allocates, `Allocate` is explicit, and the adapter releases only slots it owns. Test pins the no-allocate property; source guard pins the call sites. |
| H-3 | HIGH | The post-spawn identity check hashed the model name, while the spawn used the catalogue key. An explicit third-column row (25 exist in the installed `vehicles.txt`) was delivered once and then deleted as "a different vehicle". None of the twelve shipped catalogue models carries an explicit key, so the acceptance run could not have hit it. | Fixed: `ResolveExpectedKey` prefers the table; test pins hash vs explicit key. |
| H-4 | HIGH | No test read `src/addon.cpp` although `CMakeLists.txt` claimed one did. Deleting the `Build`→`Init` calls could have shipped with a green suite — the exact defect `wiring.h` documents. | Fixed: source guard asserts service installation, `Build`, `SetModelCatalog`, `Init`, `Shutdown`. |

Evidence after the fixes: `cmake\test.bat` 170/170 (2,226 checks); each of the
six new regression tests was watched red under a one-line mutation of the code
it guards, then green again; a full mutation run on the fixed tree caught
**54 of 54** probes with 0 missed, and the five probes added for these fixes
(field store, heading direction, expected key, shell order, spawned-car
allocator) were each re-run alone and caught — 59 guard sets, none missed. One
earlier full run reported a single miss (`the line cap parses a prefix`); the
same mutation re-ran alone as caught, so the miss was in the harness, and
`c87137b` adds a per-probe filter and on-miss output to tell that apart from a
guard that stopped mattering.
| M-1 | MEDIUM | Four synchronous fsyncs per purchase. Measured 176–232 ms on this machine — on the E: HDD. The game and its saves are on F: NVMe; the number does not transfer. | Accepted, owner operator: time one purchase in the live run. Coalescing intent and wallet into one ledger write is the follow-up. |
| M-2 | MEDIUM | `model_catalog.cpp` places a 512 KiB zeroed buffer on the init fiber's stack. | Accepted: it has run in the Phase C build without a stack fault; heap buffer is the follow-up. |
| M-3 | MEDIUM | Persistence nits: a failed `.bak` copy is ignored; a failed SlowTick write retries every 250 ms with no log line; two BOM checks read before checking length. | Accepted: all sit in error paths unreachable in the acceptance flow; listed for the next hardening pass. |
| M-4 | MEDIUM | `--allow-stale` disables the only freshness gate and was undocumented. | Fixed: DEPLOY says what it disables and that it is not for normal use. |
| L-1 | LOW | The staged/installed ASI hash is not reproducible across links (PE timestamp). | Recorded: the hash identifies the staged artefact, not a reproducible build. |
| — | NOTE | `.github/workflows/build.yml` builds only the C# solution; the addon gate is local by contract. | Accepted; adding an addon CI job is follow-up. |
| — | NOTE | `docs/GTAVI_PORT_CONTRACT.md` §5 claimed 170 C# tests; the suite registers 136 (`Program.cs:43`, 124 pairs + 12 direct). | Corrected in place. The README badge's 136/136 is accurate. |
| — | NOTE | Secret sweep: no keys, tokens, personal paths or machine names in the 206 tracked files or the branch history; binary holds no source paths or PDB. | Clean. |

## Re-audit of the changed scope

`release-code-audit` re-ran on `973497b..HEAD` and returned
**PASS WITH NOTES**, no surviving blocker. It confirmed the splitter is
behaviourally identical to the old loop, that `Track` cannot release the
garage's `active_out_handle_`, and that the heading and key fixes agree with
their consumers. Its notes and their disposition:

- 🟠 The gate evidence was uncommitted, and the report sat under ignored
  `production/`. Fixed by the records commit; the report is force-added.
- 🟡 `Track`'s ownership is inferred from `Allocate` succeeding, so changing the
  spawn path to `Track` would make the delivered car target-owned and the next
  car entered would release it. A source guard and a probe now pin
  `ToId(vehicle)`. The car-theft double lookup can still release the target
  handle while switching cars; it self-heals on the next 250 ms tick. Accepted,
  owner operator.
- 🟡 The canary proved the helper, not that `Parse` calls it. A Parse-level
  test with a 100-character last field was added.
- 🟡 The shell guard pinned presence, not order. It now pins
  `InstallViceHookServices` → `Build` → `SetModelCatalog` → `Init`, and bounds
  the shutdown check to its function.
- 🟡 `deploy.bat`'s usage comment still said `<larp-root>`. Corrected.
- 🟢 The install guard was an OR of absences. It now requires both host files,
  and the self-test adds a half-root refusal.
- 🟢 Heading NaN and the 6.3 boundary were untested. Added.
- 🟢 "A failed install leaves nothing behind" was imprecise: directories may
  remain. Corrected.

## What the panel could not verify

These remain in-game facts, and the acceptance run is the instrument:

- Whether `spawnVehicle` succeeds on this 1.0.2.1 build (ViceHook's TLS
  script-program lookup is documented as failing on some).
- Whether the delivered car faces the road node (H-1 fixes the arithmetic; only
  the game shows the result).
- Whether `CLOCK::SET_CLOCK_TIME` visibly changes the hour.
- Insert-reload behaviour, and ordering between a posted delivery job and menu
  callbacks.

## Rollback

- In-game install: delete
  `Larp\mods\GTAVI-Restoration.asi`; delete
  `Larp\mods\Kerosene\addons\com.classicgta.gtavi-restoration\` to clear save
  data. Nothing of Kerosene's is replaced. The previous payload, if any, is
  under `Larp\mods\.restoration-backup\<stamp>\`.
- Git: `main` is untouched. Known-good tags `good-2026-12-12` and
  `good-2026-12-12b` predate this work; checkout or `git reset --hard` to one
  of them restores the last known-good tree.
- The fix branch is additive on top of `973497b`; dropping it restores the
  audited candidate exactly.

## Operator runbook

1. Close the game. Install the fixed artefact:
   ```bat
   cd gtavi-addon
   cmake\build.bat
   cmake\deploy.bat --install "F:\GTA VI\larp-v1.3.0-windows-FULL\Larp\mods" --yes
   ```
   Expect `installed to …\Larp\mods`, and hashes matching the table in
   `one-shot-work/PROGRESS.md`.
2. Start the game normally. Do not press Insert on the certified launch.
3. Open the menu with F4 → Addons → Restoration, then run the six steps in
   `docs/DEPLOY.md`: Add $100k → Banner $30k → Futo $9k → call → store →
   clock 07:00/19:00 → quit.
4. Expected: balance **$61,000**, garage owned, one stored Futo, one car per
   call, and on the second launch
   `garage ledger loaded (ok); owned 1, stored 1, rejected 0`.
5. Record one `observed:` line per step in `one-shot-work/PROGRESS.md`.
   An empty line means unverified.

## Merge path (after PASS and the operator's click)

`main` is an ancestor of the fix branch; the 23 commits merge as one merge
commit, not a squash, after the live run. Tag `good-2026-12-15` on the merged
result. Nothing is pushed by this gate.

Note: the primary worktree is on `feat/car-shop-website` with uncommitted C#
changes from another session. The merge needs that work committed or stashed
first; it does not conflict with `gtavi-addon/`, but the tree must be clean for
the operator's click.
