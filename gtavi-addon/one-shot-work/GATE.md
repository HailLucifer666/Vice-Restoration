# GATE — release readiness (red-team hardening pass)

Date: 2026-12-15; release re-check and push: 2026-12-16
Branch: `leonida/9-redteam-fixes`, based on `leonida/8-gate-fixes` at `937caf4`.
Previous gate record archived at `one-shot-work/archive/GATE-2026-12-12.md`.

**Verdict: PASS WITH NOTES — every headless/code gate is green; a 3 h 36 min
live session on Vodka 0.7.5 ran clean with the Vice Neon theme applied; the
scripted two-launch acceptance (`observed:1`–`observed:6`) has not been run.**

| # | Item | Result | Evidence |
|---|---|---|---|
| G1 | Deliverable files exist | PASS | `src/kerosene/delivery.{h,cpp}`, `src/addon_core.cpp`, `src/features/garage.cpp`, `src/features/wallet.cpp`, `src/features/blackjack.cpp`, `src/features/stocks.cpp`, `src/data/*`, `src/game/*`, `cmake/deploy.bat`, tests; ASI = 358,400 bytes |
| G2 | Release build succeeds | PASS | `cmake\build.bat` → `build\dist\GTAVI-Restoration.asi` |
| G3 | Headless test suite | PASS | `cmake\test.bat` → **198/198 tests passed (2477 checks)** |
| G4 | Mutation probes | PASS | `sh cmake/mutation-probe.sh` → **probes caught: 89, missed: 0**, final suite green |
| G5 | Deploy self-test | PASS | `cmake\deploy.bat --self-test` exit 0: sentinel kept, repeat ok, tamper caught, wrong root, half root, backup failure, apostrophe path, rollback verification, missing input refused |
| G6 | Exports | PASS | `dumpbin -exports`: exactly `kerosene_addon_info`, `kerosene_addon_init`, `kerosene_addon_shutdown` |
| G7 | Dependents | PASS | `dumpbin -dependents`: exactly `ViceHook.dll`, `KERNEL32.dll` |
| G8 | Staged artefact matches build | PASS | `cmake\deploy.bat` staged manifest and files match `build\dist` byte for byte (`cmp` identical) |
| G9 | Live two-launch acceptance | **PARTIAL** | 2026-12-16 live session under Vodka 0.7.5 (release ASI `3c18c708…` in VODKA-073): 02:10:59→05:46:58 (3 h 36 min), init clean at 02:14:02, `theme: Vice Neon (vice_neon.ini) applied` at 02:15:03, 0 error lines; no addon page action logged, so `observed:1`–`observed:6` stay empty |
| G10 | Merge / tag / push | **DONE** 2026-12-16 | `main` merged with `leonida/9-redteam-fixes` (merge commit, not squash), tag `good-2026-12-16`, pushed `main` + tag to `origin` on the operator's go-ahead |

## Artefacts

| File | SHA-256 |
| --- | --- |
| `build\dist\GTAVI-Restoration.asi` (post-probe re-link, 2026-12-16) | `bcfde5dfa0c74b4db6700645b50fa2d1eb57b3b6ce5d5e7ee317c22d286a23ce` |
| `build\dist\GTAVI-Restoration.asi` (live-tested link, 2026-12-15) | `3c18c708ddc39a3b4a6a1440b58c409c8b347eeba2f6a8e349c60d67d1027455` |
| `locations.csv` | `788bdde254d94f8a8d92898b65f523f66ec0fdf332b01336037d8dd84dd0de67` |
| `catalogue.csv` | `77caaf11a3abb49e3ca9998a03c7b463b272617ee38e622f11480cbe65e30de6` |

The ASI hash is per-link (the PE carries a timestamp), not a reproducible
build identity; the two ASI hashes differ in 4 timestamp bytes only (same
source). Exports and dependents were read from the current built file.

## Red-team findings disposed

| # | Finding | Disposition |
|---|---|---|
| 1 | Blackjack OOB write | Fixed: `Hand::AddCard` bounds 12 cards; `DrawInto` used everywhere; canary/bound test + probe; dealer natural ordering tested |
| 2 | Worker/UI delivery race and teardown | Fixed: UI prepare/reserve → worker wait/spawn → UI tick commit with generation + token guard; queued-job fake and race/re-init/teardown/shutdown tests |
| 3 | Wallet lifetime counters exceed parser ceiling | Fixed: SPENT/EARNED saturate at `kMaxBalance`; `Save` validates all fields; past-ceiling tests |
| 4 | Silent Credit failures lose payouts/shares | Fixed: `CreditResult`; blackjack holds unsettled win for retry; stock sale keeps shares; messages surface failure; tests |
| 5 | Refund cleanup can mint money repeatedly | Fixed: terminal `STATE=REFUNDED` intent, blocked flag when neither terminal write nor delete succeeds, claim-refund block; `fail_remove`/`fail_refund` tests |
| 6 | Re-init/hot reload breaks delivery | Fixed: catalog clears on reload/missing file; teardown unsubscribes through old API, resets handle table, Init swaps API after teardown; same-fake re-init tests |
| 7 | Dead/recycled handle store/reconciliation | Fixed: alive-model checks before position/commit; release-slot-only seam; delete after committed store; save-current validation; tests |
| 8 | Live acceptance and records unproven | Records updated with real counts/hashes; live acceptance remains **NOT RUN** pending operator |
| 9 | Build/native safety, stack buffers, parser bounds | Fixed: pinned 1.0.2.1 build gate and no-services refusal; `nativeExists`/null-result guard; heap buffers for all three loaders; strict file/line/category bounds; 47-byte token cap; tests/probes |
| 10 | Dealer natural rule + `SetMaxWantedLevel` no-op | Fixed: `ResolveOutcome` resolves naturals before totals; adapter calls `PLAYER::SET_MAX_WANTED_LEVEL`; tests |
| 11 | Save Current accepts unknown/duplicate models | Fixed: requires `ModelKnown`; rejects duplicate models; menu copy no longer says Clone; tests |
| 12 | Tests give false confidence and docs disagree | Fixed: queued-job fake, active-subscription/handle counters, real integration/re-init tests; README/contract/PROGRESS/GATE now agree at 198/2477/89 |
| 13 | Deploy rollback can lose old payload; quoting | Fixed: back up before touching destination, fail closed on backup errors, environment-passed PowerShell paths, per-file rollback hash verification; self-tests for blocked backup, apostrophe path, rollback |

## Not covered / remaining

- **Live finding, fixed 2026-12-16:** Kerosene 0.10.2 forces its built-in
  Christmas accent whenever `holiday_2026` is absent from `settings.ini`, after
  it reads `theme_file`; the first live launch therefore showed Kerosene's own
  banner/palette. `branding\install-branding.ps1` now writes `holiday_2026=1`
  alongside `theme_file`, the flag is set in both Vodka and Larp installs, and
  `Branding_ThemeReferencesExist` pins the installer line.
- Live game behaviour: `WaitForModel`/`spawnVehicle`, road-node heading, handle
  recycling across deaths, Kerosene worker stack and job cancellation remain
  live facts. The two-launch acceptance is the instrument.
- Installs: `F:\GTA VI\VODKA-073\mods` holds the release source (ASI
  `3c18c708…`, the live-tested link); `F:\GTA VI\larp-v1.3.0-windows-FULL\Larp\mods`
  still holds the older `1a97401c…` ASI. Not changed by this gate.
- Merge to `main`, tag `good-2026-12-16` and push to `origin` were done on
  2026-12-16 on the operator's go-ahead ("Run release readiness check gate and
  if pass push"). Verified note: `git push` included the 6 earlier `main`
  commits that had never been pushed.

## Release re-check — 2026-12-16

Executed on `658191e` (tree unchanged since the red-team pass; the probe suite
touches all sources, so the ASI was re-linked before staging):

- `cmake\build.bat` → `build\dist\GTAVI-Restoration.asi`, 358,400 bytes,
  `bcfde5df…6a23ce`. `cmp -l` against the live-tested `3c18c708…` copy shows
  4 bytes differ (PE link-timestamp fields only; same source).
- `cmake\test.bat` → **198/198 tests passed (2477 checks)** (4 branding
  geometry checks added by `658191e`).
- `sh cmake/mutation-probe.sh` → **probes caught: 89, missed: 0**, final suite
  green, exit 0.
- `cmake\deploy.bat --self-test` → PASS, exit 0. `cmake\deploy.bat` → staged,
  manifest `bcfde5df…` + CSVs; `cmp` stage vs dist identical.
- `dumpbin -exports` = exactly `kerosene_addon_info` / `kerosene_addon_init` /
  `kerosene_addon_shutdown`; `-dependents` = `ViceHook.dll`, `KERNEL32.dll`.
- Live session (Vodka 0.7.5, `VODKA-073\mods` ASI `3c18c708…`): 02:10:59 →
  05:46:58 (3 h 36 min). Init clean at 02:14:02; `theme: Vice Neon
  (vice_neon.ini) applied` at 02:15:03, no `banner.png loaded` fallback;
  0 error/panic/fatal/failure lines. No addon page action was logged
  (`observed:1`–`observed:6` stay empty).

---

## v1.0.0 launch and reliability gate — 2026-12-16

Stacked branches off `docs/vice-restoration-readme` (`83934fb`): repo rename and
brand-neutral docs (`slice0`/`slice1`), version 1.0.0 + CHANGELOG (`slice2`),
stocks portfolio persistence (`slice3`), player installer + release zip
(`slice4`), addon CI + toolchain detection (`slice5`), records (`slice6`).
The live six-step two-launch acceptance remains **NOT RUN**; `observed:1`–`observed:6`
above stay empty until the operator plays.

| Check | Result | Evidence |
|---|---|---|
| Headless tests | PASS | `cmake\test.bat` → **206/206 tests passed (2563 checks)** |
| Mutation probes | PASS | `sh cmake/mutation-probe.sh` → **probes caught: 99, missed: 0**, final suite green (exit 0). A prior full run hit two transient Windows `LNK1104` link locks; both probes were re-run and caught, then the full suite re-ran 99/0. |
| Release build | PASS | `cmake\build.bat` → `build\dist\GTAVI-Restoration.asi`, 362,496 bytes, SHA-256 `4821584706d12a4be3347c8c7baeb9bc7272573802037ee35275ef557c02ba7f` |
| Deploy self-test and stage | PASS | `cmake\deploy.bat --self-test` PASS; `cmake\deploy.bat` staged; manifest: ASI `4821584706d12a4be3347c8c7baeb9bc7272573802037ee35275ef557c02ba7f`, `locations.csv` `ef01241de696fe373d269852182bb1f90f6a01de0367daa97be24a6dd0b5e501`, `catalogue.csv` `ab3e4051fe4a696c1014b475d2fb963d51c610a970abd73c0c8f8262973c3d68`; stage and dist hashes identical |
| Installer | PASS | `install.ps1 -SelfTest` PASS; from unzipped final zip PASS; manual install against a copy of `F:\GTA VI\VODKA-073\mods` PASS (copy + hashes, theme settings; original untouched) |
| Release zip | PASS | `cmake\package.bat` → `build\release\ViceRestoration-v1.0.0.zip`, 449,541 bytes, SHA-256 `59a76f67197997c909b31e2be85d2167be0ca638d00a417d4ed39c0e84568154` |
| Exports / dependents | PASS | `dumpbin -exports`: exactly `kerosene_addon_info`, `kerosene_addon_init`, `kerosene_addon_shutdown`; `-dependents`: `ViceHook.dll`, `KERNEL32.dll` |
| Brand guard | PASS | `Docs_HaveNoHostBrand` and the page item checks green; `grep -ri kerosene` over the user-facing docs set returns nothing |
| Legacy C# suite | PASS | `.\build.ps1` → **136 passed, 0 failed** |
| Addon CI | PASS | `.github/workflows/addon.yml` run `49801767935` on `v1/slice5-addon-ci`: tests, build, deploy self-test, installer self-test all green |
| Merge / tag / push / release | after this record | one `--no-ff` merge into `main`, annotated tag `v1.0.0`, push `main` + tag to `https://github.com/HailLucifer666/Vice-Restoration.git`, GitHub Release with the zip |

---

## Post-release audit fixes — 2026-12-16

A read-only audit of `83934fb..a848d16` found 14 findings; all fixed and the
build replaced before v1.0.0 was distributed. Fixes: stock overflow/cap math
(64-bit cost/proceeds/portfolio), `stock_trade.dat` intent journal with
load-time reconciliation, `IEconomyService::ReverseCredit` and saturation-aware
counter reversal, `RNG=0` rejected, accurate Sell refusal text, README and
contract control-byte corruption removed and guarded by
`Docs_HaveNoControlCharacters`, the exact `kerosene_addon_init` log line and
`GTAVI_KEROSENE_LOCATIONS` variable documented behind the brand-guard
allowlist, installer backup/rollback and `-SkipTheme` without a `themes`
folder, `docs/**` in the addon CI path filter, and clearer standard-toolchain
diagnostics.

Final tree evidence (`fix/v1.0.0-audit-findings` `127b118`, merged into `main`):
- `cmake\test.bat` → **217/217 tests (2632 checks)**
- `sh cmake/mutation-probe.sh` → **105/105 probes caught, 0 missed**
- `cmake\build.bat` → ASI 369,152 bytes, SHA-256
  `6c88427a44508a3a814490d7f45a1b370e889439bb0918239af92ded6d131f71`
- `cmake\deploy.bat --self-test` PASS; stage = dist; manifest: ASI `6c88427a…`,
  `locations.csv` `cc536790…`, `catalogue.csv` `f35a1361…`
- `install.ps1 -SelfTest` PASS (adds partial-install rollback and
  SkipTheme-without-themes cases)
- `cmake\package.bat` → `ViceRestoration-v1.0.0.zip`, 453,285 bytes, SHA-256
  `623ebdec0b14079a896711f264af3071a0892a6f04ded95812877b28a898a337`
- `dumpbin` unchanged: 3 exports, `ViceHook.dll` + `KERNEL32.dll`
- `.\build.ps1` (C#) 136/136; addon CI on main/tag re-verified after push

The earlier v1.0.0 gate row hashes are superseded by this section; tag `v1.0.0`
was replaced. **Live six-step acceptance remains NOT RUN.**
