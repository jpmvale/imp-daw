// The sound of the app's own effects (Fase 3), ported line by line from src/model/MixEffects.cpp,
// ModEffects.cpp, Vocoder.cpp and ConvolutionReverb.cpp: Utilidade, Transientes, Multibanda (OTT),
// Lo-fi, Auto-filtro, Auto-pan e tremolo, Vocoder and the rooms of the convolution reverb.
// Pure code on Float32Arrays, so it runs in the audio worklet, offline and in the tests.
// Parameters are read from `p` (the same names and units the app saves) at each block.

const TWO_PI = Math.PI * 2;

export const coefFor = (seconds: number, rate: number) => 1 - Math.exp (-1 / Math.max (1, seconds * rate));
export const dbToGain = (db: number, minusInfinity = -100) => (db > minusInfinity ? Math.pow (10, db * 0.05) : 0);
export const gainToDb = (g: number, minusInfinity = -100) => (g > 0 ? Math.max (minusInfinity, 20 * Math.log10 (g)) : minusInfinity);
const clamp = (lo: number, hi: number, v: number) => (v < lo ? lo : v > hi ? hi : v);
/** juce::roundToInt: halves to the even number. */
const roundToInt = (x: number) => { const f = Math.floor (x), d = x - f; return d > 0.5 ? f + 1 : d < 0.5 ? f : (f % 2 === 0 ? f : f + 1); };
const choice = (v: number, last: number) => clamp (0, last, roundToInt (v));
const nextPowerOfTwo = (n: number) => { let p = 1; while (p < n) p *= 2; return p; };

/** juce::Random with plain numbers (fast enough for the audio thread): the 48-bit LCG in two 24-bit halves. */
export class FastRandom {
  private hi = 0; private lo = 0;
  constructor (seed: number) { this.setSeed (seed); }
  setSeed (seed: number) {
    // seed is an int64 in JUCE; the generator keeps its low 48 bits
    const s = BigInt.asUintN (48, BigInt (Math.trunc (seed)));
    this.hi = Number (s >> 24n); this.lo = Number (s & 0xffffffn);
  }
  nextInt(): number {
    const ML = 0xece66d, MH = 0x5de;   // 0x5DEECE66D split at bit 24
    const p0 = this.lo * ML + 11;
    const carry = Math.floor (p0 / 16777216);
    const lo = p0 - carry * 16777216;
    const mid = (this.lo * MH + this.hi * ML + carry) % 16777216;
    this.hi = mid; this.lo = lo;
    return (this.hi * 256 + Math.floor (this.lo / 65536)) | 0;
  }
  nextFloat(): number { return Math.min (Math.fround (this.nextInt() >>> 0) / 4294967296, 1 - 1.1920928955078125e-7); }
  nextDouble(): number { return (this.nextInt() >>> 0) / 4294967296; }
  nextBool(): boolean { return (this.nextInt() & 0x40000000) !== 0; }
}

// ---------------------------------------------------------------- JUCE filters

/** juce::dsp::LinkwitzRileyFilter (one or two channels). */
class LinkwitzRiley {
  g = 0; R2 = Math.SQRT2; h = 0;
  s1 = [0, 0]; s2 = [0, 0]; s3 = [0, 0]; s4 = [0, 0];
  constructor (public sampleRate: number, public type: 'lowpass' | 'highpass' | 'allpass' = 'lowpass') { this.setCutoff (2000); }
  setCutoff (hz: number) {
    this.g = Math.tan (Math.PI * hz / this.sampleRate);
    this.h = 1 / (1 + this.R2 * this.g + this.g * this.g);
  }
  reset() { for (const s of [this.s1, this.s2, this.s3, this.s4]) s.fill (0); }
  process (c: number, x: number): number {
    const { g, R2, h } = this;
    const yH = (x - (R2 + g) * this.s1[c] - this.s2[c]) * h;
    const yB = g * yH + this.s1[c];
    this.s1[c] = g * yH + yB;
    const yL = g * yB + this.s2[c];
    this.s2[c] = g * yB + yL;
    if (this.type === 'allpass') return yL - R2 * yB + yH;
    const yH2 = ((this.type === 'lowpass' ? yL : yH) - (R2 + g) * this.s3[c] - this.s4[c]) * h;
    const yB2 = g * yH2 + this.s3[c];
    this.s3[c] = g * yH2 + yB2;
    const yL2 = g * yB2 + this.s4[c];
    this.s4[c] = g * yB2 + yL2;
    return this.type === 'lowpass' ? yL2 : yH2;
  }
  /** Both outputs (low, high) at once. */
  split (c: number, x: number, out: [number, number]) {
    const { g, R2, h } = this;
    const yH = (x - (R2 + g) * this.s1[c] - this.s2[c]) * h;
    const yB = g * yH + this.s1[c];
    this.s1[c] = g * yH + yB;
    const yL = g * yB + this.s2[c];
    this.s2[c] = g * yB + yL;
    const yH2 = (yL - (R2 + g) * this.s3[c] - this.s4[c]) * h;
    const yB2 = g * yH2 + this.s3[c];
    this.s3[c] = g * yH2 + yB2;
    const yL2 = g * yB2 + this.s4[c];
    this.s4[c] = g * yB2 + yL2;
    out[0] = yL2;
    out[1] = yL - R2 * yB + yH - yL2;
  }
}

/** juce::dsp::StateVariableTPTFilter. */
export class SvfTpt {
  g = 0; R2 = Math.SQRT2; h = 0; cutoff = 1000; resonance = 1 / Math.SQRT2;
  s1 = [0, 0]; s2 = [0, 0];
  constructor (public sampleRate: number, public type: 'lowpass' | 'highpass' | 'bandpass' = 'lowpass') { this.update(); }
  setCutoff (hz: number) { this.cutoff = hz; this.update(); }
  setResonance (r: number) { this.resonance = r; this.update(); }
  private update() {
    this.g = Math.tan (Math.PI * this.cutoff / this.sampleRate);
    this.R2 = 1 / this.resonance;
    this.h = 1 / (1 + this.R2 * this.g + this.g * this.g);
  }
  reset() { this.s1.fill (0); this.s2.fill (0); }
  process (c: number, x: number): number {
    const yHP = this.h * (x - this.s1[c] * (this.g + this.R2) - this.s2[c]);
    const yBP = yHP * this.g + this.s1[c];
    this.s1[c] = yHP * this.g + yBP;
    const yLP = yBP * this.g + this.s2[c];
    this.s2[c] = yBP * this.g + yLP;
    return this.type === 'bandpass' ? yBP : this.type === 'highpass' ? yHP : yLP;
  }
  snapToZero() { for (const s of [this.s1, this.s2]) for (let i = 0; i < s.length; ++i) if (Math.abs (s[i]) < 1e-8) s[i] = 0; }
}

/** juce::LinearSmoothedValue. */
class Smoothed {
  current = 0; target = 0; countdown = 0; step = 0;
  constructor (public steps: number) {}
  setCurrentAndTarget (v: number) { this.current = this.target = v; this.countdown = 0; }
  setTarget (v: number) {
    if (v === this.target) return;
    if (this.steps <= 0) { this.setCurrentAndTarget (v); return; }
    this.target = v;
    this.countdown = this.steps;
    this.step = (this.target - this.current) / this.countdown;
  }
  next(): number {
    if (this.countdown <= 0) return this.target;
    --this.countdown;
    if (this.countdown > 0) this.current += this.step; else this.current = this.target;
    return this.current;
  }
}

// ---------------------------------------------------------------- effects

/** Where the song is at the start of a block (the LFOs follow it while playing). */
export interface SongPosition { playing: boolean; beat: number; bpm: number; beatsPerBar: number }

export type Params = Record<string, number>;

export interface FxProcessor {
  /** In place on l and r; side: the sidechain (the vocoder's carrier), already summed to one channel. */
  process (l: Float32Array, r: Float32Array, from: number, n: number, p: Params, song: SongPosition, side: Float32Array | null): void;
  reset(): void;
  /** Samples of delay the effect adds (the app compensates it). */
  readonly latency: number;
}

/** The app's defaults for each effect (what a new one starts with, and what a missing attribute means). */
export const fxDefaults: Record<string, Params> = {
  impUtility: { gain: 0, balance: 0, width: 1, monoBelow: 0, phase: 0, channels: 0 },
  impTransient: { attack: 0, sustain: 0, output: 0 },
  impMultiband: { depth: 0.5, time: 0.5, up: 1, down: 1, input: 0, output: 0, lowSplit: 120, highSplit: 2500, lowGain: 0, midGain: 0, highGain: 0 },
  impLoFi: { bits: 12, rate: 22050, wow: 0.2, flutter: 0.1, hiss: 0.1, crackle: 0.15, drive: 0.2, tone: 0.6, mix: 1, output: 0 },
  impAutoFilter: { type: 0, cutoff: 800, resonance: 0.35, depth: 0.5, rate: 3, hz: 1, shape: 0, phase: 0, envelope: 0, mix: 1 },
  impAutoPan: { mode: 0, depth: 0.7, rate: 5, hz: 2, shape: 0, phase: 0 },
  impConvolution: { predelay: 10, lowCut: 120, highCut: 12000, width: 1, mix: 0.3 },
  impVocoder: { carrier: 1, note: 48, formant: 0, attack: 5, release: 80, sibilance: 0.3, mix: 1, output: 0 },
};

class Utility implements FxProcessor {
  readonly latency = 0;
  private side: LinkwitzRiley;
  private gainL: Smoothed; private gainR: Smoothed; private width: Smoothed;
  private lastMonoHz = -1;
  private started = false;
  constructor (private sr: number) {
    this.side = new LinkwitzRiley (sr, 'highpass');
    const steps = Math.floor (0.02 * sr);
    this.gainL = new Smoothed (steps); this.gainR = new Smoothed (steps); this.width = new Smoothed (steps);
  }
  reset() { this.side.reset(); this.lastMonoHz = -1; this.started = false; }
  process (l: Float32Array, r: Float32Array, from: number, n: number, p: Params) {
    const g = dbToGain (p.gain, -36), b = p.balance;
    const gl = g * (b > 0 ? 1 - b : 1), gr = g * (b < 0 ? 1 + b : 1);
    if (!this.started) {   // reset(): straight to the values the parameters have
      this.gainL.setCurrentAndTarget (gl); this.gainR.setCurrentAndTarget (gr); this.width.setCurrentAndTarget (p.width);
      this.started = true;
    }
    this.gainL.setTarget (gl); this.gainR.setTarget (gr); this.width.setTarget (p.width);
    const phase = choice (p.phase, 3), mode = choice (p.channels, 3);
    const flipL = phase === 1 || phase === 3 ? -1 : 1, flipR = phase === 2 || phase === 3 ? -1 : 1;
    const monoHz = Math.min (p.monoBelow, this.sr * 0.45);
    const monoBass = monoHz >= 20;
    if (monoBass && Math.abs (monoHz - this.lastMonoHz) > 0.5) {
      if (this.lastMonoHz < 0) this.side.reset();
      this.side.setCutoff (monoHz);
      this.lastMonoHz = monoHz;
    } else if (!monoBass) this.lastMonoHz = -1;

    for (let i = from; i < from + n; ++i) {
      let a = l[i], c = r[i];
      if (mode === 1) c = a; else if (mode === 2) a = c; else if (mode === 3) { const t = a; a = c; c = t; }
      a *= flipL; c *= flipR;
      const mid = 0.5 * (a + c);
      let side = 0.5 * (a - c);
      if (monoBass) side = this.side.process (0, side);
      side *= this.width.next();
      l[i] = (mid + side) * this.gainL.next();
      r[i] = (mid - side) * this.gainR.next();
    }
  }
}

class Transient implements FxProcessor {
  readonly latency = 0;
  private peak = 0; private attackEnv = 0; private sustainEnv = 0; private smoothedGainDb = 0; private holdLeft = 0;
  constructor (private sr: number) {}
  reset() { this.peak = this.attackEnv = this.sustainEnv = this.smoothedGainDb = 0; this.holdLeft = 0; }
  process (l: Float32Array, r: Float32Array, from: number, n: number, p: Params) {
    const sr = this.sr;
    const peakUp = coefFor (0.0003, sr), peakDown = coefFor (0.020, sr);
    const hold = Math.trunc (0.020 * sr);
    const attackUp = coefFor (0.015, sr);
    const sustainKeep = 1 - coefFor (0.35, sr);
    const smoothUp = coefFor (0.0005, sr), smoothDown = coefFor (0.0001, sr);
    const floorLevel = 1e-4;
    const attack = p.attack, sustain = p.sustain, out = p.output;
    for (let i = from; i < from + n; ++i) {
      const x = Math.max (Math.abs (l[i]), Math.abs (r[i]));
      if (x > this.peak) { this.peak += peakUp * (x - this.peak); this.holdLeft = hold; }
      else if (this.holdLeft > 0) --this.holdLeft;
      else this.peak += peakDown * (x - this.peak);
      const peak = this.peak;
      this.attackEnv = peak > this.attackEnv ? this.attackEnv + attackUp * (peak - this.attackEnv) : peak;
      this.sustainEnv = Math.max (peak, this.sustainEnv * sustainKeep);
      const attackDb = 20 * Math.log10 ((peak + floorLevel) / (this.attackEnv + floorLevel));
      const sustainDb = 20 * Math.log10 ((this.sustainEnv + floorLevel) / (peak + floorLevel));
      const target = clamp (-12, 12, attack * 0.5 * attackDb) + clamp (-24, 12, sustain * sustainDb);
      this.smoothedGainDb += (target < this.smoothedGainDb ? smoothDown : smoothUp) * (target - this.smoothedGainDb);
      const gain = dbToGain (this.smoothedGainDb + out, -100);
      l[i] *= gain; r[i] *= gain;
    }
  }
}

/** The gain (dB) the multiband's compression gives a band at levelDb (before depth and band gain). */
export function compressionGainDb (levelDb: number, up: number, down: number): number {
  if (levelDb > -24) return -(levelDb + 24) * 0.9 * down;
  if (levelDb < -36) {
    const fade = clamp (0, 1, (levelDb + 78) / 12);
    return Math.min ((-36 - levelDb) * 0.6, 24) * up * fade;
  }
  return 0;
}

class Multiband implements FxProcessor {
  readonly latency = 0;
  private lowSplit: LinkwitzRiley; private highSplit: LinkwitzRiley; private lowAllpass: LinkwitzRiley;
  private env = [0, 0, 0];
  private lastLow = -1; private lastHigh = -1;
  private tmp: [number, number] = [0, 0];
  constructor (private sr: number) {
    this.lowSplit = new LinkwitzRiley (sr); this.highSplit = new LinkwitzRiley (sr); this.lowAllpass = new LinkwitzRiley (sr, 'allpass');
  }
  reset() { this.lowSplit.reset(); this.highSplit.reset(); this.lowAllpass.reset(); this.env = [0, 0, 0]; this.lastLow = this.lastHigh = -1; }
  process (l: Float32Array, r: Float32Array, from: number, n: number, p: Params) {
    const sr = this.sr;
    const safe = sr * 0.45;
    const lowHz = Math.min (p.lowSplit, safe);
    const highHz = Math.min (Math.max (p.highSplit, lowHz * 2), safe);
    if (Math.abs (lowHz - this.lastLow) > 0.01) { this.lowSplit.setCutoff (lowHz); this.lastLow = lowHz; }
    if (Math.abs (highHz - this.lastHigh) > 0.01) { this.highSplit.setCutoff (highHz); this.lowAllpass.setCutoff (highHz); this.lastHigh = highHz; }
    const attackMs = [47.8, 22.4, 13.5], releaseMs = [282, 282, 132];
    const timeScale = Math.pow (2, (p.time - 0.5) * 4);
    const attackCoef = attackMs.map (ms => coefFor (ms * timeScale * 0.001, sr));
    const releaseCoef = releaseMs.map (ms => coefFor (ms * timeScale * 0.001, sr));
    const bandGain = [p.lowGain, p.midGain, p.highGain].map (db => dbToGain (db, -24));
    const depth = p.depth, up = p.up, down = p.down;
    const input = dbToGain (p.input, -24), out = dbToGain (p.output, -24);
    const data = [l, r];
    const split = [[0, 0, 0], [0, 0, 0]], power = [0, 0, 0], mix = [1, 1, 1];
    const t = this.tmp;
    for (let i = from; i < from + n; ++i) {
      power[0] = power[1] = power[2] = 0;
      for (let c = 0; c < 2; ++c) {
        this.lowSplit.split (c, data[c][i] * input, t);
        let low = t[0];
        const rest = t[1];
        this.highSplit.split (c, rest, t);
        low = this.lowAllpass.process (c, low);
        const s = split[c];
        s[0] = low; s[1] = t[0]; s[2] = t[1];
        for (let b = 0; b < 3; ++b) power[b] = Math.max (power[b], s[b] * s[b]);
      }
      for (let b = 0; b < 3; ++b) {
        this.env[b] += (power[b] > this.env[b] ? attackCoef[b] : releaseCoef[b]) * (power[b] - this.env[b]);
        const levelDb = 10 * Math.log10 (this.env[b] + 1e-12);
        mix[b] = ((1 - depth) + depth * dbToGain (compressionGainDb (levelDb, up, down), -100)) * bandGain[b];
      }
      for (let c = 0; c < 2; ++c) data[c][i] = (split[c][0] * mix[0] + split[c][1] * mix[1] + split[c][2] * mix[2]) * out;
    }
  }
}

// ---------------------------------------------------------------- LFO in time with the song

export const lfoRateNames = ['Livre', '4 compassos', '2 compassos', '1 compasso', '1/2', '1/4', '1/8', '1/16', '1/32',
                             '1/4 tercina', '1/8 tercina', '1/16 tercina', '1/4 pontuada', '1/8 pontuada', '1/16 pontuada'];
export const lfoShapeNames = ['Seno', 'Triângulo', 'Serra ↑', 'Serra ↓', 'Quadrada', 'Aleatório'];

export function cycleBeats (rateIndex: number, beatsPerBar: number): number {
  const bar = Math.max (1, beatsPerBar);
  return [0, 4 * bar, 2 * bar, bar, 2, 1, 0.5, 0.25, 0.125, 2 / 3, 1 / 3, 1 / 6, 1.5, 0.75, 0.375][rateIndex] ?? 0;
}

const M64 = (1n << 64n) - 1n;
/** The random shape's value for a cycle (splitmix64, like the app). */
function randomForCycle (cycle: number): number {
  let z = (BigInt.asUintN (64, BigInt (cycle)) + 0x9e3779b97f4a7c15n) & M64;
  z = ((z ^ (z >> 30n)) * 0xbf58476d1ce4e5b9n) & M64;
  z = ((z ^ (z >> 27n)) * 0x94d049bb133111ebn) & M64;
  z ^= z >> 31n;
  return Math.fround (Number (z >> 11n) / 9007199254740992) * 2 - 1;
}

/** TempoLfo::shapeValue; random values are remembered per cycle. */
export class LfoShape {
  private cycle = NaN; private value = 0;
  value_ (shape: number, phase: number): number {
    const cycle = Math.floor (phase);
    const p = phase - cycle;
    switch (shape) {
      case 0: return Math.sin (TWO_PI * p);
      case 1: return p < 0.25 ? 4 * p : p < 0.75 ? 2 - 4 * p : 4 * p - 4;
      case 2: return 2 * p - 1;
      case 3: return 1 - 2 * p;
      case 4: return p < 0.5 ? 1 : -1;
      default:
        if (cycle !== this.cycle) { this.cycle = cycle; this.value = randomForCycle (cycle); }
        return this.value;
    }
  }
}

class TempoLfo {
  position = 0; step = 0;
  constructor (private sr: number) {}
  reset() { this.position = 0; this.step = 0; }
  startBlock (song: SongPosition, rateIndex: number, freeHz: number) {
    if (rateIndex <= 0) { this.step = Math.max (0, freeHz) / this.sr; return; }
    const cb = cycleBeats (rateIndex, song.beatsPerBar);
    this.step = Math.max (20, song.bpm) / 60 / cb / this.sr;
    if (song.playing) this.position = song.beat / cb;
  }
  next(): number {
    const p = this.position;
    this.position += this.step;
    if (this.position > 1e6) this.position -= 1e6;
    return p;
  }
}

class LoFi implements FxProcessor {
  readonly latency: number;
  private line: Float32Array[];
  private writePos = 0; private wowPhase = 0; private flutterPhase = 0; private holdPhase = 1;
  private held = [0, 0]; private tone = [[0, 0], [0, 0]]; private hissState = [0, 0]; private crackle = [0, 0];
  private drift = 0; private driftTarget = 0; private driftCountdown = 0;
  private random = new FastRandom (1234);
  constructor (private sr: number) {
    this.latency = Math.round (0.004 * sr);
    const size = nextPowerOfTwo (3 * this.latency + 8);
    this.line = [new Float32Array (size), new Float32Array (size)];
    this.reset();
  }
  reset() {
    this.line.forEach (x => x.fill (0));
    this.writePos = 0; this.wowPhase = this.flutterPhase = 0; this.holdPhase = 1;
    this.held = [0, 0]; this.hissState = [0, 0]; this.crackle = [0, 0]; this.tone = [[0, 0], [0, 0]];
    this.drift = this.driftTarget = 0; this.driftCountdown = 0;
    this.random.setSeed (1234);
  }
  process (l: Float32Array, r: Float32Array, from: number, n: number, p: Params) {
    const sr = this.sr, rnd = this.random;
    const bits = p.bits, crush = bits < 15.95, steps = Math.pow (2, bits - 1);
    const decimate = p.rate < 44000, holdStep = p.rate / sr;
    const wow = p.wow, flutter = p.flutter, hiss = p.hiss * 0.03;
    const crackleAmount = p.crackle;
    const crackleChance = Math.fround (crackleAmount * 30 / sr);
    const driveAmount = p.drive, drive = 1 + 3 * driveAmount;
    const toneOn = p.tone < 0.999;
    const toneCoef = coefFor (1 / (TWO_PI * 1000 * Math.pow (20, p.tone)), sr);
    const mix = p.mix, out = dbToGain (p.output, -24);
    const crackleFade = 1 - coefFor (0.0002, sr);
    const hissSmooth = coefFor (1 / (TWO_PI * 6000), sr);
    const size = this.line[0].length, mask = size - 1;
    const wowStep = 0.55 / sr, flutterStep = 7.3 / sr;
    const maxWow = 0.002 * sr, maxFlutter = 0.00025 * sr;
    const driftStep = 1 / (0.3 * sr);
    const data = [l, r];
    const lat = this.latency;

    for (let i = from; i < from + n; ++i) {
      if (--this.driftCountdown <= 0) {
        this.driftTarget = rnd.nextFloat() * 2 - 1;
        this.driftCountdown = Math.trunc ((0.3 + 0.5 * rnd.nextDouble()) * sr);
      }
      this.drift += clamp (-driftStep, driftStep, this.driftTarget - this.drift);
      this.wowPhase += wowStep;
      this.flutterPhase += flutterStep;
      if (this.wowPhase >= 1) this.wowPhase -= 1;
      if (this.flutterPhase >= 1) this.flutterPhase -= 1;
      const wobble = wow * maxWow * (0.7 * Math.sin (TWO_PI * this.wowPhase) + 0.3 * this.drift)
                   + flutter * maxFlutter * Math.sin (TWO_PI * this.flutterPhase);
      const delay = lat + wobble;
      const whole = Math.floor (delay);
      const frac = delay - whole;

      let takeNew = true;
      if (decimate) {
        this.holdPhase += holdStep;
        takeNew = this.holdPhase >= 1;
        if (takeNew) this.holdPhase -= 1;
      }
      const click = crackleChance > 0 && rnd.nextFloat() < crackleChance;
      let clickAmp = 0;
      if (click) {
        const a = 0.05 + 0.25 * rnd.nextFloat();
        clickAmp = a * crackleAmount * (rnd.nextBool() ? 1 : -1);
      }
      const clickPan = rnd.nextFloat();

      const w = this.writePos;
      for (let c = 0; c < 2; ++c) {
        const line = this.line[c];
        line[w] = data[c][i];
        const y0 = line[(w - (whole - 1)) & mask], y1 = line[(w - whole) & mask], y2 = line[(w - (whole + 1)) & mask], y3 = line[(w - (whole + 2)) & mask];
        const c1 = 0.5 * (y2 - y0);
        const c2 = y0 - 2.5 * y1 + 2 * y2 - 0.5 * y3;
        const c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
        let x = ((c3 * frac + c2) * frac + c1) * frac + y1;
        const dry = line[(w - lat) & mask];
        if (driveAmount > 0) x += driveAmount * (Math.tanh (drive * x) / drive - x);
        if (takeNew) this.held[c] = x;
        x = this.held[c];
        if (crush) x = Math.round (x * steps) / steps;
        if (hiss > 0) {
          const nz = rnd.nextFloat() * 2 - 1;
          this.hissState[c] += hissSmooth * (nz - this.hissState[c]);
          x += hiss * (nz - 0.5 * this.hissState[c]);
        }
        this.crackle[c] = this.crackle[c] * crackleFade + clickAmp * (c === 0 ? 1 - 0.6 * clickPan : 0.4 + 0.6 * clickPan);
        x += this.crackle[c];
        if (toneOn) {
          const t = this.tone[c];
          t[0] += toneCoef * (x - t[0]);
          t[1] += toneCoef * (t[0] - t[1]);
          x = t[1];
        }
        data[c][i] = (dry + mix * (x - dry)) * out;
      }
      this.writePos = (w + 1) & mask;
    }
  }
}

class AutoFilter implements FxProcessor {
  readonly latency = 0;
  private lfo: TempoLfo; private shape = new LfoShape();
  private filter: SvfTpt;
  private envelope = 0;
  constructor (private sr: number) { this.lfo = new TempoLfo (sr); this.filter = new SvfTpt (sr); }
  reset() { this.filter.reset(); this.lfo.reset(); this.envelope = 0; }
  process (l: Float32Array, r: Float32Array, from: number, n: number, p: Params, song: SongPosition) {
    const sr = this.sr;
    this.filter.type = (['lowpass', 'highpass', 'bandpass'] as const)[choice (p.type, 2)];
    this.filter.setResonance (0.5 * Math.pow (30, p.resonance));
    const shape = choice (p.shape, 5);
    this.lfo.startBlock (song, choice (p.rate, lfoRateNames.length - 1), p.hz);
    const cutoff = p.cutoff, swing = p.depth * 3, envAmount = p.envelope * 4, phase = p.phase, mix = p.mix;
    const envUp = coefFor (0.005, sr), envDown = coefFor (0.12, sr);
    const maxHz = sr * 0.45;
    for (let i = 0; i < n; ++i) {
      const k = from + i;
      const pos = this.lfo.next() + phase;
      const x = Math.max (Math.abs (l[k]), Math.abs (r[k]));
      this.envelope += (x > this.envelope ? envUp : envDown) * (x - this.envelope);
      if ((i & 15) === 0) {
        const v = this.shape.value_ (shape, pos);
        const level = clamp (0, 1, (gainToDb (this.envelope, -100) + 48) / 48);
        this.filter.setCutoff (clamp (20, maxHz, cutoff * Math.pow (2, v * swing + level * envAmount)));
      }
      const a = l[k], b = r[k];
      l[k] = a + mix * (this.filter.process (0, a) - a);
      r[k] = b + mix * (this.filter.process (1, b) - b);
    }
    this.filter.snapToZero();
  }
}

class AutoPan implements FxProcessor {
  readonly latency = 0;
  private lfo: TempoLfo; private shapes = [new LfoShape(), new LfoShape()];
  private gains = [1, 1];
  constructor (private sr: number) { this.lfo = new TempoLfo (sr); }
  reset() { this.lfo.reset(); this.gains = [1, 1]; }
  process (l: Float32Array, r: Float32Array, from: number, n: number, p: Params, song: SongPosition) {
    const tremolo = choice (p.mode, 1) === 1;
    const shape = choice (p.shape, 5);
    this.lfo.startBlock (song, choice (p.rate, lfoRateNames.length - 1), p.hz);
    const depth = p.depth, phase = p.phase;
    const smooth = coefFor (0.001, this.sr);
    const data = [l, r];
    for (let i = from; i < from + n; ++i) {
      const pos = this.lfo.next() + phase;
      for (let c = 0; c < 2; ++c) {
        const ph = c === 1 && !tremolo ? pos + 0.5 : pos;
        const u = 0.5 + 0.5 * this.shapes[c].value_ (shape, ph);
        this.gains[c] += smooth * ((1 - depth * u) - this.gains[c]);
        data[c][i] *= this.gains[c];
      }
    }
  }
}

/** The vocoder's biquads (RBJ band-pass and high-pass, in float like the app). */
class Biquad {
  b0 = 0; b1 = 0; b2 = 0; a1 = 0; a2 = 0; z1 = 0; z2 = 0;
  setBandpass (hz: number, q: number, rate: number) {
    const w = TWO_PI * hz / rate, alpha = Math.sin (w) / (2 * q), a0 = 1 + alpha;
    this.b0 = Math.fround (alpha / a0); this.b1 = 0; this.b2 = Math.fround (-alpha / a0);
    this.a1 = Math.fround (-2 * Math.cos (w) / a0); this.a2 = Math.fround ((1 - alpha) / a0);
  }
  setHighpass (hz: number, q: number, rate: number) {
    const w = TWO_PI * hz / rate, alpha = Math.sin (w) / (2 * q), cw = Math.cos (w), a0 = 1 + alpha;
    this.b0 = Math.fround ((1 + cw) * 0.5 / a0); this.b1 = Math.fround (-(1 + cw) / a0); this.b2 = this.b0;
    this.a1 = Math.fround (-2 * cw / a0); this.a2 = Math.fround ((1 - alpha) / a0);
  }
  process (x: number): number {
    const y = this.b0 * x + this.z1;
    this.z1 = this.b1 * x - this.a1 * y + this.z2;
    this.z2 = this.b2 * x - this.a2 * y;
    return y;
  }
  clear() { this.z1 = this.z2 = 0; }
}

export const vocoderBands = 20;
export const vocoderBandHz = (band: number) => 100 * Math.pow (80, band / (vocoderBands - 1));
const midiHz = (note: number) => 440 * Math.pow (2, (note - 69) / 12);

class Vocoder implements FxProcessor {
  readonly latency = 0;
  private bands = Array.from ({ length: vocoderBands }, () => ({ voice: [new Biquad(), new Biquad()], carrier: [new Biquad(), new Biquad()], voiceEnv: 0, carrierEnv: 0 }));
  private sib = [new Biquad(), new Biquad()];
  private sawPhase = 0; private lastFormant = -100;
  private noise = new FastRandom (77);
  constructor (private sr: number, formant: number) {
    const top = sr * 0.45;
    this.bands.forEach ((b, i) => b.voice.forEach (f => f.setBandpass (Math.min (top, vocoderBandHz (i)), 3, sr)));
    this.setCarrierBands (formant);
    this.sib.forEach (f => f.setHighpass (Math.min (top, 5000), 0.707, sr));
  }
  private setCarrierBands (formant: number) {
    const shift = Math.pow (2, formant), top = this.sr * 0.45;
    this.bands.forEach ((b, i) => b.carrier.forEach (f => f.setBandpass (Math.min (top, Math.fround (vocoderBandHz (i)) * shift), 3, this.sr)));
    this.lastFormant = formant;
  }
  reset() {
    for (const b of this.bands) { b.voice.forEach (f => f.clear()); b.carrier.forEach (f => f.clear()); b.voiceEnv = b.carrierEnv = 0; }
    this.sib.forEach (f => f.clear());
    this.sawPhase = 0;
    this.noise.setSeed (77);
  }
  process (l: Float32Array, r: Float32Array, from: number, n: number, p: Params, _song: SongPosition, side: Float32Array | null) {
    const sr = this.sr;
    let carrier = clamp (0, 2, roundToInt (p.carrier));
    if (carrier === 0 && !side) carrier = 1;   // no sidechain wired in: the sawtooth
    if (Math.abs (p.formant - this.lastFormant) > 0.001) this.setCarrierBands (p.formant);
    const attack = coefFor (p.attack * 0.001, sr), release = coefFor (p.release * 0.001, sr);
    const carrierAttack = coefFor (0.005, sr), carrierRelease = coefFor (0.05, sr);
    const sawStep = midiHz (roundToInt (p.note)) / sr;
    const sib = p.sibilance, mix = p.mix, out = dbToGain (p.output, -24);
    const makeup = 1.7, carrierFloor = 1e-4;
    for (let i = from; i < from + n; ++i) {
      const voice = 0.5 * (l[i] + r[i]);
      let c = 0;
      if (carrier === 0) c = side![i];
      else if (carrier === 2) c = this.noise.nextFloat() * 2 - 1;
      else {
        this.sawPhase += sawStep;
        if (this.sawPhase >= 1) this.sawPhase -= 1;
        const t = this.sawPhase, dt = sawStep;
        c = 2 * t - 1;
        if (t < dt) { const x = t / dt; c -= x + x - x * x - 1; }
        else if (t > 1 - dt) { const x = (t - 1) / dt; c -= x * x + x + x + 1; }
        c *= 0.5;
      }
      let wet = 0;
      for (const b of this.bands) {
        const v = b.voice[1].process (b.voice[0].process (voice));
        const av = Math.abs (v);
        b.voiceEnv += (av > b.voiceEnv ? attack : release) * (av - b.voiceEnv);
        const cy = b.carrier[1].process (b.carrier[0].process (c));
        const ac = Math.abs (cy);
        b.carrierEnv += (ac > b.carrierEnv ? carrierAttack : carrierRelease) * (ac - b.carrierEnv);
        wet += cy * b.voiceEnv / Math.max (b.carrierEnv, carrierFloor);
      }
      wet = wet * makeup + sib * this.sib[1].process (this.sib[0].process (voice));
      l[i] = (l[i] + mix * (wet - l[i])) * out;
      r[i] = (r[i] + mix * (wet - r[i])) * out;
    }
    for (const b of this.bands) { if (Math.abs (b.voiceEnv) < 1e-8) b.voiceEnv = 0; if (Math.abs (b.carrierEnv) < 1e-8) b.carrierEnv = 0; }
  }
}

/** The effects the worklet runs (the convolution reverb is made of the browser's own nodes). */
export function makeProcessor (type: string, sampleRate: number, p: Params): FxProcessor | null {
  switch (type) {
    case 'impUtility': return new Utility (sampleRate);
    case 'impTransient': return new Transient (sampleRate);
    case 'impMultiband': return new Multiband (sampleRate);
    case 'impLoFi': return new LoFi (sampleRate);
    case 'impAutoFilter': return new AutoFilter (sampleRate);
    case 'impAutoPan': return new AutoPan (sampleRate);
    case 'impVocoder': return new Vocoder (sampleRate, p.formant ?? 0);
    default: return null;
  }
}

/** Runs an effect over whole buffers in blocks (offline, tests). song(start) gives the position at a sample. */
export function runProcessor (fx: FxProcessor, l: Float32Array, r: Float32Array, p: Params, block: number,
                              song: (sample: number) => SongPosition, side: Float32Array | null = null) {
  for (let at = 0; at < l.length; at += block) fx.process (l, r, at, Math.min (block, l.length - at), p, song (at), side);
}

// ---------------------------------------------------------------- the convolution reverb's rooms

export const roomNames = ['Quarto', 'Estúdio', 'Sala', 'Hall', 'Igreja', 'Placa'];
export const roomRate = 48000;
export const defaultRoom = 2;

/** The impulse response of a built-in space at a rate (two channels, energy 1 per channel), as the app makes it. */
export function makeRoom (index: number, rate = roomRate): Float32Array[] {
  const rooms = [
    { rt60: 0.5, earlyMs: 10, taps: 8, highDecay: 0.45, lowDecay: 1.0, fadeInMs: 4 },
    { rt60: 0.9, earlyMs: 18, taps: 10, highDecay: 0.50, lowDecay: 1.10, fadeInMs: 8 },
    { rt60: 1.5, earlyMs: 30, taps: 12, highDecay: 0.55, lowDecay: 1.15, fadeInMs: 12 },
    { rt60: 2.6, earlyMs: 45, taps: 14, highDecay: 0.50, lowDecay: 1.20, fadeInMs: 20 },
    { rt60: 4.5, earlyMs: 70, taps: 16, highDecay: 0.45, lowDecay: 1.25, fadeInMs: 30 },
    { rt60: 1.8, earlyMs: 0, taps: 0, highDecay: 0.85, lowDecay: 0.90, fadeInMs: 1 },
  ];
  const i = clamp (0, rooms.length - 1, index);
  const room = rooms[i];
  const length = Math.trunc (Math.min (room.rt60 * 1.2, 6) * rate);
  const f = Math.fround;
  const decay = (seconds: number) => f (Math.exp (-6.907755 / (seconds * rate)));
  const lowStep = decay (room.rt60 * room.lowDecay), midStep = decay (room.rt60), highStep = decay (room.rt60 * room.highDecay),
        fadeStep = decay (room.fadeInMs * 0.001 / 6.907755);
  const onePole = (cutoff: number) => f (1 - Math.exp (-TWO_PI * cutoff / rate));
  const lowCoef = onePole (400), highCoef = onePole (3500);
  const ir = [new Float32Array (length), new Float32Array (length)];
  for (let c = 0; c < 2; ++c) {
    const rnd = new FastRandom (1000 + i * 17 + c * 7919);
    const h = ir[c];
    let lowA = 0, lowB = 0, highA = 0, highB = 0, eLow = 1, eMid = 1, eHigh = 1, fade = 1;
    for (let k = 0; k < length; ++k) {
      const n = f (rnd.nextFloat() * 2 - 1);
      lowA = f (lowA + f (lowCoef * f (n - lowA)));
      lowB = f (lowB + f (lowCoef * f (lowA - lowB)));
      highA = f (highA + f (highCoef * f (n - highA)));
      highB = f (highB + f (highCoef * f (highA - highB)));
      const low = lowB, high = f (n - highB), mid = f (highB - lowB);
      h[k] = f (f (f (low * eLow) + f (mid * eMid)) + f (high * eHigh)) * f (1 - fade);
      eLow = f (eLow * lowStep); eMid = f (eMid * midStep); eHigh = f (eHigh * highStep); fade = f (fade * fadeStep);
    }
    for (let k = 0; k < room.taps; ++k) {
      const ms = 1 + rnd.nextDouble() * (room.earlyMs - 1);
      const at = Math.trunc (ms * 0.001 * rate);
      const a = 0.5 + 0.5 * rnd.nextFloat();
      const g = f (a * f (1 - 0.5 * f (ms / room.earlyMs)) * (rnd.nextBool() ? 3 : -3));
      if (at + 1 < length) { h[at] += g; h[at + 1] += 0.5 * g; }
    }
  }
  normaliseIr (ir);
  return ir;
}

/** Energy 1 per channel: white noise comes out of the reverb as loud as it went in. */
export function normaliseIr (ir: Float32Array[]): boolean {
  let energy = 0;
  for (const ch of ir) for (let k = 0; k < ch.length; ++k) energy += ch[k] * ch[k];
  if (energy <= 1e-12) return false;
  const g = Math.fround (1 / Math.sqrt (energy / 2));
  for (const ch of ir) for (let k = 0; k < ch.length; ++k) ch[k] *= g;
  return true;
}

/** An IR at another rate (linear interpolation; the app's convolution resamples it too). */
export function resampleIr (ir: Float32Array[], from: number, to: number): Float32Array[] {
  if (from === to) return ir;
  const length = Math.max (1, Math.round (ir[0].length * to / from));
  return ir.map (ch => {
    const out = new Float32Array (length);
    const ratio = from / to;
    for (let k = 0; k < length; ++k) {
      const x = k * ratio, i = Math.floor (x), t = x - i;
      out[k] = (ch[i] ?? 0) * (1 - t) + (ch[i + 1] ?? 0) * t;
    }
    return out;
  });
}

/** The convolution reverb as plain code (tests and the offline render check): mono in, pre-delay, the IR,
    low and high cut, width and mix, like ConvolutionReverbPlugin. Direct convolution: short inputs only. */
export function convolutionReference (l: Float32Array, r: Float32Array, ir: Float32Array[], sr: number, p: Params) {
  const n = l.length;
  const maxHz = sr * 0.45;
  const lowHz = Math.min (p.lowCut, maxHz), highHz = Math.min (p.highCut, maxHz);
  const useLow = lowHz > 20.5, useHigh = highHz < 19900 && highHz < maxHz;
  const lowCut = new SvfTpt (sr, 'highpass'), highCut = new SvfTpt (sr, 'lowpass');
  lowCut.setCutoff (Math.max (20, lowHz)); highCut.setCutoff (highHz);
  const predelay = Math.round (p.predelay * 0.001 * sr);
  const mono = new Float32Array (n);
  for (let i = predelay; i < n; ++i) mono[i] = 0.5 * (l[i - predelay] + r[i - predelay]);
  const wet = ir.map (h => {
    const y = new Float32Array (n);
    for (let i = 0; i < n; ++i) {
      if (mono[i] === 0) continue;
      const m = Math.min (h.length, n - i);
      for (let k = 0; k < m; ++k) y[i + k] += mono[i] * h[k];
    }
    return y;
  });
  for (let i = 0; i < n; ++i) {
    let a = wet[0][i], b = wet[1][i];
    if (useLow) { a = lowCut.process (0, a); b = lowCut.process (1, b); }
    if (useHigh) { a = highCut.process (0, a); b = highCut.process (1, b); }
    const mid = 0.5 * (a + b), side = 0.5 * (a - b) * p.width;
    l[i] += p.mix * (mid + side - l[i]);
    r[i] += p.mix * (mid - side - r[i]);
  }
}
