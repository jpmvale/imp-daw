// Piano roll tools that change many notes at once, a port of the app's MidiTools: humanise and
// randomise, transformations (strum, flam, chop, arpeggiate, reverse, mirror, legato) and
// generators (euclidean rhythms, a melody in the scale, variations). With the same seed they
// give the same notes as the app (JuceRandom is juce::Random). Beats are the clip's own beats.
import type { MidiClip, Note } from './project';
import { Scale, contains, isOn, isRoot, snap, step } from './scales';

/** juce::Random: the same numbers from the same seed as the app. */
export class JuceRandom {
  private seed: bigint;
  constructor (seed: Seed) { this.seed = BigInt.asUintN (64, BigInt (seed)); }
  nextInt (max?: number): number {
    this.seed = ((this.seed * 0x5deece66dn) + 11n) & 0xffffffffffffn;
    const v = Number (BigInt.asIntN (32, this.seed >> 16n));
    if (max === undefined) return v;
    return Number (((BigInt (v >>> 0)) * BigInt (max)) >> 32n);
  }
  nextDouble (): number { return (this.nextInt() >>> 0) / 4294967296; }
  nextBool (): boolean { return (this.nextInt() & 0x40000000) !== 0; }
}

export const newSeed = () => Math.floor (Math.random() * 2147483647);

const clampPitch = (p: number) => Math.max (0, Math.min (127, Math.round (p)));
const clampVel = (v: number) => Math.max (1, Math.min (127, roundToInt (v)));
/** juce::roundToInt: to the nearest whole number, halves to the even one (the FPU's way). */
export function roundToInt (x: number): number {
  const f = Math.floor (x), d = x - f;
  return d > 0.5 ? f + 1 : d < 0.5 ? f : (f % 2 === 0 ? f : f + 1);
}

/** The notes to change: the ones given, or every note of the clip (in time order). */
function resolve (c: MidiClip, which?: Note[]): Note[] {
  const notes = which?.length ? [...which] : [...c.notes];
  return notes.map ((n, i) => ({ n, i })).sort ((a, b) => a.n.start - b.n.start || a.i - b.i).map (x => x.n);
}

/** Notes that start together (within a small window), in time order, each group low to high. */
function chords (notes: Note[], window = 1 / 32): Note[][] {
  const sorted = notes.map ((n, i) => ({ n, i })).sort ((a, b) => a.n.start - b.n.start || a.n.pitch - b.n.pitch || a.i - b.i).map (x => x.n);
  const out: Note[][] = [];
  for (const n of sorted) {
    if (!out.length || n.start - out[out.length - 1][0].start > window) out.push ([]);
    out[out.length - 1].push (n);
  }
  for (const c of out) c.sort ((a, b) => a.pitch - b.pitch);
  return out;
}

function add (c: MidiClip, pitch: number, start: number, length: number, velocity: number): Note {
  const n: Note = { pitch: clampPitch (pitch), start: Math.max (0, start), length: Math.max (1 / 64, length), velocity: clampVel (velocity) };
  c.notes.push (n);
  return n;
}

function move (n: Note, start: number, length: number) {
  n.start = Math.max (0, start);
  n.length = Math.max (1 / 64, length);
}

const remove = (c: MidiClip, n: Note) => { const i = c.notes.indexOf (n); if (i >= 0) c.notes.splice (i, 1); };

/** -1..1, more often near 0. */
const nextGaussianish = (r: JuceRandom) => (r.nextDouble() + r.nextDouble() + r.nextDouble()) / 1.5 - 1;

// ---------------------------------------------------------------- humanise

export type Seed = number | bigint;
export interface Humanise { timingBeats: number; velocity: number; length: number; seed: Seed }
export const humaniseLevels: { name: string; timingBeats: number; velocity: number; length: number }[] = [
  { name: 'Leve', timingBeats: 0.012, velocity: 6, length: 0.05 },
  { name: 'Médio', timingBeats: 0.025, velocity: 12, length: 0.1 },
  { name: 'Forte', timingBeats: 0.045, velocity: 20, length: 0.18 },
];

/** Small random changes of timing, velocity and length, so it sounds played. */
export function humanise (c: MidiClip, which: Note[] | undefined, h: Humanise) {
  const r = new JuceRandom (h.seed);
  for (const n of resolve (c, which)) {
    const shift = nextGaussianish (r) * h.timingBeats;
    const len = n.length * (1 + nextGaussianish (r) * h.length);
    move (n, n.start + shift, len);
    n.velocity = clampVel (n.velocity + roundToInt (nextGaussianish (r) * h.velocity));
  }
}

/** Each note gets a random velocity between low and high (1-127). */
export function randomiseVelocity (c: MidiClip, which: Note[] | undefined, low: number, high: number, seed: Seed) {
  const r = new JuceRandom (seed);
  low = Math.max (1, Math.min (127, low));
  high = Math.max (low, Math.min (127, high));
  for (const n of resolve (c, which)) n.velocity = low + r.nextInt (high - low + 1);
}

// ---------------------------------------------------------------- transformations

/** Notes that start together are spread out, lowest first (or highest first when down). */
export function strum (c: MidiClip, which: Note[] | undefined, stepBeats: number, down: boolean) {
  for (const chord of chords (resolve (c, which))) {
    if (chord.length < 2) continue;
    if (down) chord.reverse();
    const start = chord[0].start;
    chord.forEach ((n, i) => {
      const end = n.start + n.length;
      const s = Math.min (start + i * stepBeats, end - 1 / 32);
      move (n, s, end - s);
    });
  }
}

/** A grace note (same pitch, softer) just before each note. Returns the new notes. */
export function flam (c: MidiClip, which: Note[] | undefined, beforeBeats: number): Note[] {
  const added: Note[] = [];
  for (const n of resolve (c, which)) {
    const s = n.start - beforeBeats;
    if (s < 0) continue;
    added.push (add (c, n.pitch, s, Math.min (beforeBeats, n.length), roundToInt (n.velocity * 0.6)));
  }
  return added;
}

/** Each note becomes `pieces` repeats of equal length. Returns all the pieces. */
export function chop (c: MidiClip, which: Note[] | undefined, pieces: number): Note[] {
  const out: Note[] = [];
  pieces = Math.max (2, Math.min (16, pieces));
  for (const n of resolve (c, which)) {
    const start = n.start, piece = n.length / pieces;
    move (n, start, piece);
    out.push (n);
    for (let i = 1; i < pieces; ++i) out.push (add (c, n.pitch, start + i * piece, piece, n.velocity));
  }
  return out;
}

export type ArpOrder = 'up' | 'down' | 'upDown';

/** Chords become arpeggios: across the chord's length, one note every rateBeats. */
export function arpeggiate (c: MidiClip, which: Note[] | undefined, rate: number, order: ArpOrder): Note[] {
  const out: Note[] = [];
  rate = Math.max (1 / 32, rate);
  for (const chord of chords (resolve (c, which))) {
    if (chord.length < 2) { out.push (...chord); continue; }
    const pitches = chord.map (n => n.pitch);
    const vel = Math.max (0, ...chord.map (n => n.velocity));
    const start = chord[0].start;
    const end = Math.max (start, ...chord.map (n => n.start + n.length));
    const pattern = [...pitches];
    if (order === 'down') pattern.reverse();
    else if (order === 'upDown') for (let i = pitches.length - 2; i > 0; --i) pattern.push (pitches[i]);
    for (const n of chord) remove (c, n);
    let i = 0;
    for (let t = start; t < end - 1e-6; t += rate, ++i) out.push (add (c, pattern[i % pattern.length], t, Math.min (rate, end - t), vel));
  }
  return out;
}

/** Plays the notes backwards in time (inside the span they cover). */
export function reverse (c: MidiClip, which?: Note[]) {
  const notes = resolve (c, which);
  if (!notes.length) return;
  const from = Math.min (...notes.map (n => n.start)), to = Math.max (...notes.map (n => n.start + n.length));
  for (const n of notes) move (n, from + (to - (n.start + n.length)), n.length);
}

/** Turns the melody upside down around its middle pitch (in the scale, if one is on). */
export function mirror (c: MidiClip, which: Note[] | undefined, scale: Scale | undefined) {
  const notes = resolve (c, which);
  if (!notes.length) return;
  const lo = Math.min (...notes.map (n => n.pitch)), hi = Math.max (...notes.map (n => n.pitch));
  for (const n of notes) {
    let p = lo + hi - n.pitch;
    if (isOn (scale)) p = snap (scale, p);
    n.pitch = clampPitch (p);
  }
}

/** Each note lasts until the next one starts (the last keeps its length). */
export function legato (c: MidiClip, which?: Note[]) {
  const groups = chords (resolve (c, which));
  for (let i = 0; i + 1 < groups.length; ++i) {
    const next = groups[i + 1][0].start;
    for (const n of groups[i]) move (n, n.start, next - n.start);
  }
}

// ---------------------------------------------------------------- generators

/** Euclidean pattern: `pulses` hits spread as evenly as possible over `steps`. */
export function euclid (pulses: number, steps: number, rotation = 0): boolean[] {
  steps = Math.max (1, Math.min (64, Math.round (steps)));
  pulses = Math.max (0, Math.min (steps, Math.round (pulses)));
  const out = Array.from ({ length: steps }, (_, i) => ((i * pulses) % steps) < pulses);
  rotation = ((rotation % steps) + steps) % steps;
  const k = (steps - rotation) % steps;
  return [...out.slice (k), ...out.slice (0, k)];
}

export const euclidRhythms: [number, number, string][] = [
  [3, 8, 'tresillo'], [5, 8, 'cinquillo'], [2, 5, ''], [3, 4, ''], [5, 12, ''], [7, 12, ''], [5, 16, 'bossa'], [7, 16, ''], [9, 16, ''],
];

/** A euclidean rhythm on one pitch over the clip's length, replacing the notes of that pitch. */
export function generateEuclid (c: MidiClip, pitch: number, pulses: number, steps: number, rotation: number,
                                stepBeats: number, lengthBeats: number, velocity: number): Note[] {
  for (const n of [...c.notes]) if (n.pitch === pitch && n.start < lengthBeats) remove (c, n);
  const out: Note[] = [];
  const pattern = euclid (pulses, steps, rotation);
  let i = 0;
  for (let t = 0; t < lengthBeats - 1e-6; t += stepBeats, ++i)
    if (pattern[i % pattern.length])
      // the first hit of each cycle a little louder
      out.push (add (c, pitch, t, stepBeats * 0.9, i % pattern.length === 0 ? velocity : roundToInt (velocity * 0.85)));
  return out;
}

export interface MelodyOptions { scale?: Scale; low: number; high: number; stepBeats: number; density: number; lengthBeats: number; seed: Seed }

/** A new melody in the scale (a random walk that prefers small steps and the strong beats).
    Replaces the clip's notes in that span. Same seed, same melody (as in the app). */
export function generateMelody (c: MidiClip, o: MelodyOptions): Note[] {
  const r = new JuceRandom (o.seed);
  const given: Scale | undefined = o.scale;
  const scale: Scale = given && given.scale > 0 ? given : { key: given?.key ?? 0, scale: 1 };
  const low = Math.min (o.low, o.high), high = Math.max (o.low, o.high);
  for (const n of [...c.notes]) if (n.start < o.lengthBeats) remove (c, n);

  const pitches: number[] = [];
  for (let p = low; p <= high; ++p) if (contains (scale, p)) pitches.push (p);
  if (!pitches.length) return [];

  // Start on the root nearest the middle of the range
  const mid = Math.trunc (pitches.length / 2);
  let index = mid;
  for (let k = 0; k < pitches.length; ++k)
    if (isRoot (scale, pitches[k]) && Math.abs (k - mid) < Math.abs (index - mid)) index = k;

  const out: Note[] = [];
  const numSteps = Math.max (1, Math.round (o.lengthBeats / o.stepBeats));
  const stepsPerBeat = Math.max (1, Math.round (1 / o.stepBeats));
  const starts: number[] = [];
  for (let s = 0; s < numSteps; ++s) {
    // Strong beats more likely; the very first step always plays
    const onBeat = s % stepsPerBeat === 0;
    const chance = s === 0 ? 1 : Math.max (0, Math.min (1, o.density * (onBeat ? 1.4 : 0.8)));
    if (r.nextDouble() < chance) starts.push (s);
  }
  starts.forEach ((s, k) => {
    const nextStart = k + 1 < starts.length ? starts[k + 1] : numSteps;
    const len = (nextStart - s) * o.stepBeats * (r.nextDouble() < 0.25 ? 0.5 : 0.95);
    // Mostly steps of one or two degrees, sometimes a leap, pulled back to the middle
    const pick = r.nextDouble();
    const m = pick < 0.35 ? 1 : pick < 0.6 ? 2 : pick < 0.8 ? 0 : 3 + r.nextInt (2);
    let up = r.nextBool();
    if (index < Math.trunc (pitches.length / 4)) up = true;
    if (index > Math.trunc (pitches.length * 3 / 4)) up = false;
    index = Math.max (0, Math.min (pitches.length - 1, index + (up ? m : -m)));
    const onBeat = s % stepsPerBeat === 0;
    const vel = (onBeat ? 100 : 82) + r.nextInt (12);
    out.push (add (c, pitches[index], s * o.stepBeats, len, vel));
  });
  return out;
}

/** A variation: some notes move by a scale step, some to a neighbouring step, a few drop out. */
export function vary (c: MidiClip, which: Note[] | undefined, scale: Scale | undefined, amount: number, grid: number, seed: Seed) {
  const r = new JuceRandom (seed);
  amount = Math.max (0, Math.min (1, amount));
  const notes = resolve (c, which);
  const keepOne = notes.length <= 2;
  for (const n of notes) {
    const roll = r.nextDouble();
    if (roll < amount * 0.35) {
      n.pitch = clampPitch (step (scale, n.pitch, r.nextBool() ? 1 : -1));
    } else if (roll < amount * 0.55) {
      const s = n.start + (r.nextBool() ? grid : -grid);
      if (s >= 0) move (n, s, n.length);
    } else if (roll < amount * 0.65 && !keepOne) {
      remove (c, n);
    }
  }
}
