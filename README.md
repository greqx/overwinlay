# Overwinlay

<img src="example.png" width="700">

A overlay for Windows that shows HTML/CSS/JS widgets on top of the screen.<br>It lives in the system tray and is shown or hidden with a global hotkey.

## Build and run

You need MinGW-w64 (g++ with C++20), CMake, and the WebView2 Runtime installed.

```
cmake -S . -B build -G "MSYS Makefiles"
cmake --build build
build\overwinlay.exe
```

`WebView2Loader.dll`, the `web/` folder, and `samples/` are copied next to the exe during the build. After editing files in `web/`, rebuild the `web_assets` target (or the whole project) and restart the app.

## Installer

`installer\overwinlay.iss` is an Inno Setup 6 script. Build the app first, then compile it with the version passed on the command line:

```
"C:\Program Files (x86)\Inno Setup 6\ISCC.exe" /DMyAppVersion=0.1.0 installer\overwinlay.iss
```

If Inno Setup was installed for the current user only, `ISCC.exe` lives in `%LOCALAPPDATA%\Programs\Inno Setup 6`. `/DMyAppVersion` sets `AppVersion`, the output file name, and the setup executable's version resources; without it the script falls back to `0.1.0`. The version is expected in `x.y.z` form, and the setup file's `FileVersion` gets `.0` appended (for example `0.1.0.0`).

The installer is written to `dist\Overwinlay-0.1.0-setup.exe`. It installs for the current user, so no elevation is needed: the default folder is `%LOCALAPPDATA%\Programs\Overwinlay`, and the wizard lets you pick another folder. On the tasks page it asks about autostart, a Start Menu shortcut, and a desktop shortcut. Sample widgets from `samples\widgets` are copied to `%APPDATA%\Overwinlay\widgets`; existing files there are kept. Uninstall removes the program, shortcuts, and the autostart entry, while `%APPDATA%\Overwinlay` with widgets, layout, and settings stays in place. The WebView2 Runtime has to be installed separately.

## Controls

| Action                  | How                                                                                                     |
| ----------------------- | ------------------------------------------------------------------------------------------------------- |
| Show / hide the overlay | `Ctrl+Alt+O` (if taken: `Ctrl+Alt+Shift+O`, then `Ctrl+Alt+F11`); the hotkey can be changed in settings |
| Hide                    | `Esc`, a click on an empty part of the sheet, or **Hide** in the tray menu                              |
| Layout editor           | `Tab` on the visible overlay                                                                            |
| Settings                | `Ctrl+,` on the visible overlay                                                                         |
| Tray                    | left click shows/hides; right click opens the **Show / Hide / Exit** menu                               |

`Tab` and `Ctrl+,` do nothing while the overlay is hidden. When the widget panel is open, `Ctrl+,` switches to settings, and the other way around; `Esc` closes both.

### Settings (`Ctrl+,`)

- **Toggle shortcut**: click `Change`, then press the new combination (it needs at least one of `Ctrl`, `Alt`, `Win`; `Esc` or `Cancel` aborts recording). The shortcut is registered globally right away. If it is already taken, an error is shown and the old shortcut keeps working.
- **Background blur**: blur strength from 0 to 80 px, applied immediately.
- **Launch at startup**: writes the `Overwinlay` value under `HKCU\Software\Microsoft\Windows\CurrentVersion\Run`.
- Close with `Done`, `Esc`, or `Ctrl+,`.

### Editor (`Tab`)

The **Widgets** panel lists every widget in the widgets folder. Drag a card onto the sheet to add it. A selected widget gets 8 resize handles and a delete cross (or press `Delete`). The panel can be dragged by its header and snaps to the screen edges; it returns to the center when closed. Every change is saved to `layout.json` immediately.

## Data

Everything lives in `%APPDATA%\Overwinlay\`:

- `widgets\<id>\index.html`: widgets. On first run, when the widgets folder does not exist yet, the `clock` sample is copied there together with its `widget.json`. The other examples in `samples/widgets` (calendar, date, day, day progress, quote, seconds) can be copied into the widgets folder manually.
- `layout.json`: the arrangement, for example `{"version":1,"items":[{"widget":"clock","x":100,"y":80,"w":320,"h":160}]}`. Coordinates and sizes are CSS pixels.
- `settings.json`: `{"version":1,"hotkey":{"mods":3,"key":79},"blur":42}`, where `mods` uses the bits `MOD_ALT=1`, `MOD_CONTROL=2`, `MOD_SHIFT=4`, `MOD_WIN=8`, and `key` is a Windows virtual-key code.

`widget.json` is optional: `{"name":"Clock","width":320,"height":160}`. Without it, the name comes from the folder name and the size defaults to 360×220.

### SDK

Include the host script:

```html
<script src="https://overwinlay.local/overwinlay.js"></script>
<script>
  document.querySelector("#site").addEventListener("click", () => {
    Overwinlay.openExternal("https://example.com").catch(console.error);
  });

  // hide the overlay
  // Overwinlay.hide();

  // open the settings dialog
  // Overwinlay.openSettings();
</script>
```

The methods return a `Promise`. A `Promise` rejects with an error if the host does not reply within 4 seconds or the request is not allowed.

- `Overwinlay.openExternal(url)` opens an `http://` or `https://` URL in the default browser and hides the overlay. Other schemes are rejected.
- `Overwinlay.hide()` hides the overlay.
- `Overwinlay.openSettings()` opens the settings dialog.

The bridge works in both directions only for `iframe`s from the origin `https://widgets.overwinlay.local`. Messages from other origins are ignored. Full reference: [docs/sdk.md](docs/sdk.md).
