// The sample bank: library instruments and drum kits, made once (in a worker when there is one)
// and turned into AudioBuffers for each audio context.
import type { InstrumentSound } from './dsp';
import type { Wavetable } from './synth-dsp';
const SR = 44100;   // the rate dsp.ts makes the samples at

export type Kit = Map<number, Float32Array>;

const instrumentCache = new Map<string, Promise<InstrumentSound>>();
const kitCache = new Map<string, Promise<Kit>>();
const tableCache = new Map<string, Promise<Wavetable>>();
const ready = new Map<string, InstrumentSound | Kit | Wavetable>();

let worker: Worker | null | undefined;
let nextRequest = 1;
const pending = new Map<number, (data: any) => void>();

function getWorker(): Worker | null {
  if (worker !== undefined) return worker;
  try {
    worker = typeof Worker !== 'undefined' ? new Worker (new URL ('./worker.ts', import.meta.url), { type: 'module' }) : null;
    if (worker) worker.onmessage = (e) => { pending.get (e.data.id)?.(e.data); pending.delete (e.data.id); };
  } catch {
    worker = null;
  }
  return worker;
}

function request (kind: 'instrument' | 'kit' | 'wavetable', name: string): Promise<any> {
  const w = getWorker();
  if (!w && kind === 'wavetable') return import ('./synth-dsp').then (d => ({ table: d.makeWavetable (name) }));
  if (!w) return import ('./dsp').then (d => (kind === 'kit' ? { kit: d.makeKit (name) } : { sound: d.makeInstrument (name) }));
  return new Promise ((resolve, reject) => {
    const id = nextRequest++;
    pending.set (id, (data) => (data.error ? reject (new Error (data.error)) : resolve (data)));
    w.postMessage ({ id, kind, name });
  });
}

export function loadInstrument (id: string): Promise<InstrumentSound> {
  let p = instrumentCache.get (id);
  if (!p) {
    p = request ('instrument', id).then (d => { ready.set (`i:${id}`, d.sound); return d.sound as InstrumentSound; });
    p.catch (() => instrumentCache.delete (id));
    instrumentCache.set (id, p);
  }
  return p;
}

export function loadKit (id: string): Promise<Kit> {
  let p = kitCache.get (id);
  if (!p) {
    p = request ('kit', id).then (d => {
      const kit: Kit = d.kit ?? new Map ((d.notes as number[]).map ((n, i) => [n, (d.data as Float32Array[])[i]]));
      ready.set (`k:${id}`, kit);
      return kit;
    });
    p.catch (() => kitCache.delete (id));
    kitCache.set (id, p);
  }
  return p;
}

/** One of the Wavetable synth's tables (made in the worker: the FFTs take a moment). */
export function loadWavetable (id: string): Promise<Wavetable> {
  let p = tableCache.get (id);
  if (!p) {
    p = request ('wavetable', id).then (d => { ready.set (`w:${id}`, d.table); return d.table as Wavetable; });
    p.catch (() => tableCache.delete (id));
    tableCache.set (id, p);
  }
  return p;
}

export const readyWavetable = (id: string) => ready.get (`w:${id}`) as Wavetable | undefined;

/** The sound if it is already made (scheduling can't wait). */
export const readyInstrument = (id: string) => ready.get (`i:${id}`) as InstrumentSound | undefined;
export const readyKit = (id: string) => ready.get (`k:${id}`) as Kit | undefined;

// ---------------------------------------------------------------- AudioBuffers per context

const buffers = new WeakMap<BaseAudioContext, Map<Float32Array, AudioBuffer>>();

export function bufferFor (ctx: BaseAudioContext, data: Float32Array): AudioBuffer {
  let m = buffers.get (ctx);
  if (!m) { m = new Map(); buffers.set (ctx, m); }
  let b = m.get (data);
  if (!b) {
    b = ctx.createBuffer (1, data.length, SR);
    b.copyToChannel (data as Float32Array<ArrayBuffer>, 0);
    m.set (data, b);
  }
  return b;
}
