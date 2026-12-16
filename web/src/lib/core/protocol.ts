// Messages between the page and the render worker. Audio travels as transferred buffers, so a
// four-minute song moves between threads without being copied.
import type { Analysis } from "./analysis";
import type { Params } from "./params";
import type { RenderReport } from "./core";

export type Request =
  | { id: number; kind: "analyse"; left: Float32Array; right: Float32Array; rate: number }
  | { id: number; kind: "render"; left: Float32Array; right: Float32Array; rate: number; params: Params }
  | { id: number; kind: "ear"; az: number; rate: number };

export type Response =
  | { id: number; kind: "progress"; fraction: number; stage: "render" | "analyse" }
  | { id: number; kind: "analysed"; analysis: Analysis }
  | { id: number; kind: "rendered"; left: Float32Array; right: Float32Array; report: RenderReport; analysis: Analysis }
  | { id: number; kind: "ear"; left: Float32Array; right: Float32Array }
  | { id: number; kind: "error"; message: string };
