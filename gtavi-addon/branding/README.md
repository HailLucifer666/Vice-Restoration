# Vice Restoration branding

The F4 menu belongs to the menu host, so its header, palette and backgrounds
can only be changed where the host supports it: a theme file plus images under
`mods\<host>\themes\`. This folder is that theme, drawn from scratch so the
menu does not read as the host's stock look.

| File | Purpose |
| --- | --- |
| `vice_neon.ini` | the theme: palette, sizes, and every image slot pointed at our art |
| `vice_neon\banner.png` | 2560x492 header scene (about the 5.2:1 the menu header shows): Miami sunset grid, no text |
| `vice_neon\logo.png` | VICE RESTORATION wordmark lockup, drawn centred in the header slot (70% of header height) |
| `vice_neon\background.png` | darkened grid behind the menu rows (35% opacity) |
| `vice_neon\selection.png` | pink-to-cyan selected-row highlight |
| `vice_neon\description.png`, `vice_neon\footer.png` | dark strips behind the description and key hints |
| `make-branding.ps1` | regenerates all six PNGs after a name or palette change |
| `install-branding.ps1` | installs the pack and preselects it, with backups |

The theme explicitly turns off every remaining host mark: `show_site = 0`,
`show_version = 0`, `page_title_images = 0`, and `logo_image` points at our
wordmark lockup. That is what removes the host logo, its site URL, its
version string and its stylised page-title art.

Header layout note: the menu host stretches `banner_image` across the full menu
width (menu 0.25 of window width by default, header 0.088 of window height:
about 5.2:1 on 16:9) and then draws `logo_image` **centred** at 70% of the
header height. All text must live in `logo_image`, never in `banner_image`, or
the two marks print over each other — the original VR monogram sat on top of
the banner's wordmark for exactly that reason. The banner scene is drawn at
the header's real aspect so the sun stays round instead of showing as an oval.

## Install

Close the game first; the script refuses a locked menu host `.asi` because the
menu writes `settings.ini` while it runs.

```powershell
# Vodka
powershell -ExecutionPolicy Bypass -File branding\install-branding.ps1 "F:\GTA VI\VODKA-073\mods"
# Larp
powershell -ExecutionPolicy Bypass -File branding\install-branding.ps1 "F:\GTA VI\larp-v1.3.0-windows-FULL\Larp\mods"
```

It copies `vice_neon.ini` and `vice_neon\` into `<host>\themes\`, hash-verifies
every copy, backs up any previous pack under `themes\branding-backup-<stamp>\`,
then writes `theme_file = vice_neon.ini` and `holiday_2026=1` into
`<host>\settings.ini` (previous file kept as `settings.ini.bak`).

`holiday_2026=1` is required on menu host 0.10.2: its settings loader forces the
built-in Christmas accent when that key is absent, *after* reading
`theme_file`, so a fresh install silently falls back to the host's own banner
and palette. The host writes that key when its own settings are saved; the
installer now writes it up front.

The addon page itself is named by the ASI (`kName` in `src/addon_core.cpp` and
`kPageTitle` in the page layout header), both **Vice Restoration**; no theme
can rename those.

## Activate

The next launch should open already branded. If the header still looks stock,
pick it once: **Menu Settings → Accent Color → Vice Neon** (use **Reload
Themes** if it is not listed). `theme_file` is an internal host key, so the
in-game picker is the documented fallback; a screenshot, not the script's exit
code, is the proof.

While the theme is selected, saving `vice_neon.ini` or any PNG re-applies it
within a second, so art can be tuned with the game running.

## Rollback

Delete `<host>\themes\vice_neon.ini` and `<host>\themes\vice_neon\`, then
restore `<host>\settings.ini.bak`. A previous pack (including the old
single-file banner, if one was installed) is in `branding-backup-<stamp>\`.
The host's own `banner.png` is never touched.

## Regenerate the art

```powershell
powershell -ExecutionPolicy Bypass -File branding\make-branding.ps1
```

The PNGs are committed, so a normal install never needs this. Re-run it after a
name or palette change, inspect the banner, and commit both the script and its
output.

## After a menu host update

An update that replaces `themes\` removes the pack, and a replaced
`settings.ini` forgets `theme_file`. Re-run the installer. The pack lives in
git so it can always be restored.
