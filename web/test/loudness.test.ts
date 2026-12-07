import { describe, expect, it } from 'vitest';
import { Limiter, Meter, dbToGain, measureBalance, measureIntegrated, measurePeakDb, targets } from '../src/loudness';
import { MasterChain, applyMaster } from '../src/master';
import { defaultMaster } from '../src/project';

const sr = 44100;
const sine = (hz: number, seconds: number, amp: number) => Float32Array.from ({ length: Math.round (seconds * sr) }, (_, i) => amp * Math.sin (2 * Math.PI * hz * i / sr));

describe ('loudness (LUFS)', () => {
  it ('seno de 1 kHz a -23 dBFS nos dois canais mede -23 LUFS', () => {
    const s = sine (1000, 10, dbToGain (-23));
    expect (measureIntegrated ([s, s], sr)).toBeCloseTo (-23, 1);
  });

  it ('silêncio, pico e medidor ao vivo', () => {
    expect (measureIntegrated ([new Float32Array (sr * 2)], sr)).toBe (-100);
    const s = sine (440, 4, 0.5);
    expect (measurePeakDb ([s])).toBeCloseTo (-6.02, 1);
    const m = new Meter (sr);
    m.process (s, s);
    expect (m.momentary).toBeGreaterThan (-15);
    expect (m.secondsMeasured).toBeCloseTo (4, 1);
  });

  it ('metas do Spotify, Apple, clube e podcast', () => {
    expect (targets.map (t => t.lufs)).toEqual ([-14, -16, -9, -16]);
  });
});

describe ('limiter do master', () => {
  /** The app's own algorithm: scan the whole window each sample. */
  function naive (left: Float32Array, right: Float32Array, gainDb: number, ceilingDb: number) {
    const look = Math.round (0.0015 * sr), win = look * 2;
    const wanted = new Float32Array (win).fill (1), smooth = new Float64Array (look).fill (1), delay = [new Float32Array (look), new Float32Array (look)];
    let wp = 0, sp = 0, dp = 0, sum = look, released = 1;
    const inGain = dbToGain (gainDb), ceiling = dbToGain (ceilingDb), rel = 1 - Math.exp (-1 / (0.1 * sr));
    for (let i = 0; i < left.length; ++i) {
      const l = left[i] * inGain, r = right[i] * inGain, peak = Math.max (Math.abs (l), Math.abs (r));
      wanted[wp] = peak > ceiling ? ceiling / peak : 1; wp = (wp + 1) % win;
      let held = 1; for (const w of wanted) held = Math.min (held, w);
      released = Math.min (held, released + (1 - released) * rel);
      sum += released - smooth[sp]; smooth[sp] = released; sp = (sp + 1) % look;
      if (sp === 0) { sum = 0; for (const v of smooth) sum += v; }
      const g = Math.max (0, Math.min (1, sum / look));
      const dl = delay[0][dp], dr = delay[1][dp]; delay[0][dp] = l; delay[1][dp] = r; dp = (dp + 1) % look;
      left[i] = Math.max (-ceiling, Math.min (ceiling, dl * g)); right[i] = Math.max (-ceiling, Math.min (ceiling, dr * g));
    }
  }

  it ('igual ao do app e nunca passa do teto', () => {
    let seed = 7;
    const rnd = () => ((seed = (Math.imul (seed, 1664525) + 1013904223) | 0) >>> 0) / 2 ** 32 - 0.5;
    const n = sr * 2;
    const l = Float32Array.from ({ length: n }, (_, i) => rnd() * (1 + Math.sin (i / 3000)) * 1.5);
    const r = Float32Array.from ({ length: n }, () => rnd());
    const a = [Float32Array.from (l), Float32Array.from (r)], b = [Float32Array.from (l), Float32Array.from (r)];
    const lim = new Limiter (sr);
    lim.gainDb = 6; lim.ceilingDb = -1;
    for (let i = 0; i < n; i += 128) lim.process (a[0], a[1], i, Math.min (n, i + 128));
    naive (b[0], b[1], 6, -1);
    let worst = 0;
    for (let i = 0; i < n; ++i) worst = Math.max (worst, Math.abs (a[0][i] - b[0][i]), Math.abs (a[1][i] - b[1][i]));
    expect (worst).toBeLessThan (1e-5);
    expect (measurePeakDb (a)).toBeLessThanOrEqual (-1 + 1e-4);
  });
});

describe ('Masterizar', () => {
  it ('graves e agudos medidos e a cadeia sem estourar', () => {
    const low = sine (60, 3, 0.4), mid = sine (1000, 3, 0.1);
    const mix = low.map ((v, i) => v + mid[i]);
    const b = measureBalance ([mix, mix], sr);
    expect (b.lowDb).toBeGreaterThan (5);
    const chain = new MasterChain (sr, { ...defaultMaster(), mastered: true, lowShelfDb: -3, highShelfDb: 2, compThresholdDb: -20, limiterGainDb: 8, ceilingDb: -1 });
    const l = Float32Array.from (mix), r = Float32Array.from (mix);
    chain.process (l, r);
    for (const v of l) if (!Number.isFinite (v)) throw new Error ('NaN');
    expect (measurePeakDb ([l, r])).toBeLessThanOrEqual (-1 + 1e-4);
    expect (chain.meter.integrated).toBeGreaterThan (measureIntegrated ([mix, mix], sr));
    const out = applyMaster ([mix, mix], sr, defaultMaster());
    expect (measurePeakDb (out)).toBeLessThanOrEqual (-0.3 + 1e-4);
  });
});
