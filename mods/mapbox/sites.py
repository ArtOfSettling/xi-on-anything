"""Finds the sites the map box mod needs, by their shape.

The mod works on the map's own window (YkWndImage in the PS2 client's
names):

  map_image       (wraps) the map's picture and markers draw
  map_limits      (wraps) the pan's and the cursor's limits (CalcLimit)
  map_close       (wraps) the map's close, which saves its zoom
  analog_key      (wraps) the keys' tilt read (GetAnalogKey)
  map_draw        the zone map's draw, its vtable's slot 4
  map_zoom        the map's zoom about its cursor
  map_glide       the glide that brings a place under the cursor
  map_set_player  your marker from where you are
  key_level       the keys' level global that GetAnalogKey reads
  map_pan_key_x   the return addresses of the map's two scrolling
  map_pan_key_y   key reads

The map's draw must call the picture's draw, and its key reads must call
GetAnalogKey.
"""
import re
import sys

PATTERNS = {
    'map_limits': '83 EC 08 53 8B 99 8C 00 00 00 85 DB 0F 84',
    'map_draw': '56 8B F1 E8 ? ? ? ? 8B CE E8 ? ? ? ? 8B CE 5E E9',
    'map_image': '51 A1 ? ? ? ? 56 57 6A 02 8B 40 0C 8B F1 6A',
    'map_zoom': '51 D9 44 24 08 56 8B F1 D8 46 58 8B 46 58 89 44 24 04 '
                'D9 56 58 D8 5E 60',
    'map_glide': '51 56 8B F1 0F BF 46 7C 0F BF 4E 7E 89 44 24 04 '
                 'DB 44 24 04',
    'map_close': '8A 44 24 04 56 84 C0 8B F1 74 ? 8B 46 08 66 C7 86 '
                 '04 01 00 00 08 00',
    'pan_keys': '6A 79 6A 26 E8 ? ? ? ? D9 5C 24 ? 6A 7A 6A 26 E8',
    'analog_key': '51 8B 44 24 0C 8B 15',
    'map_set_player': '51 53 8A 5C 24 0C 56 8B F1 84 DB C6 44 24 0B 01 '
                      '0F 84 ? ? ? ? B9 ? ? ? ? E8 ? ? ? ? 85 C0 66 C7 '
                      '86 74 06 00 00 9F 00',
}
WRAPS = ('map_image', 'map_limits', 'map_close', 'analog_key')


def pat(text):
    """A byte pattern from hex: ? is any byte."""
    out = b''
    for tok in text.split():
        out += b'.' if tok == '?' else re.escape(bytes.fromhex(tok))
    return out


def find(image):
    """The sites, each found exactly once and agreeing as one map's code."""
    at = {name: image.one(pat(text), name) for name, text in PATTERNS.items()}
    if image.call_target(at['map_draw'] + 3) != at['map_image']:
        sys.exit("mapbox: the map's draw does not call the picture's draw")
    for off in (4, 0x11):
        if image.call_target(at['pan_keys'] + off) != at['analog_key']:
            sys.exit("mapbox: the map's key reads do not call GetAnalogKey")
    keys = at.pop('pan_keys')
    addresses = {k: v for k, v in at.items() if k not in WRAPS}
    addresses['key_level'] = image.u32(at['analog_key'] + 7)
    addresses['map_pan_key_x'] = keys + 9
    addresses['map_pan_key_y'] = keys + 0x16
    return {'wraps': {k: at[k] for k in WRAPS}, 'addresses': addresses}
