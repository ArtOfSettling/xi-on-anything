# Native mods

A mod is C code that changes or adds to the game. It is linked into the
client at build time, so it runs on every platform, including the ones that
cannot load code at run time (iOS, consoles, the web).

Mods build on the host services in `host/svc/`: frame steps, settings,
commands, chat, packets, input, overlay layers, drawing, panels (part of the
interface in a box over the world) and game state. Lua addons are separate
(see [addons.md](addons.md)).

## A mod's folder

```
mods/<name>/
  mod.json     the manifest
  src/*.c      the mod's code
  sites.py     optional: finds the game sites it needs
  sites.json   optional: what sites.py found, per game build
```

`mod.json`:

```json
{
  "name": "mapbox",
  "title": "Map box",
  "version": "1.0",
  "platforms": ["*"],
  "needs": {"sites": ["wraps.map_image", "hooks.map_close"]}
}
```

- `name` is the folder's name: lower case letters, digits and `_`.
- `platforms` is `*` or a list of `windows`, `xbox`, `macos`, `ios`,
  `linux`, `android`, `web`, `switch` and `wii`. Default `*`.
- `needs.sites` lists the game sites the mod uses, as `<section>.<key>` of
  a build's `hooks`, `wraps` or `addresses`.

## The code

Include `xi_mod.h` and define the entry point:

```c
#include "xi_mod.h"

static void step(void)
{
	/* every frame */
}

int mod_mapbox(void)
{
	life_add(LIFE_FRAME, LIFE_ORDER_NORMAL, "mapbox", step);
	return 0;
}
```

It runs once at setup. Return -1 if the mod cannot run. Everything else is
added through the services from there. Settings go in the mod's own section
of `mods.cfg` (`config_get("mapbox", ...)`).

A site in `wraps` gives the mod two slots: `rt_orig_<key>`, the game's
function, and `rt_wrap_<key>`, which the mod sets to its own. An address
is `FFXI_<KEY>`.

A mod can add a row to a Config page with `config_row_add()`. The row saves
to the mod's section of `mods.cfg`.

Every file in `src/` is built. Use no `#ifdef` for platforms or sites: the
manifest says those.

## Built or not

The build scripts run `tools/mods.py`, which writes `generated/mods/`. A mod
is built only for its platforms and only for game builds that have all its
sites. When it is not built, the log says why:

```
[mods] mapbox: not built: this game build has no wraps.map_image
```

## On and off

Built mods are listed on Config > Addons, above the Lua addons. Each is on
unless `mods.cfg` in the data folder says otherwise:

```
[mods]
mapbox=off
```

A change applies at the next start. The row says Restart until then.

## Game sites

A mod's `sites.py` finds its sites in a game build, so a new client build
needs no hand-made addresses:

```python
def find(image):
    at = image.one(rb'\x55\x8b\xec...', 'map image draw')
    return {'wraps': {'map_image': at}}
```

`image.find(rx, section='.text')` returns every match's address and
`image.one` the only one. `find` returns the sites the mod brings. Each must
be in `needs.sites`, which may also name sites the build already has.

```bash
python3 tools/mods.py sites
```

runs each mod's finder on the prepared build and records the result in its
`sites.json`. The build merges these into the build's own sites, so mods add
sites without editing `recomp/meta/builds.json`. `python3 tools/mods.py
list` shows each mod and any site this build lacks.

## Shims

A shim is a Windows DLL the host stands in for. There are two sides:

- **guest**: the game and translated code reach it with `LoadLibrary` and
  `GetProcAddress`. Its functions are `ShimDef` tables in
  `runtime/portable/winapi/`.
- **host**: an addon's `ffi.load` of it gets the host's own exports, such
  as `host/addons/win32_ffi.c` and `gdifont_ffi.c`.

The list is `runtime/portable/winapi/shims.json`. A mod that serves a DLL,
such as a plugin port with exports for addons, adds it to its manifest:

```json
"shims": [{"dll": "gdifonttexture.dll", "host": true}]
```

`tools/mods.py` writes both sides' lists into `generated/`. A mod's DLLs
are listed only where the mod is built. A DLL may be listed once. Add
guest DLLs at the end of `shims.json`: their order sets module handles.
