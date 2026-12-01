"""Repair ZIP entry names written by Windows tar in the ANSI code page.

bsdtar on Windows can store non-ASCII names in the local code page while still
setting the UTF-8 flag, so extractors show mojibake. Rewrite the archive with
names decoded back from CP437 to UTF-8/GBK.
"""
import os
import sys
import tempfile
import zipfile


def repair(name):
    try:
        raw = name.encode("cp437")
    except UnicodeEncodeError:
        return name
    for encoding in ("utf-8", "gbk"):
        try:
            candidate = raw.decode(encoding)
        except UnicodeDecodeError:
            continue
        if candidate != name:
            return candidate
    return name


def main(path):
    source = zipfile.ZipFile(path)
    handle, temporary = tempfile.mkstemp(suffix=".zip", dir=os.path.dirname(os.path.abspath(path)))
    os.close(handle)
    changed = 0
    try:
        with zipfile.ZipFile(temporary, "w", zipfile.ZIP_DEFLATED) as target:
            for info in source.infolist():
                fixed = repair(info.filename)
                if fixed != info.filename:
                    changed += 1
                clone = zipfile.ZipInfo(fixed, info.date_time)
                clone.compress_type = info.compress_type
                clone.external_attr = info.external_attr
                clone.create_system = info.create_system
                clone.internal_attr = info.internal_attr
                data = b"" if info.is_dir() else source.read(info)
                target.writestr(clone, data)
    except BaseException:
        os.remove(temporary)
        raise
    finally:
        source.close()
    os.replace(temporary, path)
    print(f"ZIP names repaired: {changed}")
    return changed


if __name__ == "__main__":
    main(sys.argv[1])
