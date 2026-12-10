// bridge.js — lets a local Python or Julia process drive the applet.
//
// Loaded by af.js when the page URL has `?bridge=ws://127.0.0.1:PORT/TOKEN`.
// The applet is the WebSocket *client*; the script (appletfw.serve() in
// Python, AppletBridge.serve() in Julia) is the server and puts its address
// into the URL it opens.  Each request is answered with one reply, in order.
//
// Frame format, binary messages in both directions:
//   [u32 header size][u32 payload size][header: JSON][padding to 8][payload]
// (sizes little-endian).  Request header: { id, cmd, args, arrays }; reply
// header: { id, ok: true, result, arrays } or { id, ok: false, error }.  The
// payload holds the arrays' bytes exactly as Applet.callWire (af.js) takes
// and returns them, so frames are forwarded without unpacking the arrays.
//
// Security: the bridge only ever connects to this computer (a loopback
// address), and all a server can do is run the applet's commands — there is
// no command that evaluates code, and none must be added.  The token in the
// URL is for the server's benefit: it proves that the connection comes from
// the page the server opened.  See docs/scripting.md.

const LOOPBACK_HOSTS = ['127.0.0.1', 'localhost', '[::1]'];
const pad8 = (n) => (n + 7) & ~7;

// Build a frame from a header object and payload bytes.
export function encodeFrame(header, payload) {
  const json = new TextEncoder().encode(JSON.stringify(header));
  const payloadAt = pad8(8 + json.length);
  const frame = new Uint8Array(payloadAt + payload.length);
  const sizes = new DataView(frame.buffer);
  sizes.setUint32(0, json.length, true);
  sizes.setUint32(4, payload.length, true);
  frame.set(json, 8);
  frame.set(payload, payloadAt);
  return frame;
}

// Split a frame (ArrayBuffer) into { header, payload }; throws if it is malformed.
export function decodeFrame(buffer) {
  if (buffer.byteLength < 8) throw new Error('frame is shorter than its size fields');
  const sizes = new DataView(buffer);
  const headerSize = sizes.getUint32(0, true);
  const payloadSize = sizes.getUint32(4, true);
  const payloadAt = pad8(8 + headerSize);
  if (8 + headerSize > buffer.byteLength || (payloadSize > 0 && payloadAt + payloadSize > buffer.byteLength))
    throw new Error('frame is shorter than its header says');
  return {
    header: JSON.parse(new TextDecoder().decode(new Uint8Array(buffer, 8, headerSize))),
    payload: new Uint8Array(buffer, payloadSize > 0 ? payloadAt : 0, payloadSize),
  };
}

// A small pill in the corner of the page that shows the state of the bridge.
function createIndicator() {
  const indicator = document.createElement('div');
  indicator.id = 'af-bridge';
  indicator.style.cssText =
    'position:fixed; right:8px; bottom:8px; z-index:10; padding:3px 9px; border-radius:10px;' +
    'font:12px system-ui,sans-serif; color:#fff; pointer-events:none; opacity:0.85;';
  document.body.append(indicator);
  return (text, color) => {
    indicator.textContent = text;
    indicator.style.background = color;
  };
}

// Connect `applet` (an Applet from af.js) to the bridge server at `url` and
// answer its requests until the connection closes.  There is no reconnection:
// a new serve() opens a new page.  Returns the WebSocket, or null if the URL
// was refused.
export function connectBridge(applet, url) {
  const show = createIndicator();
  let target = null;
  try {
    target = new URL(url);
  } catch {
    // Reported below, like any other address that is not acceptable.
  }
  // Never let a link make the applet talk to another machine.
  if (!target || target.protocol !== 'ws:' || !LOOPBACK_HOSTS.includes(target.hostname)) {
    show('bridge refused: not a ws:// address on this computer', '#a33');
    console.warn(`af: refused to connect the bridge to ${url}: only ws://127.0.0.1, ws://localhost and ws://[::1] are allowed`);
    return null;
  }

  const socket = new WebSocket(target);
  socket.binaryType = 'arraybuffer';
  show('bridge: connecting…', '#666');
  socket.onopen = () => show('bridge: connected', '#2a7');
  socket.onclose = (event) =>
    show(`bridge: disconnected${event.reason ? ` (${event.reason})` : ''}`, '#a33');
  socket.onmessage = (event) => {
    let id = null;
    let reply;
    try {
      const { header, payload } = decodeFrame(event.data);
      id = header.id;
      reply = applet.callWire(header, payload);
    } catch (error) {
      // A malformed frame; failing commands are reported by callWire itself.
      reply = { header: { ok: false, error: `bad request: ${error.message}` }, payload: new Uint8Array(0) };
    }
    socket.send(encodeFrame({ id, ...reply.header }, reply.payload));
  };
  return socket;
}
