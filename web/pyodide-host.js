// pyodide-host.js — a Python console on the applet's page.
//
// Loaded by af.js when the page URL has `?python` or `?python=<script url>`.
// Python is Pyodide (CPython compiled to WebAssembly), fetched from a CDN only
// now, so that pages without the parameter pay nothing for it.  The console
// has numpy and the `appletfw` package (script/python, shipped next to this
// file in py/), and starts with
//
//   import appletfw
//   app = appletfw.connect()      # the applet on this page
//
// already done.  Python runs on the page's main thread: a long loop freezes
// the applet until it ends (see docs/scripting.md).

// The Pyodide release in use.  Pinned: a new release may change the Python
// and numpy versions, so move it deliberately and rerun tools/test-web.mjs.
const PYODIDE_VERSION = '314.0.8';
const PYODIDE_URL = `https://cdn.jsdelivr.net/pyodide/v${PYODIDE_VERSION}/full/`;

// The modules of appletfw that are needed in the browser (af_add_applet copies
// the package to py/appletfw/).
const APPLETFW_FILES = ['__init__.py', '_applet.py', '_help.py', '_wire.py', '_transport_js.py'];

const STYLE = `
  #af-python { position: fixed; left: 0; right: 0; bottom: 0; z-index: 5; display: flex; flex-direction: column;
               height: 40%; min-height: 150px; background: #1e1e1eee; color: #ddd; font: 13px system-ui, sans-serif; }
  #af-python.collapsed { height: auto; min-height: 0; }
  #af-python.collapsed .af-python-body { display: none; }
  #af-python header { display: flex; align-items: center; gap: 8px; padding: 4px 8px; background: #2d2d2d; }
  #af-python header span { flex: 1; overflow: hidden; white-space: nowrap; text-overflow: ellipsis; color: #999; }
  #af-python button { font: inherit; color: #ddd; background: #444; border: 1px solid #666; border-radius: 3px;
                      padding: 2px 10px; cursor: pointer; }
  #af-python button:disabled { opacity: 0.5; cursor: default; }
  .af-python-body { flex: 1; display: flex; min-height: 0; }
  .af-python-body > * { flex: 1; min-width: 0; margin: 0; padding: 6px 8px; box-sizing: border-box; overflow: auto;
                        font: 13px ui-monospace, Menlo, Consolas, monospace; tab-size: 4; }
  #af-python textarea { resize: none; border: none; border-right: 1px solid #444; outline: none;
                        background: transparent; color: #eee; white-space: pre; }
  #af-python pre { white-space: pre-wrap; overflow-wrap: anywhere; }
  #af-python .error { color: #f88; }
`;

// Build the console: a bar (title, status, Run, collapse) over an editor and
// an output pane.  Returns its parts.
function createConsole() {
  const style = document.createElement('style');
  style.textContent = STYLE;
  document.head.append(style);

  const panel = document.createElement('div');
  panel.id = 'af-python';
  panel.innerHTML = `
    <header>
      <b>Python</b><span class="af-python-status"></span>
      <button class="af-python-run" title="Run the code (Ctrl+Enter or ⌘+Enter)" disabled>Run</button>
      <button class="af-python-toggle" title="Collapse or expand the console">▾</button>
    </header>
    <div class="af-python-body">
      <textarea spellcheck="false" autocapitalize="off" placeholder="# \`app\` is this applet. To see what it can do:\napp.help()"></textarea>
      <pre></pre>
    </div>`;
  document.body.append(panel);

  const ui = {
    panel,
    status: panel.querySelector('.af-python-status'),
    run: panel.querySelector('.af-python-run'),
    editor: panel.querySelector('textarea'),
    output: panel.querySelector('pre'),
  };
  panel.querySelector('.af-python-toggle').onclick = (event) => {
    event.target.textContent = panel.classList.toggle('collapsed') ? '▴' : '▾';
  };
  return ui;
}

// Download Pyodide and numpy, install appletfw into its file system and
// return the interpreter.  `print(text, className)` receives Python's output.
async function loadPython(print, setStatus) {
  setStatus(`loading Pyodide ${PYODIDE_VERSION}…`);
  const { loadPyodide } = await import(`${PYODIDE_URL}pyodide.mjs`);
  const pyodide = await loadPyodide({ indexURL: PYODIDE_URL });
  pyodide.setStdout({ batched: (line) => print(`${line}\n`) });
  pyodide.setStderr({ batched: (line) => print(`${line}\n`, 'error') });

  setStatus('loading numpy…');
  await pyodide.loadPackage('numpy', { messageCallback: () => {} });

  // The working directory is on Python's module search path.
  pyodide.FS.mkdirTree('appletfw');
  await Promise.all(APPLETFW_FILES.map(async (file) => {
    // With this module's own "?v=<version>", to get the files of the same build.
    const response = await fetch(new URL(`./py/appletfw/${file}${new URL(import.meta.url).search}`, import.meta.url));
    if (!response.ok) throw new Error(`cannot load py/appletfw/${file} (HTTP ${response.status})`);
    pyodide.FS.writeFile(`appletfw/${file}`, await response.text());
  }));
  return pyodide;
}

// Show the Python console and start Python.  `scriptUrl` (optional) is put
// into the editor; a script from the applet's own site is also run at once.
// A script from elsewhere is only shown, for the user to read and run: a
// link must not be able to run somebody else's code on this site unseen.
// `applet` is not used directly — Python reaches it as `window.af` — but
// taking it makes the order explicit: the applet must be running.  Resolves to
// the Pyodide interpreter.
export async function startPython(applet, scriptUrl = '') {
  const ui = createConsole();
  const setStatus = (text) => { ui.status.textContent = text; };
  const print = (text, className) => {
    const span = document.createElement('span');
    if (className) span.className = className;
    span.textContent = text;
    ui.output.append(span);
    ui.output.scrollTop = ui.output.scrollHeight;
  };

  try {
    let autorun = false;
    if (scriptUrl) {
      const url = new URL(scriptUrl, location.href);
      const response = await fetch(url);
      if (!response.ok) throw new Error(`cannot load ${url} (HTTP ${response.status})`);
      ui.editor.value = await response.text();
      // Same site, also after redirects: only then is the script trusted to run by itself.
      autorun = url.origin === location.origin && new URL(response.url).origin === location.origin;
      if (!autorun) print(`Loaded ${url}.\nIt comes from another site: read it, then press Run.\n`);
    }

    // Nothing above or below blocks the applet: it keeps drawing while the
    // downloads are under way.
    const pyodide = await loadPython(print, setStatus);
    const namespace = pyodide.globals.get('dict')();
    pyodide.runPython('import appletfw\napp = appletfw.connect()', { globals: namespace });

    const run = async () => {
      ui.run.disabled = true;
      setStatus('running…');
      try {
        const code = ui.editor.value;
        await pyodide.loadPackagesFromImports(code, { messageCallback: () => {} });
        const value = await pyodide.runPythonAsync(code, { globals: namespace });
        // Like the interactive interpreter, show what a final expression evaluates to.
        if (value !== undefined) print(`${pyodide.globals.get('repr')(value)}\n`);
        value?.destroy?.();
      } catch (error) {
        print(`${error.message}\n`, 'error');  // for Python errors, the traceback
      }
      ui.run.disabled = false;
      setStatus('ready — Ctrl+Enter runs the code');
    };
    ui.run.onclick = run;
    ui.editor.addEventListener('keydown', (event) => {
      if (event.key === 'Enter' && (event.ctrlKey || event.metaKey) && !ui.run.disabled) {
        event.preventDefault();
        run();
      }
    });
    if (autorun) await run();
    else {
      ui.run.disabled = false;
      setStatus('ready — Ctrl+Enter runs the code');
    }
    return pyodide;
  } catch (error) {
    setStatus('failed to start');
    print(`${error.message ?? error}\n`, 'error');
    throw error;
  }
}
