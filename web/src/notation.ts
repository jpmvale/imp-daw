// Sheet music from MIDI notes, a port of the app's Notation (src/model/Notation.cpp): quantises
// the notes, splits them into measures and note values that can be written (ties across beats
// and bar lines), spells the pitches in the key, beams eighths and shorter by beat, and splits
// piano parts on two staves. The same score feeds the view (score-layout.ts) and MusicXML.
import type { Scale } from './scales';
import { isOn } from './scales';

const eps = 1e-6;
const naturalPc = [0, 2, 4, 5, 7, 9, 11];
const sharpOrder = [3, 0, 4, 1, 5, 2, 6];   // F C G D A E B
const flatOrder = [6, 2, 5, 1, 4, 0, 3];    // B E A D G C F
const mod = (a: number, b: number) => ((a % b) + b) % b;
const floorDiv = (a: number, b: number) => Math.floor (a / b);

export interface NNote { start: number; length: number; pitch: number; velocity: number; source: number }

export type Clef = 'automatic' | 'treble' | 'bass' | 'piano' | 'percussion';

export interface KeySig { fifths: number; minor: boolean }

/** The key signature for the song's scale (modes use their parent major key). */
export function keyFor (s: Scale | undefined): KeySig {
  if (!isOn (s)) return { fifths: 0, minor: false };
  const modes: [number, boolean][] = [
    [0, false], [0, false], [3, true], [0, false], [3, true], [3, true],
    [10, true], [8, true], [7, false], [5, false], [3, true], [3, true],
  ];
  const [toMajor, minor] = modes[Math.max (0, Math.min (11, s.scale))];
  const relMajor = mod (s.key + toMajor, 12);
  const fifthsOf = [0, -5, 2, -3, 4, -1, 6, 1, -4, 3, -2, 5];
  const k = { fifths: fifthsOf[relMajor], minor };
  if (relMajor === 6 && minor) k.fifths = -6;   // E flat minor rather than D sharp minor
  return k;
}

/** Alteration (-1, 0, 1) the key gives each step (0 = C .. 6 = B). */
export function keyAlter (k: KeySig, step: number): number {
  for (let i = 0; i < Math.min (7, Math.abs (k.fifths)); ++i)
    if ((k.fifths > 0 ? sharpOrder[i] : flatOrder[i]) === step) return k.fifths > 0 ? 1 : -1;
  return 0;
}

/** "Sol maior", "Mi menor", "Dó maior"... */
export function describeKey (k: KeySig): string {
  const steps = ['Dó', 'Ré', 'Mi', 'Fá', 'Sol', 'Lá', 'Si'];
  const pc = mod ((k.minor ? 9 : 0) + 7 * k.fifths, 12);
  const step = mod ((k.minor ? 5 : 0) + 4 * k.fifths, 7);
  let alter = pc - naturalPc[step];
  if (alter > 6) alter -= 12;
  if (alter < -6) alter += 12;
  let name = steps[step];
  if (alter === 1) name += ' sustenido';
  if (alter === -1) name += ' bemol';
  return name + (k.minor ? ' menor' : ' maior');
}

export interface Spelling { step: number; alter: number; octave: number }
export const diatonicOf = (s: Spelling) => s.octave * 7 + s.step;

export function spell (pitch: number, key: KeySig): Spelling {
  const pc = mod (pitch, 12);
  const make = (step: number, alter: number): Spelling => ({ step, alter, octave: floorDiv (pitch - naturalPc[step] - alter, 12) - 1 });
  for (let step = 0; step < 7; ++step) {
    const a = keyAlter (key, step);
    if (mod (naturalPc[step] + a, 12) === pc) return make (step, a);
  }
  for (let step = 0; step < 7; ++step) if (naturalPc[step] === pc) return make (step, 0);
  // Sharp in sharp keys, flat in flat keys; in C: C#, E flat, F#, G#, B flat
  const sharp = key.fifths > 0 || (key.fifths === 0 && pc !== 3 && pc !== 10);
  for (let step = 0; step < 7; ++step) if (mod (naturalPc[step] + (sharp ? 1 : -1), 12) === pc) return make (step, sharp ? 1 : -1);
  return make (0, 0);
}

/** The pitch of a staff position (diatonic index) in the key: F in G major is F#. */
export function pitchOfDiatonic (diatonic: number, key: KeySig): number {
  const step = mod (diatonic, 7), octave = floorDiv (diatonic, 7);
  return (octave + 1) * 12 + naturalPc[step] + keyAlter (key, step);
}

/** Drum notes on the percussion staff (General MIDI). */
export interface DrumPlace { diatonic: number; cross: boolean; name: string }
export function drumPlace (pitch: number): DrumPlace {
  const at = (step: number, octave: number) => octave * 7 + step;
  switch (pitch) {
    case 35: case 36: return { diatonic: at (3, 4), cross: false, name: 'Bumbo' };
    case 38: case 40: return { diatonic: at (0, 5), cross: false, name: 'Caixa' };
    case 37: return { diatonic: at (0, 5), cross: true, name: 'Aro' };
    case 39: return { diatonic: at (1, 5), cross: true, name: 'Palmas' };
    case 42: return { diatonic: at (4, 5), cross: true, name: 'Chimbal fechado' };
    case 44: return { diatonic: at (1, 4), cross: true, name: 'Chimbal no pedal' };
    case 46: return { diatonic: at (4, 5), cross: true, name: 'Chimbal aberto' };
    case 49: case 57: case 52: case 55: return { diatonic: at (5, 5), cross: true, name: 'Prato de ataque' };
    case 51: case 59: case 53: return { diatonic: at (3, 5), cross: true, name: 'Prato de condução' };
    case 48: case 50: return { diatonic: at (2, 5), cross: false, name: 'Tom agudo' };
    case 45: case 47: return { diatonic: at (1, 5), cross: false, name: 'Tom médio' };
    case 41: case 43: return { diatonic: at (5, 4), cross: false, name: 'Surdo' };
    case 54: return { diatonic: at (2, 5), cross: true, name: 'Pandeirola' };
    case 56: return { diatonic: at (2, 5), cross: true, name: 'Cowbell' };
    default: return { diatonic: at (6, 4), cross: false, name: 'Percussão' };
  }
}

export type Value = 'whole' | 'half' | 'quarter' | 'eighth' | 'sixteenth' | 'thirtySecond';
const valueBeats: Record<Value, number> = { whole: 4, half: 2, quarter: 1, eighth: 0.5, sixteenth: 0.25, thirtySecond: 0.125 };
export const beatsOf = (v: Value) => valueBeats[v];
/** Beams or flags: 0 for quarter and longer. */
export const flagsOf = (v: Value) => (v === 'eighth' ? 1 : v === 'sixteenth' ? 2 : v === 'thirtySecond' ? 3 : 0);
export const musicXmlType = (v: Value) => ({ whole: 'whole', half: 'half', quarter: 'quarter', eighth: 'eighth', sixteenth: '16th', thirtySecond: '32nd' })[v];

export interface Duration { value: Value; dots: number }
export const durationBeats = (d: Duration) => beatsOf (d.value) * (d.dots === 1 ? 1.5 : d.dots === 2 ? 1.75 : 1);

/** Splits a stretch of a measure into note values that show the beats: nothing longer than a
    beat starts off the beat, short notes don't cross one, and in 4/4 only notes from the
    downbeat cross the middle of the bar. */
export function splitDurations (s: number, length: number, beatsPerMeasure: number): Duration[] {
  const candidates: Duration[] = [
    { value: 'whole', dots: 0 }, { value: 'half', dots: 1 }, { value: 'half', dots: 0 }, { value: 'quarter', dots: 1 }, { value: 'quarter', dots: 0 },
    { value: 'eighth', dots: 1 }, { value: 'eighth', dots: 0 }, { value: 'sixteenth', dots: 1 }, { value: 'sixteenth', dots: 0 }, { value: 'thirtySecond', dots: 0 },
  ];
  const allowed = (start: number, c: Duration) => {
    const d = durationBeats (c), end = start + d;
    if (d >= 1 - eps) {
      if (Math.abs (start - Math.round (start)) > eps) return false;
      if (c.value === 'whole' && (beatsPerMeasure !== 4 || start > eps)) return false;
      if (beatsPerMeasure === 4 && start > eps && start < 2 - eps && end > 2 + eps) return false;
      return true;
    }
    return Math.floor (start + eps) === Math.floor (end - eps);
  };
  const out: Duration[] = [];
  let remaining = length;
  while (remaining > eps) {
    const c = candidates.find (x => durationBeats (x) <= remaining + eps && allowed (s, x));
    if (!c) { if (remaining > 0.06) out.push ({ value: 'thirtySecond', dots: 0 }); break; }
    out.push (c);
    s += durationBeats (c);
    remaining -= durationBeats (c);
  }
  return out;
}

export interface NEvent {
  start: number;            // beats from the start of the score
  duration: Duration;       // as written
  length: number;           // beats (a whole-bar rest is a whole rest in any meter)
  pitches: number[];        // low to high; empty = rest
  sources: number[];
  tieToNext: boolean;
  tiedFromPrevious: boolean;
  beam: number;             // events with the same number (in a measure) are beamed
}
export const isRest = (e: NEvent) => e.pitches.length === 0;

export interface Measure { number: number; start: number; beats: number; showTime: boolean; staves: [NEvent[], NEvent[]] }

export interface Score {
  title: string; subtitle: string;
  clef: Exclude<Clef, 'automatic'>;
  key: KeySig;
  bpm: number;
  grid: number;
  measures: Measure[];
}
export const numStaves = (s: Score) => (s.clef === 'piano' ? 2 : 1);
export const staffClef = (s: Score, staff: number): Exclude<Clef, 'automatic' | 'piano'> =>
  (s.clef === 'piano' ? (staff === 0 ? 'treble' : 'bass') : s.clef);
export const scoreLength = (s: Score) => (s.measures.length ? s.measures[s.measures.length - 1].start + s.measures[s.measures.length - 1].beats : 0);

export interface Options {
  grid?: number; clef?: Clef; key?: KeySig; beatsPerBar?: number; bpm?: number;
  title?: string; subtitle?: string; splitPitch?: number;
}

/** The clef that fits the notes: treble, bass or both (piano). */
export function chooseClef (notes: { pitch: number }[]): 'treble' | 'bass' | 'piano' {
  if (!notes.length) return 'treble';
  let low = 0, high = 0;
  for (const n of notes) { if (n.pitch < 55) ++low; if (n.pitch > 64) ++high; }
  const count = notes.length;
  if (low * 5 >= count && high * 5 >= count) return 'piano';
  const sorted = notes.map (n => n.pitch).sort ((a, b) => a - b);
  return sorted[Math.floor (count / 2)] >= 59 ? 'treble' : 'bass';
}

interface Segment { start: number; end: number; pitches: number[]; sources: number[] }

/** Chords and rests of one staff, one after the other, covering [0, total). */
function segmentsOf (notes: NNote[], total: number): Segment[] {
  notes = [...notes].sort ((a, b) => (a.start !== b.start ? a.start - b.start : a.pitch - b.pitch));
  const out: Segment[] = [];
  let cursor = 0;
  for (let i = 0; i < notes.length;) {
    const s = notes[i].start;
    let j = i, end = s;
    const chord: Segment = { start: s, end: s, pitches: [], sources: [] };
    for (; j < notes.length && Math.abs (notes[j].start - s) < eps; ++j) {
      if (!chord.pitches.includes (notes[j].pitch)) { chord.pitches.push (notes[j].pitch); chord.sources.push (notes[j].source); }
      end = Math.max (end, notes[j].start + notes[j].length);
    }
    if (j < notes.length) end = Math.min (end, notes[j].start);
    end = Math.min (end, total);
    chord.end = end;
    if (s > cursor + eps) out.push ({ start: cursor, end: s, pitches: [], sources: [] });
    if (end > s + eps) { out.push (chord); cursor = end; }
    i = j;
  }
  if (total > cursor + eps) out.push ({ start: cursor, end: total, pitches: [], sources: [] });
  return out;
}

function beam (m: Measure, events: NEvent[]) {
  interface Group { first: number; last: number; beat: number; plainEighths: boolean }
  const groups: Group[] = [];
  events.forEach ((e, i) => {
    if (isRest (e) || flagsOf (e.duration.value) === 0) return;
    const beat = Math.floor (e.start - m.start + eps);
    const g = groups[groups.length - 1];
    if (g && g.last === i - 1 && g.beat === beat) {
      g.last = i;
      g.plainEighths = g.plainEighths && e.duration.value === 'eighth' && e.duration.dots === 0;
      return;
    }
    groups.push ({ first: i, last: i, beat, plainEighths: e.duration.value === 'eighth' && e.duration.dots === 0 });
  });
  // 4/4: two beats of plain eighths in the same half bar go under one beam
  const fullBeat = (x: Group) => x.plainEighths && x.last - x.first === 1;
  for (let g = 0; g + 1 < groups.length; ++g) {
    const a = groups[g], b = groups[g + 1];
    if (m.beats === 4 && a.beat % 2 === 0 && b.beat === a.beat + 1 && b.first === a.last + 1 && fullBeat (a) && fullBeat (b)) {
      a.last = b.last;
      a.plainEighths = false;
      groups.splice (g + 1, 1);
    }
  }
  let id = 0;
  for (const g of groups)
    if (g.last > g.first) { for (let i = g.first; i <= g.last; ++i) events[i].beam = id; ++id; }
}

export function build (input: NNote[], lengthBeats: number, o: Options = {}): Score {
  const clef = !o.clef || o.clef === 'automatic' ? chooseClef (input) : o.clef;
  const score: Score = {
    title: o.title ?? '', subtitle: o.subtitle ?? '', clef,
    key: clef === 'percussion' ? { fifths: 0, minor: false } : (o.key ?? { fifths: 0, minor: false }),
    bpm: o.bpm ?? 120, grid: o.grid && o.grid > 0 ? o.grid : 0.25, measures: [],
  };
  // Quantise
  const g = score.grid;
  let last = 0;
  const notes = input.map (n => {
    const s = Math.round (n.start / g) * g;
    let e = Math.round ((n.start + n.length) / g) * g;
    if (e < s + g - eps) e = s + g;
    const start = Math.max (0, s);
    last = Math.max (last, e);
    return { ...n, start, length: e - start };
  });
  // Drums: each hit lasts until the next one (up to a beat), as drum parts are written
  if (clef === 'percussion' && notes.length) {
    const onsets = notes.map (n => n.start).sort ((a, b) => a - b);
    for (const n of notes) {
      const next = onsets.find (x => x > n.start + eps);
      const until = next ?? Math.ceil (n.start + eps);
      n.length = Math.max (n.length, Math.min (until - n.start, 1));
    }
  }
  // Measures (n/4, one meter for the whole score)
  const bpb = Math.max (1, o.beatsPerBar ?? 4);
  const wanted = Math.max (lengthBeats, last, 1);
  let start = 0;
  while (start < wanted - eps) {
    score.measures.push ({ number: score.measures.length + 1, start, beats: bpb, showTime: score.measures.length === 0, staves: [[], []] });
    start += bpb;
  }
  const total = start;
  // Staves
  const staffNotes: [NNote[], NNote[]] = [[], []];
  const split = o.splitPitch ?? 60;
  for (const n of notes) {
    if (n.start >= total - eps) continue;
    staffNotes[clef === 'piano' && n.pitch < split ? 1 : 0].push (n);
  }
  for (let staff = 0; staff < numStaves (score); ++staff) {
    let mi = 0;
    for (const seg of segmentsOf (staffNotes[staff], total)) {
      const pieces: NEvent[] = [];
      let s = seg.start;
      while (s < seg.end - eps) {
        while (mi + 1 < score.measures.length && score.measures[mi + 1].start <= s + eps) ++mi;
        while (mi > 0 && score.measures[mi].start > s + eps) --mi;
        const m = score.measures[mi];
        const pieceEnd = Math.min (seg.end, m.start + m.beats);
        const inMeasure = s - m.start;
        if (!seg.pitches.length && inMeasure < eps && pieceEnd >= m.start + m.beats - eps) {
          // A whole bar of silence: the whole rest, whatever the meter
          pieces.push ({ start: s, duration: { value: 'whole', dots: 0 }, length: m.beats, pitches: [], sources: [], tieToNext: false, tiedFromPrevious: false, beam: -1 });
        } else {
          let t = s;
          for (const d of splitDurations (inMeasure, pieceEnd - s, m.beats)) {
            pieces.push ({ start: t, duration: d, length: durationBeats (d), pitches: [...seg.pitches], sources: [...seg.sources], tieToNext: false, tiedFromPrevious: false, beam: -1 });
            t += durationBeats (d);
          }
        }
        s = pieceEnd;
      }
      if (seg.pitches.length) pieces.forEach ((p, i) => { p.tieToNext = i + 1 < pieces.length; p.tiedFromPrevious = i > 0; });
      for (const e of pieces) {
        let k = 0;
        while (k + 1 < score.measures.length && score.measures[k + 1].start <= e.start + eps) ++k;
        score.measures[k].staves[staff].push (e);
      }
    }
  }
  // Chords low to high
  for (const m of score.measures) for (const st of m.staves) for (const e of st) {
    const order = e.pitches.map ((p, i) => i).sort ((a, b) => e.pitches[a] - e.pitches[b]);
    e.pitches = order.map (i => e.pitches[i]); e.sources = order.map (i => e.sources[i]);
  }
  for (const m of score.measures) for (let staff = 0; staff < 2; ++staff) beam (m, m.staves[staff]);
  return score;
}

/** Krumhansl-style guess is in scales.ts; here: the key from the song's scale or the notes. */
export function keyOf (scale: Scale | undefined, notes: { pitch: number; length: number }[], detect: (n: { pitch: number; length: number }[]) => Scale): KeySig {
  if (isOn (scale)) return keyFor (scale);
  return notes.length ? keyFor (detect (notes)) : keyFor (undefined);
}

// ---------------------------------------------------------------- MusicXML

const divisions = 8;   // per quarter: 32nd notes are 1
const stepNames = ['C', 'D', 'E', 'F', 'G', 'A', 'B'];
const toDivisions = (beats: number) => Math.round (beats * divisions);
const accidentalName = (alter: number) => (alter === -2 ? 'flat-flat' : alter === -1 ? 'flat' : alter === 1 ? 'sharp' : alter === 2 ? 'double-sharp' : 'natural');
const esc = (s: string) => s.replace (/&/g, '&amp;').replace (/</g, '&lt;').replace (/>/g, '&gt;').replace (/"/g, '&quot;');

export interface Part { name: string; score: Score; midiProgram?: number }

/** MusicXML 4.0 (partwise), as the app writes it: opens in MuseScore, Sibelius, Finale, Dorico. */
export function writeMusicXml (parts: Part[], title: string, date = new Date()): string {
  const out: string[] = [];
  const w = (s: string) => out.push (s);
  w ('<?xml version="1.0" encoding="UTF-8"?>');
  w ('<!DOCTYPE score-partwise PUBLIC "-//Recordare//DTD MusicXML 4.0 Partwise//EN" "http://www.musicxml.org/dtds/partwise.dtd">');
  w ('<score-partwise version="4.0">');
  if (title) w (`  <work><work-title>${esc (title)}</work-title></work>`);
  w (`  <identification><encoding><software>Imp LITE</software><encoding-date>${date.toISOString().slice (0, 10)}</encoding-date></encoding></identification>`);
  w ('  <part-list>');
  const drumIds: Map<number, string>[] = parts.map (() => new Map());
  parts.forEach ((p, i) => {
    const id = `P${i + 1}`;
    w (`    <score-part id="${id}">`);
    w (`      <part-name>${esc (p.name || id)}</part-name>`);
    if (p.score.clef === 'percussion') {
      const used = [...new Set (p.score.measures.flatMap (m => m.staves[0].flatMap (e => e.pitches)))].sort ((a, b) => a - b);
      for (const q of used) {
        const iid = `${id}-I${q}`;
        drumIds[i].set (q, iid);
        w (`      <score-instrument id="${iid}"><instrument-name>${esc (drumPlace (q).name)}</instrument-name></score-instrument>`);
      }
      for (const q of used) w (`      <midi-instrument id="${drumIds[i].get (q)}"><midi-channel>10</midi-channel><midi-unpitched>${q + 1}</midi-unpitched></midi-instrument>`);
    } else if (p.midiProgram && p.midiProgram > 0) {
      const ch = (i % 15) + 1 + (i % 15 >= 9 ? 1 : 0);
      w (`      <score-instrument id="${id}-I1"><instrument-name>${esc (p.name)}</instrument-name></score-instrument>`);
      w (`      <midi-instrument id="${id}-I1"><midi-channel>${ch}</midi-channel><midi-program>${p.midiProgram}</midi-program></midi-instrument>`);
    }
    w ('    </score-part>');
  });
  w ('  </part-list>');
  parts.forEach ((p, i) => {
    w (`  <part id="P${i + 1}">`);
    p.score.measures.forEach ((_, mi) => writeMeasure (w, p.score, mi, drumIds[i]));
    w ('  </part>');
  });
  w ('</score-partwise>');
  return out.join ('\n') + '\n';
}

function writeMeasure (w: (s: string) => void, score: Score, mi: number, drumIds: Map<number, string>) {
  const m = score.measures[mi];
  const drums = score.clef === 'percussion';
  const staves = numStaves (score);
  w (`    <measure number="${m.number}">`);
  if (mi === 0 || m.showTime) {
    w ('      <attributes>');
    if (mi === 0) {
      w (`        <divisions>${divisions}</divisions>`);
      w (`        <key><fifths>${score.key.fifths}</fifths><mode>${score.key.minor ? 'minor' : 'major'}</mode></key>`);
    }
    w (`        <time><beats>${m.beats}</beats><beat-type>4</beat-type></time>`);
    if (mi === 0) {
      if (staves === 2) w ('        <staves>2</staves>');
      for (let staff = 0; staff < staves; ++staff) {
        const c = staffClef (score, staff), num = staves === 2 ? ` number="${staff + 1}"` : '';
        if (c === 'percussion') w (`        <clef${num}><sign>percussion</sign></clef>`);
        else if (c === 'bass') w (`        <clef${num}><sign>F</sign><line>4</line></clef>`);
        else w (`        <clef${num}><sign>G</sign><line>2</line></clef>`);
      }
    }
    w ('      </attributes>');
  }
  if (mi === 0)
    w (`      <direction placement="above"><direction-type><metronome><beat-unit>quarter</beat-unit><per-minute>${Math.round (score.bpm)}</per-minute></metronome></direction-type><sound tempo="${score.bpm.toFixed (2)}"/></direction>`);

  for (let staff = 0; staff < staves; ++staff) {
    if (staff > 0) w (`      <backup><duration>${toDivisions (m.beats)}</duration></backup>`);
    const events = m.staves[staff];
    const current = new Map<number, number>();
    const voice = staff === 0 ? 1 : 5;
    const staffTag = staves === 2 ? `<staff>${staff + 1}</staff>` : '';
    events.forEach ((e, i) => {
      if (isRest (e)) {
        const wholeBar = e.duration.value === 'whole' && e.length >= m.beats - eps;
        const type = wholeBar ? '' : `<type>${musicXmlType (e.duration.value)}</type>${'<dot/>'.repeat (e.duration.dots)}`;
        w (`      <note><rest${wholeBar ? ' measure="yes"' : ''}/><duration>${toDivisions (e.length)}</duration><voice>${voice}</voice>${type}${staffTag}</note>`);
        return;
      }
      const flagsAt = (k: number) => (k >= 0 && k < events.length && events[k].beam === e.beam && e.beam >= 0 ? flagsOf (events[k].duration.value) : 0);
      const hasPrev = i > 0 && events[i - 1].beam === e.beam && e.beam >= 0;
      const hasNext = i + 1 < events.length && events[i + 1].beam === e.beam && e.beam >= 0;
      const flags = flagsOf (e.duration.value);
      e.pitches.forEach ((pitch, k) => {
        let s = '      <note>';
        if (k > 0) s += '<chord/>';
        if (drums) {
          const place = drumPlace (pitch);
          s += `<unpitched><display-step>${stepNames[mod (place.diatonic, 7)]}</display-step><display-octave>${Math.floor (place.diatonic / 7)}</display-octave></unpitched>`;
        } else {
          const sp = spell (pitch, score.key);
          s += `<pitch><step>${stepNames[sp.step]}</step>${sp.alter ? `<alter>${sp.alter}</alter>` : ''}<octave>${sp.octave}</octave></pitch>`;
        }
        s += `<duration>${toDivisions (e.length)}</duration>`;
        if (e.tiedFromPrevious) s += '<tie type="stop"/>';
        if (e.tieToNext) s += '<tie type="start"/>';
        if (drums && drumIds.has (pitch)) s += `<instrument id="${drumIds.get (pitch)}"/>`;
        s += `<voice>${voice}</voice><type>${musicXmlType (e.duration.value)}</type>${'<dot/>'.repeat (e.duration.dots)}`;
        if (!drums) {
          const sp = spell (pitch, score.key), d = diatonicOf (sp);
          const inEffect = current.has (d) ? current.get (d)! : keyAlter (score.key, sp.step);
          if (!e.tiedFromPrevious && inEffect !== sp.alter) s += `<accidental>${accidentalName (sp.alter)}</accidental>`;
          current.set (d, sp.alter);
        }
        if (e.duration.value !== 'whole') {
          const sum = e.pitches.reduce ((a, q) => a + (drums ? drumPlace (q).diatonic : diatonicOf (spell (q, score.key))), 0);
          const middle = drums ? 34 : staffClef (score, staff) === 'bass' ? 22 : 34;
          s += `<stem>${drums || sum / e.pitches.length < middle ? 'up' : 'down'}</stem>`;
        }
        if (drums && drumPlace (pitch).cross) s += '<notehead>x</notehead>';
        s += staffTag;
        if (k === 0 && e.beam >= 0)
          for (let level = 1; level <= flags; ++level) {
            const prev = hasPrev && flagsAt (i - 1) >= level, next = hasNext && flagsAt (i + 1) >= level;
            const type = prev && next ? 'continue' : next ? 'begin' : prev ? 'end' : (i === 0 || !hasPrev ? 'forward hook' : 'backward hook');
            s += `<beam number="${level}">${type}</beam>`;
          }
        if (e.tiedFromPrevious || e.tieToNext)
          s += `<notations>${e.tiedFromPrevious ? '<tied type="stop"/>' : ''}${e.tieToNext ? '<tied type="start"/>' : ''}</notations>`;
        w (s + '</note>');
      });
    });
  }
  if (mi + 1 === score.measures.length) w ('      <barline location="right"><bar-style>light-heavy</bar-style></barline>');
  w ('    </measure>');
}

