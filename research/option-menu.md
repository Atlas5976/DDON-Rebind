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
| `0xf4111f` button press switch | `SIG_OPTION_PRESS` | Row `0x5000` opens the addon's menu, then continues the slot loop at `0xf411e1` |
| `0xb797a0` message lookup | `SIG_GUI_MESSAGE` | Installed when the option window first loads. Index `0x5000` on the option text returns "Button Config"; everything else chains to Revival's target |

The busiest tab (Display) has 15 rows in 4 captions; Input goes from 12 to 13 rows in 3 captions, and from 3 to 4 buttons out of 16 slots.

## Key Config

`KeyConfigTextTable.kctt`: `u32 version (1), u32 count (81)`, then `count` entries of `{u32 key-custom index, u32 detail message, u32 sort key, u32 group}`. Groups are the four `keyconfig_group.gmd` names: Action, Job Action, Tool, Menu. Detail messages in `keyconfig_detail.gmd` name each vocation's skill per slot, for example slot `0x05` is "(Pr) Field Shift (Sh) Force Burst" and slot `0x59` is "(Al) Change Elixir (Sp) Attack Boost".

## Revival launcher mods

`DDO_Launcher.exe` (DdonRevival) treats `nativePC` as the game root and rebuilds every mod target from a backup of the original in `%LOCALAPPDATA%\DdonRevival\base`. A target with no original in the client fails the whole build as "N game file(s) are missing", even with `"create": true`. Loose targets may leave `nativePC` with `..\`.

Beside `DDO.exe` the client ships `hydra_mu.dll`, `revival.dll`, and `version.dll`. `DDO.exe` imports `version.dll`; Revival's copy forwards the 17 version API exports to the system `version.dll` and loads `revival.dll` from the executable's folder. The full edition replaces it with `src/versiondll.c`, which does the same and then starts the addon.
