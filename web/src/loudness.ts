// Loudness as streaming services measure it (ITU-R BS.1770 / EBU R128, in LUFS), the master
// limiter and the tonal balance used by "Masterizar". Ports of src/model/Loudness.cpp,
// LimiterPlugin.cpp and Mastering.cpp. No DOM here: it also runs inside the audio worklet.

const toLufs = (energy: number) => (energy > 1e-12 ? -0.691 + 10 * Math.log10 (energy) : -100);
export const dbToGain = (db: number) => Math.pow (10, db / 20);
export const gainToDb = (g: number, floor = -100) => (g > 0 ? Math.max (floor, 20 * Math.log10 (g)) : floor);

class Biquad {
  b0 = 1; b1 = 0; b2 = 0; a1 = 0; a2 = 0;
  z1 = [0, 0]; z2 = [0, 0];
  process (ch: number, x: number) {
    const y = this.b0 * x + this.z1[ch];
    this.z1[ch] = this.b1 * x - this.a1 * y + this.z2[ch];
    this.z2[ch] = this.b2 * x - this.a2 * y;
    return y;
  }
  reset() { this.z1 = [0, 0]; this.z2 = [0, 0]; }
}

/** Momentary (400 ms), short-term (3 s) and integrated loudness with the standard gates, plus the sample peak. */
export class Meter {
  private shelf = new Biquad();
  private highPass = new Biquad();
  private stepLength = 4410;
  private inStep = 0;
  private stepEnergy = 0;
  private recent = new Float64Array (30);
  private recentPos = 0;
  private steps = 0;
  private binEnergy = new Float64Array (800);   // 400 ms blocks by loudness, 0.1 LU bins from -70 LUFS
  private binCount = new Int32Array (800);
  momentary = -100; shortTerm = -100; integrated = -100; peak = 0;

  constructor (sampleRate = 44100) { this.prepare (sampleRate); }

  prepare (sr: number) {
    {
      const f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
      const K = Math.tan (Math.PI * f0 / sr);
      const Vh = Math.pow (10, G / 20), Vb = Math.pow (Vh, 0.4996667741545416);
      const a0 = 1 + K / Q + K * K;
      Object.assign (this.shelf, { b0: (Vh + Vb * K / Q + K * K) / a0, b1: 2 * (K * K - Vh) / a0, b2: (Vh - Vb * K / Q + K * K) / a0,
                                   a1: 2 * (K * K - 1) / a0, a2: (1 - K / Q + K * K) / a0 });
    }
    {
      const f0 = 38.13547087602444, Q = 0.5003270373238773;
      const K = Math.tan (Math.PI * f0 / sr);
      const a0 = 1 + K / Q + K * K;
      Object.assign (this.highPass, { b0: 1, b1: -2, b2: 1, a1: 2 * (K * K - 1) / a0, a2: (1 - K / Q + K * K) / a0 });
    }
    this.stepLength = Math.max (1, Math.round (sr * 0.1));
    this.reset();
  }

  reset() {
    this.shelf.reset(); this.highPass.reset();
    this.inStep = 0; this.stepEnergy = 0;
    this.recent.fill (0); this.recentPos = 0; this.steps = 0;
    this.binEnergy.fill (0); this.binCount.fill (0);
    this.momentary = this.shortTerm = this.integrated = -100;
    this.peak = 0;
  }

  get peakDb() { return gainToDb (this.peak); }
  get secondsMeasured() { return this.steps * 0.1; }

  /** right may be null for mono. */
  process (left: Float32Array, right: Float32Array | null, from = 0, to = left.length) {
    for (let i = from; i < to; ++i) {
      const l = left[i];
      this.peak = Math.max (this.peak, Math.abs (l));
      const kl = this.highPass.process (0, this.shelf.process (0, l));
      this.stepEnergy += kl * kl;
      if (right) {
        const r = right[i];
        this.peak = Math.max (this.peak, Math.abs (r));
        const kr = this.highPass.process (1, this.shelf.process (1, r));
        this.stepEnergy += kr * kr;
      }
      if (++this.inStep >= this.stepLength) this.endOfStep();
    }
  }

  private average (count: number) {
    count = Math.min (count, this.steps);
    let sum = 0;
    for (let k = 1; k <= count; ++k) sum += this.recent[(this.recentPos - k + 30) % 30];
    return count > 0 ? sum / count : 0;
  }

  private endOfStep() {
    this.recent[this.recentPos] = this.stepEnergy / this.stepLength;
    this.recentPos = (this.recentPos + 1) % 30;
    this.stepEnergy = 0;
    this.inStep = 0;
    ++this.steps;
    const block = this.average (4);
    this.momentary = toLufs (block);
    this.shortTerm = toLufs (this.average (30));
    if (this.steps >= 4) {
      const l = toLufs (block);
      if (l >= -70) {
        const bin = Math.max (0, Math.min (799, Math.floor ((l + 70) * 10)));
        this.binEnergy[bin] += block;
        ++this.binCount[bin];
        this.updateIntegrated();
      }
    }
  }

  private updateIntegrated() {
    let e = 0, n = 0;
    for (let b = 0; b < 800; ++b) { e += this.binEnergy[b]; n += this.binCount[b]; }
    if (n === 0) { this.integrated = -100; return; }
    const relativeGate = toLufs (e / n) - 10;
    const first = Math.max (0, Math.min (800, Math.ceil ((relativeGate + 70) * 10)));
    e = 0; n = 0;
    for (let b = first; b < 800; ++b) { e += this.binEnergy[b]; n += this.binCount[b]; }
    this.integrated = n > 0 ? toLufs (e / n) : -100;
  }
}

export type Channels = Float32Array[];

/** Integrated loudness of a whole render (LUFS, -100 when silent). */
export function measureIntegrated (chans: Channels, sampleRate: number): number {
  if (!chans.length) return -100;
  const m = new Meter (sampleRate);
  m.process (chans[0], chans[1] ?? null);
  return m.integrated;
}

export function measurePeakDb (chans: Channels): number {
  let p = 0;
  for (const c of chans) for (let i = 0; i < c.length; ++i) p = Math.max (p, Math.abs (c[i]));
  return gainToDb (p);
}

/** Where to aim: streaming services normalise to these levels. */
export interface Target { name: string; lufs: number; ceilingDb: number }
export const targets: Target[] = [
  { name: 'Spotify, YouTube, Deezer (-14 LUFS)', lufs: -14, ceilingDb: -1 },
  { name: 'Apple Music (-16 LUFS)', lufs: -16, ceilingDb: -1 },
  { name: 'Forte: clube, SoundCloud (-9 LUFS)', lufs: -9, ceilingDb: -0.5 },
  { name: 'Podcast (-16 LUFS)', lufs: -16, ceilingDb: -1.5 },
];
export const targetFor = (lufs: number | undefined) => targets.find (t => t.lufs === lufs) ?? targets[0];

// ---------------------------------------------------------------- limiter

/** The master limiter: input gain, a 1.5 ms look-ahead brickwall at the ceiling, smooth release. */
export class Limiter {
  gainDb = 0;
  ceilingDb = -0.3;
  releaseMs = 100;
  gainReductionDb = 0;
  private lookahead: number;
  private window: number;
  private delay: Float32Array[];
  // The lowest gain over the last `window` samples, as a queue of (sample, gain) with rising gains
  private queueAt: Float64Array; private queueGain: Float32Array;
  private head = 0; private tail = 0; private sample = 0;
  private smoothing: Float64Array;
  private smoothPos = 0; private delayPos = 0;
  private smoothSum = 0;
  private released = 1;

  constructor (private sampleRate = 44100) {
    this.lookahead = Math.max (1, Math.round (0.0015 * sampleRate));
    this.window = this.lookahead * 2;
    this.delay = [new Float32Array (this.lookahead), new Float32Array (this.lookahead)];
    this.queueAt = new Float64Array (this.window + 1);
    this.queueGain = new Float32Array (this.window + 1);
    this.smoothing = new Float64Array (this.lookahead).fill (1);
    this.smoothSum = this.lookahead;
  }

  get latency() { return this.lookahead; }

  /** In place; right may be null for mono. */
  process (left: Float32Array, right: Float32Array | null, from = 0, to = left.length) {
    const inGain = dbToGain (this.gainDb), ceiling = dbToGain (this.ceilingDb);
    const releaseCoef = 1 - Math.exp (-1 / (0.001 * this.releaseMs * this.sampleRate));
    const sm = this.smoothing, qa = this.queueAt, qg = this.queueGain, size = qa.length;
    let lowest = 1;
    for (let i = from; i < to; ++i) {
      const l = left[i] * inGain, r = right ? right[i] * inGain : 0;
      const peak = Math.max (Math.abs (l), Math.abs (r));
      const want = peak > ceiling ? ceiling / peak : 1;
      // Same as the app's scan of the whole window, in constant time
      const now = this.sample++;
      while (this.tail !== this.head && qg[(this.tail - 1 + size) % size] >= want) this.tail = (this.tail - 1 + size) % size;
      qa[this.tail] = now; qg[this.tail] = want; this.tail = (this.tail + 1) % size;
      while (qa[this.head] <= now - this.window) this.head = (this.head + 1) % size;
      const held = qg[this.head];
      this.released = Math.min (held, this.released + (1 - this.released) * releaseCoef);
      this.smoothSum += this.released - sm[this.smoothPos];
      sm[this.smoothPos] = this.released;
      this.smoothPos = (this.smoothPos + 1) % sm.length;
      if (this.smoothPos === 0) { this.smoothSum = 0; for (let k = 0; k < sm.length; ++k) this.smoothSum += sm[k]; }
      const gain = Math.max (0, Math.min (1, this.smoothSum / sm.length));
      lowest = Math.min (lowest, gain);
      const dl = this.delay[0][this.delayPos], dr = this.delay[1][this.delayPos];
      this.delay[0][this.delayPos] = l;
      this.delay[1][this.delayPos] = r;
      this.delayPos = (this.delayPos + 1) % this.lookahead;
      left[i] = Math.max (-ceiling, Math.min (ceiling, dl * gain));
      if (right) right[i] = Math.max (-ceiling, Math.min (ceiling, dr * gain));
    }
    this.gainReductionDb = gainToDb (lowest);
  }
}

// ---------------------------------------------------------------- tonal balance

/** RBJ/JUCE second-order low or high pass (Q = 1/√2). */
function pass (type: 'low' | 'high', sr: number, freq: number): Biquad {
  const t = Math.tan (Math.PI * freq / sr);
  const n = type === 'low' ? 1 / t : t, nsq = n * n, c1 = 1 / (1 + Math.SQRT2 * n + nsq);
  const f = new Biquad();
  if (type === 'low') Object.assign (f, { b0: c1, b1: 2 * c1, b2: c1, a1: 2 * c1 * (1 - nsq), a2: c1 * (1 - Math.SQRT2 * n + nsq) });
  else Object.assign (f, { b0: c1, b1: -2 * c1, b2: c1, a1: 2 * c1 * (nsq - 1), a2: c1 * (1 - Math.SQRT2 * n + nsq) });
  return f;
}

/** Energy below 150 Hz and above 6 kHz relative to the middle (150 Hz - 4 kHz), in dB. */
export function measureBalance (chans: Channels, sr: number): { lowDb: number; highDb: number } {
  const lo1 = pass ('low', sr, 150), lo2 = pass ('low', sr, 150);
  const mh1 = pass ('high', sr, 150), mh2 = pass ('high', sr, 150), ml1 = pass ('low', sr, 4000), ml2 = pass ('low', sr, 4000);
  const hi1 = pass ('high', sr, 6000), hi2 = pass ('high', sr, 6000);
  let eLow = 0, eMid = 0, eHigh = 0;
  const n = chans[0]?.length ?? 0;
  for (let i = 0; i < n; ++i) {
    let x = 0;
    for (const c of chans) x += c[i];
    x /= Math.max (1, chans.length);
    const l = lo2.process (0, lo1.process (0, x));
    const m = ml2.process (0, ml1.process (0, mh2.process (0, mh1.process (0, x))));
    const h = hi2.process (0, hi1.process (0, x));
    eLow += l * l; eMid += m * m; eHigh += h * h;
  }
  const ratio = (e: number) => (eMid > 1e-12 && e > 1e-12 ? 10 * Math.log10 (e / eMid) : 0);
  return { lowDb: ratio (eLow), highDb: ratio (eHigh) };
}

/** The gentle EQ "Masterizar" picks from the balance (at most 3 dB each way). */
export function masteringShelves (balance: { lowDb: number; highDb: number }) {
  const clamp = (v: number) => Math.max (-3, Math.min (3, v));
  return { lowShelfDb: clamp ((-1 - balance.lowDb) * 0.4), highShelfDb: clamp ((-12 - balance.highDb) * 0.4) };
}
