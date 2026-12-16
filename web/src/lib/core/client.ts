// The page's handle on the render worker. One job at a time per kind of work: a new render
// replaces the one in flight by ending the worker, which is the only way to stop a WebAssembly
// loop mid-song, and starting a fresh one (the compiled engine is cached by the browser).
import type { Analysis } from "./analysis";
import type { RenderReport } from "./core";
import type { Params } from "./params";
import type { Request, Response } from "./protocol";
import type { Signal } from "../signals";

export class Cancelled extends Error {
  constructor() {
    super("Cancelled.");
  }
}

type Pending = {
  resolve: (r: Response) => void;
  reject: (e: Error) => void;
  progress?: (fraction: number, stage: "render" | "analyse") => void;
};

export class EngineClient {
  private worker: Worker | null = null;
  private pending = new Map<number, Pending>();
  private next = 1;

  constructor(private make: () => Worker) {}

  private ensure(): Worker {
    if (this.worker) return this.worker;
    const w = this.make();
    w.onmessage = (e: MessageEvent<Response>) => {
      const msg = e.data;
      const p = this.pending.get(msg.id);
      if (!p) return;
      if (msg.kind === "progress") {
        p.progress?.(msg.fraction, msg.stage);
        return;
      }
      this.pending.delete(msg.id);
      if (msg.kind === "error") p.reject(new Error(msg.message));
      else p.resolve(msg);
    };
    w.onerror = (e) => {
      e.preventDefault();
      this.fail(new Error("The engine stopped unexpectedly. If the file is very long, a shorter one may fit."));
    };
    this.worker = w;
    return w;
  }

  private fail(err: Error) {
    this.worker?.terminate();
    this.worker = null;
    const all = [...this.pending.values()];
    this.pending.clear();
    for (const p of all) p.reject(err);
  }

  /** Stop everything in flight; their promises reject with Cancelled. */
  cancel(): void {
    if (this.pending.size) this.fail(new Cancelled());
  }

  private send<T extends Response>(req: Request, transfer: Transferable[], progress?: Pending["progress"]): Promise<T> {
    const w = this.ensure();
    return new Promise<T>((resolve, reject) => {
      this.pending.set(req.id, { resolve: resolve as (r: Response) => void, reject, progress });
      w.postMessage(req, transfer);
    });
  }

  /** Copies are sent, so the caller's arrays stay usable (they are playing). */
  async analyse(left: Float32Array, right: Float32Array, rate: number): Promise<Analysis> {
    const l = left.slice(), r = right.slice();
    const res = await this.send<Extract<Response, { kind: "analysed" }>>(
      { id: this.next++, kind: "analyse", left: l, right: r, rate }, [l.buffer, r.buffer]);
    return res.analysis;
  }

  async render(
    left: Float32Array,
    right: Float32Array,
    rate: number,
    params: Params,
    progress?: Pending["progress"],
  ): Promise<{ left: Float32Array; right: Float32Array; report: RenderReport; analysis: Analysis }> {
    const l = left.slice(), r = right.slice();
    const res = await this.send<Extract<Response, { kind: "rendered" }>>(
      { id: this.next++, kind: "render", left: l, right: r, rate, params: { ...params } }, [l.buffer, r.buffer], progress);
    return { left: res.left, right: res.right, report: res.report, analysis: res.analysis };
  }

  /** A generated test signal, made in the worker. */
  async signal(id: string): Promise<Signal> {
    const res = await this.send<Extract<Response, { kind: "signal" }>>({ id: this.next++, kind: "signal", signal: id }, []);
    return res.signal;
  }

  async ear(az: number, rate: number): Promise<{ left: Float32Array; right: Float32Array }> {
    const res = await this.send<Extract<Response, { kind: "ear" }>>({ id: this.next++, kind: "ear", az, rate }, []);
    return { left: res.left, right: res.right };
  }

  dispose(): void {
    this.cancel();
    this.worker?.terminate();
    this.worker = null;
  }
}

export function createEngine(): EngineClient {
  return new EngineClient(() => new Worker(new URL("./worker.ts", import.meta.url), { type: "module" }));
}
