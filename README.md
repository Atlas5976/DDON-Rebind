# DDO Pad Bind

Action binding for the Windows PC client of Dragon's Dogma Online. The game is built on MT Framework. System Config > Input has a Calibration button, and Key Config remaps keyboard and mouse only. The client `config.ini` stores display and graphics settings.

The client already keeps jump, confirm, cancel, interact, and the other controls as separate actions. This addon writes those action tables in the running game. One button can drive more than one action, and an action can require a combination such as `LB+X`.

The shipped layout binds **A** to both Jump and Confirm. Cancel moves to B so menus confirm with A and back out with B. Jump stays on A in the field.

## Editions

The **full** edition is `dist/DDOPadBind.zip`, a Revival launcher mod; `dist/full/` holds the same files unpacked. It adds a **Button Config** row with a **Customize** button under Calibration in System Config > Input. Customize opens the game's own Key Config window in controller mode, with one row per action, a tab per action group, and a vocation dropdown for per-vocation bindings.

The **lite** edition draws its own controller menu over the game and installs by copying files next to `DDO.exe`. `dist/DDOPadBind-lite.zip` holds the lite install files, and `dist/lite/` holds the same files unpacked.

## Install the full edition

1. Close the game. If the lite edition is installed, delete its `xinput1_3.dll` (or `plugins/DDOPadBind.asi`) from the game folder. When both are present, only one copy runs and the log says which one stays idle.
2. In the Revival launcher, open the Mods tab, add `DDOPadBind.zip`, enable it, and click Apply & Rebuild.
3. Start the game. The addon writes `ddo_padbind.ini` with the default layout on first launch.

The launcher only lets a mod replace files the client already ships, so the full edition is a `version.dll` that takes the place of Revival's. It does everything Revival's does, forwarding to the Windows `version.dll` and loading `revival.dll`, and then starts the addon. Unchecking the mod and clicking Apply & Rebuild puts Revival's `version.dll` back. `ddo_padbind.ini` and `ddo_padbind.log` stay in the game folder until you delete them.

The launcher's client check compares `version.dll` with Revival's copy at each start, downloads Revival's copy again (4.6 KB), and then reapplies the mod before the game runs.

The full edition finds the option window and Key Config code by byte pattern when the game starts. It adds the row to the loaded option table using the game's own allocator, and leaves the Input tab untouched if any pattern is missing. `ddo_padbind.log` reports `button config: Key Config window hooked` and `button config: option window hooked` once the hooks are in, and `button config row: added` the first time System Config opens. If the Key Config hooks do not match a client build, Customize does nothing and the log says so. The full edition has no overlay: Back and the right stick, and Insert, are left to the game, and every setting is made in System Config.

## Button Config (full edition)

1. Open System Config > Input and press **Customize** beside Button Config. The Key Config window opens titled Button Config, and the log shows `button config: window open`.
2. The category list holds Character, Job, Tools, Menus, and Options. Each row shows the action, then its current controller binding as the game's button icons. An action still on the game's own binding shows the buttons the client uses for it, with any palette the action needs, such as LB+X for custom skill 1. An unbound action shows an empty key.
3. The dropdown where Key Config sorts its list now picks a layout. **Shared Layout** holds the bindings every vocation uses. Pick a vocation to give it its own bindings on top of that. Changes made there apply only while you play that vocation and take precedence over the Shared Layout. Rows you have not changed in that view keep following the Shared Layout. A vocation's own rows have gold labels, and the label column's caption says so. The marks update as soon as you change, revert or reset a row, or use Default Buttons. In a vocation view, the Job tab lists only the actions that vocation has, under its own names, such as Shield Lock and Force Burst for Shield Sage. In the Shared Layout, each job row names every vocation that uses it, the way the client's Key Config does.

   High Scepter's job rows are Will Stance (the Left Palette), Back Leap, Ruin Blade (Job action 5), Dodge Counter Slash, Will Marker (Job action 12) and Lock-on Camera. Will Marker is used while holding Will Stance, so give it a button that is not part of a Will Stance chord: Left Palette plus a face button is custom skill 1 or 2. When Will Marker or Ruin Blade has no controller button of its own in the game, it follows the game's button for its row while that row stays on Default. Ruin Blade aims on its first press and fires on a second press of the same buttons while aiming. The client fires it from the touch button, which its shipped chord includes, so the full edition also fires it from Job action 5's buttons while High Scepter aims; Grab's button still fires it too. `ddo_padbind.log` shows `button config: Ruin Blade fires from its own buttons while aiming` at startup and `Ruin Blade: fired from job action 5's buttons while aiming` the first time it does. Moving Will Stance also moves the Left Palette, so putting it on the Right Palette's button makes both compete for that button.

   Job rows follow the slots the client's controller input reads, which differ from its keyboard input. Spirit Lancer's Attack Boost is on Job action 5, not Job action 9: the game's Key Config text lists it with Change Elixir, but the controller reads it from Field Shift's slot. Seeker throws the rope with Job action 12 while holding Rope Stance, the way High Scepter uses Will Marker, so give it a button outside Rope Stance's chords. Job action 8 (Throw Rope), Job action 11 (Aim) and Job action 13 (Change Stance) are read only from the keyboard, so no vocation view lists them and a controller binding there does nothing; on a controller the palettes change stance. Hunter and Element Archer read Job action 15 where other vocations read Normal skill 2, and Job action 14 where others read Job actions 4 and 5. Their rows use the skill names from the game's skill list, such as Loose for Hunter, and Seeker / True Aid Arrow and Healing Shroud for Element Archer.

   Linking Throw's controller input also reads a second slot that no Key Config row names. When the client ships that slot on Linking Throw's buttons, the addon moves it with Linking Throw, so the throw's follow-up input stays on the buttons you bind. `ddo_padbind.log` says at startup whether that slot follows Linking Throw or keeps its own shipped buttons.
4. Select a row and confirm, then press the controller button to bind. For a combination such as `LB+X`, hold the first button and press the second. Esc cancels, and Delete or Backspace clears the binding. With no input for 5 seconds the row keeps its old binding.
5. Options rows switch between On and Off when you confirm them. On, Off, and the window's button captions use a smaller font so they fit their boxes.
6. **Default Buttons** resets the current tab: in the Shared Layout it restores the shipped bindings, and in a vocation view it drops that vocation's changes. **Blank Buttons** unbinds every row in the tab. **Undo** reverts the last change in the tab. The row sub-menu, the button the client's Key Config uses for its own row menu (X on a controller), opens a small menu for the selected row: **Unbind** clears it, **Revert** restores the binding it had when the window opened, and **Reset to Default** puts it back on the shipped binding. In a vocation view that entry reads **Use Shared Layout** and drops the vocation's change for that row. Each choice can be undone.

7. Press **Y** to apply and close the window. Y does nothing while the window waits for a button to bind or the vocation dropdown is open. Closing with Y or with Cancel skips the client's apply prompt and the warning it shows about its keyboard key sets, because Button Config never changes those; the log shows `button config: applied and closed with Y` or `button config: window closed`.

Every change saves to `ddo_padbind.ini` right away and applies in game. The addon reads the player's vocation once the character is loaded, follows later changes through the client's input manager, and logs `vocation is now Shield Sage` each time it changes. The addon reads the action tables from the four key sets of the client's input manager each tick. When the game rebuilds a key set, such as after System Config closes or the vocation changes, the log shows `action table N went away` and then an `action table N at=` line for the rebuilt set, which the addon writes from then on. That line ends with `slots=133` when the set holds High Scepter's Ruin Blade and Will Marker entries, and `slots=130` when it does not. Vocation bindings live in `[Bindings.<Vocation>]` sections such as `[Bindings.ShieldSage]`, and hold only the actions you changed for that vocation.

The client's Key Config row still opens the keyboard Key Config as before.

## What you get (lite)

- `xinput1_3.dll` — drop-in proxy the 32-bit client already loads
- `DDOPadBind.asi` — same writer, for a folder that already has an ASI loader named `xinput1_3.dll`
- `DDOPadBind.exe` — binding window for Windows, produced by `make windows`
- `ddo-padbind` — native Linux binder, produced by `make linux`
- `ddo_padbind.ini` — saved actions
- `ddo_padbind.log` — written beside the game after launch, with the masks the addon found

## Install the lite edition

The lite edition loads from the game folder, next to `DDO.exe`, so install it there directly.

1. Close the game and the launcher.
2. If the game folder already contains `xinput1_3.dll` from another mod, leave that file in place and use the ASI install below.
3. Otherwise extract `xinput1_3.dll` and `ddo_padbind.ini` from `dist/DDOPadBind-lite.zip` into the folder that contains `DDO.exe`. Extract `DDOPadBind.exe` there as well if you want the Windows binding window.
4. Run `DDOPadBind.exe`, bind the actions, and save.
5. Start the game from the Revival launcher.

To remove the addon, delete `xinput1_3.dll`, `DDOPadBind.exe`, `ddo_padbind.ini`, and `ddo_padbind.log` from the game folder.

## Install when another mod already owns `xinput1_3.dll`

DDO Menu and other ASI mods ship their own `xinput1_3.dll` loader and load plugins from `plugins/`.

1. Leave that loader in place.
2. Extract `DDOPadBind.asi` from `dist/DDOPadBind-lite.zip` into the game's `plugins` folder.
3. Extract `ddo_padbind.ini` next to `DDO.exe`, and `DDOPadBind.exe` as well if you want the Windows binding window.
4. Bind and save, then start the game.

Use either the proxy DLL or the ASI plugin.

## Linux

The game client is still the Windows `DDO.exe`. On Linux it runs under Wine or Proton. The addon DLL loads inside that process, and `ddo-padbind` is a native Linux program that edits the same `ddo_padbind.ini`.

Wine and Proton use their own `version.dll` and `xinput1_3.dll` and skip the copies in the game folder unless told otherwise. Without an override, neither edition loads, and neither does Revival's `revival.dll`. Set the override wherever the Revival launcher is started, because the launcher passes its environment on to `DDO.exe`:

```bash
WINEDLLOVERRIDES="version,xinput1_3=n,b" wine DDO_Launcher.exe
```

For Steam or Proton, put this in the launcher's launch options:

```bash
WINEDLLOVERRIDES="version,xinput1_3=n,b" %command%
```

Instead of an environment variable, you can add the override to the Wine prefix once: run `winecfg` in the prefix (`protontricks <appid> winecfg` for Steam), and on the Libraries tab add `version` and `xinput1_3` set to "Native then Builtin". When the addon loads, `ddo_padbind.log` appears next to `DDO.exe`.

Build the native binder with `make linux`, then bind actions on Linux from the game folder:

```bash
./ddo-padbind list
./ddo-padbind set Confirm A
./ddo-padbind set CustomSkill1 LB+X
./ddo-padbind bind Jump
```

`bind` reads a Linux gamepad from `/dev/input`. If the device cannot be opened, add your user to the `input` group or use `set` with the button name. Running `./ddo-padbind` with no command starts an interactive prompt.

## Bind actions in the game (lite)

1. Press Back and the right stick together, or press Insert.
2. Controller Actions opens. `ddo_padbind.log` should show `controller actions menu opened`, then `controller actions menu drawn`.
3. LB and RB, or the left and right directions, switch tabs: Character, Job, Tools, Menus, and Options.
4. Select an action, or move the mouse over a row. A tooltip explains that action, and it disappears when you leave the row. The Job tab starts with Left Palette and Right Palette, which start on LB and RB, then lists Job action 3 through Job action 16. Each tooltip names the vocation action on that row. Confirm starts a 5 second listen for the controller the game is using.
5. Press a single button and release it to save that button. For a chord such as `LB+X`, hold the first button and press the second: the chord saves the moment both are down. The new binding applies immediately, and `ddo_padbind.log` records a line such as `Interact is now LT`.
6. X sets the highlighted action to None, which unbinds it. Y sets it to Default, which restores the binding the game ships with.
7. Cancel closes the menu.

### Options

**Palette chords for custom skills** is on by default, matching the base game: custom skills 1 and 2 are held with the Left Palette button, and custom skills 3 and 4 are held with the Right Palette button. Bind a custom skill to its own button, such as `X`, and the menu shows the full chord, such as `LB+X`. Move Left Palette to `LT`, and custom skills 1 and 2 follow it to `LT+X`. A custom skill on Default keeps the game's button and follows a moved palette, shown as `LT+X` for custom skill 1. While the option is on, a custom skill's own modifier is replaced by its palette, so binding custom skill 1 to `RT+A` acts and shows as `LT+A` when Left Palette is on `LT`. Palettes are Job actions, so a vocation view uses that vocation's palettes. A palette on a face button cannot lead a chord, so the custom skills then use their binds as recorded. Turn the option off to bind custom skills to any chord directly. That is for advanced users: nothing checks those chords against your other bindings, so actions such as Linking Throw or Seeker's Throw Rope may need rebinding. The Button Config row says so, and the lite overlay's tooltip for the option explains it. On the Options tab, Confirm toggles the option, X turns it off, and Y restores the default. In the ini it is `PaletteChords=1` under `[Options]`, and `./ddo-padbind option PaletteChords off` sets it from Linux.

The full edition hides the multi shortcut and simple communication icons beside LT and RT on the controller HUD. Instead, each trigger is labeled with the action bound to it alone, or left blank if nothing is. The lite edition leaves the icons as the game draws them. Older ini files may still contain `HideTriggerIcons` under `[Options]`. That setting is no longer read.

### Chords on the controller HUD (full edition)

Hold a modifier, a shoulder button, trigger or stick button, and the controller HUD's button guides list every action you bound to that modifier plus another button. With all four custom skills on `RT` and a face button, holding `RT` labels A, B, X, and Y with those skills; with the normal skills on `RB` and a face button, holding `RB` labels them instead. Holding two modifiers lists the chords made of both. Buttons with nothing on the held chord go blank while it is held, and a modifier that leads none of your chords leaves the HUD as the game draws it, so shipped chords such as the custom skill palettes keep the game's own display. Labels are the action names, with each vocation's own names for job actions, and custom skills show the skill equipped in that slot of the active palette.

When nothing is held, any button whose binding the game never labels shows that action. Scáth Move moved onto `RB` reads Scáth Move there, and multi shortcut moved onto `X` reads Multi shortcut. Actions the game already labels follow their bindings natively and keep the game's text: jump, interact, the normal skills, lock-on, and the like. A button shared with one of them keeps the game's text, while a palette sharing the button gives way. High Scepter's stance guide, which the game always draws on LB, appears on whichever button Will Stance is bound to. Interact and Grab are contextual. A button shared with either shows the other action's name until a prompt such as Examine, Speak or Grab appears, and then shows the prompt.

**Interact takes precedence (full edition).** While an Interact prompt is on screen (Examine, Speak, Rescue, Revive, Sit, Stand, the bath prompts or Put), any other field action bound to exactly Interact's button or chord does not fire, so pressing it interacts. Once the prompt is gone, the button does its other action again. The log shows `controller HUD: shared buttons give way to Interact prompts` once this is in place. The labels step aside while a custom skill palette is held, when the game shows its own palette guides. The log shows `controller HUD: button guides follow the bindings` once the hook is in.

Interact is the contextual prompt on world objects. Grab is grappling an enemy or clinging to a colossal foe. Those two start on B and can be bound separately. Activate mini-map and Mini-map scale are on the Tools tab. Chat, the multi shortcut, and simple communication are on that tab as well. Multi shortcut is the hold button that opens the controller shortcut palette. The Tools tab also has one row per menu shortcut the client has: item bag, status and equipment, quest log, map, tutorials, party, community list and game config. Those rows start unbound, so pick only the ones you want. They work in the field, the same way the client's keyboard shortcuts do, and open when the button is released. They do nothing while another menu or the chat window is open. The client skips its menu shortcuts on a controller while the System Config's Direct Chat option is on, so the full edition lets them through while a menu shortcut's buttons are held; Direct Chat keeps working everywhere else. The lite edition does not, so there they need Direct Chat off. Chat starts on Back, so a menu shortcut bound to exactly Chat's buttons takes them over and Chat no longer opens from them. `ddo_padbind.log` shows `menu shortcuts: controller shortcuts work with Direct Chat on` once that check is hooked, `menu shortcuts: Direct Chat stands aside for a controller shortcut` the first time it matters, `menu shortcuts: the game is checking them` once the client starts asking for them, `menu shortcut 36 pressed` (the map's slot) each time one fires, and `chat 39 gave way to a menu shortcut on the same buttons` the first time Chat steps aside. The Menus tab covers the game menu, confirm, cancel, the menu face and shoulder buttons, and item movement. Other keyboard shortcut slots stay on the keyboard bindings, because the options menu uses either keyboard input or controller input.

## Bind actions

1. Connect an XInput controller. PlayStation pads need an XInput wrapper such as DS4Windows, which is how this client already expects those pads.
2. Run `DDOPadBind.exe` from the game folder.
3. Select an action, choose **Bind selected**, then press a button.
4. For a combination, hold LB, RB, LT, RT, LS, or RS, then press the other button. Custom skills use that form, for example `LB+X`. While palette chords are on, the palette button replaces any modifier recorded on a custom skill.
5. **A jumps and confirms** restores the shipped layout. **Game button layout** puts confirm back on B and cancel on A.
6. **Restore game default** puts that action back on the binding the client ships with. Custom skills start that way, because their usual chords differ by job.
7. Save. If the game is already running, it reloads the file and writes the action tables again.

`Default` in the ini means the same thing. An older `Keep` entry still loads as Default. `None` unbinds the action. A second binding can follow a bar, such as `Jump=A|LB+A`.

The game checks a combination as held modifiers plus the action button. Two face buttons together are not a combination the client can require, so the binder records one action button and any modifiers held with it.

The client only checks that a binding's own modifiers are held. On its own, `RT+X` would also fire the normal attack on `X`. The addon gives the longer chord priority: while every button of a bound chord such as `RT+X` is held, actions on the shorter `X` stay quiet. Menu actions are compared only with other menu actions, and bindings made only of shoulder buttons, triggers, or stick clicks, such as the palettes and the multi shortcut, always fire.

The controller HUD guides that read the pad layout follow your binds as soon as you confirm one: Jump, Interact, Grab, the normal skills, both palettes, Dash, Lock-on, Camera reset, the game menu, chat, and the multi shortcut and simple communication buttons. An unbound action clears its guide. The addon reads the pad layout from the client's pad singleton, and falls back to a memory search on a build where that lookup does not match. The client draws the multi shortcut and simple communication icons beside the triggers at fixed positions, and caches the key icons used by the mini-map and other prompts until it rebuilds its button guides. Opening the PC key config and applying it should make the client rebuild those guides.

The client rebuilds its action tables after login and job changes. The addon logs `action table N reloaded by the game, applying bindings again` and writes your binds into the new tables. A table that disappears is logged as `went away, scanning again`.

Button prompts follow the action tables when the game reads those tables for the prompt. After launch, `ddo_padbind.log` should show `worker started`, then `scanning for the game action tables`, then `action bindings applied`. After Back and the right stick, or Insert, it should also show `controller actions menu opened` and `controller actions menu drawn`. The tables appear after the client finishes loading its key preset, so `waiting for the game action tables` can appear until that load finishes. Each accepted table is logged as `action table`. A candidate whose objects are not live key-custom objects is logged as rejected and is left unchanged. A `scanning at=` line means the search is still moving through memory. If the log stops at `addon loaded`, the worker thread did not start.

## Build

Linux or another host with a 32-bit MinGW toolchain:

```bash
sudo apt-get install gcc-mingw-w64-i686
make
```

`make test` checks chord parsing, the A jump-and-confirm layout, separate interact and grab writes, the mini-map slots and High Scepter's Will Marker and Ruin Blade slots in a fabricated action table, the generic job-action tooltips, palette chords for custom skills, chord capture, longer-chord priority, and the HUD guide slots. It also covers the option window patterns, the generated hook stubs, adding the Button Config row to a fabricated option table, the Key Config hook patterns against the client's own bytes, and per-vocation bindings and their ini sections. `make windows` writes the Windows install files to `dist/lite/`, including `DDOPadBind.exe`. `make lite` packs them into `dist/DDOPadBind-lite.zip`. `make full` builds the full edition into `dist/full/` and packs the launcher mod `dist/DDOPadBind.zip`. `make linux` builds the native binder.

### Testing full-edition builds

The Revival launcher rewrites `version.dll` from its stored copy of the mod at every start, so a link to `version.dll` does not survive. Instead, `make full` (or `make dev`) also writes `dist/full/DDOPadBind-dev.dll`, which stays out of the zip. When a file with that name sits beside `version.dll` in the game folder, the installed `version.dll` loads it in place of its built-in addon. The ini and log stay in the game folder either way.

1. Add `dist/DDOPadBind.zip` through the launcher once, from this version or later, and apply it.
2. Link the development build into the game folder, next to `DDO.exe` and `version.dll`:

   ```bash
   ln -sf "$PWD/dist/full/DDOPadBind-dev.dll" "/path/to/game/DDOPadBind-dev.dll"
   ```

3. After that, `git pull && make dev` and a game restart pick up each new build. The log shows `development build running from ...` when the linked file is in use.

Delete the link to go back to the addon built into the installed mod. Reinstall the zip only when `src/versiondll.c` changes.

`tools/mtformats/` reads and writes the game's ARC, XFS (`.tmo` and other tables), and GMD formats for research. `research/option-menu.md` records the option window layout and code findings. Game files and anything extracted from them stay out of the repository.

The client is 32-bit and imports `xinput1_3.dll`. The proxy exports the same XInput 1.3 ordinals and forwards controller reads unchanged. The action changes happen in the game's own key-custom tables.
