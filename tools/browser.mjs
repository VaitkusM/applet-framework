// browser.mjs — what the headless-browser tools share: a throw-away web
// server for a built applet and a local Chrome to show it in.
// Used by drive.mjs and test-web.mjs; needs `npm install` in tools/ once.

import { createServer } from 'node:http';
import { readFile } from 'node:fs/promises';
import { existsSync } from 'node:fs';
import { extname, join, normalize, resolve, sep } from 'node:path';
import puppeteer from 'puppeteer-core';

const MIME = {
  '.html': 'text/html', '.js': 'text/javascript', '.mjs': 'text/javascript',
  '.wasm': 'application/wasm', '.json': 'application/json', '.png': 'image/png',
  '.css': 'text/css', '.data': 'application/octet-stream', '.py': 'text/x-python',
};

// Serve the directory `root` on a free local port; resolves to the server
// (its address is `http://127.0.0.1:${server.address().port}/`).  Files that
// `root` lacks are looked up in the `extra` directories, which lets a test
// add its own pages to an applet's site.
export function serve(root, ...extra) {
  const roots = [root, ...extra].map((directory) => resolve(directory));
  const server = createServer(async (request, response) => {
    const path = normalize(decodeURIComponent(new URL(request.url, 'http://x').pathname));
    for (const directory of roots) {
      const file = join(directory, path.endsWith(sep) ? path + 'index.html' : path);
      if (!file.startsWith(directory + sep) || !existsSync(file)) continue;
      try {
        const body = await readFile(file);
        response.writeHead(200, { 'Content-Type': MIME[extname(file)] ?? 'application/octet-stream' });
        return response.end(body);
      } catch {
        break;  // e.g. a directory: not found
      }
    }
    response.writeHead(404).end('not found');
  });
  return new Promise((done) => server.listen(0, '127.0.0.1', () => done(server)));
}

// The path of a local Chrome; `CHROME` in the environment overrides the usual places.
export function findChrome() {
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

// Start headless Chrome; resolves to the puppeteer Browser.  Call its
// close() when done.  Should the script end without that — an exception, a
// signal, even a kill — Chrome goes too: it is driven over a pipe, and exits
// when the pipe's other end does.
export function launch() {
  return puppeteer.launch({
    executablePath: findChrome(),
    headless: true,
    pipe: true,
    // Software GL where there is no GPU (CI); harmless elsewhere.
    args: ['--enable-unsafe-swiftshader', '--ignore-gpu-blocklist', '--no-sandbox'],
  });
}
