# Mods: one extension model for every platform

> [!NOTE]
> Proposal. Nothing here is built yet.

## Why

Three kinds of work want to extend the game today, and each one edits core
files to do it:

- **Sqwt** (feat/sqwt, ~47k lines): hard calls in `host64.c`, its own wraps,
  extern globals in `d3d8.c` and `user32.c`, an FPS-overlay edit in every
  graphics back end, ~70 stubs in `addons_none.c`, a rewrite of
  `modern.cfg` saving.
- **Map box** (#345) and **item rows** (#348): the same pattern. New core
  files, `modern.c` string cases, `d3d8.c` and `user32.c` edits, and new
  `builds.json` lines. The two PRs conflict on the same lines.
- **Ashita and Windower addons**: work well, but only where LuaJIT runs, and
  native plugin DLLs do not run at all.

The root causes:

1. Every wrap and hook (`rt_wrap_*`, `rt_hook_*`) is one global pointer
   with one owner. Two mods cannot share a site.
2. There is no lifecycle registry. Setup and frame calls are hand-wired into
   `host64.c`.
3. Game state, the overlay, chat, packets and input live in the LuaJIT addon
   host. Native C that needs them breaks on Web, Switch and Wii.
4. Things only one owner can hold (the cursor, the pad, the FPS overlay,
   hidden game windows) have no arbitration.
5. New game sites are compile-time `#define`s, so a mod's feature set is
   decided by `#ifdef`, not checked at run time.

## Constraints

- **No dynamic code loading** on iOS, consoles or the web. Native mods must
  be linked in at build time. Desktop can add loading later, but the design
  cannot depend on it.
- **No x86 interpreter.** Guest code runs only if it was recompiled ahead of
  time. Bytes written into `.text` never run. 32-bit plugin DLLs cannot run
  as they are.
- **LuaJIT is not everywhere.** Full JIT on desktop and Android, interpreter
  only on iOS and Xbox, absent on Web, Switch and Wii.
- **One graphics back end per build.** Anything that draws must go through
  `gfx.h` or the D3D8 front end.

## The model

Three layers. Each layer only talks to the one below it.

```
  Mods        native C mods   |  Lua addons (xi, Ashita, Windower)  |  shims
  ----------------------------+-------------------------------------+-------
  Services    hooks · game · ui · input · render · chat · packets · config
  ----------------------------+-------------------------------------+-------
  Core        recompiled game · runtime · winapi · d3d8 front end · gfx
```

### 1. Services: a C API every platform has

Move what the addon host owns today, but that is not Lua, into `host/svc/`
and build it on every platform:

| Service | What it does | Comes from |
|---|---|---|
| `hooks` | Many subscribers per wrap or hook site | `rt_wrap_*` slots |
| `game` | Typed reads of game structures, per-build layouts | `addons/game.c` |
| `res` | DAT strings, icons, maps | `addons/res.c` |
| `chat` | Write, sinks, commands, typing state | `addons/hooks.c`, `cmd.c` |
| `packets` | In/out filters, inject | `addons/hooks.c`, packet taps |
| `input` | Event filter chain, capture regions, inject | `user32_event_hook`, `keys.c` |
| `render` | Draw layers, clip scopes, camera, textures | `addons/gui.cpp`, `d3d8.c` exports |
| `gameui` | Hide, mute or pass through native windows | Sqwt `sqwt.c` |
| `claims` | One owner for cursor, pad, FPS overlay | new |
| `config` | Per-mod settings, Config pages | `modern.c` |
| `life` | setup, frame, present, shutdown, in order | `host64.c` call lists |

The Lua addon host becomes a client of these services, like any other mod.
`addons_none.c` goes away: without LuaJIT you lose Lua addons, not game state
or the overlay.

The API is plain C with a version number, so it can later be exposed through
a stable ABI if desktop ever loads mods from files.

### 2. Hooks: many subscribers per site

Keep the recompiler as it is. Change who owns a slot. The core owns every
`rt_wrap_*` and `rt_hook_*` and points it at a dispatcher. Mods subscribe:

```c
RT_WRAP(menu_window_draw, RT_ORDER_EARLY, on_menu_draw);
/* inside the handler */
RT_NEXT(menu_window_draw, on_menu_draw, g);  /* later handlers, then the game */
rt_return(g, 0, 0);                          /* or skip them */
```

- Handlers run in order (priority, then load order). Each one can call the
  next, skip it, or change arguments.
- Mid-function hooks (`RT_HOOK`) get the same list. Every handler runs.
- Built: `runtime/hookreg.c`. Every wrap and hook owner in the host uses it.
- A site a build lacks is reported by name at run time. A mod that needs it
  is turned off with a reason in Config > Mods. No `#ifdef` gates in mod
  code.

**Sites belong to mods.** A mod ships its own site finder
(`mods/<name>/sites.py`) and a list of the sites it needs. The version tools
run every mod's finder and merge the results into the build's site table.
Adding a site still means a recompile, but no shared file is edited, so two
mod PRs no longer conflict.

### 3. Native mods: linked in, chosen per platform

Each mod is a folder with a manifest:

```
mods/mapbox/
  mod.json        name, version, platforms, needs (services, sites), settings
  sites.py        finds this mod's game sites per build
  src/*.c         the mod, written against host/svc only
  assets/
```

```json
{
  "name": "mapbox",
  "platforms": ["*"],
  "needs": {"sites": ["map_image", "map_limits", "map_close", "analog_key"]},
  "settings": [{"key": "map_window", "type": "bool", "page": "Display"}]
}
```

- The build scripts read every `mod.json`, add the sources for the target
  platform, and generate a table of `XiMod` entries. No hand edits to
  `build.py` or `build_posix.py`.
- Each mod exposes one entry point. Everything else is registered through
  services at setup time.
- Mods are on or off at run time, from Config > Mods. Settings live in each
  mod's own section of the config, so mods never rewrite each other's keys.
- Sqwt, the map box and item rows become the first three mods. Cexi, touch
  and the frame-pacing hooks can move later.

### 4. UI replacement as a first-class case

Sqwt and the map box show what a UI mod needs. Make these services, not
per-mod hacks:

- **Native windows** (`gameui`): hide a window by layout name, keep its
  logic running, drop or capture its text, let the pointer pass through.
  Mute a class of draws (cursor, target arrow).
- **Draw layers** (`render`): under the game UI, over the game UI, over
  addon windows, and in the world with the camera. Sqwt's triangle layer
  becomes the general one.
- **Clip scopes** (`render`): "clip the 2D draws made during this call to
  this rect", which is what the map box added to `d3d8.c`.
- **Input capture** (`input`): a mod claims a screen region or a device and
  gets those events first. Key and pad injection go through the same chain.
- **Game actions**: a growing list of named actions ("open map", "use item
  in slot n") built on the game's own calls. Mods stop driving menus by
  injecting keys and reverse-engineering handler tables.
- **Presentation profile**: desktop, handheld, phone or TV, plus scale and
  safe area, from the platform. A mobile UI is a mod that turns on for the
  phone profile.

### 5. Ashita and Windower

**Lua addons** stay as they are, on top of services. Where LuaJIT is absent,
an interpreter-only Lua 5.1 build could run addons that do not use `ffi`.
That is a later, separate decision.

**Native plugins** (their 32-bit DLLs) get native ports, not emulation:

- A port is a native mod. It registers the same commands, reads the same
  config files and draws the same UI, so users load it the same way.
- If Lua addons call the plugin through `ffi.load`, the port also exports
  those symbols and the redirect in `xi.lua` points at it. `gdifont_ffi.c`
  already works this way.
- Running the original DLLs would mean recompiling each plugin build ahead
  of time and faking each project's C++ plugin interfaces in the guest.
  Their code patching would still not run. Not worth it.

### 6. Shims: a foreign API over our back ends

"A D3D9 interface on Vulkan" or "a Windows library on any platform" is the
same pattern the project already uses twice:

| Side | Who calls it | Today | Registered with |
|---|---|---|---|
| Guest | recompiled game or plugin code | `winapi/*` through `thunk_register` | `ShimDef` tables |
| Host | Lua `ffi.load`, native mods | `d3d_ffi.c`, `win32_ffi.c`, `gdifont_ffi.c` | `xi.lua` redirect list |

Make a shim a mod kind: a manifest naming the DLL, which side it serves, and
its export table. Graphics shims draw only through `render` or `gfx.h`, so
they work on every back end. The redirect list and the thunk tables are
built from the manifests instead of being hand-kept.

## Moving there

Each step ships on its own and keeps everything working.

1. **Hook registry.** Done: `runtime/hookreg.c`. Every wrap and hook owner
   subscribes through it. No behaviour change. Still to do: a name table
   from the recompiler, so a missing site is reported by name.
2. **Lifecycle and config.** `life` and per-mod config sections. Replace the
   frame call list in `host64.c`.
3. **Split services out of the addon host.** `game`, `res`, `chat`,
   `packets`, `input`, overlay drawing into `host/svc/`, built everywhere.
   Delete `addons_none.c`.
4. **Mod manifests and build.** `mods/` folder, generated mod table and
   source lists, per-mod `sites.py`, Config > Mods.
5. **First mods.** Port #345 and #348 into `mods/` (small, good tests of the
   API). Then Sqwt, moving its `d3d8.c`, `user32.c` and back-end edits into
   `render`, `input`, `gameui` and `claims`.
6. **Shim manifests and the first plugin port.**

## Open questions

- Desktop-only loading of native mods from files (dylib/so/dll): worth it,
  or keep everything linked in?
- Lua on Web, Switch and Wii: plain Lua 5.1 without `ffi`, or nothing?
- Which plugin to port first? It sets the shape of the compat exports.
- Should game sites stay pinned per build, or should the version tools try
  every mod's finder on each new build automatically?
