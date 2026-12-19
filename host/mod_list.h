/* The rows of Config > Addons: built mods, then Lua addons (mod_list.c). */
#ifndef XI_MOD_LIST_H
#define XI_MOD_LIST_H

#include "modern.h"

/*
 * The list for modern_set_addons. addons is the addon host's list, or NULL
 * without one. Returns addons as it is when no mod is built.
 */
const struct ModernAddons *mod_list_menu(const struct ModernAddons *addons);

#endif
