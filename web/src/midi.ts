// Web MIDI: a keyboard plays the selected track (MPE too: channels 2-16 carry each note's bend,
// pressure and slide), Gravar records it into a MIDI clip, and a Launchpad or Push becomes the
// Session View's launcher (pads.ts).
import type { App } from './ui-context';
import { finishAudioRecording, isRecordingAudio, recordTarget, startAudioRecording } from './ui-audio';
import type { HeldNote } from './engine';
import type { ExprPoint, Note, NoteExpr, Track } from './project';
import { newMidiClip } from './project';
import { PadController, detect, modelNames } from './pads';

const $ = (id: string) => document.getElementById (id)!;

interface Held { track: Track; note: HeldNote | null; pitch: number; channel: number; rec: RecNote | null }
interface RecNote { note: Note; start: number; expr: { bend: ExprPoint[]; pres: ExprPoint[]; timb: ExprPoint[] }; first: { bend: number; pres: number; timb: number } }

let access: MIDIAccess | null = null;
let sysexAllowed = false;
const pads = new Map<string, { pad: PadController; output: MIDIOutput }>();   // by input id
const held = new Map<string, Held>();             // `${input}:${channel}:${pitch}`
const channelState = new Map<string, { bend: number; pres: number; timb: number }>();   // `${input}:${channel}`
let recording: { notes: RecNote[]; track: Track } | null = null;
let app: App;
let refreshTimer = 0;

const supported = () => typeof navigator !== 'undefined' && 'requestMIDIAccess' in navigator;

export function initMidi (a: App) {
  app = a;
  $ ('midi').onclick = () => { $ ('midiDialog').hidden = false; fillDialog(); };
  $ ('midiClose').onclick = () => { $ ('midiDialog').hidden = true; };
  $ ('midiDialog').onclick = (e) => { if (e.target === $ ('midiDialog')) $ ('midiDialog').hidden = true; };
  $ ('midiConnect').onclick = () => void connect();
  $ ('record').onclick = () => toggleRecord();
  fillDialog();
}

async function connect() {
  if (!supported()) { fillDialog(); return; }
  try {
    access = await navigator.requestMIDIAccess ({ sysex: true });
    sysexAllowed = true;
  } catch {
    // Without SysEx a keyboard still works; the pads need it to take over
    try { access = await navigator.requestMIDIAccess(); sysexAllowed = false; }
    catch (err) { $ ('midiState').textContent = `O navegador não deu acesso ao MIDI: ${(err as Error).message}`; return; }
  }
  access.onstatechange = () => { hookPorts(); fillDialog(); };
  hookPorts();
  fillDialog();
  window.clearInterval (refreshTimer);
  refreshTimer = window.setInterval (tick, 50);
}

/** Inputs feed handle(); controllers get a PadController on their matching output. */
function hookPorts() {
  if (!access) return;
  const seen = new Set<string>();
  for (const input of access.inputs.values()) {
    seen.add (input.id);
    input.onmidimessage = (e) => { if (e.data) handle (input, e.data); };
    const model = detect (input.name ?? '');
    if (model && sysexAllowed && !pads.has (input.id)) {
      const output = [...access.outputs.values()].find (o => detect (o.name ?? '') === model && o.state === 'connected');
      if (output) {
        const pad = new PadController (model, app, bytes => { try { output.send (bytes); } catch (err) { console.warn ('MIDI', err); } });
        pads.set (input.id, { pad, output });
        if (localStorage.getItem (`imp-lite-pad-off:${input.name}`) !== '1') pad.start();
      }
    }
  }
  for (const id of [...pads.keys()]) if (!seen.has (id) || access.inputs.get (id)?.state !== 'connected') pads.delete (id);
}

function fillDialog() {
  const state = $ ('midiState'), list = $ ('midiDevices'), connectBtn = $ ('midiConnect') as HTMLButtonElement;
  list.innerHTML = '';
  if (!supported()) {
    state.textContent = 'Este navegador não tem Web MIDI. Use o Chrome, o Edge ou o Firefox no computador.';
    connectBtn.hidden = true;
    return;
  }
  connectBtn.hidden = !!access;
  if (!access) { state.textContent = 'Conecte um teclado MIDI, um Launchpad (X, Mini MK3, Pro MK3) ou um Push 2/3 e permita o acesso.'; return; }
  const inputs = [...access.inputs.values()].filter (i => i.state === 'connected');
  state.textContent = inputs.length ? 'Dispositivos conectados:' : 'Nenhum dispositivo MIDI conectado. Ligue um e ele aparece aqui.';
  if (!sysexAllowed && inputs.some (i => detect (i.name ?? '')))
    state.textContent += ' O navegador não permitiu SysEx: o Launchpad e o Push só funcionam como teclado.';
  for (const input of inputs) {
    const li = document.createElement ('li');
    const name = document.createElement ('b');
    name.textContent = input.name ?? 'MIDI';
    const what = document.createElement ('span');
    what.className = 'dim';
    const p = pads.get (input.id);
    if (p) {
      const box = document.createElement ('label');
      const check = document.createElement ('input');
      check.type = 'checkbox';
      check.checked = localStorage.getItem (`imp-lite-pad-off:${input.name}`) !== '1';
      check.onchange = () => {
        localStorage.setItem (`imp-lite-pad-off:${input.name}`, check.checked ? '0' : '1');
        if (check.checked) p.pad.start(); else p.pad.stop();
      };
      box.append (check, ` ${modelNames[p.pad.model]}: lançador da Session View`);
      what.append (box);
    } else what.textContent = 'Teclado: toca a faixa selecionada';
    li.append (name, what);
    list.append (li);
  }
}

function tick() {
  for (const { pad } of pads.values()) pad.refresh();
  if (recording && !app.player.playing) finishRecording();
}

// ---------------------------------------------------------------- notes

const playableTrack = () => {
  const t = app.selectedTrack();
  return t && t.kind !== 'audio' ? t : null;
};

function handle (input: MIDIInput, data: Uint8Array) {
  const p = pads.get (input.id);
  if (p && p.pad.handle (data)) return;
  const status = data[0] & 0xf0, channel = (data[0] & 0x0f) + 1;
  const mpe = channel >= 2;   // MPE lower zone: member channels 2-16 carry one note each
  const chKey = `${input.id}:${channel}`;
  const ch = channelState.get (chKey) ?? { bend: 0, pres: 0, timb: 0.5 };
  channelState.set (chKey, ch);
  if (status === 0x90 && data[2] > 0) {
    const t = playableTrack();
    if (!t) return;
    const pitch = data[1], velocity = data[2];
    const key = `${input.id}:${channel}:${pitch}`;
    if (held.has (key)) noteOff (key);
    const expr: NoteExpr | undefined = mpe && t.kind === 'instrument' ? { bend: ch.bend, pres: ch.pres, timb: ch.timb } : undefined;
    const h: Held = { track: t, note: app.player.noteOn (t, pitch, velocity, expr), pitch, channel, rec: null };
    if (recording && recording.track === t) {
      const start = app.player.position();
      h.rec = { note: { pitch, start, length: 0.25, velocity }, start, expr: { bend: [], pres: [], timb: [] }, first: { ...ch } };
      if (!mpe) h.rec.first = { bend: 0, pres: 0, timb: 0.5 };
      recording.notes.push (h.rec);
    }
    held.set (key, h);
    return;
  }
  if (status === 0x80 || (status === 0x90 && data[2] === 0)) { noteOff (`${input.id}:${channel}:${data[1]}`); return; }
  // Expression: per channel (MPE) or for the whole keyboard (channel 1 bend, ±2 semitones)
  let kind: 'bend' | 'pres' | 'timb' | null = null, v = 0;
  if (status === 0xe0) { kind = 'bend'; v = ((data[2] << 7 | data[1]) - 8192) / 8192 * (mpe ? 48 : 2); }
  else if (status === 0xd0) { kind = 'pres'; v = data[1] / 127; }
  else if (status === 0xb0 && data[1] === 74) { kind = 'timb'; v = data[2] / 127; }
  if (!kind) return;
  ch[kind] = v;
  for (const h of held.values()) {
    if (h.channel !== channel || !h.note) continue;
    if (!mpe && kind !== 'bend') continue;
    app.player.express (h.note, kind, v);
    if (h.rec && mpe) h.rec.expr[kind].push ({ b: Math.max (0, app.player.position() - h.rec.start), v: Math.round (v * 1000) / 1000 });
  }
}

function noteOff (key: string) {
  const h = held.get (key);
  if (!h) return;
  held.delete (key);
  app.player.noteOff (h.note);
  if (h.rec) endRecNote (h.rec);
}

function endRecNote (r: RecNote) {
  let end = app.player.position();
  const loop = app.project().loop;
  if (end < r.start && loop?.on) end = loop.to;   // the loop wrapped while the key was down
  r.note.length = Math.max (0.05, end - r.start);
}

// ---------------------------------------------------------------- recording

function toggleRecord() {
  if (recording) { finishRecording(); return; }
  // Audio: an audio track selected, or no MIDI keyboard to record
  if (isRecordingAudio()) { void finishAudioRecording (app); return; }
  const keyboard = !!access && [...access.inputs.values()].some (i => i.state === 'connected');
  if (app.selectedTrack()?.kind === 'audio' || !keyboard) { void startAudioRecording (app, recordTarget (app)); return; }
  const t = playableTrack();
  if (!access || ![...access.inputs.values()].some (i => i.state === 'connected')) {
    $ ('midiDialog').hidden = false; fillDialog();
    app.status ('Conecte um teclado MIDI para gravar');
    return;
  }
  if (!t || t.kind !== 'instrument') { app.status ('Selecione uma faixa de instrumento para gravar'); return; }
  recording = { notes: [], track: t };
  $ ('record').classList.add ('on');
  app.status (`Gravando em ${t.name}`);
  if (!app.player.playing) void app.player.play();
}

function finishRecording() {
  const rec = recording;
  recording = null;
  $ ('record').classList.remove ('on');
  if (!rec) return;
  for (const h of held.values()) if (h.rec) { endRecNote (h.rec); h.rec = null; }
  if (!rec.notes.length) { app.status ('Nada gravado'); return; }
  const from = Math.floor (Math.min (...rec.notes.map (r => r.note.start)) / 4) * 4;
  const to = Math.max (from + 4, Math.ceil (Math.max (...rec.notes.map (r => r.note.start + r.note.length)) / 4) * 4);
  const clip = newMidiClip (from, to - from);
  clip.name = 'Gravação';
  let mpe = false;
  for (const r of rec.notes) {
    const n: Note = { pitch: r.note.pitch, start: Math.round ((r.note.start - from) * 1000) / 1000, length: Math.round (r.note.length * 1000) / 1000, velocity: r.note.velocity };
    const e: NoteExpr = {};
    if (r.first.bend) e.bend = Math.round (r.first.bend * 1000) / 1000;
    if (r.first.pres) e.pres = Math.round (r.first.pres * 1000) / 1000;
    if (Math.abs (r.first.timb - 0.5) > 1e-3) e.timb = Math.round (r.first.timb * 1000) / 1000;
    if (r.expr.bend.length) e.pitch = thin (r.expr.bend);
    if (r.expr.pres.length) e.pressure = thin (r.expr.pres);
    if (r.expr.timb.length) e.timbre = thin (r.expr.timb);
    if (Object.keys (e).length) { n.expr = e; mpe = true; }
    clip.notes.push (n);
  }
  if (mpe) clip.mpe = true;
  app.remember();
  rec.track.clips.push (clip);
  app.select (rec.track, clip);
  app.status (`${rec.notes.length} nota${rec.notes.length > 1 ? 's' : ''} gravada${rec.notes.length > 1 ? 's' : ''}`);
}

/** At most one point per 1/64 beat (the last value wins), as the app stores them. */
function thin (points: ExprPoint[]): ExprPoint[] {
  const out: ExprPoint[] = [];
  for (const p of points) {
    const b = Math.round (p.b * 64) / 64;
    if (out.length && Math.abs (out[out.length - 1].b - b) < 1e-9) out[out.length - 1].v = p.v;
    else out.push ({ b, v: p.v });
  }
  return out;
}

/** Lights off and controllers back to their own mode (leaving the page). */
export function releaseMidi() {
  for (const { pad } of pads.values()) pad.stop();
}

/** After the project was replaced: the pads show it from the top left. */
export function projectReplaced() {
  for (const { pad } of pads.values()) { pad.trackOffset = 0; pad.sceneOffset = 0; pad.invalidate(); pad.refresh(); }
}
