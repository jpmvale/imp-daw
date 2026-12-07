import { describe, expect, it } from 'vitest';
import { SynthCore, granularSoundOf, levelFor, makeWavetable } from '../src/synth-dsp';
import { granularPresets, newSynth, synthFromPreset, toNormalised, fromNormalised, wavetablePresets, wavetables, paramDef } from '../src/synths';
import { makeInstrument } from '../src/dsp';

const sr = 44100;

function render (core: SynthCore, seconds: number) {
  const n = Math.round (seconds * sr), block = 128;
  const left = new Float32Array (n), right = new Float32Array (n);
  for (let i = 0; i < n; i += block) {
    const l = left.subarray (i, Math.min (n, i + block)), r = right.subarray (i, Math.min (n, i + block));
    core.process (l, r, i / sr);
  }
  return { left, right };
}

/** Frequency from upward zero crossings. */
function frequency (x: Float32Array, from: number, to: number) {
  let first = -1, last = -1, count = 0;
  for (let i = from + 1; i < to; ++i)
    if (x[i - 1] <= 0 && x[i] > 0) { if (first < 0) first = i; last = i; ++count; }
  return (count - 1) * sr / (last - first);
}

const rms = (x: Float32Array, from = 0, to = x.length) => { let s = 0; for (let i = from; i < to; ++i) s += x[i] * x[i]; return Math.sqrt (s / (to - from)); };

describe ('wavetables do app', () => {
  it ('as 8 tabelas, 32 quadros, pico 1', () => {
    for (const w of wavetables) {
      const t = makeWavetable (w.id)!;
      expect (t.frames, w.id).toBe (32);
      let peak = 0;
      for (let i = 0; i < 2048; ++i) peak = Math.max (peak, Math.abs (t.data[i]));
      expect (peak, w.id).toBeCloseTo (1, 3);
    }
  });

  it ('nível por oitava: agudos sem aliasing', () => {
    for (const hz of [27.5, 110, 440, 1760, 7040]) {
      const top = (1024 >> levelFor (hz * 1.03 / sr)) * hz;   // the highest harmonic kept
      expect (top, `${hz} Hz`).toBeLessThan (sr / 2);
      expect (top * 2.2, `${hz} Hz`).toBeGreaterThan (sr / 4);   // and not much darker than it can be
    }
  });

  it ('seno do Básico toca a nota certa, com o envelope do app', () => {
    const core = new SynthCore (sr, 'wavetable');
    const s = newSynth ('wavetable');
    core.p = { ...s.p };
    core.tables = [makeWavetable ('basico'), makeWavetable ('vogais')];
    core.add ([{ t: 0, type: 'on', id: 1, note: 69, vel: 127 }, { t: 0.5, type: 'off', id: 1 }]);
    const { left } = render (core, 1.2);
    expect (frequency (left, 4410, 17640)).toBeCloseTo (440, 0);
    // sine at 0.8 x 0.5 gain x sustain 0.8, panned centre (sqrt2 x cos(pi/4) = 1)
    expect (rms (left, 17640, 21000) * Math.SQRT2).toBeCloseTo (0.8 * 0.5 * 0.8, 2);
    expect (rms (left, sr, sr + 2000)).toBeLessThan (1e-4);   // released (250 ms)
  });

  it ('presets: supersaw abre, wobble é mono com glide, MPE dobra a nota', () => {
    const saw = synthFromPreset ('wavetable', 1);
    expect ([saw.p.unison, saw.p.detune, saw.preset]).toEqual ([7, 0.45, 'Supersaw']);
    const wobble = synthFromPreset ('wavetable', 3);
    expect ([wobble.voiceMode, wobble.tableA, wobble.p.glide]).toEqual ([1, 'ressonancia', 30]);
    expect (wavetablePresets.length).toBe (9);

    const core = new SynthCore (sr, 'wavetable');
    core.p = { ...newSynth ('wavetable').p };
    core.tables = [makeWavetable ('basico'), null];
    core.add ([{ t: 0, type: 'on', id: 7, note: 57, vel: 100 }, { t: 0.3, type: 'expr', id: 7, kind: 'bend', v: 12 }, { t: 0.8, type: 'off', id: 7 }]);
    const { left } = render (core, 0.7);
    expect (frequency (left, 2000, 12000)).toBeCloseTo (220, 0);
    expect (frequency (left, 15000, 28000)).toBeCloseTo (440, 0);
  });

  it ('mono com legato desliza sem reiniciar', () => {
    const core = new SynthCore (sr, 'wavetable');
    core.p = { ...newSynth ('wavetable').p, glide: 100 };
    core.voiceMode = 1;
    core.tables = [makeWavetable ('basico'), null];
    core.add ([{ t: 0, type: 'on', id: 1, note: 60, vel: 100 }, { t: 0.2, type: 'on', id: 2, note: 72, vel: 100 },
               { t: 0.25, type: 'off', id: 1 }, { t: 0.6, type: 'off', id: 2 }]);
    const { left } = render (core, 0.6);
    expect (core.activeVoices).toBe (1);
    expect (frequency (left, 0.4 * sr, 0.55 * sr)).toBeCloseTo (523.25, 0);
  });
});

describe ('granular do app', () => {
  it ('nuvem de coral: grãos do som do coral na altura da nota', () => {
    const coral = makeInstrument ('coral');
    const snd = granularSoundOf (coral.zones, sr)!;
    expect (Math.abs (snd.root - 60)).toBeLessThanOrEqual (6);
    const core = new SynthCore (sr, 'granular');
    core.p = { ...synthFromPreset ('granular', 0).p };
    core.sound = snd;
    core.add ([{ t: 0, type: 'on', id: 1, note: 60, vel: 100 }, { t: 1.5, type: 'off', id: 1 }]);
    const { left, right } = render (core, 1.5);
    const level = rms (left, sr, 1.5 * sr);
    expect (level).toBeGreaterThan (0.01);
    expect (level).toBeLessThan (0.6);
    expect (Math.abs (rms (left, sr, 1.5 * sr) - rms (right, sr, 1.5 * sr)) / level).toBeLessThan (0.5);   // spread both ways
    expect (granularPresets.map (p => p.set.source)).toEqual (['coral', 'cordas', 'flauta', 'sinos', 'sax', 'orgao']);
  });
});

describe ('faixas dos knobs (como no JUCE)', () => {
  it ('corte com skew 0,25 e volta', () => {
    const d = paramDef ('wavetable', 'cutoff')!;
    expect (toNormalised (d, 20000)).toBe (1);
    expect (fromNormalised (d, toNormalised (d, 1000))).toBeCloseTo (1000, 3);
    expect (fromNormalised (d, 0.5)).toBeCloseTo (20 + 19980 * Math.pow (0.5, 4), 3);
  });
});
