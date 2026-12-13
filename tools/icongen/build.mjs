// Exports the PUDForge icons to tools/icongen/out/ without a browser window.
//
//   node tools/icongen/build.mjs
//
// It runs index.html (app icon) and ui-icons.html (UI icons) in headless Microsoft Edge, with
// the settings from app-icon.json and ui-style.json, and writes the files the editor uses (tools/import_icons.py
// copies them into src/PUDForgeApp/res).
// See README.md. It uses the first browser that gives an export: the EDGE environment variable (any Chromium
// browser), Microsoft Edge, then Google Chrome. Each run has its own empty profile, so an open browser does not block it.

import { readFileSync, writeFileSync, mkdirSync, rmSync, existsSync } from 'node:fs';
import { spawnSync } from 'node:child_process';
import { tmpdir } from 'node:os';
import { join, dirname } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

const here = dirname(fileURLToPath(import.meta.url));
const out = join(here, 'out');
const browsers = [process.env.EDGE, 'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe',
  'C:/Program Files/Microsoft/Edge/Application/msedge.exe', 'C:/Program Files/Google/Chrome/Application/chrome.exe',
  'C:/Program Files (x86)/Google/Chrome/Application/chrome.exe'].filter(b => b && existsSync(b));
const json = name => existsSync(join(here, name)) ? JSON.parse(readFileSync(join(here, name), 'utf8')) : {};

// Shared part of the injected script: real PNG blobs without toBlob (toBlob does not finish in
// headless mode), and a way to hand the files back through the DOM.
const common = `
HTMLCanvasElement.prototype.toBlob = function (cb) {
  const u = this.toDataURL('image/png');
  cb(new Blob([Uint8Array.from(atob(u.split(',')[1]), ch => ch.charCodeAt(0))], { type: 'image/png' }));
};
const files = {};
const put = async (name, data) => {
  if (typeof data === 'string') data = new Blob([data]);
  const b = new Uint8Array(await data.arrayBuffer());
  let s = ''; for (let i = 0; i < b.length; i += 0x8000) s += String.fromCharCode(...b.subarray(i, i + 0x8000));
  files[name] = btoa(s);
};
const pngOf = cv => new Promise(r => cv.toBlob(r));
const finish = () => { const pre = document.createElement('pre'); pre.id = 'export'; pre.textContent = JSON.stringify(files); document.body.replaceChildren(pre); };
const fail = e => { document.body.replaceChildren(Object.assign(document.createElement('pre'), { id: 'export', textContent: JSON.stringify({ error: String(e && e.stack || e) }) })); };
`;

const appScript = cfg => `${common}
setTimeout(async () => { try {
  const c = withPalette(${JSON.stringify(cfg)});
  const sizes = [16, 20, 24, 32, 40, 48, 64, 128, 256];
  await put('app/pudforge.ico', await makeIco(px => appSvg(c, px), sizes));
  await put('app/pudforge-document.ico', await makeIco(px => buildDoc(c, px), sizes));
  await put('app/app.svg', build(c));
  await put('app/document.svg', buildDoc(c));
  for (const s of [16, 32, 48, 256, 512]) {
    await put('app/png/app-' + s + '.png', await rasterize(appSvg(c, s), s));
    await put('app/png/document-' + s + '.png', await rasterize(buildDoc(c, s), s));
  }
  await put('app/app-icon.json', JSON.stringify(compact(c), null, 1));
  finish();
} catch (e) { fail(e); } }, 200);`;

const uiScript = st => `${common}
setTimeout(async () => { try {
  style = { ...DEFAULTS, ...${JSON.stringify(st)} }; overrides = {};
  const sizes = [16, 20, 24, 32];
  // (40, 48 and 64: the icons at a high display scale)
  const large = [40, 48, 64];
  for (const ic of ICONS) await put('ui/theme/' + ic.id + '.svg', themeSvg(ic, style));
  for (const size of [...sizes, ...large]) {
    // Atlas: one row, white on transparent. Column n is UiIcon value n.
    const atlas = document.createElement('canvas'); atlas.width = size * ICONS.length; atlas.height = size;
    const g = atlas.getContext('2d');
    for (let n = 0; n < ICONS.length; n++) {
      await drawIcon(g, ICONS[n], style, '#ffffff', size, n * size, 0);
      const one = document.createElement('canvas'); one.width = one.height = size;
      await drawIcon(one.getContext('2d'), ICONS[n], style, '#ffffff', size);
      await put('ui/png/' + size + '/' + ICONS[n].id + '.png', await pngOf(one));
    }
    await put('ui/atlas-' + size + '.png', await pngOf(atlas));
  }
  const camel = id => id.split('-').map(w => w[0].toUpperCase() + w.slice(1)).join('');
  await put('ui/ui_icons.h', [
    '// PUDForge UI icons. Made by tools/icongen/build.mjs from tools/icongen/ui-icons.html. Do not edit.',
    '// atlas-<size>.png: one row of white icons on transparent, size x size cells; column = UiIcon value.',
    '// Tint each icon with the theme colour (the alpha is the shape). theme/<id>.svg is the same icon as SVG.',
    '#pragma once',
    'enum class UiIcon : int {',
    ...ICONS.map((i, n) => '  ' + camel(i.id) + ' = ' + n + ',  // ' + i.group + ': ' + i.label),
    '  Count = ' + ICONS.length + ',',
    '};',
    'inline const char* uiIconId(UiIcon i) {',
    '  static const char* const ids[] = {' + ICONS.map(i => '"' + i.id + '"').join(', ') + '};',
    '  return ids[static_cast<int>(i)];',
    '}',
    'constexpr int kUiIconSizes[] = {' + sizes.join(', ') + '};',
    '',
  ].join('\\n'));
  await put('ui/ui-style.json', JSON.stringify(style, null, 1));
  finish();
} catch (e) { fail(e); } }, 200);`;

function run(page, script) {
  const html = readFileSync(join(here, page), 'utf8').replace('</body>', `<script>${script}</script>\n</body>`);
  const tmp = join(tmpdir(), `pudforge-icongen-${process.pid}-${page}`);
  const profile = join(tmpdir(), `pudforge-icongen-${process.pid}-profile`);
  writeFileSync(tmp, html);
  try {
    // (Three rounds: a headless browser now and then gives an empty page, for example while another one starts.)
    for (const [nb, browser] of [0, 1, 2].flatMap(() => [...browsers.entries()])) {
      // (Chrome may end with an error code after it printed the page: the page is what counts)
      const r = spawnSync(browser, ['--headless', '--disable-gpu', '--no-first-run', `--user-data-dir=${profile}-${nb}`,  // (one each: a browser cannot use another's)
        '--virtual-time-budget=120000', '--dump-dom', pathToFileURL(tmp).href],
        { encoding: 'utf8', maxBuffer: 1 << 28, stdio: ['ignore', 'pipe', 'pipe'], timeout: 300000 });
      if (process.env.ICONGEN_DEBUG) console.error(browser, r.status, r.error, (r.stderr || '').split('\n').filter(l => !l.includes('external_registry')).join('\n').slice(0, 800));
      const dom = r.stdout || '';
      const m = dom.match(/<pre id="export">([\s\S]*?)<\/pre>/);
      if (!m) { if (process.env.ICONGEN_DEBUG) console.error(browser, dom.slice(-300)); continue; }  // (this browser gave no page: try the next one)
      const text = m[1].replace(/&quot;/g, '"').replace(/&lt;/g, '<').replace(/&gt;/g, '>').replace(/&amp;/g, '&');
      const files = JSON.parse(text);
      if (files.error) throw new Error(`${page}: ${files.error}`);
      return files;
    }
    throw new Error(`${page}: no browser gave an export (tried: ${browsers.join(', ') || 'none found'})`);
  } finally { rmSync(tmp, { force: true }); for (const nb of browsers.keys()) try { rmSync(`${profile}-${nb}`, { recursive: true, force: true, maxRetries: 10, retryDelay: 300 }); } catch { /* (the browser may still hold a file: the temp folder keeps it) */ } }
}

rmSync(out, { recursive: true, force: true });
let count = 0;
for (const [page, script] of [['index.html', appScript(json('app-icon.json'))], ['ui-icons.html', uiScript(json('ui-style.json'))]]) {
  for (const [name, b64] of Object.entries(run(page, script))) {
    const path = join(out, name);
    mkdirSync(dirname(path), { recursive: true });
    writeFileSync(path, Buffer.from(b64, 'base64'));
    count++;
  }
}
console.log(`Wrote ${count} files to ${out}`);
