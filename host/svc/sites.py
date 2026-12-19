"""Finds the game sites the host services need, by their shape.

gameui works on the menu manager's windows:

  menu_window_draw  (wraps) one open window's draw, thiscall, no args
  menu_window_tick  its open and slide animation, which the draw calls
  window_hit        (wraps) whether a point is in a window
  window_hit_in     (wraps) the same, each edge moved by an offset
  window_row_at     (wraps) the row under a point
  window_row_point  (wraps) the cursor row's point
  menu_text_draw    (wraps) the lobby windows' text
  compass_draw      (wraps) the compass and the clock beside it

The window draw must call the tick first.
"""
import re
import sys

PATTERNS = {
    'menu_window_draw': '83 EC 24 53 55 56 57 8B E9 E8 ? ? ? ? 66 8B 45 56 '
                        '33 FF 66 3B C7 7E 05 48 66 89 45 56',
    'menu_window_tick': '83 EC 08 56 8B F1 8D 4E 14 E8 ? ? ? ? 85 C0 '
                        '89 44 24 04 0F 84 ? ? ? ? 53 55 8B 6C 24 10',
    'window_hit': '8B 54 24 04 56 0F BF 71 3C 8B 42 04 3B F0 7F 20 '
                  '0F BF 71 40 3B F0 7C 18',
    'window_hit_in': '8B 44 24 08 53 56 8B 74 24 0C 0F BF 58 02 8B 56 04 '
                     '57 0F BF 79 3C 03 FB 3B FA 7F',
    'window_row_at': '83 EC 08 53 55 56 8B F1 8B 0D ? ? ? ? 57 89 74 24 10 '
                     'D9 41 48 D8 1D ? ? ? ? DF E0 25 00 41 00 00',
    'window_row_point': '51 56 57 66 8B 79 4C 8D 71 14 8B CE E8 ? ? ? ? '
                        '85 C0 89 44 24 08 74 22',
    'menu_text_draw': '53 8B 5C 24 08 56 8B 74 24 10 57 8B 7C 24 18 57 56 '
                      '8D 44 24 20 53 8D 4C 24 20 50 51 E8',
    'compass_draw': '81 EC 9C 00 00 00 53 55 56 8B D9 57 89 5C 24 40 E8 '
                    '? ? ? ? 8B CB E8 ? ? ? ? 8B CB E8 ? ? ? ? 8A 43 0D',
}
ADDRESSES = ('menu_window_tick',)


def pat(text):
    """A byte pattern from hex: ? is any byte."""
    out = b''
    for tok in text.split():
        out += b'.' if tok == '?' else re.escape(bytes.fromhex(tok))
    return out


def find(image):
    """The sites, each found exactly once."""
    at = {name: image.one(pat(text), name) for name, text in PATTERNS.items()}
    if image.call_target(at['menu_window_draw'] + 9) != \
            at['menu_window_tick']:
        sys.exit('svc: the window draw does not call its tick')
    return {'wraps': {k: v for k, v in at.items() if k not in ADDRESSES},
            'addresses': {k: at[k] for k in ADDRESSES}}
