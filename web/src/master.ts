// The master bus, sample by sample, the same live (in the audio worklet) and in exports:
// "Masterizar" shelves and glue compressor (ports of Tracktion's EQ and compressor), then the
// limiter that is always on, then the loudness meter.
import { Limiter, Meter, dbToGain } from './loudness';
import type { MasterSettings } from './project';

class Shelf {
  private b = [1, 0, 0]; private a = [0, 0];
  private z1 = [0, 0]; private z2 = [0, 0];
  constructor (high: boolean, sr: number, freq: number, q: number, gainDb: number) {
    const A = Math.sqrt (Math.max (0, dbToGain (gainDb)));
    const am1 = A - 1, ap1 = A + 1;
    const omega = 2 * Math.PI * Math.max (freq, 2) / sr;
    const cos = Math.cos (omega), beta = Math.sin (omega) * Math.sqrt (A) / q, am1cos = am1 * cos;
    const c = high
      ? [A * (ap1 + am1cos + beta), A * -2 * (am1 + ap1 * cos), A * (ap1 + am1cos - beta), ap1 - am1cos + beta, 2 * (am1 - ap1 * cos), ap1 - am1cos - beta]
      : [A * (ap1 - am1cos + beta), A * 2 * (am1 - ap1 * cos), A * (ap1 - am1cos - beta), ap1 + am1cos + beta, -2 * (am1 + ap1 * cos), ap1 + am1cos - beta];
    this.b = [c[0] / c[3], c[1] / c[3], c[2] / c[3]];
    this.a = [c[4] / c[3], c[5] / c[3]];
  }
  process (ch: number, x: number) {
    const y = this.b[0] * x + this.z1[ch];
    this.z1[ch] = this.b[1] * x - this.a[0] * y + this.z2[ch];
    this.z2[ch] = this.b[2] * x - this.a[1] * y;
    return y;
  }
}

/** Tracktion's compressor: smoothed peak detector, ratio applied to the level above the threshold. */
class GlueCompressor {
  private lastSamp = 0; private level = 0;
  private attack: number; private release: number;
  constructor (sr: number, public threshold: number, public ratio = 0.5, attackMs = 25, releaseMs = 150) {
    const logThreshold = Math.log10 (0.01);
    this.attack = Math.pow (10, logThreshold / (attackMs * sr / 1000));
    this.release = Math.pow (10, logThreshold / (releaseMs * sr / 1000));
  }
  gain (l: number, r: number) {
    const avg = this.lastSamp * 0.9 + Math.abs (l + r) * 0.05;
    this.lastSamp = avg;
    this.level = (this.level - avg) * (avg > this.threshold ? this.attack : this.release) + avg;
    return this.level > this.threshold ? (this.threshold + (this.level - this.threshold) * this.ratio) / this.level : 1;
  }
}

export class MasterChain {
  limiter: Limiter;
  meter: Meter;
  private low: Shelf | null = null;
  private high: Shelf | null = null;
  private comp: GlueCompressor | null = null;

  constructor (private sampleRate: number, settings?: MasterSettings) {
    this.limiter = new Limiter (sampleRate);
    this.meter = new Meter (sampleRate);
    if (settings) this.set (settings);
  }

  set (s: MasterSettings) {
    this.limiter.gainDb = s.limiterGainDb;
    this.limiter.ceilingDb = s.ceilingDb;
    if (s.mastered) {
      this.low = new Shelf (false, this.sampleRate, 90, 0.5, s.lowShelfDb);
      this.high = new Shelf (true, this.sampleRate, 11000, 0.5, s.highShelfDb);
      this.comp = new GlueCompressor (this.sampleRate, dbToGain (s.compThresholdDb));
    } else {
      this.low = this.high = null;
      this.comp = null;
    }
  }

  /** In place, a block of stereo samples. */
  process (left: Float32Array, right: Float32Array, from = 0, to = left.length, measure = true) {
    if (this.low && this.high && this.comp) {
      for (let i = from; i < to; ++i) {
        const l = this.high.process (0, this.low.process (0, left[i]));
        const r = this.high.process (1, this.low.process (1, right[i]));
        const g = this.comp.gain (l, r);
        left[i] = l * g;
        right[i] = r * g;
      }
    }
    this.limiter.process (left, right, from, to);
    if (measure) this.meter.process (left, right, from, to);
  }
}

/** The whole master on a rendered mix (exports, Masterizar). Returns new channels. */
export function applyMaster (chans: Float32Array[], sampleRate: number, settings: MasterSettings): Float32Array[] {
  const left = Float32Array.from (chans[0]), right = Float32Array.from (chans[1] ?? chans[0]);
  const chain = new MasterChain (sampleRate, settings);
  chain.process (left, right, 0, left.length, false);
  return [left, right];
}
