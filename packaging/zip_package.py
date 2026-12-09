"""zip_package.py SRC_DIR OUT.zip - zip a folder under its own name, marking
gsgrun and shell scripts executable so they keep the flag when unzipped on Linux."""
import os
import sys
import zipfile

src, out = os.path.abspath(sys.argv[1]), sys.argv[2]
top = os.path.basename(src)
with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED) as z:
    for root, dirs, files in os.walk(src):
        dirs.sort()
        for f in sorted(files):
            p = os.path.join(root, f)
            arc = top + '/' + os.path.relpath(p, src).replace(os.sep, '/')
            zi = zipfile.ZipInfo.from_file(p, arc)
            zi.create_system = 3
            execable = f == 'gsgrun' or f.endswith('.sh')
            zi.external_attr = (0o100755 if execable else 0o100644) << 16
            zi.compress_type = zipfile.ZIP_DEFLATED
            with open(p, 'rb') as fh:
                z.writestr(zi, fh.read())
print(out, os.path.getsize(out))
