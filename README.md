# DDO Pad Bind

Action binding for the Windows PC client of Dragon's Dogma Online. The game is built on MT Framework. System Config > Input has a Calibration button, and Key Config remaps keyboard and mouse only. The client `config.ini` stores display and graphics settings.

The client already keeps jump, confirm, cancel, interact, and the other controls as separate actions. This addon writes those action tables in the running game. One button can drive more than one action, and an action can require a combination such as `LB+X`.

The shipped layout binds **A** to both Jump and Confirm. Cancel moves to B so menus confirm with A and back out with B. Jump stays on A in the field.

## What you get

- `xinput1_3.dll` — drop-in proxy the 32-bit client already loads
- `DDOPadBind.asi` — same writer, for a folder that already has an ASI loader named `xinput1_3.dll`
- `DDOPadBind.exe` — binding window for Windows, produced by `make windows`
- `ddo-padbind` — native Linux binder, produced by `make linux`
- `ddo_padbind.ini` — saved actions
- `ddo_padbind.log` — written beside the game after launch, with the masks the addon found

## Install with the Revival launcher

The Revival launcher installs zip mods that patch `nativePC` archives. This addon has to load from the game folder, next to `DDO.exe`, so install it there directly.

1. Close the game and the launcher.
2. If the game folder already contains `xinput1_3.dll` from another mod, leave that file in place and use the ASI install below.
3. Otherwise copy `xinput1_3.dll` and `ddo_padbind.ini` from `dist/` into the folder that contains `DDO.exe`. Build `DDOPadBind.exe` with `make windows` and copy that file into the same folder if you want the Windows binding window.
4. Run `DDOPadBind.exe`, bind the actions, and save.
5. Start the game from the Revival launcher.

To remove the addon, delete `xinput1_3.dll`, `DDOPadBind.exe`, `ddo_padbind.ini`, and `ddo_padbind.log` from the game folder.

## Install when another mod already owns `xinput1_3.dll`

DDO Menu and other ASI mods ship their own `xinput1_3.dll` loader and load plugins from `plugins/`.

1. Leave that loader in place.
2. Copy `DDOPadBind.asi` into the game's `plugins` folder.
3. Copy `ddo_padbind.ini` next to `DDO.exe`. Copy `DDOPadBind.exe` there as well if you built the Windows binding window.
4. Bind and save, then start the game.

Use either the proxy DLL or the ASI plugin.

## Linux

The game client is still the Windows `DDO.exe`. On Linux it runs under Wine or Proton. The addon DLL loads inside that process, and `ddo-padbind` is a native Linux program that edits the same `ddo_padbind.ini`.

Wine and Proton often keep their own `xinput1_3.dll` and skip a DLL sitting in the game folder. Start the client with the native override:

```bash
WINEDLLOVERRIDES="xinput1_3=n,b" wine DDO.exe
```

For Steam or Proton, put this in the launch options:

```bash
WINEDLLOVERRIDES="xinput1_3=n,b" %command%
```

Build the native binder with `make linux`, then bind actions on Linux from the game folder:

```bash
./ddo-padbind list
./ddo-padbind set Confirm A
./ddo-padbind set CustomSkill1 LB+X
./ddo-padbind bind Jump
```

`bind` reads a Linux gamepad from `/dev/input`. If the device cannot be opened, add your user to the `input` group or use `set` with the button name. Running `./ddo-padbind` with no command starts an interactive prompt.

## Bind actions in the game

1. Press Back and the right stick together, or press Insert.
2. Controller Actions opens. `ddo_padbind.log` should show `controller actions menu opened`, then `controller actions menu drawn`.
3. LB and RB, or the left and right directions, switch tabs: Character, Job, Tools, Menus, and Options.
4. Select an action, or move the mouse over a row. A one-sentence tooltip explains that action, and it disappears when you leave the row. Confirm starts a 5 second listen for the controller the game is using. The Job tab lists generic job actions. After you log in, those rows take the current vocation's controller actions. A row that vocation does not use stays gray and cannot be bound.
5. Hold buttons together to record a chord, such as `LB+X`. Release to save. The new binding applies immediately, and `ddo_padbind.log` records a line such as `Interact is now LT`.
6. X sets the highlighted action to None, which unbinds it. Y sets it to Default, which restores the binding the game ships with.
7. The Options tab shows the detected vocation. Confirm on Job profiles turns vocation-specific bindings on or off. Confirm on a vocation row creates that vocation's profile. X removes the profile. While job profiles are on, switching vocation loads that vocation's profile, or the shared bindings when that vocation has no profile.
8. Cancel closes the menu.

Until you log in, the Options tab shows the vocation as not detected and the Job tab keeps the generic Job action names. After login, `ddo_padbind.log` records `found vocation id` and `current vocation`. Changing vocation updates those names and the Job tab. If a full scan finishes first, the log records `vocation scan found no login player` with the manager and player counts, and keeps looking. The scan accepts a vocation only from the logged-in player's linked player-info object.

Interact is the contextual prompt on world objects. Grab is grappling an enemy or clinging to a colossal foe. Those two start on B and can be bound separately. Activate mini-map and Mini-map scale are on the Tools tab. Chat, the multi shortcut, and simple communication are on that tab as well. Multi shortcut is the hold button that opens the controller shortcut palette. The Menus tab covers the game menu, confirm, cancel, the menu face and shoulder buttons, and item movement. Keyboard shortcut slots stay on the keyboard bindings, because the options menu uses either keyboard input or controller input.

## Bind actions

1. Connect an XInput controller. PlayStation pads need an XInput wrapper such as DS4Windows, which is how this client already expects those pads.
2. Run `DDOPadBind.exe` from the game folder.
3. Select an action, choose **Bind selected**, then press a button.
4. For a combination, hold LB, RB, LT, RT, LS, or RS, then press the other button. Custom skills use that form, for example `LB+X`.
5. **A jumps and confirms** restores the shipped layout. **Game button layout** puts confirm back on B and cancel on A.
6. **Restore game default** puts that action back on the binding the client ships with. Custom skills start that way, because their usual chords differ by job.
7. Save. If the game is already running, it reloads the file and writes the action tables again.

`Default` in the ini means the same thing. An older `Keep` entry still loads as Default. `None` unbinds the action. A second binding can follow a bar, such as `Jump=A|LB+A`.

The game checks a combination as held modifiers plus the action button. Two face buttons together are not a combination the client can require, so the binder records one action button and any modifiers held with it.

Button prompts follow the action tables when the game reads those tables for the prompt. After launch, `ddo_padbind.log` should show `worker started`, then `scanning for the game action tables`, then `action bindings applied`. After Back and the right stick, or Insert, it should also show `controller actions menu opened` and `controller actions menu drawn`. The tables appear after the client finishes loading its key preset, so `waiting for the game action tables` can appear until that load finishes. Each accepted table is logged as `action table`. A candidate whose objects are not live key-custom objects is logged as rejected and is left unchanged. A `scanning at=` line means the search is still moving through memory. If the log stops at `addon loaded`, the worker thread did not start.

## Build

Linux or another host with a 32-bit MinGW toolchain:

```bash
sudo apt-get install gcc-mingw-w64-i686
make
```

`make test` checks chord parsing, the A jump-and-confirm layout, separate interact and grab writes, the mini-map slots in a fabricated action table, vocation job-action names, login vocation detection, and job binding profiles. The Windows binder and the Linux binder edit the shared bindings and leave vocation profiles in the ini. `make windows` writes the Windows install files to `dist/`, including `DDOPadBind.exe`. `make linux` builds the native binder.

The client is 32-bit and imports `xinput1_3.dll`. The proxy exports the same XInput 1.3 ordinals and forwards controller reads unchanged. The action changes happen in the game's own key-custom tables.
