#!/usr/bin/env node
// test-web.mjs — browser-side tests of the scripting and embedding layer,
// run against a built applet in headless Chrome:
//
//   node tools/test-web.mjs <dist-dir> [bridge] [python] [embed]
//
//   bridge   bridge.js refuses every address that is not on this computer
//   python   the Python console (?python): Pyodide loads from the CDN, the
//            appletfw package works in it, the keyboard goes where the focus is
//   embed    embed.js and ?embed: wheel, keyboard and commands with two
//            embedded applets on one page (examples/hello/embed-demo.html)
//
// Without names all three run.  Exit status is non-zero if a check fails.
// The other end of the bridge is tested from the clients: `pytest
// script/python` and script/julia/AppletBridge/test/runtests.jl.

import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { launch, serve } from './browser.mjs';

const tools = dirname(fileURLToPath(import.meta.url));
const [dist, ...selected] = process.argv.slice(2);
if (!dist) {
  console.error('usage: node tools/test-web.mjs <dist-dir> [bridge] [python] [embed]');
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
