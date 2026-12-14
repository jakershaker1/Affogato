# Affogato (`affogato.wps`)

An Aroma WUPS plugin for Wii U that translates a USB mouse and USB keyboard into an emulated Wii Remote (`WPAD_EXT_CORE` with IR pointer and buttons) so you can navigate the Wii U shell without picking up a GamePad or Wiimote, with an option to automatically disable itself inside games (including `.wuhb` homebrew games).

## Installation

Copy `affogato.wps` to your Wii U SD card:

```text
sd:/wiiu/environments/aroma/plugins/affogato.wps
```

## Controls

### Mouse
| Input | Wiimote Action |
| --- | --- |
| Mouse Movement | IR Pointer (`pos.x` / `pos.y`, auto-hides after inactivity) |
| Left Click | `A` (swappable to `B` in config) |
| Right Click | `B` (swappable to `A` in config) |
| Middle Click | `HOME` |
| Side Back Button | `-` (Minus / Previous Page) |
| Side Forward Button | `+` (Plus / Next Page) |
| Scroll Wheel | D-Pad Up/Down (or `-`/`+` Page mode in config) |

### Keyboard
| Keys | Wiimote Action |
| --- | --- |
| Arrow Keys / `W` `A` `S` `D` | D-Pad Up / Left / Down / Right |
| `Enter` / `Numpad Enter` / `Space` | `A` |
| `Backspace` / `Escape` | `B` |
| `Home` / `Win` / `F1` | `HOME` |
| `=` (`+`) / `Numpad +` / `Page Down` / `E` | `+` (Plus) |
| `-` / `Numpad -` / `Page Up` / `Q` | `-` (Minus) |
| `1` / `Numpad 1` | `1` |
| `2` / `Numpad 2` | `2` |

## Aroma Config Menu

Open the Aroma Plugin Config Menu (`L + D-Pad Down + Minus` on GamePad/Pro Controller) -> **Affogato**:

- **Enable Affogato** (`true` default): Master enable/disable switch.
- **Disable in games (Wii U shell only)** (`true` default): Keeps the emulated Wiimote active in the Wii U Menu, System Settings, User/Account Settings, Parental Controls, Mii Maker, Daily Log, Notifications, Electronic Manual, Data Transfer, and system applets (HOME Menu, eShop, Browser, Friend List, Download Management), while automatically disabling itself in retail games and `.wuhb` homebrew titles.
- **Wiimote Channel** (`Auto (First Free)` default): Automatically uses the first channel without a physical controller (`0..3`), or forces a specific Player 1–4 slot.
- **Mouse Sensitivity** (`8` default, range `1..20`): Pointer speed.
- **Auto-hide Cursor (sec, 0=Never)** (`5` default, range `0..30`): Hides the hand cursor after inactivity.
- **Scroll Wheel** (`D-Pad Up/Down` default): Choose between D-Pad Up/Down or `-`/`+` page switching.
- **Swap Left/Right Click (A/B)** (`false` default): Swap primary and secondary mouse buttons.

## Building

From PowerShell on Windows (requires devkitPro + `wut` + MSYS2):

```powershell
.\build.ps1
```

Or from the devkitPro MSYS2 shell:

```bash
./build.sh
```
