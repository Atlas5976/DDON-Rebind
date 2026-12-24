# DDO Pad Bind

Controller rebinding for the Windows PC client of Dragon's Dogma Online. The game is built on MT Framework and reads a fixed Xbox layout through XInput. System Config > Key Config remaps keyboard and mouse only. The client `config.ini` stores display and graphics settings, not pad buttons.

This addon sits beside `DDO.exe`, reads the physical controller, and presents the button the game expects for each action. Any action can be bound to any button or trigger, sticks can be swapped, and axes can be inverted.

## What you get

- `xinput1_3.dll` — drop-in proxy the 32-bit client already loads
- `DDOPadBind.asi` — same remapper, for a folder that already has an ASI loader named `xinput1_3.dll`
- `DDOPadBind.exe` — binding window
- `ddo_padbind.ini` — saved layout

Default game layout, which this tool starts from:

| Action | Default control |
| --- | --- |
| Jump / Cancel | A |
| Interact / Grab / Confirm | B |
| Normal skills | X and Y |
| Guard and custom-skill modifier | LB, with face buttons |
| Custom-skill modifier | RB, with face buttons |
| Multi shortcut | LT |
| Quick communication | RT |
| Dash / sheathe | Left stick click |
| Camera reset | Right stick click |
| Menu / Chat | Start / Back |

## Install with the Revival launcher

The Revival launcher installs zip mods that patch `nativePC` archives. A controller proxy has to load from the game folder, next to `DDO.exe`, so install it there directly.

1. Close the game and the launcher.
2. If the game folder already contains `xinput1_3.dll` from another mod, leave that file in place and use the ASI install below.
3. Otherwise copy `xinput1_3.dll`, `DDOPadBind.exe`, and `ddo_padbind.ini` from `dist/` into the folder that contains `DDO.exe`.
4. Run `DDOPadBind.exe`, bind the controls, and save.
5. Start the game from the Revival launcher.

To remove the addon, delete `xinput1_3.dll`, `DDOPadBind.exe`, and `ddo_padbind.ini` from the game folder.

## Install when another mod already owns `xinput1_3.dll`

DDO Menu and other ASI mods ship their own `xinput1_3.dll` loader and load plugins from `plugins/`.

1. Leave that loader in place.
2. Copy `DDOPadBind.asi` into the game's `plugins` folder.
3. Copy `DDOPadBind.exe` and `ddo_padbind.ini` next to `DDO.exe`.
4. Bind and save, then start the game.

Use either the proxy DLL or the ASI plugin. Installing both remaps the controller twice.

## Rebind

1. Connect an XInput controller. PlayStation pads need an XInput wrapper such as DS4Windows, which is how this client already expects those pads.
2. Run `DDOPadBind.exe` from the game folder.
3. Select an action, choose **Bind selected**, then press the button, pull the trigger, or move the stick.
4. **Swap A and B** puts confirm on A. **Swap shoulders / triggers** matches the bumper-and-trigger swap players used for skills.
5. Save. If the game is already running, it picks up the new file on the next controller poll.

Button prompts in the game still show the original layout. The control you press is the one you bound.

## Build

Linux or another host with a 32-bit MinGW toolchain:

```bash
sudo apt-get install gcc-mingw-w64-i686
make
```

`make test` runs the remapping checks. `make windows` writes the install files to `dist/`.

The client is 32-bit and imports `xinput1_3.dll`. The proxy exports the same XInput 1.3 ordinals and forwards vibration and device queries to the system DLL.
