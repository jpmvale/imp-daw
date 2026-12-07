// Sound in the browser: a small subtractive synth with the same preset names as the desktop
// 4OSC presets. (The drum kits and the library instruments are samples made in dsp.ts.)
import type { ExprPoint, NoteExpr } from './project';

export type Wave = OscillatorType | 'noise';
export interface OscSpec { type: Wave; octave: number; cents: number; gain: number }
export interface Preset {
  oscs: OscSpec[];
  // env: Hz added to the cutoff. Without `rise` the filter starts open and closes over the decay;
  // with it, the filter opens over `rise` seconds (risers)
  filter: { type: BiquadFilterType; freq: number; q: number; env: number; rise?: number };
  amp: { a: number; d: number; s: number; r: number };
  gain: number;
}

const o = (type: Wave, octave = 0, cents = 0, gain = 1): OscSpec => ({ type, octave, cents, gain });

export const presets: Record<string, Preset> = {
  'Básico':         { oscs: [o ('sawtooth')], filter: { type: 'lowpass', freq: 4000, q: 0.7, env: 0 }, amp: { a: 0.005, d: 0.2, s: 0.8, r: 0.2 }, gain: 0.308 },
  'Pad suave':      { oscs: [o ('sawtooth', 0, -7), o ('sawtooth', 0, 7), o ('triangle', -1, 0, 0.6)], filter: { type: 'lowpass', freq: 1400, q: 0.8, env: 600 }, amp: { a: 0.35, d: 0.6, s: 0.8, r: 0.9 }, gain: 0.278 },
  'Baixo':          { oscs: [o ('square'), o ('sawtooth', -1, 5, 0.63)], filter: { type: 'lowpass', freq: 500, q: 2, env: 900 }, amp: { a: 0.003, d: 0.25, s: 0.6, r: 0.08 }, gain: 0.238 },
  'Lead':           { oscs: [o ('sawtooth', 0, -5), o ('square', 0, 5, 0.6)], filter: { type: 'lowpass', freq: 2500, q: 3, env: 1500 }, amp: { a: 0.01, d: 0.15, s: 0.85, r: 0.15 }, gain: 0.217 },
  'Pluck':          { oscs: [o ('sawtooth'), o ('triangle', 1, 0, 0.4)], filter: { type: 'lowpass', freq: 600, q: 4, env: 4000 }, amp: { a: 0.002, d: 0.3, s: 0.0, r: 0.2 }, gain: 0.527 },
  'Órgão':          { oscs: [o ('sine'), o ('sine', 1, 0, 0.6), o ('sine', 1, 700, 0.35), o ('sine', 2, 0, 0.5)], filter: { type: 'lowpass', freq: 8000, q: 0.5, env: 0 }, amp: { a: 0.01, d: 0.05, s: 1, r: 0.08 }, gain: 0.263 },
  'Supersaw':       { oscs: [o ('sawtooth', 0, -18), o ('sawtooth', 0, -8), o ('sawtooth'), o ('sawtooth', 0, 8), o ('sawtooth', 0, 18)], filter: { type: 'lowpass', freq: 3500, q: 1, env: 1000 }, amp: { a: 0.01, d: 0.3, s: 0.8, r: 0.35 }, gain: 0.074 },
  'Piano elétrico': { oscs: [o ('sine'), o ('sine', 1, 0, 0.3), o ('triangle', 2, 0, 0.15)], filter: { type: 'lowpass', freq: 3000, q: 0.7, env: 1500 }, amp: { a: 0.003, d: 1.2, s: 0.25, r: 0.35 }, gain: 0.469 },
  'Sino':           { oscs: [o ('sine'), o ('sine', 1, 700, 0.5), o ('sine', 2, 400, 0.3)], filter: { type: 'lowpass', freq: 9000, q: 0.5, env: 0 }, amp: { a: 0.002, d: 2.0, s: 0.0, r: 1.2 }, gain: 0.471 },
  'Cordas':         { oscs: [o ('sawtooth', 0, -10), o ('sawtooth', 0, 10), o ('sawtooth', 1, 0, 0.5)], filter: { type: 'lowpass', freq: 2200, q: 0.6, env: 300 }, amp: { a: 0.45, d: 0.5, s: 0.85, r: 0.7 }, gain: 0.155 },
  'Sub grave':      { oscs: [o ('sine'), o ('triangle', 0, 0, 0.2)], filter: { type: 'lowpass', freq: 400, q: 0.7, env: 0 }, amp: { a: 0.005, d: 0.3, s: 0.9, r: 0.12 }, gain: 0.345 },
  'Acid':           { oscs: [o ('sawtooth')], filter: { type: 'lowpass', freq: 350, q: 12, env: 2800 }, amp: { a: 0.003, d: 0.2, s: 0.5, r: 0.06 }, gain: 0.136 },
  'Metais':         { oscs: [o ('sawtooth', 0, -4), o ('sawtooth', 0, 4)], filter: { type: 'lowpass', freq: 900, q: 1.5, env: 2200 }, amp: { a: 0.05, d: 0.3, s: 0.8, r: 0.2 }, gain: 0.603 },
  'Pad escuro':     { oscs: [o ('sawtooth', 0, -9), o ('sawtooth', 0, 9), o ('sine', -1, 0, 0.7)], filter: { type: 'lowpass', freq: 600, q: 1.2, env: 250 }, amp: { a: 0.6, d: 0.8, s: 0.85, r: 1.2 }, gain: 0.148 },
  'Baixo reese':    { oscs: [o ('sawtooth', 0, -15), o ('sawtooth', 0, 15), o ('sine', -1, 0, 0.6)], filter: { type: 'lowpass', freq: 660, q: 2.5, env: 0 }, amp: { a: 0.005, d: 0.2, s: 1, r: 0.1 }, gain: 0.105 },
  'Pluck house':    { oscs: [o ('sawtooth', 0, -8), o ('sawtooth'), o ('sawtooth', 0, 8), o ('square', 1, 0, 0.3)], filter: { type: 'lowpass', freq: 300, q: 2, env: 5000 }, amp: { a: 0.002, d: 0.25, s: 0.0, r: 0.15 }, gain: 0.113 },
  'Chiptune':       { oscs: [o ('square')], filter: { type: 'lowpass', freq: 12000, q: 0.5, env: 0 }, amp: { a: 0.001, d: 0.05, s: 1, r: 0.02 }, gain: 0.105 },
  'Arpejo cristal': { oscs: [o ('triangle'), o ('sine', 2, 0, 0.35)], filter: { type: 'lowpass', freq: 9000, q: 0.5, env: 0 }, amp: { a: 0.001, d: 0.5, s: 0.0, r: 0.4 }, gain: 0.319 },
  'Pad etéreo':     { oscs: [o ('sawtooth', 0, -12), o ('sawtooth', 0, -5), o ('sawtooth', 0, 5), o ('sawtooth', 0, 12), o ('triangle', 1, 0, 0.4)], filter: { type: 'lowpass', freq: 1100, q: 0.7, env: 0 }, amp: { a: 1.2, d: 0.5, s: 0.95, r: 2.5 }, gain: 0.0576 },
  'Lead gritante':  { oscs: [o ('square'), o ('sawtooth', 0, 700, 0.5)], filter: { type: 'lowpass', freq: 2600, q: 5, env: 800 }, amp: { a: 0.005, d: 0.1, s: 0.9, r: 0.12 }, gain: 0.142 },
  'Teclado lo-fi':  { oscs: [o ('triangle', 0, -6), o ('sine', 1, 6, 0.3)], filter: { type: 'lowpass', freq: 830, q: 0.7, env: 400 }, amp: { a: 0.003, d: 0.8, s: 0.3, r: 0.3 }, gain: 0.475 },
  'Baixo funk':     { oscs: [o ('sawtooth')], filter: { type: 'lowpass', freq: 260, q: 5, env: 1800 }, amp: { a: 0.003, d: 0.3, s: 0.5, r: 0.05 }, gain: 0.337 },
  'Flauta sintética': { oscs: [o ('sine'), o ('triangle', 1, 0, 0.2), o ('noise', 0, 0, 0.03)], filter: { type: 'lowpass', freq: 5000, q: 0.5, env: 0 }, amp: { a: 0.06, d: 0.1, s: 1, r: 0.15 }, gain: 0.386 },
  'Riser de ruído': { oscs: [o ('noise'), o ('sawtooth', -1, 0, 0.3)], filter: { type: 'bandpass', freq: 470, q: 3, env: 7000, rise: 3 }, amp: { a: 1, d: 0.1, s: 1, r: 0.5 }, gain: 0.146 },
  'Pad de vidro':   { oscs: [o ('sine', 0, -6), o ('sine'), o ('sine', 0, 6), o ('square', 1, 700, 0.12)], filter: { type: 'lowpass', freq: 9000, q: 0.5, env: 0 }, amp: { a: 0.5, d: 0.4, s: 0.9, r: 1.5 }, gain: 0.135 },
  'Synth anos 80':  { oscs: [o ('sawtooth', 0, -5), o ('sawtooth', 0, 5), o ('square', -1, 0, 0.5)], filter: { type: 'lowpass', freq: 1660, q: 1, env: 1500 }, amp: { a: 0.005, d: 0.5, s: 0.85, r: 0.3 }, gain: 0.264 },
};

export const presetNames = Object.keys (presets);

export const midiToHz = (n: number) => 440 * Math.pow (2, (n - 69) / 12);

/** A note's MPE expression as moments in seconds: [time, value] steps, the first at the note's start. */
export interface ExprTimeline { bend: [number, number][]; pres: [number, number][]; timb: [number, number][] }

export function exprTimeline (expr: NoteExpr | undefined, when: number, secondsPerBeat: number, lengthBeats: number): ExprTimeline | null {
  if (!expr) return null;
  const line = (initial: number, points: ExprPoint[] | undefined): [number, number][] => {
    const out: [number, number][] = [[when, initial]];
    for (const p of points ?? [])
      if (p.b <= lengthBeats + 1e-9) {
        if (p.b <= 1e-9) out[0][1] = p.v;
        else out.push ([when + p.b * secondsPerBeat, p.v]);
      }
    return out;
  };
  return { bend: line (expr.bend ?? 0, expr.pitch), pres: line (expr.pres ?? 0, expr.pressure), timb: line (expr.timb ?? 0.5, expr.timbre) };
}

/** Steps an AudioParam through [time, value] points (MIDI-like: each value holds until the next). */
export function stepParam (param: AudioParam, points: [number, number][], map: (v: number) => number) {
  for (const [t, v] of points) param.setValueAtTime (map (v), t);
}

export type ExprKey = 'bend' | 'pres' | 'timb';
/** Ends a note that was started without a length (a key held down); express changes its MPE
    expression while it sounds (a live MPE keyboard), when the note was started with one. */
export type Release = ((at: number) => void) & { express?: (kind: ExprKey, v: number, at: number) => void };

/** One synth note, scheduled on any context (live or offline). duration Infinity: held until release(). */
export function playSynthNote (ctx: BaseAudioContext, out: AudioNode, presetName: string,
                               pitch: number, velocity: number, when: number, duration: number, expr?: ExprTimeline | null): Release {
  const p = presets[presetName] ?? presets['Pad suave'];
  const level = p.gain * Math.pow (velocity / 127, 1.5);
  const amp = ctx.createGain();
  const { a, d, s, r } = p.amp;
  amp.gain.setValueAtTime (0, when);
  amp.gain.linearRampToValueAtTime (level, when + a);
  amp.gain.setTargetAtTime (level * s, when + a, Math.max (0.001, d / 3));

  const filter = ctx.createBiquadFilter();
  filter.type = p.filter.type;
  filter.Q.value = p.filter.q;
  if (p.filter.rise) {
    filter.frequency.setValueAtTime (p.filter.freq, when);
    filter.frequency.linearRampToValueAtTime (p.filter.freq + p.filter.env, when + p.filter.rise);
  } else {
    filter.frequency.setValueAtTime (p.filter.freq + p.filter.env, when);
    filter.frequency.setTargetAtTime (p.filter.freq, when + a, Math.max (0.01, d / 2));
  }
  let last: AudioNode = amp;
  let press: GainNode | null = null;
  const cents = (pres: number, timb: number) => 1200 * (2.5 * pres + 2 * (timb - 0.5));
  if (expr) {
    // MPE, as the app's synths do it: pressure swells the level and opens the filter, timbre (slide) moves it
    press = ctx.createGain();
    stepParam (press.gain, expr.pres, v => 1 + 0.35 * v);
    amp.connect (press);
    last = press;
    const moments = [...new Set ([...expr.pres, ...expr.timb].map (x => x[0]))].sort ((x, y) => x - y);
    const at = (line: [number, number][], t: number) => { let v = line[0][1]; for (const [pt, pv] of line) if (pt <= t + 1e-9) v = pv; return v; };
    for (const t of moments) filter.detune.setValueAtTime (cents (at (expr.pres, t), at (expr.timb, t)), t);
  }
  filter.connect (amp);
  last.connect (out);

  const oscs: (OscillatorNode | AudioBufferSourceNode)[] = [];
  const tuned: { osc: OscillatorNode; cents: number }[] = [];
  for (const spec of p.oscs) {
    const g = ctx.createGain();
    g.gain.value = spec.gain;
    g.connect (filter);
    if (spec.type === 'noise') {
      const src = ctx.createBufferSource();
      src.buffer = noise (ctx);
      src.loop = true;
      src.connect (g);
      src.start (when, (when * 7.31) % 1.5);
      oscs.push (src);
      continue;
    }
    const osc = ctx.createOscillator();
    osc.type = spec.type;
    osc.frequency.value = midiToHz (pitch + 12 * spec.octave);
    osc.detune.value = spec.cents;
    if (expr) stepParam (osc.detune, expr.bend, v => spec.cents + 100 * v);
    tuned.push ({ osc, cents: spec.cents });
    osc.connect (g);
    osc.start (when);
    oscs.push (osc);
  }

  let released = false;
  const release: Release = (at) => {
    if (released) return;
    released = true;
    const end = Math.max (at, when + 0.01);
    amp.gain.cancelScheduledValues (end);
    amp.gain.setTargetAtTime (0, end, Math.max (0.001, r / 4));
    for (const o of oscs) o.stop (end + r * 1.5 + 0.05);
  };
  if (expr) {
    let pres = expr.pres[0][1], timb = expr.timb[0][1];
    release.express = (kind, v, at) => {
      if (kind === 'bend') for (const t of tuned) t.osc.detune.setTargetAtTime (t.cents + 100 * v, at, 0.004);
      else {
        if (kind === 'pres') { pres = v; press?.gain.setTargetAtTime (1 + 0.35 * v, at, 0.01); } else timb = v;
        filter.detune.setTargetAtTime (cents (pres, timb), at, 0.01);
      }
    };
  }
  if (Number.isFinite (duration)) release (when + Math.max (duration, 0.01));
  return release;
}

// ---------------------------------------------------------------- noise

const noiseBuffers = new WeakMap<BaseAudioContext, AudioBuffer>();

function noise (ctx: BaseAudioContext): AudioBuffer {
  let b = noiseBuffers.get (ctx);
  if (!b) {
    b = ctx.createBuffer (1, ctx.sampleRate * 2, ctx.sampleRate);
    const d = b.getChannelData (0);
    let seed = 12345;
    for (let i = 0; i < d.length; ++i) {   // fixed seed: renders are repeatable
      seed = (seed * 1103515245 + 12345) & 0x7fffffff;
      d[i] = (seed / 0x3fffffff) - 1;
    }
    noiseBuffers.set (ctx, b);
  }
  return b;
}
