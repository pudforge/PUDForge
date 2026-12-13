# Copies the icons the editor uses from tools/icongen/out/ into src/PUDForgeApp/res/, then makes the macOS and Linux
# app icons from the new .ico (tools/make_icns.py, tools/make_linux_icons.py).
# Run it after build.mjs made new icons:  python tools/import_icons.py [out folder]
# The program embeds the .ico (src/PUDForgeApp/res/pudforge.rc) and the build copies the atlases beside it; build it
# again after the import.
import pathlib
import shutil
import subprocess
import sys

root = pathlib.Path(__file__).resolve().parents[1]
out = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else root / 'tools' / 'icongen' / 'out'
res = root / 'src' / 'PUDForgeApp' / 'res'
res.mkdir(parents=True, exist_ok=True)

files = [out / 'app' / 'pudforge.ico', out / 'app' / 'pudforge-document.ico', out / 'ui' / 'ui_icons.h']
files += [out / 'ui' / f'atlas-{size}.png' for size in (16, 20, 24, 32, 40, 48, 64)]
for f in files:
    if not f.exists():
        raise SystemExit(f'missing: {f} (run node tools/icongen/build.mjs)')
    shutil.copyfile(f, res / f.name)
    print('copied', f.relative_to(root), '->', (res / f.name).relative_to(root))

# The .icns and the Linux icons come from the .ico just copied, so all three systems show the same picture.
for tool in ('make_icns.py', 'make_linux_icons.py'):
    subprocess.run([sys.executable, '-I', str(root / 'tools' / tool)], check=True)
