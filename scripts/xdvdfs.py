"""Read an original Xbox disc image (XDVDFS): list it, or copy its files out.

    py -3 scripts/xdvdfs.py list    <image.iso>
    py -3 scripts/xdvdfs.py extract <image.iso> <folder> [--only default.xbe]

The image may be the game partition alone (what extract-xiso and most backup
tools write) or a full disc dump, whose game partition starts further in
(XGD1 0x18300000, XGD2 0xFD90000, XGD3 0x2080000). The file system: the volume
descriptor at sector 32 of the partition, "MICROSOFT*XBOX*MEDIA" at both ends;
each directory is a table of entries in a binary tree (left / right subtree
offsets in dwords, start sector, size, attributes, name). Standard library only.
"""
import os
import struct
import sys

SECTOR = 2048
MAGIC = b"MICROSOFT*XBOX*MEDIA"
PARTITIONS = (0, 0x18300000, 0xFD90000, 0x2080000)
ATTR_DIRECTORY = 0x10


def find_partition(f):
    for base in PARTITIONS:
        f.seek(base + 32 * SECTOR)
        if f.read(len(MAGIC)) == MAGIC:
            return base
    raise SystemExit("not an Xbox disc image: no XDVDFS volume descriptor found")


def read_dir(f, base, sector, size):
    """The entries of one directory table as (name, start sector, size, is_dir)."""
    if size == 0:
        return []
    f.seek(base + sector * SECTOR)
    table = f.read(size)
    out, seen, todo = [], set(), [0]
    while todo:
        off = todo.pop()
        if off in seen or off + 14 > len(table):
            continue
        seen.add(off)
        left, right, start, length, attr, nlen = struct.unpack_from("<HHIIBB", table, off)
        if left == 0xFFFF and right == 0xFFFF:      # padding: no entry here
            continue
        name = table[off + 14:off + 14 + nlen].decode("latin-1")
        out.append((name, start, length, bool(attr & ATTR_DIRECTORY)))
        if left:
            todo.append(left * 4)
        if right:
            todo.append(right * 4)
    return out


def walk(f, base, sector, size, prefix=""):
    """Every file under a directory as (path, start sector, size), depth first."""
    for name, start, length, is_dir in sorted(read_dir(f, base, sector, size)):
        path = prefix + name
        if is_dir:
            yield from walk(f, base, start, length, path + "/")
        else:
            yield path, start, length


def root(f):
    base = find_partition(f)
    f.seek(base + 32 * SECTOR + len(MAGIC))
    sector, size = struct.unpack("<II", f.read(8))
    return base, sector, size


def main(argv):
    if len(argv) < 2 or argv[0] not in ("list", "extract") or (argv[0] == "extract" and len(argv) < 3):
        print("usage: xdvdfs.py list <image.iso>\n"
              "       xdvdfs.py extract <image.iso> <folder> [--only default.xbe]")
        return 2
    only = None
    if "--only" in argv:
        i = argv.index("--only")
        only = argv[i + 1].replace("\\", "/").lower()
        argv = argv[:i] + argv[i + 2:]
    with open(argv[1], "rb") as f:
        base, sector, size = root(f)
        files = list(walk(f, base, sector, size))
        if argv[0] == "list":
            for path, start, length in files:
                print("%12d  %s" % (length, path))
            print("%d files, game partition at 0x%X" % (len(files), base))
            return 0
        dest = argv[2]
        done = 0
        for path, start, length in files:
            if only and path.lower() != only:
                continue
            target = os.path.join(dest, *path.split("/"))
            os.makedirs(os.path.dirname(target), exist_ok=True)
            f.seek(base + start * SECTOR)
            left = length
            with open(target, "wb") as out:
                while left:
                    chunk = f.read(min(left, 1 << 22))
                    if not chunk:
                        raise SystemExit("image ends inside %s" % path)
                    out.write(chunk)
                    left -= len(chunk)
            done += 1
        if only and not done:
            raise SystemExit("%s is not on the disc" % only)
        print("%d files extracted to %s" % (done, dest))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
