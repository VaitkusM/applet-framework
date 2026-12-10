#!/usr/bin/env node
// drive.mjs — run a built applet in headless Chrome and script it.
//
//   node tools/drive.mjs <dist-dir> [options]
//
//   --query "?file=x.obj"   query string appended to the page URL
//   --size 1280x800         window size in CSS pixels      (default 1280x800)
//   --scale 2               device pixel ratio             (default 1)
//   --eval "<js>"           JavaScript run in the page once the applet is up;
//                           `af` is the applet (see web/af.js).  May be async;
//                           its value is printed as JSON.  `await shot(path)`
//                           saves a screenshot at any point of the script.
//   --script file.js        like --eval, read from a file
//   --out shot.png          save a screenshot afterwards
//   --wait 500              milliseconds to wait before the screenshot
//
// The directory is served by a throw-away local web server.  Exit status is
// non-zero if the page reports an error.  Needs `npm install` in tools/ once
// and a local Chrome (set CHROME to its path if it is not found).

import { createServer } from 'node:http';
import { readFile, writeFile } from 'node:fs/promises';
import { existsSync } from 'node:fs';
import { extname, join, normalize, resolve } from 'node:path';
import puppeteer from 'puppeteer-core';

const MIME = {
  '.html': 'text/html', '.js': 'text/javascript', '.mjs': 'text/javascript',
  '.wasm': 'application/wasm', '.json': 'application/json', '.png': 'image/png',
  '.css': 'text/css', '.data': 'application/octet-stream',
};

function parseArgs(argv) {
  const args = { dir: null, query: '', size: '1280x800', scale: '1', wait: '0' };
  for (let i = 0; i < argv.length; ++i) {
    if (argv[i].startsWith('--')) args[argv[i].slice(2)] = argv[++i];
    else args.dir = argv[i];
  }
  if (!args.dir) {
    console.error('usage: node tools/drive.mjs <dist-dir> [--query Q] [--eval JS] [--out shot.png]');
    process.exit(2);
  }
  return args;
}

// Serve `root` on a free local port.
function serve(root) {
  const server = createServer(async (request, response) => {
    const path = normalize(decodeURIComponent(new URL(request.url, 'http://x').pathname));
    const file = join(root, path.endsWith('/') ? path + 'index.html' : path);
    try {
      if (!resolve(file).startsWith(resolve(root))) throw new Error('outside root');
      const body = await readFile(file);
      response.writeHead(200, { 'Content-Type': MIME[extname(file)] ?? 'application/octet-stream' });
      response.end(body);
    } catch {
      response.writeHead(404).end('not found');
    }
  });
  return new Promise((done) => server.listen(0, '127.0.0.1', () => done(server)));
}

function findChrome() {
  const candidates = [
    process.env.CHROME,
    '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome',
    '/usr/bin/google-chrome', '/usr/bin/chromium', '/usr/bin/chromium-browser',
    'C:/Program Files/Google/Chrome/Application/chrome.exe',
  ];
  const found = candidates.find((path) => path && existsSync(path));
  if (!found) throw new Error('Chrome not found; set the CHROME environment variable');
  return found;
}

const args = parseArgs(process.argv.slice(2));
const [width, height] = args.size.split('x').map(Number);
const server = await serve(resolve(args.dir));
const browser = await puppeteer.launch({
  executablePath: findChrome(),
  headless: true,
  // Software GL where there is no GPU (CI); harmless elsewhere.
  args: ['--enable-unsafe-swiftshader', '--ignore-gpu-blocklist', '--no-sandbox'],
});
let failed = false;
try {
  const page = await browser.newPage();
  await page.setViewport({ width, height, deviceScaleFactor: Number(args.scale) });
  page.on('console', (message) => console.error(`[page] ${message.text()}`));
  page.on('pageerror', (error) => { failed = true; console.error(`[page error] ${error.message}`); });

  // shot(path): save what the applet's canvas shows right now.
  await page.exposeFunction('afSaveFile', (path, base64) => writeFile(path, Buffer.from(base64, 'base64')));
  await page.evaluateOnNewDocument(() => {
    window.shot = async (path) => {
      const bytes = af.call('screenshot').arrays.png;
      let binary = '';
      for (let i = 0; i < bytes.length; i += 0x8000)
        binary += String.fromCharCode(...bytes.subarray(i, i + 0x8000));
      await window.afSaveFile(path, btoa(binary));
    };
  });

  await page.goto(`http://127.0.0.1:${server.address().port}/${args.query}`);
  await page.waitForFunction('window.af !== undefined', { timeout: 30000 });

  const source = args.script ? await readFile(args.script, 'utf8') : args.eval;
  if (source) {
    const value = await page.evaluate(`(async () => { ${source} })()`);
    if (value !== undefined) console.log(JSON.stringify(value, null, 1));
  }
  if (args.out) {
    await new Promise((done) => setTimeout(done, Number(args.wait)));
    await page.evaluate((path) => window.shot(path), resolve(args.out));
  }
} catch (error) {
  failed = true;
  console.error(error.message);
} finally {
  await browser.close();
  server.close();
}
process.exit(failed ? 1 : 0);
