# Roblox 3DS (2015 Edition) — CIA Build

An offline, single-player Nintendo 3DS homebrew game (`.cia`) inspired by **2015 Roblox**, featuring:
- **Classic Noob R6 Character**: Bright yellow head with the classic `:)` smile face, blue torso, yellow arms, and olive-green legs with walking & jumping animations.
- **2015 Roblox Dual-Screen UI**:
  - **Top Screen**: Translucent dark-gray 2015 topbar, classic hamburger menu icon, green health bar, mini player leaderboard, and bright blue 2015 skybox with studded gray baseplate.
  - **Bottom Screen (Touchscreen)**: Classic 2015 4-slot Backpack/Hotbar (`[1] Sword`, `[2] Trowel (Build)`, `[3] Hammer (Delete)`, `[4] Paint`) + Reset Character & Obby/Sandbox mode menu.

## Controls
- **Circle Pad**: Move character
- **A Button**: Jump
- **D-Pad Left / Right**: Orbit camera
- **D-Pad Up / Down**: Zoom camera in / out
- **L / R**: Switch equipped Backpack tool
- **X Button**: Use equipped tool (place block with Trowel, delete block with Hammer, recolor block with Paint, or swing Sword)
- **Bottom Touchscreen**: Tap Backpack slots (`1–4`), **Reset**, or **Mode** buttons
- **START**: Exit to Home Menu

## How to Build `.cia` on Mobile (No PC Needed!)
1. Create a new repository on [GitHub](https://github.com) from your phone's browser.
2. Upload the contents of this folder (make sure `.github/workflows/build.yml` and `meta/app.rsf` are included).
3. Go to the **Actions** tab in your GitHub repo and run **Build 3DS Homebrew (.cia)**.
4. Download `Roblox3DS_2015.cia` to your phone, copy it to `sd:/cias/Roblox3DS_2015.cia`, and install it with **FBI** on your 3DS.

## How to Build `.cia` on PC
Requires [devkitPro](https://devkitpro.org/) (`devkitARM`, `libctru`, `citro3d`, `citro2d`) plus `makerom` in your `PATH`:
```bash
make cia
```
This outputs `Roblox3DS_2015.cia`.
