// af.js — starts an applet and exposes its script interface to JavaScript.
//
//   import { startApplet } from './af.js';
//   const applet = await startApplet('applet-name');
//   const { result, arrays } = applet.call('mesh.get', { name: 'bunny' });
//
// The running applet is also available as `window.af`, which makes it easy to
// try commands in the browser console:  af.call('help').result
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

  // Run a command.  `arrays` maps names to typed arrays; an array may carry a
  // `shape` property (e.g. [n, 3]), otherwise it is one-dimensional.
  // Returns { result, arrays }; throws an Error if the command fails.
  call(name, args = {}, arrays = {}) {
    const m = this.module;

    // Request: JSON header + concatenated array bytes, each padded to 8.
    const descriptors = [];
    let size = 0;
    for (const [key, array] of Object.entries(arrays)) {
      descriptors.push({ name: key, dtype: dtypeOf(array), shape: array.shape ?? [array.length] });
      size += pad8(array.byteLength);
    }
    const header = m.stringToNewUTF8(JSON.stringify({ cmd: name, args, arrays: descriptors }));
    const payload = m._malloc(Math.max(size, 1));
    let offset = 0;
    for (const array of Object.values(arrays)) {
      m.HEAPU8.set(new Uint8Array(array.buffer, array.byteOffset, array.byteLength), payload + offset);
      offset += pad8(array.byteLength);
    }

    const block = m._af_call(header, payload, size);
    m._free(header);
    m._free(payload);

    // Reply block: [u32 header size][u32 payload size][header][pad to 8][payload].
    // The heap may have grown during the call: read HEAPU8 afresh.
    const heap = m.HEAPU8;
    const sizes = new DataView(heap.buffer, block, 8);
    const headerSize = sizes.getUint32(0, true);
    const reply = JSON.parse(new TextDecoder().decode(heap.subarray(block + 8, block + 8 + headerSize)));
    const result = { result: reply.result ?? null, arrays: {} };
    if (reply.ok) {
      let at = block + pad8(8 + headerSize);
      for (const d of reply.arrays) {
        const Type = DTYPES[d.dtype];
        const count = d.shape.reduce((a, b) => a * b, 1);
        const bytes = count * Type.BYTES_PER_ELEMENT;
        // Copy out of the wasm heap: the block is freed below.
        const array = new Type(heap.buffer.slice(at, at + bytes));
        array.shape = d.shape;
        result.arrays[d.name] = array;
        at += pad8(bytes);
      }
    }
    m._free(block);
    if (!reply.ok) throw new Error(`${name}: ${reply.error}`);
    return result;
  }

  // A screenshot of the applet as a PNG Blob.
  screenshot() {
    return new Blob([this.call('screenshot').arrays.png], { type: 'image/png' });
  }
}

// Let a page that embeds this one in an <iframe> run commands:
//   frame.contentWindow.postMessage({ af: 'call', id, name, args, arrays }, '*')
// is answered with { af: 'reply', id, ok, result, arrays } or { ..., ok: false, error }.
// Commands only affect the applet itself, so any origin may send them.
function listenForMessages(applet) {
  addEventListener('message', (event) => {
    const message = event.data;
    if (!message || message.af !== 'call' || !event.source) return;
    let reply;
    try {
      reply = { ok: true, ...applet.call(message.name, message.args ?? {}, message.arrays ?? {}) };
    } catch (error) {
      reply = { ok: false, error: error.message };
    }
    event.source.postMessage({ af: 'reply', id: message.id, ...reply }, event.origin === 'null' ? '*' : event.origin);
  });
  if (parent !== window) parent.postMessage({ af: 'ready' }, '*');
}

// Load and start the applet called `name` (the files `name`.js / .wasm next to
// this script) on the page's <canvas id="canvas">.
export async function startApplet(name) {
  const canvas = document.getElementById('canvas');
  const message = document.getElementById('af-message');
  const options = new URLSearchParams(location.search);
  try {
    // Right-drag pans the camera and ctrl-click (macOS) edits: no context menu.
    canvas.addEventListener('contextmenu', (event) => event.preventDefault());
    const { default: createApplet } = await import(`./${name}.js`);
    const module = await createApplet({ canvas });
    const applet = new Applet(module);
    window.af = applet;
    listenForMessages(applet);
    message?.remove();

    // Optional features, loaded only when asked for.
    if (options.has('bridge')) (await import('./bridge.js')).connectBridge(applet, options.get('bridge'));
    if (options.has('python')) (await import('./pyodide-host.js')).startPython(applet);
    return applet;
  } catch (error) {
    if (message) message.textContent = `This applet could not start.\n${error.message ?? error}`;
    throw error;
  }
}
