# Deploying the Restoration addon

Target: `F:\GTA VI\larp-v1.3.0-windows-FULL\Larp` (LarpCity v1.3.0 under
`F:\GTA VI\GTA VI Xbox Build\GTA6.Xbox.v1.0.2.1-CYBERLEEK`).

## What is installed, and who put it there

Two separate things live in that folder. Knowing which is which is the
difference between debugging the addon and debugging the harness.

| Path | What | Installed by |
|---|---|---|
| `Larp\bin\xinput1_4.dll` | ViceHook's loader — hooks the game so `.asi` plugins load | Kerosene 0.10.2-alpha `larp` zip |
| `Larp\bin\SDL3.dll` | SDL3, so Larp reads PlayStation pads | same zip (`sdl3\SDL3.dll`) |
| `Larp\mods\ViceHook.dll` | the script hook every plugin runs on | same zip |
| `Larp\mods\Kerosene.asi` | the menu itself | same zip |
| `Larp\mods\Kerosene\` | Kerosene's data: lists, themes, locales | same zip |
| `Larp\mods\GTAVI-Restoration.asi` | **our addon** | `cmake\build.bat` then copy |

The Kerosene zip was verified against the publisher's SHA-256 before extraction:

```
09f676c91e06bfd9a51e638588f7f458307cdb94a07adc0d8b2ce0551d1b7c2b  Kerosene-0.10.2-alpha-larp.zip
```

## Install or update the addon

1. Close the game, or leave it open — see step 3.
2. Copy the built file over the old one:
   ```bat
   copy /Y build\dist\GTAVI-Restoration.asi "F:\GTA VI\larp-v1.3.0-windows-FULL\Larp\mods\"
   ```
3. In game, press **Insert**. ViceHook reloads every plugin, ours included. You
   do not have to restart the game while iterating.

## Stage, verify and roll back without touching the game

`cmake\deploy.bat` builds the payload tree and proves it before anything is
copied. Its layout mirrors `Larp\mods`: the ASI at the root, both CSVs under
`Kerosene\addons\com.classicgta.gtavi-restoration\`.

```bat
cmake\deploy.bat                    rem stage into build\stage
cmake\deploy.bat --stage D:\out     rem stage elsewhere
cmake\deploy.bat --self-test        rem disposable-tree checks
```

Staging never deletes a file it did not create, so an existing `garage.dat` in
the destination addon folder survives. The script writes `manifest.txt` with the
three SHA-256s and re-hashes every staged file before reporting success. The
self-test proves that: sentinel kept, repeat staging succeeds, a tampered
payload is caught, and a missing ASI is refused.

A live copy writes outside this project and requires the explicit consent flag:

```bat
cmake\deploy.bat --install "F:\GTA VI\larp-v1.3.0-windows-FULL\Larp" --yes
```

It backs the previous payload up under `.restoration-backup\`, copies the CSVs
first and the ASI last, verifies the copies against the manifest, and restores
the backup on any failure. Until the operator grants that consent, stop at a
verified staging tree.

## Use it

- Open the menu with **F4**. (Under Larp the menu is F4, not F5 — Larp owns
  F5 to F10. Insert is the plugin reload, not the menu.)
- Go to **Addons** and select **Restoration**.
- The page has an About section with a live Status row, a Switches section with
  the master gate and three feature switches, and a Tools section with a
  self-test.
- Press **Self-test** to get a corner message and a `ViceHook.log` line listing
  which game seams are wired. In Phase 0 it reports `ports 0/7` — correct, not a
  bug.

## Confirm it loaded

Look for these lines in `Larp\mods\ViceHook.log` (next to `ViceHook.dll`):

```
addon ...: loaded, 1 page(s)          <- Kerosene accepted the addon
restoration: ViceHook 0.3.2, game build ...
restoration: started, 1 page, 3 subscription(s), events on
restoration: self-test: ports 0/7 wired ...
```

If the addon is missing from the Addons page, the log says why — Kerosene
documents each message in `docs/ADDONS.md`. The three that matter:

| Log says | Meaning |
|---|---|
| nothing at all | The `.asi` is not next to `Kerosene.asi`, or the game has not been restarted / Insert not pressed |
| `rejected` | The addon `id` clashes, or the ABI is one this Kerosene does not speak |
| `kerosene_addon_init returned N` | Our `init` refused: read the reason in the same log |

## Uninstall

```bat
del "F:\GTA VI\larp-v1.3.0-windows-FULL\Larp\mods\GTAVI-Restoration.asi"
```

To remove saved switch values too, delete
`Larp\mods\Kerosene\addons\com.classicgta.gtavi-restoration\`.

To remove Kerosene and ViceHook entirely, delete `Larp\bin\xinput1_4.dll`,
`Larp\bin\SDL3.dll` and the `Larp\mods` folder. Nothing else was touched — the
install was purely additive, verified before copying: `bin` had no
`xinput1_4.dll` and no `SDL3.dll`, and there was no `mods` folder at all.

## Reading the game's own log

`Larp\logs\play.log` is Larp's, not the addon's. It is where to look for frame
pacing, stalls and crashes of the emulator itself. Our lines go to
`ViceHook.log`.
