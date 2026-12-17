// The song: tracks and clips, in beats. Reads and writes the desktop app's .impdaw files
// (Tracktion Edit XML), keeping the parts the web version understands.
import type { Scale } from './scales';
import type { Groove } from './grooves';
import { applyGroove, clipFeel } from './grooves';
import { SynthSettings, newSynth, paramsOf } from './synths';
import { Effect, fxAttr } from './fx';
import { fxDefaults } from './fx-dsp';

export type TrackKind = 'instrument' | 'drums' | 'audio';

/** MPE: expression of one note, as Tracktion keeps it (beats from the note's start). Pitch in
    semitones (-48..48), pressure and timbre 0..1. */
export interface ExprPoint { b: number; v: number }
export interface NoteExpr { bend?: number; pres?: number; timb?: number; pitch?: ExprPoint[]; pressure?: ExprPoint[]; timbre?: ExprPoint[] }
export type ExprKind = 'pitch' | 'pressure' | 'timbre';

export interface Note { pitch: number; start: number; length: number; velocity: number; expr?: NoteExpr }

export interface StepRow { note: number; name: string; steps: boolean[]; vel?: number[] }   // vel: 1..127 per step (127 if absent)

/** Session View follow action: what a launched clip does after playing a while (Tracktion's names). */
export interface Follow { action: string; other?: string; chance: number; inLoops: boolean; amount: number }   // amount: loops, or bars

/** groove: the id of a groove of the pool (grooves.ts) the clip plays with. */
export interface MidiClip { type: 'midi'; id: string; name: string; start: number; length: number; notes: Note[]; mpe?: boolean; follow?: Follow; groove?: string }

export interface StepClip { type: 'step'; id: string; name: string; start: number; length: number; numSteps: number; stepLength: number; rows: StepRow[]; follow?: Follow; groove?: string }

/** A recording or a sound file. source: the path the app reads (the browser finds the file by its name);
    offset: seconds into the file where the clip starts; gain in dB. Plays at its own speed. */
export interface AudioClip { type: 'audio'; id: string; name: string; start: number; length: number; source: string; offset?: number; gain?: number; follow?: Follow }

export type Clip = MidiClip | StepClip | AudioClip;

/** A drum pad, as the app keeps it (one sound of the kit's sampler): the note it plays on, a
    sound (absent: the track kit's sound for that note; "impkit:<kit>/<file>": a sound of one of
    the built-in kits; else a sound file, found by its name like an audio clip's), volume in dB,
    pan -1..1, tune in semitones, choke group (1-8: a hit stops the other pads of its group still
    ringing) and gated (stops at the end of the step instead of playing the whole sound). */
export interface Pad { note: number; name: string; sample?: string; gain?: number; pan?: number; tune?: number; choke?: number; gated?: boolean }

export interface Track {
  id: string;
  name: string;
  kind: TrackKind;
  colour: string;   // #rrggbb
  volume: number;   // gain (1 = 0 dB)
  muted: boolean;
  preset: string;   // synth preset name (instrument tracks)
  instrument?: string;   // a library instrument (or '808') instead of the synth
  kit?: string;          // drum kit (drum tracks)
  pads?: Pad[];          // drum tracks: the pads, when they differ from the kit's (defaultPads)
  reverb?: number;       // send to the reverb, in dB (absent = off)
  vocal?: string;        // an audio track ready for singing: the app puts this vocal chain on it ('pop')
  pan?: number;          // -1..1
  synth?: SynthSettings; // the app's Wavetable or Granular synth instead of a preset or library sound
  rack?: Rack;           // layers (an instrument rack): wins over everything above
  lfos?: Lfo[];
  links?: ModLink[];     // LFOs and macros moving the track's controls
  effects?: Effect[];    // the effect chain (fx.ts): the app's effects the LITE plays, and the others kept for the app
  clips: Clip[];
  slots?: Record<number, Clip>;   // Session View: clip per scene
}

/** One layer of an instrument rack (a chain in the app): a sound, a key range, volume and pan. */
export interface Layer {
  name: string;
  preset?: string; instrument?: string; synth?: SynthSettings;   // the sound, like a track's
  low: number; high: number;
  volume: number; pan: number;   // gain, -1..1
  muted?: boolean; soloed?: boolean;
}

export interface Rack { name: string; layers: Layer[]; macros: number[] }   // macros: 8 values 0..1

/** A free LFO (Tracktion's LFO modifier): wave 0..10, sync 0 free / 1 song / 2 note, rateType 0 = Hz. */
export interface Lfo { id: string; wave: number; sync: number; rateType: number; rate: number; depth: number; bipolar: boolean; phase: number; offset: number }

/** source: 'lfo:<id>' or 'macro:<0..7>'; target: 'volume', 'pan', 'synth.<param>', 'layer.<i>.volume',
    'layer.<i>.pan', 'layer.<i>.synth.<param>'. Adds source x amount to the control (0..1 of its range). */
export interface ModLink { source: string; target: string; amount: number }

/** "Masterizar": shelves, glue compressor and the limiter's push (the limiter is always on). */
export interface MasterSettings {
  mastered: boolean;
  lowShelfDb: number; highShelfDb: number; compThresholdDb: number;
  limiterGainDb: number; ceilingDb: number;
}
export const defaultMaster = (): MasterSettings =>
  ({ mastered: false, lowShelfDb: 0, highShelfDb: 0, compThresholdDb: 0, limiterGainDb: 0, ceilingDb: -0.3 });

export interface Project {
  name: string;
  bpm: number;
  tracks: Track[];
  loop?: { from: number; to: number; on: boolean };   // beats
  master?: MasterSettings;
  loudnessTarget?: number;   // index in loudness.targets
  scale?: Scale;             // the song's key and scale (the piano roll's)
  scenes?: string[];         // Session View scene names
  launchQ?: number;          // launch quantisation in bars (0 = none; absent = 1)
  grooves?: Groove[];        // grooves extracted in this song (the built-ins are always there)
  grooveAmount?: number;     // how strongly every groove is felt, 0..1 (absent = 1)
}

/** Step velocity as the app plays it: the step's own velocity scaled by the channel's (96). */
export const stepVelocity = (row: StepRow, step: number) => Math.round ((row.vel?.[step] ?? 127) * 96 / 127);
export const dbToGain = (db: number) => Math.pow (10, db / 20);
export const gainToDb = (g: number) => (g > 0 ? 20 * Math.log10 (g) : -100);

export const drumRows: { note: number; name: string }[] = [
  { note: 36, name: 'Bumbo' }, { note: 38, name: 'Caixa' }, { note: 39, name: 'Palmas' },
  { note: 42, name: 'Chimbal' }, { note: 46, name: 'Chimbal aberto' }, { note: 45, name: 'Tom' },
  { note: 37, name: 'Aro' }, { note: 49, name: 'Prato' },
];

// ---------------------------------------------------------------- drum pads

/** The sound files of the app's kits, in the order of drumRows. */
export const kitFiles = ['kick.wav', 'snare.wav', 'clap.wav', 'hat_closed.wav', 'hat_open.wav', 'tom.wav', 'rim.wav', 'crash.wav'];
const kitIds = ['eletronico', 'acustico', '808', 'lofi'];

/** The pads of a new kit: one-shots, the hi-hats choking each other (as the app's applyDefaults). */
export const defaultPads = (): Pad[] => drumRows.map (r => (r.note === 42 || r.note === 44 || r.note === 46 ? { ...r, choke: 1 } : { ...r }));
export const padsOf = (t: Track): Pad[] => t.pads ?? defaultPads();
export const padFor = (t: Track, note: number): Pad | undefined => padsOf (t).find (p => p.note === note);

/** "impkit:<kit>/<file>" for a sound of the app's kits, from the path the app wrote (its kit folder
    is ".../Imp/DrumKit", the electronic kit there and the others in a folder each). */
export function kitSource (path: string): string | null {
  if (path.startsWith ('impkit:')) return path;
  const m = /(?:^|[\\/])DrumKit[\\/](?:(acustico|808|lofi)[\\/])?(kick|snare|clap|hat_closed|hat_open|tom|rim|crash)\.wav$/i.exec (path);
  return m ? `impkit:${(m[1] ?? 'eletronico').toLowerCase()}/${m[2].toLowerCase()}.wav` : null;
}

/** The kit and note a kit sound is (null for other files). */
export function kitSound (source: string): { kit: string; note: number } | null {
  const m = /^impkit:([a-z0-9]+)\/([a-z_]+\.wav)$/.exec (kitSource (source) ?? '');
  const i = m ? kitFiles.indexOf (m[2]) : -1;
  return m && i >= 0 && kitIds.includes (m[1]) ? { kit: m[1], note: drumRows[i].note } : null;
}

export const kitSoundSource = (kit: string, note: number) => {
  const i = drumRows.findIndex (r => r.note === note);
  return i >= 0 ? `impkit:${kit}/${kitFiles[i]}` : null;
};

const samePads = (a: Pad[], b: Pad[]) => a.length === b.length && a.every ((p, i) => {
  const q = b[i];
  return p.note === q.note && p.name === q.name && (p.sample ?? '') === (q.sample ?? '') && (p.gain ?? 0) === (q.gain ?? 0)
    && (p.pan ?? 0) === (q.pan ?? 0) && (p.tune ?? 0) === (q.tune ?? 0) && (p.choke ?? 0) === (q.choke ?? 0) && !!p.gated === !!q.gated;
});
export const isDefaultPads = (pads: Pad[]) => samePads (pads, defaultPads());

/** Every sound file the song plays (audio clips, pads with a sample of their own): its name, and
    a way to change it (a sound renamed when it came into this browser). */
export function soundFiles (p: Project): { source: string; set: (s: string) => void }[] {
  const out: { source: string; set: (s: string) => void }[] = [];
  for (const t of p.tracks) {
    for (const c of [...t.clips, ...Object.values (t.slots ?? {})])
      if (c.type === 'audio') out.push ({ source: c.source, set: s => (c.source = s) });
    for (const pad of t.kind === 'drums' ? t.pads ?? [] : [])
      if (pad.sample && !kitSound (pad.sample)) out.push ({ source: pad.sample, set: s => (pad.sample = s) });
    for (const e of t.effects ?? [])
      if (e.irFile && e.room === -1) out.push ({ source: e.irFile, set: s => (e.irFile = s) });
  }
  return out;
}

const palette = ['#ff7a59', '#4fc3f7', '#9ccc65', '#ffca28', '#ba68c8', '#4db6ac', '#f06292', '#7986cb'];

let nextId = 1;
export const newId = () => `w${Date.now().toString(36)}${(nextId++).toString(36)}`;

export function newTrack (project: Project, kind: TrackKind, name?: string): Track {
  const base = kind === 'drums' ? 'Bateria' : kind === 'audio' ? 'Áudio' : 'Instrumento';
  const count = project.tracks.filter (t => t.kind === kind).length;
  const t: Track = {
    id: newId(), name: name ?? (count ? `${base} ${count + 1}` : base), kind,
    colour: palette[project.tracks.length % palette.length], volume: 1, muted: false,
    preset: kind === 'instrument' ? 'Pad suave' : '', clips: [],
  };
  if (kind === 'drums') t.kit = 'eletronico';
  project.tracks.push (t);
  return t;
}

export function newStepClip (start: number, bars = 1): StepClip {
  return {
    type: 'step', id: newId(), name: 'Padrão', start, length: bars * 4, numSteps: 16, stepLength: 0.25,
    rows: drumRows.map (r => ({ ...r, steps: new Array (16).fill (false) })),
  };
}

export function newMidiClip (start: number, length = 4): MidiClip {
  return { type: 'midi', id: newId(), name: 'MIDI', start, length, notes: [] };
}

/** The same demo song the desktop app starts with: a beat, a synth line, 120 BPM. */
export function createDemo (): Project {
  const p: Project = { name: 'Sem título', bpm: 120, tracks: [] };
  const drums = newTrack (p, 'drums');
  const beat = newStepClip (0, 4);
  const set = (row: number, steps: number[]) => steps.forEach (s => (beat.rows[row].steps[s] = true));
  set (0, [0, 4, 8, 12]);
  set (1, [4, 12]);
  set (3, [0, 2, 4, 6, 8, 10, 12, 14]);
  drums.clips.push (beat);

  const synth = newTrack (p, 'instrument', 'Synth');
  const line = newMidiClip (0, 16);
  const chords = [[57, 60, 64], [53, 57, 60], [48, 52, 55], [55, 59, 62]];
  chords.forEach ((c, i) => c.forEach (pitch => line.notes.push ({ pitch, start: i * 4, length: 3.5, velocity: 90 })));
  synth.clips.push (line);
  synth.reverb = -10;
  return p;
}

// ---------------------------------------------------------------- reading .impdaw

const num = (e: Element, attr: string, fallback = 0) => {
  const v = e.getAttribute (attr);
  return v === null || v === '' ? fallback : Number (v);
};

const toHexColour = (argb: string | null, fallback: string) =>
  argb && /^[0-9a-f]{8}$/i.test (argb) ? `#${argb.slice (2).toLowerCase()}` : fallback;

const kids = (parent: Element, name: string) => Array.from (parent.children).filter (c => c.nodeName === name);

const plugin = (parent: Element, type: string) =>
  Array.from (parent.children).find (c => c.nodeName === 'PLUGIN' && c.getAttribute ('type') === type) ?? null;

/** The track's own fader (not a rack chain's). */
const trackFader = (track: Element) =>
  Array.from (track.children).find (c => c.nodeName === 'PLUGIN' && c.getAttribute ('type') === 'volume' && !c.hasAttribute ('impChainFader')) ?? null;

function kindOf (track: Element): TrackKind {
  const k = track.getAttribute ('impKind');
  if (k === 'drums' || k === 'audio' || k === 'instrument') return k;
  if (plugin (track, 'sampler')) return 'drums';
  if (['4osc', 'impSampler', 'impWavetable', 'impGranular', 'rack'].some (type => plugin (track, type))) return 'instrument';
  return 'audio';
}

/** Which library sound a sampler plays: the instrument the app noted, or its 808. */
function samplerInstrument (sampler: Element): string | undefined {
  const id = sampler.getAttribute ('instrument');
  if (id) return id;
  return /bass808\.wav$/i.test (sampler.getAttribute ('sound') ?? '') ? '808' : undefined;
}

/** A parameter's value as the user set it: Tracktion saves the modulated value, the app the base in impBase. */
function baseValue (p: Element, id: string, fallback: number): number {
  const assignments = p.querySelector (':scope > MODIFIERASSIGNMENTS');
  if (assignments)
    for (const a of Array.from (assignments.children))
      if (a.getAttribute ('paramID') === id && a.hasAttribute ('impBase')) return num (a, 'impBase', fallback);
  return num (p, id, fallback);
}

const instrumentTypes = new Set (['4osc', 'impSampler', 'sampler', 'impWavetable', 'impGranular']);
const midiEffectTypes = new Set (['impArp', 'impChord', 'impNoteRange']);
/** Plugins the LITE makes itself (the instrument, fader, meter, sends, choke) or can't keep (racks point elsewhere). */
const ownTypes = new Set ([...instrumentTypes, 'volume', 'level', 'impChoke', 'auxsend', 'auxreturn', 'rack', 'impSurroundPanner']);

/** XML of the plugin's children the LITE keeps as they are (automation, modulation): not the sidechain wires
    (written again) or an empty MODIFIERASSIGNMENTS. */
function innerXml (p: Element): string | undefined {
  const keep = Array.from (p.children).filter (c => c.nodeName !== 'SIDECHAINCONNECTIONS' && !(c.nodeName === 'MODIFIERASSIGNMENTS' && !c.children.length));
  return keep.length ? keep.map (c => new XMLSerializer().serializeToString (c)).join ('\n') : undefined;
}

/** A track's effect chain: the app's Fase 3 effects as Effects, other effects kept whole (raw). */
function readEffects (t: Element, kind: TrackKind): Effect[] {
  const plugins = Array.from (t.children).filter (c => c.nodeName === 'PLUGIN');
  const typeOf = (p: Element) => p.getAttribute ('type') ?? '';
  let instrumentAt = plugins.findIndex (p => instrumentTypes.has (typeOf (p)) || typeOf (p) === 'rack');
  if (instrumentAt < 0 && kind === 'instrument')   // a third-party instrument (the LITE plays its own sound instead)
    instrumentAt = plugins.findIndex (p => (typeOf (p) === 'vst' || typeOf (p) === 'impSandbox'));
  const effects: Effect[] = [];
  plugins.forEach ((p, i) => {
    const type = typeOf (p);
    if (ownTypes.has (type) || i === instrumentAt) return;
    const id = p.getAttribute ('id') ?? `fx${i}`;
    const on = p.getAttribute ('enabled') !== '0';
    const defaults = fxDefaults[type];
    if (!defaults || type === 'impNoteRange') {
      const e: Effect = { id, type, on, p: {}, raw: new XMLSerializer().serializeToString (p) };
      if (midiEffectTypes.has (type) || (instrumentAt >= 0 && i < instrumentAt)) e.pre = true;   // MIDI effects always go first
      effects.push (e);
      return;
    }
    const e: Effect = { id, type, on, p: {} };
    for (const k of Object.keys (defaults)) e.p[k] = Math.round (num (p, fxAttr (type, k), defaults[k]) * 1e6) / 1e6;   // without the float noise
    if (type === 'impConvolution') {
      e.room = Math.max (-1, Math.min (5, Math.round (num (p, 'room', 2))));
      const file = p.getAttribute ('irFile');
      if (file) e.irFile = file;
      if (e.room < 0 && !file) e.room = 2;
    }
    const side = p.getAttribute ('sidechainSourceID');
    if (type === 'impVocoder' && side) e.sidechain = side;
    const inner = innerXml (p);
    if (inner) e.inner = inner;
    effects.push (e);
  });
  return effects;
}

function readSynth (p: Element): SynthSettings | undefined {
  const type = p.getAttribute ('type') === 'impWavetable' ? 'wavetable' : p.getAttribute ('type') === 'impGranular' ? 'granular' : null;
  if (!type) return undefined;
  const s = newSynth (type);
  for (const d of paramsOf (type)) s.p[d.id] = baseValue (p, d.id, d.def);
  s.voiceMode = num (p, 'voiceMode', 0);
  if (type === 'wavetable') {
    s.tableA = p.getAttribute ('tableA') || 'basico';
    s.tableB = p.getAttribute ('tableB') || 'vogais';
    s.filterType = num (p, 'filterType', 0);
  } else {
    s.source = p.getAttribute ('source') || 'coral';   // a sound from a file stays in the app: the web plays the choir
    s.rootNote = num (p, 'rootNote', 60);
  }
  return s;
}

/** The sound of a plugin, if it is an instrument the web plays. */
function soundOf (p: Element): { preset?: string; instrument?: string; synth?: SynthSettings } | null {
  switch (p.getAttribute ('type')) {
    case '4osc': return { preset: p.getAttribute ('impPreset') || 'Pad suave' };
    case 'impSampler': { const i = samplerInstrument (p); return i ? { instrument: i } : null; }
    case 'impWavetable': case 'impGranular': return { synth: readSynth (p) };
  }
  return null;
}

const flag = (e: Element, attr: string) => { const v = e.getAttribute (attr); return v === '1' || v === 'true'; };

/** A drum track's pads: what the web wrote (IMPPADS), or the app's sampler sounds and choke groups. */
function readPads (t: Element, kit: string): Pad[] | null {
  const lite = kids (t, 'IMPPADS')[0];
  if (lite)
    return kids (lite, 'PAD').map (e => {
      const p: Pad = { note: num (e, 'note', 36), name: e.getAttribute ('name') ?? '' };
      const sample = e.getAttribute ('sample');
      if (sample) p.sample = kitSource (sample) ?? sample;
      if (num (e, 'gain') !== 0) p.gain = num (e, 'gain');
      if (num (e, 'pan') !== 0) p.pan = num (e, 'pan');
      if (num (e, 'tune') !== 0) p.tune = num (e, 'tune');
      if (num (e, 'choke') > 0) p.choke = num (e, 'choke');
      if (flag (e, 'gated')) p.gated = true;
      return p;
    });
  const sampler = plugin (t, 'sampler');
  if (!sampler) return null;
  // A kit from before pads had modes: the app makes its own sounds one-shot and the hi-hats a choke group
  const old = !flag (t, 'impPads');
  const choke = new Map<number, number>();
  for (const token of (plugin (t, 'impChoke')?.getAttribute ('pads') ?? '').split (' ')) {
    const [note, group] = token.split (':').map (Number);
    if (Number.isInteger (note) && group >= 1 && group <= 8) choke.set (note, group);
  }
  return kids (sampler, 'SOUND').map (e => {
    const note = num (e, 'minNote', 36);
    const p: Pad = { note, name: e.getAttribute ('name') ?? '' };
    const source = e.getAttribute ('source') ?? '';
    const ks = kitSource (source), sound = kitSound (source);
    if (!(sound && sound.kit === kit && sound.note === note)) p.sample = ks ?? source;
    const gain = Math.round (num (e, 'gainDb') * 100) / 100, pan = Math.round (num (e, 'pan') * 1000) / 1000;
    if (gain !== 0) p.gain = gain;
    if (pan !== 0) p.pan = pan;
    const tune = note - num (e, 'keyNote', note);
    if (tune !== 0) p.tune = tune;
    if (choke.has (note)) p.choke = choke.get (note);
    else if (old && (note === 42 || note === 44 || note === 46)) p.choke = 1;
    const oneShot = e.hasAttribute ('impOneShot') ? flag (e, 'impOneShot') : (old && !!ks) || flag (e, 'openEnded');
    if (!oneShot) p.gated = true;
    return p;
  });
}

/** The song's grooves (the app's IMPGROOVES). */
function readGrooves (edit: Element): Groove[] {
  const floats = (v: string | null) => (v ?? '').trim().split (/\s+/).filter (x => x).map (Number).filter (Number.isFinite);
  return Array.from (edit.querySelectorAll (':scope > IMPGROOVES > GROOVE')).map (g => ({
    id: g.getAttribute ('id') ?? '', name: g.getAttribute ('name') ?? 'Groove',
    stepsPerBeat: Math.max (1, Math.min (8, num (g, 'stepsPerBeat', 4))),
    timing: floats (g.getAttribute ('timing')), accent: floats (g.getAttribute ('accent')),
  })).filter (g => g.id);
}

/** Where a modulation link lands, from the plugin that holds it. */
type TargetOf = (p: Element, paramID: string) => string | null;

function readLinks (plugins: Element[], targetOf: TargetOf, sourceOf: (kind: string, id: string) => string | null, out: ModLink[]) {
  for (const p of plugins) {
    const assignments = p.querySelector (':scope > MODIFIERASSIGNMENTS');
    if (!assignments) continue;
    for (const a of Array.from (assignments.children)) {
      const source = sourceOf (a.nodeName, a.getAttribute ('source') ?? '');
      const target = source ? targetOf (p, a.getAttribute ('paramID') ?? '') : null;
      if (source && target) out.push ({ source, target, amount: num (a, 'value') });
    }
  }
}

const followTypes = ['trackNext', 'trackPrevious', 'trackRoundRobin', 'trackFirst', 'trackLast', 'trackAny', 'trackOther',
  'globalPlayAgain', 'globalStop', 'globalReturnToArrangement', 'currentGroupNext', 'currentGroupRoundRobin',
  'currentGroupOther', 'nextGroupFirst', 'previousGroupFirst', 'otherGroupAny'];

function readFollow (c: Element): Follow | undefined {
  const actions = Array.from (c.querySelectorAll (':scope > FOLLOWACTIONS > ACTION')).filter (a => followTypes.includes (a.getAttribute ('type') ?? ''));
  if (!actions.length) return undefined;
  const inLoops = c.getAttribute ('followActionDurationType') === 'loops';
  const amount = inLoops ? num (c, 'followActionNumLoops', 1) : num (c, 'followActionBeats', 0) / 4;
  if (amount <= 0) return undefined;
  const f: Follow = { action: actions[0].getAttribute ('type')!, chance: 1, inLoops, amount };
  if (actions.length > 1) {
    const w0 = num (actions[0], 'weight', 1), w1 = num (actions[1], 'weight', 0);
    f.other = actions[1].getAttribute ('type')!;
    f.chance = w0 + w1 > 0 ? Math.round (w0 / (w0 + w1) * 1000) / 1000 : 1;
  }
  return f;
}

function readExpr (n: Element): NoteExpr | undefined {
  const e: NoteExpr = {};
  if (n.hasAttribute ('bend')) e.bend = num (n, 'bend');
  if (n.hasAttribute ('pres')) e.pres = num (n, 'pres');
  if (n.hasAttribute ('timb')) e.timb = num (n, 'timb', 0.5);
  for (const [tag, key] of [['PITCHBEND', 'pitch'], ['PRESSURE', 'pressure'], ['TIMBRE', 'timbre']] as const) {
    const points = kids (n, tag).map (p => ({ b: num (p, 'b'), v: num (p, 'v') })).sort ((a, b) => a.b - b.b);
    if (points.length) e[key] = points;
  }
  return Object.keys (e).length ? e : undefined;
}

function readClip (c: Element, secToBeats: (s: number) => number, inSlot: boolean): Clip | null {
  const start = inSlot ? 0 : secToBeats (num (c, 'start'));
  let length = secToBeats (num (c, 'length'));
  if (inSlot && c.hasAttribute ('loopLengthBeats') && num (c, 'loopLengthBeats') > 0) length = Math.round (num (c, 'loopLengthBeats') * 1e6) / 1e6;
  const clipName = c.getAttribute ('name') ?? '';
  const id = c.getAttribute ('id') ?? newId();
  let clip: Clip | null = null;
  if (c.nodeName === 'MIDICLIP') {
    const notes: Note[] = Array.from (c.querySelectorAll ('SEQUENCE > NOTE')).map (n => {
      const note: Note = { pitch: num (n, 'p', 60), start: num (n, 'b'), length: num (n, 'l', 0.25), velocity: num (n, 'v', 100) };
      const expr = readExpr (n);
      if (expr) note.expr = expr;
      return note;
    });
    const m: MidiClip = { type: 'midi', id, name: clipName || 'MIDI', start, length, notes };
    if (c.getAttribute ('mpeMode') === '1') m.mpe = true;
    clip = m;
  } else if (c.nodeName === 'STEPCLIP') {
    const pattern = c.querySelector ('PATTERNS > PATTERN');
    const numSteps = pattern ? num (pattern, 'numNotes', 16) : 16;
    const channels = Array.from (c.querySelectorAll (':scope > CHANNELS > CHANNEL'));
    const patternRows = pattern ? kids (pattern, 'CHANNEL') : [];
    const rows: StepRow[] = channels.map ((ch, i) => {
      // Tracktion keeps the steps as a binary number, highest step first
      const bits = patternRows[i]?.getAttribute ('pattern') ?? '';
      const row: StepRow = {
        note: num (ch, 'note', 36), name: ch.getAttribute ('name') ?? `Som ${i + 1}`,
        steps: Array.from ({ length: numSteps }, (_, s) => bits[bits.length - 1 - s] === '1'),
      };
      const vels = (patternRows[i]?.getAttribute ('velocities') ?? '').trim();
      if (vels) {
        const v = vels.split (/\s+/).map (Number);
        row.vel = Array.from ({ length: numSteps }, (_, s) => (Number.isFinite (v[s]) && v[s] > 0 ? Math.min (127, v[s]) : 127));
      }
      return row;
    });
    const stepLength = pattern ? num (pattern, 'noteLength', 0.25) : 0.25;
    if (inSlot) length = Math.round (numSteps * stepLength * 1e6) / 1e6;
    clip = { type: 'step', id, name: clipName || 'Padrão', start, length, numSteps, stepLength, rows };
  } else if (c.nodeName === 'AUDIOCLIP') {
    const a: AudioClip = { type: 'audio', id, name: clipName || 'Áudio', start, length, source: c.getAttribute ('source') ?? '' };
    if (num (c, 'offset') > 0) a.offset = Math.round (num (c, 'offset') * 1e6) / 1e6;
    if (num (c, 'gain') !== 0) a.gain = Math.round (num (c, 'gain') * 100) / 100;
    clip = a;
  }
  const follow = clip && inSlot ? readFollow (c) : undefined;
  if (clip && follow) clip.follow = follow;
  const groove = c.getAttribute ('impGroove');
  if (clip && clip.type !== 'audio' && groove) clip.groove = groove;
  return clip;
}

export function parseImpdaw (xml: string, name = 'Projeto'): Project {
  const doc = new DOMParser().parseFromString (xml, 'application/xml');
  const edit = doc.documentElement;
  if (!edit || edit.nodeName !== 'EDIT' || doc.getElementsByTagName ('parsererror').length)
    throw new Error ('Este arquivo não é um projeto do Imp (.impdaw).');

  const tempo = edit.querySelector ('TEMPOSEQUENCE > TEMPO');
  const bpm = tempo ? num (tempo, 'bpm', 120) : 120;
  const secToBeats = (s: number) => Math.round (s * bpm / 60 * 1e5) / 1e5;   // beats, without float noise from the seconds
  const project: Project = { name, bpm, tracks: [] };
  const trackElements = kids (edit, 'TRACK');
  const racks = new Map (Array.from (edit.querySelectorAll (':scope > RACKS > RACK')).map (r => [r.getAttribute ('id') ?? '', r]));

  // The reverb: the app's return track with a reverb on it (its bus number links the sends)
  let reverbBus = -1;
  for (const t of trackElements)
    if (t.getAttribute ('impKind') === 'return' && (plugin (t, 'impReverb') || plugin (t, 'reverb'))) {
      const ret = plugin (t, 'auxreturn');
      if (ret) { reverbBus = num (ret, 'busNum'); break; }
    }

  for (const t of trackElements) {
    if (t.getAttribute ('impKind') === 'return') continue;
    const kind = kindOf (t);
    const volumePlugin = trackFader (t);
    const track: Track = {
      id: t.getAttribute ('id') ?? newId(), name: t.getAttribute ('name') ?? 'Faixa', kind,
      colour: toHexColour (t.getAttribute ('colour'), palette[project.tracks.length % palette.length]),
      volume: volumePlugin ? Math.min (4, faderToGain (baseValue (volumePlugin, 'volume', gainToFader (1)))) : 0.8,
      muted: t.getAttribute ('mute') === '1',
      preset: t.getAttribute ('impPreset') ?? (kind === 'instrument' ? 'Pad suave' : ''),
      clips: [],
    };
    const pan = volumePlugin ? baseValue (volumePlugin, 'pan', 0) : 0;
    if (Math.abs (pan) > 1e-4) track.pan = Math.max (-1, Math.min (1, pan));

    const lfoIds = new Set<string>();
    const lfoElements = Array.from (t.querySelectorAll (':scope > MODIFIERS > LFO'));
    if (lfoElements.length)
      track.lfos = lfoElements.map (l => {
        const id = l.getAttribute ('id') ?? newId();
        lfoIds.add (id);
        return { id, wave: num (l, 'wave'), sync: num (l, 'syncType', 1), rateType: num (l, 'rateType', 3), rate: num (l, 'rate', 1),
                 depth: num (l, 'depth', 1), bipolar: num (l, 'bipolar', 1) > 0.5, phase: num (l, 'phase'), offset: num (l, 'offset') };
      });
    const links: ModLink[] = [];
    let macroIds: string[] = [];
    const sourceOf = (kind: string, id: string) =>
      kind === 'LFO' && lfoIds.has (id) ? `lfo:${id}` : kind === 'MACRO' && macroIds.includes (id) ? `macro:${macroIds.indexOf (id)}` : null;

    if (kind === 'instrument') {
      const own = t.getAttribute ('impInstrument');
      const synthPlugin = plugin (t, 'impWavetable') ?? plugin (t, 'impGranular');
      const sampler = plugin (t, 'impSampler');
      const rackPlugin = plugin (t, 'rack');
      const rack = rackPlugin ? racks.get (rackPlugin.getAttribute ('rackType') ?? '') : undefined;
      if (rack && rack.getAttribute ('impRackKind') !== 'effect') {
        // Layers: the chain number of each plugin inside, the fader at the end of each chain
        macroIds = Array.from (rack.querySelectorAll (':scope > MACROPARAMETERS > MACROPARAMETER')).map (m => m.getAttribute ('id') ?? '');
        const r: Rack = { name: rack.getAttribute ('name') ?? 'Camadas', layers: [],
                          macros: Array.from ({ length: 8 }, (_, i) => {
                            const m = rack.querySelectorAll (':scope > MACROPARAMETERS > MACROPARAMETER')[i];
                            return m ? num (m, 'value') : 0;
                          }) };
        const inside = Array.from (rack.querySelectorAll (':scope > PLUGININSTANCE > PLUGIN'));
        const chains = [...new Set (inside.map (p => num (p, 'impChain', 0)))].sort ((a, b) => a - b);
        for (const c of chains) {
          const mine = inside.filter (p => num (p, 'impChain', 0) === c);
          const fader = mine.find (p => p.hasAttribute ('impChainFader'));
          const range = mine.find (p => p.getAttribute ('type') === 'impNoteRange');
          const sound = mine.map (soundOf).find (s => s) ?? null;
          const layer: Layer = { name: fader?.getAttribute ('impChainName') || `Camada ${r.layers.length + 1}`,
                                 low: range ? num (range, 'low', 0) : 0, high: range ? num (range, 'high', 127) : 127,
                                 volume: fader ? faderToGain (baseValue (fader, 'volume', gainToFader (1))) : 1,
                                 pan: fader ? baseValue (fader, 'pan', 0) : 0 };
          if (fader?.getAttribute ('impMute') === '1') layer.muted = true;
          if (fader?.getAttribute ('impSolo') === '1') layer.soloed = true;
          Object.assign (layer, sound ?? { preset: 'Pad suave' });
          const index = r.layers.length;
          r.layers.push (layer);
          readLinks (mine, (p, param) => {
            if (p === fader) return param === 'volume' || param === 'pan' ? `layer.${index}.${param}` : null;
            const type = p.getAttribute ('type');
            return (type === 'impWavetable' || type === 'impGranular') && layer.synth?.p[param] !== undefined ? `layer.${index}.synth.${param}` : null;
          }, sourceOf, links);
        }
        if (r.layers.length) track.rack = r;
      }
      if (synthPlugin) track.synth = readSynth (synthPlugin);
      const instrument = own || (sampler ? samplerInstrument (sampler) : undefined);
      if (instrument) track.instrument = instrument;
      // Links on the track's own plugins
      readLinks (Array.from (t.children).filter (c => c.nodeName === 'PLUGIN'), (p, param) => {
        if (p === volumePlugin) return param === 'volume' || param === 'pan' ? param : null;
        if (p === synthPlugin && track.synth?.p[param] !== undefined) return `synth.${param}`;
        return null;
      }, sourceOf, links);
    } else if (volumePlugin) {
      readLinks ([volumePlugin], (_, param) => (param === 'volume' || param === 'pan' ? param : null), sourceOf, links);
    }
    if (links.length) track.links = links;
    if (kind === 'drums') {
      track.kit = t.getAttribute ('impKit') || 'eletronico';
      const pads = readPads (t, track.kit);
      if (pads && !isDefaultPads (pads)) track.pads = pads;
    }
    if (kind === 'audio' && t.getAttribute ('impVocalChain')) track.vocal = t.getAttribute ('impVocalChain')!;
    const effects = readEffects (t, kind);
    if (effects.length) track.effects = effects;

    const ownSend = t.getAttribute ('impReverbSend');
    if (ownSend !== null && ownSend !== '') track.reverb = Number (ownSend);
    else if (reverbBus >= 0) {
      const send = Array.from (t.children).find (c => c.nodeName === 'PLUGIN' && c.getAttribute ('type') === 'auxsend' && num (c, 'busNum') === reverbBus);
      if (send) {
        const db = 20 * Math.log (num (send, 'auxSendSliderPos', gainToFader (1))) + 6;
        if (db > -60) track.reverb = Math.round (db * 10) / 10;
      }
    }

    for (const c of Array.from (t.children)) {
      const clip = readClip (c, secToBeats, false);
      if (clip) track.clips.push (clip);
    }
    // Session View slots
    kids (t, 'CLIPSLOTS').forEach (slots => kids (slots, 'CLIPSLOT').forEach ((slot, i) => {
      const element = Array.from (slot.children).find (c => ['MIDICLIP', 'STEPCLIP', 'AUDIOCLIP'].includes (c.nodeName));
      const clip = element ? readClip (element, secToBeats, true) : null;
      if (clip) (track.slots ??= {})[i] = clip;
    }));
    project.tracks.push (track);
  }

  // Loop
  const transport = edit.querySelector (':scope > TRANSPORT');
  if (transport && transport.hasAttribute ('loopPoint2')) {
    const from = secToBeats (num (transport, 'loopPoint1')), to = secToBeats (num (transport, 'loopPoint2'));
    if (to > from) project.loop = { from: Math.round (from * 1000) / 1000, to: Math.round (to * 1000) / 1000, on: transport.getAttribute ('looping') === '1' };
  }

  // Master: the app's limiter and mastering plugins, or what the web wrote
  const master = defaultMaster();
  const masterPlugins = edit.querySelector (':scope > MASTERPLUGINS');
  const lite = edit.getAttribute ('impLiteMaster');
  if (masterPlugins) {
    const limiter = plugin (masterPlugins, 'impLimiter');
    if (limiter) { master.limiterGainDb = num (limiter, 'gainDb', 0); master.ceilingDb = num (limiter, 'ceilingDb', -0.3); }
    const eq = Array.from (masterPlugins.children).find (p => p.getAttribute ('type') === '4bandEq' && p.hasAttribute ('impMastering'));
    const comp = Array.from (masterPlugins.children).find (p => p.getAttribute ('type') === 'compressor' && p.hasAttribute ('impMastering'));
    if (eq || comp) {
      master.mastered = true;
      if (eq) { master.lowShelfDb = num (eq, 'loGain'); master.highShelfDb = num (eq, 'hiGain'); }
      if (comp) {
        master.compThresholdDb = 20 * Math.log10 (Math.max (1e-5, num (comp, 'threshold', 1)));
        master.limiterGainDb += Math.min (0, num (comp, 'outputDb'));   // the app turns a loud mix down there
      }
    }
  } else if (lite) {
    const [m, lo, hi, thr, gain, ceil] = lite.split (';').map (Number);
    Object.assign (master, { mastered: m === 1, lowShelfDb: lo || 0, highShelfDb: hi || 0, compThresholdDb: thr || 0,
                             limiterGainDb: gain || 0, ceilingDb: Number.isFinite (ceil) ? ceil : -0.3 });
  }
  project.master = master;
  if (edit.hasAttribute ('impLoudnessTarget')) project.loudnessTarget = num (edit, 'impLoudnessTarget');
  if (num (edit, 'impScale', 0) > 0) project.scale = { key: Math.max (0, Math.min (11, num (edit, 'impScaleKey'))), scale: Math.min (11, num (edit, 'impScale')) };
  if (edit.hasAttribute ('launchQuantisation')) {
    const q = num (edit, 'launchQuantisation', 1);
    if (Math.abs (q - 1) > 1e-6) project.launchQ = q;
  }
  const grooves = readGrooves (edit);
  if (grooves.length) project.grooves = grooves;
  if (edit.hasAttribute ('impGrooveAmount') && Math.abs (num (edit, 'impGrooveAmount', 1) - 1) > 1e-6)
    project.grooveAmount = Math.round (Math.max (0, Math.min (1, num (edit, 'impGrooveAmount', 1))) * 1e4) / 1e4;
  const scenes = Array.from (edit.querySelectorAll (':scope > SCENES > SCENE')).map (s => s.getAttribute ('name') ?? '');
  const used = Math.max (0, ...project.tracks.map (t => (t.slots ? Math.max (-1, ...Object.keys (t.slots).map (Number)) + 1 : 0)));
  if (scenes.length || used) {
    while (scenes.length < used) scenes.push ('');
    project.scenes = scenes;
  }
  return project;
}

// Tracktion's volume plugin stores a fader position: dB = 20 ln(pos) + 6
export const faderToGain = (pos: number) => (pos > 0 ? Math.pow (10, (20 * Math.log (pos) + 6) / 20) : 0);
export const gainToFader = (gain: number) => (gain > 0 ? Math.exp ((20 * Math.log10 (gain) - 6) / 20) : 0);

// ---------------------------------------------------------------- writing .impdaw

const esc = (s: string) => s.replace (/&/g, '&amp;').replace (/</g, '&lt;').replace (/>/g, '&gt;').replace (/"/g, '&quot;');
const argb = (hex: string) => `ff${hex.replace ('#', '').toLowerCase()}`;
const fmt = (n: number) => (Math.round (n * 1e6) / 1e6).toString();

/** The plugin attributes of a Wavetable or Granular synth. */
function synthAttrs (s: SynthSettings, mpe: boolean): string {
  const a: string[] = [];
  if (s.type === 'wavetable') a.push (`tableA="${esc (s.tableA ?? 'basico')}"`, `tableB="${esc (s.tableB ?? 'vogais')}"`, `filterType="${s.filterType ?? 0}"`);
  else a.push ('sound=""', `source="${esc (s.source ?? 'coral')}"`, `rootNote="${s.rootNote ?? 60}"`);
  a.push (`voiceMode="${s.voiceMode}"`);
  for (const d of paramsOf (s.type)) a.push (`${d.id}="${fmt (s.p[d.id] ?? d.def)}"`);
  if (mpe) a.push ('mpe="1"');
  return a.join (' ');
}

const followAttrs = (f: Follow) => (f.inLoops
  ? ` followActionDurationType="loops" followActionNumLoops="${fmt (Math.max (0.25, f.amount))}"`
  : ` followActionDurationType="beats" followActionBeats="${fmt (Math.max (0.25, f.amount) * 4)}"`);

function writeFollow (out: string[], f: Follow, indent: string) {
  const two = !!f.other && f.chance < 0.999;
  out.push (`${indent}<FOLLOWACTIONS>`);
  out.push (`${indent}  <ACTION type="${f.action}" weight="${fmt (two ? Math.max (0, Math.min (1, f.chance)) : 1)}"/>`);
  if (two) out.push (`${indent}  <ACTION type="${f.other}" weight="${fmt (1 - Math.max (0, Math.min (1, f.chance)))}"/>`);
  out.push (`${indent}</FOLLOWACTIONS>`);
}

function writeNote (out: string[], n: Note, indent: string) {
  const e = n.expr;
  const attrs = `p="${n.pitch}" b="${fmt (n.start)}" l="${fmt (n.length)}" v="${Math.round (n.velocity)}" c="0"`;
  const initial = e ? (e.bend !== undefined ? ` bend="${fmt (e.bend)}"` : '') + (e.pres !== undefined ? ` pres="${fmt (e.pres)}"` : '')
                      + (e.timb !== undefined ? ` timb="${fmt (e.timb)}"` : '') : '';
  const points: string[] = [];
  if (e)
    for (const [key, tag] of [['pitch', 'PITCHBEND'], ['pressure', 'PRESSURE'], ['timbre', 'TIMBRE']] as const)
      for (const p of e[key] ?? []) points.push (`${indent}  <${tag} b="${fmt (p.b)}" v="${fmt (p.v)}"/>`);
  if (!points.length) { out.push (`${indent}<NOTE ${attrs}${initial}/>`); return; }
  out.push (`${indent}<NOTE ${attrs}${initial}>`, ...points, `${indent}</NOTE>`);
}

/** A minimal Edit the desktop app opens: tempo, loop, tracks with what they play, MIDI and step clips.
    The app fills in the plugins (instrument, kit, reverb return and sends, master) when it opens it. */
export function toImpdaw (p: Project, opts: { source?: (source: string) => string } = {}): string {
  const beatsToSec = (b: number) => b * 60 / p.bpm;
  let id = 2000;
  const out: string[] = [];
  const m = p.master;
  const masterAttr = m && (m.mastered || m.limiterGainDb !== 0 || m.ceilingDb !== -0.3)
    ? ` impLiteMaster="${[m.mastered ? 1 : 0, m.lowShelfDb, m.highShelfDb, m.compThresholdDb, m.limiterGainDb, m.ceilingDb].map (fmt).join (';')}"` : '';
  const targetAttr = p.loudnessTarget !== undefined ? ` impLoudnessTarget="${p.loudnessTarget}"` : '';
  const scaleAttr = p.scale && p.scale.scale > 0 ? ` impScaleKey="${p.scale.key}" impScale="${p.scale.scale}"` : '';
  const launchAttr = p.launchQ !== undefined && Math.abs (p.launchQ - 1) > 1e-9 ? ` launchQuantisation="${fmt (p.launchQ)}"` : '';
  const grooveAttr = p.grooveAmount !== undefined && Math.abs (p.grooveAmount - 1) > 1e-9 ? ` impGrooveAmount="${fmt (p.grooveAmount)}"` : '';
  const numScenes = Math.max (p.scenes?.length ?? 0, ...p.tracks.map (t => (t.slots ? Math.max (-1, ...Object.keys (t.slots).map (Number)) + 1 : 0)));

  // Racks and their ids first: the tracks point at them, links at their macros
  const rackIds = new Map<Track, number>(), macroIds = new Map<Track, number[]>(), lfoIds = new Map<string, number>();
  for (const t of p.tracks) {
    if (t.kind === 'instrument' && t.rack?.layers.length) { rackIds.set (t, id++); macroIds.set (t, Array.from ({ length: 8 }, () => id++)); }
    for (const l of t.lfos ?? []) lfoIds.set (`${t.id}:${l.id}`, id++);
  }
  const mpeTracks = new Set (p.tracks.filter (t => [...t.clips, ...Object.values (t.slots ?? {})].some (c => c.type === 'midi' && c.mpe)));

  /** The MODIFIERASSIGNMENTS of a plugin: the links that land on it. */
  const assignments = (t: Track, indent: string, prefix: string, base: (param: string) => number | undefined): string[] => {
    const lines: string[] = [];
    for (const link of t.links ?? []) {
      if (!link.target.startsWith (prefix)) continue;
      const param = link.target.slice (prefix.length);
      if (param.includes ('.')) continue;
      const b = base (param);
      if (b === undefined) continue;
      const [kind, sid] = link.source.split (':');
      let source: number | undefined;
      if (kind === 'lfo') source = lfoIds.get (`${t.id}:${sid}`);
      else if (kind === 'macro') source = macroIds.get (t)?.[Number (sid)];
      if (source === undefined) continue;
      lines.push (`${indent}  <${kind === 'lfo' ? 'LFO' : 'MACRO'} source="${source}" paramID="${param}" value="${fmt (link.amount)}" impBase="${fmt (b)}"/>`);
    }
    return lines.length ? [`${indent}<MODIFIERASSIGNMENTS>`, ...lines, `${indent}</MODIFIERASSIGNMENTS>`] : [];
  };
  const faderBase = (gain: number, pan: number) => (param: string) => (param === 'volume' ? gainToFader (gain) : param === 'pan' ? pan : undefined);
  const synthBase = (s: SynthSettings | undefined) => (param: string) => s?.p[param];

  /** A plugin element, with its links inside. */
  const pluginLines = (indent: string, attrs: string, inner: string[]) =>
    inner.length ? [`${indent}<PLUGIN ${attrs}>`, ...inner, `${indent}</PLUGIN>`] : [`${indent}<PLUGIN ${attrs}/>`];

  // Tracks get their ids as they're written: plugins pointing at a track (a sidechain) get a mark, filled in at the end
  const trackIds = new Map<string, number>();
  const trackMark = (trackId: string) => `@@track:${encodeURIComponent (trackId)}@@`;
  /** Kept XML of a track's plugin: LFO sources are the ids the LITE gives the track's LFOs now. */
  const relink = (t: Track, xml: string) => xml
    .replace (/(<LFO\b[^>]*?\ssource=")([^"]*)"/g, (m, head: string, src: string) => { const n = lfoIds.get (`${t.id}:${src}`); return n !== undefined ? `${head}${n}"` : m; })
    .replace (/(\ssidechainSourceID=")([^"]*)"/g, (_, head: string, src: string) => `${head}${src ? trackMark (src) : ''}"`);
  const effectLines = (t: Track, e: Effect, indent: string): string[] => {
    if (e.raw) return [indent + relink (t, e.raw.replace (/^(<PLUGIN\b[^>]*?\s)id="[^"]*"/, `$1id="${id++}"`))];
    const attrs = [`type="${esc (e.type)}"`, `id="${id++}"`, `enabled="${e.on ? 1 : 0}"`];
    for (const k of Object.keys (fxDefaults[e.type] ?? {})) attrs.push (`${fxAttr (e.type, k)}="${fmt (e.p[k] ?? fxDefaults[e.type][k])}"`);
    if (e.type === 'impConvolution') {
      attrs.push (`room="${e.room ?? 2}"`);
      if (e.irFile && e.room === -1) attrs.push (`irFile="${esc (opts.source ? opts.source (e.irFile) : e.irFile)}"`);
    }
    const inner = e.inner ? relink (t, e.inner).split ('\n').map (l => `${indent}  ${l.trimStart()}`) : [];
    if (e.type === 'impVocoder' && e.sidechain) {
      // The other track into the carrier input, as the app wires it (Plugin::guessSidechainRouting)
      attrs.push (`sidechainSourceID="${trackMark (e.sidechain)}"`);
      inner.push (`${indent}  <SIDECHAINCONNECTIONS>`);
      for (const [src, dst] of [[0, 0], [1, 1], [2, 2], [3, 2]]) inner.push (`${indent}    <SIDECHAINCONNECTION srcChan="${src}" dstChan="${dst}"/>`);
      inner.push (`${indent}  </SIDECHAINCONNECTIONS>`);
    }
    return pluginLines (indent, attrs.join (' '), inner);
  };

  out.push ('<?xml version="1.0" encoding="UTF-8"?>');
  out.push (`<EDIT appVersion="Imp LITE" projectID="0/1"${targetAttr}${masterAttr}${scaleAttr}${launchAttr}${grooveAttr}>`);
  if (p.loop)
    out.push (`  <TRANSPORT loopPoint1="${fmt (beatsToSec (p.loop.from))}" loopPoint2="${fmt (beatsToSec (p.loop.to))}" looping="${p.loop.on ? 1 : 0}"/>`);
  out.push ('  <TEMPOSEQUENCE>');
  out.push (`    <TEMPO startBeat="0.0" bpm="${fmt (p.bpm)}" curve="1.0"/>`);
  out.push ('    <TIMESIG numerator="4" denominator="4" startBeat="0.0"/>');
  out.push ('  </TEMPOSEQUENCE>');
  if (p.grooves?.length) {
    // The song's grooves, as the app keeps them (the clips name them in impGroove)
    out.push ('  <IMPGROOVES>');
    for (const g of p.grooves)
      out.push (`    <GROOVE id="${esc (g.id)}" name="${esc (g.name)}" stepsPerBeat="${g.stepsPerBeat}" timing="${g.timing.map (x => fmt (x)).join (' ')}" accent="${g.accent.map (x => fmt (x)).join (' ')}"/>`);
    out.push ('  </IMPGROOVES>');
  }

  if (rackIds.size) {
    // Instrument racks in Tracktion's format; the app wires the chains again when it opens them (impLite)
    out.push ('  <RACKS>');
    for (const [t, rackId] of rackIds) {
      const r = t.rack!;
      out.push (`    <RACK id="${rackId}" name="${esc (r.name)}" impRackKind="instrument" impLite="1">`);
      for (const n of ['midi input', 'input 1 (left)', 'input 2 (right)']) out.push (`      <INPUT name="${n}"/>`);
      for (const n of ['midi output', 'output 1 (left)', 'output 2 (right)']) out.push (`      <OUTPUT name="${n}"/>`);
      out.push (`      <MACROPARAMETERS id="${id++}">`);
      out.push ('        <MODIFIERASSIGNMENTS/>');   // Tracktion reads freed memory if it has to create this while loading
      macroIds.get (t)!.forEach ((mid, i) =>
        out.push (`        <MACROPARAMETER id="${mid}" name="Macro ${i + 1}" defaultValue="0.0" value="${fmt (r.macros[i] ?? 0)}"/>`));
      out.push ('      </MACROPARAMETERS>');
      r.layers.forEach ((layer, c) => {
        const y = fmt (0.1 * (c + 1));
        const instance = (x: string, lines: string[]) => out.push (`      <PLUGININSTANCE x="${x}" y="${y}">`, ...lines, '      </PLUGININSTANCE>');
        if (layer.low > 0 || layer.high < 127)
          instance ('0.25', [`        <PLUGIN type="impNoteRange" id="${id++}" enabled="1" impChain="${c}" low="${layer.low}" high="${layer.high}"/>`]);
        const prefix = `layer.${c}.`;
        if (layer.synth)
          instance ('0.3333', pluginLines ('        ', `type="${layer.synth.type === 'wavetable' ? 'impWavetable' : 'impGranular'}" id="${id++}" enabled="1" impChain="${c}" ${synthAttrs (layer.synth, mpeTracks.has (t))}`,
                                           assignments (t, '          ', prefix + 'synth.', synthBase (layer.synth))));
        else if (layer.instrument)
          instance ('0.3333', [`        <PLUGIN type="impSampler" id="${id++}" enabled="1" impChain="${c}" instrument="${esc (layer.instrument)}" sound=""${mpeTracks.has (t) ? ' mpe="1"' : ''}/>`]);
        else
          instance ('0.3333', [`        <PLUGIN type="4osc" id="${id++}" enabled="1" impChain="${c}" impPreset="${esc (layer.preset ?? 'Pad suave')}"${mpeTracks.has (t) ? ' mpe="1"' : ''}/>`]);
        const flags = (layer.muted ? ' impMute="1"' : '') + (layer.soloed ? ' impSolo="1"' : '');
        instance ('0.9', pluginLines ('        ', `type="volume" id="${id++}" enabled="1" impChainFader="1" impChain="${c}" impChainName="${esc (layer.name)}" volume="${fmt (gainToFader (layer.volume))}" pan="${fmt (layer.pan)}"${flags}`,
                                      assignments (t, '          ', prefix, faderBase (layer.volume, layer.pan))));
      });
      out.push ('    </RACK>');
    }
    out.push ('  </RACKS>');
  }

  const writeClip = (c: Clip, indent: string, inSlot: boolean) => {
    const loopAttrs = inSlot && c.type !== 'step' ? ` loopStartBeats="0.0" loopLengthBeats="${fmt (c.length)}"` : '';
    const follow = inSlot && c.follow ? followAttrs (c.follow) : '';
    const offset = c.type === 'audio' && c.offset ? fmt (c.offset) : '0.0';
    const groove = c.type !== 'audio' && c.groove ? ` impGroove="${esc (c.groove)}"` : '';
    const common = `name="${esc (c.name)}" start="${fmt (beatsToSec (inSlot ? 0 : c.start))}" length="${fmt (beatsToSec (c.length))}" offset="${offset}" id="${id++}"${groove}`;
    if (c.type === 'midi') {
      out.push (`${indent}<MIDICLIP ${common} sync="0" speed="1.0"${c.mpe ? ' mpeMode="1"' : ''}${loopAttrs}${follow}>`);
      out.push (`${indent}  <SEQUENCE ver="1" channelNumber="1">`);
      for (const n of [...c.notes].sort ((a, b) => a.start - b.start || a.pitch - b.pitch)) writeNote (out, n, indent + '    ');
      out.push (`${indent}  </SEQUENCE>`);
      if (inSlot && c.follow) writeFollow (out, c.follow, indent + '  ');
      out.push (`${indent}</MIDICLIP>`);
    } else if (c.type === 'step') {
      const loopBeats = c.numSteps * c.stepLength;
      out.push (`${indent}<STEPCLIP ${common} sequence="0" loopStartBeats="0.0" loopLengthBeats="${fmt (loopBeats)}"${follow}>`);
      out.push (`${indent}  <CHANNELS>`);
      for (const r of c.rows) out.push (`${indent}    <CHANNEL channel="1" note="${r.note}" velocity="96" name="${esc (r.name)}"/>`);
      out.push (`${indent}  </CHANNELS>`);
      out.push (`${indent}  <PATTERNS>`);
      out.push (`${indent}    <PATTERN numNotes="${c.numSteps}" noteLength="${fmt (c.stepLength)}">`);
      for (const r of c.rows) {
        const bits = [...r.steps].reverse().map (s => (s ? '1' : '0')).join ('').replace (/^0+/, '');   // highest step first
        const vels = r.vel && r.vel.some ((v, s) => r.steps[s] && v !== 127)
          ? ` velocities="${Array.from ({ length: c.numSteps }, (_, s) => Math.round (r.vel![s] ?? 127)).join (' ')}"` : '';
        out.push (bits ? `${indent}      <CHANNEL pattern="${bits}"${vels}/>` : `${indent}      <CHANNEL/>`);
      }
      out.push (`${indent}    </PATTERN>`);
      out.push (`${indent}  </PATTERNS>`);
      if (inSlot && c.follow) writeFollow (out, c.follow, indent + '  ');
      out.push (`${indent}</STEPCLIP>`);
    } else {
      const audio = `${common} source="${esc (opts.source ? opts.source (c.source) : c.source)}"${c.gain ? ` gain="${fmt (c.gain)}"` : ''}`;
      if (inSlot && c.follow) {
        out.push (`${indent}<AUDIOCLIP ${audio}${follow}>`);
        writeFollow (out, c.follow, indent + '  ');
        out.push (`${indent}</AUDIOCLIP>`);
      } else {
        out.push (`${indent}<AUDIOCLIP ${audio}/>`);
      }
    }
  };

  for (const t of p.tracks) {
    trackIds.set (t.id, id);
    const attrs = [`id="${id++}"`, `name="${esc (t.name)}"`, `impKind="${t.kind}"`, `colour="${argb (t.colour)}"`];
    if (t.muted) attrs.push ('mute="1"');
    if (t.preset) attrs.push (`impPreset="${esc (t.preset)}"`);
    const rackId = rackIds.get (t);
    const synth = t.kind === 'instrument' && rackId === undefined ? t.synth : undefined;
    if (t.kind === 'instrument' && t.instrument && !synth && rackId === undefined) attrs.push (`impInstrument="${esc (t.instrument)}"`);
    if (t.kind === 'drums' && t.kit) attrs.push (`impKit="${esc (t.kit)}"`);
    if (t.reverb !== undefined) attrs.push (`impReverbSend="${fmt (t.reverb)}"`);
    if (t.kind === 'audio' && t.vocal) attrs.push (`impVocalChain="${esc (t.vocal)}"`);
    out.push (`  <TRACK ${attrs.join (' ')}>`);
    if (t.kind === 'drums' && t.pads) {
      // The pads as the web set them: the app builds its kit and applies these when it opens the song
      out.push ('    <IMPPADS>');
      for (const pad of t.pads) {
        const a = [`note="${pad.note}"`, `name="${esc (pad.name)}"`];
        if (pad.sample) a.push (`sample="${esc (pad.sample.startsWith ('impkit:') || !opts.source ? pad.sample : opts.source (pad.sample))}"`);
        if (pad.gain) a.push (`gain="${fmt (pad.gain)}"`);
        if (pad.pan) a.push (`pan="${fmt (pad.pan)}"`);
        if (pad.tune) a.push (`tune="${pad.tune}"`);
        if (pad.choke) a.push (`choke="${pad.choke}"`);
        if (pad.gated) a.push ('gated="1"');
        out.push (`      <PAD ${a.join (' ')}/>`);
      }
      out.push ('    </IMPPADS>');
    }
    if (t.lfos?.length) {
      out.push ('    <MODIFIERS>');
      for (const l of t.lfos)
        out.push (`      <LFO id="${lfoIds.get (`${t.id}:${l.id}`)}" wave="${l.wave}" syncType="${l.sync}" rateType="${l.rateType}" rate="${fmt (l.rate)}" depth="${fmt (l.depth)}" bipolar="${l.bipolar ? 1 : 0}" phase="${fmt (l.phase)}" offset="${fmt (l.offset)}"/>`);
      out.push ('    </MODIFIERS>');
    }
    if (numScenes > 0 && t.kind !== 'audio') {
      out.push ('    <CLIPSLOTS>');
      for (let s = 0; s < numScenes; ++s) {
        const c = t.slots?.[s];
        if (!c) { out.push (`      <CLIPSLOT id="${id++}"/>`); continue; }
        out.push (`      <CLIPSLOT id="${id++}">`);
        writeClip (c, '        ', true);
        out.push ('      </CLIPSLOT>');
      }
      out.push ('    </CLIPSLOTS>');
    }
    // MIDI effects of the app before the instrument, then the instrument, then the effects
    for (const e of t.effects ?? []) if (e.pre) out.push (...effectLines (t, e, '    '));
    if (rackId !== undefined)
      out.push (`    <PLUGIN type="rack" rackType="${rackId}" id="${id++}" enabled="1"/>`);
    else if (synth)
      out.push (...pluginLines ('    ', `type="${synth.type === 'wavetable' ? 'impWavetable' : 'impGranular'}" id="${id++}" enabled="1" ${synthAttrs (synth, mpeTracks.has (t))}`,
                                assignments (t, '      ', 'synth.', synthBase (synth))));
    for (const e of t.effects ?? []) if (!e.pre) out.push (...effectLines (t, e, '    '));
    const pan = t.pan ?? 0;
    out.push (...pluginLines ('    ', `type="volume" id="${id++}" enabled="1" volume="${fmt (gainToFader (t.volume))}"${pan ? ` pan="${fmt (pan)}"` : ''}`,
                              assignments (t, '      ', '', faderBase (t.volume, pan))));
    for (const c of t.clips) writeClip (c, '    ', false);
    out.push ('  </TRACK>');
  }
  if (numScenes > 0) {
    out.push ('  <SCENES>');
    for (let s = 0; s < numScenes; ++s) {
      const n = p.scenes?.[s];
      out.push (n ? `    <SCENE name="${esc (n)}"/>` : '    <SCENE/>');
    }
    out.push ('  </SCENES>');
  }
  out.push ('</EDIT>');
  // The marks of the tracks a plugin points at (a track that is gone: no sidechain)
  return (out.join ('\n') + '\n').replace (/@@track:([^@]*)@@/g, (_, t: string) => String (trackIds.get (decodeURIComponent (t)) ?? ''));
}

// ---------------------------------------------------------------- what to play

/** One note to play. expr: the note's MPE expression (only from clips in MPE mode). */
export interface PlayEvent { track: Track; time: number; pitch: number; velocity: number; length: number; expr?: NoteExpr }

/** The notes of a clip between two song beats. origin: song beat of the clip's beat 0; the clip
    ends at `end`; loop > 0 repeats its content every `loop` beats (Session View clips). feel: the
    clip's groove (clipFeel), which moves where its notes sound (picked by where they are written). */
export function clipEvents (track: Track, c: Clip, origin: number, end: number, loop: number, from: number, to: number, out: PlayEvent[],
                            feel?: { g: Groove; amount: number } | null) {
  if (end <= from || origin >= to) return;
  const start = out.length;
  if (c.type === 'midi') {
    const span = loop > 0 ? loop : c.length;
    const first = loop > 0 ? Math.max (0, Math.floor ((from - origin) / loop)) : 0;
    for (let k = first; origin + k * span < Math.min (to, end); ++k) {
      for (const n of c.notes) {
        const at = origin + k * span + n.start;
        if (n.start < span && n.start < c.length && at >= from && at < to && at < end) {
          const e: PlayEvent = { track, time: at, pitch: n.pitch, velocity: n.velocity, length: Math.min (n.length, span - n.start) };
          if (c.mpe && n.expr) e.expr = n.expr;
          out.push (e);
        }
      }
      if (loop <= 0) break;
    }
  } else if (c.type === 'step') {
    const pattern = c.numSteps * c.stepLength;
    const firstLoop = Math.max (0, Math.floor ((from - origin) / pattern));
    for (let k = firstLoop; origin + k * pattern < Math.min (to, end); ++k)
      c.rows.forEach (row => row.steps.forEach ((on, st) => {
        const at = origin + k * pattern + st * c.stepLength;
        if (on && at >= from && at < to && at < end)
          out.push ({ track, time: at, pitch: row.note, velocity: stepVelocity (row, st), length: c.stepLength });
      }));
  }
  if (feel)
    for (let i = start; i < out.length; ++i) {
      const e = out[i];
      const t0 = applyGroove (feel.g, e.time, feel.amount), t1 = applyGroove (feel.g, e.time + e.length, feel.amount);
      e.time = t0;
      e.length = Math.max (1e-3, t1 - t0);
    }
}

/** Every note that sounds between two beats (step clips repeat their pattern along the clip).
    Tracks for which `skip` says so (playing the Session View) are left out. */
export function eventsBetween (p: Project, from: number, to: number, skip?: (t: Track) => boolean): PlayEvent[] {
  const events: PlayEvent[] = [];
  for (const track of p.tracks) {
    if (track.muted || skip?.(track)) continue;
    for (const c of track.clips) clipEvents (track, c, c.start, c.start + c.length, 0, from, to, events, c.type === 'audio' ? null : clipFeel (p, c));
  }
  return events.sort ((a, b) => a.time - b.time);
}

export function songLength (p: Project): number {
  let end = 0;
  for (const t of p.tracks) for (const c of t.clips) end = Math.max (end, c.start + c.length);
  return Math.max (4, Math.ceil (end / 4) * 4);
}
