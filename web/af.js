// af.js — starts an applet and exposes its script interface to JavaScript.
//
//   import { startApplet } from './af.js';
//   const applet = await startApplet('applet-name');
//   const { result, arrays } = applet.call('mesh.get', { name: 'bunny' });
//
// The running applet is also available as `window.af`, which makes it easy to
// try commands in the browser console:  af.help()  lists them and says how
// they are called,  af.help('mesh.set')  describes one.
//
// A page that embeds the applet in an <iframe> can call commands with
// postMessage; see `listenForMessages` below and embed.js.

// dtype codes of the wire format <-> JavaScript typed arrays.
const DTYPES = {
  f8: Float64Array, f4: Float32Array,
  i1: Int8Array, i2: Int16Array, i4: Int32Array, i8: BigInt64Array,
  u1: Uint8Array, u2: Uint16Array, u4: Uint32Array, u8: BigUint64Array,
};
const dtypeOf = (array) => {
  // Uint8ClampedArray and friends are not part of the format.
  const entry = Object.entries(DTYPES).find(([, type]) => array.constructor === type);
  if (!entry) throw new TypeError(`unsupported array type ${array.constructor.name}`);
  return entry[0];
};
const pad8 = (n) => (n + 7) & ~7;

export class Applet {
  constructor(module) {
    this.module = module;
  }

  // Run a command in wire form: `header` is the request object
  // { cmd, args, arrays: [{ name, dtype, shape }] } and `payload` (Uint8Array)
  // holds the bytes of those arrays, little-endian, each padded to 8.
  // Returns { header, payload } with header { ok, result, arrays } or
  // { ok: false, error }; never throws for a failing command.  This is what
  // call() is built on, and what bridge.js uses to forward requests from
  // Python or Julia without unpacking them.
  callWire(header, payload = new Uint8Array(0)) {
    const m = this.module;
    const headerPtr = m.stringToNewUTF8(JSON.stringify(header));
    const payloadPtr = m._malloc(Math.max(payload.length, 1));
    m.HEAPU8.set(payload, payloadPtr);
    const block = m._af_call(headerPtr, payloadPtr, payload.length);
    m._free(headerPtr);
    m._free(payloadPtr);

    // Reply block: [u32 header size][u32 payload size][header][pad to 8][payload].
    // The heap may have grown during the call: read HEAPU8 afresh.
    const heap = m.HEAPU8;
    const sizes = new DataView(heap.buffer, block, 8);
    const headerSize = sizes.getUint32(0, true);
    const payloadSize = sizes.getUint32(4, true);
    const payloadAt = block + pad8(8 + headerSize);
    const reply = {
      header: JSON.parse(new TextDecoder().decode(heap.subarray(block + 8, block + 8 + headerSize))),
      // Copy out of the wasm heap: the block is freed below.
      payload: heap.slice(payloadAt, payloadAt + payloadSize),
    };
    m._free(block);
    return reply;
  }

  // Run a command.  `arrays` maps names to typed arrays; an array may carry a
  // `shape` property (e.g. [n, 3]), otherwise it is one-dimensional.
  // Returns { result, arrays }; throws an Error if the command fails.
  call(name, args = {}, arrays = {}) {
    // Request: the arrays' bytes one after the other, each padded to 8.
    const descriptors = [];
    let size = 0;
    for (const [key, array] of Object.entries(arrays)) {
      descriptors.push({ name: key, dtype: dtypeOf(array), shape: array.shape ?? [array.length] });
      size += pad8(array.byteLength);
    }
    const payload = new Uint8Array(size);
    let offset = 0;
    for (const array of Object.values(arrays)) {
      payload.set(new Uint8Array(array.buffer, array.byteOffset, array.byteLength), offset);
      offset += pad8(array.byteLength);
    }

    const reply = this.callWire({ cmd: name, args, arrays: descriptors }, payload);
    if (!reply.header.ok) throw new Error(`${name}: ${reply.header.error}`);

    const result = { result: reply.header.result ?? null, arrays: {} };
    let at = 0;
    for (const d of reply.header.arrays) {
      const Type = DTYPES[d.dtype];
      const bytes = d.shape.reduce((a, b) => a * b, 1) * Type.BYTES_PER_ELEMENT;
      // slice(): each array gets a buffer of its own, correctly aligned.
      const array = new Type(reply.payload.buffer.slice(at, at + bytes));
      array.shape = d.shape;
      result.arrays[d.name] = array;
      at += pad8(bytes);
    }
    return result;
  }

  // How to use the commands, as text (and printed to the console): without
  // `pattern` how a command is called and a line on each; with the name of a
  // command, or a text that names contain, those commands in full.  A
  // description comes from the applet as written (see af/commands.hh), with
  // its example as a call in JavaScript.
  help(pattern) {
    const commands = this.call('help').result;
    const names = Object.keys(commands).sort();
    const chosen = pattern === undefined ? names
      : pattern in commands ? [pattern]
      : names.filter((name) => name.toLowerCase().includes(String(pattern).toLowerCase()));
    let text;
    if (chosen.length === 0) {
      text = `No command has '${pattern}' in its name (${names.length} commands; af.help() lists all).`;
    } else if (pattern === undefined) {
      const width = Math.max(...names.map((name) => name.length));
      text = `How to call a command

    af.call('camera.fit')
    af.call('style.set', { shading: 'isophotes', wireframe: true })
        The name of the command, then its arguments as an object. Leave out
        the optional ones you do not want to set.

    const camera = af.call('camera.get').result
        What a command "Returns" is the \`result\` of the reply.

    af.call('mesh.set', { name: 'm' }, { points: P, triangles: T })
        "Arrays" go along as typed arrays in a third argument. Give a
        two-dimensional one its shape: P.shape = [n, 3].

    const { points, triangles } = af.call('mesh.get', { name: 'm' }).arrays
        "Returns arrays": the \`arrays\` of the reply, typed arrays with a
        \`shape\`.

    A command that cannot do what it is asked throws an Error with the
    applet's message, and has changed nothing.

Commands

` + names.map((name) => `    ${name.padEnd(width)}  ${commands[name].split('\n')[0].replace(/^(.+?[.!?])\s.*$/, '$1')}`).join('\n') +
        `\n\n${names.length} commands. af.help('mesh.set') describes one in full; af.help('mesh') all with 'mesh' in their name.`;
    } else {
      const entry = (name) => {
        const returnsArrays = /^Returns arrays/m.test(commands[name]);
        const returns = /^Returns(?! arrays)/m.test(commands[name]);
        const lines = commands[name].split('\n').map((line) => {
          const example = /^Example:\s*(.*)$/.exec(line);
          if (!example) return '    ' + line;
          const [args, arrays] = example[1].split(' + ');
          const parts = [`'${name}'`];
          if (args.trim() !== '{}' && args.trim() !== '' || arrays) parts.push(args.trim() || '{}');
          if (arrays) parts.push(`{ ${arrays.trim()} }`);
          const call = `af.call(${parts.join(', ')})`;
          return '    Example: ' + (returnsArrays ? `const arrays = ${call}.arrays` : returns ? `const result = ${call}.result` : call);
        });
        return [name, ...lines].join('\n');
      };
      text = chosen.map(entry).join('\n\n');
    }
    console.log(text);
    return text;
  }

  // A screenshot of the applet as a PNG Blob.
  screenshot() {
    return new Blob([this.call('screenshot').arrays.png], { type: 'image/png' });
  }
}

// Let a page that embeds this one in an <iframe> run commands:
//   frame.contentWindow.postMessage({ af: 'call', id, name, args, arrays, shapes }, '*')
// is answered with { af: 'reply', id, ok, result, arrays, shapes } or
// { ..., ok: false, error }.  postMessage copies typed arrays but drops their
// `shape` property, so shapes travel separately: `shapes` maps array names to
// shapes (optional in a request).  embed.js wraps all of this in a promise.
// Commands only affect the applet itself, so any origin may send them.
function listenForMessages(applet) {
  addEventListener('message', (event) => {
    const message = event.data;
    if (!message || message.af !== 'call' || !event.source) return;
    let reply;
    try {
      const arrays = message.arrays ?? {};
      for (const [name, shape] of Object.entries(message.shapes ?? {})) arrays[name].shape = shape;
      reply = { ok: true, ...applet.call(message.name, message.args ?? {}, arrays) };
      reply.shapes = Object.fromEntries(Object.entries(reply.arrays).map(([name, array]) => [name, array.shape]));
    } catch (error) {
      reply = { ok: false, error: error.message };
    }
    event.source.postMessage({ af: 'reply', id: message.id, ...reply }, event.origin === 'null' ? '*' : event.origin);
  });
  if (parent !== window) parent.postMessage({ af: 'ready' }, '*');
}

// Embedded in another page (`?embed`), the applet must not hijack scrolling:
// a reader who scrolls the host page with the wheel or a finger would
// otherwise get stuck zooming or turning every applet on the way.  So wheel
// and touch events are hidden from the applet (which lets the browser scroll
// the host page) until the user has clicked or tapped into it, and again once
// the frame loses focus or Escape is pressed.  The state is also the class
// `af-active` on <html>, which shell.html uses for `touch-action`.
//
// Must be called before the applet starts: listeners on `window` run in the
// order they were added, and these have to come before the applet's.
function yieldScrollingUntilClicked() {
  let active = false;
  const setActive = (value) => {
    active = value;
    document.documentElement.classList.toggle('af-active', value);
  };
  const hide = (event) => { if (!active) event.stopImmediatePropagation(); };
  document.documentElement.classList.add('af-embed');
  for (const type of ['wheel', 'touchstart', 'touchmove', 'touchend', 'touchcancel'])
    addEventListener(type, hide, { capture: true });
  // A mouse button going down is enough; a finger going down may be the start
  // of a scroll, so for touch it takes a complete tap (which ends in a click).
  addEventListener('pointerdown', (event) => { if (event.pointerType !== 'touch') setActive(true); }, { capture: true });
  addEventListener('click', () => setActive(true), { capture: true });
  addEventListener('keydown', (event) => { if (event.key === 'Escape') setActive(false); }, { capture: true });
  addEventListener('blur', () => setActive(false));
}

// Show an error that the applet cannot recover from, over the page.  Also
// called from C++ (af::platform::fatal).
function showFatal(text) {
  let box = document.getElementById('af-fatal');
  if (!box) {
    box = document.createElement('div');
    box.id = 'af-fatal';
    box.style.cssText = 'position:fixed;left:0;right:0;bottom:0;padding:12px 16px;white-space:pre-wrap;' +
        'font:14px system-ui,sans-serif;color:#fff;background:#8b1a1a;z-index:10';
    document.body.append(box);
  }
  box.textContent = text;
}

// A WebAssembly trap or an uncaught C++ exception ends the applet's frame
// loop for good: say so instead of leaving a frozen picture.
function reportCrashes() {
  const isCrash = (error) => error instanceof WebAssembly.RuntimeError ||
      (WebAssembly.Exception && error instanceof WebAssembly.Exception);
  const report = (error) => {
    if (isCrash(error)) showFatal(`The applet has stopped because of an internal error. Reload the page to restart it.\n${error.message ?? ''}`);
  };
  addEventListener('error', (event) => report(event.error));
  addEventListener('unhandledrejection', (event) => report(event.reason));
}

// Load and start the applet called `name` (the files `name`.js / .wasm next to
// this script) on the page's <canvas id="canvas">.  Parameters of the page URL
// switch on optional features (see docs/embedding.md and docs/scripting.md):
//   ?embed          the page is shown inside another one
//   ?bridge=<url>   connect to a local Python / Julia process
//   ?python[=<url>] show a Python console (and run the script at <url>)
//
// `version` identifies the build: it is appended to the URL of every file
// loaded, so that cached files of an older build are never mixed with those
// of this one (JavaScript and WebAssembly of different builds do not fit).
export async function startApplet(name, version = '') {
  const versioned = (url) => (version ? `${url}?v=${version}` : url);
  const canvas = document.getElementById('canvas');
  const message = document.getElementById('af-message');
  const options = new URLSearchParams(location.search);
  try {
    if (options.has('embed')) yieldScrollingUntilClicked();
    // Right-drag pans the camera and ctrl-click (macOS) edits: no context menu.
    canvas.addEventListener('contextmenu', (event) => event.preventDefault());
    globalThis.afShowFatal = showFatal;
    reportCrashes();
    const { default: createApplet } = await import(versioned(`./${name}.js`));
    // locateFile: where the module finds its .wasm and .data files.
    const module = await createApplet({ canvas, locateFile: (file, prefix) => versioned(prefix + file) });
    const applet = new Applet(module);
    window.af = applet;
    listenForMessages(applet);
    message?.remove();

    // Optional features, loaded only when asked for.
    if (options.has('bridge')) (await import(versioned('./bridge.js'))).connectBridge(applet, options.get('bridge'));
    if (options.has('python')) (await import(versioned('./pyodide-host.js'))).startPython(applet, options.get('python'));
    return applet;
  } catch (error) {
    if (message) message.textContent = `This applet could not start.\n${error.message ?? error}`;
    // A page that embeds this one is waiting for 'ready' (see web/embed.js).
    if (parent !== window) parent.postMessage({ af: 'failed', error: String(error.message ?? error) }, '*');
    throw error;
  }
}
