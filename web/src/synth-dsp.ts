// The sound of the app's Wavetable and Granular synths, sample by sample: a port of
// src/model/ImpSynth.cpp, WavetableSynth.cpp and GranularSynth.cpp. Runs in the 'imp-synth'
// audio worklet (synth-worklet.ts) and in tests. No DOM here.

// ---------------------------------------------------------------- FFT and wavetables

type Complex = [number, number];

/** In place, radix 2. sign -1: forward (e^-i), +1: inverse (unscaled). */
function fft (re: Float64Array, im: Float64Array, sign: number) {
  const n = re.length;
  for (let i = 1, j = 0; i < n; ++i) {
    let bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) { [re[i], re[j]] = [re[j], re[i]]; [im[i], im[j]] = [im[j], im[i]]; }
  }
  for (let len = 2; len <= n; len <<= 1) {
    const ang = sign * 2 * Math.PI / len, wr = Math.cos (ang), wi = Math.sin (ang);
    for (let i = 0; i < n; i += len) {
      let cr = 1, ci = 0;
      for (let k = 0; k < len / 2; ++k) {
        const a = i + k, b = a + len / 2;
        const xr = re[b] * cr - im[b] * ci, xi = re[b] * ci + im[b] * cr;
        re[b] = re[a] - xr; im[b] = im[a] - xi;
        re[a] += xr; im[a] += xi;
        const t = cr * wr - ci * wi; ci = cr * wi + ci * wr; cr = t;
      }
    }
  }
}

export const TABLE_SIZE = 2048, TABLE_LEVELS = 11;

/** A wavetable: frames of one cycle, each in band-limited copies (level L keeps harmonics up to 1024 >> L). */
export interface Wavetable { frames: number; data: Float32Array }   // data: [level][frame][size + 1]

export function levelFor (cyclesPerSample: number): number {
  if (cyclesPerSample <= 0) return 0;
  const l = Math.floor (10 - Math.log2 (0.5 / cyclesPerSample)) + 1;
  return Math.max (0, Math.min (TABLE_LEVELS - 1, l));
}

function fromHarmonics (bins: Complex[][]): Wavetable {
  const frames = Math.min (bins.length, 64), size = TABLE_SIZE, half = size / 2;
  const data = new Float32Array (TABLE_LEVELS * frames * (size + 1));
  const re = new Float64Array (size), im = new Float64Array (size);
  for (let f = 0; f < frames; ++f) {
    const src = bins[Math.round (f * (bins.length - 1) / Math.max (1, frames - 1))];
    let scale = 0;
    for (let level = 0; level < TABLE_LEVELS; ++level) {
      const maxHarmonic = Math.min (half - 1, 1024 >> level);
      re.fill (0); im.fill (0);
      for (let k = 1; k <= maxHarmonic && k < src.length; ++k) {
        re[k] = src[k][0]; im[k] = src[k][1];
        re[size - k] = src[k][0]; im[size - k] = -src[k][1];
      }
      fft (re, im, 1);
      const off = (level * frames + f) * (size + 1);
      if (level === 0) {
        let peak = 0;
        for (let i = 0; i < size; ++i) peak = Math.max (peak, Math.abs (re[i]));
        scale = peak > 1e-9 ? 1 / peak : 0;
      }
      for (let i = 0; i < size; ++i) data[off + i] = re[i] * scale;
      data[off + size] = data[off];
    }
  }
  return { frames, data };
}

function harmonicsOf (cycle: Float64Array | Float32Array): Complex[] {
  const length = cycle.length;
  let order = 4;
  while ((1 << order) < length && order < 16) ++order;
  const n = 1 << order;
  const re = new Float64Array (n), im = new Float64Array (n);
  for (let i = 0; i < n; ++i) {
    const x = i * length / n, a = Math.floor (x), frac = x - a;
    const va = cycle[a % length], vb = cycle[(a + 1) % length];
    re[i] = va + (vb - va) * frac;
  }
  fft (re, im, -1);
  const bins: Complex[] = Array.from ({ length: TABLE_SIZE / 2 + 1 }, () => [0, 0]);
  for (let k = 1; k < bins.length && k < n / 2; ++k) bins[k] = [re[k], im[k]];
  return bins;
}

const sineHarmonics = (amplitude: (k: number) => number): Complex[] =>
  Array.from ({ length: TABLE_SIZE / 2 + 1 }, (_, k) => (k >= 1 && k < TABLE_SIZE / 2 ? [0, -amplitude (k)] : [0, 0]) as Complex);

function cycleHarmonics (wave: (p: number) => number): Complex[] {
  const cycle = new Float64Array (TABLE_SIZE * 16);
  for (let i = 0; i < cycle.length; ++i) cycle[i] = wave (i / cycle.length);
  return harmonicsOf (cycle);
}

const builtInFrames = 32;

/** Imp's own tables, the same recipes as the app's. */
export function makeWavetable (id: string): Wavetable | null {
  const n = builtInFrames, frac = (f: number) => f / (n - 1), pi = Math.PI;
  const frames: Complex[][] = [];
  if (id === 'basico') {
    const shape = (s: number, k: number) => {
      switch (s) {
        case 0: return k === 1 ? 1 : 0;
        case 1: return k % 2 === 1 ? ((((k - 1) / 2) % 2 === 0) ? 1 : -1) * 8 / (pi * pi * k * k) : 0;
        case 2: return 2 / (pi * k) * (k % 2 === 1 ? 1 : -1);
        default: return k % 2 === 1 ? 4 / (pi * k) : 0;
      }
    };
    for (let f = 0; f < n; ++f) {
      const x = frac (f) * 3, s = Math.min (2, Math.floor (x)), t = x - s;
      frames.push (sineHarmonics (k => shape (s, k) * (1 - t) + shape (s + 1, k) * t));
    }
  } else if (id === 'pulso') {
    for (let f = 0; f < n; ++f) {
      const duty = 0.5 - 0.47 * frac (f);
      frames.push (Array.from ({ length: TABLE_SIZE / 2 + 1 }, (_, k) => {
        if (k < 1 || k >= TABLE_SIZE / 2) return [0, 0] as Complex;
        // (1 - e^{-i 2 pi k d}) / (i pi k)
        const ar = 1 - Math.cos (-2 * pi * k * duty), ai = -Math.sin (-2 * pi * k * duty);
        return [ai / (pi * k), -ar / (pi * k)] as Complex;
      }));
    }
  } else if (id === 'orgao') {
    const partials = [1, 2, 3, 4, 6, 8, 10, 12, 16];
    for (let f = 0; f < n; ++f) {
      const amount = frac (f) * 9;
      frames.push (sineHarmonics (k => {
        const j = partials.indexOf (k);
        return j >= 0 ? Math.max (0, Math.min (1, amount - j + 1)) / Math.sqrt (j + 1) : 0;
      }));
    }
  } else if (id === 'vogais') {
    const vowels = [[730, 1090, 2440], [530, 1840, 2480], [270, 2290, 3010], [570, 840, 2410], [300, 870, 2240]];
    const gains = [1, 0.5, 0.25], widths = [80, 90, 120];
    for (let f = 0; f < n; ++f) {
      const x = frac (f) * 4, v = Math.min (3, Math.floor (x)), t = x - v;
      frames.push (sineHarmonics (k => {
        const hz = 110 * k;
        let env = 0.02;
        for (let j = 0; j < 3; ++j) {
          const centre = vowels[v][j] * (1 - t) + vowels[v + 1][j] * t;
          const d = (hz - centre) / widths[j];
          env += gains[j] / (1 + d * d);
        }
        return env / k;
      }));
    }
  } else if (id === 'sync') {
    for (let f = 0; f < n; ++f) {
      const ratio = 1 + 5 * frac (f);
      frames.push (cycleHarmonics (p => { const x = p * ratio; return 2 * (x - Math.floor (x)) - 1; }));
    }
  } else if (id === 'fm') {
    for (let f = 0; f < n; ++f) {
      const index = 6 * frac (f);
      frames.push (cycleHarmonics (p => Math.sin (2 * pi * p + index * Math.sin (2 * pi * 2 * p))));
    }
  } else if (id === 'digital') {
    for (let f = 0; f < n; ++f) {
      const steps = Math.pow (2, 7 - 6 * frac (f));
      frames.push (cycleHarmonics (p => Math.floor ((2 * p - 1) * steps + 0.5) / steps));
    }
  } else if (id === 'ressonancia') {
    for (let f = 0; f < n; ++f) {
      const centre = 2 + 38 * frac (f);
      frames.push (sineHarmonics (k => { const d = (k - centre) / 2.5; return (k === 1 ? 0.6 : 0) + Math.exp (-d * d); }));
    }
  } else {
    return null;
  }
  return fromHarmonics (frames);
}

function readTable (t: Wavetable, level: number, position: number, phase: number): number {
  const size = TABLE_SIZE, frames = t.frames, d = t.data;
  const f0 = Math.max (0, Math.min (frames - 1, Math.floor (position)));
  const f1 = Math.min (f0 + 1, frames - 1);
  const tt = Math.max (0, Math.min (1, position - f0));
  const x = phase * size, i = Math.floor (x), frac = x - i;
  const a = (level * frames + f0) * (size + 1);
  const va = d[a + i] + (d[a + i + 1] - d[a + i]) * frac;
  if (tt <= 0 || f1 === f0) return va;
  const b = (level * frames + f1) * (size + 1);
  const vb = d[b + i] + (d[b + i + 1] - d[b + i]) * frac;
  return va + (vb - va) * tt;
}

// ---------------------------------------------------------------- envelope (JUCE ADSR)

class Adsr {
  private state = 0;   // 0 idle, 1 attack, 2 decay, 3 sustain, 4 release
  private env = 0;
  private a = 0; private d = 0; private s = 1; private r = 0;
  private releaseRate = 0;
  constructor (private sr: number) {}
  set (attack: number, decay: number, sustain: number, release: number) {
    this.a = attack > 0 ? 1 / (attack * this.sr) : -1;
    this.d = decay > 0 ? (1 - sustain) / (decay * this.sr) : -1;
    this.s = sustain;
    this.r = release;
  }
  reset() { this.state = 0; this.env = 0; }
  noteOn() {
    if (this.a > 0) this.state = 1;
    else if (this.d > 0) { this.env = 1; this.state = 2; }
    else { this.env = this.s; this.state = 3; }
  }
  noteOff() {
    if (this.state === 0) return;
    if (this.r > 0) { this.releaseRate = this.env / (this.r * this.sr); this.state = 4; }
    else this.reset();
  }
  get active() { return this.state !== 0; }
  next(): number {
    switch (this.state) {
      case 1:
        this.env += this.a;
        if (this.env >= 1) { this.env = 1; this.state = this.d > 0 ? 2 : 3; if (this.d <= 0) this.env = this.s; }
        break;
      case 2:
        this.env -= this.d;
        if (this.env <= this.s) { this.env = this.s; this.state = 3; }
        break;
      case 3: this.env = this.s; break;
      case 4:
        this.env -= this.releaseRate;
        if (this.env <= 0) this.reset();
        break;
    }
    return this.env;
  }
}

// ---------------------------------------------------------------- the synth

export type SynthEvent =
  | { t: number; type: 'on'; id: number; note: number; vel: number; bend?: number; pres?: number; timb?: number }
  | { t: number; type: 'off'; id: number }
  | { t: number; type: 'expr'; id: number; kind: 'bend' | 'pres' | 'timb'; v: number }
  | { t: number; type: 'allOff' };

interface Voice {
  id: number; note: number; vel: number; held: boolean; startedAt: number;
  semis: number; target: number; glideStep: number;
  bend: number; pres: number; timb: number;
  amp: Adsr;
  // wavetable
  phaseA: Float64Array; phaseB: Float64Array; ic1: Float32Array; ic2: Float32Array; fenv: Adsr; filterReleased: boolean;
  // granular
  grains: Grain[]; untilNext: number; scan: number; seed: number;
}

interface Grain { active: boolean; pos: number; inc: number; age: number; length: number; gainL: number; gainR: number }

export interface GranularSound { data: Float32Array; sampleRate: number; root: number }

const MAX_VOICES = 16, MAX_UNISON = 7, MAX_GRAINS = 40;

const hann = (() => { const t = new Float32Array (1025); for (let i = 0; i < t.length; ++i) t[i] = 0.5 - 0.5 * Math.cos (2 * Math.PI * i / 1024); return t; })();

export class SynthCore {
  p: Record<string, number> = {};
  voiceMode = 0;
  filterType = 0;
  tables: [Wavetable | null, Wavetable | null] = [null, null];
  sound: GranularSound | null = null;
  private voices: Voice[] = [];
  private heldNotes: number[] = [];
  private counter = 0;
  private lfoPhase = 0;
  private random = 12345;
  private events: SynthEvent[] = [];

  constructor (readonly sampleRate: number, readonly type: 'wavetable' | 'granular') {
    for (let i = 0; i < MAX_VOICES; ++i)
      this.voices.push ({
        id: -1, note: 60, vel: 0, held: false, startedAt: 0, semis: 60, target: 60, glideStep: 0, bend: 0, pres: 0, timb: 0.5,
        amp: new Adsr (sampleRate), phaseA: new Float64Array (MAX_UNISON), phaseB: new Float64Array (MAX_UNISON),
        ic1: new Float32Array (2), ic2: new Float32Array (2), fenv: new Adsr (sampleRate), filterReleased: false,
        grains: Array.from ({ length: MAX_GRAINS }, () => ({ active: false, pos: 0, inc: 1, age: 0, length: 1, gainL: 1, gainR: 1 })),
        untilNext: 0, scan: 0, seed: 1,
      });
  }

  private rand() { this.random = (Math.imul (this.random, 1664525) + 1013904223) | 0; return (this.random >>> 0) / 4294967296; }

  /** Events with times in seconds (the audio context's clock). */
  add (events: SynthEvent[]) {
    this.events.push (...events);
    this.events.sort ((a, b) => a.t - b.t);
  }

  get activeVoices() { return this.voices.filter (v => v.amp.active).length; }

  /** Renders [time, time + n / sampleRate) into left/right (added). */
  process (left: Float32Array, right: Float32Array, time: number) {
    const n = left.length;
    let pos = 0;
    while (this.events.length && this.events[0].t < time + n / this.sampleRate) {
      const e = this.events.shift()!;
      const at = Math.max (0, Math.min (n, Math.round ((e.t - time) * this.sampleRate)));
      if (at > pos) { this.render (left, right, pos, at); pos = at; }
      this.handle (e);
    }
    if (pos < n) this.render (left, right, pos, n);
  }

  private handle (e: SynthEvent) {
    if (e.type === 'on') this.startNote (e.id, e.note, e.vel / 127, e.bend ?? 0, e.pres ?? 0, e.timb ?? 0.5);
    else if (e.type === 'off') this.stopNote (e.id);
    else if (e.type === 'expr') {
      for (const v of this.voices)
        if (v.id === e.id) { if (e.kind === 'bend') v.bend = e.v; else if (e.kind === 'pres') v.pres = e.v; else v.timb = e.v; }
    } else {
      for (const v of this.voices) { v.held = false; v.amp.noteOff(); }
      this.heldNotes = [];
    }
  }

  private envelope (prefix = '') {
    const ms = (id: string) => Math.max (0.001, (this.p[prefix ? prefix + id[0].toUpperCase() + id.slice (1) : id] ?? 0) / 1000);
    const sustain = this.p[prefix ? prefix + 'Sustain' : 'sustain'] ?? 1;
    const release = Math.max (0.005, (this.p[prefix ? prefix + 'Release' : 'release'] ?? 0) / 1000);
    return [ms ('attack'), ms ('decay'), sustain, release] as const;
  }

  private glideTo (v: Voice, note: number) {
    v.target = note;
    const samples = (this.p.glide ?? 0) * 0.001 * this.sampleRate;
    if (samples < 1) v.semis = v.target;
    v.glideStep = Math.abs (v.target - v.semis) / Math.max (1, samples);
  }

  private startNote (id: number, note: number, vel: number, bend: number, pres: number, timb: number) {
    if (this.voiceMode === 1) {
      this.heldNotes = this.heldNotes.filter (x => x !== note);
      this.heldNotes.push (note);
      const v = this.voices[0];
      const legato = v.amp.active && v.held;
      v.id = id; v.note = note; v.held = true; v.bend = bend; v.pres = pres; v.timb = timb;
      if (!v.amp.active) v.semis = note;
      this.glideTo (v, note);
      if (legato) return;
      v.vel = vel;
      v.amp.set (...this.envelope());
      v.amp.reset(); v.amp.noteOn();
      this.voiceStarted (v);
      return;
    }
    let chosen = this.voices.findIndex (v => !v.amp.active);
    if (chosen < 0) chosen = this.voices.findIndex (v => v.note === note && !v.held);
    if (chosen < 0) {
      chosen = 0;
      for (let i = 1; i < MAX_VOICES; ++i) if (this.voices[i].startedAt < this.voices[chosen].startedAt) chosen = i;
    }
    const v = this.voices[chosen];
    Object.assign (v, { id, note, held: true, vel, semis: note, target: note, glideStep: 0, startedAt: ++this.counter, bend, pres, timb });
    v.amp.set (...this.envelope());
    v.amp.reset(); v.amp.noteOn();
    this.voiceStarted (v);
  }

  private stopNote (id: number) {
    if (this.voiceMode === 1) {
      const v = this.voices[0];
      if (v.id !== id && !this.heldNotes.length) return;
      // the note that ends is the one this id started
      const note = v.id === id ? v.note : -1;
      if (note < 0) return;
      this.heldNotes = this.heldNotes.filter (x => x !== note);
      if (!v.held) return;
      if (this.heldNotes.length) { v.note = this.heldNotes[this.heldNotes.length - 1]; this.glideTo (v, v.note); return; }
      v.held = false;
      v.amp.noteOff();
      return;
    }
    for (const v of this.voices)
      if (v.id === id && v.held) { v.held = false; v.amp.noteOff(); }
  }

  private voiceStarted (v: Voice) {
    if (this.type === 'wavetable') {
      const unison = Math.max (1, Math.min (MAX_UNISON, Math.round (this.p.unison ?? 1)));
      for (let u = 0; u < MAX_UNISON; ++u) {
        v.phaseA[u] = unison > 1 ? this.rand() : 0;
        v.phaseB[u] = unison > 1 ? this.rand() : 0;
      }
      v.ic1.fill (0); v.ic2.fill (0);
      v.fenv.set (...this.envelope ('f'));
      v.fenv.reset(); v.fenv.noteOn();
      v.filterReleased = false;
    } else {
      for (const g of v.grains) g.active = false;
      v.untilNext = 0;
      v.scan = 0;
      v.seed = (v.startedAt * 7919 + v.note) | 0 || 1;
    }
  }

  private nextPitch (v: Voice) {
    if (v.semis !== v.target) {
      if (Math.abs (v.target - v.semis) <= v.glideStep) v.semis = v.target;
      else v.semis += v.target > v.semis ? v.glideStep : -v.glideStep;
    }
    return v.semis + v.bend;
  }

  private render (left: Float32Array, right: Float32Array, from: number, to: number) {
    if (to <= from) return;
    if (this.type === 'wavetable') {
      const b = this.wavetableBlock();
      for (const v of this.voices) if (v.amp.active) this.renderWavetable (v, b, left, right, from, to);
      this.lfoPhase += b.lfoInc * (to - from);
      this.lfoPhase -= Math.floor (this.lfoPhase);
    } else {
      const b = this.granularBlock();
      for (const v of this.voices) if (v.amp.active) this.renderGranular (v, b, left, right, from, to);
    }
  }

  // ------------------------------------------------------------ wavetable

  private wavetableBlock() {
    const p = this.p;
    const unison = Math.max (1, Math.min (MAX_UNISON, Math.round (p.unison ?? 1)));
    const detune = p.detune ?? 0.25, width = p.width ?? 0.6;
    const detuneRatio: number[] = [], panL: number[] = [], panR: number[] = [];
    for (let u = 0; u < unison; ++u) {
      const spread = unison > 1 ? 2 * u / (unison - 1) - 1 : 0;
      detuneRatio.push (Math.pow (2, spread * detune * 0.5 / 12));
      const angle = (spread * width + 1) * Math.PI * 0.25;
      panL.push (Math.cos (angle) * Math.SQRT2);
      panR.push (Math.sin (angle) * Math.SQRT2);
    }
    return {
      posA: p.posA ?? 0, posB: p.posB ?? 0, levelA: p.levelA ?? 0.8, levelB: p.levelB ?? 0,
      ratioB: Math.pow (2, Math.round (p.semiB ?? 0) / 12), unison, detuneRatio, panL, panR,
      cutoff: p.cutoff ?? 20000, resonance: p.resonance ?? 0.1, envAmount: p.envAmount ?? 0,
      gain: Math.pow (10, (p.gain ?? 0) / 20) * 0.5 / Math.sqrt (unison),
      lfoAmount: p.lfoAmount ?? 0, lfoInc: (p.lfoRate ?? 0.5) / this.sampleRate, filter: this.filterType,
    };
  }

  private renderWavetable (v: Voice, b: ReturnType<SynthCore['wavetableBlock']>, left: Float32Array, right: Float32Array, from: number, to: number) {
    const ta = this.tables[0], tb = this.tables[1] ?? this.tables[0];
    if (!ta || !tb) { v.amp.reset(); return; }
    if (!v.held && !v.filterReleased) { v.fenv.noteOff(); v.filterReleased = true; }
    const sr = this.sampleRate;
    const framesA = ta.frames - 1, framesB = tb.frames - 1;
    const useB = b.levelB > 0.0001;
    const k = 2 - 1.98 * b.resonance;
    let a1 = 0, a2 = 0, a3 = 0;
    const press = v.pres, slide = v.timb - 0.5;
    const filterOn = b.filter !== 0 || b.cutoff < 19900 || b.envAmount !== 0;
    const clamp01 = (x: number) => (x < 0 ? 0 : x > 1 ? 1 : x);

    for (let i = from; i < to; ++i) {
      const pitch = this.nextPitch (v);
      const env = v.amp.next() * v.vel * b.gain * (1 + 0.35 * press);
      const fenv = v.fenv.next();
      const lfo = b.lfoAmount > 0 ? b.lfoAmount * 0.5 * Math.sin (2 * Math.PI * (this.lfoPhase + b.lfoInc * (i - from))) : 0;
      const posA = clamp01 (b.posA + lfo + slide) * framesA;
      const posB = clamp01 (b.posB + lfo + slide) * framesB;
      const inc = 440 * Math.pow (2, (pitch - 69) / 12) / sr;
      const levelA = levelFor (inc * 1.03), levelB = levelFor (inc * b.ratioB * 1.03);

      let outL = 0, outR = 0;
      for (let u = 0; u < b.unison; ++u) {
        const incA = inc * b.detuneRatio[u];
        let x = readTable (ta, levelA, posA, v.phaseA[u]) * b.levelA;
        v.phaseA[u] += incA; v.phaseA[u] -= Math.floor (v.phaseA[u]);
        if (useB) {
          x += readTable (tb, levelB, posB, v.phaseB[u]) * b.levelB;
          v.phaseB[u] += incA * b.ratioB; v.phaseB[u] -= Math.floor (v.phaseB[u]);
        }
        outL += x * b.panL[u];
        outR += x * b.panR[u];
      }

      if (filterOn) {
        if (((i - from) & 15) === 0) {
          const hz = Math.max (20, Math.min (sr * 0.45, b.cutoff * Math.pow (2, b.envAmount * 6 * fenv + 2.5 * press)));
          const g = Math.tan (Math.PI * hz / sr);
          a1 = 1 / (1 + g * (g + k)); a2 = g * a1; a3 = g * a2;
        }
        for (let c = 0; c < 2; ++c) {
          const input = c === 0 ? outL : outR;
          const v3 = input - v.ic2[c];
          const v1 = a1 * v.ic1[c] + a2 * v3;
          const v2 = v.ic2[c] + a2 * v.ic1[c] + a3 * v3;
          v.ic1[c] = 2 * v1 - v.ic1[c];
          v.ic2[c] = 2 * v2 - v.ic2[c];
          const y = b.filter === 0 ? v2 : b.filter === 1 ? v1 * k : input - k * v1 - v2;
          if (c === 0) outL = y; else outR = y;
        }
      }

      left[i] += outL * env;
      right[i] += outR * env;
      if (!v.amp.active) { v.fenv.reset(); break; }
    }
  }

  // ------------------------------------------------------------ granular

  private granularBlock() {
    const p = this.p, sr = this.sampleRate;
    const sizeSeconds = (p.size ?? 120) / 1000, density = p.density ?? 30;
    const overlap = Math.max (1, density * sizeSeconds * 0.5);
    const seconds = this.sound ? this.sound.data.length / this.sound.sampleRate : 1;
    return {
      position: p.position ?? 0.3, spray: p.spray ?? 0.05, pitchRand: p.pitchRand ?? 0, spread: p.spread ?? 0.5, reverse: p.reverse ?? 0,
      grainLength: Math.max (16, sizeSeconds * sr), interval: sr / Math.max (0.5, density),
      gain: Math.pow (10, (p.gain ?? 0) / 20) / Math.sqrt (overlap),
      scanPerSample: (p.scan ?? 0) / (sr * Math.max (0.05, seconds)),
    };
  }

  private renderGranular (v: Voice, b: ReturnType<SynthCore['granularBlock']>, left: Float32Array, right: Float32Array, from: number, to: number) {
    const snd = this.sound;
    if (!snd || snd.data.length < 4) { v.amp.reset(); return; }
    const src = snd.data, len = src.length;
    const rateRatio = snd.sampleRate / this.sampleRate;
    const press = v.pres, slide = 0.6 * (v.timb - 0.5), densityBoost = 1 + press;
    const rnd = () => { v.seed = (Math.imul (v.seed, 1664525) + 1013904223) | 0; return (v.seed >>> 0) / 4294967296; };

    for (let i = from; i < to; ++i) {
      const pitch = this.nextPitch (v);
      const env = v.amp.next() * v.vel * b.gain * (1 + 0.35 * press);
      v.untilNext -= densityBoost;
      if (v.untilNext <= 0) {
        const g = v.grains.find (x => !x.active);
        if (g) {
          let ratio = Math.pow (2, (pitch - snd.root) / 12) * rateRatio;
          if (b.pitchRand > 0) ratio *= Math.pow (2, (rnd() * 2 - 1) * b.pitchRand / 1200);
          const backwards = b.reverse > 0 && rnd() < b.reverse;
          g.length = Math.floor (b.grainLength);
          g.age = 0;
          g.inc = backwards ? -ratio : ratio;
          const span = Math.min (len - 2, g.length * ratio);
          let where = b.position + slide + v.scan + b.spray * 0.5 * (rnd() * 2 - 1);
          where -= Math.floor (where);
          let start = where * (len - 1);
          start = backwards ? Math.max (span, Math.min (len - 2, start + span)) : Math.max (0, Math.min (Math.max (0, len - 2 - span), start));
          g.pos = start;
          const angle = (b.spread * (rnd() * 2 - 1) + 1) * Math.PI * 0.25;
          g.gainL = Math.cos (angle) * Math.SQRT2;
          g.gainR = Math.sin (angle) * Math.SQRT2;
          g.active = true;
        }
        v.untilNext += b.interval * (0.85 + 0.3 * rnd());
      }

      let l = 0, r = 0;
      for (const g of v.grains) {
        if (!g.active) continue;
        const w = hann[Math.min (1024, Math.floor (g.age * 1024 / g.length))];
        const idx = Math.floor (g.pos);
        if (idx >= 0 && idx + 1 < len) {
          const x = (src[idx] + (src[idx + 1] - src[idx]) * (g.pos - idx)) * w;
          l += x * g.gainL;
          r += x * g.gainR;
        }
        g.pos += g.inc;
        if (++g.age >= g.length) g.active = false;
      }
      left[i] += l * env;
      right[i] += r * env;
      v.scan += b.scanPerSample;
      v.scan -= Math.floor (v.scan);
      if (!v.amp.active) break;
    }
  }
}

/** The zone of an instrument nearest middle C, as the granular synth takes it. */
export function granularSoundOf (zones: { root: number; data: Float32Array }[], sampleRate: number): GranularSound | null {
  let best: { root: number; data: Float32Array } | null = null;
  for (const z of zones) if (!best || Math.abs (z.root - 60) < Math.abs (best.root - 60)) best = z;
  return best ? { data: best.data, sampleRate, root: best.root } : null;
}
