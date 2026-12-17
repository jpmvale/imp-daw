// A track's effects in the LITE, as the app keeps them: the app's own Fase 3 effects (played here
// by fx-dsp.ts, with the app's parameters, names and texts) and any other plugin of the app, kept
// as it came so the file goes back to the app without losing it (the LITE doesn't play those).
import { cycleBeats, fxDefaults, lfoRateNames, lfoShapeNames, roomNames } from './fx-dsp';

export interface Effect {
  id: string;
  type: string;            // the app's plugin type: impMultiband, impLoFi... (or any other, with raw)
  on: boolean;
  p: Record<string, number>;   // parameters (the LITE's effects; empty for raw ones)
  room?: number;           // convolution: built-in room, -1 = the IR file
  irFile?: string;         // convolution: an impulse response (a sound file, like an audio clip's)
  sidechain?: string;      // vocoder: the track that is the carrier
  inner?: string;          // what the app keeps inside the plugin that the LITE doesn't edit (automation...)
  raw?: string;            // a plugin only the app plays: the whole element, written back as it came
  pre?: boolean;           // raw MIDI effects (arpeggiator, chords) that go before the instrument
}

/** The effects the LITE plays, in the app's menu order and submenus. */
export const liteEffects: { type: string; name: string; category: string }[] = [
  { type: 'impAutoFilter', name: 'Auto-filtro', category: 'EQ e filtros' },
  { type: 'impMultiband', name: 'Multibanda (OTT)', category: 'Dinâmica' },
  { type: 'impTransient', name: 'Transientes', category: 'Dinâmica' },
  { type: 'impConvolution', name: 'Reverb de convolução', category: 'Espaço' },
  { type: 'impAutoPan', name: 'Auto-pan e tremolo', category: 'Modulação' },
  { type: 'impLoFi', name: 'Lo-fi', category: 'Cor e lo-fi' },
  { type: 'impVocoder', name: 'Vocoder', category: 'Voz' },
  { type: 'impUtility', name: 'Utilidade', category: 'Ferramentas' },
];

/** Names of the app's other plugins (shown, kept, not played). */
const appOnlyNames: Record<string, string> = {
  '4bandEq': 'Equalizador', lowpass: 'Filtro', compressor: 'Compressor', impLimiter: 'Limiter', impGate: 'Noise gate',
  impDeEsser: 'De-esser (voz)', impReverb: 'Reverb', delay: 'Delay', reverb: 'Reverb simples', chorus: 'Chorus', phaser: 'Phaser',
  impSaturator: 'Saturação', impTuner: 'Afinador (voz)', pitchShifter: 'Pitch shift', impSpectrum: 'Analisador de espectro',
  impArp: 'Arpejador', impChord: 'Acordes', impNoteRange: 'Faixa de notas', vst: 'Plugin', impSandbox: 'Plugin',
};

export const isLiteEffect = (type: string) => liteEffects.some (e => e.type === type);

/** The attribute a parameter is saved in: the auto-filter's "Tipo" can't be "type" (that's the plugin's own type). */
export const fxAttr = (type: string, param: string) => (type === 'impAutoFilter' && param === 'type' ? 'filterType' : param);

export function effectName (e: Effect): string {
  const own = liteEffects.find (x => x.type === e.type);
  if (own) return own.name;
  const name = e.raw ? /\sname="([^"]*)"/.exec (e.raw.slice (0, e.raw.indexOf ('>')))?.[1] : undefined;
  return (e.type === 'vst' || e.type === 'impSandbox') && name ? name : appOnlyNames[e.type] ?? e.type;
}

/** The app's vocal chain ("Voz pop"...) is made of plugins marked with impVocalChain: the LITE plays its own version. */
export const isVocalChainPlugin = (e: Effect) => !!e.raw && /^<PLUGIN\b[^>]*\simpVocalChain="/.test (e.raw);

// ---------------------------------------------------------------- parameters

export interface FxParam {
  id: string; name: string; min: number; max: number;
  skew?: number;        // Tracktion's range skew (the knob's feel)
  step?: number;        // whole steps (choices)
  choices?: string[];   // a list instead of a knob
  format?: (v: number) => string;
}

const pct = (v: number) => `${Math.round (v * 100)}%`;
const signedPct = (v: number) => { const p = Math.round (v * 100); return `${p > 0 ? '+' : ''}${p}%`; };
const db = (v: number) => `${v.toFixed (1)} dB`;
const hz = (v: number) => (v >= 1000 ? `${(v / 1000).toFixed (1)} kHz` : `${Math.round (v)} Hz`);
const hzFine = (v: number) => (v >= 1000 ? `${(v / 1000).toFixed (1)} kHz` : v < 10 ? `${v.toFixed (2)} Hz` : `${Math.round (v)} Hz`);
const ms = (v: number) => `${Math.round (v)} ms`;
const degrees = (v: number) => `${Math.round (v * 360)}°`;
const noteNames = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];
const midiName = (n: number) => `${noteNames[((Math.round (n) % 12) + 12) % 12]}${Math.floor (Math.round (n) / 12) - 1}`;

const lfoParams = (): FxParam[] => [
  { id: 'rate', name: 'Ritmo', min: 0, max: lfoRateNames.length - 1, step: 1, choices: lfoRateNames },
  { id: 'hz', name: 'Velocidade livre', min: 0.05, max: 20, skew: 0.4, format: hzFine },
  { id: 'shape', name: 'Forma', min: 0, max: lfoShapeNames.length - 1, step: 1, choices: lfoShapeNames },
  { id: 'phase', name: 'Fase', min: 0, max: 1, format: degrees },
];

export const fxParams: Record<string, FxParam[]> = {
  impUtility: [
    { id: 'gain', name: 'Ganho', min: -36, max: 24, format: db },
    { id: 'balance', name: 'Balanço', min: -1, max: 1, format: v => { const p = Math.round (Math.abs (v) * 100); return p === 0 ? 'Centro' : `${v < 0 ? 'E' : 'D'} ${p}%`; } },
    { id: 'width', name: 'Largura', min: 0, max: 2, format: v => (v < 0.005 ? 'Mono' : pct (v)) },
    { id: 'monoBelow', name: 'Mono abaixo de', min: 0, max: 500, skew: 0.5, format: v => (v < 20 ? 'Desligado' : hz (v)) },
    { id: 'phase', name: 'Fase', min: 0, max: 3, step: 1, choices: ['Normal', 'Inverter E', 'Inverter D', 'Inverter os dois'] },
    { id: 'channels', name: 'Canais', min: 0, max: 3, step: 1, choices: ['Estéreo', 'Só esquerdo', 'Só direito', 'Trocar E/D'] },
  ],
  impTransient: [
    { id: 'attack', name: 'Ataque', min: -1, max: 1, format: signedPct },
    { id: 'sustain', name: 'Sustentação', min: -1, max: 1, format: signedPct },
    { id: 'output', name: 'Saída', min: -24, max: 12, format: db },
  ],
  impMultiband: [
    { id: 'depth', name: 'Profundidade', min: 0, max: 1, format: pct },
    { id: 'time', name: 'Tempo', min: 0, max: 1, format: v => (v < 0.3 ? `Rápido ${pct (v)}` : v > 0.7 ? `Lento ${pct (v)}` : pct (v)) },
    { id: 'up', name: 'Para cima', min: 0, max: 1, format: pct },
    { id: 'down', name: 'Para baixo', min: 0, max: 1, format: pct },
    { id: 'input', name: 'Entrada', min: -24, max: 24, format: db },
    { id: 'output', name: 'Saída', min: -24, max: 24, format: db },
    { id: 'lowSplit', name: 'Corte graves', min: 40, max: 600, skew: 0.5, format: hz },
    { id: 'highSplit', name: 'Corte agudos', min: 1000, max: 10000, skew: 0.5, format: hz },
    { id: 'lowGain', name: 'Graves', min: -24, max: 24, format: db },
    { id: 'midGain', name: 'Médios', min: -24, max: 24, format: db },
    { id: 'highGain', name: 'Agudos', min: -24, max: 24, format: db },
  ],
  impLoFi: [
    { id: 'bits', name: 'Bits', min: 2, max: 16, format: v => (v >= 15.95 ? 'Desligado' : `${v.toFixed (1)} bits`) },
    { id: 'rate', name: 'Taxa', min: 1000, max: 44100, skew: 0.4, format: v => (v >= 44000 ? 'Desligado' : hzFine (v)) },
    { id: 'wow', name: 'Wow (fita)', min: 0, max: 1, format: pct },
    { id: 'flutter', name: 'Flutter', min: 0, max: 1, format: pct },
    { id: 'hiss', name: 'Chiado', min: 0, max: 1, format: pct },
    { id: 'crackle', name: 'Vinil', min: 0, max: 1, format: pct },
    { id: 'drive', name: 'Saturação', min: 0, max: 1, format: pct },
    { id: 'tone', name: 'Tom', min: 0, max: 1, format: v => (v >= 0.999 ? 'Aberto' : hzFine (1000 * Math.pow (20, v))) },
    { id: 'mix', name: 'Mistura', min: 0, max: 1, format: pct },
    { id: 'output', name: 'Saída', min: -24, max: 12, format: db },
  ],
  impAutoFilter: [
    { id: 'type', name: 'Tipo', min: 0, max: 2, step: 1, choices: ['Passa-baixa', 'Passa-alta', 'Passa-banda'] },
    { id: 'cutoff', name: 'Corte', min: 20, max: 20000, skew: 0.25, format: hzFine },
    { id: 'resonance', name: 'Ressonância', min: 0, max: 1, format: pct },
    { id: 'depth', name: 'Profundidade', min: 0, max: 1, format: pct },
    ...lfoParams(),
    { id: 'envelope', name: 'Envelope', min: -1, max: 1, format: signedPct },
    { id: 'mix', name: 'Mistura', min: 0, max: 1, format: pct },
  ],
  impAutoPan: [
    { id: 'mode', name: 'Modo', min: 0, max: 1, step: 1, choices: ['Pan', 'Tremolo'] },
    { id: 'depth', name: 'Profundidade', min: 0, max: 1, format: pct },
    ...lfoParams(),
  ],
  impConvolution: [
    { id: 'predelay', name: 'Pré-delay', min: 0, max: 200, format: ms },
    { id: 'lowCut', name: 'Corte graves', min: 20, max: 1000, skew: 0.4, format: v => (v <= 20.5 ? 'Desligado' : hz (v)) },
    { id: 'highCut', name: 'Corte agudos', min: 1000, max: 20000, skew: 0.4, format: v => (v >= 19900 ? 'Desligado' : hz (v)) },
    { id: 'width', name: 'Largura', min: 0, max: 2, format: pct },
    { id: 'mix', name: 'Mistura', min: 0, max: 1, format: pct },
  ],
  impVocoder: [
    { id: 'carrier', name: 'Portadora', min: 0, max: 2, step: 1, choices: ['Faixa (sidechain)', 'Serra', 'Ruído'] },
    { id: 'note', name: 'Nota', min: 24, max: 72, step: 1, format: midiName },
    { id: 'formant', name: 'Formante', min: -1, max: 1, format: v => { const st = Math.round (v * 12); return `${st > 0 ? '+' : ''}${st} semitons`; } },
    { id: 'attack', name: 'Ataque', min: 1, max: 100, skew: 0.5, format: ms },
    { id: 'release', name: 'Release', min: 10, max: 1000, skew: 0.5, format: ms },
    { id: 'sibilance', name: 'Sibilância', min: 0, max: 1, format: pct },
    { id: 'mix', name: 'Mistura', min: 0, max: 1, format: pct },
    { id: 'output', name: 'Saída', min: -24, max: 24, format: db },
  ],
};

/** Knob position (0..1) of a value and back, with Tracktion's skew. */
export function toProportion (d: FxParam, v: number): number {
  const x = Math.max (0, Math.min (1, (v - d.min) / (d.max - d.min)));
  return d.skew ? Math.pow (x, d.skew) : x;
}
export function fromProportion (d: FxParam, x: number): number {
  const p = Math.max (0, Math.min (1, x));
  let v = d.min + (d.max - d.min) * (d.skew && p > 0 ? Math.exp (Math.log (p) / d.skew) : p);
  if (d.step) v = d.min + Math.round ((v - d.min) / d.step) * d.step;
  return v;
}
export const formatParam = (d: FxParam, v: number) =>
  (d.choices ? d.choices[Math.max (0, Math.min (d.choices.length - 1, Math.round (v)))] : d.format ? d.format (v) : String (v));

export function newEffect (type: string, id: string): Effect {
  const e: Effect = { id, type, on: true, p: { ...fxDefaults[type] } };
  if (type === 'impConvolution') e.room = 2;
  return e;
}

/** A tempo-synced LFO's cycle in seconds (for the screen). */
export const lfoCycleSeconds = (rate: number, bpm: number) => cycleBeats (rate, 4) * 60 / bpm;

export { roomNames };
