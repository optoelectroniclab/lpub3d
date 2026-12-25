#!/usr/bin/env python3
"""Pack an LDraw folder into a parts library archive for LPub3D and LeoCAD.

Usage: make-ldraw-zip.py <ldraw folder> <target zip>

The archive has the layout of the official complete.zip: everything below one
top level folder 'ldraw'. The archive is written to a temporary file, checked
and only then moved to the target name. An existing target is kept as <target>.bak
(unless a .bak already exists, then nothing is changed).
"""
import os
import sys
import zipfile
from concurrent.futures import ThreadPoolExecutor

SKIP_PREFIX = 'mklist'          # parts list tools, not part of the library
REQUIRED = ('parts/1.dat', 'p/stud.dat', 'ldconfig.ldr')


def library_files(folder):
    for root, dirs, names in os.walk(folder):
        dirs.sort()
        for name in sorted(names):
            if not name.lower().startswith(SKIP_PREFIX):
                path = os.path.join(root, name)
                yield path, os.path.relpath(path, folder).replace(os.sep, '/')


def read(path):
    with open(path, 'rb') as file:
        return file.read()


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    folder, target = map(os.path.abspath, sys.argv[1:])
    files = list(library_files(folder))
    names = {name.lower() for _, name in files}
    missing = [name for name in REQUIRED if name not in names]
    if missing:
        sys.exit('%s is not an LDraw library, missing: %s' % (folder, ', '.join(missing)))
    backup = target + '.bak'
    if os.path.exists(target) and os.path.exists(backup):
        sys.exit('%s exists already, please move it away first' % backup)

    temp = target + '.tmp'
    size = 0
    with zipfile.ZipFile(temp, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as archive, \
            ThreadPoolExecutor(8) as pool:
        for start in range(0, len(files), 500):     # limits the memory used
            block = files[start:start + 500]
            for (path, name), data in zip(block, pool.map(read, [path for path, _ in block])):
                info = zipfile.ZipInfo.from_file(path, 'ldraw/' + name)
                info.compress_type = zipfile.ZIP_DEFLATED
                archive.writestr(info, data)
                size += len(data)

    with zipfile.ZipFile(temp) as archive:
        bad = archive.testzip()
        if bad or len(archive.namelist()) != len(files):
            sys.exit('Check of %s failed: %s' % (temp, bad or 'number of files'))

    if os.path.exists(target):
        os.rename(target, backup)
    os.rename(temp, target)
    print('%s: %d files, %.0f MB, packed %.0f MB'
          % (target, len(files), size / 1e6, os.path.getsize(target) / 1e6))


if __name__ == '__main__':
    main()
