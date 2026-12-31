# Current Frame as Still for Kinoklip

Adds **File → Export → Current Frame as Still…** to the Flatpak build of Kinoklip. It exports the frame under the playhead as a picture, at timeline resolution, with every track, effect, colour grade, transform and title.

Kinoklip itself is not modified or rebuilt. Official updates (`flatpak update`) keep working as usual.

## Usage

- **Menu:** File → Export → Current Frame as Still…
- **Shortcut:** set in the *Shortcut* field of the window itself. It is saved when the window closes, even on Cancel. A key already used by another command is refused, and the window names that command.
- **Formats:** PNG and TIFF (lossless), and JPEG (adjustable quality).
- **Transparency:** empty areas come out black, as in the viewer. The *Keep transparency* option appears when the frame has transparent areas.
- The folder, format and shortcut are remembered. The suggested file name uses the timeline name and the timecode shown on screen.
- If the timeline is playing, playback stops and the frame is exported.

The shortcut does not appear in Kinoklip's Keyboard Shortcuts list, because that list does not accept external commands.

## Maintenance

| Command | What it does |
|---|---|
| `kk-still status` | Checks the Kinoklip version, the commands, the plugin, the module and the last start. Exit code 1 if something needs attention |
| `kk-still install` | Installs or repairs. Safe to run again |
| `kk-still uninstall` | Removes everything. `--keep-settings` keeps the shortcut, folder and format |
| `kk-still reset` | Re-enables the module after the crash guard switched it off |

Close Kinoklip before running `install` or `uninstall`.

**After a Kinoklip update, nothing needs to be done.** If something changed, Kinoklip itself shows a notice when it opens.

To switch it off without removing it: untick the plugin in Workspace → Plugins….

## Architecture

1. **Script plugin `local.still-export`** (`script-plugin/`): uses the official plugin API (`api: 1`). It calls `session.info` (playhead position) and `frame.export` (rendering), the same commands the CLI and MCP server offer. It only reads the project. On its own, it already works from Workspace → Scripts, as PNG.
2. **Qt module `kkstillexport`** (`qt-module/`): a Qt "generic" plugin built only with public Qt API. It adds the menu entry, handles the shortcut and shows the window. It does not call any Kinoklip C++ code: it finds the menus by command identifiers.
3. **Flatpak override** for this user: `QT_QPA_GENERIC_PLUGINS` and `QT_PLUGIN_PATH` load the module. The original `QT_PLUGIN_PATH` value is kept at the start.

The export runs inside the open window on purpose. From the CLI without a display, Kinoklip renders on the CPU and skips GPU-only effects such as Vignette.

### What happens when Kinoklip changes

| Situation | Behaviour |
|---|---|
| Kinoklip gains an equivalent command of its own | The entry is not added; a notice suggests `kk-still uninstall` |
| Menus are not recognised | Nothing is added; a notice points to the Scripts menu |
| `session.info` or `frame.export` incompatible | The export refuses to run and says why; `install` refuses too |
| A new command uses the same key | Kinoklip's own command keeps the key |
| Module missing or corrupt, or Qt 7 | Qt ignores the module and Kinoklip starts normally |
| The app crashes while the entry is being added | The module stays off for that version until `kk-still reset` |

A native command is recognised by name (a "still" command, or an export/save of frame/image in the Export menu). A name that is very different would not be detected, and both entries would coexist.

## Files

| Path | Contents |
|---|---|
| `/media/pedro/HDD/Projetos/Kinoklip/kinoklip-still-export/` | Source, tests, this document |
| `/home/pedro/.local/share/kinoklip-still-export/` | Installed copy, independent of the HDD |
| `/home/pedro/.local/bin/kk-still` | Link to the manager |
| `/home/pedro/.local/share/flatpak/overrides/org.kinoklip.Kinoklip` | The two environment variables |
| `/home/pedro/.var/app/org.kinoklip.Kinoklip/data/kinoklip/Kinoklip/plugins/local.still-export/` | Plugin installed by Kinoklip |
| `/home/pedro/.var/app/org.kinoklip.Kinoklip/data/kinoklip-still-export/` | `settings.ini`, `status.json`, `still-export.log` |

The only key added to `Kinoklip.conf` is the one Kinoklip writes itself when a plugin is switched on.

## Limitations

- 8 bits per channel: that is what `frame.export` delivers.
- The `QT_PLUGIN_PATH` in the override takes precedence over the application's. If a future version changes that value, `kk-still status` reports it and `kk-still install` fixes it.
- Only covers the Flatpak installation of the user who installed it. AppImage and other installations are not covered.
- Window texts are in English, like Kinoklip's interface.

## Build and test

```sh
sh qt-module/build.sh     # no root needed; fetches Qt 6.4 headers with apt-get download
./kk-still install
```

The module is built against Qt 6.4 on purpose: Qt accepts plugins built against an earlier 6.x release, so no rebuild is needed when the runtime moves forward within Qt 6.

`tests/gui_test.py` drives the real Kinoklip in a throwaway profile, on a nested Xephyr server on `:9`, and compares pixels against a render from the Deliver page. It needs Xephyr, metacity, python-xlib, numpy and Pillow, plus the test project and the reference render in `$T` (see `tests/env.sh`).

License: GPL-3.0-or-later, the same as Kinoklip.
