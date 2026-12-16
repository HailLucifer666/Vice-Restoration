# Release readiness — Vice Restoration v1.0.0, release gate 2026-12-16

Date: 2026-12-16
Mode: RELEASE GATE (final, v1.0.0 launch + reliability)
Candidate: `v1/slice6-records-release`, stacked off `docs/vice-restoration-readme`
(`83934fb`) on `main` `021a07d`.
Scope: repo rename + brand-neutral docs/copy, version 1.0.0 + `CHANGELOG.md`,
stocks portfolio persistence, player installer + release zip, addon CI + GTA VI
issue templates, records. Out of scope/deferred: host API 1.2 migration, Pocket
Arsenal spike, live six-step acceptance, screenshots, announcements.

## Verdict

**PASS WITH NOTES.** Every headless, build, installer, deploy and legacy-suite
gate is green on the final tree, and the new addon CI is green on the branch.
The scripted six-step two-launch live acceptance (`observed:1`–`observed:6`) is
NOT RUN and stays with the operator, along with screenshots and the PortWatch
submission verification code.

## Evidence executed for this gate

- `cmake\build.bat` → `build\dist\GTAVI-Restoration.asi`, 362,496 bytes,
  SHA-256 `4821584706d12a4be3347c8c7baeb9bc7272573802037ee35275ef557c02ba7f`.
- `cmake\test.bat` → **206/206 tests passed (2563 checks)**.
- `sh cmake/mutation-probe.sh` → **probes caught: 99, missed: 0**, final suite
  from the restored tree green, exit 0. A prior full run hit two transient
  Windows `LNK1104` link locks (`gtavi_tests.exe` in use); both probes were
  re-run individually and caught, then the full suite re-ran 99/0 clean.
- `cmake\deploy.bat --self-test` → PASS, exit 0.
- `cmake\deploy.bat` → staged; manifest ASI
  `4821584706d12a4be3347c8c7baeb9bc7272573802037ee35275ef557c02ba7f`,
  `locations.csv` `ef01241de696fe373d269852182bb1f90f6a01de0367daa97be24a6dd0b5e501`,
  `catalogue.csv` `ab3e4051fe4a696c1014b475d2fb963d51c610a970abd73c0c8f8262973c3d68`;
  stage and `build\dist` hashes identical.
- `install.ps1 -SelfTest` → PASS: copy + hashes, missing host file refusal,
  locked refusal, theme settings write, `-SkipTheme`. Re-run from the unzipped
  final zip → PASS. Manual install against a copy of
  `F:\GTA VI\VODKA-073\mods` → PASS (ASI, CSVs, theme hashes and settings
  verified; original game folder untouched).
- `cmake\package.bat` → `build\release\ViceRestoration-v1.0.0.zip`, 449,541
  bytes, SHA-256
  `59a76f67197997c909b31e2be85d2167be0ca638d00a417d4ed39c0e84568154`.
- `dumpbin -exports` = exactly `kerosene_addon_info`, `kerosene_addon_init`,
  `kerosene_addon_shutdown`; `-dependents` = `ViceHook.dll`, `KERNEL32.dll`.
- `Docs_HaveNoHostBrand` and page item checks green; user-facing docs grep for
  the host brand returns nothing.
- Legacy `.\build.ps1` → **136 passed, 0 failed**.
- `.github/workflows/addon.yml` run `49801767935` on `v1/slice5-addon-ci`:
  tests, build, deploy self-test, installer self-test all green.

## Notes (accepted, with owner)

| # | Note | Owner / follow-up |
| --- | --- | --- |
| N1 | Scripted two-launch acceptance (`observed:1`–`observed:6`) not run; the live run on the v1.0.0 build is the remaining proof of buy/call/store/clock and stocks persistence across restart. | Operator: run the six steps in `docs/DEPLOY.md` when playing; fill `observed:` lines and check `stocks.dat`. |
| N2 | Screenshots and gallery not captured yet; the PortWatch listing needs the operator's Fluxer verification code from `/api/lab/me`, added at repo root as `.portwatch`, before the form is submitted. | Operator sign-in at `portwatch-vi.xyz/mods/#submit`; payload prepared. |
| N3 | `larp-v1.3.0-windows-FULL\Larp\mods` still holds the older ASI; `VODKA-073\mods` holds the live-tested build. | Operator, only if Larp is used again: run the installer or `deploy.bat --install "…\Larp\mods" --yes`. |
| N4 | The ASI hash is per-link (PE carries a timestamp), not a reproducible build identity; the zip SHA-256 is recorded above and attached to the release. | Record both; no action. |
| N5 | Host API 1.2 migration and Pocket Arsenal spike are out of scope by the locked decision. | Post-release. |

## Rollback

- Git: previous known-good is tag `good-2026-12-16` (`021a07d`); `v1.0.0`
  names the merged result. To undo, revert the merge commit
  (`git revert -m 1 <merge-sha>`) or reset to `good-2026-12-16`.
- Install: `deploy.bat --install` keeps the previous payload under
  `mods\.restoration-backup\<stamp>\`; the player installer backs up previous
  theme files under `themes\branding-backup-<stamp>\` and writes
  `settings.ini.bak`. Rollback steps are in `README.txt` and `docs/DEPLOY.md`.

## Merge and release

`main` merges the stacked branch top with one `--no-ff` merge commit (not a
squash); annotated tag `v1.0.0` on the merged result; push `main` and `v1.0.0`
to `https://github.com/HailLucifer666/Vice-Restoration.git`; GitHub Release
`v1.0.0` with `ViceRestoration-v1.0.0.zip`; PortWatch submission payload
prepared for the operator.

---

## Post-release audit correction — 2026-12-16

A read-only audit of `83934fb..a848d16` found 14 findings. All are fixed on
`fix/v1.0.0-audit-findings` (`127b118`), merged into `main`; tag `v1.0.0` and
the GitHub Release asset were replaced before distribution. The fixes cover
stock overflow/cap math, a `stock_trade.dat` intent journal with load-time
reconciliation, `IEconomyService::ReverseCredit` and saturation-aware counter
restoration, `RNG=0` rejection, accurate Sell refusal messages, docs
control-byte repair with `Docs_HaveNoControlCharacters`, exact documented log
line / env var names behind the brand-guard allowlist, installer backup and
rollback plus `-SkipTheme` without a themes folder, `docs/**` in the addon CI
path filter, and clearer standard-toolchain diagnostics.

Re-run evidence on the final tree:

- `cmake\test.bat` → **217/217 tests passed (2632 checks)**.
- `sh cmake/mutation-probe.sh` → **probes caught: 105, missed: 0**, final
  suite green.
- `cmake\build.bat` → `build\dist\GTAVI-Restoration.asi`, 369,152 bytes,
  SHA-256 `6c88427a44508a3a814490d7f45a1b370e889439bb0918239af92ded6d131f71`.
- `cmake\deploy.bat --self-test` → PASS; `cmake\deploy.bat` stage = dist;
  manifest: ASI `6c88427a…`, `locations.csv` `cc536790…`,
  `catalogue.csv` `f35a1361…`.
- `install.ps1 -SelfTest` → PASS including partial-install rollback and
  `-SkipTheme` without themes.
- `cmake\package.bat` → `build\release\ViceRestoration-v1.0.0.zip`, 453,285
  bytes, SHA-256
  `623ebdec0b14079a896711f264af3071a0892a6f04ded95812877b28a898a337`.
- `dumpbin -exports` / `-dependents` unchanged (3 addon entry points;
  `ViceHook.dll` + `KERNEL32.dll`); legacy `.\build.ps1` 136/136.

Verdict remains **PASS WITH NOTES**; the live six-step two-launch acceptance
(`observed:1`–`observed:6`) is still NOT RUN and remains the operator's next
check.
