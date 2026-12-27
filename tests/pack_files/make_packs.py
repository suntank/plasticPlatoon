"""Two packs with the same files in opposite order. usage: make_packs.py <folder>"""
import sys
import zipfile

names = [f"models/thing{i:04}/Skin.pcx" for i in range(2000)]
for pack, order in (("one.pk3", names), ("two.pk3", names[::-1])):
    with zipfile.ZipFile(f"{sys.argv[1]}/{pack}", "w", zipfile.ZIP_DEFLATED) as target:
        for name in order:
            target.writestr(name, f"{name} " * 20)
