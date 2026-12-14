# Affogato (`affogato.wps`)

An Aroma WUPS plugin for Wii U that translates a USB mouse and USB keyboard into an emulated Wii Remote (`WPAD_EXT_CORE` with IR pointer, accelerometer/shake, and buttons) with a full interactive keyboard & mouse mapper inside the Aroma Config Menu, and an option to automatically disable itself inside games (including `.wuhb` homebrew games).

## Installation

Copy `affogato.wps` to your Wii U SD card:

```text
sd:/wiiu/environments/aroma/plugins/affogato.wps
```

## Full Interactive Mapper (Aroma Config Menu)

Open the Aroma Plugin Config Menu (`L + D-Pad Down + Minus` on GamePad/Pro Controller) -> **Affogato**:

### Remapping Controls Live
On any binding slot:
- Press **`A`**: Enter live capture mode (`<Press key/mouse... (B/6s cancel)>`), then press any USB keyboard key, mouse button, or scroll wheel direction to bind it.
- Press **`Left` / `Right`**: Cycle through common keyboard keys, mouse buttons, and wheel directions without needing to capture.
- Press **`Y`**: Clear the binding (`None`).
- Press **`B`** (or wait 6 seconds) while capturing: Cancel without changing the binding.

### Menu Categories & Options
- **General (Root)**
  - **Enable Affogato** (`true` default): Master enable/disable switch.
  - **Disable in games (Wii U shell only)** (`true` default): Keeps the emulated Wiimote active in the Wii U Menu, System Settings, User/Account Settings, Parental Controls, Mii Maker, Daily Log, Notifications, Electronic Manual, Data Transfer, and system applets (HOME Menu, eShop, Browser, Friend List, Download Management), while automatically disabling itself in retail games and `.wuhb` homebrew titles.
  - **Wiimote Channel** (`Auto (First Free)` default): Automatically picks the first free channel (`0..3`), or forces Player 1–4.
  - **Reset All Mappings to Defaults**: Resets every button, pointer, wheel, and motion mapping back to defaults.
- **Button Mappings (Primary)** & **Button Mappings (Secondary)**
  - Two independent mappable slots for every Wiimote button (`A`, `B`, `D-Pad Up/Down/Left/Right`, `+`, `-`, `HOME`, `1`, `2`).
- **Mouse & Pointer**
  - **Mouse Pointer Enabled** (`true` default)
  - **Mouse Sensitivity X / Y** (`8` default, range `1..20`)
  - **Invert Mouse X / Y** (`false` default)
  - **Auto-hide Cursor (sec, 0=Never)** (`5` default, range `0..30`)
  - **Center Cursor Hotkey** (`None` default): Resets pointer to screen center `(0, 0)`.
  - **Scroll Wheel Up / Down** (`D-Pad Up` / `D-Pad Down` default): Assign any Wiimote button (`None`, `A`, `B`, `D-Pad`, `+`, `-`, `HOME`, `1`, `2`).
  - **Scroll Wheel Pulse (ms)** (`50` default, range `20..250`)
- **Keyboard Pointer & Motion**
  - **Move Pointer Up / Down / Left / Right** (`None` default): Drive the IR pointer from keyboard keys or mouse buttons.
  - **Keyboard Pointer Speed** (`8` default, range `1..20`)
  - **Wiimote Shake** (`None` default): Simulates Wiimote accelerometer shake while held.
  - **Sideways Wiimote D-Pad** (`false` default): Rotates D-Pad directions 90° for horizontal Wiimote games.

## Default Mappings

| Wiimote Button | Primary Default | Secondary Default |
| --- | --- | --- |
| `A` | Left Click | `Enter` |
| `B` | Right Click | `Escape` |
| `D-Pad Up` | `Up Arrow` | `W` |
| `D-Pad Down` | `Down Arrow` | `S` |
| `D-Pad Left` | `Left Arrow` | `A` |
| `D-Pad Right` | `Right Arrow` | `D` |
| `+` (Plus) | Mouse Forward | `=` |
| `-` (Minus) | Mouse Back | `-` |
| `HOME` | Middle Click | `Home` |
| `1` | `1` | `Numpad 1` |
| `2` | `2` | `Numpad 2` |

Scroll Wheel Up/Down defaults to **D-Pad Up / D-Pad Down**, and Mouse Movement drives the **IR Pointer**.

## Building

From PowerShell on Windows (requires devkitPro + `wut` + MSYS2):

```powershell
.\build.ps1
```

Or from the devkitPro MSYS2 shell:

```bash
./build.sh
```
