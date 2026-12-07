// The sounds the Imp makes itself, ported from the desktop app (src/model/DrumKit.cpp and
// src/model/InstrumentLibrary.cpp): drum kits, the 808 bass and the library instruments.
// Pure functions that return samples, so they run in a worker, offline and in the tests.

export const SR = 44100;
const TWO_PI = Math.PI * 2;

// ---------------------------------------------------------------- drums

class XorShift {
  s = 0x12345678;
  next() {
    let s = this.s;
    s ^= s << 13; s >>>= 0;
    s ^= s >>> 17;
    s ^= s << 5; s >>>= 0;
    this.s = s;
    return (s / 4294967295) * 2 - 1;
  }
}

class HighPass {
  a: number; prevIn = 0; prevOut = 0;
  constructor (cutoff: number) { this.a = 1 / (1 + TWO_PI * cutoff / SR); }
  process (x: number) { this.prevOut = this.a * (this.prevOut + x - this.prevIn); this.prevIn = x; return this.prevOut; }
}

function render (seconds: number, fn: (t: number, r: XorShift) => number): Float32Array {
  const n = Math.floor (seconds * SR);
  const out = new Float32Array (n);
  const r = new XorShift();
  for (let i = 0; i < n; ++i) out[i] = fn (i / SR, r);
  const fade = Math.min (n, 256);
  for (let i = 0; i < fade; ++i) out[n - fade + i] *= 1 - i / fade;
  return normalise (out, 0.89);
}

function normalise (d: Float32Array, peak: number) {
  let m = 0;
  for (let i = 0; i < d.length; ++i) m = Math.max (m, Math.abs (d[i]));
  if (m > 0) for (let i = 0; i < d.length; ++i) d[i] *= peak / m;
  return d;
}

const kick = () => {
  let phase = 0;
  return render (0.6, (t, r) => {
    const f = 45 + 110 * Math.exp (-t * 30);
    phase += TWO_PI * f / SR;
    return Math.tanh ((Math.sin (phase) * Math.exp (-t * 6) + r.next() * Math.exp (-t * 600) * 0.4) * 1.6);
  });
};

const snare = () => {
  const hp = new HighPass (1200);
  return render (0.35, (t, r) => 0.5 * Math.sin (TWO_PI * 185 * t) * Math.exp (-t * 25) + 0.9 * hp.process (r.next()) * Math.exp (-t * 14));
};

const hat = (seconds: number, decay: number) => {
  const a = new HighPass (7000), b = new HighPass (7000);
  return render (seconds, (t, r) => b.process (a.process (r.next())) * Math.exp (-t * decay));
};

const clap = () => {
  const hp = new HighPass (900);
  return render (0.4, (t, r) => {
    let env = 0;
    for (const s of [0, 0.011, 0.022]) if (t >= s) env = Math.max (env, Math.exp (-(t - s) * (s < 0.02 ? 180 : 12)));
    return hp.process (r.next()) * env;
  });
};

const tom = () => {
  let phase = 0;
  return render (0.5, (t, r) => {
    phase += TWO_PI * (95 + 60 * Math.exp (-t * 12)) / SR;
    return Math.sin (phase) * Math.exp (-t * 7) + r.next() * 0.05 * Math.exp (-t * 40);
  });
};

const rim = () => render (0.08, (t, r) =>
  (Math.sin (TWO_PI * 820 * t) + 0.5 * Math.sin (TWO_PI * 1640 * t) + r.next() * 0.6) * Math.exp (-t * 70));

const crash = () => {
  const a = new HighPass (4000), b = new HighPass (3000);
  return render (1.8, (t, r) => b.process (a.process (r.next())) * Math.exp (-t * 2.6));
};

const sineDrum = (seconds: number, baseHz: number, extraHz: number, pitchDecay: number, ampDecay: number, click: number, drive: number) => {
  let phase = 0, lp = 0;
  return render (seconds, (t, r) => {
    phase += TWO_PI * (baseHz + extraHz * Math.exp (-t * pitchDecay)) / SR;
    lp += (r.next() - lp) * 0.3;
    return Math.tanh ((Math.sin (phase) * Math.exp (-t * ampDecay) + lp * click * Math.exp (-t * 300)) * drive);
  });
};

const metal = (seconds: number, decay: number, cutoff: number, brightness = 1) => {
  const freqs = [205.3, 304.4, 369.6, 522.7, 540.0, 800.0];
  const phases = new Array (6).fill (0);
  const a = new HighPass (cutoff), b = new HighPass (cutoff);
  return render (seconds, (t, r) => {
    let v = 0;
    for (let k = 0; k < 6; ++k) {
      phases[k] += freqs[k] * brightness / SR;
      phases[k] -= Math.floor (phases[k]);
      v += phases[k] < 0.5 ? 1 : -1;
    }
    return b.process (a.process (v / 6 + r.next() * 0.15)) * Math.exp (-t * decay);
  });
};

const acousticSnare = () => {
  const hp = new HighPass (1800);
  let lp = 0;
  return render (0.45, (t, r) => {
    const head = Math.sin (TWO_PI * 196 * t) * Math.exp (-t * 30) + 0.5 * Math.sin (TWO_PI * 331 * t) * Math.exp (-t * 40);
    lp += (hp.process (r.next()) - lp) * 0.45;
    return 0.6 * head + 1.1 * lp * Math.exp (-t * 9);
  });
};

const snare808 = () => {
  const hp = new HighPass (1800);
  return render (0.3, (t, r) => 0.7 * (Math.sin (TWO_PI * 180 * t) * Math.exp (-t * 22) + 0.6 * Math.sin (TWO_PI * 330 * t) * Math.exp (-t * 30))
                              + 0.7 * hp.process (r.next()) * Math.exp (-t * 18));
};

const clap808 = () => {
  const hp = new HighPass (1000);
  return render (0.6, (t, r) => {
    let env = 0;
    for (const s of [0, 0.009, 0.018, 0.027]) if (t >= s) env = Math.max (env, Math.exp (-(t - s) * (s < 0.025 ? 220 : 8)));
    return hp.process (r.next()) * env;
  });
};

const stick = () => render (0.06, (t, r) => (Math.sin (TWO_PI * 1700 * t) * 0.7 + r.next() * 0.5) * Math.exp (-t * 90));

function lofi (d: Float32Array) {
  let lp1 = 0, lp2 = 0, held = 0;
  const a = 1 - Math.exp (-TWO_PI * 3500 / SR);
  const r = new XorShift();
  for (let i = 0; i < d.length; ++i) {
    if (i % 3 === 0) held = d[i];
    const x = Math.tanh ((Math.round (held * 127) / 127) * 1.4) + r.next() * 0.004;
    lp1 += (x - lp1) * a; lp2 += (lp1 - lp2) * a;
    d[i] = lp2;
  }
  return normalise (d, 0.85);
}

export const kitIds = ['eletronico', 'acustico', '808', 'lofi'];
export const kitNames: Record<string, string> = { eletronico: 'Eletrônico', acustico: 'Acústico', '808': '808', lofi: 'Lo-fi' };
export const drumNotes = [36, 38, 39, 42, 46, 45, 37, 49];

/** The eight sounds of a kit, by General MIDI note. */
export function makeKit (kit: string): Map<number, Float32Array> {
  const make: (() => Float32Array)[] =
    kit === 'acustico' ? [() => sineDrum (0.7, 55, 70, 25, 9, 0.6, 1.1), acousticSnare, clap, () => metal (0.15, 38, 6500, 1.9),
                          () => metal (0.9, 4.5, 6000, 1.9), () => sineDrum (0.8, 110, 40, 10, 5, 0.3, 1), stick, () => metal (3, 1.3, 4000, 2.3)]
    : kit === '808' ? [() => sineDrum (1.6, 48, 70, 22, 2.2, 0, 1.3), snare808, clap808, () => metal (0.1, 55, 7000),
                       () => metal (0.6, 6, 7000), () => sineDrum (0.6, 120, 30, 8, 6, 0, 1), stick, () => metal (1.8, 2.2, 5000, 1.3)]
    : kit === 'lofi' ? [() => lofi (sineDrum (0.5, 50, 80, 28, 8, 0.4, 1.4)), () => lofi (acousticSnare()), () => lofi (clap()),
                        () => lofi (metal (0.12, 40, 5000, 1.6)), () => lofi (metal (0.5, 7, 5000, 1.6)), () => lofi (tom()),
                        () => lofi (rim()), () => lofi (crash())]
    : [kick, snare, clap, () => hat (0.12, 45), () => hat (0.6, 7), tom, rim, crash];
  const m = new Map<number, Float32Array>();
  drumNotes.forEach ((note, i) => m.set (note, make[i]()));
  return m;
}

/** The 808 bass: C2 with a short drop for the punch and a long decay (root note 36). */
export function make808(): Float32Array {
  let phase = 0;
  return render (2.5, (t) => {
    phase += TWO_PI * 65.406 * (1 + 0.6 * Math.exp (-t * 40)) / SR;
    return Math.tanh (Math.sin (phase) * Math.exp (-t * 1.1) * Math.min (1, t * 400) * 1.8);
  });
}

// ---------------------------------------------------------------- library instruments

const hz = (midi: number) => 440 * Math.pow (2, (midi - 69) / 12);

class Lcg {
  s: number;
  constructor (seed: number) { this.s = (Math.imul (seed >>> 0, 2654435761) + 1) >>> 0; }
  next() { this.s = (Math.imul (this.s, 1664525) + 1013904223) >>> 0; return ((this.s >>> 8) & 0xffff) / 32768 - 1; }
}

function fadeOut (d: Float32Array, seconds: number) {
  const n = Math.min (d.length, Math.floor (seconds * SR));
  for (let i = 0; i < n; ++i) d[d.length - n + i] *= 1 - i / n;
}

function rampIn (d: Float32Array, n: number) {
  for (let i = 0; i < Math.min (n, d.length); ++i) d[i] *= i / n;
}

function piano (midi: number): Float32Array {
  const f0 = hz (midi);
  const baseDecay = Math.min (9, Math.max (0.7, 7 * Math.pow (2, -(midi - 36) / 16)));
  const seconds = Math.min (6, baseDecay * 1.3 + 0.3);
  const n = Math.floor (seconds * SR);
  const d = new Float32Array (n);
  const strings = midi >= 40 ? 3 : midi >= 28 ? 2 : 1;
  const detune = [0, 0.9, -0.8];
  const B = 0.00012 * Math.pow (2, (midi - 60) / 14);
  const maxPartials = Math.max (1, Math.min (40, Math.floor (SR / 2.3 / f0)));
  const rng = new Lcg (midi);
  for (let k = 1; k <= maxPartials; ++k) {
    const fk = k * f0 * Math.sqrt ((1 + B * k * k) / (1 + B));
    if (fk > SR * 0.45) break;
    const amp = Math.abs (Math.sin (Math.PI * k * 0.12)) / Math.pow (k, 0.85) * Math.exp (-(k - 1) * 0.04 * Math.pow (2, (midi - 60) / 24));
    const tLong = baseDecay / (1 + 0.12 * (k - 1)), tShort = tLong * 0.22;
    const aLong = Math.exp (-1 / (tLong * SR)), aShort = Math.exp (-1 / (tShort * SR));
    for (let s = 0; s < strings; ++s) {
      const w = TWO_PI * fk * Math.pow (2, detune[s] / 1200) / SR;
      const c = Math.cos (w), sn = Math.sin (w);
      const ph = rng.next() * 3;
      let x = Math.sin (ph), y = Math.cos (ph), eL = 0.35, eS = 0.65;
      for (let i = 0; i < n; ++i) {
        d[i] += x * amp * (eL + eS);
        const nx = x * c + y * sn; y = y * c - x * sn; x = nx;
        eL *= aLong; eS *= aShort;
        if (eL + eS < 1e-4) break;
      }
    }
  }
  const knock = Math.floor (0.012 * SR);
  let lp = 0;
  const lpCoef = Math.min (0.9, f0 * 8 / SR);
  for (let i = 0; i < knock; ++i) { lp += (rng.next() - lp) * lpCoef; d[i] += lp * 0.25 * (1 - i / knock); }
  rampIn (d, Math.floor (0.002 * SR));
  normalise (d, 0.7);
  fadeOut (d, 0.25);
  return d;
}

function plucked (midi: number, seconds: number, brightness: number, sustain: number, pickPos: number): Float32Array {
  const f0 = hz (midi);
  const n = Math.floor (seconds * SR);
  const d = new Float32Array (n);
  const rng = new Lcg (midi + 2000);
  const delay = SR / f0 - 0.5;
  const size = Math.floor (delay) + 4;
  const line = new Float64Array (size);
  const ex = new Float64Array (size);
  let lp = 0;
  for (let i = 0; i < size; ++i) { lp += (rng.next() - lp) * brightness; ex[i] = lp; }
  const comb = Math.max (1, Math.floor (pickPos * delay));
  for (let i = size - 1; i >= comb; --i) ex[i] -= ex[i - comb];
  let mean = 0;
  for (let i = 0; i < size; ++i) mean += ex[i];
  mean /= size;
  for (let i = 0; i < size; ++i) line[i] = ex[i] - mean;
  const loss = Math.pow (0.001, 1 / (sustain * f0));
  let write = 0, prev = 0;
  for (let i = 0; i < n; ++i) {
    let readPos = write - delay;
    while (readPos < 0) readPos += size;
    const i0 = Math.floor (readPos), frac = readPos - i0;
    const a = line[i0], b = line[(i0 + 1) % size];
    const y = a + (b - a) * frac;
    line[write] = 0.5 * (y + prev) * loss;
    prev = y;
    write = (write + 1) % size;
    d[i] = y;
  }
  let z1 = 0, z2 = 0;
  const r = 0.995, a1 = -2 * r * Math.cos (TWO_PI * 110 / SR), a2 = r * r;
  for (let i = 0; i < n; ++i) { const y = d[i] - a1 * z1 - a2 * z2; z2 = z1; z1 = y; d[i] = d[i] + 0.004 * y; }
  normalise (d, 0.7);
  fadeOut (d, 0.2);
  return d;
}

interface SustainSpec {
  voices?: number; detunes?: number[]; spreadCents?: number;
  vibHz?: number; vibSemis?: number; vibDelay?: number; noise?: number; noiseColour?: number;
  seconds?: number; loopStart?: number; loopEnd?: number; crossfade?: number; peak?: number;
}

export interface Sample { data: Float32Array; loopStart: number; loopEnd: number }

class BandPass {
  b0: number; b2: number; a1: number; a2: number; z1 = 0; z2 = 0;
  constructor (freq: number, q: number) {
    const w = TWO_PI * Math.min (freq, SR * 0.45) / SR, alpha = Math.sin (w) / (2 * q), a0 = 1 + alpha;
    this.b0 = alpha / a0; this.b2 = -alpha / a0; this.a1 = -2 * Math.cos (w) / a0; this.a2 = (1 - alpha) / a0;
  }
  process (x: number) { const y = this.b0 * x + this.z1; this.z1 = -this.a1 * y + this.z2; this.z2 = this.b2 * x - this.a2 * y; return y; }
}

function sustained (midi: number, harmonic: (k: number, f0: number) => number, spec: SustainSpec,
                    post?: (d: Float32Array, f0: number) => void): Sample {
  const s = { voices: 1, detunes: [] as number[], spreadCents: 0, vibHz: 5, vibSemis: 0, vibDelay: 0, noise: 0, noiseColour: 0.1,
              seconds: 4, loopStart: 1, loopEnd: 3.6, crossfade: 0.35, peak: 0.6, ...spec };
  const f0 = hz (midi);
  const n = Math.floor (s.seconds * SR);
  const d = new Float32Array (n);
  const rng = new Lcg (midi * 7 + 5000 + s.voices);
  const maxPartials = Math.max (1, Math.min (60, Math.floor (SR / 2.2 / f0)));
  const size = 4096;
  const table = new Float32Array (size + 1);
  for (let k = 1; k <= maxPartials; ++k) {
    const a = harmonic (k, f0);
    if (a === 0) continue;
    for (let i = 0; i <= size; ++i) table[i] += a * Math.sin (TWO_PI * k * i / size);
  }
  for (let v = 0; v < s.voices; ++v) {
    const cents = v < s.detunes.length ? s.detunes[v] : rng.next() * s.spreadCents;
    const vibHz = s.vibHz * (1 + 0.08 * rng.next());
    const vibPhase = (rng.next() + 1) * Math.PI;
    let phase = (rng.next() + 1) * 0.5;
    for (let i = 0; i < n; ++i) {
      const t = i / SR;
      const depth = s.vibSemis * (s.vibDelay > 0 ? Math.min (1, t / s.vibDelay) : 1);
      const f = f0 * Math.pow (2, (cents + 100 * depth * Math.sin (TWO_PI * vibHz * t + vibPhase)) / 1200);
      phase += f / SR;
      phase -= Math.floor (phase);
      const pos = phase * size, idx = Math.floor (pos), frac = pos - idx;
      d[i] += table[idx] + (table[idx + 1] - table[idx]) * frac;
    }
  }
  if (s.noise > 0) {
    let lp = 0;
    for (let i = 0; i < n; ++i) { lp += (rng.next() - lp) * s.noiseColour; d[i] += lp * s.noise * s.voices; }
  }
  post?.(d, f0);
  const loopStart = Math.floor (s.loopStart * SR), loopEnd = Math.floor (s.loopEnd * SR), xf = Math.floor (s.crossfade * SR);
  for (let i = 0; i < xf; ++i) {
    const w = i / xf;
    d[loopEnd - xf + i] = d[loopEnd - xf + i] * (1 - w) + d[loopStart - xf + i] * w;
  }
  normalise (d, s.peak);
  return { data: d, loopStart, loopEnd };
}

function strings (midi: number): Sample {
  // The desktop strings: six sawtooth players with vibrato and some bow noise
  return sustained (midi, (k) => 1 / Math.pow (k, k > 6 ? 1.4 : 1), { voices: 6, spreadCents: 9, vibHz: 5, vibSemis: 0.12, noise: 0.02, noiseColour: 1 });
}

function modal (midi: number, ratios: number[], amps: number[], decays: number[], seconds: number, mallet: number, malletMs: number,
                tremHz = 0, tremDepth = 0): Float32Array {
  const f0 = hz (midi);
  const n = Math.floor (seconds * SR);
  const d = new Float32Array (n);
  const rng = new Lcg (midi + 6000);
  ratios.forEach ((ratio, k) => {
    if (f0 * ratio > SR * 0.45) return;
    const w = TWO_PI * f0 * ratio / SR, c = Math.cos (w), sn = Math.sin (w);
    let x = 0, y = 1, e = amps[k];
    const a = Math.exp (-1 / (decays[k] * SR));
    for (let i = 0; i < n; ++i) {
      d[i] += x * e;
      const nx = x * c + y * sn; y = y * c - x * sn; x = nx;
      e *= a;
    }
  });
  const m = Math.max (1, Math.floor (malletMs * 0.001 * SR));
  let lp = 0;
  for (let i = 0; i < m; ++i) { lp += (rng.next() - lp) * 0.5; d[i] += lp * mallet * (1 - i / m); }
  if (tremDepth > 0) for (let i = 0; i < n; ++i) d[i] *= 1 - tremDepth * 0.5 * (1 - Math.cos (TWO_PI * tremHz * i / SR));
  rampIn (d, 30);
  normalise (d, 0.7);
  fadeOut (d, Math.min (0.3, seconds * 0.15));
  return d;
}

function marimba (midi: number) {
  const s = Math.min (2.2, Math.max (0.6, 2.2 * Math.pow (2, -(midi - 48) / 24)));
  return modal (midi, [1, 4, 10], [1, 0.35, 0.12], [s * 0.45, s * 0.12, s * 0.05], s, 0.15, 4);
}

function electricPiano (midi: number) {
  const f0 = hz (midi);
  const decay = Math.min (5, Math.max (0.8, 4 * Math.pow (2, -(midi - 48) / 20)));
  const seconds = Math.min (5, decay * 1.2 + 0.3);
  const n = Math.floor (seconds * SR);
  const d = new Float32Array (n);
  const tineRatio = 13;
  let pc = 0, pt = 0;
  for (let i = 0; i < n; ++i) {
    const t = i / SR;
    const index = 0.25 + 1.6 * Math.exp (-t / 0.25);
    pc += f0 / SR; pt += f0 * tineRatio / SR;
    const body = Math.sin (TWO_PI * pc + index * Math.sin (TWO_PI * pc));
    const tine = f0 * tineRatio < SR * 0.45 ? Math.sin (TWO_PI * pt) * 0.2 * Math.exp (-t / 0.05) : 0;
    d[i] = body * Math.exp (-t / decay) + tine;
  }
  rampIn (d, Math.floor (0.002 * SR));
  normalise (d, 0.7);
  fadeOut (d, 0.25);
  return d;
}

function distorted (midi: number) {
  const d = plucked (midi, 3, 0.7, 6, 0.12);
  let hp = 0, prevIn = 0, lp1 = 0, lp2 = 0;
  const hpCoef = Math.exp (-TWO_PI * 90 / SR), lpCoef = 1 - Math.exp (-TWO_PI * 4200 / SR);
  const presence = new BandPass (2200, 1.2);
  for (let i = 0; i < d.length; ++i) {
    const x = Math.tanh (d[i] * 9) * 0.8 + Math.tanh (d[i] * 2) * 0.2;
    hp = hpCoef * (hp + x - prevIn); prevIn = x;
    lp1 += (hp - lp1) * lpCoef; lp2 += (lp1 - lp2) * lpCoef;
    d[i] = lp2 + 0.4 * presence.process (lp2);
  }
  normalise (d, 0.6);
  fadeOut (d, 0.2);
  return d;
}

const organHarmonic = (k: number) => ({ 1: 1, 2: 0.3, 3: 0.5, 4: 0.15, 6: 0.1, 8: 0.1 } as Record<number, number>)[k] ?? 0;
const fluteHarmonic = (k: number) => ({ 1: 1, 2: 0.25, 3: 0.1, 4: 0.04 } as Record<number, number>)[k] ?? 0;

interface Recipe {
  lowest: number; highest: number; step: number; attackMs: number; releaseMs: number; velocityTone: boolean;
  make: (m: number) => Sample | Float32Array;
}

const recipes: Record<string, Recipe> = {
  piano:            { lowest: 21, highest: 108, step: 3, attackMs: 1, releaseMs: 300, velocityTone: true, make: piano },
  'piano-eletrico': { lowest: 28, highest: 100, step: 3, attackMs: 1, releaseMs: 250, velocityTone: true, make: electricPiano },
  orgao:            { lowest: 24, highest: 96, step: 4, attackMs: 4, releaseMs: 80, velocityTone: false,
                      make: (m) => sustained (m, organHarmonic, { vibHz: 6.7, vibSemis: 0.02, seconds: 3, loopStart: 0.6, loopEnd: 2.7, crossfade: 0.3 }, (d) => {
                        const r = new Lcg (m); for (let i = 0; i < 300; ++i) d[i] += r.next() * 0.4 * (1 - i / 300); }) },
  cravo:            { lowest: 29, highest: 89, step: 4, attackMs: 1, releaseMs: 150, velocityTone: false, make: (m) => plucked (m, 3, 0.75, 1.8, 0.13) },
  sanfona:          { lowest: 41, highest: 89, step: 4, attackMs: 25, releaseMs: 150, velocityTone: false,
                      make: (m) => sustained (m, (k, f0) => Math.abs (Math.sin (Math.PI * k * 0.28)) / k * (k * f0 > 5000 ? 0.3 : 1),
                                              { voices: 3, detunes: [0, 14, -13], vibHz: 5.5, noise: 0.004, noiseColour: 0.3 }) },
  cordas:           { lowest: 28, highest: 100, step: 4, attackMs: 220, releaseMs: 600, velocityTone: false, make: strings },
  pizzicato:        { lowest: 36, highest: 88, step: 4, attackMs: 1, releaseMs: 120, velocityTone: true, make: (m) => plucked (m, 1.2, 0.3, 0.8, 0.3) },
  harpa:            { lowest: 24, highest: 92, step: 4, attackMs: 1, releaseMs: 400, velocityTone: true, make: (m) => plucked (m, 4, 0.35, 3.5, 0.5) },
  violao:           { lowest: 40, highest: 88, step: 4, attackMs: 1, releaseMs: 180, velocityTone: true, make: (m) => plucked (m, 3, 0.45, 2.6, 0.18) },
  guitarra:         { lowest: 40, highest: 88, step: 4, attackMs: 1, releaseMs: 200, velocityTone: true, make: (m) => plucked (m, 4, 0.6, 4, 0.12) },
  'guitarra-distorcida': { lowest: 40, highest: 84, step: 4, attackMs: 1, releaseMs: 120, velocityTone: false, make: distorted },
  cavaquinho:       { lowest: 50, highest: 96, step: 4, attackMs: 1, releaseMs: 150, velocityTone: true, make: (m) => plucked (m, 2, 0.7, 1.4, 0.15) },
  baixo:            { lowest: 28, highest: 64, step: 4, attackMs: 1, releaseMs: 120, velocityTone: true, make: (m) => plucked (m, 3, 0.22, 3.5, 0.25) },
  contrabaixo:      { lowest: 28, highest: 61, step: 3, attackMs: 1, releaseMs: 150, velocityTone: true, make: (m) => plucked (m, 3, 0.15, 2.2, 0.3) },
  flauta:           { lowest: 60, highest: 96, step: 4, attackMs: 60, releaseMs: 120, velocityTone: false,
                      make: (m) => sustained (m, fluteHarmonic, { vibHz: 5.2, vibSemis: 0.12, vibDelay: 0.6, noise: 0.05, noiseColour: 0.25, peak: 0.55 }) },
  metais:           { lowest: 40, highest: 84, step: 4, attackMs: 35, releaseMs: 180, velocityTone: false,
                      make: (m) => sustained (m, (k) => 1 / k, { voices: 4, spreadCents: 7, vibHz: 5, vibSemis: 0.05, vibDelay: 0.8 }, (d, f0) => {
                        let lp1 = 0, lp2 = 0;
                        for (let i = 0; i < d.length; ++i) {
                          const t = i / SR;
                          const fc = Math.min (9000, f0 * (2 + 6 * (1 - Math.exp (-t / 0.07))) + 600);
                          const c = 1 - Math.exp (-TWO_PI * fc / SR);
                          lp1 += (d[i] - lp1) * c; lp2 += (lp1 - lp2) * c; d[i] = lp2;
                        }
                      }) },
  sax:              { lowest: 44, highest: 80, step: 4, attackMs: 30, releaseMs: 150, velocityTone: false,
                      make: (m) => sustained (m, (k, f0) => { const f = (k * f0 - 1400) / 800; return Math.pow (k, -0.75) * (0.6 + 1.4 * Math.exp (-f * f)) * (k % 2 === 0 ? 0.8 : 1); },
                                              { vibHz: 5.3, vibSemis: 0.15, vibDelay: 0.5, noise: 0.03, noiseColour: 0.4 }) },
  coral:            { lowest: 40, highest: 84, step: 4, attackMs: 250, releaseMs: 500, velocityTone: false,
                      make: (m) => sustained (m, (k) => 1 / k, { voices: 8, spreadCents: 12, vibHz: 5, vibSemis: 0.1, noise: 0.004, noiseColour: 0.5 }, (d) => {
                        const f1 = new BandPass (730, 6), f2 = new BandPass (1090, 9), f3 = new BandPass (2440, 14);
                        for (let i = 0; i < d.length; ++i) d[i] = f1.process (d[i]) + 0.5 * f2.process (d[i]) + 0.25 * f3.process (d[i]) + 0.08 * d[i];
                      }) },
  marimba:          { lowest: 45, highest: 96, step: 4, attackMs: 1, releaseMs: 250, velocityTone: true, make: marimba },
  vibrafone:        { lowest: 53, highest: 89, step: 4, attackMs: 1, releaseMs: 600, velocityTone: true,
                      make: (m) => { const t = Math.min (4.5, Math.max (1.5, 4.5 * Math.pow (2, -(m - 53) / 24)));
                                     return modal (m, [1, 4, 10], [1, 0.25, 0.06], [t * 0.5, t * 0.08, t * 0.03], t, 0.12, 3, 5.5, 0.35); } },
  caixinha:         { lowest: 60, highest: 100, step: 4, attackMs: 1, releaseMs: 300, velocityTone: false,
                      make: (m) => modal (m, [1, 2.76, 5.4, 8.93], [1, 0.3, 0.15, 0.08], [0.9, 0.3, 0.12, 0.06], 2, 0.2, 1.5) },
  kalimba:          { lowest: 48, highest: 88, step: 4, attackMs: 1, releaseMs: 300, velocityTone: true,
                      make: (m) => modal (m, [1, 5.4, 14.5], [1, 0.2, 0.08], [0.6, 0.05, 0.02], 2.2, 0.35, 6) },
  glockenspiel:     { lowest: 72, highest: 108, step: 4, attackMs: 1, releaseMs: 400, velocityTone: false,
                      make: (m) => modal (m, [1, 2.71, 5.81], [1, 0.3, 0.12], [0.8, 0.25, 0.08], 2.5, 0.2, 1) },
  'steel-drum':     { lowest: 48, highest: 84, step: 4, attackMs: 1, releaseMs: 300, velocityTone: true,
                      make: (m) => modal (m, [1, 2, 2.98, 4.1], [1, 0.5, 0.25, 0.12], [0.6, 0.35, 0.15, 0.08], 2, 0.1, 4) },
  sinos:            { lowest: 48, highest: 78, step: 3, attackMs: 1, releaseMs: 900, velocityTone: false,
                      make: (m) => modal (m, [1, 2, 3, 4.07, 5.2, 6.4], [1, 0.45, 0.3, 0.2, 0.12, 0.08], [3, 2, 1.3, 0.9, 0.6, 0.4], 5, 0.15, 3) },
};

export interface Zone { root: number; low: number; high: number; data: Float32Array; loopStart: number; loopEnd: number }
export interface InstrumentSound { id: string; attack: number; release: number; velocityTone: boolean; zones: Zone[] }

export const hasRecipe = (id: string) => id in recipes || id === '808';

/** Every zone of a library instrument (or the 808 bass), covering the whole keyboard. */
export function makeInstrument (id: string): InstrumentSound {
  if (id === '808')
    return { id, attack: 0.001, release: 0.08, velocityTone: false, zones: [{ root: 36, low: 0, high: 127, data: make808(), loopStart: -1, loopEnd: -1 }] };
  const r = recipes[id];
  if (!r) throw new Error (`Instrumento desconhecido: ${id}`);
  const zones: Zone[] = [];
  for (let note = r.lowest; note <= r.highest; note += r.step) {
    const made = r.make (note);
    const s: Sample = made instanceof Float32Array ? { data: made, loopStart: -1, loopEnd: -1 } : made;
    zones.push ({ root: note, low: note === r.lowest ? 0 : note - Math.floor (r.step / 2), high: 127, ...s });
  }
  zones.forEach ((z, i) => { z.high = i + 1 < zones.length ? zones[i + 1].low - 1 : 127; });
  return { id, attack: r.attackMs / 1000, release: r.releaseMs / 1000, velocityTone: r.velocityTone, zones };
}
