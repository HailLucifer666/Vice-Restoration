# Deploying the Restoration addon

Target: `F:\GTA VI\larp-v1.3.0-windows-FULL\Larp` (LarpCity v1.3.0 under
`F:\GTA VI\GTA VI Xbox Build\GTA6.Xbox.v1.0.2.1-CYBERLEEK`). The same addon
also runs under Vodka at `F:\GTA VI\VODKA-073\mods`; every command below takes
the `mods` folder that holds your menu host's `.asi` and `ViceHook.dll`.

`<host>` in the paths below is the menu host's own folder inside `mods` — the
folder holding its `addons\` and `themes\` trees.

## What is installed, and who put it there

Two separate things live in that folder. Knowing which is which is the
difference between debugging the addon and debugging the harness.

| Path | What | Installed by |
|---|---|---|
| `Larp\bin\xinput1_4.dll` | ViceHook's loader — hooks the game so `.asi` plugins load | menu host 0.10.2-alpha `larp` zip |
| `Larp\bin\SDL3.dll` | SDL3, so Larp reads PlayStation pads | same zip (`sdl3\SDL3.dll`) |
| `Larp\mods\ViceHook.dll` | the script hook every plugin runs on | same zip |
| `Larp\mods\<host>.asi` | the menu host itself | same zip |
| `Larp\mods\<host>\` | the menu host's data: lists, themes, locales | same zip |
| `Larp\mods\GTAVI-Restoration.asi` | **our addon** | `cmake\build.bat` then copy |

The menu host zip was verified against the publisher's SHA-256 before extraction:

```
09f676c91e06bfd9a51e638588f7f458307cdb94a07adc0d8b2ce0551d1b7c2b  <host>-0.10.2-alpha-larp.zip
```

## Install or update the addon

1. Close the game: the ASI is locked while it runs, so a live install fails and
   rolls back. Build first:
   ```bat
   cmake\build.bat
   ```
2. Stage, then install with the script (it copies the ASI **and** both CSVs and
   verifies the three SHA-256s):
   ```bat
   cmake\deploy.bat
   cmake\deploy.bat --install "F:\GTA VI\larp-v1.3.0-windows-FULL\Larp\mods" --yes
   ```
   The argument is `Larp\mods`, the `mods` folder that holds the menu host's
   `.asi` and `ViceHook.dll`. Passing the Larp root lands the ASI where
   ViceHook never looks; the script now refuses a folder without either file.
   A manual copy needs all three files (replace `<host>` with the menu host's
   folder name inside `mods`):
   ```bat
   copy /Y build\dist\GTAVI-Restoration.asi "F:\GTA VI\larp-v1.3.0-windows-FULL\Larp\mods\"
   copy /Y data\leonida\locations.csv "F:\GTA VI\larp-v1.3.0-windows-FULL\Larp\mods\<host>\addons\com.classicgta.gtavi-restoration\"
   copy /Y data\leonida\catalogue.csv "F:\GTA VI\larp-v1.3.0-windows-FULL\Larp\mods\<host>\addons\com.classicgta.gtavi-restoration\"
   ```
   The ASI alone starts, but the garage and shop are disabled without the CSVs.
3. In game, press **Insert**. ViceHook reloads every plugin, ours included. That
   is for iterating on plugin code without a restart; the launch the acceptance
   run certifies is a normal start with no Insert.

## Install the Vice Neon menu theme

The F4 header, palette and backgrounds belong to the menu host, so they are
replaced by a theme pack that lives in this repo under `branding\`. Close the
game: the script refuses while the menu host's `.asi` is locked, because the
menu writes `settings.ini` at runtime.

```powershell
powershell -ExecutionPolicy Bypass -File branding\install-branding.ps1 "F:\GTA VI\VODKA-073\mods"
powershell -ExecutionPolicy Bypass -File branding\install-branding.ps1 "F:\GTA VI\larp-v1.3.0-windows-FULL\Larp\mods"
```

It installs `<host>\themes\vice_neon.ini` plus `themes\vice_neon\` (six
hash-verified PNGs), backs up any previous pack, and writes
`theme_file = vice_neon.ini` into `<host>\settings.ini` (backup
`settings.ini.bak`). The theme sets `show_site = 0`, `show_version = 0`,
`page_title_images = 0` and its own `logo_image`, so the host logo, URL,
version and stock title art do not print.

Verify in game, not from the script's exit code: F4 must open with the
**VICE RESTORATION** banner and no host mark; Addons must list **Vice
Restoration**. If the header is still stock, pick it once under **Menu Settings
→ Accent Color → Vice Neon** (Reload Themes if unlisted). Rollback: restore
`settings.ini.bak`, delete `themes\vice_neon.ini` and `themes\vice_neon\`.
A menu host update that replaces `themes\` wipes the pack; re-run the installer.

## Stage, verify and roll back without touching the game

`cmake\deploy.bat` hashes the sources, copies them, then proves the copy still
matches those hashes. It refuses an ASI older than `src/` or `data/`, so build
first. Its layout mirrors `Larp\mods`: the ASI at the root, both CSVs under
`<host>\addons\com.classicgta.gtavi-restoration\`.

```bat
cmake\deploy.bat                    rem stage into build\stage
cmake\deploy.bat --stage D:\out     rem stage elsewhere
cmake\deploy.bat --self-test        rem disposable-tree checks
```

`--allow-stale` disables the ASI-older-than-`src/` check. It exists for a
deliberate deploy of an old build; using it hides exactly the mistake the check
is there for, so it is not for normal use.

Staging never deletes a file it did not create, so an existing `garage.dat` in
the destination addon folder survives. The script writes `manifest.txt` with the
three SHA-256s and re-hashes every staged file before reporting success. The
self-test proves that: sentinel kept, repeat staging succeeds, a tampered
payload is caught, a missing ASI is refused, a wrong install root (including a
folder with only one of the two host files) is refused, and a failed install
removes the files it created — the directories it made may remain.

A live copy writes outside this project and requires the explicit consent flag:

```bat
cmake\deploy.bat --install "F:\GTA VI\larp-v1.3.0-windows-FULL\Larp\mods" --yes
```

It backs the previous payload up under `.restoration-backup\`, copies the CSVs
first and the ASI last, verifies the copies against the manifest, and restores
the backup on any failure. Until the operator grants that consent, stop at a
verified staging tree.

## Use it

- Open the menu with **F4**. (Under Larp the menu is F4, not F5 — Larp owns
  F5 to F10. Insert is the plugin reload, not the menu.)
- Go to **Addons** and select **Vice Restoration**.
- The page has About, Switches, Actions, World, Garages, Blackjack, Stocks,
  Mod Wallet and Diagnostics sections.
- Press **Self-test** to get a corner message and a `ViceHook.log` line listing
  which game seams are wired. It reports `ports 6/8`: player, vehicle, world,
  notify, persistence and economy are wired; weapon and blip are not (see the
  blocked table above).

## Confirm it loaded

Look for these lines in `Larp\mods\ViceHook.log` (next to `ViceHook.dll`):

```
addon ...: loaded, 1 page(s)          <- the menu host accepted the addon
restoration: data folder ...; wallet fresh (no wallet.dat yet)   <- first launch
restoration: data folder ...; wallet loaded                      <- later launches
restoration: property data ...: 3 locations; garages enabled
restoration: catalogue ...: 12 models for sale (...)
restoration: garage ledger fresh (ok); owned 0, stored 0, rejected 0
restoration: started, 1 page, 3 subscription(s), events on
```

A line saying `garages disabled` or `property data ... cannot open` means the two
CSVs did not reach the addon folder; copy them with `cmake\deploy.bat`, not the
ASI alone.

If the addon is missing from the Addons page, the log says why — the menu host
documents each message in its addons docs. The three that matter:

| Log says | Meaning |
|---|---|
| nothing at all | The `.asi` is not next to the menu host's `.asi`, or the game has not been restarted / Insert not pressed |
| `rejected` | The addon `id` clashes, or the ABI is one this host does not speak |
| `kerosene_addon_init returned N` | Our `init` refused: read the reason in the same log |

## Uninstall

```bat
del "F:\GTA VI\larp-v1.3.0-windows-FULL\Larp\mods\GTAVI-Restoration.asi"
```

To remove saved switch values too, delete
`Larp\mods\<host>\addons\com.classicgta.gtavi-restoration\`.

To remove the menu host and ViceHook entirely, delete `Larp\bin\xinput1_4.dll`,
`Larp\bin\SDL3.dll` and the `Larp\mods` folder. Nothing else was touched — the
install was purely additive, verified before copying: `bin` had no
`xinput1_4.dll` and no `SDL3.dll`, and there was no `mods` folder at all.

## Reading the game's own log

`Larp\logs\play.log` is Larp's, not the addon's. It is where to look for frame
pacing, stalls and crashes of the emulator itself. Our lines go to
`ViceHook.log`.

## Two-launch acceptance (the release test)

Run only from a candidate whose staging tree passed `cmake\deploy.bat
--self-test`. The expected trace below is computed from `data/leonida/*.csv`,
not copied from a previous run. For the first acceptance run, install with the
game closed and start it normally: do not use Insert, so the run starts from a
clean process.

1. **Fresh wallet.** F4 → Addons → Vice Restoration. The log must show
   `garage ledger fresh (ok)`, `property data ...: 3 locations`,
   `catalogue ...: 12 models for sale`. Press *Add $100,000 To Wallet* once; the
   balance row reads `$100000` (the row prints the number without separators).
2. **Buy.** Banner Parking Garage ($30,000) leaves $70,000. Then Futo ($9,000)
   leaves **$61,000**. Read the Futo price off the list, not off this page.
3. **Call.** On a street, *Call Personal Vehicle*: one Futo, nose along the road
   (the node's heading), not facing you. Call again → "already out", no second
   car.
4. **Store.** Park more than 40 m from Banner, exit, *Store* → refused. Park
   inside; store while seated → refused; exit and store → stored.
5. **Clock.** *Set Morning (07:00)* logs `clock set to 07:00`; *Set Sunset
   (19:00)* logs `clock set to 19:00`. Six wired ports is not evidence of this;
   the log line is.
6. **Second launch.** Quit completely. Relaunch. The log must read
   `garage ledger loaded (ok); owned 1, stored 1`. Wallet still **$61,000**.
   Call again: one Futo, balance unchanged; store it.

Record one line per step in `one-shot-work/PROGRESS.md`:

```
observed:1 <log excerpt>
observed:2 balance after each purchase
observed:3 the model and the direction it faced
observed:4 the refusal text, then the successful store
observed:5 the two clock lines
observed:6 the second-launch ledger line and balance
```

A step with no `observed:` line leaves the candidate unverified; write that down
with the candidate hash instead of a summary.
