// The app's own synths as the web plays them: Wavetable (impWavetable) and Granular (impGranular).
// Parameters, ranges and presets are the desktop's (src/model/WavetableSynth.cpp, GranularSynth.cpp);
// the sound is made in synth-dsp.ts.

export type SynthType = 'wavetable' | 'granular';

export interface SynthSettings {
  type: SynthType;
  p: Record<string, number>;   // parameter values, by the app's parameter ids
  tableA?: string; tableB?: string; filterType?: number;   // wavetable
  source?: string; rootNote?: number;                      // granular: a library instrument's sound
  voiceMode: number;                                       // 0 poly, 1 mono with legato glide
  preset?: string;                                         // the preset it started from (shown only)
}

export interface ParamDef { id: string; name: string; min: number; max: number; def: number; skew?: number; step?: number; unit: 'pct' | 'ms' | 'hz' | 'db' | 'st' | 'x' | 'cents' | 'grains' | 'scan' }

const time = (id: string, name: string, def: number): ParamDef => ({ id, name, min: 0, max: 5000, def, skew: 0.3, unit: 'ms' });
const pct = (id: string, name: string, def: number, min = 0): ParamDef => ({ id, name, min, max: 1, def, unit: 'pct' });

export const wavetableParams: ParamDef[] = [
  pct ('posA', 'Posição A', 0), pct ('levelA', 'Nível A', 0.8), pct ('posB', 'Posição B', 0), pct ('levelB', 'Nível B', 0),
  { id: 'semiB', name: 'Tom B', min: -24, max: 24, def: 0, step: 1, unit: 'st' },
  { id: 'unison', name: 'Uníssono', min: 1, max: 7, def: 1, step: 1, unit: 'x' },
  pct ('detune', 'Desafinar', 0.25), pct ('width', 'Abertura', 0.6),
  { id: 'cutoff', name: 'Corte', min: 20, max: 20000, def: 20000, skew: 0.25, unit: 'hz' },
  pct ('resonance', 'Ressonância', 0.1), pct ('envAmount', 'Env. filtro', 0, -1),
  { id: 'glide', name: 'Glide', min: 0, max: 1000, def: 0, skew: 0.4, unit: 'ms' },
  time ('fAttack', 'F. Attack', 5), time ('fDecay', 'F. Decay', 400), pct ('fSustain', 'F. Sustain', 0.3), time ('fRelease', 'F. Release', 300),
  time ('attack', 'Attack', 5), time ('decay', 'Decay', 300), pct ('sustain', 'Sustain', 0.8), time ('release', 'Release', 250),
  { id: 'lfoRate', name: 'LFO vel.', min: 0.05, max: 20, def: 0.5, skew: 0.35, unit: 'hz' },
  pct ('lfoAmount', 'LFO posição', 0),
  { id: 'gain', name: 'Ganho', min: -40, max: 12, def: 0, unit: 'db' },
];

export const granularParams: ParamDef[] = [
  pct ('position', 'Posição', 0.3), pct ('spray', 'Espalhar', 0.05),
  { id: 'size', name: 'Grão', min: 5, max: 1000, def: 120, skew: 0.4, unit: 'ms' },
  { id: 'density', name: 'Densidade', min: 1, max: 200, def: 30, skew: 0.4, unit: 'grains' },
  { id: 'scan', name: 'Andar', min: -1, max: 1, def: 0, unit: 'scan' },
  { id: 'pitchRand', name: 'Variar tom', min: 0, max: 1200, def: 0, skew: 0.4, unit: 'cents' },
  pct ('spread', 'Abertura', 0.5), pct ('reverse', 'Ao contrário', 0),
  time ('attack', 'Attack', 300), time ('decay', 'Decay', 500), pct ('sustain', 'Sustain', 1), time ('release', 'Release', 900),
  { id: 'glide', name: 'Glide', min: 0, max: 1000, def: 0, skew: 0.4, unit: 'ms' },
  { id: 'gain', name: 'Ganho', min: -40, max: 12, def: 0, unit: 'db' },
];

export const paramsOf = (type: SynthType) => (type === 'wavetable' ? wavetableParams : granularParams);
export const paramDef = (type: SynthType, id: string) => paramsOf (type).find (d => d.id === id);

/** JUCE NormalisableRange with a skew: the knob position (0..1) of a value, and back. */
export function toNormalised (d: { min: number; max: number; skew?: number }, v: number): number {
  const x = Math.max (0, Math.min (1, (v - d.min) / (d.max - d.min)));
  return d.skew && d.skew !== 1 ? Math.pow (x, d.skew) : x;
}
export function fromNormalised (d: { min: number; max: number; skew?: number; step?: number }, n: number): number {
  const x = Math.max (0, Math.min (1, n));
  let v = d.min + (d.max - d.min) * (d.skew && d.skew !== 1 && x > 0 ? Math.exp (Math.log (x) / d.skew) : x);
  if (d.step) v = d.min + Math.round ((v - d.min) / d.step) * d.step;
  return v;
}

export function formatParam (d: ParamDef, v: number): string {
  const comma = (s: string) => s.replace ('.', ',');
  switch (d.unit) {
    case 'pct': return `${Math.round (v * 100)}%`;
    case 'ms': return v < 1000 ? `${Math.round (v)} ms` : `${comma ((v / 1000).toFixed (2))} s`;
    case 'hz': return d.id === 'cutoff' ? (v < 1000 ? `${Math.round (v)} Hz` : `${comma ((v / 1000).toFixed (1))} kHz`) : `${comma (v.toFixed (2))} Hz`;
    case 'db': return `${comma (v.toFixed (1))} dB`;
    case 'st': return `${v > 0 ? '+' : ''}${Math.round (v)} st`;
    case 'x': return `${Math.round (v)}x`;
    case 'cents': return `${Math.round (v)} cents`;
    case 'grains': return `${Math.round (v)} grãos/s`;
    case 'scan': return Math.abs (v) < 0.005 ? 'parado' : `${comma (v.toFixed (2))}x`;
  }
}

export const wavetables: { id: string; name: string }[] = [
  { id: 'basico', name: 'Básico (seno, triângulo, serra, quadrada)' }, { id: 'pulso', name: 'Pulso (largura de pulso)' },
  { id: 'orgao', name: 'Órgão (harmônicos somando)' }, { id: 'vogais', name: 'Vogais (a, e, i, o, u)' },
  { id: 'sync', name: 'Sync (serra sincronizada)' }, { id: 'fm', name: 'FM (modulação crescente)' },
  { id: 'digital', name: 'Digital (bits a menos)' }, { id: 'ressonancia', name: 'Ressonância (pico que varre)' },
];

export const filterNames = ['Passa-baixa', 'Passa-banda', 'Passa-alta'];

export const granularSources: { id: string; name: string }[] = [
  { id: 'coral', name: 'Coral' }, { id: 'cordas', name: 'Cordas' }, { id: 'flauta', name: 'Flauta' }, { id: 'orgao', name: 'Órgão' },
  { id: 'sax', name: 'Saxofone' }, { id: 'violao', name: 'Violão' }, { id: 'vibrafone', name: 'Vibrafone' }, { id: 'sinos', name: 'Sinos' },
];

const defaults = (type: SynthType) => Object.fromEntries (paramsOf (type).map (d => [d.id, d.def]));

export function newSynth (type: SynthType): SynthSettings {
  return type === 'wavetable'
    ? { type, p: defaults (type), tableA: 'basico', tableB: 'vogais', filterType: 0, voiceMode: 0 }
    : { type, p: defaults (type), source: 'coral', rootNote: 60, voiceMode: 0 };
}

type Change = Partial<Omit<SynthSettings, 'p' | 'type'>> & { p?: Record<string, number> };

export const wavetablePresets: { name: string; set: Change }[] = [
  { name: 'Inicial', set: { p: { posA: 0.66 } } },
  { name: 'Supersaw', set: { p: { posA: 0.66, unison: 7, detune: 0.45, width: 0.9, cutoff: 9000, attack: 10, release: 400, gain: -3 } } },
  { name: 'Pad vocal', set: { tableA: 'vogais', tableB: 'basico', p: { posA: 0, lfoAmount: 0.8, lfoRate: 0.12, posB: 0.33, levelB: 0.35, semiB: 12, unison: 3, detune: 0.2, attack: 700, release: 1800, cutoff: 6000 } } },
  { name: 'Baixo wobble', set: { voiceMode: 1, tableA: 'ressonancia', tableB: 'basico', p: { posA: 0.35, lfoAmount: 0.7, lfoRate: 4, posB: 0, levelB: 0.7, semiB: -12, glide: 30, release: 120, cutoff: 5000 } } },
  { name: 'Pluck digital', set: { tableA: 'digital', p: { posA: 0.35, cutoff: 700, resonance: 0.3, envAmount: 0.6, fDecay: 250, fSustain: 0, decay: 450, sustain: 0, release: 250, unison: 2, detune: 0.12 } } },
  { name: 'Lead sync', set: { voiceMode: 1, tableA: 'sync', p: { posA: 0.5, unison: 2, detune: 0.15, glide: 45, cutoff: 12000, release: 150 } } },
  { name: 'Sino FM', set: { tableA: 'fm', tableB: 'basico', p: { posA: 0.5, attack: 1, decay: 1600, sustain: 0, release: 1400, posB: 0, levelB: 0.3, semiB: 12 } } },
  { name: 'Órgão', set: { tableA: 'orgao', p: { posA: 0.6, attack: 5, sustain: 1, release: 80 } } },
  { name: 'Pulso PWM', set: { tableA: 'pulso', p: { posA: 0.25, lfoAmount: 0.5, lfoRate: 0.8, unison: 2, detune: 0.1, cutoff: 5000 } } },
];

export const granularPresets: { name: string; set: Change }[] = [
  { name: 'Nuvem de coral', set: { source: 'coral' } },
  { name: 'Cordas congeladas', set: { source: 'cordas', p: { position: 0.45, spray: 0.02, size: 250, density: 24, attack: 900, release: 2000 } } },
  { name: 'Textura que anda', set: { source: 'flauta', p: { position: 0.1, scan: 0.3, spray: 0.1, size: 90, density: 45, spread: 0.9 } } },
  { name: 'Brilho de sinos', set: { source: 'sinos', p: { position: 0.05, spray: 0.15, size: 60, density: 60, pitchRand: 1200, spread: 1, attack: 50, release: 2500 } } },
  { name: 'Glitch', set: { source: 'sax', p: { position: 0.2, spray: 0.4, size: 25, density: 18, reverse: 0.5, attack: 5, release: 150, spread: 1 } } },
  { name: 'Pad de órgão', set: { source: 'orgao', p: { position: 0.5, spray: 0.3, size: 400, density: 16, pitchRand: 8, attack: 1200, release: 3000 } } },
];

export const presetsOf = (type: SynthType) => (type === 'wavetable' ? wavetablePresets : granularPresets);

/** A preset from the defaults, as the app applies it (presets don't inherit each other's settings). */
export function synthFromPreset (type: SynthType, index: number): SynthSettings {
  const s = newSynth (type);
  const preset = presetsOf (type)[index];
  if (!preset) return s;
  const { p, ...rest } = preset.set;
  Object.assign (s, rest);
  Object.assign (s.p, p ?? {});
  s.preset = preset.name;
  return s;
}

export const synthTypeName = (t: SynthType) => (t === 'wavetable' ? 'Wavetable' : 'Granular');
