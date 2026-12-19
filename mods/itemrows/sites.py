"""Finds the sites the item rows mod needs, by their shape.

  list_init        (wraps) a list's setup once its window is made
  list_set_line    (wraps) a list's rows a page
  list_reposition  (wraps) a window's move (the item details window's)
  list_jump        (wraps) where a key takes a list's cursor
  list_clip        the rows drawn from the cursor
  list_resize      a window's resize
  game_new         the game's operator new
  button_*         a button's constructor, layout, place and size
  list_add_tail    a window's elements' AddTail
  item_ctrl_list   the globals holding the Items menu's and the Mog
  item_ctrl_move   House's list controllers
  item_info        the global holding the item details window
  ui_windows       the open windows' list, as the menus' draw walks it
"""
import re

PATTERNS = {
    'list_init': '56 8B F1 66 8B 46 18 66 8B 4E 20 50 51 8B 4E 08 E8 ? ? ? ? '
                 '8B 56 08 32 C0 88 82 86 00 00 00 8B 4E 08 88 81 85 00 00 00',
    'list_set_line': '66 8B 54 24 04 66 8B 41 20 66 2B C2 66 89 51 18 '
                     '66 89 41 22 79 06 66 C7 41 22 00 00 C2 04 00',
    'list_clip': '66 8B 41 1E 66 8B 51 18 56 57 66 8B 79 20 8D 34 02 '
                 '66 3B F7 66 89 71 1C 7E',
    'make_button': '6A 60 E8 ? ? ? ? 83 C4 04 85 C0 0F 84 ? ? ? ? 56 8B C8 '
                   'E8 ? ? ? ? 8B F8 85 FF 0F 84 ? ? ? ? 66 FF 46 58 53 8B CF '
                   'E8 ? ? ? ? 0F BF 4E 54 8A 86 99 00 00 00 0F BF 56 52 50 '
                   '51 52 8B CF E8 ? ? ? ? 8A 86 99 00 00 00 8B CF 50 '
                   'E8 ? ? ? ? 57 8D 4E 14 E8',
    'list_resize': '83 EC 08 56 8B F1 8D 4E 14 E8 ? ? ? ? 85 C0 89 44 24 08 '
                   'C7 44 24 04 00 00 00 00 0F 84',
    'list_reposition': '83 EC 0C 66 8B 44 24 14 53 55 8B 6C 24 18 56 8B F1 '
                       '57 33 FF 8D 5E 14 66 89 6E 52 8B CB 66 89 46 54',
    'item_open': '8B 44 24 04 56 85 C0 8B F1 75 05 A1 ? ? ? ? 8B C8 89 46 5C '
                 '8B 11 FF 52 54 89 46 64 48 83 F8 10',
    'item_info_use': 'A1 ? ? ? ? 85 C0 74 3E 6A 00 E8 ? ? ? ? 83 C4 04 84 C0 '
                     '75 30 8B 4E 5C 6A 00 6A 00 6A 01 8B 11 FF 12 8B 0D',
    'view_house': '8B 0D ? ? ? ? 6A 00 8B 11 FF 52 58 A1 ? ? ? ? 6A 00 '
                  'C6 40 70 01 88 58 71 8B 44 24 14 8B 0D ? ? ? ? 50 E8',
    'list_jump': '66 8B 54 24 04 56 0F BF 71 18 0F BF C2 57 8D 78 FF '
                 '3B F7 5F 5E 7E ? 66 85 D2 74 ? 8B 49 04 8D 04 80 '
                 '8D 44 81 EC 8B 00 66 39 50 12 75 ? 0F BF 4C 24 08 49 '
                 '83 F9 03 77',
    'windows_draw': '32 DB B9 ? ? ? ? E8 ? ? ? ? 85 C0 89 44 24 0C 74 3A '
                    '8D 44 24 0C B9 ? ? ? ? 50 E8',
}
WRAPS = ('list_init', 'list_set_line', 'list_reposition', 'list_jump')
# The calls in the game's making of a button, from make_button
BUTTON_CALLS = {
    'game_new': 2,
    'button_ctor': 0x15,
    'button_resource': 0x2B,
    'button_locate': 0x43,
    'button_shape': 0x51,
    'list_add_tail': 0x5A,
}
# The globals the instructions name, from where each pattern was found
GLOBALS = {
    'item_ctrl_list': ('item_open', 0xC),
    'item_info': ('item_info_use', 1),
    'item_ctrl_move': ('view_house', 2),
    'ui_windows': ('windows_draw', 3),
}


def pat(text):
    """A byte pattern from hex: ? is any byte."""
    out = b''
    for tok in text.split():
        out += b'.' if tok == '?' else re.escape(bytes.fromhex(tok))
    return out


def find(image):
    """The sites, each found exactly once."""
    at = {name: image.one(pat(text), name) for name, text in PATTERNS.items()}
    addresses = {'list_clip': at['list_clip'],
                 'list_resize': at['list_resize']}
    for name, off in BUTTON_CALLS.items():
        addresses[name] = image.call_target(at['make_button'] + off)
    for name, (site, off) in GLOBALS.items():
        addresses[name] = image.u32(at[site] + off)
    return {'wraps': {k: at[k] for k in WRAPS}, 'addresses': addresses}
