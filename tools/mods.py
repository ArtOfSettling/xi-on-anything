"""Native mods: the folders under mods/, read from their manifests.

Each mod is mods/<name>/ with a mod.json, its C sources in src/, and
optionally a site finder (sites.py) and the sites it found (sites.json).
See docs/mods.md.

The host services' own sites are found the same way, by host/svc/sites.py
into host/svc/sites.json.

Shims, the Windows DLLs the host stands in for, are listed in
runtime/portable/winapi/shims.json and in the mods' manifests. write()
turns them into the lists LoadLibrary and the addons' ffi.load use.

The build scripts call write() before they compile and add sources() to
the host's sources. Whether a mod is built for a target is decided by the
preprocessor, from generated/build.h and the platform's own defines, so the
source lists are the same for every target and game build.

  python3 tools/mods.py list            each mod, and whether this build
                                        has the sites it needs
  python3 tools/mods.py sites [name]    run the mods' site finders (and
                                        the services', named svc) on
                                        generated/FFXiMain.unpacked.dll and
                                        record the result in their
                                        sites.json
"""
import argparse
import glob
import importlib.util
import json
import os
import re
import sys
import types

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MODS = os.path.join(ROOT, 'mods')
OUT = os.path.join(ROOT, 'generated', 'mods')
IMAGE = os.path.join(ROOT, 'generated', 'FFXiMain.unpacked.dll')
API = os.path.join(ROOT, 'generated', 'xi_mod.h')
SVC = os.path.join(ROOT, 'host', 'svc')
SHIMS = os.path.join(ROOT, 'runtime', 'portable', 'winapi', 'shims.json')
GUEST_DLLS = os.path.join(ROOT, 'generated', 'xi_guest_dlls.inc')
HOST_DLLS = os.path.join(ROOT, 'generated', 'xi_host_dlls.inc')

# The platform names a manifest may list, and the C test for each.
PLATFORMS = {
    'windows': 'defined(_WIN32) && !defined(FFXI_UWP)',
    'xbox': 'defined(FFXI_UWP)',
    'macos': 'defined(__APPLE__) && !defined(FFXI_IOS)',
    'ios': 'defined(FFXI_IOS)',
    'linux': 'defined(__linux__) && !defined(__ANDROID__)',
    'android': 'defined(__ANDROID__)',
    'web': 'defined(__EMSCRIPTEN__)',
    'switch': 'defined(__SWITCH__)',
    'wii': 'defined(FFXI_WII)',
}

# A site is "<section>.<key>". Each section's sites become these defines in
# generated/build.h.
SECTIONS = {'hooks': 'FFXI_HOOK_', 'wraps': 'FFXI_WRAP_',
            'addresses': 'FFXI_'}

NAME = re.compile(r'^[a-z][a-z0-9_]*$')
DLL = re.compile(r'^[a-z0-9_]+\.dll$')


def die(msg):
    raise SystemExit('mods: ' + msg)


def load(folder):
    """The manifest in mods/<folder>/mod.json, checked."""
    path = os.path.join(MODS, folder, 'mod.json')
    with open(path, encoding='utf-8') as f:
        m = json.load(f)
    where = os.path.relpath(path, ROOT)
    if m.get('name') != folder or not NAME.match(folder):
        die(f'{where}: name must be the folder\'s, in a-z, 0-9 and _')
    plats = m.get('platforms', ['*'])
    for p in plats:
        if p != '*' and p not in PLATFORMS:
            die(f'{where}: unknown platform {p!r}')
    needs = m.get('needs', {}).get('sites', [])
    sections = ', '.join(SECTIONS)
    for site in needs:
        sec, _, key = site.partition('.')
        if sec not in SECTIONS or not NAME.match(key):
            die(f'{where}: site {site!r} is not <section>.<key>, with '
                f'section one of {sections}')
    srcs = sorted(
        os.path.relpath(s, os.path.join(MODS, folder)).replace('\\', '/')
        for s in glob.glob(os.path.join(MODS, folder, 'src', '*.c')))
    if not srcs:
        die(f'{where}: no sources in src/')
    return types.SimpleNamespace(
        name=folder, title=m.get('title', folder),
        version=m.get('version', '0'), platforms=plats, sites=needs,
        sources=srcs, shims=check_shims(m.get('shims', []), where))


def check_shims(shims, where):
    """A manifest's shims: each a lower case DLL name, for a side."""
    for sh in shims:
        if not DLL.match(sh.get('dll', '')):
            die(f'{where}: shim {sh!r} needs a lower case "<name>.dll"')
        if not sh.get('guest') and not sh.get('host'):
            dll = sh['dll']
            die(f'{where}: shim {dll} serves neither guest nor host')
    return shims


def all_shims(mods):
    """[(shim, mod or None)]: the core's first, in order."""
    with open(SHIMS, encoding='utf-8') as f:
        core = json.load(f)['shims']
    out = [(sh, None)
           for sh in check_shims(core, os.path.relpath(SHIMS, ROOT))]
    out += [(sh, m) for m in mods for sh in m.shims]
    seen = set()
    for sh, _ in out:
        dll = sh['dll']
        if dll in seen:
            die(f'shim {dll} is listed twice')
        seen.add(dll)
    return out


def dll_list(shims, side):
    """An initializer's entries for one side, a mod's only where it is
    built."""
    lines = ['/* Generated by tools/mods.py from '
             'runtime/portable/winapi/shims.json and the mods\' manifests. '
             'Do not edit. */']
    for sh, m in shims:
        if not sh.get(side):
            continue
        name = sh['dll'] if side == 'guest' else sh['dll'][:-4]
        if m:
            lines += [f'#ifndef XI_MOD_{m.name.upper()}_OFF',
                      f'{c_string(name)},', '#endif']
        else:
            lines.append(f'{c_string(name)},')
    return '\n'.join(lines) + '\n'


def manifests():
    """Every mod, sorted by name."""
    if not os.path.isdir(MODS):
        return []
    return [load(d) for d in sorted(os.listdir(MODS))
            if os.path.isfile(os.path.join(MODS, d, 'mod.json'))]


def wrapper(mod, src):
    """The generated file that builds one of a mod's sources."""
    base = os.path.splitext(os.path.basename(src))[0]
    return f'mod_{mod.name}_{base}.c'


def sources(sep='/'):
    """The host's sources for every mod, for the build scripts."""
    return [sep.join(('generated', 'mods', wrapper(m, s)))
            for m in manifests() for s in m.sources]


def c_string(s):
    return json.dumps(s, ensure_ascii=True)


def site_define(site):
    sec, _, key = site.partition('.')
    return SECTIONS[sec] + key.upper()


def mods_h(mods):
    """XI_MOD_<NAME>_OFF: why a mod is not built here, or undefined."""
    lines = ['/* Generated by tools/mods.py from mods/<name>/mod.json. '
             'Do not edit. */', '#pragma once', '#include "build.h"', '']
    for m in mods:
        off = f'XI_MOD_{m.name.upper()}_OFF'
        first = '#if'
        if '*' not in m.platforms:
            test = ' || '.join(f'({PLATFORMS[p]})' for p in m.platforms)
            lines.append(f'#if !({test})')
            lines.append(f'#define {off} "not made for this platform"')
            first = '#elif'
        for site in m.sites:
            why = c_string('this game build has no ' + site)
            lines.append(f'{first} !defined({site_define(site)})')
            lines.append(f'#define {off} {why}')
            first = '#elif'
        if first == '#elif':
            lines.append('#endif')
        lines.append('')
    return '\n'.join(lines)


def table_c(mods):
    lines = ['/* Generated by tools/mods.py from mods/<name>/mod.json. '
             'Do not edit. */', '#include "../../host/svc/mods.h"',
             '#include "mods.h"', '']
    for m in mods:
        lines += [f'#ifndef XI_MOD_{m.name.upper()}_OFF',
                  f'int mod_{m.name}(void);', '#endif']
    lines += ['', 'const struct xi_mod xi_mods[] = {']
    for m in mods:
        head = (f'\t{{ {c_string(m.name)}, {c_string(m.title)}, '
                f'{c_string(m.version)},')
        off = f'XI_MOD_{m.name.upper()}_OFF'
        lines += [f'#ifdef {off}', f'{head} 0, {off} }},', '#else',
                  f'{head} mod_{m.name}, 0 }},', '#endif']
    if not mods:
        lines.append('\t{ 0, 0, 0, 0, 0 },')
    lines += ['};', '', f'const int xi_nmods = {len(mods)};', '']
    return '\n'.join(lines)


def wrapper_c(mod, src):
    """Builds one mod source, with the wrap slots its manifest needs."""
    slots = []
    for site in mod.sites:
        sec, _, key = site.partition('.')
        if sec == 'wraps':
            slots += [f'extern GuestFn rt_wrap_{key};',
                      f'extern const GuestFn rt_orig_{key};']
    if slots:
        slots = ['#include "../../runtime/runtime.h"'] + slots
    return '\n'.join([
        '/* Generated by tools/mods.py. Do not edit. */',
        '#include "mods.h"', '',
        f'#ifndef XI_MOD_{mod.name.upper()}_OFF', *slots,
        f'#include "../../mods/{mod.name}/{src}"', '#endif', ''])


def put(path, text):
    """Writes a generated file, only if it changed."""
    try:
        with open(path, encoding='utf-8') as f:
            if f.read() == text:
                return
    except OSError:
        pass
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write(text)


def write():
    """generated/mods/: the mods' header, table and source wrappers;
    generated/xi_mod.h, the header mods include; and the shims' DLL
    lists."""
    mods = manifests()
    os.makedirs(OUT, exist_ok=True)
    put(API, '/* Generated by tools/mods.py. Do not edit. */\n'
        '#include "../host/svc/mod.h"\n')
    keep = {'mods.h', 'mods_table.c'}
    put(os.path.join(OUT, 'mods.h'), mods_h(mods))
    put(os.path.join(OUT, 'mods_table.c'), table_c(mods))
    shims = all_shims(mods)
    put(GUEST_DLLS, dll_list(shims, 'guest'))
    put(HOST_DLLS, dll_list(shims, 'host'))
    for m in mods:
        for s in m.sources:
            keep.add(wrapper(m, s))
            put(os.path.join(OUT, wrapper(m, s)), wrapper_c(m, s))
    for old in os.listdir(OUT):
        if old not in keep:
            os.remove(os.path.join(OUT, old))


def finders():
    """[(name, folder, needed sites or None)]: the services', then each
    mod's."""
    return [('svc', SVC, None)] + [(m.name, os.path.join(MODS, m.name),
                                    m.sites) for m in manifests()]


def sites(label):
    """{section: {key: address}} for a game build, from the services' and
    every mod's sites.json."""
    out = {}
    for _, folder, _ in finders():
        path = os.path.join(folder, 'sites.json')
        try:
            with open(path, encoding='utf-8') as f:
                found = json.load(f).get('builds', {}).get(label, {})
        except OSError:
            continue
        for sec, values in found.items():
            out.setdefault(sec, {}).update(values)
    return out


class Image:
    """FFXiMain.dll's unpacked image, for a mod's site finder."""

    def __init__(self, path):
        import pefile  # pylint: disable=import-outside-toplevel
        pe = pefile.PE(path)
        self.base = pe.OPTIONAL_HEADER.ImageBase
        self.data = pe.get_memory_mapped_image()
        self.sections = {
            s.Name.rstrip(b'\0').decode():
                (s.VirtualAddress, s.VirtualAddress + s.Misc_VirtualSize)
            for s in pe.sections}

    def find(self, rx, section='.text'):
        """The addresses where the regex rx matches in a section."""
        lo, hi = self.sections[section]
        return [self.base + lo + m.start()
                for m in re.finditer(rx, self.data[lo:hi], re.S)]

    def u32(self, at):
        """The 32-bit value at address at."""
        return int.from_bytes(self.data[at - self.base:at - self.base + 4],
                              'little')

    def call_target(self, at):
        """Where the call (E8) at address at goes. Stops the run if there
        is no call there."""
        if self.data[at - self.base] != 0xE8:
            die(f'no call at 0x{at:08x}')
        rel = int.from_bytes(self.data[at - self.base + 1:at - self.base + 5],
                             'little', signed=True)
        return at + 5 + rel

    def one(self, rx, what, section='.text'):
        """The one address where rx matches. Stops the run otherwise."""
        hits = self.find(rx, section)
        if len(hits) != 1:
            die(f'{what}: {len(hits)} matches, want 1')
        return hits[0]


def run_finder(name, folder, needs, image, label, dry_run):
    """Runs one sites.py and records what it found in its sites.json."""
    path = os.path.join(folder, 'sites.py')
    spec = importlib.util.spec_from_file_location(f'mod_{name}_sites', path)
    finder = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(finder)
    found = {sec: {k: v if isinstance(v, str) else f'0x{v:08x}'
                   for k, v in values.items()}
             for sec, values in finder.find(image).items()}
    got = {f'{sec}.{key}' for sec, values in found.items() for key in values}
    extra = got - set(needs) if needs is not None else set()
    if extra:
        die(f'{name}: found {sorted(extra)}, which mod.json does not '
            'list in needs.sites')
    print(json.dumps({name: found}, indent=2))
    if dry_run:
        return
    out = os.path.join(folder, 'sites.json')
    try:
        with open(out, encoding='utf-8') as f:
            table = json.load(f)
    except OSError:
        table = {'builds': {}}
    table['builds'][label] = found
    table['builds'] = dict(sorted(table['builds'].items()))
    with open(out, 'w', encoding='utf-8', newline='\n') as f:
        json.dump(table, f, indent=2)
        f.write('\n')
    print(f'mods: wrote build {label} in {os.path.relpath(out, ROOT)}')


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n', maxsplit=1)[0])
    sub = ap.add_subparsers(dest='cmd', required=True)
    sub.add_parser('list')
    sp = sub.add_parser('sites')
    sp.add_argument('name', nargs='?')
    sp.add_argument('--dry-run', action='store_true')
    args = ap.parse_args()

    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import buildinfo  # pylint: disable=import-outside-toplevel
    build = buildinfo.current()
    mods = manifests()
    if args.cmd == 'list':
        have = buildinfo.known()[build['build']]
        for m in mods:
            missing = [s for s in m.sites
                       if s.partition('.')[2]
                       not in have.get(s.partition('.')[0], {})]
            state = 'missing ' + ', '.join(missing) if missing else 'ok'
            print(f'{m.name:16} {m.version:8} {state}')
        return
    picked = [f for f in finders() if not args.name or f[0] == args.name]
    if not picked:
        die(f'no mod {args.name!r}')
    image = Image(IMAGE)
    for name, folder, needs in picked:
        if os.path.isfile(os.path.join(folder, 'sites.py')):
            run_finder(name, folder, needs, image, build['build'],
                       args.dry_run)


if __name__ == '__main__':
    main()
