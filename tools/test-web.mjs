#!/usr/bin/env node
// test-web.mjs — browser-side tests of the scripting and embedding layer,
// run against a built applet in headless Chrome:
//
//   node tools/test-web.mjs <dist-dir> [bridge] [python] [embed] [shading]
//
//   bridge   bridge.js refuses every address that is not on this computer
//   python   the Python console (?python): Pyodide loads from the CDN, the
//            appletfw package works in it, the keyboard goes where the focus is
//   embed    embed.js and ?embed: wheel, keyboard and commands with two
//            embedded applets on one page (examples/hello/embed-demo.html)
//
//   shading  the quantized and striped colour maps, by the pixels of a
//            screenshot: which colour where
//
// Without names all four run.  Exit status is non-zero if a check fails.
// The other end of the bridge is tested from the clients: `pytest
// script/python` and script/julia/AppletBridge/test/runtests.jl.

import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { launch, serve } from './browser.mjs';

const tools = dirname(fileURLToPath(import.meta.url));
const [dist, ...selected] = process.argv.slice(2);
if (!dist) {
  console.error('usage: node tools/test-web.mjs <dist-dir> [bridge] [python] [embed] [shading]');
  process.exit(2);
}

let failures = 0;
function check(what, ok, detail = '') {
  if (!ok) ++failures;
  console.log(`  ${ok ? 'ok  ' : 'FAIL'} ${what}${detail === '' ? '' : ` (${detail})`}`);
}
const sleep = (milliseconds) => new Promise((done) => setTimeout(done, milliseconds));

// The applet draws only while something happens, and every input event keeps
// it drawing for a while.  So the number of frames drawn around a key press
// tells whether the key reached the applet: `count()` reads the applet's
// frame counter.  (Reading it costs a frame or two itself.)
async function framesDrawnByKey(page, count) {
  await sleep(1000);  // let earlier activity settle
  const before = await count();
  await page.keyboard.press('KeyK');
  await sleep(400);
  return (await count()) - before;
}
const REACHED = 10;  // frames: more means the key arrived, fewer that it did not

// A new page on `url` whose errors fail the run.
async function open(browser, url, viewport) {
  const page = await browser.newPage();
  await page.setViewport(viewport);
  page.on('pageerror', (error) => check(`no page error: ${error.message}`, false));
  await page.goto(url);
  return page;
}

const tests = {
  async bridge(browser, site) {
    // A link that points the applet at another machine: refused, visibly, and
    // without as much as opening a socket.
    const page = await browser.newPage();
    const devtools = await page.createCDPSession();
    await devtools.send('Network.enable');
    const sockets = [];
    devtools.on('Network.webSocketCreated', (event) => sockets.push(event.url));
    await page.goto(`${site}?bridge=ws://192.168.1.10:9000/token`);
    await page.waitForFunction('window.af !== undefined && document.getElementById("af-bridge")');
    const shown = await page.$eval('#af-bridge', (element) => element.textContent);
    check('a non-loopback bridge address is refused with a message', /refused/.test(shown), shown);

    const refused = await page.evaluate(async () => {
      const { connectBridge } = await import('./bridge.js');
      const addresses = [
        'ws://example.com/token', 'ws://127.0.0.1.example.com/token', 'ws://127.0.0.1@example.com/token',
        'ws://10.0.0.1/token', 'wss://example.com/token', 'http://127.0.0.1/token', 'not an address', '',
      ];
      return addresses.filter((address) => connectBridge(window.af, address) !== null);
    });
    check('other disguises of foreign addresses are refused too', refused.length === 0, refused.join(' '));
    check('no socket was opened for any of them', sockets.length === 0, sockets.join(' '));

    // A loopback address is accepted; nobody listens there, which must end in a clean message.
    await page.evaluate(async () => {
      document.querySelectorAll('#af-bridge').forEach((element) => element.remove());
      (await import('./bridge.js')).connectBridge(window.af, 'ws://127.0.0.1:9/token');
    });
    await page.waitForFunction(() => /disconnected/.test(document.getElementById('af-bridge').textContent));
    check('a loopback address is tried, and its failure reported', sockets.length === 1, sockets.join(' '));
    await page.close();
  },

  async python(browser, site) {
    const page = await open(browser, 'about:blank', { width: 1000, height: 700 });
    // Measure what Pyodide costs: bytes on the wire from the CDN, and time.
    const devtools = await page.createCDPSession();
    await devtools.send('Network.enable');
    const fromCdn = new Set();
    let cdnBytes = 0;
    devtools.on('Network.requestWillBeSent', (event) => {
      if (event.request.url.includes('cdn.jsdelivr.net')) fromCdn.add(event.requestId);
    });
    devtools.on('Network.loadingFinished', (event) => {
      if (fromCdn.has(event.requestId)) cdnBytes += event.encodedDataLength;
    });

    const started = Date.now();
    await page.goto(`${site}?python=pyodide_test.py`);
    await page.waitForFunction('window.af !== undefined');
    // While Pyodide is still on its way the applet already answers.
    const early = await page.evaluate(() => ({
      status: document.querySelector('.af-python-status')?.textContent,
      commands: Object.keys(window.af.call('help').result).length,
      loaded: window.afPythonTest !== undefined,
    }));
    check('the applet runs while Pyodide loads', !early.loaded && early.commands > 0, early.status);

    await page.waitForFunction('window.afPythonTest !== undefined', { timeout: 180000 });
    const seconds = (Date.now() - started) / 1000;
    console.log(`  Pyodide + numpy: ${(cdnBytes / 1e6).toFixed(1)} MB transferred, ` +
                `script finished ${seconds.toFixed(1)} s after navigation (cold cache)`);
    const results = JSON.parse(await page.evaluate('window.afPythonTest'));
    for (const [what, ok] of Object.entries(results)) check(`python: ${what}`, ok === true, ok === true ? '' : ok);
    await page.waitForFunction(() => /ready/.test(document.querySelector('.af-python-status').textContent));
    const output = () => page.$eval('#af-python pre', (element) => element.textContent);
    check('output of the start-up script is shown', /pyodide test:/.test(await output()));

    // Typing code and running it with Ctrl+Enter; a traceback for an error.
    const editor = await page.$('#af-python textarea');
    const type = async (code) => {
      await editor.evaluate((element) => { element.value = ''; });
      await editor.focus();
      await page.keyboard.type(code);
      await page.keyboard.down('Control');
      await page.keyboard.press('Enter');
      await page.keyboard.up('Control');
      await page.waitForFunction(() => /ready/.test(document.querySelector('.af-python-status').textContent));
    };
    await type('print("sum", int(np.arange(4).sum()))\nlen(app.call("help"))');
    check('typed code runs; stdout and the final value are shown', /sum 6\n\d+\n/.test(await output()));
    await type('1 / 0');
    check('an error shows its traceback', /Traceback[\s\S]*ZeroDivisionError/.test(await output()));
    const errorColour = await page.$eval('#af-python pre .error', (element) => getComputedStyle(element).color);
    check('errors are set apart', errorColour !== 'rgb(221, 221, 221)', errorColour);

    // Keyboard focus.  The editor still has it from typing.
    const frames = () => page.evaluate(() => window.af.call('stats').result.frames);
    const typing = await framesDrawnByKey(page, frames);
    check('keys typed in the editor do not reach the applet', typing < REACHED, `${typing} frames`);
    check('... and land in the editor', /K$/i.test(await editor.evaluate((element) => element.value)));
    await page.mouse.click(700, 150);  // on the canvas, clear of the console and the sidebar
    check('a click on the canvas gives it the focus',
          await page.evaluate(() => document.activeElement === document.getElementById('canvas')));
    const pressing = await framesDrawnByKey(page, frames);
    check('keys then reach the applet', pressing >= REACHED, `${pressing} frames`);

    // Collapsing leaves only the bar.
    await page.click('.af-python-toggle');
    const height = await page.$eval('#af-python', (element) => element.getBoundingClientRect().height);
    check('the console collapses to its bar', height < 50, `${height} px`);
    await page.close();
  },

  async embed(browser, site) {
    // The window is shorter than the page, so there is something to scroll.
    const page = await open(browser, `${site}embed-demo.html`, { width: 900, height: 700 });
    await page.waitForFunction(() => document.querySelector('#first iframe'));
    check('the autoload applet loads, the other one waits behind its poster',
          await page.evaluate(() => document.querySelector('#second iframe') === null &&
                                    document.querySelector('#second .af-poster') !== null));
    const inFrame = (id, name, args) => page.evaluate(
      async (id, name, args) => (await document.getElementById(id).afApplet.call(name, args)).result, id, name, args);
    const distance = async (id) => (await inFrame(id, 'camera.get')).distance;
    const centre = (id) => page.$eval(`#${id}`, (element) => {
      const box = element.getBoundingClientRect();
      return [box.x + box.width / 2, box.y + box.height / 2];
    });
    const scrollY = () => page.evaluate(() => window.scrollY);
    const wheel = async (deltaY) => {
      await page.mouse.wheel({ deltaY });
      await sleep(500);
    };

    // (a) The wheel over an applet that was not clicked scrolls the page.
    const startDistance = await distance('first');
    await page.mouse.move(...await centre('first'));
    await wheel(120);
    check('(a) wheel over an unclicked applet scrolls the host page', await scrollY() > 50, `scrollY ${await scrollY()}`);
    check('(a) ... and does not zoom', await distance('first') === startDistance);

    // (b) After a click the wheel belongs to the applet.
    await page.evaluate(() => window.scrollTo(0, 0));
    await page.mouse.click(...await centre('first'));
    await wheel(120);
    const zoomed = await distance('first');
    check('(b) after a click the wheel zooms', zoomed !== startDistance, `distance ${startDistance} -> ${zoomed}`);
    check('(b) ... and the page stays put', await scrollY() === 0, `scrollY ${await scrollY()}`);
    await page.keyboard.press('Escape');
    await wheel(120);
    check('(b) Escape gives the wheel back to the page',
          await scrollY() > 50 && await distance('first') === zoomed, `scrollY ${await scrollY()}`);

    // Commands from the host page: the demo's button, and arrays with shapes.
    await page.click('#isophotes');
    await page.waitForFunction(() => document.getElementById('answer').textContent.includes('isophotes'));
    check('the button on the host page changes the first applet',
          (await inFrame('first', 'style.get')).shading === 'isophotes');
    const mesh = await page.evaluate(async () => {
      const applet = document.getElementById('first').afApplet;
      const points = Object.assign(new Float64Array([0, 0, 0, 1, 0, 0, 0, 1, 0]), { shape: [3, 3] });
      const triangles = Object.assign(new Uint32Array([0, 1, 2]), { shape: [1, 3] });
      await applet.call('mesh.set', { name: 'embed-test' }, { points, triangles });
      const { arrays } = await applet.call('mesh.get', { name: 'embed-test' });
      await applet.call('object.remove', { name: 'embed-test' });
      const error = await applet.call('no.such.command').then(() => 'none', (e) => e.message);
      return { points: [...arrays.points], shape: arrays.points.shape, type: arrays.points.constructor.name, error };
    });
    check('arrays cross the frame boundary with their shapes',
          mesh.type === 'Float64Array' && mesh.shape.join() === '3,3' && mesh.points.join() === '0,0,0,1,0,0,0,1,0');
    check('a failing command rejects the promise', /unknown command/.test(mesh.error), mesh.error);

    // A manual colour range that is not given starts from the range in effect.
    {
      const before = await inFrame('first', 'style.get');
      await inFrame('first', 'style.set', { shading: 'field', field: 'mean', rangeMode: 'minmax' });
      await inFrame('first', 'style.set', { rangeMode: 'manual' });
      const fromMinMax = (await inFrame('first', 'style.get')).range;
      check('a manual range starts from the min - max one', fromMinMax[0] < fromMinMax[1] && fromMinMax[0] !== -fromMinMax[1],
            JSON.stringify(fromMinMax));
      await inFrame('first', 'style.set', { isolines: 3 });
      await inFrame('first', 'style.set', { rangeMode: 'manual' });
      check('... and stays as it is while the range is manual',
            JSON.stringify((await inFrame('first', 'style.get')).range) === JSON.stringify(fromMinMax));
      await inFrame('first', 'style.set', { rangeMode: 'robust', cutoff: 0.05 });
      await inFrame('first', 'style.set', { rangeMode: 'manual' });
      const fromRobust = (await inFrame('first', 'style.get')).range;
      check('a manual range starts from the robust one', fromRobust[1] > 0 && fromRobust[0] === -fromRobust[1] &&
            fromRobust[1] < Math.max(-fromMinMax[0], fromMinMax[1]), JSON.stringify(fromRobust));
      await inFrame('first', 'style.set', { rangeMode: 'robust' });
      await inFrame('first', 'style.set', { rangeMode: 'manual', range: [-1, 2] });
      check('a manual range that is given is the one used',
            JSON.stringify((await inFrame('first', 'style.get')).range) === '[-1,2]');
      // Smoothing narrows the range of the curvature that is shown, and is drawn without errors
      // with the maps that it acts on.
      await inFrame('first', 'style.set', { rangeMode: 'minmax', smoothing: 0 });
      await inFrame('first', 'style.set', { rangeMode: 'manual' });
      const rough = (await inFrame('first', 'style.get')).range;
      await inFrame('first', 'style.set', { rangeMode: 'minmax', smoothing: 8 });
      await inFrame('first', 'style.set', { rangeMode: 'manual' });
      const calm = (await inFrame('first', 'style.get')).range;
      check('smoothing narrows the range of the curvature', (await inFrame('first', 'style.get')).smoothing === 8 &&
            calm[1] - calm[0] < rough[1] - rough[0], JSON.stringify([rough, calm]));
      for (const shading of ['isophotes', 'environment', 'field']) await inFrame('first', 'style.set', { shading });
      const refused = await page.evaluate(async () => {
        try { await document.getElementById('first').afApplet.call('style.set', { smoothing: 51 }); return ''; }
        catch (error) { return String(error.message || error); }
      });
      check('smoothing beyond 50 is refused', /smoothing/.test(refused) && (await inFrame('first', 'style.get')).smoothing === 8, refused);
      await inFrame('first', 'style.set', before);
      check('the style of the first applet is as it was',
            JSON.stringify(await inFrame('first', 'style.get')) === JSON.stringify(before));
    }

    // (c) Keys go to the applet that was clicked last, and only to it.
    await page.setViewport({ width: 900, height: 1500 });  // both applets in view
    await page.evaluate(() => window.scrollTo(0, 0));
    await page.click('#second .af-poster');
    await page.evaluate(() => document.getElementById('second').afApplet.load());
    check('a click on the poster loads the second applet',
          (await inFrame('second', 'style.get')).shading !== 'isophotes');
    const frames = (id) => async () => (await inFrame(id, 'stats')).frames;
    const both = async () => {
      // Count in both applets around one key press.
      await sleep(1000);
      const before = [await frames('first')(), await frames('second')()];
      await page.keyboard.press('KeyK');
      await sleep(400);
      return [await frames('first')() - before[0], await frames('second')() - before[1]];
    };
    await page.mouse.click(...await centre('first'));
    let [first, second] = await both();
    check('(c) a key pressed after clicking the first applet reaches only the first',
          first >= REACHED && second < REACHED, `frames drawn: ${first} / ${second}`);
    await page.mouse.click(...await centre('second'));
    [first, second] = await both();
    check('(c) ... and after clicking the second, only the second',
          first < REACHED && second >= REACHED, `frames drawn: ${first} / ${second}`);
    await page.close();

    // The same rule for fingers, on an emulated touch screen: a swipe over an
    // applet scrolls the page until the applet has been tapped.
    const phone = await open(browser, `${site}embed-demo.html`, { width: 600, height: 700, hasTouch: true, isMobile: true });
    await phone.waitForFunction(() => document.querySelector('#first iframe'));
    const state = () => phone.evaluate(async () => {
      const camera = (await document.getElementById('first').afApplet.call('camera.get')).result;
      return { scrollY: window.scrollY, direction: camera.direction.join() };
    });
    const [x, y] = await phone.$eval('#first', (element) => {
      const box = element.getBoundingClientRect();
      return [box.x + box.width / 2, box.y + box.height / 2];
    });
    const swipeUp = async () => {
      const touch = await phone.touchscreen.touchStart(x, y);
      for (let step = 1; step <= 10; ++step) {
        await touch.move(x, y - 15 * step);
        await sleep(20);
      }
      await touch.end();
      await sleep(500);
    };
    const start = await state();
    await swipeUp();
    let now = await state();
    check('(touch) a swipe over an untapped applet scrolls the host page',
          now.scrollY > 50 && now.direction === start.direction, `scrollY ${now.scrollY}`);
    await phone.evaluate(() => window.scrollTo(0, 0));
    await phone.touchscreen.tap(x, y);
    await sleep(300);
    await swipeUp();
    now = await state();
    check('(touch) after a tap the swipe turns the model instead',
          now.scrollY === 0 && now.direction !== start.direction, `scrollY ${now.scrollY}`);
    await phone.close();
  },

  async shading(browser, site) {
    const page = await open(browser, `${site}?embed=1`, { width: 900, height: 600 });
    await page.waitForFunction('window.af !== undefined && af.call !== undefined');
    const call = (name, args = {}) => page.evaluate((n, a) => af.call(n, a).result, name, args);
    const fails = (name, args) => page.evaluate((n, a) => { try { af.call(n, a); return null; } catch (e) { return String(e.message ?? e); } }, name, args);

    // A unit square seen from above, with a field that goes from -1 to 1 along x.
    await page.evaluate(() => {
      af.call('scene.clear');
      const points = Object.assign(new Float64Array([0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0]), { shape: [4, 3] });
      const triangles = Object.assign(new Uint32Array([0, 1, 2, 0, 2, 3]), { shape: [2, 3] });
      af.call('mesh.set', { name: 'square' }, { points, triangles });
      af.call('mesh.setField', { name: 'square', field: 'x' }, { values: new Float64Array([-1, 1, 1, -1]) });
      af.call('camera.set', { direction: [0, 0, -1], up: [0, 1, 0], orthographic: true });
      af.call('camera.fit');
    });
    const before = await call('style.get');
    check('the colour map is continuous to begin with, and has 8 steps when it is not',
          before.banding === 'continuous' && before.bands === 8, JSON.stringify([before.banding, before.bands]));
    await call('style.set', { shading: 'field', field: 'x', colormap: 'curvature', rangeMode: 'manual', range: [-1, 1],
                              wireframe: false, handles: false, isolines: 0 });

    // The colours along the middle of the square: at `count` places, as [t, r, g, b] with t from 0 to 1 across it.
    // (camera.fit takes effect with the next frame: wait for it.)
    let left, right;
    for (let attempt = 0; attempt < 40; ++attempt) {
      left = await call('camera.project', { point: [0, 0.5, 0] });
      right = await call('camera.project', { point: [1, 0.5, 0] });
      if (right.x - left.x > 200) break;
      await new Promise((done) => setTimeout(done, 100));
    }
    const row = (count) => page.evaluate(async (left, right, count) => {
      const png = af.call('screenshot').arrays.png;
      const bitmap = await createImageBitmap(new Blob([png], { type: 'image/png' }));
      const canvas = new OffscreenCanvas(bitmap.width, bitmap.height);
      const context = canvas.getContext('2d');
      context.drawImage(bitmap, 0, 0);
      const scale = bitmap.width / window.innerWidth;  // logical pixels to those of the picture
      const colours = [];
      for (let k = 0; k < count; ++k) {
        const t = (k + 0.5) / count;
        const x = Math.round((left.x + (right.x - left.x) * t) * scale), y = Math.round(left.y * scale);
        colours.push([t, ...context.getImageData(x, y, 1, 1).data.slice(0, 3)]);
      }
      return colours;
    }, left, right, count);
    check('the square is seen from above, across the view', right.x - left.x > 200 && Math.abs(right.y - left.y) < 1,
          JSON.stringify([left, right]));
    const near = (colour, expected) => colour.every((c, i) => Math.abs(c - expected[i]) <= 3);
    // (Away from the changes of colour, which are a pixel or so wide.)
    const clear = (g) => Math.abs(g - Math.round(g)) > 0.08;
    const distinct = (colours) => new Set(colours.map((c) => c.slice(1).join())).size;

    // The colour bar: at the left edge of the view, the largest value at the top; gone when switched off.
    const pixel = (x, y) => page.evaluate(async (x, y) => {
      const bitmap = await createImageBitmap(new Blob([af.call('screenshot').arrays.png], { type: 'image/png' }));
      const canvas = new OffscreenCanvas(bitmap.width, bitmap.height);
      const context = canvas.getContext('2d');
      context.drawImage(bitmap, 0, 0);
      const scale = bitmap.width / window.innerWidth;
      return [...context.getImageData(Math.round(x * scale), Math.round(y * scale), 1, 1).data.slice(0, 3)];
    }, x, y);
    check('the colour bar is shown by default, at the bottom right', before.colorBar === true && before.colorBarPlace === 'bottomRight', JSON.stringify([before.colorBar, before.colorBarPlace]));
    // At the bottom right: the bar is where the view was empty before (the square is in the middle), its values right of it.
    const empty = await pixel(60, 300);
    const found = await page.evaluate(async () => {
      const bitmap = await createImageBitmap(new Blob([af.call('screenshot').arrays.png], { type: 'image/png' }));
      const canvas = new OffscreenCanvas(bitmap.width, bitmap.height);
      const context = canvas.getContext('2d');
      context.drawImage(bitmap, 0, 0);
      const scale = bitmap.width / window.innerWidth, W = window.innerWidth, H = window.innerHeight;
      // The columns and rows of the right quarter of the view that have pure blue (the foot of the bar).
      let x0 = 1e9, x1 = -1, y0 = 1e9, y1 = -1;
      for (let y = 0; y < H; y += 2) for (let x = Math.round(0.75 * W); x < W; x += 1) {
        const c = context.getImageData(Math.round(x * scale), Math.round(y * scale), 1, 1).data;
        if (c[2] > 240 && c[0] < 12 && c[1] < 40) { x0 = Math.min(x0, x); x1 = Math.max(x1, x); y0 = Math.min(y0, y); y1 = Math.max(y1, y); }
      }
      return { x0, x1, y0, y1, W, H };
    });
    check('... in the lower right corner, with room for its values to the right of it',
          found.x1 - found.x0 >= 10 && found.x1 - found.x0 <= 16 && found.x1 < found.W - 30 && found.x0 > 0.75 * found.W && found.y1 > found.H - 60 && found.y0 > found.H / 2, JSON.stringify(found));
    for (const place of ['topLeft', 'left', 'bottomLeft', 'topRight', 'right', 'bottomRight']) {
      await call('style.set', { colorBarPlace: place });
      check(`the bar can be at ${place}`, (await call('style.get')).colorBarPlace === place);
    }
    check('an unknown place of the bar is refused', (await fails('style.set', { colorBarPlace: 'centre' })) !== null);
    await call('style.set', { colorBarPlace: 'left' });
    check('... and nothing is where the view was empty', near(empty, [51, 51, 51]), JSON.stringify(empty));
    // (A view 600 high: the bar is 270 high, from y = 165 to 435, and 14 wide from x = 12.)
    const top = await pixel(19, 168), middle = await pixel(19, 300), bottom = await pixel(19, 432);
    check('the colour bar: red at the top, green in the middle, blue at the bottom',
          top[0] > 240 && top[2] < 10 && near(middle, [0, 255, 0]) && bottom[2] > 240 && bottom[0] < 10, JSON.stringify([top, middle, bottom]));
    await call('style.set', { colormap: 'viridis' });
    const dark = await pixel(19, 432), bright = await pixel(19, 168);
    check('the colour bar follows the colour map', dark[0] < 90 && dark[2] > 60 && dark[1] < 40 && bright[0] > 220 && bright[1] > 200 && bright[2] < 90, JSON.stringify([dark, bright]));
    await call('style.set', { colormap: 'curvature', colorBar: false });
    const without = await pixel(19, 300), background = await pixel(60, 560);
    check('no colour bar when it is switched off', near(without, background), JSON.stringify([without, background]));
    check('... and style.get says so', (await call('style.get')).colorBar === false);
    check('colorBar must be true or false', (await fails('style.set', { colorBar: 'yes' })) !== null);
    await call('style.set', { colorBar: true });
    // A field with a least value: the range from there, blue there, and grey where it has no value.
    await page.evaluate(() => af.call('mesh.setField', { name: 'square', field: 'd', floor: 0, label: 'the distance' }, { values: new Float64Array([0, 2, 2, 0]) }));
    await call('style.set', { field: 'd', rangeMode: 'robust', cutoff: 0.001 });
    const least = await pixel(left.x + 4, left.y), most = await pixel(right.x - 4, left.y), half = await pixel((left.x + right.x) / 2, left.y);
    check('a field with a floor: blue at its least value, green in the middle, red at the largest',
          least[2] > 200 && least[0] < 30 && half[1] > 200 && half[0] < 40 && half[2] < 40 && most[0] > 200 && most[2] < 30, JSON.stringify([least, half, most]));
    await page.evaluate(() => af.call('mesh.setField', { name: 'square', field: 'd', floor: 0 }, { values: new Float64Array([0, NaN, 2, 0]) }));
    // (Vertex 1, at the lower right, has none: the triangle below the diagonal is grey, the other keeps its colours.)
    const none = await pixel(right.x - 30, left.y + 60), other = await pixel(left.x + 30, left.y - 60);
    const grey = (c) => Math.abs(c[0] - c[1]) < 4 && Math.abs(c[1] - c[2]) < 4;
    check('no value at a vertex: its triangle is grey, the other is not', grey(none) && none[0] > 60 && none[0] < 200 && !grey(other), JSON.stringify([none, other]));
    check('floor must be a number', (await fails('mesh.setField', { name: 'square', field: 'e', floor: 'low' })) !== null);
    await call('style.set', { field: 'x', rangeMode: 'manual', range: [-1, 1] });

    const continuous = await row(160);
    check('continuous: a colour per place', distinct(continuous) > 100, `${distinct(continuous)} colours`);

    // Quantized, 4 colours over [-1, 1]: those of the map at -1, -1/3, 1/3 and 1 (hues 240, 160, 80 and 0).
    await call('style.set', { banding: 'quantized', bands: 4 });
    const four = [[0, 0, 255], [0, 255, 170], [170, 255, 0], [255, 0, 0]];
    let wrong = (await row(160)).filter(([t, ...c]) => clear(4 * t) && !near(c, four[Math.min(Math.floor(4 * t), 3)]));
    check('quantized: four colours, a quarter of the range each, unlit', wrong.length === 0, JSON.stringify(wrong.slice(0, 3)));
    // ... over [-0.5, 0.5]: the first colour below the range, the last above.
    await call('style.set', { range: [-0.5, 0.5] });
    wrong = (await row(160)).filter(([t, ...c]) => clear(8 * t) && !near(c, four[Math.min(Math.max(Math.floor(8 * t - 2), 0), 3)]));
    check('quantized: beyond the range the colours of its ends', wrong.length === 0, JSON.stringify(wrong.slice(0, 3)));
    // ... of the other colour map, at the same places: its colours at 0, 1/3, 2/3 and 1 of the range.
    await call('style.set', { range: [-1, 1], colormap: 'viridis' });
    const viridis = await row(160);
    const runs = [0, 1, 2, 3].map((i) => viridis.filter(([t]) => clear(4 * t) && Math.floor(4 * t) === i));
    check('quantized: four colours of the other map', runs.every((run) => run.length > 20 && distinct(run) === 1) &&
          distinct(runs.map((run) => run[0])) === 4, JSON.stringify(runs.map((run) => run[0])));
    // (Dark purple at the lower end, yellow at the upper.)
    check('... its ends those of the map', runs[0][0][3] > runs[0][0][2] && runs[3][0][1] > 200 && runs[3][0][2] > 200 && runs[3][0][3] < 100,
          JSON.stringify([runs[0][0], runs[3][0]]));
    await call('style.set', { colormap: 'curvature' });

    // Striped, 4 pairs over [-1, 1]: white for the first half of every quarter, blue for the second.
    await call('style.set', { banding: 'striped' });
    const stripe = (g) => (g - Math.floor(g) < 0.5 ? [255, 255, 255] : [0, 0, 255]);
    wrong = (await row(160)).filter(([t, ...c]) => clear(8 * t) && !near(c, stripe(4 * t)));
    check('striped: white and blue in turn, four pairs across the range', wrong.length === 0, JSON.stringify(wrong.slice(0, 3)));
    // ... over [-0.5, 0.5]: on beyond the range, in step.
    await call('style.set', { range: [-0.5, 0.5] });
    wrong = (await row(160)).filter(([t, ...c]) => clear(16 * t) && !near(c, stripe(8 * t - 2)));
    check('striped: the stripes go on beyond the range', wrong.length === 0, JSON.stringify(wrong.slice(0, 3)));
    // ... twice as many.
    await call('style.set', { range: [-1, 1], bands: 8 });
    wrong = (await row(320)).filter(([t, ...c]) => clear(16 * t) && !near(c, stripe(8 * t)));
    check('striped: eight pairs', wrong.length === 0, JSON.stringify(wrong.slice(0, 3)));

    // A range without extent has no steps: the colour map as it is, and no error.
    await call('style.set', { range: [0, 0], banding: 'quantized' });
    check('a range without extent is drawn', (await row(8)).length === 8);

    // What is not a setting is refused, and leaves the settings.
    check('fewer than 2 steps are refused', await fails('style.set', { bands: 1 }) !== null);
    check('more than 256 steps are refused', await fails('style.set', { bands: 257 }) !== null);
    check('an unknown kind of steps is refused', await fails('style.set', { banding: 'dotted' }) !== null);
    const after = await call('style.get');
    check('... and nothing changes', after.banding === 'quantized' && after.bands === 8, JSON.stringify([after.banding, after.bands]));
    await page.close();
  },
};

// The fixtures directory supplies the test's own files (the Python script);
// examples/hello supplies the embedding demo page for applets without one.
const server = await serve(resolve(dist), join(tools, 'fixtures'), join(tools, '..', 'examples', 'hello'));
const site = `http://127.0.0.1:${server.address().port}/`;
const browser = await launch();
try {
  for (const name of selected.length ? selected : Object.keys(tests)) {
    if (!tests[name]) throw new Error(`unknown test '${name}'`);
    console.log(`${name}:`);
    await tests[name](browser, site);
  }
} catch (error) {
  check(`no exception: ${error.stack ?? error}`, false);
} finally {
  await browser.close();
  server.close();
}
console.log(failures ? `${failures} check(s) FAILED` : 'all checks passed');
process.exit(failures ? 1 : 0);
