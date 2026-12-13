# PUDForge icons (tools/icongen)

This folder makes the PUDForge app icon, the document icon (`.pud` files) and the UI icons of the SDL3 app
(`src/PUDForgeApp`). The generator comes from StarDraft's editor, so the first 141 UI icons are StarDraft's, cell for
cell; PUDForge's own icons come after them. Do not draw icons by hand in the editor code.

## Files

| File | What it is |
| --- | --- |
| `index.html` | App icon tool: a Warcraft II map on a forge's anvil, and the document icon. Open it in a browser. |
| `ui-icons.html` | UI icon tool: all one-colour icons of the editor. Open it in a browser. |
| `app-icon.json` | App icon colours for `build.mjs` (`{}` is the defaults). Copy them from the Settings box in `index.html`. |
| `ui-style.json` | UI icon style for `build.mjs` (look, line weight, pixel-perfect, soft edges). |
| `build.mjs` | Makes all files in `out/` with a headless browser (Edge, else Chrome). No window opens. |
| `out/` | The files to import (not checked in). `build.mjs` makes them again; do not edit them. |

To make the icons again after a change, and copy them into the editor:

```
node tools/icongen/build.mjs
python tools/import_icons.py
```

`import_icons.py` copies the `.ico` files, `ui_icons.h` and the atlases into `src/PUDForgeApp/res/`, then runs
`tools/make_icns.py` (the macOS `.icns`) and `tools/make_linux_icons.py` (the Linux icons in
`packaging/linux/icons/hicolor`), so the three systems show the same picture. Both take `--check`. Build the app
again after the import.

`build.mjs` uses the first browser that gives an export: the `EDGE` environment variable (any Chromium browser),
Microsoft Edge, then Google Chrome. Each run has its own empty profile, and a browser that gives an empty page is
tried again. Set `ICONGEN_DEBUG=1` to see why a browser gave nothing.

**Every icon of the editor comes from `ui-icons.html`.** Do not draw an icon into the atlases with another tool: the
next build removes it, and its lines do not match the others. A new icon goes at the end of the `LATER` list, so the
`UiIcon` values of the other icons do not change (the kit's tests and `sdl_host.cpp` use some of them by number).

## Contents of out/

### out/app (app icon and document icon)

| File | Use |
| --- | --- |
| `pudforge.ico` | App icon: 16, 20, 24, 32, 40, 48, 64, 128 and 256 px. 24 px and smaller are pixel art on a 16 x 16 grid; 32 to 48 px leave the tile out. |
| `pudforge-document.ico` | Icon for `.pud` files, same sizes. |
| `app.svg`, `document.svg` | Large versions as SVG (for the website and the README). |
| `png/app-<size>.png`, `png/document-<size>.png` | PNG versions at 16, 32, 48, 256 and 512 px. |
| `app-icon.json` | The settings that made these files. |

In the app, `src/PUDForgeApp/res/pudforge.rc` embeds the two `.ico` files (the app icon first: Explorer, the taskbar
and SDL's window take the first icon), and on macOS `pudforge.icns` goes into the bundle (`CFBundleIconFile`).

### out/ui (UI icons)

| File | Use |
| --- | --- |
| `ui_icons.h` | `enum class UiIcon` (one value for each icon), `uiIconId()` and `kUiIconSizes`. |
| `atlas-16.png`, `atlas-20.png`, `atlas-24.png`, `atlas-32.png` | One row of icons. Each cell is size x size px. Column n is `UiIcon` value n. |
| `atlas-40.png`, `atlas-48.png`, `atlas-64.png` | The same, for a high display scale. |
| `png/<size>/<id>.png` | The same icons as separate files. |
| `theme/<id>.svg` | The same icons as SVG, 16 x 16 box. White is ink, black is empty. |
| `ui-style.json` | The style that made these files. |

The UI icons have no colour. In the PNG files, the icon is white and the alpha is the shape. The kit tints each icon
with the theme colour (`Canvas::icon`), so the icons follow the theme and the state (normal, hover, on, disabled).

All sizes are anti-aliased. Lines on the pixel grid are fully on at 16 px and 32 px; curves and diagonals have grey
edge pixels. `soft_lo` and `soft_hi` in `ui-style.json` give a firm core: a coverage below `soft_lo` (of 255) is
empty, above `soft_hi` is full, and between is grey.

Rules for new art (the clean look, a 16 x 16 box): put straight lines on .5 coordinates (weight `{w}`), so they cover
whole pixels. Make small dots solid blocks of 2 x 2 px on whole coordinates; small round dots and thin details become
noise at 16 px. Outlines, not fills, except for small marks and for "the original" against "a copy" (the mirror and
turn icons: the solid shape is what you paint, the line shapes are its copies). Look at the 16 px result before you
keep an icon: render a contact sheet of the atlas, or open `ui-icons.html`.

## Rules for the editor code

1. Refer to icons only by `UiIcon` values, not by column numbers.
2. Icons over text: tool bars, segmented rows, panel tool rows and small buttons show an icon, and the tooltip says
   what the text said (with the key, where there is one). Menus and dialogs keep their words; a button keeps text
   where an icon would not be clear (OK, Cancel, a button that names a unit).
3. Use `kit::IconButton` for a lone icon button (`Bare` beside a field, `Boxed` in a tool row, `Face` in a button's
   box) and a segment's `icon` in a segmented row.
4. Do not draw icons with canvas shapes or font glyphs if an icon in `ui_icons.h` has the same meaning. If an icon is
   missing, add it to `ui-icons.html`, run `build.mjs` and `import_icons.py`.

## PUDForge's icons (141 and on)

| Icons | Where |
| --- | --- |
| `detail-plain`, `detail-mixed`, `detail-full` | Terrain panel, Detail row |
| `shade-light`, `shade-dark`, `shade-mix` | Terrain panel, Shade row |
| `mirror-none`, `mirror-diagonal`, `mirror-diagonal-2`, `turn-half`, `turn-quarter` | Mirror row (with StarDraft's `mirror-left-right`, `mirror-top-bottom`) |
| `movement`, `place-unit` | Tool bar (Movement mode, Place units); the Movement panel |
| `players` | Units panel, Player Properties |
| `stamp`, `list-view`, `picture-view` | Custom Terrain panel (with `new-project` and `sort`/`recent`) |
| `symmetry-centre`, `resize-map`, `start-location`, `gold-mine`, `oil`, `archive`, `export-image`, `stamp-save`, `immersive`, `check-map`, `convert` | Drawn for the features that have no icon button yet (menus with icons, a start page, the Symmetry window) |

`ruler`, `measure-rect` and `measure-polygon` (138 to 140) were in StarDraft's atlases without art in this file; their
art was drawn again to match.
