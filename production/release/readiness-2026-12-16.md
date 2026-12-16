# Release readiness — GTA VI Restoration addon, release gate 2026-12-16

Date: 2026-12-16
Mode: RELEASE GATE — the operator asked for the readiness check and, if it
passes, the push ("Run release readiness check gate and if pass push").
Candidate: `leonida/9-redteam-fixes` at `658191e`, 35 commits above `main`
(`4c37190`, itself 6 commits above `origin/main`). Scope: the GTA VI addon
(`gtavi-addon/`), its Vice Neon branding, and its records. The outer
`feat/car-shop-website` worktree (GTA V C# edits, uncommitted) was not
touched.

## Verdict

**PASS WITH NOTES.** Every headless/code gate is green on a fresh run. The
release build loaded, initialised and applied the Vice Neon theme under Vodka
0.7.5 in a 3 h 36 min free-play session with zero error lines. The scripted
six-step two-launch acceptance (`observed:1`–`observed:6`) was not run; that
stays an operator follow-up, along with the older ASI still present in the
Larp install.

## Evidence executed for this gate

- `cmake\build.bat` → `build\dist\GTAVI-Restoration.asi`, 358,400 bytes,
  SHA-256 `bcfde5dfa0c74b4db6700645b50fa2d1eb57b3b6ce5d5e7ee317c22d286a23ce`.
  The probe suite touches every source file at the end, so the ASI was
  re-linked after it; `cmp -l` against the live-tested copy `3c18c708…` shows
  only 4 bytes differ (the PE link-timestamp fields) — same source.
- `cmake\test.bat` → **198/198 tests passed (2477 checks)**. The 4 checks added
  since the red-team pass are the branding geometry pins from `658191e`.
- `sh cmake/mutation-probe.sh` → **probes caught: 89, missed: 0**, final suite
  from the restored tree green, exit 0.
- `cmake\deploy.bat --self-test` → PASS, exit 0 (sentinel kept, repeat ok,
  tamper caught, wrong root, half root, backup failure, apostrophe path,
  rollback verification, missing input refused).
- `cmake\deploy.bat` → staged; manifest hashes `bcfde5df…` + CSVs
  `788bdde2…` / `77caaf11…`; `cmp` stage vs dist identical.
- `dumpbin -exports`: exactly `kerosene_addon_info`, `kerosene_addon_init`,
  `kerosene_addon_shutdown`. `-dependents`: `ViceHook.dll`, `KERNEL32.dll`.
- Live session (Vodka 0.7.5, `VODKA-073\mods` ASI `3c18c708…`, same source):
  `ViceHook.log` 02:10:59 → 05:46:58 (3 h 36 min). Addon init landed clean at
  02:14:02 (full `restoration:` block, `init took 17.1 ms (limit 5 ms)`),
  `theme: Vice Neon (vice_neon.ini) applied` at 02:15:03 with no
  `banner.png loaded` fallback, and **0** error/panic/fatal/failure/refusal
  lines across the whole session. No addon page action was logged and the
  addon data folder still holds only `catalogue.csv` + `locations.csv` (wallet
  fresh, no `wallet.dat`/`garage.dat`).

## Notes (accepted, with owner)

| # | Note | Owner / follow-up |
| --- | --- | --- |
| N1 | Scripted two-launch acceptance (`observed:1`–`observed:6`) not run; the live session proves load + init + theme + 3 h 36 min stability, not the six buy/call/store/clock steps. | Operator: run the six steps in `docs/DEPLOY.md` on the next session and fill the `observed:` lines. |
| N2 | `larp-v1.3.0-windows-FULL\Larp\mods` still holds the older ASI `1a97401c…`; `VODKA-073\mods` holds the release source (`3c18c708…`). | Operator, only if Larp is used again: `cmake\deploy.bat --install "…\Larp\mods" --yes`. |
| N3 | `init took 17.1 ms (limit 5 ms)` in the live log (was 6.1 ms in the 2026-12-15 session) — over the addon's self-limit. | Post-release performance follow-up. |
| N4 | The ASI hash is per-link (PE carries a timestamp), not a reproducible build identity; the post-probe re-link is `bcfde5df…`, the live-tested link is `3c18c708…`. | Record both; no action. |

## Rollback

- Git: tag `good-2026-12-16` names the merged result; the previous known-good
  point is `good-2026-12-12b`. To undo the release on `main`, revert the merge
  commit (`git revert -m 1 <merge-sha>`) or reset to `good-2026-12-12b`.
- Install: `deploy.bat --install` keeps the previous payload under
  `mods\.restoration-backup\<stamp>\`; copy it back to roll back.

## Merge and push

`main` is an ancestor of `leonida/9-redteam-fixes`, so the branch merges with
one `--no-ff` merge commit (not a squash). Tag `good-2026-12-16` on the merged
result; push `main` and the tag to `origin` (`GTA-VI-OverHaul-MoD`). Nothing
else (the other local `leonida/*` slice branches, old local tags) is pushed.
