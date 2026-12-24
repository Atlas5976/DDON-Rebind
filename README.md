# DDO Pad Bind

Action binding for the Windows PC client of Dragon's Dogma Online. The game is built on MT Framework. System Config > Key Config remaps keyboard and mouse only, and the client `config.ini` stores display and graphics settings.

The client already keeps jump, confirm, cancel, interact, and the other controls as separate actions. This addon writes those action tables in the running game. One button can drive more than one action, and an action can require a combination such as `LB+X`.

The shipped layout binds **A** to both Jump and Confirm. Cancel moves to B so menus confirm with A and back out with B. Jump stays on A in the field.

## What you get

- `xinput1_3.dll` — drop-in proxy the 32-bit client already loads
- `DDOPadBind.asi` — same writer, for a folder that already has an ASI loader named `xinput1_3.dll`
- `DDOPadBind.exe` — binding window
- `ddo_padbind.ini` — saved actions
- `ddo_padbind.log` — written beside the game after launch, with the masks the addon found

## Install with the Revival launcher

The Revival launcher installs zip mods that patch `nativePC` archives. This addon has to load from the game folder, next to `DDO.exe`, so install it there directly.

1. Close the game and the launcher.
2. If the game folder already contains `xinput1_3.dll` from another mod, leave that file in place and use the ASI install below.
3. Otherwise copy `xinput1_3.dll`, `DDOPadBind.exe`, and `ddo_padbind.ini` from `dist/` into the folder that contains `DDO.exe`.
4. Run `DDOPadBind.exe`, bind the actions, and save.
5. Start the game from the Revival launcher.

To remove the addon, delete `xinput1_3.dll`, `DDOPadBind.exe`, `ddo_padbind.ini`, and `ddo_padbind.log` from the game folder.

## Install when another mod already owns `xinput1_3.dll`

DDO Menu and other ASI mods ship their own `xinput1_3.dll` loader and load plugins from `plugins/`.

1. Leave that loader in place.
2. Copy `DDOPadBind.asi` into the game's `plugins` folder.
3. Copy `DDOPadBind.exe` and `ddo_padbind.ini` next to `DDO.exe`.
4. Bind and save, then start the game.

Use either the proxy DLL or the ASI plugin.

## Bind actions

1. Connect an XInput controller. PlayStation pads need an XInput wrapper such as DS4Windows, which is how this client already expects those pads.
2. Run `DDOPadBind.exe` from the game folder.
3. Select an action, choose **Bind selected**, then press a button.
4. For a combination, hold LB, RB, LT, RT, LS, or RS, then press the other button. Custom skills use that form, for example `LB+X`.
5. **A jumps and confirms** restores the shipped layout. **Game button layout** puts confirm back on B and cancel on A.
6. **Leave game default** keeps the binding the client already has for that action. Custom skills start that way, because their usual chords differ by job.
7. Save. If the game is already running, it reloads the file and writes the action tables again.

`Keep` in the ini means the same thing. `None` unbinds the action. A second binding can follow a bar, such as `Jump=A|LB+A`.

The game checks a combination as held modifiers plus the action button. Two face buttons together are not a combination the client can require, so the binder records one action button and any modifiers held with it.

Button prompts follow the action tables when the game reads those tables for the prompt. After launch, `ddo_padbind.log` should say that the action bindings were applied. If it stays on `waiting for the game action tables`, the client build did not match the table layout this addon looks for, and the controls stay as the game left them.

## Build

Linux or another host with a 32-bit MinGW toolchain:

```bash
sudo apt-get install gcc-mingw-w64-i686
make
```

`make test` checks chord parsing, the A jump-and-confirm layout, and writes into a fabricated action table. `make windows` writes the install files to `dist/`.

The client is 32-bit and imports `xinput1_3.dll`. The proxy exports the same XInput 1.3 ordinals and forwards controller reads unchanged. The action changes happen in the game's own key-custom tables.
