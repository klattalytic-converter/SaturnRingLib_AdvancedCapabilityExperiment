#!/usr/bin/env python3
"""Regenerate the vendored Yaul files of this module from a libyaul checkout.

usage:
  python3 tools/import.py <libyaul>               update INC/ and src/ in place
  python3 tools/import.py <libyaul> --check       compare only, change nothing
  python3 tools/import.py <libyaul> --out <dir>   write the vendored tree to <dir>
  python3 tools/import.py <libyaul> --out <dir> --no-patches

<libyaul> is the top folder of a libyaul source tree (it holds VERSION,
libyaul/, libbcl/, ...). See IMPORT.txt for the steps and the patch list.
"""

import argparse
import os
import re
import shutil
import sys
import tempfile

MODULE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# Hand-written files under INC/ and src/; an update never touches them.
AUTHORED = {
    "INC/yaul_compat/cdefs.h",
    "INC/yaul_compat/srl_guard.h",
    "INC/yaul_srl/dbgio.h",
    "src/fiber/master_stack.sx",
    "src/menu/dbgio_srl.cxx",
}

CPU = "libyaul/scu/bus/cpu/cpu/"
GAMEMATH = "libyaul/gamemath/"
GAMEMATH_SOURCES = [
    "color/color.c",
    "fix16/fix16.c",
    "fix16/fix16_mat33.c",
    "fix16/fix16_mat43.c",
    "fix16/fix16_plane.c",
    "fix16/fix16_quat.c",
    "fix16/fix16_sin.inc",
    "fix16/fix16_sqrt.c",
    "fix16/fix16_str.c",
    "fix16/fix16_trig.c",
    "fix16/fix16_vec2.c",
    "fix16/fix16_vec3.c",
    "int16.c",
    "int32.c",
    "math3d.c",
    "uint16.c",
    "uint32.c",
]

# (upstream path, module path)
FILES = [(GAMEMATH + f, "src/gamemath/" + os.path.basename(f)) for f in GAMEMATH_SOURCES] + [
    # shared.mk turns both fix16_vec3.c and fix16_vec3.cxx into fix16_vec3.o
    (GAMEMATH + "fix16/c++/fix16_vec3.cxx", "src/gamemath/fix16_vec3_cxx.cxx"),
    (GAMEMATH + "gamemath.h", "INC/gamemath.h"),
    ("libbcl/huffman.c", "src/bcl/huffman.c"),
    ("libbcl/lz.c", "src/bcl/lz.c"),
    ("libbcl/prs.c", "src/bcl/prs.c"),
    ("libbcl/rle.c", "src/bcl/rle.c"),
    ("libbcl/bcl.h", "INC/bcl.h"),
    ("libtga/tga.c", "src/tga/tga.c"),
    ("libtga/tga.h", "INC/tga.h"),
    ("libyaul/libc/crc/crc.c", "src/crc/crc.c"),
    ("libyaul/libc/libc/crc.h", "INC/crc.h"),
    ("libyaul/libc/prng/prng_xorshift32.c", "src/prng/prng_xorshift32.c"),
    ("libyaul/libc/prng/prng_xorwow.c", "src/prng/prng_xorwow.c"),
    ("libyaul/libc/libc/prng.h", "INC/prng.h"),
    ("libfiber/fiber.c", "src/fiber/fiber.c"),
    ("libfiber/context_switch.sx", "src/fiber/context_switch.sx"),
    ("libfiber/fiber.h", "INC/fiber.h"),
    ("libmenu/menu.c", "src/menu/menu.c"),
    ("libmenu/scroll_menu.c", "src/menu/scroll_menu.c"),
    ("libmenu/menu.h", "INC/menu.h"),
    ("libmenu/scroll_menu.h", "INC/scroll_menu.h"),
    ("libyaul/scu/scu/map.h", "INC/scu/map.h"),
] + [(CPU + h, "INC/cpu/" + h) for h in
     ["divu.h", "dual.h", "frt.h", "instructions.h", "intc.h", "map.h", "registers.h", "which.h"]]

# Every header under libyaul/gamemath/gamemath/ is vendored as INC/gamemath/...
GAMEMATH_HEADERS = GAMEMATH + "gamemath/"

# Headers that declare functions for hardware SGL or SRL drive. The suffix
# names the section of INC/yaul_compat/srl_guard.h that each one enables.
GUARDED = {
    "INC/cpu/divu.h": "CPU_DIVU",
    "INC/cpu/dual.h": "CPU_DUAL",
    "INC/cpu/frt.h": "CPU_FRT",
    "INC/cpu/intc.h": "CPU_INTC",
    "INC/cpu/registers.h": "CPU_REGISTERS",
}

GUARD_HOOK = "\n/* Added for SRL, see yaul_compat/srl_guard.h */\n#define YAUL_SRL_HDR_%s\n#include <yaul_compat/srl_guard.h>\n"

INCLUDE_RE = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]', re.M)


def file_list(yaul):
    files = list(FILES)
    root = os.path.join(yaul, GAMEMATH_HEADERS)
    for dirpath, _, names in os.walk(root):
        for name in sorted(names):
            if name.endswith(".h"):
                rel = os.path.relpath(os.path.join(dirpath, name), yaul).replace(os.sep, "/")
                files.append((rel, "INC/gamemath/" + rel[len(GAMEMATH_HEADERS):]))
    return sorted(files, key=lambda f: f[1])


def transform(module_path, text):
    # Yaul's own sys/cdefs.h is never on the include path (it would replace
    # newlib's for all of SRL); the compat header adds the missing macros.
    text = re.sub(r"#include\s*<sys/cdefs\.h>", "#include <yaul_compat/cdefs.h>", text)
    if module_path in GUARDED:
        text = text.rstrip("\n") + "\n" + GUARD_HOOK % GUARDED[module_path]
    return text


# Folders a Yaul build puts on the include path, without Yaul's libc headers
# (those are replaced by newlib's, apart from crc.h and prng.h in FILES).
YAUL_INCLUDE_ROOTS = ["libyaul", "libyaul/gamemath", "libyaul/scu", "libyaul/scu/bus/b/vdp", "libyaul/scu/bus/cpu",
                      "libyaul/scu/bus/cpu/smpc", "libyaul/kernel", "libyaul/kernel/dbgio",
                      "libbcl", "libtga", "libfiber", "libmenu", "libmic3d"]


def check_closure(yaul, tree, paths):
    """Fail if a vendored file includes a Yaul header that is not vendored."""
    have = {p[len("INC/"):] for p in paths if p.startswith("INC/")}
    missing = []
    for p in paths:
        local_dir = os.path.dirname(p)
        for inc in INCLUDE_RE.findall(read(os.path.join(tree, p))):
            if inc in have or os.path.exists(os.path.join(tree, local_dir, inc)):
                continue
            if any(os.path.isfile(os.path.join(yaul, root, inc)) for root in YAUL_INCLUDE_ROOTS):
                missing.append("%s includes <%s>" % (p, inc))
    if missing:
        sys.exit("import: Yaul headers needed but not vendored (add them to FILES):\n  " + "\n  ".join(missing))


def read(path):
    with open(path, encoding="utf-8", newline="") as f:
        return f.read()


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="") as f:
        f.write(text)


HUNK_RE = re.compile(r"^@@ -(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))? @@")


def apply_patch(tree, patch_file):
    """Apply a unified diff (paths a/... b/... relative to the module root).
    Context must match exactly; there is no fuzz."""
    lines = read(patch_file).splitlines(keepends=True)
    name = os.path.basename(patch_file)
    i = 0
    while i < len(lines):
        if not (lines[i].startswith("--- ") and i + 1 < len(lines) and lines[i + 1].startswith("+++ ")):
            i += 1
            continue
        target = lines[i + 1][4:].split("\t")[0].strip()
        target = target[2:] if target.startswith("b/") else target
        path = os.path.join(tree, target)
        if not os.path.isfile(path):
            sys.exit("import: %s: %s is not a vendored file" % (name, target))
        old_lines = read(path).splitlines(keepends=True)
        out, pos = [], 0
        i += 2
        while i < len(lines) and lines[i].startswith("@@"):
            m = HUNK_RE.match(lines[i])
            old_len, new_len = int(m.group(2) or 1), int(m.group(4) or 1)
            start = int(m.group(1)) - 1 if old_len else int(m.group(1))
            i += 1
            old, new, last = [], [], None
            while i < len(lines) and (len(old) < old_len or len(new) < new_len or lines[i].startswith("\\")):
                tag, body = lines[i][:1], lines[i][1:]
                if tag == "\\":
                    # The marker changes the previous hunk line, so it cannot be the first line of a hunk.
                    if last is None:
                        sys.exit("import: %s: malformed hunk near line %d" % (name, i + 1))
                    # "\ No newline at end of file" applies to the line before it
                    for lst in last:
                        lst[-1] = lst[-1].rstrip("\n")
                elif tag in (" ", "-", "+"):
                    last = {" ": (old, new), "-": (old,), "+": (new,)}[tag]
                    for lst in last:
                        lst.append(body)
                else:
                    sys.exit("import: %s: malformed hunk near line %d" % (name, i + 1))
                i += 1
            if old_lines[start:start + len(old)] != old:
                sys.exit("import: %s does not apply to %s at line %d; rebase the patch (see IMPORT.txt)"
                         % (name, target, start + 1))
            out += old_lines[pos:start] + new
            pos = start + len(old)
        write(path, "".join(out + old_lines[pos:]))


def build_tree(yaul, dest, patches=True):
    paths = []
    for src, dst in file_list(yaul):
        write(os.path.join(dest, dst), transform(dst, read(os.path.join(yaul, src))))
        paths.append(dst)
    if patches:
        patch_dir = os.path.join(MODULE, "patches")
        for name in sorted(os.listdir(patch_dir)):
            if name.endswith(".patch"):
                apply_patch(dest, os.path.join(patch_dir, name))
        check_closure(yaul, dest, paths)
    return paths


def vendored_now():
    found = []
    for top in ("INC", "src"):
        for dirpath, _, names in os.walk(os.path.join(MODULE, top)):
            for name in names:
                rel = os.path.relpath(os.path.join(dirpath, name), MODULE).replace(os.sep, "/")
                if rel not in AUTHORED and not rel.endswith(".o"):
                    found.append(rel)
    return sorted(found)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("libyaul")
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--out")
    ap.add_argument("--no-patches", action="store_true")
    args = ap.parse_args()

    yaul = os.path.abspath(args.libyaul)
    version_file = os.path.join(yaul, "VERSION")
    if not os.path.isfile(version_file):
        sys.exit("import: %s has no VERSION file; pass the top folder of libyaul" % yaul)
    version = read(version_file).strip()

    if args.out:
        out = os.path.abspath(args.out)
        if os.path.exists(out) and os.listdir(out):
            sys.exit("import: %s is not empty" % out)
        paths = build_tree(yaul, out, not args.no_patches)
        print("import: libyaul %s, %d files written to %s" % (version, len(paths), out))
        return

    with tempfile.TemporaryDirectory() as tmp:
        paths = build_tree(yaul, tmp)
        current = vendored_now()
        if args.check:
            diffs = sorted(set(paths) ^ set(current))
            diffs += [p for p in sorted(set(paths) & set(current))
                      if read(os.path.join(tmp, p)) != read(os.path.join(MODULE, p))]
            for p in diffs:
                print("differs: " + p)
            print("import: libyaul %s, %d vendored files, %d differ" % (version, len(paths), len(diffs)))
            sys.exit(1 if diffs else 0)
        for p in current:
            os.remove(os.path.join(MODULE, p))
        for p in paths:
            write(os.path.join(MODULE, p), read(os.path.join(tmp, p)))
    shutil.copyfile(os.path.join(yaul, "LICENSE"), os.path.join(MODULE, "LICENSE-Yaul.txt"))
    print("import: libyaul %s, %d vendored files updated; update the version in IMPORT.txt" % (version, len(paths)))


if __name__ == "__main__":
    main()
