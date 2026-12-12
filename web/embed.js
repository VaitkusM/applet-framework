// embed.js — live applets inside any web page.  For the HOST page:
//
//   <script type="module" src="https://USER.github.io/APPLET/embed.js"></script>
//   <div class="af-applet" data-src="https://USER.github.io/APPLET/?embed"
//        data-poster="shot.png" style="width:100%; aspect-ratio:16/10"></div>
//
// Each such element first shows a poster (the image, or a plain placeholder)
// with a play button, and loads the applet in an <iframe> only when clicked.
// A page with many demos therefore stays light and does not run into the
// browser's limit on simultaneous WebGL contexts (about 16).  With the
// attribute `data-autoload` the applet loads by itself once it scrolls into
// view.
//
// The element's `afApplet` property (also returned by `mount`) drives the
// applet from the host page:
//
//   const demo = document.querySelector('#demo').afApplet;
//   await demo.call('style.set', { shading: 'isophotes' });   // loads it if necessary
//   const { result, arrays } = await demo.call('mesh.get', { name: 'knot' });
//
// No dependencies; works across origins (commands travel by postMessage, see
// listenForMessages in af.js).  docs/embedding.md has the details.

const STYLE = `
  .af-applet { position: relative; overflow: hidden; background: #333; }
  .af-applet > iframe, .af-applet > .af-poster { position: absolute; inset: 0; width: 100%; height: 100%; border: 0; }
  .af-poster { padding: 0; cursor: pointer; background: #333 center / cover no-repeat; }
  /* The play button: a disc with a triangle. */
  .af-poster::after { content: ''; position: absolute; left: 50%; top: 50%; width: 64px; height: 64px;
                      transform: translate(-50%, -50%); border-radius: 50%; transition: background 0.15s;
                      background: #000a url('data:image/svg+xml,<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64"><path d="M25 18v28l22-14z" fill="white"/></svg>'); }
  .af-poster:hover::after, .af-poster:focus-visible::after { background-color: #06cc; }
`;

// One embedded applet: the host-page side of an element with class "af-applet".
export class AppletFrame {
  // Use mount(element) rather than the constructor.
  constructor(element) {
    this.element = element;
    this.iframe = null;      // set by load()
    this.loaded = null;      // promise of load(), once started
    this.pending = new Map();  // call id -> { resolve, reject }
    this.nextId = 1;

    const poster = document.createElement('button');
    poster.className = 'af-poster';
    poster.title = 'Load the interactive demo';
    if (element.dataset.poster) poster.style.backgroundImage = `url("${encodeURI(element.dataset.poster)}")`;
    poster.onclick = () => this.load().catch(() => {});  // (the page of the applet says why, if it cannot start)
    element.replaceChildren(poster);

    if (element.hasAttribute('data-autoload')) {
      const observer = new IntersectionObserver((entries) => {
        if (entries.some((entry) => entry.isIntersecting)) {
          observer.disconnect();
          this.load().catch(() => {});  // the applet's own page says why it could not start
        }
      });
      observer.observe(element);
    }
  }

  // Replace the poster by the applet.  Returns a promise that resolves (to
  // this object) when the applet is running, and is rejected if the applet
  // reports that it could not start; safe to call more than once.
  load() {
    this.loaded ??= new Promise((resolve, reject) => {
      const iframe = document.createElement('iframe');
      iframe.src = this.element.dataset.src;
      iframe.allow = 'fullscreen; clipboard-read; clipboard-write';
      iframe.title = this.element.title || 'Interactive demo';
      addEventListener('message', (event) => {
        // Several applets may be talking: only this one's messages count.
        if (event.source !== iframe.contentWindow || !event.data) return;
        const message = event.data;
        if (message.af === 'ready') resolve(this);
        if (message.af === 'failed') reject(new Error(`The applet could not start: ${message.error}`));
        if (message.af !== 'reply' || !this.pending.has(message.id)) return;
        const { resolve: done, reject } = this.pending.get(message.id);
        this.pending.delete(message.id);
        if (!message.ok) return reject(new Error(message.error));
        // postMessage drops the arrays' `shape` property; af.js sends the shapes separately.
        for (const [name, shape] of Object.entries(message.shapes ?? {})) message.arrays[name].shape = shape;
        done({ result: message.result, arrays: message.arrays });
      });
      this.iframe = iframe;
      this.element.replaceChildren(iframe);
    });
    return this.loaded;
  }

  // Run a command in the applet, loading it first if necessary — the same as
  // Applet.call in af.js, but asynchronous: resolves to { result, arrays },
  // rejects with an Error if the command fails.
  async call(name, args = {}, arrays = {}) {
    await this.load();
    const id = this.nextId++;
    const shapes = Object.fromEntries(
      Object.entries(arrays).filter(([, array]) => array.shape).map(([key, array]) => [key, array.shape]));
    return new Promise((resolve, reject) => {
      this.pending.set(id, { resolve, reject });
      // Commands are not secret and the applet accepts them from anyone, so any target origin will do.
      this.iframe.contentWindow.postMessage({ af: 'call', id, name, args, arrays, shapes }, '*');
    });
  }
}

// Turn `element` (which has a `data-src` attribute) into an embedded applet
// and return its AppletFrame.  Called automatically for every element with
// class "af-applet" present when this script loads; call it yourself for
// elements created later.
export function mount(element) {
  if (!document.getElementById('af-embed-style')) {
    const style = document.createElement('style');
    style.id = 'af-embed-style';
    style.textContent = STYLE;
    document.head.append(style);
  }
  element.afApplet ??= new AppletFrame(element);
  return element.afApplet;
}

// Module scripts run after the document has been parsed: the elements exist.
document.querySelectorAll('.af-applet').forEach(mount);
