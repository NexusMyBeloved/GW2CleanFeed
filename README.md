# GW2 Clean Feed

A [Nexus](https://raidcore.gg/Nexus) addon for Guild Wars 2 that gives OBS a clean copy of the game with **all addons hidden**.

It opens a second window, **GW2 Clean Feed**, that shows the game image before any addon UI is drawn. You keep playing in the normal game window with all your addons; OBS captures the Clean Feed window instead, so your viewers never see them.

Works on **Linux (Steam/Proton, DXVK)** and **Windows**.

> Status: early prototype (v0.2.0). Expect rough edges and please report what you see.

## How it works

1. The addon replaces the game swap chain's `Present` entry in its vtable. Every other overlay (Nexus, arcdps, axidps, the Linux DX11 overlay for Blish HUD) hooks the *code* of `Present`, which only runs after the vtable entry, so the addon always runs first, before any of them has drawn.
2. At that point the back buffer holds only the game (including GW2's own UI). The addon copies it into its own swap chain on the Clean Feed window.
3. It presents that with `Present1`, which those `Present` hooks don't touch, so nothing gets drawn onto the feed.

If the hook can't be installed it falls back to copying in Nexus's pre-render step, which only hides what Nexus itself draws after that point.

Cost: one GPU copy and one extra present per frame. The feed presents without vsync and skips a frame instead of stalling the game.

## Install

1. Download `GW2CleanFeed.dll` from the [latest release](https://github.com/NexusMyBeloved/GW2CleanFeed/releases/latest).
2. Put it in `<Guild Wars 2>/addons/`.
3. Start the game (or load it from the Nexus library). A window called **GW2 Clean Feed** opens.

Nexus checks this repo's releases for updates automatically.

## OBS setup

### Linux (X11)

1. Add a **Window Capture (Xcomposite)** source.
2. Pick the **GW2 Clean Feed** window.
3. Remove or hide your old Display Capture / game window source.

On a compositing X11 desktop (Cinnamon, KDE, etc.) the feed window can sit **behind** the game. Don't **minimise** it: minimised windows aren't captured.

### Linux (Wayland)

Use **Screen Capture (PipeWire)** and choose the **GW2 Clean Feed** window. Some compositors stop sending frames for hidden windows; if the feed freezes, keep it visible somewhere.

### Windows

Use **Window Capture** on **GW2 Clean Feed** (capture method: Windows 10 / WGC).

## Controls

| Action | How |
| --- | --- |
| Pause / resume the feed | Set a key for **KB_CLEANFEED_TOGGLE** in Nexus's keybinds (unbound by default) |
| Close the feed window | It can't be closed by accident; it closes when the game or addon does |

## Known limits

- Anything that also hooks the swap chain's vtable (rare) and draws there would show on the feed. The log says so if the hook gets replaced.
- The addon can't be unloaded while the game runs (hot-unloading is disabled), because it stays hooked into `Present`.
- GW2's own UI is part of the game image and is shown.
- No settings window yet.

## Testing checklist

When testing a build, please send the **Nexus log** (look for the `[GW2 Clean Feed]` lines, especially `Present chain:`) (`<Guild Wars 2>/addons/Nexus/Nexus.log`) and screenshots of the feed window and OBS preview.

- [ ] Feed window opens at game resolution
- [ ] Nexus addons are hidden on the feed
- [ ] arcdps is hidden on the feed
- [ ] Blish HUD (external-dx11-overlay) hidden on the feed?
- [ ] OBS Window Capture shows the feed, including when the feed is behind the game
- [ ] Feed survives changing resolution / window mode
- [ ] FPS cost in a big WvW fight (with vs without the addon)

## Building

Requires CMake 3.16+ and either MSVC (Visual Studio 2022) or a MinGW-w64 toolchain.

```sh
cmake -S . -B build -A x64
cmake --build build --config Release
```

GitHub Actions builds every push. To release, raise the version in `CMakeLists.txt` and push to `main`: the workflow creates the `vX.Y.Z` tag and release with the DLL attached, and Nexus picks it up as an update. Publishing a release by hand with a matching tag also works.

## Credits

`include/Nexus.h` is from [RaidcoreGG/RCGG-lib-nexus-api](https://github.com/RaidcoreGG/RCGG-lib-nexus-api) (MIT, see `include/Nexus.LICENSE`).
