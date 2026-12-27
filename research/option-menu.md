# System Config and Key Config internals (PC client)

Addresses are for the Revival `DDO.exe` (image base `0x00400000`, no ASLR). The addon locates code by byte pattern, so treat addresses as a map, not as constants.

## Archives

| Archive (`nativePC/rom/`) | Contents |
| --- | --- |
| `ui/uGUIOption.arc` | `ui\01_option\option.gui`, row tables `ui\00_param\MenuOptionSys_InStage_win.tmo`, `MenuOptionSys_InTitle_win.tmo`, `MenuOptionCharacter.tmo`, text `ui\00_message\ui\option_res_win.gmd`, shared widgets (`btn_emphasis`, `pulldown`, `slider`, `checkbox`, `radio_btn`, `edit_btn`) |
| `ui/uGUIKeyConfig.arc` | `ui\01_option\keyconfig.gui`, `ui\00_param\KeyConfigTextTable.kctt`, text `keyconfig.gmd`, `keyconfig_group.gmd`, `keyconfig_detail.gmd`, `pulldown.gui`, `pop_tooltip.gui` |
| `ui/gui_cmn_win.arc` | Button glyph font `ui\00_font\button_win.gfd` and its textures |

`tools/mtformats` reads and writes ARC (Blowfish ECB with little-endian words, then zlib), XFS version 15, and GMD version 2. All three round-trip the shipped files byte for byte.

## Row tables (`rTblMenuOption`, XFS)

Classes: root `{mCtgr}` → list `{mAutoDelete, mpArray}` of category `{mSortId, mCtgrId, mTab}` → tab `{mSortId, mTabId, mCaption}` → caption `{mSortId, mCaptionId, mData}` → data `{mSortId, mDataId, mCtrlType, mPulldown}` → pulldown `{mSortId, mPulldownId}`. Every ID is a message index in `option_res_win.gmd`.

Control types: 0 checkbox, 1 slider, 2 pulldown, 3 button.

Input category (`mCtgrId` 206) in game:

| Caption | Data | Type | Text |
| --- | --- | --- | --- |
| 201 Input Device | 201, 77 | pulldown, checkbox | Input Device, Enable Chat Without Pressing Enter |
| 211 Controller Setting | 68, 69, 23, 72, 214 | checkbox ×3, slider, button | Invert Vertical, Invert Horizontal, Enable Vibration, Camera Speed, Calibration |
| 210 Mouse & Keyboard Settings | 167, 168, 212, 342, 344 | checkbox ×2, slider, button ×2 | Invert ×2, Camera Speed, Key Config, Automatic Key Config Switch |

Revival appended messages 374–380 (`OPTION_MSG_RV_*`) and a "Custom" category (380) with rows 374–376.

## uGUIOption code

- `0xf430dc` loads `ui\01_option\option` and the row table for the current screen into `[this+0x7d4]`, and the text into `[this+0x7d8]`.
- `0xf414f0(ctgr, tab, caption, data)` maps a row to an internal option number. Input / Mouse & Keyboard: data 339 → 0x0B, 342 → 0x0C, 344 → 0x0D. Unknown rows return 0.
- Button label, `0xf46b90`: option 0x0C gets message 343 "Customize", 0x0D gets 345 "Customize", every other button shows its own data text. Button rows sit in a 16-entry array at `this+0x659c`, stride 0x170; the first field is the data ID.
- Button press, `0xf410e0`: switches on the data ID. 214 calls `0x532720` on `[0x21b0040]+0x11f5c` (calibration) and sets the wait state `[this+0x75c] = 0xf47270`. 342 calls `0x532840(this+0x81d8)` on `[0x21b0040]+0x13410` (opens Key Config) and sets `0xf47570`. 344 opens a confirmation built from messages 0x15a, 0x16a, 0x169 and sets `0xf475a0`. Other IDs fall through to `0xf411e1` and do nothing.
- Message lookup: `0xb797a0(ecx = [0x22044a0], gmd, index)` returns the text pointer. Revival already redirects its first seven bytes to `0x45a8720` with `jmp rel32; nop; nop`. Every row title and button caption in the option window goes through it.

## Row tables in memory

- Root `rTblMenuOption` (0x80 bytes): category MtArray at `+0x68`.
- Category, tab, and caption nodes: `+4` sort, `+8` ID, children MtArray embedded at `+0xC`. Row (`cData`, 0x24 bytes): `+4` sort, `+8` data ID, `+0xC` control type, pulldown MtArray at `+0x10`.
- MtArray: `+0` vtable, `+4` length, `+8` capacity, `+0xC` auto-delete byte, `+0x10` pointer storage. The typed array destructors free the storage through `0x13b5670(0x21e74f8)` (allocator lookup by class descriptor) and allocator slot `0x34`. Allocation is slot `0x20(size, align, tag)` with tag `*(descriptor + 0x1C)`.
- Object vtable slot 4 returns the class descriptor. Descriptor vtable slot 1 creates a new instance through the class allocator.
- The XFS loader sizes arrays exactly, so adding a row means new pointer storage.

## Button Config hooks (full edition)

| Site | Pattern | Change |
| --- | --- | --- |
| `0xf43192` after the option text loads | `SIG_OPTION_LOAD`, filtered by the pushed `ui\option_res_win` path (51 windows share the shape) | Calls the addon with the window, which adds row `0x5000` after Calibration (214) in caption 211 of category and tab 206, and records the option text resource |
| `0xf46b95` button caption switch | `SIG_OPTION_LABEL` | Row `0x5000` shows message 343 "Customize" |
| `0xf4111f` button press switch | `SIG_OPTION_PRESS` | Row `0x5000` marks the next Key Config window as Button Config and jumps into the Key Config opener |
| `0xf4119a` Key Config opener (row `0x156`, target of the press switch's `je` at +23) | `SIG_KEY_CONFIG_OPEN` | The Key Config row clears Button Config mode first; both rows then run `mov ecx,[0x21b0040]` and open `cMenuKeyConfig` through `0x532840`, which creates a new `uGUIKeyConfig` each time |
| `0xb797a0` message lookup | `SIG_GUI_MESSAGE` | Installed when the option window first loads. Index `0x5000` on the option text returns "Button Config". In Button Config mode, `keyconfig.gmd` (found by key `kc_title_en` through `rGUIMessage::getIndex` at `0x14f97a0`) gets controller wording for indices 0, 1, 3, 4, 6, 11, 12, and 14. Index 4 ("Operation Description") is the always-visible caption over the label column; index 11 is the Shift/Ctrl warning, which only shows when a keyboard modifier is pressed, so controller players never see it. Everything else chains to Revival's target |

The busiest tab (Display) has 15 rows in 4 captions; Input goes from 12 to 13 rows in 3 captions, and from 3 to 4 buttons out of 16 slots.

## Key Config

`cMenuKeyConfig` (at `[0x21b0040]+0x13410`) drives `uGUIKeyConfig` through three abstract interfaces, all MSVC thiscall with one deleting destructor in slot 0:

| Interface | Slots |
| --- | --- |
| `cCategoryListItems` | getItemNum(), getName(cat), getState(cat) |
| `cKeyListItems` | getGroupName(group), getItemNum(cat), getGroupId(row,cat), getSerialNumber(row,cat), getKey(Key* sret,row,cat), getDetail(row,cat), getState(row,cat), getOverlapSerialNumber(row,cat), getOption(row,cat) |
| `cInputEventHandler` | onClose, onInitialize, onBlankAll, onUndo(cat,row,key), onApply, onChangeCategory, onChangeKey(cat,row,key), onChangeSortType(index), onKeyListSubMenu(cat,row), onCategoryListSubMenu(cat); each takes the window first |

`Key` is `{u16 code, u16 flags}` passed by value. The window copies everything it reads, so the item objects can be temporaries. Its menu's own handler is the subobject at `menu+0x7c`.

| Site | Pattern | Button Config change |
| --- | --- | --- |
| `0x55d3b0` `cMenuKeyConfig::showGUI` | `SIG_KC_SHOW` | In Button Config mode, hands the window our category list, key list and handler, then shows it. The calls inside name `isShowable`, `setCategoryListItems` (`0xeb69d0`), `setKeyListItems` (`0xeb6e60`), `setInputEventHandler` (`0xeb6ce0`) and `show` |
| `0xeb5ea0` input mode update | `SIG_KC_MOVE_INPUT` | For our window only: listens to the controller instead of the keyboard, then pushes the undo record (`0xeb68c0` on 16-byte slot `0x259 + cat`; categories past the third share slot 0, so Button Config keeps its own undo per tab), sets the row (`0xeb6cf0` on `+0x2370`) and returns to list mode with `setMode(3)` (`0xeb7420`). The row being edited is `[[+0x2490]+0x6a8]`, the category `[[+0x1df0]+0x6a8]`, and the key before editing `+0x25c0` |
| `0xeb6d70` `cKeySettingItem::setKey` | `SIG_KC_ROW_KEY` | Writes pad icons into the row's message object `[item+0x48]` through `0x158d3b0` |
| `0xeb8207` sort pulldown fill in `setDefaultTexts` | `SIG_KC_SORT_FILL` | Adds the vocation names to the pulldown at `+0xd20` (`addMessage` `0xd667b0`, `setVisibleSize` `0xd7a6f0`). `onChangeSortType` then reports the chosen vocation |
| `0xeb7180` `setKeyListKeysAndStates` | `SIG_KC_REFRESH_KEYS` | Called after each change to redraw every row's binding. It rereads keys (`+0x14`), states (`+0x1c`) and overlaps (`+0x20`) but not labels (`+0x18`), so when a change alters which rows are a vocation's own the addon rebuilds the list instead; the rebuild reselects the previous row index |
| `0xd68310` list slot release, thiscall on the key list at `+0x2380` | `SIG_LIST_RELEASE_SLOTS` | Called before each `setKeyListItems` rebuild. The rebuild frees the row array and then refreshes the display slots at `list+0xc4` (count `+0xb8`), each holding a row index at `slot+0x24` into the rows at `list+0xd8`, before relayout. When a vocation change shrinks the Job tab, a slot still pointing past the new row count calls through garbage. Releasing sets each slot's `+0x21` to 0 and `+0x24` to -1 |
| `0x55bf2c` in `onKeyListSubMenu` (`0x55beb0`, handler vtable `0x1b2104c`) | `SIG_KC_SUB_MENU` | Read only. Gives the row pop-up at `[0x21b0040]+0x134a8`, its reset (`0x5253d0`) and open (`0x5348c0`) calls, the menu state store (`menu+4`, written as `handler-0x78`, value 9) and the window lock `0xd890c0(gui, 1)`. Our `onKeyListSubMenu` repeats that sequence with `+0x7c=1` (key row menu), `+0x7d=1` (blank allowed), `+0x80=-1` |
| `0x539510` state 9 of `cMenuKeyConfig::update` (pattern at `0x5394e7`) | `SIG_KC_SUB_MENU_DONE` | After a pop-up choice (the client has already set the state to 2, which unlocks the window next frame), our window takes the choice at `popup+0x80` (0 blank, 1 revert, 2 default) and jumps to the state's `xor eax,eax` return at `0x5395f2`, skipping `0x55d5a0`, which would reload the client's own key data into the window. Item texts are `SubMenu_res.gmd` 59 to 61 under key `msg_SUB_MENU_KEYCONFIG_CHANGE_BLANK` |
| `0xb8f350` `sInputManager::setJobId(JOB_ENUM)` | `SIG_SET_JOB` | Records the player's vocation. The byte at `0xb8f34f` is filler: the epilogue never pops it |
| `0xf43903` in uGUIOption's apply | `SIG_PLAYER_JOB` | Read only. `setJobId` is called only from here and from the player's job change at `0x1018942`, not at login, so the addon reads the job itself every 500 ms from the controller poll: player = `0xb2c370` (thiscall, `[mgr+0x20]`) on the manager at `[0x21aef18]`, ready when `player+0x10` bit 0 is set, job = `0x476120(player)` (cdecl; reads `player+0x22d4` through VMProtect code, so it is called rather than read). `setJobId` also switches the input manager's key set (`+0x64`) and rebuilds the action tables, which only the pointer-array scan finds again |
| `sInputManager` at `[0x21afa9c]` (from `SIG_PLAYER_JOB` +31) | none | Four key sets of 28 bytes from `+0x68`; each set's key object pointer array is at `+0x80 + 28 * set`. Gameplay key checks (`0xb8c5a9` and the other `movzx ecx, word [esi+0x64]` sites) index set `[+0x64]`, or set 3 at `+0xd4`. `0xb8cb20(set, data)` reloads a set from the option data and replaces its array, which is why scanned tables went away after System Config closed. The full edition reads its action tables from these four arrays every tick instead of scanning memory |
| `0x5393a8` state 2 of `cMenuKeyConfig::update` (`0x539360`; state at `menu+4`, jump table `0x539810`) | `SIG_KC_IDLE` | Runs every frame the window is open and idle; the original call `0x55da10(menu, window)` may unlock the window. For our window, a fresh press of the controller's Y while the window's mode (`gui+0x7f0`) is not 2 (waiting for a button) and the sort pulldown (`gui+0x111c`) is shut closes the window and skips that call |
| `0x531600` `cMenuKeyConfig` close check, thiscall on the menu | `SIG_KC_CLOSE_CHECK` | Read only. For each of the three keyboard key sets the client rejects (`0x5fe6b0` through `sInputManager` `0xb8cd30`), it shows message `0x1ef` and waits in state 7; otherwise it sets state 3, whose handler (`0x5393ba`) tears the window down. Our window closes by writing state 3 and locking the window (`0xd890c0(window, 1)`), as the client does after a clean check, so neither the apply prompt of onClose (`0x55bcf0`) nor this warning appears |

Command ids reach `uGUIKeyConfig` at `0xeb6580` through `+0x788`: 66 closes, 69 opens the row or category sub-menu (`0xeb5830`), and 67, 68, 71, 72 go to the other window buttons.

The pad icon tags follow the client's pad-bit table at `0xda8c0f`: `PAD_RD` A, `PAD_RR` B, `PAD_RL` X, `PAD_RU` Y, `PAD_L1`/`PAD_R1` shoulders, `PAD_L2`/`PAD_R2` triggers, `PAD_L3`/`PAD_R3` sticks, `PAD_START`, `PAD_BACK`, and `PAD_K_UP`, `PAD_K_DOWN`, `PAD_LEFT`, `PAD_RIGHT` for the D-pad. Key Config writes modifiers before the key with no separator, for example `<ICON KB_SHIFT><ICON KB_A>`. Message text also takes `<SIZE n>` (absolute pixel size) and `</SIZE>`, which Button Config uses for On, Off and the button captions.

The client defines 133 key-custom slots: the name table at `0x1c934f8` (`cmp esi, 0x85` at `0xb8cffd`) ends with `CS_DERIVE` `0x81`, `UI_CHAT_MEMO` `0x82`, `OVER_BRADE` `0x83` (Ruin Blade) and `MARK_SHOT` `0x84` (Will Marker). The key check `0xb8d980(kb, type, mode, pad)` indexes the set array without a bounds check. The player's input update reads per-job slots for the same command bits: at `0x922c55` the job table (`0x923358`/`0x923368`) picks `0x57` for Hunter and Element Archer, `0x59` for Alchemist and Spirit Lancer, `0x83` for High Scepter and `0x05` otherwise; at `0x922e77`, while `[cmd+0x40]` bit 3 is set, it reads `0x5a` for Seeker, `0x84` for High Scepter and `0x14` otherwise; at `0x922e26` High Scepter also reads `0x83` in state `0x2021`. Ruin Blade takes two presses: the first, read at `0x922c9e` into trigger bit 9, starts the aiming stance (action `0x2021`), and the second, read at `0x922e46` only while that action runs, overwrites trigger bit 15 and fires. Bit 15 is otherwise the second touch read (`0x02`, `0x921aa9`) that the addon serves from Grab, and the stance read replaces it rather than adding to it. These are the only two reads of `0x83`, and the PC client never runs them: its live input update is the older copy at `0x9249cd` to `0x9258b2`, which reads `0x57` for Hunter and Element Archer, `0x59` for Alchemist and `0x05` for every other job at `0x9255f4` (trigger) and `0x9256eb` (held), and has no High Scepter case (a runtime trace of every key read confirmed it). There, Ruin Blade's aim (action `0x2021`, read through the human's current-action getter `0x100cb70`) fires from trigger bit 15, the second touch read at `0x9249fd`, which the shipped L1+Circle chord reaches through Circle. The full edition adds Job action 5's state to that read while the player is a High Scepter in action `0x2021`. The held-state copy of the same bit (`[cmd+0x40]`, read at `0x922d68` with type 0) reads `0x57` for Hunter and Element Archer, `0x59` for Alchemist only, and `0x05` for every other job, Spirit Lancer and High Scepter included. In game, Spirit Lancer's Attack Boost followed `0x05` and ignored a rebound `0x59`, so the addon lists it on Job action 5. The dodge bit at `0x922a32` reads `0x58` for Seeker and High Scepter and `0x18` otherwise. Every key slot named in the per-job skill text (`normal_skill_command_XX.gmd`) and the job entries of `keyconfig_detail.gmd` maps to a Job tab row. So the addon writes `0x83` with Job action 5 and `0x84` with Job action 12. Tables validate on their first 130 slots, and a later slot is used only when it holds a key entry whose index is its own or 0. The public `key_preset00` archive has job presets for jobs 1 to 10 only.

Menu shortcuts: `0xb76d50` (thiscall; skipped while `[this+0x18]` or `[0x22044a0]+0x19a8` is set) walks the eight `{key slot, menu id}` pairs at `0x1c91df0`, asks `0xb8d980(slot, 3, 0, 0)` for each, and opens the first hit through `0xf090c0(menu id)`, storing the result at `this+0x2c`. The pairs are `0x2f` status and equipment (2), `0x30` item bag (0), `0x31` game config (`0x22`), `0x32` party (`0xa`), `0x33` tutorial (6), `0x34` quest log (4), `0x35` community list (`0xc`) and `0x36` map (7). The key check reads controller masks for every slot, so a pad mask written to these entries opens the menu from a controller. It is the PS4 `sGUIExt::cSCM::move` tail: on the controller palette path (`mActPltType` 0, byte `+0x21` of `[0x2204618]+0x1770`) the client checks `UI_SC_MULTI` (`0x37`, held) and `UI_SC_COMMU` (`0x38`), then the menu slots with `GET_REL`, and only while `cGUIUtility::IsDirectChat` (`0x678530`) is false and no chat menu UI is up. `IsDirectChat` (cdecl, no arguments, returns `al`) is true when `mActPltType` is 0 and the Direct Chat option (byte `+0x22` of the same object) is on; the call at `0xb7efeb` jumps away from the shortcut check at `0xb7effa` when it is, so with Direct Chat on the client never checks a menu shortcut on a controller. The full edition replaces that call with one that returns false while a menu shortcut's chord is held now or last frame, or was within 300 ms. Chat (`0x39` `UI_CHAT`, and `0x50` `UI_SELECT`) starts on Back, so the addon makes Chat give way to a menu shortcut on the same chord. Back's pad bit is learned only from those chat entries, and Start's only from `0x3D`; the client's pad word keeps Back `0x1`, L3 `0x2`, R3 `0x4`, Start `0x8` and the D-pad `0x10` to `0x80` in its low byte (the stick-click modifier checks use `0x2` and `0x4`), so the addon falls back to those bits when an entry is unbound.

`KeyConfigTextTable.kctt`: `u32 version (1), u32 count (81)`, then `count` entries of `{u32 key-custom index, u32 detail message, u32 sort key, u32 group}`. Groups are the four `keyconfig_group.gmd` names: Action, Job Action, Tool, Menu. Detail messages in `keyconfig_detail.gmd` name each vocation's skill per slot, for example slot `0x05` is "(Pr) Field Shift (Sh) Force Burst" and slot `0x59` is "(Al) Change Elixir (Sp) Attack Boost".

## Revival launcher mods

`DDO_Launcher.exe` (DdonRevival) treats `nativePC` as the game root and rebuilds every mod target from a backup of the original in `%LOCALAPPDATA%\DdonRevival\base`. A target with no original in the client fails the whole build as "N game file(s) are missing", even with `"create": true`. Loose targets may leave `nativePC` with `..\`.

Beside `DDO.exe` the client ships `hydra_mu.dll`, `revival.dll`, and `version.dll`. `DDO.exe` imports `version.dll`; Revival's copy forwards the 17 version API exports to the system `version.dll` and loads `revival.dll` from the executable's folder. The full edition replaces it with `src/versiondll.c`, which does the same and then starts the addon.

## Controller HUD (`uGUIActionPalette`)

The controller HUD is `uGUIActionPalette` (vtable `0x1cf47e8`); its controller-mode update is `0xd30700`. It keeps nine button guides whose text pointers sit at `+0x93c`. `0xd2f130(hud, pad slot, text, first only)` asks `sPadExt` (`0xbc9b70`) which pad mask a pad setting slot is bound to and files the text under that mask: `0x1000` A, `0x4000` X, `0x8000` Y, `0x2000` B, `0x100` LB, `0x200` RB, `0x400` LT, `0x800` RT, `0x4` a stick button, in that slot order. A combined mask files the text under every button in it. The texts are `button_guide.gmd` messages cached from `+0x2000` (for example 18 and 19 "Skills" for the palettes, 21 "Communication", 22 "Multi Shortcut Palette", 33 "(Hold) Switch Skills"), and the table at `0x1cf4b78` pairs 29 player actions with their message. The pad slot passed to the setter is the button-setting slot the addon's action table records (Jump `0x1b`, normal skills `0x1c` to `0x1f`, Interact `0x20`, the palettes `0x21` and `0x22`, Shoot `0x2a`), so an action without one, such as every job action from Job action 4 on, never gets a native guide. While `0xc82ac0` (a thiscall on the player) reports a palette, every guide but LB and RB is blanked.

Custom skill names: `0x100c040` (thiscall on the player, palette index 0 to 3) reads the palette object at `player+0x2a58`, its active palette (0 main, 1 sub) at `+0x1588`, and two-entry skill id arrays at `+0x1568` (custom skill 1), `+0x1570` (custom skill 2), `+0x1578` (custom skill 3), and `+0x1580` (custom skill 4); in-game names confirmed this order. `0xb77c30` (thiscall on the GUI manager `[0x22044a0]`, `(job, skill id)`, `ret 8`) returns the skill's name from the job's custom skill name table at `+0x1844`, or `""` (`0x1ae28d0`).

| Site | Pattern | Change |
| --- | --- | --- |
| `0xd3177d` | `SIG_TRIGGER_ICONS` | With the option byte `[0x22044a0]+0x4ad7` clear, the client shows the icons at `+0xa20` and `+0xa3c` (`0x158eca0(obj, visible)` sets bit 0 of `obj+0x54`) and blanks the LT and RT guides; set, it hides the icons and keeps the text. The addon leaves this branch alone and reads the icon fields and `0x158eca0` from it, then hides both icons every HUD frame and writes the trigger guides itself |
| `0xd30b4b` | `SIG_TOUCH_PROMPT` | Reached only while a touch prompt is up: it files `button_guide` messages 1 to 8 (Examine, Speak, Rescue, Revive, Sit, Stand, bath in and out) or 32 (Put) under the touch pad slot `0x20`. A counter hook marks the frame; the input hook then answers "not pressed" for field actions whose held chord equals Interact's (key-custom entry `0x02`) |
| `0xd31106` | `SIG_STANCE_GUIDE` | For High Scepter (job 11), when `[player+0x267c]+0x6f` is set, the client writes job message 6 (Will Stance) straight into the LB guide at `+0x94c`, bypassing the pad slot. The hook replaces that store and writes the text into each guide whose button holds the Left Palette action (Will Stance for High Scepter) alone |
| `0xd31739` | `SIG_PALETTE_MODE` | Gives `0xc82ac0`, so idle labels stay off while the game shows its palette guides |
| `0x100c040` | `SIG_CUSTOM_SKILL` | Gives the palette object, active palette, and per-slot skill id fields |
| `0xd31246` | `SIG_SKILL_NAME` | Gives the GUI manager global and `0xb77c30` |
| `0xd317df` | `SIG_HUD_GUIDES` | Before the guides are drawn (each one's frame shows only when its text has width, `0xd76c50` copies the text every frame), the full edition writes its own labels. While modifiers are held, every guide names the action bound to those modifiers plus its button and both trigger icons are hidden. When nothing is held, a button whose binding has no native guide names that action, and each trigger names the action bound to it alone. Custom skills read as the equipped skill. `ebp` is the player and `edi` the HUD |
