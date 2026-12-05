// Sound in the browser: a small subtractive synth (the same preset names as the desktop
// 4OSC presets) and a drum kit made from oscillators and noise, like the desktop kit.

export interface OscSpec { type: OscillatorType; octave: number; cents: number; gain: number }
export interface Preset {
  oscs: OscSpec[];
  filter: { type: BiquadFilterType; freq: number; q: number; env: number };   // env: Hz added at the attack
  amp: { a: number; d: number; s: number; r: number };
  gain: number;
}

const o = (type: OscillatorType, octave = 0, cents = 0, gain = 1): OscSpec => ({ type, octave, cents, gain });

export const presets: Record<string, Preset> = {
  'Básico':         { oscs: [o ('sawtooth')], filter: { type: 'lowpass', freq: 4000, q: 0.7, env: 0 }, amp: { a: 0.005, d: 0.2, s: 0.8, r: 0.2 }, gain: 0.25 },
  'Pad suave':      { oscs: [o ('sawtooth', 0, -7), o ('sawtooth', 0, 7), o ('triangle', -1, 0, 0.6)], filter: { type: 'lowpass', freq: 1400, q: 0.8, env: 600 }, amp: { a: 0.35, d: 0.6, s: 0.8, r: 0.9 }, gain: 0.16 },
  'Baixo':          { oscs: [o ('square', -1), o ('sawtooth', -1, 5, 0.7)], filter: { type: 'lowpass', freq: 500, q: 2, env: 900 }, amp: { a: 0.003, d: 0.25, s: 0.6, r: 0.08 }, gain: 0.28 },
  'Lead':           { oscs: [o ('sawtooth', 0, -5), o ('square', 0, 5, 0.6)], filter: { type: 'lowpass', freq: 2500, q: 3, env: 1500 }, amp: { a: 0.01, d: 0.15, s: 0.85, r: 0.15 }, gain: 0.2 },
  'Pluck':          { oscs: [o ('sawtooth'), o ('triangle', 1, 0, 0.4)], filter: { type: 'lowpass', freq: 600, q: 4, env: 4000 }, amp: { a: 0.002, d: 0.3, s: 0.0, r: 0.2 }, gain: 0.3 },
  'Órgão':          { oscs: [o ('sine'), o ('sine', 1, 0, 0.6), o ('sine', 2, 0, 0.35), o ('sine', -1, 0, 0.5)], filter: { type: 'lowpass', freq: 8000, q: 0.5, env: 0 }, amp: { a: 0.01, d: 0.05, s: 1, r: 0.08 }, gain: 0.18 },
  'Supersaw':       { oscs: [o ('sawtooth', 0, -18), o ('sawtooth', 0, -8), o ('sawtooth'), o ('sawtooth', 0, 8), o ('sawtooth', 0, 18)], filter: { type: 'lowpass', freq: 3500, q: 1, env: 1000 }, amp: { a: 0.01, d: 0.3, s: 0.8, r: 0.35 }, gain: 0.09 },
  'Piano elétrico': { oscs: [o ('sine'), o ('sine', 2, 3, 0.25), o ('triangle', 0, 0, 0.3)], filter: { type: 'lowpass', freq: 3000, q: 0.7, env: 1500 }, amp: { a: 0.003, d: 1.2, s: 0.25, r: 0.35 }, gain: 0.3 },
  'Sino':           { oscs: [o ('sine'), o ('sine', 2, 386, 0.5), o ('sine', 3, 0, 0.25)], filter: { type: 'lowpass', freq: 9000, q: 0.5, env: 0 }, amp: { a: 0.002, d: 2.0, s: 0.0, r: 1.2 }, gain: 0.25 },
  'Cordas':         { oscs: [o ('sawtooth', 0, -10), o ('sawtooth', 0, 10), o ('sawtooth', -1, 0, 0.5)], filter: { type: 'lowpass', freq: 2200, q: 0.6, env: 300 }, amp: { a: 0.45, d: 0.5, s: 0.85, r: 0.7 }, gain: 0.13 },
  'Sub grave':      { oscs: [o ('sine', -1), o ('triangle', -1, 0, 0.3)], filter: { type: 'lowpass', freq: 400, q: 0.7, env: 0 }, amp: { a: 0.005, d: 0.3, s: 0.9, r: 0.12 }, gain: 0.45 },
  'Acid':           { oscs: [o ('sawtooth', -1)], filter: { type: 'lowpass', freq: 350, q: 12, env: 2800 }, amp: { a: 0.003, d: 0.2, s: 0.5, r: 0.06 }, gain: 0.25 },
  'Metais':         { oscs: [o ('sawtooth', 0, -4), o ('sawtooth', 0, 4)], filter: { type: 'lowpass', freq: 900, q: 1.5, env: 2200 }, amp: { a: 0.05, d: 0.3, s: 0.8, r: 0.2 }, gain: 0.17 },
  'Pad escuro':     { oscs: [o ('sawtooth', 0, -9), o ('sawtooth', 0, 9), o ('sine', -1, 0, 0.7)], filter: { type: 'lowpass', freq: 600, q: 1.2, env: 250 }, amp: { a: 0.6, d: 0.8, s: 0.85, r: 1.2 }, gain: 0.16 },
};

export const presetNames = Object.keys (presets);

export const midiToHz = (n: number) => 440 * Math.pow (2, (n - 69) / 12);

/** One synth note, scheduled on any context (live or offline). */
export function playSynthNote (ctx: BaseAudioContext, out: AudioNode, presetName: string,
                               pitch: number, velocity: number, when: number, duration: number) {
  const p = presets[presetName] ?? presets['Pad suave'];
  const level = p.gain * Math.pow (velocity / 127, 1.5);
  const amp = ctx.createGain();
  const { a, d, s, r } = p.amp;
  const end = when + Math.max (duration, 0.01);
  amp.gain.setValueAtTime (0, when);
  amp.gain.linearRampToValueAtTime (level, when + a);
  amp.gain.setTargetAtTime (level * s, when + a, Math.max (0.001, d / 3));
  amp.gain.setTargetAtTime (0, end, Math.max (0.001, r / 4));

  const filter = ctx.createBiquadFilter();
  filter.type = p.filter.type;
  filter.Q.value = p.filter.q;
  filter.frequency.setValueAtTime (p.filter.freq + p.filter.env, when);
  filter.frequency.setTargetAtTime (p.filter.freq, when + a, Math.max (0.01, d / 2));
  filter.connect (amp).connect (out);

  const stopAt = end + r * 1.5 + 0.05;
  for (const spec of p.oscs) {
    const osc = ctx.createOscillator();
    osc.type = spec.type;
    osc.frequency.value = midiToHz (pitch + 12 * spec.octave);
    osc.detune.value = spec.cents;
    const g = ctx.createGain();
    g.gain.value = spec.gain;
    osc.connect (g).connect (filter);
    osc.start (when);
    osc.stop (stopAt);
  }
}

// ---------------------------------------------------------------- drums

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

function noiseHit (ctx: BaseAudioContext, out: AudioNode, when: number, level: number, decay: number,
                   type: BiquadFilterType, freq: number, q = 0.7) {
  const src = ctx.createBufferSource();
  src.buffer = noise (ctx);
  const f = ctx.createBiquadFilter();
  f.type = type; f.frequency.value = freq; f.Q.value = q;
  const g = ctx.createGain();
  g.gain.setValueAtTime (level, when);
  g.gain.setTargetAtTime (0, when + 0.002, decay / 4);
  src.connect (f).connect (g).connect (out);
  src.start (when, (when * 7.31) % 1.5);
  src.stop (when + decay * 1.5 + 0.05);
}

function toneHit (ctx: BaseAudioContext, out: AudioNode, when: number, level: number, decay: number,
                  type: OscillatorType, fromHz: number, toHz: number, sweep: number) {
  const osc = ctx.createOscillator();
  osc.type = type;
  osc.frequency.setValueAtTime (fromHz, when);
  osc.frequency.exponentialRampToValueAtTime (toHz, when + sweep);
  const g = ctx.createGain();
  g.gain.setValueAtTime (level, when);
  g.gain.setTargetAtTime (0, when + 0.003, decay / 4);
  osc.connect (g).connect (out);
  osc.start (when);
  osc.stop (when + decay * 1.5 + 0.05);
}

/** General MIDI drum notes: 36 kick, 37 rim, 38 snare, 39 clap, 42/46 hats, 45 tom, 49 crash. */
export function playDrum (ctx: BaseAudioContext, out: AudioNode, note: number, velocity: number, when: number) {
  const v = Math.pow (velocity / 127, 1.2);
  switch (note) {
    case 36: toneHit (ctx, out, when, 0.9 * v, 0.45, 'sine', 150, 45, 0.08); break;
    case 38: toneHit (ctx, out, when, 0.35 * v, 0.12, 'triangle', 220, 160, 0.05);
             noiseHit (ctx, out, when, 0.45 * v, 0.18, 'bandpass', 3000, 0.6); break;
    case 39: for (const dt of [0, 0.012, 0.024])
               noiseHit (ctx, out, when + dt, (dt === 0.024 ? 0.5 : 0.35) * v, dt === 0.024 ? 0.2 : 0.01, 'bandpass', 1500, 1.5);
             break;
    case 42: noiseHit (ctx, out, when, 0.3 * v, 0.05, 'highpass', 7000); break;
    case 46: noiseHit (ctx, out, when, 0.28 * v, 0.4, 'highpass', 6500); break;
    case 45: toneHit (ctx, out, when, 0.6 * v, 0.35, 'sine', 180, 90, 0.15); break;
    case 37: toneHit (ctx, out, when, 0.35 * v, 0.03, 'square', 900, 700, 0.02); break;
    case 49: noiseHit (ctx, out, when, 0.25 * v, 1.4, 'highpass', 5000); break;
    default: toneHit (ctx, out, when, 0.4 * v, 0.2, 'sine', 200 + note * 4, 100 + note * 2, 0.08);
  }
}
