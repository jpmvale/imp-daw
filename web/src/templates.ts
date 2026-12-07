// The welcome screen's styles: the same songs the desktop app builds (src/model/Templates.cpp).
import { MidiClip, Project, Track, createDemo, dbToGain, newMidiClip, newStepClip, newTrack } from './project';
import { grooveIndex, grooveSteps, progressionChords, progressionIndex } from './patterns';
import { instrumentInfo } from './catalog';

export type Kind = 'beat' | 'song' | 'example' | 'empty';
export interface TemplateInfo { kind: Kind; variant: number; name: string; description: string }

export const templates: TemplateInfo[] = [
  { kind: 'beat', variant: 0, name: 'Trap', description: '140 BPM em Lá menor: bateria 808, baixo 808 com glide e um pad escuro.' },
  { kind: 'beat', variant: 1, name: 'Boom bap', description: '90 BPM em Ré menor: bateria acústica, piano elétrico, baixo e vibrafone.' },
  { kind: 'beat', variant: 2, name: 'Funk carioca', description: '130 BPM em Sol menor: tamborzão no kit 808, baixo 808 e metais.' },
  { kind: 'beat', variant: 3, name: 'Lo-fi', description: '80 BPM em Fá maior: bateria lo-fi, piano jazzístico, contrabaixo e kalimba.' },
  { kind: 'beat', variant: 4, name: 'House', description: '124 BPM em Lá menor: four on the floor, baixo no contratempo, pluck e pad.' },
  { kind: 'song', variant: 0, name: 'Pop', description: '100 BPM em Dó maior: bateria acústica, piano, baixo e a faixa de voz.' },
  { kind: 'song', variant: 1, name: 'Balada', description: '72 BPM em Ré maior: piano em arpejo, cordas, baixo e voz.' },
  { kind: 'song', variant: 2, name: 'Sertanejo', description: '96 BPM em Sol maior: violão batido, sanfona, baixo e voz.' },
  { kind: 'song', variant: 3, name: 'R&B', description: '85 BPM em Mi bemol: piano elétrico, sub grave, pad de vidro e voz.' },
  { kind: 'song', variant: 4, name: 'Pop rock', description: '120 BPM em Mi maior: guitarra distorcida, baixo, bateria e voz.' },
  { kind: 'example', variant: 0, name: 'Exemplo', description: 'A demonstração do Imp: bateria, sintetizador com acordes e reverb.' },
  { kind: 'empty', variant: 0, name: 'Vazio', description: 'Comece do zero, a 120 BPM.' },
];

// ---------------------------------------------------------------- building blocks

interface Hit { beat: number; length: number; velocity: number; offset?: number }
const h = (beat: number, length: number, velocity: number, offset = 0): Hit => ({ beat, length, velocity, offset });

function drums (p: Project, kit: string, groove: string) {
  const t = newTrack (p, 'drums', 'Bateria');
  t.volume = 1;
  t.kit = kit;
  const clip = newStepClip (0, 4);
  const steps = grooveSteps (grooveIndex (groove));
  clip.rows.forEach ((row, r) => {
    row.steps = steps[r].map (v => v > 0);
    row.vel = steps[r].map (v => (v > 0 ? v : 127));
  });
  t.clips.push (clip);
}

function libraryTrack (p: Project, id: string, name: string): Track {
  const t = newTrack (p, 'instrument', name ?? instrumentInfo (id)?.name);
  t.volume = 1;
  t.instrument = id;
  t.preset = '';
  return t;
}

function synthTrack (p: Project, name: string, preset: string): Track {
  const t = newTrack (p, 'instrument', name);
  t.volume = 1;
  t.preset = preset;
  return t;
}

function voiceTrack (p: Project): Track {
  const t = newTrack (p, 'audio', 'Voz');
  t.volume = 1;
  t.vocal = 'pop';
  return t;
}

const setDb = (t: Track | null, db: number) => { if (t) t.volume = dbToGain (db); };

function clipFor (t: Track, bars = 4): MidiClip {
  const c = newMidiClip (0, 4 * bars);
  t.clips.push (c);
  return c;
}

const add = (c: MidiClip, note: number, beat: number, length: number, velocity: number) =>
  c.notes.push ({ pitch: Math.max (0, Math.min (127, note)), start: beat, length, velocity: Math.max (1, Math.min (127, velocity)) });

/** Roots of the progression (one per bar), in the octave from `low`. */
function roots (prog: number, key: number, low: number): number[] {
  return progressionChords (prog, key, true).map (chord => {
    let n = chord[0] ?? low;
    while (n < low) n += 12;
    while (n >= low + 12) n -= 12;
    return n;
  });
}

/** Every chord tone on each hit of the bar's rhythm; strum spreads the notes a little (in beats). */
function writeChords (c: MidiClip, prog: number, key: number, rhythm: Hit[], octave = 0, strum = 0) {
  progressionChords (prog, key, false).forEach ((chord, bar) => {
    for (const hit of rhythm)
      chord.forEach ((n, i) => add (c, n + 12 * octave + (hit.offset ?? 0), 4 * bar + hit.beat + strum * i, hit.length, hit.velocity));
  });
}

/** A line through the chord tones: each step picks a tone (0 = lowest; past the top goes up an octave, -1 rests). */
function writeLine (c: MidiClip, prog: number, key: number, steps: number[], stepBeats: number, length: number, octave: number, velocity: number) {
  const perBar = Math.round (4 / stepBeats);
  progressionChords (prog, key, false).forEach ((chord, bar) => {
    const tones = [...chord].sort ((a, b) => a - b);
    if (!tones.length) return;
    for (let s = 0; s < perBar; ++s) {
      const idx = steps[(bar * perBar + s) % steps.length];
      if (idx < 0) continue;
      const n = tones.length;
      add (c, tones[idx % n] + 12 * (Math.floor (idx / n) + octave), 4 * bar + s * stepBeats, length, velocity - (s % 2) * 12);
    }
  });
}

/** The bar's root (around `low`) on each hit, plus the hit's offset in semitones. */
function writeBass (c: MidiClip, prog: number, key: number, low: number, rhythm: Hit[]) {
  roots (prog, key, low).forEach ((r, bar) => {
    for (const hit of rhythm) add (c, r + (hit.offset ?? 0), 4 * bar + hit.beat, hit.length, hit.velocity);
  });
}

function writeProgression (c: MidiClip, prog: number, key: number) {
  progressionChords (prog, key, true).forEach ((chord, bar) =>
    chord.forEach ((n, k) => add (c, n, 4 * bar, 4, k === 0 ? 90 : 80)));
  c.length = 16;
}

/** The reverb return, with each track's send (dB). */
function reverb (sends: [Track | null, number][]) {
  for (const [t, db] of sends) if (t) t.reverb = db;
}

// ---------------------------------------------------------------- the styles

function trap (p: Project) {
  p.bpm = 140;
  const prog = progressionIndex ('Sombrio'), key = 9;   // A minor
  drums (p, '808', 'Trap');
  const bass = libraryTrack (p, '808', '808');
  const c = clipFor (bass);
  roots (prog, key, 33).forEach ((r, bar) => {
    const b = 4 * bar;
    add (c, r, b, 2.5, 110);
    add (c, r, b + 2.75, 0.5, 90);
    add (c, r + 12, b + 3.5, 0.5, 90);
  });
  const pad = synthTrack (p, 'Pad', 'Pad escuro');
  writeProgression (clipFor (pad), prog, key);
  reverb ([[pad, -8]]);
}

function boomBap (p: Project) {
  p.bpm = 90;
  const prog = progressionIndex ('Descendente'), key = 2;   // D minor
  drums (p, 'acustico', 'Boom bap');
  const keys = libraryTrack (p, 'piano-eletrico', 'Piano elétrico');
  writeChords (clipFor (keys), prog, key, [h (0, 1.4, 85), h (2.5, 1.2, 75)]);
  const bass = libraryTrack (p, 'baixo', 'Baixo');
  writeBass (clipFor (bass), prog, key, 33, [h (0, 0.9, 105), h (1.75, 0.4, 80), h (2.5, 1.0, 95), h (3.5, 0.4, 75, 12)]);
  const vib = libraryTrack (p, 'vibrafone', 'Vibrafone');
  writeLine (clipFor (vib), prog, key, [4, -1, -1, 3, -1, 2, -1, -1, -1, -1, 3, -1, 1, -1, -1, -1], 0.5, 0.45, 0, 80);
  setDb (vib, -4);
  reverb ([[keys, -14], [vib, -10]]);
}

function funkCarioca (p: Project) {
  p.bpm = 130;
  const prog = progressionIndex ('Reggaeton'), key = 7;   // G minor
  drums (p, '808', 'Funk carioca');
  const bass = libraryTrack (p, '808', '808');
  writeBass (clipFor (bass), prog, key, 31, [h (0, 0.6, 115), h (0.75, 0.5, 100), h (1.5, 0.4, 95), h (2.5, 0.6, 110), h (3.25, 0.4, 95, 12)]);
  const brass = libraryTrack (p, 'metais', 'Metais');
  writeChords (clipFor (brass), prog, key, [h (0, 0.3, 110), h (0.75, 0.3, 95), h (2, 0.3, 100), h (3.5, 0.4, 105)]);
  setDb (brass, -5);
  const lead = synthTrack (p, 'Lead', 'Lead gritante');
  writeLine (clipFor (lead), prog, key, [2, 2, -1, 1, -1, 2, -1, -1, 3, -1, 2, -1, 1, -1, 0, -1], 0.5, 0.35, 1, 90);
  setDb (lead, -9);
  reverb ([[brass, -16], [lead, -12]]);
}

function loFi (p: Project) {
  p.bpm = 80;
  const prog = progressionIndex ('Jazz'), key = 5;   // F major
  drums (p, 'lofi', 'Lo-fi');
  const piano = libraryTrack (p, 'piano', 'Piano');
  writeChords (clipFor (piano), prog, key, [h (0, 2.6, 70), h (3, 0.9, 55)], 0, 0.03);
  const bass = libraryTrack (p, 'contrabaixo', 'Contrabaixo');
  writeBass (clipFor (bass), prog, key, 36, [h (0, 1.8, 100), h (2, 0.9, 85, 7), h (3, 0.9, 80, 12)]);
  const kalimba = libraryTrack (p, 'kalimba', 'Kalimba');
  writeLine (clipFor (kalimba), prog, key, [0, 2, 4, 2, 3, -1, 1, -1, -1, 2, -1, 4, 3, -1, -1, -1], 0.5, 0.45, 1, 70);
  setDb (kalimba, -6);
  reverb ([[piano, -12], [kalimba, -8]]);
}

function house (p: Project) {
  p.bpm = 124;
  const prog = progressionIndex ('Emotivo'), key = 0;   // Am F C G
  drums (p, 'eletronico', 'House');
  const bass = synthTrack (p, 'Baixo', 'Baixo funk');
  writeBass (clipFor (bass), prog, key, 33, [h (0.5, 0.4, 105), h (1.5, 0.4, 100), h (2.5, 0.4, 105), h (3.5, 0.4, 100, 12)]);
  const pluck = synthTrack (p, 'Pluck', 'Pluck house');
  writeChords (clipFor (pluck), prog, key, [h (0, 0.4, 100), h (0.75, 0.4, 85), h (1.5, 0.4, 95), h (2.5, 0.4, 90), h (3.25, 0.4, 85)]);
  const pad = synthTrack (p, 'Pad', 'Pad etéreo');
  writeChords (clipFor (pad), prog, key, [h (0, 3.9, 70)], -1);
  setDb (pad, -6);
  reverb ([[pluck, -10], [pad, -8]]);
}

function pop (p: Project) {
  p.bpm = 100;
  const prog = progressionIndex ('Pop'), key = 0;   // C major
  drums (p, 'acustico', 'Pop');
  const piano = libraryTrack (p, 'piano', 'Piano');
  writeProgression (clipFor (piano), prog, key);
  const bass = libraryTrack (p, 'baixo', 'Baixo');
  const c = clipFor (bass);
  roots (prog, key, 36).forEach ((r, bar) => {
    for (const b of [0, 2, 3]) add (c, r, 4 * bar + b, b === 0 ? 1.75 : 0.9, b === 0 ? 100 : 85);
  });
  const voice = voiceTrack (p);
  reverb ([[piano, -14], [voice, -10]]);
}

function ballad (p: Project) {
  p.bpm = 72;
  const prog = progressionIndex ('Emotivo'), key = 2;   // D major
  drums (p, 'acustico', 'Balada');
  const piano = libraryTrack (p, 'piano', 'Piano');
  writeLine (clipFor (piano), prog, key, [0, 1, 2, 3, 2, 1, 2, 4], 0.5, 0.9, 0, 80);
  const strings = libraryTrack (p, 'cordas', 'Cordas');
  writeChords (clipFor (strings), prog, key, [h (0, 3.95, 65)]);
  setDb (strings, -7);
  const bass = libraryTrack (p, 'baixo', 'Baixo');
  writeBass (clipFor (bass), prog, key, 38, [h (0, 2.9, 95), h (3, 0.9, 80, 7)]);
  const voice = voiceTrack (p);
  reverb ([[piano, -12], [strings, -10], [voice, -9]]);
}

function sertanejo (p: Project) {
  p.bpm = 96;
  const prog = progressionIndex ('Pop'), key = 7;   // G major
  drums (p, 'acustico', 'Sertanejo');
  const guitar = libraryTrack (p, 'violao', 'Violão');
  writeChords (clipFor (guitar), prog, key, [h (0, 0.45, 105), h (0.5, 0.25, 70), h (1, 0.45, 95), h (1.5, 0.25, 70),
                                             h (2, 0.45, 100), h (2.5, 0.25, 70), h (3, 0.45, 95), h (3.5, 0.25, 75)], -1, 0.02);
  const accordion = libraryTrack (p, 'sanfona', 'Sanfona');
  writeLine (clipFor (accordion), prog, key, [2, -1, 1, 2, 3, -1, 2, -1, 1, -1, 0, 1, 2, -1, -1, -1], 0.5, 0.45, 1, 85);
  setDb (accordion, -6);
  const bass = libraryTrack (p, 'baixo', 'Baixo');
  writeBass (clipFor (bass), prog, key, 36, [h (0, 1.4, 100), h (1.5, 0.45, 80, 7), h (2, 1.4, 95), h (3.5, 0.45, 80, 7)]);
  const voice = voiceTrack (p);
  reverb ([[guitar, -16], [accordion, -12], [voice, -11]]);
}

function rnb (p: Project) {
  p.bpm = 85;
  const prog = progressionIndex ('Jazz'), key = 3;   // E flat major
  drums (p, 'eletronico', 'R&B');
  const keys = libraryTrack (p, 'piano-eletrico', 'Piano elétrico');
  writeChords (clipFor (keys), prog, key, [h (0, 1.4, 80), h (1.5, 2.4, 68)], 0, 0.02);
  const sub = synthTrack (p, 'Sub', 'Sub grave');
  writeBass (clipFor (sub), prog, key, 34, [h (0, 1.4, 105), h (1.75, 0.5, 85), h (2.5, 1.4, 100)]);
  const pad = synthTrack (p, 'Pad', 'Pad de vidro');
  writeChords (clipFor (pad), prog, key, [h (0, 3.9, 60)], 1);
  setDb (pad, -10);
  const voice = voiceTrack (p);
  reverb ([[keys, -12], [pad, -8], [voice, -10]]);
}

function popRock (p: Project) {
  p.bpm = 120;
  const prog = progressionIndex ('Simples'), key = 4;   // E major
  drums (p, 'acustico', 'Pop/Rock');
  const guitar = libraryTrack (p, 'guitarra-distorcida', 'Guitarra');
  const c = clipFor (guitar);
  roots (prog, key, 40).forEach ((r, bar) => {
    for (let e = 0; e < 8; ++e)
      for (const interval of [0, 7, 12])   // power chord
        add (c, r + interval, 4 * bar + 0.5 * e, 0.42, e % 2 === 0 ? 105 : 80);
  });
  setDb (guitar, -4);
  const bass = libraryTrack (p, 'baixo', 'Baixo');
  writeBass (clipFor (bass), prog, key, 28, [h (0, 0.45, 105), h (0.5, 0.45, 85), h (1, 0.45, 95), h (1.5, 0.45, 85),
                                             h (2, 0.45, 100), h (2.5, 0.45, 85), h (3, 0.45, 95), h (3.5, 0.45, 85, 12)]);
  const voice = voiceTrack (p);
  reverb ([[guitar, -20], [voice, -12]]);
}

/** A new project in one of the styles. */
export function createFromTemplate (kind: Kind, variant = 0): Project {
  if (kind === 'example') {
    const p = createDemo();
    p.name = 'Exemplo';
    return p;
  }
  const info = templates.find (t => t.kind === kind && t.variant === variant) ?? templates[templates.length - 1];
  const p: Project = { name: info.kind === 'empty' ? 'Sem título' : info.name, bpm: 120, tracks: [] };
  const build = kind === 'beat' ? [trap, boomBap, funkCarioca, loFi, house][variant]
              : kind === 'song' ? [pop, ballad, sertanejo, rnb, popRock][variant] : undefined;
  build?.(p);
  if (kind === 'beat' || kind === 'song') p.loop = { from: 0, to: 16, on: true };   // the four bars around and around
  return p;
}
