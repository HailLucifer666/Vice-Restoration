# Vice Restoration branding

The F4 menu is Kerosene's, so its header, palette and backgrounds can only be
changed where Kerosene supports it: a theme file plus images under
`mods\Kerosene\themes\`. This folder is that theme, drawn from scratch so the
menu does not read as stock Kerosene.

| File | Purpose |
| --- | --- |
| `vice_neon.ini` | the theme: palette, sizes, and every image slot pointed at our art |
| `vice_neon\banner.png` | 2560x674 header: Miami sunset grid, VICE RESTORATION wordmark |
| `vice_neon\logo.png` | VR monogram, replaces the host's logo in the banner slot |
| `vice_neon\background.png` | darkened grid behind the menu rows (35% opacity) |
| `vice_neon\selection.png` | pink-to-cyan selected-row highlight |
| `vice_neon\description.png`, `vice_neon\footer.png` | dark strips behind the description and key hints |
| `make-branding.ps1` | regenerates all six PNGs after a name or palette change |
| `install-branding.ps1` | installs the pack and preselects it, with backups |

The theme explicitly turns off every remaining host mark: `show_site = 0`,
`show_version = 0`, `page_title_images = 0`, and `logo_image` points at our
monogram. That is what removes the Kerosene logo, `kerosene.gg`, its version
string and its stylised page-title art.

## Install

Close the game first; the script refuses a locked `Kerosene.asi` because the
menu writes `settings.ini` while it runs.

```powershell
# Vodka
powershell -ExecutionPolicy Bypass -File branding\install-branding.ps1 "F:\GTA VI\VODKA-073\mods"
# Larp
powershell -ExecutionPolicy Bypass -File branding\install-branding.ps1 "F:\GTA VI\larp-v1.3.0-windows-FULL\Larp\mods"
```

It copies `vice_neon.ini` and `vice_neon\` into `Kerosene\themes\`, hash-verifies
every copy, backs up any previous pack under `themes\branding-backup-<stamp>\`,
then writes `theme_file = vice_neon.ini` and `holiday_2026=1` into
`Kerosene\settings.ini` (previous file kept as `settings.ini.bak`).

`holiday_2026=1` is required on Kerosene 0.10.2: its settings loader forces the
built-in Christmas accent when that key is absent, *after* reading
`theme_file`, so a fresh install silently falls back to Kerosene's own banner
and palette. Kerosene writes that key when its own settings are saved; the
installer now writes it up front.

The addon page itself is named by the ASI (`src/addon_core.cpp` `kName` and
`src/kerosene/pages.h` `kPageTitle`), both **Vice Restoration**; no theme can
rename those.

## Activate

The next launch should open already branded. If the header still looks stock,
pick it once: **Menu Settings → Accent Color → Vice Neon** (use **Reload
Themes** if it is not listed). `theme_file` is an internal Kerosene key, so the
in-game picker is the documented fallback; a screenshot, not the script's exit
code, is the proof.

While the theme is selected, saving `vice_neon.ini` or any PNG re-applies it
within a second, so art can be tuned with the game running.

## Rollback

Delete `Kerosene\themes\vice_neon.ini` and `Kerosene\themes\vice_neon\`, then
restore `Kerosene\settings.ini.bak`. A previous pack (including the old
single-file banner, if one was installed) is in `branding-backup-<stamp>\`.
Kerosene's own `banner.png` is never touched.

## Regenerate the art

```powershell
powershell -ExecutionPolicy Bypass -File branding\make-branding.ps1
```

The PNGs are committed, so a normal install never needs this. Re-run it after a
name or palette change, inspect the banner, and commit both the script and its
output.

## After a Kerosene update

An update that replaces `themes\` removes the pack, and a replaced
`settings.ini` forgets `theme_file`. Re-run the installer. The pack lives in
git so it can always be restored.
