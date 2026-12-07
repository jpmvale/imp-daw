// Scales for the piano roll: the song's key and scale (the same ones as the app's Scales and
// PitchDetect), snapping notes into the scale, stepping by degrees and guessing the key.

export interface Scale { key: number; scale: number }   // key: 0 = C .. 11 = B; scale: index in scaleNames (0 = chromatic)

export const keyNames = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];

export const scaleNames = [
  'Cromática (todas as notas)', 'Maior', 'Menor', 'Pentatônica maior', 'Pentatônica menor', 'Blues',
  'Dórica', 'Frígia', 'Lídia', 'Mixolídia', 'Menor harmônica', 'Menor melódica',
];

const steps: number[][] = [
  [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11],
  [0, 2, 4, 5, 7, 9, 11], [0, 2, 3, 5, 7, 8, 10],
  [0, 2, 4, 7, 9], [0, 3, 5, 7, 10], [0, 3, 5, 6, 7, 10],
  [0, 2, 3, 5, 7, 9, 10], [0, 1, 3, 5, 7, 8, 10], [0, 2, 4, 6, 7, 9, 11], [0, 2, 4, 5, 7, 9, 10],
  [0, 2, 3, 5, 7, 8, 11], [0, 2, 3, 5, 7, 9, 11],
];

export const scaleSteps = (scale: number) => steps[Math.max (0, Math.min (steps.length - 1, scale))];
export const isOn = (s: Scale | undefined): s is Scale => !!s && s.scale > 0;
const pitchClass = (s: Scale, pitch: number) => (((pitch - s.key) % 12) + 12) % 12;

export function describe (s: Scale | undefined): string {
  if (!isOn (s)) return 'Sem escala';
  return `${keyNames[s.key]} ${scaleNames[s.scale].toLowerCase()}`;
}

export function contains (s: Scale | undefined, pitch: number): boolean {
  if (!isOn (s)) return true;
  return scaleSteps (s.scale).includes (pitchClass (s, pitch));
}

export const isRoot = (s: Scale | undefined, pitch: number) => isOn (s) && pitchClass (s, pitch) === 0;

/** The nearest note of the scale (within a tritone; ties go down, as in the app). */
export function snap (s: Scale | undefined, pitch: number): number {
  if (!isOn (s)) return pitch;
  const centre = Math.round (pitch);
  let best = centre, bestDist = 1e9;
  for (let note = centre - 6; note <= centre + 6; ++note) {
    if (!contains (s, note)) continue;
    const d = Math.abs (note - pitch);
    if (d < bestDist - 1e-9) { bestDist = d; best = note; }
  }
  return Math.max (0, Math.min (127, best));
}

/** Moves a pitch by scale degrees (semitones without a scale). */
export function step (s: Scale | undefined, pitch: number, degrees: number): number {
  if (!isOn (s) || degrees === 0) return Math.max (0, Math.min (127, pitch + degrees));
  const dir = degrees > 0 ? 1 : -1;
  let p = pitch, left = Math.abs (degrees);
  if (!contains (s, p)) {   // off the scale: the first scale note that way is the first step
    while (p > 0 && p < 127 && !contains (s, p)) p += dir;
    --left;
  }
  while (left > 0 && p > 0 && p < 127) {
    p += dir;
    while (p > 0 && p < 127 && !contains (s, p)) p += dir;
    --left;
  }
  return Math.max (0, Math.min (127, p));
}

// Krumhansl-Kessler key profiles
const major = [6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88];
const minor = [6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17];

function correlation (a: number[], b: number[]) {
  const ma = a.reduce ((x, y) => x + y, 0) / 12, mb = b.reduce ((x, y) => x + y, 0) / 12;
  let num = 0, da = 0, db = 0;
  for (let i = 0; i < 12; ++i) { num += (a[i] - ma) * (b[i] - mb); da += (a[i] - ma) ** 2; db += (b[i] - mb) ** 2; }
  return da > 0 && db > 0 ? num / Math.sqrt (da * db) : 0;
}

/** Guesses major or minor key from notes, weighted by length. Fewer than 3 notes: no scale. */
export function detect (notes: { pitch: number; length: number }[]): Scale {
  if (notes.length < 3) return { key: 0, scale: 0 };
  const hist = new Array (12).fill (0);
  for (const n of notes) hist[((n.pitch % 12) + 12) % 12] += Math.max (0.125, n.length);
  let best: Scale = { key: 0, scale: 1 }, bestR = -2;
  for (let key = 0; key < 12; ++key)
    for (const [scale, profile] of [[1, major], [2, minor]] as const) {
      const rotated = Array.from ({ length: 12 }, (_, i) => profile[((i - key) % 12 + 12) % 12]);
      const r = correlation (hist, rotated);
      if (r > bestR + 1e-9) { bestR = r; best = { key, scale }; }
    }
  return best;
}
