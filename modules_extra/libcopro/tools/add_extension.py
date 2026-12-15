#!/usr/bin/env python3
"""Points a built Saturn disc image at libcopro's disc extension.

  add_extension.py GAME.iso [--name COPRO.ENC]

The image must already hold COPRO.ENC in its root directory (SRL copies the module's data/ folder
there). The CD-Block firmware reads two fields of the disc's system ID that the BIOS ignores:
+0xF8 the frame address (FAD) of the extension and +0xFC its length in bytes. This tool fills them
in and writes GAME-copro.cue next to the image (one Mode 1 data track pointing at the .iso).

SRL's module.mk runs it right after the ISO is made, before SRL converts the ISO into its raw
.bin/.cue, so those carry the two fields as well (with any CD-DA tracks).

On a modchipped Saturn the CD-Block accepts the burned disc as genuine, loads COPRO.ENC, decodes it
and runs it: libcopro's resident firmware is then waiting for Copro::System::Init().

Standard library only; the image is patched in place (8 bytes).
"""
import argparse
import pathlib
import struct
import sys

SECTOR = 2048
PVD_SECTOR = 16
SYSTEM_ID = b"SEGA SEGASATURN"
# System ID bytes +0xF8/+0xFC are reserved for the BIOS; the extension firmware reads FAD (LBA + 150) and length there.
EXTENSION_FIELDS = 0xF8
LEAD_IN_FRAMES = 150            # FAD counts the 2-second lead-in before LBA 0
DIR_RECORD_MIN = 34


class DiscError(Exception):
    pass


def read_at(f, offset, size):
    f.seek(offset)
    data = f.read(size)
    if len(data) != size:
        raise DiscError(f"the image ends before byte {offset + size}")
    return data


def root_directory(f):
    """LBA and size of the root directory, from the primary volume descriptor."""
    pvd = read_at(f, PVD_SECTOR * SECTOR, SECTOR)
    if pvd[0] != 1 or pvd[1:6] != b"CD001":
        raise DiscError("not an ISO 9660 image (no primary volume descriptor at sector 16)")
    root = pvd[156:156 + DIR_RECORD_MIN]
    return struct.unpack_from("<I", root, 2)[0], struct.unpack_from("<I", root, 10)[0]


def find_file(f, name):
    """LBA and size of a file in the root directory of an ISO 9660 image."""
    lba, size = root_directory(f)
    directory = read_at(f, lba * SECTOR, size)
    at = 0
    while at < len(directory):
        n = directory[at]
        if n == 0:                          # records never cross a sector: skip the padding
            at = (at // SECTOR + 1) * SECTOR
            continue
        record = directory[at:at + n]
        if n < DIR_RECORD_MIN or len(record) < n or DIR_RECORD_MIN - 1 + record[32] > n:
            raise DiscError(f"damaged root directory record at byte {at}")
        ident = record[33:33 + record[32]].decode("ascii", "replace").split(";")[0]
        if ident.upper() == name.upper():
            return struct.unpack_from("<I", record, 2)[0], struct.unpack_from("<I", record, 10)[0]
        at += n
    raise DiscError(f"{name} is not in the image's root directory: is libcopro in MODULES_EXTRA?")


def patch(path, name):
    with open(path, "r+b") as f:
        if read_at(f, 0, len(SYSTEM_ID)) != SYSTEM_ID:
            raise DiscError("the image doesn't start with a Saturn system ID (IP.BIN)")
        lba, size = find_file(f, name)
        image_bytes = f.seek(0, 2)
        if size == 0 or (lba * SECTOR + size) > image_bytes:
            raise DiscError(f"{name} has a bad extent (LBA {lba}, {size} bytes)")
        fad = lba + LEAD_IN_FRAMES
        old = struct.unpack(">II", read_at(f, EXTENSION_FIELDS, 8))
        if old != (0, 0) and old != (fad, size):
            print(f"{path.name}: replacing extension fields FAD {old[0]}, {old[1]} bytes")
        f.seek(EXTENSION_FIELDS)
        f.write(struct.pack(">II", fad, size))
    return lba, fad, size


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("iso")
    ap.add_argument("--name", default="COPRO.ENC")
    a = ap.parse_args(argv)
    path = pathlib.Path(a.iso)
    try:
        lba, fad, size = patch(path, a.name)
        cue = path.with_name(path.stem + "-copro.cue")
        cue.write_text(f'FILE "{path.name}" BINARY\n  TRACK 01 MODE1/2048\n    INDEX 01 00:00:00\n')
    except (OSError, DiscError) as e:
        print(f"add_extension.py: {path}: {e}", file=sys.stderr)
        return 1
    print(f"{path.name}: {a.name} at LBA {lba} (FAD {fad}), {size} bytes; wrote {cue.name}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
