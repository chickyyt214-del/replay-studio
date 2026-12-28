# Replay Studio (Geode mod)

## Build
Option A (your PC): install the Geode CLI and SDK (6.1.0 or newer), a C++23 compiler and CMake, then:

    geode sdk install-binaries
    geode build

Option B (no setup): push this folder to a GitHub repo, open the Actions tab,
and download the built `.geode` file from the finished run.

Put the `.geode` file in your Geometry Dash `geode/mods` folder.

## Use
1. Pause, press **Record** (the level restarts). It saves when you die, finish, quit or press **Stop Rec**.
2. Pause, press **Replay**.
3. Pause, press **Studio** to toggle hitboxes, pick a downloaded song, or pick icons per gamemode.
   Press **Replay** again to apply a song change.
4. **Exit** leaves the replay. Leave and re-enter the level before playing for real progress.

## Limits
- One recording per level (local/editor levels are not saved to disk).
- Replays follow recorded positions; moving triggers may not look identical.
- Hitboxes for rotated objects are drawn as upright boxes; slopes as rectangles.
