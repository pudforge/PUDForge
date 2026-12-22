# Copies the UI icons the editor uses from tools/icongen/out/ into src/PUDForgeApp/res/. The app icon is not made
# here: it is the pixel-art scroll, by tools/make_app_icon.py.
# Run it after build.mjs made new icons:  python tools/import_icons.py [out folder]
# The program embeds the .ico (src/PUDForgeApp/res/pudforge.rc) and the build copies the atlases beside it; build it
# again after the import.
import pathlib
import shutil
import sys

root = pathlib.Path(__file__).resolve().parents[1]
out = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else root / 'tools' / 'icongen' / 'out'
res = root / 'src' / 'PUDForgeApp' / 'res'
res.mkdir(parents=True, exist_ok=True)

files = [out / 'ui' / 'ui_icons.h']
files += [out / 'ui' / f'atlas-{size}.png' for size in (16, 20, 24, 32, 40, 48, 64)]
for f in files:
    if not f.exists():
        raise SystemExit(f'missing: {f} (run node tools/icongen/build.mjs)')
    shutil.copyfile(f, res / f.name)
    print('copied', f.relative_to(root), '->', (res / f.name).relative_to(root))
