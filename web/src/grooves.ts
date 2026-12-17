// The groove pool, as the app's Grooves: timing feels (swing, a lazy boom bap, a pushed funk)
// that MIDI clips and drum patterns play with, without moving their notes. One amount for the
// whole song sets how strongly every groove is felt; "Fixar" writes a groove into the notes.
// Same grooves, same names and the same timing as the app (Tracktion's groove templates).
import type { MidiClip, Project, StepClip } from './project';
import { roundToInt } from './miditools';

export interface Groove {
  id: string;
  name: string;
  stepsPerBeat: number;   // 4 = sixteenths, 2 = eighths
  timing: number[];       // per step, how late as a share of the step (-0.5..0.5)
  accent: number[];       // per step, velocity scale (1 = as written)
}

const at = (v: number[], i: number, fallback: number) => (v.length ? v[((i % v.length) + v.length) % v.length] : fallback);
export const timingAt = (g: Groove, step: number) => at (g.timing, step, 0);
export const accentAt = (g: Groove, step: number) => at (g.accent, step, 1);

/** MPC-style swing: 50 = straight, 66 = triplet feel, up to 75. */
export function swing (percent: number, stepsPerBeat: number): Groove {
  percent = Math.max (50, Math.min (75, Math.round (percent)));
  const late = Math.fround (percent / 100 * 2 - 1);   // the off step, in steps (the app keeps 32-bit floats)
  const unit = stepsPerBeat === 2 ? '8' : '16';
  return { id: `sw${unit}-${percent}`, name: `Swing ${percent}% (1/${unit})`, stepsPerBeat, timing: [0, late], accent: [1, 0.85] };
}

const make = (id: string, name: string, timing: number[], accent: number[]): Groove => ({ id, name, stepsPerBeat: 4, timing, accent });

export const builtInGrooves: Groove[] = [
  ...[54, 58, 62, 66, 71].map (p => swing (p, 4)),
  ...[58, 66].map (p => swing (p, 2)),
  make ('boombap', 'Boom bap (atrasado)', [0, 0.14, 0.06, 0.18, 0.04, 0.16, 0.08, 0.2], [1, 0.62, 0.85, 0.6, 0.95, 0.6, 0.82, 0.62]),
  make ('lofi', 'Lo-fi (bêbado)', [0, 0.22, 0.1, 0.28, 0.06, 0.24, 0.14, 0.3, 0.02, 0.2, 0.12, 0.26, 0.08, 0.25, 0.1, 0.32],
        [1, 0.55, 0.8, 0.6, 0.9, 0.55, 0.75, 0.6, 0.95, 0.5, 0.8, 0.6, 0.9, 0.55, 0.75, 0.65]),
  make ('funk', 'Funk carioca (tamborzão)', [0, 0.02, -0.03, 0.06, 0, 0.04, -0.02, 0.05], [1, 0.6, 0.7, 0.95, 0.65, 0.7, 0.95, 0.6]),
  make ('house', 'House (shuffle)', [0, 0.1, 0, 0.12], [1, 0.65, 0.9, 0.7]),
  make ('dembow', 'Reggaeton (dembow)', [0, 0, 0, 0.05, 0, 0, 0.04, 0], [1, 0.55, 0.6, 0.95, 0.7, 0.55, 0.95, 0.6]),
  make ('trap', 'Trap (chimbal empurrado)', [0, -0.04, 0.02, -0.05], [1, 0.7, 0.85, 0.72]),
].map (g => ({ ...g, timing: g.timing.map (Math.fround), accent: g.accent.map (Math.fround) }));

/** Built-ins plus the ones extracted in this song. */
export const allGrooves = (p: Project): Groove[] => [...builtInGrooves, ...(p.grooves ?? [])];
export const findGroove = (p: Project, id: string | undefined) => (id ? allGrooves (p).find (g => g.id === id) : undefined);
export const grooveAmount = (p: Project) => Math.max (0, Math.min (1, p.grooveAmount ?? 1));

/** Where a song beat lands with a groove at an amount (as Tracktion plays a groove template). */
export function applyGroove (g: Groove, beat: number, amount: number): number {
  const stepLen = 1 / g.stepsPerBeat;
  const pos = beat / stepLen;
  const index = Math.floor (pos + 1e-9);
  const frac = pos - index;
  // Tracktion keeps the lateness as a 32-bit float, clamped to a whole step either way
  const late = Math.max (-0.5, Math.min (0.5, timingAt (g, index))) * amount;
  const nextLate = Math.max (-0.5, Math.min (0.5, timingAt (g, index + 1))) * amount;
  return (index + late + frac * (1 + nextLate - late)) * stepLen;
}

/** The groove a clip plays with, and how strongly (null = straight). */
export function clipFeel (p: Project, c: { groove?: string }): { g: Groove; amount: number } | null {
  const g = findGroove (p, c.groove);
  const amount = grooveAmount (p);
  return g && amount > 0 ? { g, amount } : null;
}

const newGrooveId = () => 'c' + Math.floor (Math.random() * 0xffffff).toString (16).padStart (6, '0');

/** The feel of a played clip: for each sixteenth of a bar, how early or late and how loud its
    notes are on average, compared with the grid. */
export function extractGroove (c: MidiClip, name: string): Groove {
  const steps = 16, step = 0.25;
  const lateSum = new Array (steps).fill (0), velSum = new Array (steps).fill (0), count = new Array (steps).fill (0);
  let velTotal = 0, notes = 0;
  for (const n of c.notes) {
    const g = Math.round (n.start / step);
    const i = ((g % steps) + steps) % steps;
    lateSum[i] += (n.start - g * step) / step;
    velSum[i] += n.velocity;
    ++count[i];
    velTotal += n.velocity;
    ++notes;
  }
  const meanVel = notes > 0 ? velTotal / notes : 100;
  const timing: number[] = [], accent: number[] = [];
  // Steps without notes borrow from the same place in other beats
  for (let i = 0; i < steps; ++i) {
    let late = 0, vel = meanVel;
    if (count[i] > 0) { late = lateSum[i] / count[i]; vel = velSum[i] / count[i]; }
    else {
      let ls = 0, vs = 0, k = 0;
      for (let j = i % 4; j < steps; j += 4) if (count[j] > 0) { ls += lateSum[j]; vs += velSum[j]; k += count[j]; }
      if (k > 0) { late = ls / k; vel = vs / k; }
    }
    // 4 decimals, as the app writes them in the song
    timing.push (Math.round (Math.max (-0.5, Math.min (0.5, late)) * 1e4) / 1e4);
    accent.push (Math.round (Math.max (0.3, Math.min (1.5, vel / Math.max (1, meanVel))) * 1e4) / 1e4);
  }
  return { id: newGrooveId(), name, stepsPerBeat: 4, timing, accent };
}

/** Keeps an extracted groove in the song. Returns its id. */
export function addGrooveToSong (p: Project, g: Groove): string {
  if (!g.id) g.id = newGrooveId();
  (p.grooves ??= []).push (g);
  return g.id;
}

/** Clips using each groove, for the pool's list. */
export function countGrooveUses (p: Project): Map<string, number> {
  const uses = new Map<string, number>();
  for (const t of p.tracks)
    for (const c of [...t.clips, ...Object.values (t.slots ?? {})])
      if (c.type !== 'audio' && c.groove) uses.set (c.groove, (uses.get (c.groove) ?? 0) + 1);
  return uses;
}

/** Moves the notes to where the groove plays them and applies its accents (at the song's
    amount), then takes the groove off the clip. Uses the clip's own beats, as the app does. */
export function commitMidiGroove (p: Project, c: MidiClip) {
  const g = findGroove (p, c.groove);
  delete c.groove;
  if (!g) return;
  const amount = grooveAmount (p);
  const stepLen = 1 / g.stepsPerBeat;
  for (const n of c.notes) {
    const s = n.start, e = n.start + n.length;
    const ns = applyGroove (g, s, amount);
    const ne = Math.max (ns + 1 / 64, applyGroove (g, e, amount));
    const accent = 1 + (accentAt (g, Math.round (s / stepLen)) - 1) * amount;
    n.start = Math.max (0, ns);
    n.length = ne - ns;
    n.velocity = Math.max (1, Math.min (127, roundToInt (n.velocity * accent)));
  }
}

/** Steps can't move in time: the groove's accents go into the step velocities. */
export function commitStepGroove (p: Project, c: StepClip) {
  const g = findGroove (p, c.groove);
  if (!g) return;
  const amount = grooveAmount (p);
  for (const r of c.rows)
    r.steps.forEach ((on, s) => {
      if (!on) return;
      const gs = Math.round (s * c.stepLength * g.stepsPerBeat);
      const accent = 1 + (accentAt (g, gs) - 1) * amount;
      r.vel ??= new Array (c.numSteps).fill (127);
      r.vel[s] = Math.max (1, Math.min (127, roundToInt ((r.vel[s] ?? 127) * accent)));
    });
}
