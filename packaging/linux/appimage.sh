#!/bin/bash
# The Linux AppImage (x86_64), after StarDraft's tools/ci/linux_appimage.sh: the program's folder as the tar has it
# (PUDForge, res/, user-guide.html, icons/) in usr/lib/pudforge, the .desktop file, the icons and the .pud file type
# in usr/share, then appimagetool. Build on the oldest system the AppImage is for (its glibc) with the C++ library
# linked in (-static-libstdc++ -static-libgcc). SDL loads the rest itself (X11, Wayland, Vulkan, D-Bus, the sound)
# and libcurl is loaded at run time: the AppImage takes them from the system.
#
# usage: packaging/linux/appimage.sh <program folder> <out.AppImage> [<appimagetool>]
#   appimagetool: its file, else it is downloaded (AppImage/appimagetool's "continuous" release).

set -euo pipefail
program=$1
out=$2
tool=${3:-}
id=io.github.pudforge.PUDForge
here=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d "${RUNNER_TEMP:-${TMPDIR:-/tmp}}/pudforge-appimage.XXXXXX")
trap 'rm -rf "$work"' EXIT
app=$work/AppDir
case "$out" in /*) ;; *) out="$PWD/$out" ;; esac

test -x "$program/PUDForge" || { echo "no program at $program/PUDForge" >&2; exit 1; }
ls "$program/res/"atlas-*.png >/dev/null

mkdir -p "$app/usr/lib/pudforge" "$app/usr/share/applications" "$app/usr/share/mime/packages" "$app/usr/share/icons"
cp -r "$program/." "$app/usr/lib/pudforge/"
# (the program copies its icons from icons/ beside it when the user asks for the .pud file type)
[ -d "$app/usr/lib/pudforge/icons/hicolor" ] || cp -r "$here/icons" "$app/usr/lib/pudforge/icons"
cp -r "$here/icons/hicolor" "$app/usr/share/icons/"
cp "$here/$id.desktop" "$app/usr/share/applications/"
cp "$here/$id.xml" "$app/usr/share/mime/packages/"

# The AppDir's root: the program's start (AppRun), its .desktop file and its icon.
cat > "$app/AppRun" <<'EOF'
#!/bin/sh
here=$(dirname "$(readlink -f "$0")")
exec "$here/usr/lib/pudforge/PUDForge" "$@"
EOF
chmod +x "$app/AppRun"
cp "$here/$id.desktop" "$app/"
cp "$here/icons/hicolor/256x256/apps/$id.png" "$app/$id.png"
ln -sf "$id.png" "$app/.DirIcon"

echo "The program's libraries (the system gives them):"
ldd "$app/usr/lib/pudforge/PUDForge" | sed 's/^/  /'
if ldd "$app/usr/lib/pudforge/PUDForge" | grep -q "libstdc++"; then
    echo "::warning::the program needs the system's libstdc++: build it with -static-libstdc++ -static-libgcc for the AppImage"
fi

if [ -z "$tool" ]; then
    tool=$work/appimagetool
    curl -fsSL -o "$tool" https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-x86_64.AppImage
    chmod +x "$tool"
fi
# (APPIMAGE_EXTRACT_AND_RUN: appimagetool runs without FUSE, as on a CI machine)
APPIMAGE_EXTRACT_AND_RUN=1 ARCH=x86_64 "$tool" --no-appstream "$app" "$out"
ls -l "$out"
