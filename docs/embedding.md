# Embedding

A built applet is a directory of static files (`build/web/dist/<name>/`:
`index.html`, `<name>.js`, `<name>.wasm`, optionally `<name>.data`, and the
framework's `af.js`, `embed.js`, `bridge.js`, `pyodide-host.js`, `py/`). Its
page always fills the browser window; to show an applet *inside* another
page, that page embeds the applet's page in an `<iframe>`. The frame keeps
the applet's styles, keyboard handling and WebGL context apart from the host
page, and works across sites.

A complete example is [examples/hello/embed-demo.html](../examples/hello/embed-demo.html),
published next to the hello applet
([live](https://vaitkusm.github.io/applet-framework/embed-demo.html)).

## A plain iframe

```html
<iframe src="https://USER.github.io/APPLET/?embed"
        style="width: 100%; aspect-ratio: 16 / 10; border: 0"
        allow="fullscreen; clipboard-read; clipboard-write"
        loading="lazy" title="Interactive demo"></iframe>
```

`?embed` tells the applet that it is a guest:

- **It does not capture scrolling.** The wheel (or a finger) over the applet
  scrolls the host page as usual. Only after a click (or tap) into the applet
  does the wheel zoom and a finger rotate; a click elsewhere on the page or
  the Escape key hands scrolling back.
- **It starts with the sidebar closed**, leaving the space to the model; the
  button in the corner opens it.

The keyboard needs no special care: keys go to the frame that was clicked
last, so shortcuts of one applet never reach another one or the host page.

## embed.js: load on click

A page with many live demos should not start them all: every applet
downloads and compiles its WebAssembly module, and browsers allow only a
limited number of WebGL contexts per page (about 16; the oldest is dropped
beyond that). `embed.js` shows a poster instead and loads the applet when
it is clicked:

```html
<script type="module" src="https://USER.github.io/APPLET/embed.js"></script>

<div class="af-applet"
     data-src="https://USER.github.io/APPLET/?embed"
     data-poster="shot.png"
     style="width: 100%; aspect-ratio: 16 / 10"></div>
```

| Attribute | |
|---|---|
| `class="af-applet"` | Marks the element; every such element present when the script loads is set up. Give it a size (`aspect-ratio`, or a height). |
| `data-src` | Address of the applet's page, with its parameters (`?embed`, `&file=...`). |
| `data-poster` | Optional image shown until the applet loads; without it a plain dark placeholder. Both carry a play button. |
| `data-autoload` | Optional: load without a click as soon as the element scrolls into view. |
| `title` | Optional: becomes the title of the frame (for screen readers). |

The script has no dependencies and is the same for every applet: load it
once per page, from any applet's site or from a copy of your own. A poster is
quickly made from the running applet — `af.screenshot()` in the browser
console, `app.screenshot()` in Python — or from the command line:

```sh
node tools/drive.mjs build/web/dist/my-applet --query "?embed" --size 800x500 --out shot.png
```

Elements created after the script has run are set up by hand:

```js
import { mount } from 'https://USER.github.io/APPLET/embed.js';
const applet = mount(element);        // an AppletFrame; also available as element.afApplet
```

## Calling commands from the host page

Every embedded applet can be driven with the commands of
[scripting.md](scripting.md). `embed.js` gives each element an `afApplet`
object for that:

```html
<div class="af-applet" id="demo" data-src="https://USER.github.io/APPLET/?embed"></div>
<button id="isophotes">Show isophotes</button>

<script type="module">
  const demo = document.getElementById('demo');
  document.getElementById('isophotes').onclick = async () => {
    await demo.afApplet.call('style.set', { shading: 'isophotes' });
    const { result } = await demo.afApplet.call('camera.get');
    console.log(result.distance);
  };
</script>
```

- `afApplet.call(name, args, arrays)` returns a promise of `{ result, arrays }`
  and rejects with an `Error` if the command fails. It loads the applet first
  if it is still a poster, and waits until it has started.
- `afApplet.load()` loads the applet without calling anything; its promise
  resolves when the applet runs, and is rejected if the applet reports that
  it could not start (no WebGL 2, a file that failed to load).
- `afApplet.iframe` is the frame element once loaded.
- Arrays are typed arrays, optionally with a `shape` property, exactly as for
  `af.call` on the applet's own page; they are copied between the pages.

Without `embed.js` the same is available as plain messages: the applet's page
posts `{ af: 'ready' }` to its parent when it has started (or
`{ af: 'failed', error }` if it could not), and answers

```js
frame.contentWindow.postMessage({ af: 'call', id: 1, name: 'style.set', args: { wireframe: true } }, '*');
```

with `{ af: 'reply', id: 1, ok: true, result, arrays, shapes }` or
`{ af: 'reply', id: 1, ok: false, error }` (see `listenForMessages` in
[web/af.js](../web/af.js); `shapes` carries the arrays' shapes, which
`postMessage` would otherwise drop). Commands are accepted from any page: they
can only change the applet's own, public state.

## URL parameters

| Parameter | Effect |
|---|---|
| `?embed` | Guest mode, see [above](#a-plain-iframe). |
| `?lang=<code>` | The language of the interface, e.g. `?lang=hu`; English (`en`) without it. The framework's own panels are available in English and Hungarian, an applet's texts in the languages it was translated to. |
| `?file=<url>` | Load a file at start-up, as if it had been dropped on the applet (if the applet handles files); may be repeated. Relative addresses are relative to the applet's page. |
| `?python` | Show the Python console. `?python=<url>` also loads a script into it. See [scripting.md](scripting.md#python-in-the-browser). |
| `?bridge=ws://127.0.0.1:<port>/<token>` | Connect to a local Python or Julia process. Written by `appletfw.serve()` / `AppletBridge.serve()`, not by hand; addresses that are not on this computer are refused. See [scripting.md](scripting.md#the-wire-format). |

Parameters combine: `https://USER.github.io/APPLET/?embed&file=models/cup.obj`.

### Files from other sites

`?file=` downloads with the browser's `fetch`, so a file on *another* site
must be served with a CORS header (`Access-Control-Allow-Origin: *`).

- GitHub Pages and `raw.githubusercontent.com` send it: files in any public
  repository work.
- Many ordinary web servers and file-sharing links do not; the applet then
  reports that the file cannot be loaded. Put such files next to the applet
  or next to the host page on a server you control.
- A file on the applet's own site (a relative address) always works.
- An `https://` applet cannot load `http://` files (mixed content).

## Hosting on GitHub Pages

An applet repository gets its page from the framework's reusable workflow
([.github/workflows/build-applet.yml](../.github/workflows/build-applet.yml));
see [creating-an-applet.md](creating-an-applet.md). It publishes
`build/web/dist/<name>/` at `https://USER.github.io/REPOSITORY/`. Notes for
embedding:

- Extra static files — demo pages, posters, scripts for `?python=` — are
  published with the applet when listed in `af_add_applet(... FILES page.html shot.png)`.
- GitHub Pages serves everything with `Access-Control-Allow-Origin: *`, so
  `embed.js` can be imported and files fetched from any other site.
- Nothing in an applet needs special response headers (no cross-origin
  isolation: applets are single-threaded), so any static host works the same
  way: copy the directory.
- An applet's address is permanent, but its content follows the repository.
  A host page that must not change with it should embed a copy of the dist
  directory instead.

## Checklist for a page with many demos

- Use `embed.js` with posters; reserve `data-autoload` for the one or two
  demos that should be live at once.
- Always pass `?embed`.
- Give every element an explicit size, so the page does not jump when an
  applet loads.
