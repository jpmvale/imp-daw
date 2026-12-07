// The song: tracks and clips, in beats. Reads and writes the desktop app's .impdaw files
// (Tracktion Edit XML), keeping the parts the web version understands.

export type TrackKind = 'instrument' | 'drums' | 'audio';

export interface Note { pitch: number; start: number; length: number; velocity: number }

export interface StepRow { note: number; name: string; steps: boolean[]; vel?: number[] }   // vel: 1..127 per step (127 if absent)

export interface MidiClip { type: 'midi'; id: string; name: string; start: number; length: number; notes: Note[] }

export interface StepClip { type: 'step'; id: string; name: string; start: number; length: number; numSteps: number; stepLength: number; rows: StepRow[] }

export interface AudioClip { type: 'audio'; id: string; name: string; start: number; length: number; source: string }

export type Clip = MidiClip | StepClip | AudioClip;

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
  reverb?: number;       // send to the reverb, in dB (absent = off)
  vocal?: string;        // an audio track ready for singing: the app puts this vocal chain on it ('pop')
  clips: Clip[];
}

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

const plugin = (parent: Element, type: string) =>
  Array.from (parent.children).find (c => c.nodeName === 'PLUGIN' && c.getAttribute ('type') === type) ?? null;

function kindOf (track: Element): TrackKind {
  const k = track.getAttribute ('impKind');
  if (k === 'drums' || k === 'audio' || k === 'instrument') return k;
  if (plugin (track, 'sampler')) return 'drums';
  if (plugin (track, '4osc') || plugin (track, 'impSampler')) return 'instrument';
  return 'audio';
}

/** Which library sound an instrument track plays: the web's own attribute, or the app's sampler. */
function instrumentOf (track: Element): string | undefined {
  const own = track.getAttribute ('impInstrument');
  if (own) return own;
  const sampler = plugin (track, 'impSampler');
  if (!sampler) return undefined;
  const id = sampler.getAttribute ('instrument');
  if (id) return id;
  return /bass808\.wav$/i.test (sampler.getAttribute ('sound') ?? '') ? '808' : undefined;
}

export function parseImpdaw (xml: string, name = 'Projeto'): Project {
  const doc = new DOMParser().parseFromString (xml, 'application/xml');
  const edit = doc.documentElement;
  if (!edit || edit.nodeName !== 'EDIT' || doc.getElementsByTagName ('parsererror').length)
    throw new Error ('Este arquivo não é um projeto do Imp (.impdaw).');

  const tempo = edit.querySelector ('TEMPOSEQUENCE > TEMPO');
  const bpm = tempo ? num (tempo, 'bpm', 120) : 120;
  const secToBeats = (s: number) => s * bpm / 60;
  const project: Project = { name, bpm, tracks: [] };
  const trackElements = Array.from (edit.children).filter (c => c.nodeName === 'TRACK');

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
    const volumePlugin = plugin (t, 'volume');
    const track: Track = {
      id: t.getAttribute ('id') ?? newId(), name: t.getAttribute ('name') ?? 'Faixa', kind,
      colour: toHexColour (t.getAttribute ('colour'), palette[project.tracks.length % palette.length]),
      volume: volumePlugin ? Math.min (4, faderToGain (num (volumePlugin, 'volume', gainToFader (1)))) : 0.8,
      muted: t.getAttribute ('mute') === '1',
      preset: t.getAttribute ('impPreset') ?? (kind === 'instrument' ? 'Pad suave' : ''),
      clips: [],
    };
    if (kind === 'instrument') {
      const instrument = instrumentOf (t);
      if (instrument) track.instrument = instrument;
    }
    if (kind === 'drums') track.kit = t.getAttribute ('impKit') || 'eletronico';
    if (kind === 'audio' && t.getAttribute ('impVocalChain')) track.vocal = t.getAttribute ('impVocalChain')!;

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
      const start = secToBeats (num (c, 'start'));
      const length = secToBeats (num (c, 'length'));
      const clipName = c.getAttribute ('name') ?? '';
      const id = c.getAttribute ('id') ?? newId();
      if (c.nodeName === 'MIDICLIP') {
        const notes: Note[] = Array.from (c.querySelectorAll ('SEQUENCE > NOTE')).map (n => ({
          pitch: num (n, 'p', 60), start: num (n, 'b'), length: num (n, 'l', 0.25), velocity: num (n, 'v', 100),
        }));
        track.clips.push ({ type: 'midi', id, name: clipName || 'MIDI', start, length, notes });
      } else if (c.nodeName === 'STEPCLIP') {
        const pattern = c.querySelector ('PATTERNS > PATTERN');
        const numSteps = pattern ? num (pattern, 'numNotes', 16) : 16;
        const channels = Array.from (c.querySelectorAll (':scope > CHANNELS > CHANNEL'));
        const patternRows = pattern ? Array.from (pattern.children).filter (e => e.nodeName === 'CHANNEL') : [];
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
        track.clips.push ({ type: 'step', id, name: clipName || 'Padrão', start, length, numSteps,
                            stepLength: pattern ? num (pattern, 'noteLength', 0.25) : 0.25, rows });
      } else if (c.nodeName === 'AUDIOCLIP') {
        track.clips.push ({ type: 'audio', id, name: clipName || 'Áudio', start, length, source: c.getAttribute ('source') ?? '' });
      }
    }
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
  return project;
}

// Tracktion's volume plugin stores a fader position: dB = 20 ln(pos) + 6
export const faderToGain = (pos: number) => (pos > 0 ? Math.pow (10, (20 * Math.log (pos) + 6) / 20) : 0);
export const gainToFader = (gain: number) => (gain > 0 ? Math.exp ((20 * Math.log10 (gain) - 6) / 20) : 0);

// ---------------------------------------------------------------- writing .impdaw

const esc = (s: string) => s.replace (/&/g, '&amp;').replace (/</g, '&lt;').replace (/>/g, '&gt;').replace (/"/g, '&quot;');
const argb = (hex: string) => `ff${hex.replace ('#', '').toLowerCase()}`;
const fmt = (n: number) => (Math.round (n * 1e6) / 1e6).toString();

/** A minimal Edit the desktop app opens: tempo, loop, tracks with what they play, MIDI and step clips.
    The app fills in the plugins (instrument, kit, reverb return and sends, master) when it opens it. */
export function toImpdaw (p: Project): string {
  const beatsToSec = (b: number) => b * 60 / p.bpm;
  let id = 2000;
  const out: string[] = [];
  const m = p.master;
  const masterAttr = m && (m.mastered || m.limiterGainDb !== 0 || m.ceilingDb !== -0.3)
    ? ` impLiteMaster="${[m.mastered ? 1 : 0, m.lowShelfDb, m.highShelfDb, m.compThresholdDb, m.limiterGainDb, m.ceilingDb].map (fmt).join (';')}"` : '';
  const targetAttr = p.loudnessTarget !== undefined ? ` impLoudnessTarget="${p.loudnessTarget}"` : '';
  out.push ('<?xml version="1.0" encoding="UTF-8"?>');
  out.push (`<EDIT appVersion="Imp LITE" projectID="0/1"${targetAttr}${masterAttr}>`);
  if (p.loop)
    out.push (`  <TRANSPORT loopPoint1="${fmt (beatsToSec (p.loop.from))}" loopPoint2="${fmt (beatsToSec (p.loop.to))}" looping="${p.loop.on ? 1 : 0}"/>`);
  out.push ('  <TEMPOSEQUENCE>');
  out.push (`    <TEMPO startBeat="0.0" bpm="${fmt (p.bpm)}" curve="1.0"/>`);
  out.push ('    <TIMESIG numerator="4" denominator="4" startBeat="0.0"/>');
  out.push ('  </TEMPOSEQUENCE>');
  for (const t of p.tracks) {
    const attrs = [`id="${id++}"`, `name="${esc (t.name)}"`, `impKind="${t.kind}"`, `colour="${argb (t.colour)}"`];
    if (t.muted) attrs.push ('mute="1"');
    if (t.preset) attrs.push (`impPreset="${esc (t.preset)}"`);
    if (t.kind === 'instrument' && t.instrument) attrs.push (`impInstrument="${esc (t.instrument)}"`);
    if (t.kind === 'drums' && t.kit) attrs.push (`impKit="${esc (t.kit)}"`);
    if (t.reverb !== undefined) attrs.push (`impReverbSend="${fmt (t.reverb)}"`);
    if (t.kind === 'audio' && t.vocal) attrs.push (`impVocalChain="${esc (t.vocal)}"`);
    out.push (`  <TRACK ${attrs.join (' ')}>`);
    out.push (`    <PLUGIN type="volume" id="${id++}" enabled="1" volume="${fmt (gainToFader (t.volume))}"/>`);
    for (const c of t.clips) {
      const common = `name="${esc (c.name)}" start="${fmt (beatsToSec (c.start))}" length="${fmt (beatsToSec (c.length))}" offset="0.0" id="${id++}"`;
      if (c.type === 'midi') {
        out.push (`    <MIDICLIP ${common} sync="0" speed="1.0">`);
        out.push ('      <SEQUENCE ver="1" channelNumber="1">');
        for (const n of [...c.notes].sort ((a, b) => a.start - b.start || a.pitch - b.pitch))
          out.push (`        <NOTE p="${n.pitch}" b="${fmt (n.start)}" l="${fmt (n.length)}" v="${Math.round (n.velocity)}" c="0"/>`);
        out.push ('      </SEQUENCE>');
        out.push ('    </MIDICLIP>');
      } else if (c.type === 'step') {
        const loopBeats = c.numSteps * c.stepLength;
        out.push (`    <STEPCLIP ${common} sequence="0" loopStartBeats="0.0" loopLengthBeats="${fmt (loopBeats)}">`);
        out.push ('      <CHANNELS>');
        for (const r of c.rows) out.push (`        <CHANNEL channel="1" note="${r.note}" velocity="96" name="${esc (r.name)}"/>`);
        out.push ('      </CHANNELS>');
        out.push ('      <PATTERNS>');
        out.push (`        <PATTERN numNotes="${c.numSteps}" noteLength="${fmt (c.stepLength)}">`);
        for (const r of c.rows) {
          const bits = [...r.steps].reverse().map (s => (s ? '1' : '0')).join ('').replace (/^0+/, '');   // highest step first
          const vels = r.vel && r.vel.some ((v, s) => r.steps[s] && v !== 127)
            ? ` velocities="${Array.from ({ length: c.numSteps }, (_, s) => Math.round (r.vel![s] ?? 127)).join (' ')}"` : '';
          out.push (bits ? `          <CHANNEL pattern="${bits}"${vels}/>` : '          <CHANNEL/>');
        }
        out.push ('        </PATTERN>');
        out.push ('      </PATTERNS>');
        out.push ('    </STEPCLIP>');
      } else {
        out.push (`    <AUDIOCLIP ${common} source="${esc (c.source)}"/>`);
      }
    }
    out.push ('  </TRACK>');
  }
  out.push ('</EDIT>');
  return out.join ('\n') + '\n';
}

// ---------------------------------------------------------------- what to play

export interface PlayEvent { track: Track; time: number; pitch: number; velocity: number; length: number }

/** Every note that sounds between two beats (step clips repeat their pattern along the clip). */
export function eventsBetween (p: Project, from: number, to: number): PlayEvent[] {
  const events: PlayEvent[] = [];
  const solo = p.tracks.filter (t => !t.muted);
  for (const track of solo) {
    for (const c of track.clips) {
      const clipEnd = c.start + c.length;
      if (clipEnd <= from || c.start >= to) continue;
      if (c.type === 'midi') {
        for (const n of c.notes) {
          const at = c.start + n.start;
          if (n.start < c.length && at >= from && at < to)
            events.push ({ track, time: at, pitch: n.pitch, velocity: n.velocity, length: Math.min (n.length, c.length - n.start) });
        }
      } else if (c.type === 'step') {
        const loop = c.numSteps * c.stepLength;
        const firstLoop = Math.max (0, Math.floor ((from - c.start) / loop));
        for (let k = firstLoop; c.start + k * loop < Math.min (to, clipEnd); ++k)
          c.rows.forEach (row => row.steps.forEach ((on, s) => {
            const at = c.start + k * loop + s * c.stepLength;
            if (on && at >= from && at < to && at < clipEnd)
              events.push ({ track, time: at, pitch: row.note, velocity: stepVelocity (row, s), length: c.stepLength });
          }));
      }
    }
  }
  return events.sort ((a, b) => a.time - b.time);
}

export function songLength (p: Project): number {
  let end = 0;
  for (const t of p.tracks) for (const c of t.clips) end = Math.max (end, c.start + c.length);
  return Math.max (4, Math.ceil (end / 4) * 4);
}
