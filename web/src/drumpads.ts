// The pads of a drum track, as the app's DrumPads: each row of the step sequencer is a note,
// played by one pad (a sound with its volume, pan, tuning, choke group and mode).
import { Pad, StepClip, Track, defaultPads, drumRows, isDefaultPads, kitSound, kitSoundSource, padsOf } from './project';

/** The track's pads, made editable (the kit's defaults the first time). */
export function editPads (t: Track): Pad[] {
  return (t.pads ??= defaultPads());
}

/** Back to "no pads" when they are the kit's own again, so the file stays as before. */
export function tidyPads (t: Track) {
  if (t.pads && isDefaultPads (t.pads)) delete t.pads;
}

export const stepClipsOf = (t: Track): StepClip[] =>
  [...t.clips, ...Object.values (t.slots ?? {})].filter ((c): c is StepClip => c.type === 'step');

/** Next note no pad or row uses, from C1 (36) up, then down (as the app picks). */
export function freeNote (t: Track): number {
  const used = new Set<number> (padsOf (t).map (p => p.note));
  for (const c of stepClipsOf (t)) for (const r of c.rows) used.add (r.note);
  for (let n = 36; n < 128; ++n) if (!used.has (n)) return n;
  for (let n = 35; n >= 0; --n) if (!used.has (n)) return n;
  return -1;
}

function renameRows (t: Track, note: number, name: string) {
  for (const c of stepClipsOf (t)) for (const r of c.rows) if (r.note === note) r.name = name;
}

/** Puts a sound on the pad of a note (sample: a sound file's name, an "impkit:" sound, or
    undefined for the track kit's own). Renames the rows. */
export function setPadSound (t: Track, note: number, sample: string | undefined, name: string) {
  const pads = editPads (t);
  let pad = pads.find (p => p.note === note);
  if (!pad) pads.push (pad = { note, name });
  if (sample && sample !== kitSoundSource (t.kit ?? 'eletronico', note)) pad.sample = sample; else delete pad.sample;
  pad.name = name;
  renameRows (t, note, name);
  tidyPads (t);
}

/** A new row with this sound on every pattern of the track, on the next free note. Returns the note. */
export function addPad (t: Track, sample: string, name: string): number {
  const note = freeNote (t);
  if (note < 0) return -1;
  for (const c of stepClipsOf (t))
    c.rows.push ({ note, name, steps: new Array (c.numSteps).fill (false) });
  editPads (t).push ({ note, name, sample });
  return note;
}

/** Takes the row out of the patterns and the pad out of the kit. */
export function removePad (t: Track, note: number) {
  for (const c of stepClipsOf (t)) c.rows = c.rows.filter (r => r.note !== note);
  t.pads = editPads (t).filter (p => p.note !== note);
  tidyPads (t);
}

/** Changes one pad setting (gain, pan, tune, choke, gated); 0 / false take it off. */
export function setPadValue<K extends 'gain' | 'pan' | 'tune' | 'choke' | 'gated'> (t: Track, note: number, key: K, value: Pad[K]) {
  const pad = editPads (t).find (p => p.note === note);
  if (!pad) return;
  if (!value) delete pad[key]; else pad[key] = value;
  tidyPads (t);
}

/** Another kit for the track: pads with a kit's sound take the new kit's (the same sound file,
    as the app's setDrumKit), pads with the user's own sounds keep them. */
export function changeKit (t: Track, kit: string) {
  t.kit = kit;
  for (const pad of t.pads ?? []) {
    const k = pad.sample ? kitSound (pad.sample) : null;
    if (k) pad.sample = kitSoundSource (kit, k.note) ?? pad.sample;
    if (pad.sample === kitSoundSource (kit, pad.note)) delete pad.sample;
  }
  tidyPads (t);
}

/** The name the app gives a kit sound on a pad. */
export const kitSoundName = (note: number) => drumRows.find (r => r.note === note)?.name ?? 'Som';
