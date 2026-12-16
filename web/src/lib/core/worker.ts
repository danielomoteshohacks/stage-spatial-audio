// The render worker: keeps the compiled engine and the head filter table, and runs each job in a
// fresh engine instance (see core.ts for why), off the page's thread so playback and the
// interface stay smooth while a song renders.
import { Core, CoreError } from "./core";
import type { Request, Response } from "./protocol";
import { SIGNALS } from "../signals";
import wasmUrl from "./soundstage.wasm?url";
import tableUrl from "./ku100-horizontal.bin?url";

let assets: Promise<{ module: WebAssembly.Module; table: Uint8Array }> | null = null;

async function fetchOk(url: string): Promise<globalThis.Response> {
  const res = await fetch(url);
  if (!res.ok) throw new CoreError(`Could not load the engine (${res.status}).`);
  return res;
}

function load() {
  assets ??= (async () => {
    const [module, table] = await Promise.all([
      (async () => {
        const res = await fetchOk(wasmUrl);
        // compileStreaming needs the server to label the file application/wasm; compile the bytes
        // when it does not.
        try {
          return await WebAssembly.compileStreaming(res.clone());
        } catch {
          return await WebAssembly.compile(await res.arrayBuffer());
        }
      })(),
      fetchOk(tableUrl).then(async (r) => new Uint8Array(await r.arrayBuffer())),
    ]);
    return { module, table };
  })().catch((e) => {
    assets = null; // let the next job try again, for example once the network is back
    throw e;
  });
  return assets;
}

const post = (msg: Response, transfer: Transferable[] = []) =>
  (self as unknown as Worker).postMessage(msg, transfer);

self.onmessage = async (event: MessageEvent<Request>) => {
  const req = event.data;
  try {
    // Test signals are made here too: the demo groove takes about half a second of arithmetic on
    // a laptop and two on a phone, which on the page's thread would hold up its first paint.
    if (req.kind === "signal") {
      const entry = SIGNALS.find((s) => s.id === req.signal);
      if (!entry) throw new CoreError(`There is no test signal called ${req.signal}.`);
      const signal = entry.make();
      post({ id: req.id, kind: "signal", signal }, [signal.left.buffer, signal.right.buffer]);
      return;
    }
    const { module, table } = await load();
    const core = await Core.create(module, table);
    if (req.kind === "analyse") {
      post({ id: req.id, kind: "analysed", analysis: core.analyse(req.left, req.right, req.rate) });
    } else if (req.kind === "render") {
      let last = 0;
      const out = core.render(req.left, req.right, req.rate, req.params, (f) => {
        // A message every 2 percent is plenty for a progress bar.
        if (f - last >= 0.02 || f >= 1) {
          last = f;
          post({ id: req.id, kind: "progress", fraction: f, stage: "render" });
        }
      });
      post({ id: req.id, kind: "progress", fraction: 1, stage: "analyse" });
      const analysis = core.analyse(out.left, out.right, req.rate);
      post({ id: req.id, kind: "rendered", ...out, analysis }, [out.left.buffer, out.right.buffer]);
    } else {
      const ear = core.earResponse(req.az, req.rate);
      post({ id: req.id, kind: "ear", ...ear }, [ear.left.buffer, ear.right.buffer]);
    }
  } catch (e) {
    const message =
      e instanceof CoreError
        ? e.message
        : e instanceof RangeError || (e instanceof Error && /memory/i.test(e.message))
          ? "This browser did not give the engine enough memory for a file this long."
          : `The engine stopped: ${e instanceof Error ? e.message : String(e)}`;
    post({ id: req.id, kind: "error", message });
  }
};
