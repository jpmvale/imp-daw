// Fase 6: what the app's Fase 1 (pads, groove pool, MIDI tools) and Fase 3 (effects) keep in the
// song file, read by the LITE, played the same way and written back without losing anything.
import { describe, expect, it } from 'vitest';
import { readFileSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { MidiClip, Note, Project, Track, createDemo, eventsBetween, newMidiClip, newStepClip, newTrack, parseImpdaw, soundFiles, toImpdaw } from '../src/project';
import { addGrooveToSong, applyGroove, builtInGrooves, commitMidiGroove, commitStepGroove, extractGroove, swing } from '../src/grooves';
import * as MT from '../src/miditools';
import { addPad, changeKit, removePad, setPadSound, setPadValue } from '../src/drumpads';

const fixture = (name: string) => join (__dirname, 'fixtures', name);
const desktop = () => parseImpdaw (readFileSync (fixture ('desktop-fase6.impdaw'), 'utf8'), 'fase6');

/** The notes the app's test put in each tool's clip before running the tool (TestMain addFixtureNotes). */
function input (chords: boolean): MidiClip {
  const c = newMidiClip (0, 4);
  const melody: [number, number, number, number][] = [[60, 0, 0.5, 100], [64, 0.5, 0.5, 90], [67, 1, 0.5, 80], [72, 1.5, 0.25, 110], [65, 2.25, 0.5, 70], [62, 3, 1, 95]];
  const triads: [number, number, number, number][] = [[60, 0, 2, 100], [64, 0, 2, 90], [67, 0, 2, 80], [62, 2, 2, 100], [65, 2, 2, 90], [69, 2, 2, 80]];
  for (const [pitch, start, length, velocity] of chords ? triads : melody) c.notes.push ({ pitch, start, length, velocity });
  return c;
}

const sorted = (notes: Note[]) => [...notes].sort ((a, b) => a.start - b.start || a.pitch - b.pitch)
  .map (n => [n.pitch, Math.round (n.start * 1e6) / 1e6, Math.round (n.length * 1e6) / 1e6, n.velocity]);

describe ('JUCE Random no navegador', () => {
  it ('dá os mesmos números que o app com a mesma semente', () => {
    // juce::Random (1): seed = (seed * 0x5deece66d + 11) mod 2^48, nextInt = seed >> 16
    const r = new MT.JuceRandom (1);
    expect (r.nextInt()).toBe (384748);
    expect (r.nextInt()).toBe (-1151252339);
    const big = new MT.JuceRandom (-6917529027641081853n);
    expect (Number.isInteger (big.nextInt (100))).toBe (true);
    expect (MT.roundToInt (2.5)).toBe (2);
    expect (MT.roundToInt (3.5)).toBe (4);
    expect (MT.roundToInt (-0.4)).toBe (0);
  });
});

describe ('Fase 1 do app no LITE', () => {
  const p = desktop();
  const drums = p.tracks.find (t => t.kind === 'drums')!;

  it ('lê os pads: volume, pan, afinação, choke, som de outro kit, som do usuário, pad que para no fim do passo', () => {
    expect (drums.kit).toBe ('808');
    expect (drums.pads).toEqual ([
      { note: 36, name: 'Bumbo' },
      { note: 38, name: 'Caixa', gain: -3, pan: 0.5, tune: 2 },
      { note: 39, name: 'Palmas', gated: true },
      { note: 42, name: 'Chimbal', choke: 1 },
      { note: 46, name: 'Chimbal aberto', choke: 1 },
      { note: 45, name: 'Tom', choke: 2 },
      { note: 37, name: 'snare', sample: 'impkit:acustico/snare.wav' },
      { note: 49, name: 'Prato', choke: 2 },
      { note: 40, name: 'cowbell', sample: '/tmp/imp-fase6/cowbell.wav' },
    ]);
    const beat = drums.clips.find (c => c.type === 'step')!;
    expect (beat.type === 'step' && beat.rows.map (r => r.note)).toEqual ([36, 38, 39, 42, 46, 45, 37, 49, 40]);
    expect (soundFiles (p).map (f => f.source)).toEqual (['/tmp/imp-fase6/cowbell.wav']);
  });

  it ('lê o groove pool: grooves dos clipes, groove tirado da música, intensidade', () => {
    expect (p.grooveAmount).toBe (0.75);
    expect (p.grooves).toHaveLength (1);
    const g = p.grooves![0];
    expect (g.name).toBe ('Groove de Tocado');
    expect (g.timing).toHaveLength (16);
    expect (g.timing[1]).toBeCloseTo (0.16, 4);
    expect (g.accent[0]).toBeGreaterThan (1.1);
    const keys = p.tracks.find (t => t.name === 'Teclado')!;
    expect (keys.clips[0].type === 'midi' && keys.clips[0].groove).toBe ('sw16-62');
    expect (drums.clips[0].type === 'step' && drums.clips[0].groove).toBe ('boombap');
    // The same groove as the app extracted, from the same notes
    const again = extractGroove (keys.clips[0] as MidiClip, 'x');
    again.timing.forEach ((v, i) => expect (v).toBeCloseTo (g.timing[i], 4));
    again.accent.forEach ((v, i) => expect (v).toBeCloseTo (g.accent[i], 4));
  });

  it ('as ferramentas de MIDI dão as mesmas notas que no app, com a mesma semente', () => {
    const tools = p.tracks.find (t => t.name === 'Ferramentas')!;
    const of = (name: string) => tools.clips.find (c => c.name === name) as MidiClip;
    const check = (name: string, chords: boolean, run: (c: MidiClip) => void) => {
      const c = chords ? input (true) : name.startsWith ('melodia') || name.startsWith ('euclid') ? newMidiClip (0, 4) : input (false);
      run (c);
      expect (sorted (c.notes), name).toEqual (sorted (of (name).notes));
    };
    check ('humanizar 7', false, c => MT.humanise (c, undefined, { timingBeats: 0.025, velocity: 12, length: 0.1, seed: 7 }));
    check ('humanizar grande', false, c => MT.humanise (c, undefined, { timingBeats: 0.045, velocity: 20, length: 0.18, seed: -6917529027641081853n }));
    check ('velocity 9', false, c => MT.randomiseVelocity (c, undefined, 60, 120, 9));
    check ('variar 11', false, c => MT.vary (c, undefined, { key: 9, scale: 2 }, 0.6, 0.25, 11));
    check ('variar 12', false, c => MT.vary (c, undefined, { key: 0, scale: 0 }, 1, 0.25, 12));
    check ('melodia 5', false, c => MT.generateMelody (c, { scale: { key: 9, scale: 2 }, low: 60, high: 76, stepBeats: 0.25, density: 0.6, lengthBeats: 4, seed: 5 }));
    check ('euclid 5 16', false, c => MT.generateEuclid (c, 38, 5, 16, 0, 0.25, 4, 100));
    check ('strum', true, c => MT.strum (c, undefined, 0.0625, false));
    check ('strum baixo', true, c => MT.strum (c, undefined, 0.0625, true));
    check ('arpejo', true, c => MT.arpeggiate (c, undefined, 0.25, 'upDown'));
    check ('flam', false, c => MT.flam (c, undefined, 0.0625));
    check ('picotar 3', false, c => MT.chop (c, undefined, 3));
    check ('reverso', false, c => MT.reverse (c));
    check ('espelho', false, c => MT.mirror (c, undefined, { key: 9, scale: 2 }));
    check ('legato', false, c => MT.legato (c));
  });

  it ('salva e lê de novo do mesmo jeito (pads, grooves, intensidade)', () => {
    const again = parseImpdaw (toImpdaw (p), 'fase6');
    // The file keeps notes in time order
    const plain = (x: Project) => JSON.parse (JSON.stringify (x, (k, v) => (k === 'id' ? undefined : typeof v === 'number' ? Math.round (v * 1e4) / 1e4
      : k === 'notes' ? [...v].sort ((a: Note, b: Note) => a.start - b.start || a.pitch - b.pitch) : v)));
    expect (plain (again)).toEqual (plain (p));
    expect (again.grooves![0].id).toBe (p.grooves![0].id);   // clips find their groove by it
  });
});

describe ('groove no navegador', () => {
  it ('swing e grooves prontos iguais aos do app', () => {
    expect (builtInGrooves.map (g => g.id)).toEqual (['sw16-54', 'sw16-58', 'sw16-62', 'sw16-66', 'sw16-71', 'sw8-58', 'sw8-66',
                                                      'boombap', 'lofi', 'funk', 'house', 'dembow', 'trap']);
    const sw = swing (66, 4);
    expect (sw.timing[1]).toBeCloseTo (0.32, 4);
    expect (applyGroove (sw, 0.25, 1)).toBeCloseTo (0.33, 5);
    expect (applyGroove (sw, 0.5, 1)).toBeCloseTo (0.5, 6);
    expect (applyGroove (sw, 0.25, 0.5)).toBeCloseTo (0.29, 5);
  });

  it ('as notas tocam onde o groove manda, na intensidade da música', () => {
    const p: Project = { name: 'g', bpm: 120, tracks: [] };
    const t = newTrack (p, 'drums');
    const beat = newStepClip (0, 1);
    beat.rows[3].steps[1] = true;   // the second sixteenth
    t.clips.push (beat);
    expect (eventsBetween (p, 0, 4)[0].time).toBeCloseTo (0.25, 6);
    beat.groove = 'sw16-66';
    expect (eventsBetween (p, 0, 4)[0].time).toBeCloseTo (0.25 + 0.32 * 0.25, 5);
    p.grooveAmount = 0.5;
    expect (eventsBetween (p, 0, 4)[0].time).toBeCloseTo (0.25 + 0.16 * 0.25, 5);
    // Picked by where they are written: a note pushed past the window still plays once
    p.grooveAmount = 1;
    const a = eventsBetween (p, 0, 0.3), b = eventsBetween (p, 0.3, 4);
    expect (a.length + b.length).toBe (1);
  });

  it ('fixar o groove move as notas e aplica os acentos (como o app)', () => {
    const p: Project = { name: 'g', bpm: 120, tracks: [] };
    const c = newMidiClip (0, 4);
    c.notes.push ({ pitch: 64, start: 0.25, length: 0.2, velocity: 100 }, { pitch: 64, start: 0.5, length: 0.2, velocity: 100 });
    c.groove = 'sw16-66';
    commitMidiGroove (p, c);
    expect (c.notes[0].start).toBeCloseTo (0.33, 4);
    expect (c.notes[1].start).toBeCloseTo (0.5, 4);
    expect (c.notes[0].velocity).toBe (85);   // the off step's accent
    expect (c.groove).toBeUndefined();
    const s = newStepClip (0, 1);
    s.rows[0].steps[1] = true;
    s.groove = 'boombap';
    commitStepGroove (p, s);
    expect (s.rows[0].vel![1]).toBe (79);   // 127 x 0.62
    expect (s.groove).toBe ('boombap');
  });

  it ('tirar o groove de um clipe tocado e usar em outro', () => {
    const p = createDemo();
    const c = newMidiClip (0, 4);
    for (let i = 0; i < 16; ++i) c.notes.push ({ pitch: 60, start: i * 0.25 + (i % 2 ? 0.05 : 0), length: 0.1, velocity: i % 4 === 0 ? 110 : 70 });
    const g = extractGroove (c, 'Tocado');
    expect (g.timing[1]).toBeCloseTo (0.2, 3);
    expect (g.id).toMatch (/^c[0-9a-f]{6}$/);
    addGrooveToSong (p, g);
    const back = parseImpdaw (toImpdaw (p));
    expect (back.grooves?.[0]).toMatchObject ({ id: g.id, name: 'Tocado', stepsPerBeat: 4 });
  });
});

describe ('pads no navegador', () => {
  it ('mexer nos pads, trocar o kit e voltar ao kit puro', () => {
    const p: Project = { name: 'pads', bpm: 120, tracks: [] };
    const t = newTrack (p, 'drums');
    t.clips.push (newStepClip (0, 1));
    expect (t.pads).toBeUndefined();
    setPadValue (t, 38, 'gain', -6);
    expect (t.pads?.find (x => x.note === 38)?.gain).toBe (-6);
    setPadValue (t, 38, 'gain', 0);
    expect (t.pads).toBeUndefined();   // the kit's own again: nothing extra in the file
    setPadSound (t, 37, 'impkit:eletronico/clap.wav', 'Palmas (Eletrônico)');
    changeKit (t, 'lofi');
    expect (t.pads?.find (x => x.note === 37)?.sample).toBe ('impkit:lofi/clap.wav');   // kit sounds follow the kit, as in the app
    const note = addPad (t, 'cowbell (k3f9).wav', 'cowbell');
    expect (note).toBe (40);
    expect ((t.clips[0] as { rows: { note: number }[] }).rows.map (r => r.note)).toContain (40);
    removePad (t, 37);
    expect (t.pads?.some (x => x.note === 37)).toBe (false);
    expect ((t.clips[0] as { rows: { note: number }[] }).rows.some (r => r.note === 37)).toBe (false);
  });
});

/** The LITE song the app opens in ImpTests (testLiteFase6): pads, grooves, tools. */
function liteFase6 (): Project {
  const p: Project = { name: 'lite-fase6', bpm: 120, tracks: [] };
  const drums = newTrack (p, 'drums', 'Bateria');
  drums.kit = 'acustico';
  const beat = newStepClip (0, 2);
  beat.rows[4].steps[0] = true;    // open hat at 0
  beat.rows[3].steps[4] = true;    // closed hat at 0.5 s: chokes it
  beat.rows[1].steps[9] = true;    // snare on the second sixteenth of beat 3, swung
  beat.groove = 'sw16-66';
  drums.clips.push (beat);
  setPadValue (drums, 38, 'gain', -6);
  setPadValue (drums, 38, 'pan', -1);
  setPadValue (drums, 38, 'tune', -12);
  setPadValue (drums, 39, 'gated', true);
  setPadValue (drums, 45, 'choke', 3);
  setPadSound (drums, 49, 'impkit:808/crash.wav', 'Prato (808)');
  removePad (drums, 37);
  addPad (drums, 'lite-fase6 - áudio/cowbell (k3f9).wav', 'cowbell');

  const keys = newTrack (p, 'instrument', 'Teclado');
  const c = newMidiClip (0, 4);
  for (let i = 0; i < 16; ++i) c.notes.push ({ pitch: 60 + i % 8, start: i * 0.25 + (i % 2 ? 0.06 : 0), length: 0.15, velocity: i % 4 === 0 ? 115 : 80 });
  const g = extractGroove (c, 'Groove da web');
  g.id = 'cweb001';
  addGrooveToSong (p, g);
  c.groove = 'cweb001';
  keys.clips.push (c);
  const melody = newMidiClip (4, 4);
  MT.generateMelody (melody, { scale: { key: 2, scale: 1 }, low: 60, high: 76, stepBeats: 0.25, density: 0.6, lengthBeats: 4, seed: 99 });
  melody.groove = 'boombap';
  keys.clips.push (melody);
  p.grooveAmount = 0.5;
  return p;
}

describe ('a LITE escreve a Fase 1 para o app', () => {
  it ('projeto da LITE com pads e grooves, que o app abre (ImpTests lê a fixture)', () => {
    const p = liteFase6();
    const text = toImpdaw (p);
    if (process.env.UPDATE_FIXTURES) writeFileSync (fixture ('lite-fase6.impdaw'), text);
    expect (text).toBe (readFileSync (fixture ('lite-fase6.impdaw'), 'utf8'));
    expect (text).toContain ('<PAD note="38" name="Caixa" gain="-6" pan="-1" tune="-12"/>');
    expect (text).toContain ('impGroove="sw16-66"');
    const back = parseImpdaw (text, p.name);
    expect (back.tracks[0].pads).toEqual (p.tracks[0].pads);
    expect (back.grooves).toEqual (p.grooves);
    expect (back.grooveAmount).toBe (0.5);
  });
});

export { liteFase6 };
export type { Track };
