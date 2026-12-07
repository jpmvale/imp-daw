import './style.css';
import { Clip, MidiClip, Project, StepClip, Track, createDemo, dbToGain, defaultMaster, gainToDb, newMidiClip, newStepClip, newTrack, parseImpdaw, songLength, toImpdaw } from './project';
import { Player, encodeWav, masterize, prepareSounds, renderForExport, soundsReady } from './engine';
import { presetNames } from './sound';
import { categories, instrumentInfo, instruments, kits } from './catalog';
import { grooveSteps, grooves, keyNames, progressionChords, progressions } from './patterns';
import { createFromTemplate, templates } from './templates';
import { targets } from './loudness';
import type { Peer, Session } from './collab';

const $ = <T extends HTMLElement = HTMLElement> (id: string) => document.getElementById (id) as T;
const storageKey = 'imp-lite-project';
const welcomeHiddenKey = 'imp-lite-welcome-hidden';

// ---------------------------------------------------------------- state

const saved = load();
let project: Project = saved ?? createDemo();
const player = new Player (project);
let selectedTrack: Track | null = project.tracks[0] ?? null;
let selectedClip: Clip | null = null;
const undoStack: string[] = [], redoStack: string[] = [];
let session: Session | null = null;   // live collaboration room, when in one

function load(): Project | null {
  try {
    const s = localStorage.getItem (storageKey);
    return s ? (JSON.parse (s) as Project) : null;
  } catch { return null; }
}

let saveTimer = 0;
function changed (redrawEditor = true) {
  if (session) { session.commit(); sharePresence(); }
  else {
    window.clearTimeout (saveTimer);
    saveTimer = window.setTimeout (() => localStorage.setItem (storageKey, JSON.stringify (project)), 300);
  }
  player.updateMix();
  renderHeaders();
  drawLanes();
  if (redrawEditor) renderEditor();
}

/** Call before a change, so it can be undone. */
function remember() {
  if (session) { session.checkpoint(); return; }
  undoStack.push (JSON.stringify (project));
  if (undoStack.length > 100) undoStack.shift();
  redoStack.length = 0;
}

function restore (json: string) {
  const selT = selectedTrack?.id, selC = selectedClip?.id;
  setProject (JSON.parse (json) as Project, false);
  selectedTrack = project.tracks.find (t => t.id === selT) ?? project.tracks[0] ?? null;
  selectedClip = project.tracks.flatMap (t => t.clips).find (c => c.id === selC) ?? null;
  changed();
}

function undo() {
  if (session) { session.undo(); return; }
  const s = undoStack.pop(); if (s) { redoStack.push (JSON.stringify (project)); restore (s); }
}
function redo() {
  if (session) { session.redo(); return; }
  const s = redoStack.pop(); if (s) { undoStack.push (JSON.stringify (project)); restore (s); }
}

function setProject (p: Project, resetHistory = true) {
  player.stop();
  // In a room the project object stays the same (it is bound to the shared document): only its contents change
  const shared = session?.project;
  if (shared && p !== shared) {
    for (const k of Object.keys (shared)) delete (shared as unknown as Record<string, unknown>)[k];
    Object.assign (shared, JSON.parse (JSON.stringify (p)));
    p = shared;
  }
  project = p;
  player.project = p;
  void loadSounds();
  selectedTrack = p.tracks[0] ?? null;
  selectedClip = null;
  if (resetHistory) { undoStack.length = 0; redoStack.length = 0; }
  ($ ('bpm') as HTMLInputElement).value = String (p.bpm);
  $ ('name').textContent = p.name;
  changed();
}

const trackOf = (clip: Clip) => project.tracks.find (t => t.clips.includes (clip)) ?? null;

// ---------------------------------------------------------------- top bar

function download (blob: Blob, name: string) {
  const a = document.createElement ('a');
  a.href = URL.createObjectURL (blob);
  a.download = name;
  a.click();
  window.setTimeout (() => URL.revokeObjectURL (a.href), 5000);
}

$ ('new').onclick = () => showWelcome();
$ ('open').onclick = () => $ ('file').click();
$<HTMLInputElement> ('file').onchange = async (e) => {
  const f = (e.target as HTMLInputElement).files?.[0];
  if (!f) return;
  try {
    const p = parseImpdaw (await f.text(), f.name.replace (/\.impdaw$/i, ''));
    if (!confirmReplaceRoom()) return;
    remember();
    setProject (p, false);
    if (p.tracks.some (t => t.clips.some (c => c.type === 'audio')))
      alert ('Os clipes de áudio aparecem, mas só tocam no app completo.');
  } catch (err) {
    alert ((err as Error).message);
  }
  (e.target as HTMLInputElement).value = '';
};
$ ('save').onclick = () => download (new Blob ([toImpdaw (project)], { type: 'application/xml' }), `${project.name || 'projeto'}.impdaw`);
$ ('export').onclick = () => showExport();
$ ('play').onclick = () => (player.playing ? player.stop (false) : void player.play());
$ ('stop').onclick = () => player.stop (true);
$ ('toStart').onclick = () => player.seek (0);
$ ('loop').onclick = () => {
  project.loop = project.loop ? { ...project.loop, on: !project.loop.on } : { from: 0, to: 16, on: true };
  if (player.playing) void player.play (player.position());
  changed (false);
};
$<HTMLInputElement> ('bpm').onchange = (e) => {
  const v = Math.max (40, Math.min (240, Number ((e.target as HTMLInputElement).value) || 120));
  remember();
  const wasPlaying = player.playing, at = player.position();
  project.bpm = v;
  if (wasPlaying) void player.play (at);
  changed (false);
};
$ ('addInstrument').onclick = () => {
  remember();
  const t = newTrack (project, 'instrument');
  const clip = newMidiClip (0, 16);
  t.clips.push (clip);
  selectedTrack = t; selectedClip = clip;
  changed();
};
$ ('addDrums').onclick = () => {
  remember();
  const t = newTrack (project, 'drums');
  const clip = newStepClip (0, 4);
  t.clips.push (clip);
  selectedTrack = t; selectedClip = clip;
  changed();
  void loadSounds();
};

// ---------------------------------------------------------------- sounds

let loading = 0;
async function loadSounds() {
  if (soundsReady (project)) return;
  ++loading;
  $ ('status').textContent = 'Preparando os instrumentos...';
  try { await prepareSounds (project); }
  catch (err) { console.error (err); }
  finally { if (--loading === 0) $ ('status').textContent = ''; }
}

// ---------------------------------------------------------------- track headers

const soundLabel = (t: Track) => (t.instrument ? instrumentInfo (t.instrument)?.name ?? t.instrument : t.preset);

/** One list with the synth presets and the Imp instruments by category. */
function soundSelect (t: Track): HTMLSelectElement {
  const sel = document.createElement ('select');
  sel.className = 'sound';
  sel.title = 'Som da faixa';
  const synth = document.createElement ('optgroup');
  synth.label = 'Sintetizador';
  for (const n of presetNames) synth.appendChild (new Option (n, `preset:${n}`, false, !t.instrument && n === t.preset));
  for (const c of categories) {
    const g = document.createElement ('optgroup');
    g.label = c;
    for (const i of instruments.filter (x => x.category === c)) g.appendChild (new Option (i.name, `inst:${i.id}`, false, t.instrument === i.id));
    sel.appendChild (g);
  }
  sel.appendChild (synth);
  sel.onclick = (e) => e.stopPropagation();
  sel.onchange = () => {
    remember();
    const [kind, value] = [sel.value.slice (0, sel.value.indexOf (':')), sel.value.slice (sel.value.indexOf (':') + 1)];
    if (kind === 'inst') t.instrument = value;
    else { delete t.instrument; t.preset = value; }
    changed (false);
    void loadSounds().then (() => player.preview (t, 60));
  };
  return sel;
}

function kitSelect (t: Track): HTMLSelectElement {
  const sel = document.createElement ('select');
  sel.className = 'sound';
  sel.title = 'Kit de bateria';
  for (const k of kits) sel.add (new Option (`Kit ${k.name}`, k.id, false, k.id === (t.kit ?? 'eletronico')));
  sel.onclick = (e) => e.stopPropagation();
  sel.onchange = () => { remember(); t.kit = sel.value; changed (false); void loadSounds().then (() => player.preview (t, 36)); };
  return sel;
}

const persist = () => (session ? session.commit() : localStorage.setItem (storageKey, JSON.stringify (project)));

function renderHeaders() {
  lastHeaderSignature = headerSignature();
  const box = $ ('trackHeaders');
  box.innerHTML = '';
  for (const t of project.tracks) {
    const el = document.createElement ('div');
    el.className = 'track' + (t === selectedTrack ? ' selected' : '');
    el.style.setProperty ('--c', t.colour);
    const kind = t.kind === 'drums' ? '' : t.kind === 'audio' ? (t.vocal ? 'Voz: grave no app' : 'Áudio (só no app)') : '';
    el.innerHTML = `<div class="row"><span class="tname"></span><button class="mute" title="Mudo">M</button><button class="del" title="Apagar faixa">x</button></div>
      <div class="row"><span class="kind">${kind}</span></div>
      <div class="row"><input class="vol" type="range" min="-40" max="6" step="0.5"><span class="mini">rev</span><input class="rev" type="range" min="-40" max="0" step="1"></div>`;
    el.querySelector ('.tname')!.textContent = t.name;
    const mute = el.querySelector<HTMLButtonElement> ('.mute')!;
    mute.classList.toggle ('on', t.muted);
    mute.onclick = (e) => { e.stopPropagation(); remember(); t.muted = !t.muted; changed (false); };
    el.querySelector<HTMLButtonElement> ('.del')!.onclick = (e) => {
      e.stopPropagation();
      if (!confirm (`Apagar a faixa ${t.name}?`)) return;
      remember();
      project.tracks = project.tracks.filter (x => x !== t);
      if (selectedTrack === t) selectedTrack = project.tracks[0] ?? null;
      if (selectedClip && !trackOf (selectedClip)) selectedClip = null;
      changed();
    };
    const vol = el.querySelector<HTMLInputElement> ('.vol')!;
    const volDb = () => (t.volume > 0 ? gainToDb (t.volume) : -40);
    vol.value = String (Math.max (-40, volDb()));
    vol.title = `Volume: ${volDb().toFixed (1).replace ('.', ',')} dB`;
    vol.onpointerdown = () => remember();
    vol.oninput = () => {
      const db = Number (vol.value);
      t.volume = db <= -40 ? 0 : dbToGain (db);
      vol.title = `Volume: ${db.toFixed (1).replace ('.', ',')} dB`;
      player.updateMix(); persist();
    };
    vol.onclick = (e) => e.stopPropagation();
    const rev = el.querySelector<HTMLInputElement> ('.rev')!;
    const revTitle = () => (t.reverb === undefined ? 'Reverb: desligado' : `Reverb: ${t.reverb.toFixed (0)} dB`);
    rev.value = String (t.reverb ?? -40);
    rev.title = revTitle();
    rev.onpointerdown = () => remember();
    rev.oninput = () => {
      const db = Number (rev.value);
      if (db <= -40) delete t.reverb; else t.reverb = db;
      rev.title = revTitle();
      player.updateMix(); persist();
    };
    rev.onclick = (e) => e.stopPropagation();
    if (t.kind === 'instrument') el.querySelectorAll ('.row')[1].appendChild (soundSelect (t));
    if (t.kind === 'drums') el.querySelectorAll ('.row')[1].appendChild (kitSelect (t));
    if (t.kind === 'audio') { vol.disabled = true; rev.disabled = true; }
    el.ondblclick = (e) => {
      if ((e.target as HTMLElement).classList.contains ('tname')) {
        const n = prompt ('Nome da faixa', t.name);
        if (n) { remember(); t.name = n; changed (false); }
      }
    };
    el.onclick = () => { selectedTrack = t; changed(); };
    box.appendChild (el);
  }
}

// ---------------------------------------------------------------- arrangement

const lanes = $<HTMLCanvasElement> ('lanes');
const lanesScroll = $ ('lanesScroll');
const rulerH = 28, trackH = 64;
let pxPerBeat = 22;

const beatToX = (b: number) => b * pxPerBeat;
const xToBeat = (x: number) => x / pxPerBeat;

function drawLanes() {
  const beats = songLength (project) + 32;
  const w = Math.max (lanesScroll.clientWidth, beatToX (beats));
  const h = Math.max (lanesScroll.clientHeight - 2, rulerH + project.tracks.length * trackH + 40);
  const dpr = window.devicePixelRatio || 1;
  if (lanes.width !== w * dpr || lanes.height !== h * dpr) {
    lanes.width = w * dpr; lanes.height = h * dpr;
    lanes.style.width = `${w}px`; lanes.style.height = `${h}px`;
  }
  const g = lanes.getContext ('2d')!;
  g.setTransform (dpr, 0, 0, dpr, 0, 0);
  g.fillStyle = '#17191d'; g.fillRect (0, 0, w, h);

  // Grid and ruler
  g.fillStyle = '#202329'; g.fillRect (0, 0, w, rulerH);
  for (let b = 0; b <= beats; ++b) {
    const x = Math.round (beatToX (b)) + 0.5;
    const bar = b % 4 === 0;
    g.strokeStyle = bar ? '#3a3f48' : '#25282e';
    g.beginPath (); g.moveTo (x, rulerH); g.lineTo (x, h); g.stroke();
    if (bar) {
      g.fillStyle = '#8b9099'; g.font = '11px system-ui';
      g.fillText (String (b / 4 + 1), x + 3, 18);
      g.strokeStyle = '#555'; g.beginPath (); g.moveTo (x, 14); g.lineTo (x, rulerH); g.stroke();
    }
  }
  const loopRange = project.loop;
  if (loopRange) {
    g.fillStyle = loopRange.on ? 'rgba(255,138,61,0.45)' : 'rgba(255,255,255,0.12)';
    g.fillRect (beatToX (loopRange.from), 22, beatToX (loopRange.to - loopRange.from), 6);
  }

  // Tracks and clips
  project.tracks.forEach ((t, i) => {
    const y = rulerH + i * trackH;
    g.strokeStyle = '#2a2e36'; g.beginPath (); g.moveTo (0, y + trackH - 0.5); g.lineTo (w, y + trackH - 0.5); g.stroke();
    if (t === selectedTrack) { g.fillStyle = 'rgba(255,255,255,0.025)'; g.fillRect (0, y, w, trackH); }
    for (const c of t.clips) drawClip (g, t, c, y);
  });

  drawPeers (g, h);

  // Playhead
  const px = Math.round (beatToX (player.position())) + 0.5;
  g.strokeStyle = '#fff'; g.beginPath (); g.moveTo (px, 0); g.lineTo (px, h); g.stroke();
}

function drawClip (g: CanvasRenderingContext2D, t: Track, c: Clip, y: number) {
  const x = beatToX (c.start), w = Math.max (4, beatToX (c.length));
  const top = y + 3, h = trackH - 6;
  const audio = c.type === 'audio';
  g.fillStyle = audio ? '#3a3f48' : t.colour + '55';
  g.fillRect (x, top, w, h);
  g.fillStyle = audio ? '#555b66' : t.colour;
  g.fillRect (x, top, w, 15);
  g.strokeStyle = c === selectedClip ? '#fff' : (audio ? '#555b66' : t.colour);
  g.lineWidth = c === selectedClip ? 2 : 1;
  g.strokeRect (x + 0.5, top + 0.5, w - 1, h - 1);
  g.lineWidth = 1;
  g.save();
  g.beginPath (); g.rect (x, top, w, h); g.clip();
  g.fillStyle = '#111'; g.font = '600 11px system-ui';
  g.fillText (audio ? `${c.name} (áudio)` : c.name, x + 4, top + 11);
  const bodyTop = top + 17, bodyH = h - 19;
  g.fillStyle = audio ? '#8b9099' : '#fff';
  if (c.type === 'midi' && c.notes.length) {
    const lo = Math.min (...c.notes.map (n => n.pitch)), hi = Math.max (...c.notes.map (n => n.pitch));
    const range = Math.max (12, hi - lo + 1);
    for (const n of c.notes) {
      if (n.start >= c.length) continue;
      const ny = bodyTop + bodyH - ((n.pitch - lo + 1) / range) * bodyH;
      g.fillRect (x + beatToX (n.start), ny, Math.max (2, beatToX (Math.min (n.length, c.length - n.start))), 2);
    }
  } else if (c.type === 'step') {
    const loop = c.numSteps * c.stepLength;
    const rowH = bodyH / c.rows.length;
    for (let k = 0; k * loop < c.length; ++k)
      c.rows.forEach ((r, ri) => r.steps.forEach ((on, s) => {
        const b = k * loop + s * c.stepLength;
        if (on && b < c.length) g.fillRect (x + beatToX (b), bodyTop + ri * rowH, Math.max (2, beatToX (c.stepLength) - 1), Math.max (1.5, rowH - 1));
      }));
  }
  g.restore();
}

type Drag = { kind: 'move' | 'resize'; clip: Clip; dx: number; startBeat: number; startLen: number; moved: boolean }
         | { kind: 'loop'; from: number } | null;
let drag: Drag = null;

function hitClip (x: number, y: number): { track: Track; clip: Clip; edge: boolean } | null {
  const i = Math.floor ((y - rulerH) / trackH);
  const t = project.tracks[i];
  if (!t || y < rulerH) return null;
  for (const c of [...t.clips].reverse()) {
    const x0 = beatToX (c.start), x1 = beatToX (c.start + c.length);
    if (x >= x0 && x <= x1) return { track: t, clip: c, edge: x > x1 - 7 };
  }
  return null;
}

const localPos = (e: MouseEvent) => {
  const r = lanes.getBoundingClientRect();
  return { x: e.clientX - r.left, y: e.clientY - r.top };
};

lanes.onmousedown = (e) => {
  const { x, y } = localPos (e);
  if (y < rulerH) { drag = { kind: 'loop', from: Math.round (xToBeat (x)) }; return; }
  const hit = hitClip (x, y);
  const t = project.tracks[Math.floor ((y - rulerH) / trackH)] ?? null;
  if (t) selectedTrack = t;
  selectedClip = hit?.clip ?? null;
  if (hit) {
    remember();
    drag = { kind: hit.edge ? 'resize' : 'move', clip: hit.clip, dx: xToBeat (x) - hit.clip.start,
             startBeat: hit.clip.start, startLen: hit.clip.length, moved: false };
  }
  changed();
};

window.addEventListener ('mousemove', (e) => {
  if (!drag) {
    const { x, y } = localPos (e);
    const hit = e.target === lanes ? hitClip (x, y) : null;
    lanes.style.cursor = hit?.edge ? 'ew-resize' : hit ? 'grab' : 'default';
    return;
  }
  const { x, y } = localPos (e);
  const snap = e.altKey ? 0.25 : 1;
  if (drag.kind === 'loop') {
    const b = Math.round (xToBeat (x));
    if (b !== drag.from) project.loop = { from: Math.max (0, Math.min (drag.from, b)), to: Math.max (drag.from, b), on: project.loop?.on ?? false };
    drawLanes();
    return;
  }
  drag.moved = true;
  if (drag.kind === 'move') {
    drag.clip.start = Math.max (0, Math.round ((xToBeat (x) - drag.dx) / snap) * snap);
    // Move to another track of a kind that can play it
    const target = project.tracks[Math.floor ((y - rulerH) / trackH)];
    const from = trackOf (drag.clip);
    const fits = target && (drag.clip.type === 'midi' ? target.kind === 'instrument' : drag.clip.type === 'step' ? target.kind === 'drums' : target.kind === 'audio');
    const moving = drag.clip;
    if (fits && from && target !== from) {
      from.clips = from.clips.filter (c => c !== moving);
      target.clips.push (moving);
      selectedTrack = target;
    }
  } else {
    drag.clip.length = Math.max (snap, Math.round ((xToBeat (x) - drag.clip.start) / snap) * snap);
  }
  changed (false);
});

window.addEventListener ('mouseup', (e) => {
  if (drag?.kind === 'loop') {
    const { x } = localPos (e);
    if (Math.round (xToBeat (x)) === drag.from) player.seek (Math.max (0, xToBeat (x)));
  } else if (drag && !drag.moved) {
    undoStack.pop();   // a click is not a change
  }
  if (drag) { const wasLoop = drag.kind === 'loop'; drag = null; changed (!wasLoop); }
});

lanes.ondblclick = (e) => {
  const { x, y } = localPos (e);
  if (y < rulerH || hitClip (x, y)) {
    const hit = hitClip (x, y);
    if (hit && hit.clip.type !== 'audio') $ ('editorBody').scrollIntoView();
    return;
  }
  const t = project.tracks[Math.floor ((y - rulerH) / trackH)];
  if (!t || t.kind === 'audio') return;
  remember();
  const bar = Math.floor (xToBeat (x) / 4) * 4;
  const clip = t.kind === 'drums' ? newStepClip (bar, 1) : newMidiClip (bar, 4);
  t.clips.push (clip);
  selectedTrack = t; selectedClip = clip;
  changed();
};

lanes.addEventListener ('wheel', (e) => {
  if (!(e.ctrlKey || e.metaKey)) return;
  e.preventDefault();
  pxPerBeat = Math.max (6, Math.min (80, pxPerBeat * (e.deltaY < 0 ? 1.15 : 1 / 1.15)));
  drawLanes();
}, { passive: false });

lanesScroll.addEventListener ('scroll', () => { $ ('trackHeaders').style.transform = `translateY(${-lanesScroll.scrollTop}px)`; });

// ---------------------------------------------------------------- editors

function renderEditor() {
  lastEditorSignature = editorSignature();
  const title = $ ('editorTitle'), body = $ ('editorBody');
  const c = selectedClip;
  if (!c || c.type === 'audio') {
    title.innerHTML = '';
    body.innerHTML = `<div class="empty">${c ? 'Clipes de áudio só tocam e editam no app completo.' : 'Selecione um clipe (ou dê dois cliques numa faixa para criar um).'}</div>`;
    pianoCanvas = null; stepCells = [];
    return;
  }
  const t = trackOf (c)!;
  title.innerHTML = '';
  const name = document.createElement ('span');
  name.textContent = `${t.name} · ${c.name}`;
  title.appendChild (name);
  if (c.type === 'step') renderSteps (c, t, title, body);
  else renderPiano (c, t, title, body);
}

let stepCells: { el: HTMLElement; step: number }[] = [];
let paint: boolean | null = null;
window.addEventListener ('mouseup', () => (paint = null));

function renderSteps (c: StepClip, t: Track, title: HTMLElement, body: HTMLElement) {
  pianoCanvas = null;
  const steps = document.createElement ('select');
  for (const n of [8, 16, 32]) steps.add (new Option (`${n} passos`, String (n), false, n === c.numSteps));
  steps.onchange = () => {
    remember();
    const n = Number (steps.value);
    c.rows.forEach (r => {
      r.steps = Array.from ({ length: n }, (_, i) => r.steps[i % c.numSteps] ?? false);
      if (r.vel) r.vel = Array.from ({ length: n }, (_, i) => r.vel![i % c.numSteps] ?? 127);
    });
    c.numSteps = n;
    changed();
  };
  const clear = document.createElement ('button');
  clear.textContent = 'Limpar';
  clear.onclick = () => { remember(); c.rows.forEach (r => { r.steps.fill (false); delete r.vel; }); changed(); };
  const groove = document.createElement ('select');
  groove.title = 'Trocar o padrão por um groove pronto';
  groove.add (new Option ('Groove pronto...', ''));
  grooves.forEach ((g, i) => groove.add (new Option (`${g.name} (${g.bpm} BPM)`, String (i))));
  groove.onchange = () => {
    if (groove.value === '') return;
    remember();
    const steps = grooveSteps (Number (groove.value));
    c.numSteps = 16;
    c.stepLength = 0.25;
    c.rows.forEach ((r, i) => {
      const v = steps[i] ?? new Array (16).fill (0);
      r.steps = v.map (x => x > 0);
      r.vel = v.map (x => (x > 0 ? x : 127));
    });
    changed();
  };
  const hint = document.createElement ('span');
  hint.className = 'dim'; hint.textContent = 'Clique ou arraste para pintar, botão direito deixa a batida fraca ou forte, clique no nome para ouvir.';
  title.append (steps, groove, clear, hint);

  body.innerHTML = '';
  const grid = document.createElement ('div');
  grid.className = 'steps';
  grid.style.gridTemplateColumns = `110px repeat(${c.numSteps}, minmax(14px, 1fr))`;
  stepCells = [];
  c.rows.forEach (row => {
    const label = document.createElement ('div');
    label.className = 'label'; label.textContent = row.name;
    label.onclick = () => void player.preview (t, row.note, 96);
    grid.appendChild (label);
    row.steps.forEach ((on, s) => {
      const b = document.createElement ('button');
      const soft = () => (row.vel?.[s] ?? 127) < 90;
      b.className = 'step' + (s % 4 === 0 ? ' beat' : '') + (on ? ' on' : '') + (soft() ? ' soft' : '');
      const set = (value: boolean) => {
        if (row.steps[s] === value) return;
        row.steps[s] = value;
        if (value && row.vel) row.vel[s] = 127;
        b.classList.toggle ('on', value);
        b.classList.toggle ('soft', soft());
        if (value) void player.preview (t, row.note, Math.round ((row.vel?.[s] ?? 127) * 96 / 127));
        changed (false);
      };
      b.oncontextmenu = (e) => {
        e.preventDefault();
        remember();
        row.vel ??= new Array (c.numSteps).fill (127);
        row.vel[s] = soft() ? 127 : 65;
        row.steps[s] = true;
        b.classList.add ('on');
        b.classList.toggle ('soft', soft());
        void player.preview (t, row.note, Math.round (row.vel[s] * 96 / 127));
        changed (false);
      };
      b.onmousedown = (e) => { if (e.button !== 0) return; e.preventDefault(); remember(); paint = !row.steps[s]; set (paint); };
      b.onmouseenter = () => { if (paint !== null) set (paint); };
      grid.appendChild (b);
      stepCells.push ({ el: b, step: s });
    });
  });
  body.appendChild (grid);
}

let pianoCanvas: HTMLCanvasElement | null = null;
const lowNote = 24, highNote = 96, rowH = 12, keysW = 44;

function renderPiano (c: MidiClip, t: Track, title: HTMLElement, body: HTMLElement) {
  stepCells = [];
  const grid = document.createElement ('select');
  for (const [label, v] of [['Grade 1/4', 1], ['Grade 1/8', 0.5], ['Grade 1/16', 0.25], ['Grade 1/32', 0.125]] as const)
    grid.add (new Option (label, String (v), false, v === pianoGrid));
  grid.onchange = () => { pianoGrid = Number (grid.value); };
  const quant = document.createElement ('button');
  quant.textContent = 'Quantizar';
  quant.onclick = () => {
    remember();
    c.notes.forEach (n => { n.start = Math.round (n.start / pianoGrid) * pianoGrid; });
    changed();
  };
  const chords = document.createElement ('select');
  chords.title = 'Escrever uma progressão de acordes (4 compassos) no clipe';
  chords.add (new Option ('Acordes...', ''));
  progressions.forEach ((p, i) => chords.add (new Option (p.name, String (i))));
  const key = document.createElement ('select');
  key.title = 'Tom dos acordes';
  keyNames.forEach ((k, i) => key.add (new Option (`Tom ${k}`, String (i), false, i === chordKey)));
  key.onchange = () => { chordKey = Number (key.value); };
  chords.onchange = () => {
    if (chords.value === '') return;
    const index = Number (chords.value);
    const minor = progressions[index].minor;
    remember();
    c.notes = [];
    progressionChords (index, chordKey, true).forEach ((chord, bar) =>
      chord.forEach ((n, k) => c.notes.push ({ pitch: n, start: 4 * bar, length: 4, velocity: k === 0 ? 90 : 80 })));
    c.length = Math.max (c.length, 16);
    chords.value = '';
    changed();
    $ ('status').textContent = `Acordes em ${keyNames[chordKey]}${minor ? ' menor' : ' maior'}`;
    window.setTimeout (() => { if (!loading) $ ('status').textContent = ''; }, 2500);
  };
  const hint = document.createElement ('span');
  hint.className = 'dim'; hint.textContent = 'Clique cria nota, arraste move, borda direita estica, botão direito apaga.';
  title.append (grid, quant, chords, key, hint);

  body.innerHTML = '';
  const canvas = document.createElement ('canvas');
  body.appendChild (canvas);
  pianoCanvas = canvas;
  drawPiano();
  // Start scrolled to the notes (or around C4)
  const pitches = c.notes.map (n => n.pitch);
  const centre = pitches.length ? (Math.min (...pitches) + Math.max (...pitches)) / 2 : 60;
  body.scrollTop = (highNote - centre) * rowH - body.clientHeight / 2;

  let pdrag: { note: MidiClip['notes'][number]; mode: 'move' | 'resize'; dBeat: number; dPitch: number } | null = null;
  const pos = (e: MouseEvent) => {
    const r = canvas.getBoundingClientRect();
    const x = e.clientX - r.left - keysW, y = e.clientY - r.top;
    return { beat: x / pianoPx, pitch: highNote - Math.floor (y / rowH), x };
  };
  const noteAt = (beat: number, pitch: number) =>
    [...c.notes].reverse().find (n => n.pitch === pitch && beat >= n.start && beat <= n.start + n.length);
  canvas.oncontextmenu = (e) => {
    e.preventDefault();
    const { beat, pitch } = pos (e);
    const n = noteAt (beat, pitch);
    if (n) { remember(); c.notes = c.notes.filter (x => x !== n); changed(); }
  };
  canvas.onmousedown = (e) => {
    if (e.button !== 0) return;
    const { beat, pitch, x } = pos (e);
    if (x < 0) { void player.preview (t, pitch); return; }
    remember();
    let n = noteAt (beat, pitch);
    if (!n) {
      n = { pitch, start: Math.floor (beat / pianoGrid) * pianoGrid, length: lastLength, velocity: 100 };
      c.notes.push (n);
      if (n.start + n.length > c.length) c.length = Math.ceil ((n.start + n.length) / 4) * 4;
    }
    void player.preview (t, pitch);
    const edge = (n.start + n.length) * pianoPx - x < 6;
    pdrag = { note: n, mode: edge ? 'resize' : 'move', dBeat: beat - n.start, dPitch: 0 };
    changed (false);
    drawPiano();
  };
  canvas.onmousemove = (e) => {
    const { beat, pitch, x } = pos (e);
    if (!pdrag) {
      const n = noteAt (beat, pitch);
      canvas.style.cursor = n && (n.start + n.length) * pianoPx - x < 6 ? 'ew-resize' : n ? 'grab' : 'default';
      return;
    }
    const n = pdrag.note;
    if (pdrag.mode === 'move') {
      const start = Math.max (0, Math.round ((beat - pdrag.dBeat) / pianoGrid) * pianoGrid);
      const p = Math.max (lowNote, Math.min (highNote, pitch));
      if (p !== n.pitch) void player.preview (t, p);
      n.start = start; n.pitch = p;
    } else {
      n.length = Math.max (pianoGrid, Math.round ((beat - n.start) / pianoGrid) * pianoGrid);
      lastLength = n.length;
    }
    if (n.start + n.length > c.length) c.length = Math.ceil ((n.start + n.length) / 4) * 4;
    changed (false);
    drawPiano();
  };
  canvas.onmouseup = () => { pdrag = null; };
  canvas.onmouseleave = () => { pdrag = null; };
}

let pianoGrid = 0.25, lastLength = 0.5, pianoPx = 48, chordKey = 0;

function drawPiano() {
  const c = selectedClip;
  if (!pianoCanvas || !c || c.type !== 'midi') return;
  const beats = Math.max (c.length, 4) + 4;
  const w = Math.max (($ ('editorBody').clientWidth || 600) - 2, keysW + beats * pianoPx);
  const h = (highNote - lowNote + 1) * rowH;
  const dpr = window.devicePixelRatio || 1;
  if (pianoCanvas.width !== w * dpr || pianoCanvas.height !== h * dpr) {
    pianoCanvas.width = w * dpr; pianoCanvas.height = h * dpr;
    pianoCanvas.style.width = `${w}px`; pianoCanvas.style.height = `${h}px`;
  }
  const g = pianoCanvas.getContext ('2d')!;
  g.setTransform (dpr, 0, 0, dpr, 0, 0);
  g.fillStyle = '#17191d'; g.fillRect (0, 0, w, h);
  for (let p = lowNote; p <= highNote; ++p) {
    const y = (highNote - p) * rowH;
    const black = [1, 3, 6, 8, 10].includes (p % 12);
    g.fillStyle = black ? '#1b1d22' : '#202329';
    g.fillRect (keysW, y, w, rowH);
    g.fillStyle = black ? '#222' : '#ddd';
    g.fillRect (0, y, keysW - 2, rowH - 1);
    if (p % 12 === 0) { g.fillStyle = '#555'; g.font = '9px system-ui'; g.fillText (`C${p / 12 - 1}`, 4, y + 10); }
  }
  for (let b = 0; b <= beats / pianoGrid; ++b) {
    const beat = b * pianoGrid;
    const x = keysW + Math.round (beat * pianoPx) + 0.5;
    g.strokeStyle = beat % 4 === 0 ? '#4a505a' : beat % 1 === 0 ? '#30343c' : '#24272d';
    g.beginPath (); g.moveTo (x, 0); g.lineTo (x, h); g.stroke();
  }
  // End of the clip
  g.fillStyle = 'rgba(0,0,0,0.35)';
  g.fillRect (keysW + c.length * pianoPx, 0, w, h);
  const t = trackOf (c)!;
  for (const n of c.notes) {
    const x = keysW + n.start * pianoPx, y = (highNote - n.pitch) * rowH;
    g.fillStyle = t.colour;
    g.globalAlpha = 0.5 + 0.5 * n.velocity / 127;
    g.fillRect (x + 1, y + 1, Math.max (3, n.length * pianoPx - 2), rowH - 2);
    g.globalAlpha = 1;
  }
  // Playhead
  const at = player.position() - c.start;
  if (at >= 0 && at <= c.length) {
    g.strokeStyle = '#fff';
    const x = keysW + at * pianoPx + 0.5;
    g.beginPath (); g.moveTo (x, 0); g.lineTo (x, h); g.stroke();
  }
}

// ---------------------------------------------------------------- master tab

let masterTab = false;
function showTab (master: boolean) {
  masterTab = master;
  $ ('tabEditor').classList.toggle ('on', !master);
  $ ('tabMaster').classList.toggle ('on', master);
  $ ('editorBody').hidden = master;
  $ ('editorTitle').style.visibility = master ? 'hidden' : 'visible';
  $ ('masterBody').hidden = !master;
  if (master) { updateMasterInfo(); drawSpectrum(); }
}
$ ('tabEditor').onclick = () => showTab (false);
$ ('tabMaster').onclick = () => showTab (true);

const targetBox = $<HTMLSelectElement> ('target');
targets.forEach ((t, i) => targetBox.add (new Option (t.name, String (i))));
targetBox.onchange = () => { project.loudnessTarget = Number (targetBox.value); persist(); };

const lufsText = (v: number) => (v <= -70 ? '-' : v.toFixed (1).replace ('.', ','));
const signed = (v: number) => `${v >= 0 ? '+' : ''}${v.toFixed (1).replace ('.', ',')}`;
let lastReport = '';

function updateMasterInfo() {
  targetBox.value = String (project.loudnessTarget ?? 0);
  const m = project.master;
  $ ('unmaster').toggleAttribute ('disabled', !m?.mastered);
  $ ('masterInfo').textContent = m?.mastered
    ? (lastReport || `Masterizado: graves ${signed (m.lowShelfDb)} dB, agudos ${signed (m.highShelfDb)} dB, limiter ${signed (m.limiterGainDb)} dB.`)
    : 'Toque a música para medir o loudness. Masterizar ouve a música inteira e ajusta o EQ, o compressor e o limiter do master para chegar na meta.';
}

player.onMeter = (m) => {
  if (!masterTab) return;
  $ ('lufsI').textContent = lufsText (m.integrated);
  $ ('lufsS').textContent = lufsText (m.shortTerm);
  $ ('lufsM').textContent = lufsText (m.momentary);
  $ ('peak').textContent = m.peakDb <= -70 ? '-' : m.peakDb.toFixed (1).replace ('.', ',');
};

$ ('masterize').onclick = async () => {
  const b = $<HTMLButtonElement> ('masterize');
  const target = targets[project.loudnessTarget ?? 0];
  b.disabled = true; b.textContent = 'Ouvindo a música...';
  try {
    const { settings, report } = await masterize (project, target);
    remember();
    project.master = settings;
    lastReport = `Mixagem em ${lufsText (report.mixLufs)} LUFS, agora ${lufsText (report.finalLufs)} LUFS com pico em ${report.finalPeakDb.toFixed (1).replace ('.', ',')} dB. `
               + `Graves ${signed (report.lowShelfDb)} dB, agudos ${signed (report.highShelfDb)} dB, limiter ${signed (report.limiterGainDb)} dB.`;
    changed (false);
    player.resetMeter();
  } catch (err) {
    alert ((err as Error).message);
  } finally {
    b.disabled = false; b.textContent = 'Masterizar';
    updateMasterInfo();
  }
};
$ ('unmaster').onclick = () => {
  remember();
  project.master = { ...defaultMaster(), ceilingDb: project.master?.ceilingDb ?? -0.3 };
  lastReport = '';
  changed (false);
  player.resetMeter();
  updateMasterInfo();
};

const spectrum = $<HTMLCanvasElement> ('spectrum');
let spectrumData: Float32Array<ArrayBuffer> | null = null;
let smoothBands: number[] = [];

/** 1/6-octave bands from 30 Hz to 18 kHz, from the analyser after the master. */
function drawSpectrum() {
  const w = spectrum.clientWidth, h = spectrum.clientHeight;
  if (!w || !h) return;
  const dpr = window.devicePixelRatio || 1;
  if (spectrum.width !== w * dpr || spectrum.height !== h * dpr) { spectrum.width = w * dpr; spectrum.height = h * dpr; }
  const g = spectrum.getContext ('2d')!;
  g.setTransform (dpr, 0, 0, dpr, 0, 0);
  g.fillStyle = '#17191d'; g.fillRect (0, 0, w, h);
  const lo = 30, hi = 18000, floor = -90, top = -10;
  const xOf = (f: number) => Math.log (f / lo) / Math.log (hi / lo) * w;
  const yOf = (db: number) => (1 - (db - floor) / (top - floor)) * h;
  const freqs = [50, 100, 200, 500, 1000, 2000, 5000, 10000], levels = [-80, -60, -40, -20];
  g.strokeStyle = '#25282e';
  for (const f of freqs) { const x = Math.round (xOf (f)) + 0.5; g.beginPath (); g.moveTo (x, 0); g.lineTo (x, h); g.stroke(); }
  for (const db of levels) { const y = Math.round (yOf (db)) + 0.5; g.beginPath (); g.moveTo (0, y); g.lineTo (w, y); g.stroke(); }
  // Labels go over the bars so they stay readable
  const labels = () => {
    g.font = '10px system-ui'; g.fillStyle = '#c3c8d0'; g.strokeStyle = '#17191d'; g.lineWidth = 3; g.lineJoin = 'round';
    const text = (t: string, x: number, y: number) => { g.strokeText (t, x, y); g.fillText (t, x, y); };
    for (const f of freqs) text (f >= 1000 ? `${f / 1000}k` : String (f), Math.round (xOf (f)) + 3, h - 4);
    for (const db of levels) text (`${db} dB`, 4, Math.round (yOf (db)) - 2);
    g.lineWidth = 1;
  };
  const a = player.analyser, ctx = player.ctx;
  if (!a || !ctx) { labels(); return; }
  if (!spectrumData || spectrumData.length !== a.frequencyBinCount) spectrumData = new Float32Array (a.frequencyBinCount);
  a.getFloatFrequencyData (spectrumData);
  const binHz = ctx.sampleRate / a.fftSize;
  const bands: number[] = [];
  for (let f = lo; f < hi; f *= Math.pow (2, 1 / 6)) {
    const f2 = f * Math.pow (2, 1 / 6);
    let p = 0, n = 0;
    for (let b = Math.max (1, Math.floor (f / binHz)); b <= Math.ceil (f2 / binHz) && b < spectrumData.length; ++b) { p += Math.pow (10, spectrumData[b] / 10); ++n; }
    bands.push (n ? 10 * Math.log10 (p / n + 1e-12) : floor);
  }
  smoothBands = bands.map ((v, i) => Math.max (v, (smoothBands[i] ?? floor) - 1.5));
  const bw = w / bands.length;
  smoothBands.forEach ((v, i) => {
    const y = yOf (Math.max (floor, Math.min (top, v)));
    g.fillStyle = 'rgba(255,138,61,0.75)';
    g.fillRect (i * bw + 1, y, Math.max (1, bw - 2), h - y);
  });
  labels();
}

// ---------------------------------------------------------------- welcome

const tips = [
  'Dica: botão direito num passo da bateria deixa a batida fraca.',
  'Dica: o menu Acordes, no editor de notas, escreve uma progressão inteira.',
  'Dica: Masterizar, na aba Master, deixa a música no volume do Spotify.',
  'Dica: o projeto salvo (.impdaw) abre no app completo, onde dá para gravar voz.',
  'Dica: Ctrl+D duplica o clipe selecionado.',
];

function card (name: string, description: string, onPick: () => void) {
  const b = document.createElement ('button');
  b.className = 'card';
  b.innerHTML = '<b></b><span></span>';
  b.querySelector ('b')!.textContent = name;
  b.querySelector ('span')!.textContent = description;
  b.onclick = onPick;
  return b;
}

function pickTemplate (kind: (typeof templates)[number]['kind'], variant: number) {
  if (!confirmReplaceRoom()) return;
  hideWelcome();
  remember();
  setProject (createFromTemplate (kind, variant), false);
  if (kind === 'beat' || kind === 'song') void loadSounds().then (() => player.play (0));
}

function buildWelcome() {
  const groups: [string, (t: (typeof templates)[number]) => boolean][] = [
    ['beatCards', t => t.kind === 'beat'], ['songCards', t => t.kind === 'song'], ['otherCards', t => t.kind === 'example' || t.kind === 'empty'],
  ];
  for (const [id, pick] of groups) {
    const box = $ (id);
    box.innerHTML = '';
    for (const t of templates.filter (pick)) box.appendChild (card (t.name, t.description, () => pickTemplate (t.kind, t.variant)));
  }
  $<HTMLInputElement> ('welcomeHide').checked = localStorage.getItem (welcomeHiddenKey) === '1';
  $<HTMLInputElement> ('welcomeHide').onchange = (e) => localStorage.setItem (welcomeHiddenKey, (e.target as HTMLInputElement).checked ? '1' : '0');
  $ ('welcomeClose').onclick = hideWelcome;
  $ ('welcomeOpen').onclick = () => { hideWelcome(); $ ('file').click(); };
  $ ('welcome').onclick = (e) => { if (e.target === $ ('welcome')) hideWelcome(); };
}

function showWelcome() {
  $ ('tip').textContent = tips[Math.floor (Math.random() * tips.length)];
  $ ('welcome').hidden = false;
}
function hideWelcome() { $ ('welcome').hidden = true; }

// ---------------------------------------------------------------- export

const levelBox = $<HTMLSelectElement> ('exportLevel');
function showExport() {
  levelBox.innerHTML = '';
  levelBox.add (new Option ('Como está na mixagem', 'mix'));
  levelBox.add (new Option ('Normalizar o pico em -0,3 dB', 'peak'));
  targets.forEach ((t, i) => levelBox.add (new Option (`Meta de loudness: ${t.name}`, String (i))));
  levelBox.value = project.master?.mastered ? 'mix' : String (project.loudnessTarget ?? 0);
  $ ('exportNote').textContent = 'WAV 44,1 kHz, 16 bits, estéreo, com o master (EQ, compressor e limiter) do projeto.';
  $ ('exportDialog').hidden = false;
}
$ ('exportCancel').onclick = () => { $ ('exportDialog').hidden = true; };
$ ('exportGo').onclick = async () => {
  const b = $<HTMLButtonElement> ('exportGo');
  const v = levelBox.value;
  b.disabled = true; b.textContent = 'Exportando...';
  try {
    const r = await renderForExport (project, v === 'mix' || v === 'peak' ? v : targets[Number (v)]);
    const pcm = { numberOfChannels: 2, length: r.chans[0].length, sampleRate: r.sampleRate, getChannelData: (c: number) => r.chans[c] };
    download (encodeWav (pcm), `${project.name || 'musica'}.wav`);
    $ ('exportNote').textContent = `Pronto: ${lufsText (r.lufs)} LUFS, pico em ${r.peakDb.toFixed (1).replace ('.', ',')} dB.`;
  } catch (err) {
    alert ((err as Error).message);
  } finally {
    b.disabled = false; b.textContent = 'Exportar WAV';
  }
};

// ---------------------------------------------------------------- live collaboration

const nameKey = 'imp-lite-name', colourKey = 'imp-lite-colour';
let soloBackup: string | null = null;    // the project from before the room, to go back to
let waitingDialog = false;               // the dialog was opened to wait for the room's project
let pointerHeld = false, pendingRemote = false;
let lastSelection = { track: '', clip: '' };
let lastPlay = { on: false, beat: 0, at: 0, n: 0 };
const peerPlay = new Map<number, { n: number; on: boolean; beat: number; at: number }>();

function roomFromUrl(): string | null {
  const m = /(?:^#|&)sala=([a-z0-9]{6,32})(?:&|$)/.exec (location.hash);
  return m ? m[1] : null;
}
const roomLink = (room: string) => `${location.origin}${location.pathname}#sala=${room}`;
const myName = () => localStorage.getItem (nameKey) ?? '';
function myColour (palette: string[]) {
  let c = localStorage.getItem (colourKey);
  if (!c) { c = palette[Math.floor (Math.random() * palette.length)]; localStorage.setItem (colourKey, c); }
  return c;
}
const initials = (name: string) => (name.trim().split (/\s+/).map (w => w[0]).join ('').slice (0, 2) || '?').toUpperCase();

/** In a room with other people, replacing the whole project changes it for everybody. */
function confirmReplaceRoom() {
  return !session || session.peers().length === 0 || confirm ('Isso troca o projeto de todo mundo na sala. Continuar?');
}

async function joinRoom (room: string, create: boolean) {
  if (session) leaveRoom (true);
  const [{ Session, colours }, { connect }] = await Promise.all ([import ('./collab'), import ('./transport')]);
  // Tests point the browsers at a local relay
  const relays = import.meta.env.DEV ? new URLSearchParams (location.search).get ('relay')?.split (',') : undefined;
  let transport;
  try { transport = await connect (room, relays); }
  catch (err) { alert (`Não deu para entrar na sala: ${(err as Error).message}`); return; }
  soloBackup = JSON.stringify (project);
  const s = new Session ({ room, transport, me: { name: myName() || 'Convidado', colour: myColour (colours) }, seed: create ? project : undefined });
  session = s;
  undoStack.length = 0; redoStack.length = 0;
  lastSelection = { track: '', clip: '' };
  s.onReady = (p) => {
    setProject (p, true);
    if (waitingDialog) { waitingDialog = false; $ ('collabDialog').hidden = true; }
    updateCollab();
  };
  s.onRemoteChange = remoteChanged;
  s.onPeers = () => { notePeerPlayheads(); updateCollab(); drawLanes(); };
  history.replaceState (null, '', `#sala=${room}`);
  s.start();
  if (!s.ready) { waitingDialog = true; showCollab(); }
  updateCollab();
}

function leaveRoom (keepCopy: boolean) {
  const s = session;
  if (!s) return;
  const copy = JSON.stringify (project);
  s.leave();
  session = null;
  peerPlay.clear();
  history.replaceState (null, '', location.pathname + location.search);
  const back = !keepCopy && soloBackup ? soloBackup : copy;
  soloBackup = null;
  setProject (JSON.parse (back) as Project);
  localStorage.setItem (storageKey, back);
  updateCollab();
}

/** Someone else (or undo) changed the project: redraw without getting in the way. */
function remoteChanged() {
  if (selectedTrack && !project.tracks.includes (selectedTrack)) selectedTrack = project.tracks[0] ?? null;
  if (selectedClip && !trackOf (selectedClip)) selectedClip = null;
  const bpmBox = $<HTMLInputElement> ('bpm');
  const shownBpm = Number (bpmBox.value);
  if (player.playing && shownBpm && project.bpm !== shownBpm) {
    // Keep playing from the same spot at the new tempo
    const bpm = project.bpm;
    project.bpm = shownBpm;
    const at = player.position();
    project.bpm = bpm;
    void player.play (at);
  }
  if (document.activeElement !== bpmBox) bpmBox.value = String (project.bpm);
  $ ('name').textContent = project.name;
  player.updateMix();
  void loadSounds();
  drawLanes();
  drawPiano();
  if (pointerHeld) { pendingRemote = true; return; }
  pendingRemote = false;
  if (headerSignature() !== lastHeaderSignature) renderHeaders();
  if (editorSignature() !== lastEditorSignature) renderEditor();
  if (masterTab) updateMasterInfo();
  updateCollab();
}

// What the headers and the editor show, to redraw them only when it changed
let lastHeaderSignature = '', lastEditorSignature = '';
const headerSignature = () => JSON.stringify ([selectedTrack?.id, project.tracks.map (t => ({ ...t, clips: undefined }))]);
function editorSignature() {
  const c = selectedClip;
  if (!c) return '';
  const t = trackOf (c);
  // Notes are drawn on the canvas: re-rendering the piano roll would move its scroll
  return JSON.stringify ([t?.name, t?.colour, c.type === 'midi' ? { ...c, notes: undefined } : c]);
}

window.addEventListener ('pointerdown', () => { pointerHeld = true; }, true);
const release = () => { pointerHeld = false; if (pendingRemote) remoteChanged(); };
window.addEventListener ('pointerup', release, true);
window.addEventListener ('pointercancel', release, true);

function sharePresence() {
  if (!session) return;
  const sel = { track: selectedTrack?.id ?? '', clip: selectedClip?.id ?? '' };
  if (sel.track === lastSelection.track && sel.clip === lastSelection.clip) return;
  lastSelection = sel;
  session.setPresence ({ track: sel.track || undefined, clip: sel.clip || undefined });
}

/** Shares where this playhead is: on play/stop/seek and every 2 s while playing. */
function sharePlayhead (beat: number) {
  const on = player.playing, now = performance.now();
  const expected = lastPlay.on ? lastPlay.beat + (now - lastPlay.at) / 1000 * project.bpm / 60 : lastPlay.beat;
  const moved = Math.abs (beat - expected) > (on ? 0.3 : 0.01);
  if (on === lastPlay.on && !moved && (!on || now - lastPlay.at < 2000)) return;
  lastPlay = { on, beat, at: now, n: lastPlay.n + 1 };
  session!.setPresence ({ play: { on, beat, n: lastPlay.n } });
}

function notePeerPlayheads() {
  if (!session) return;
  const seen = new Set<number>();
  for (const p of session.peers()) {
    seen.add (p.id);
    if (!p.play) continue;
    const cur = peerPlay.get (p.id);
    if (!cur || cur.n !== p.play.n) peerPlay.set (p.id, { n: p.play.n, on: p.play.on, beat: p.play.beat, at: performance.now() });
  }
  for (const id of [...peerPlay.keys()]) if (!seen.has (id)) peerPlay.delete (id);
}

const peersPlaying = () => [...peerPlay.values()].some (p => p.on);

function peerBeat (id: number): number | null {
  const st = peerPlay.get (id);
  if (!st || !st.on) return null;
  let beat = st.beat + (performance.now() - st.at) / 1000 * project.bpm / 60;
  const loop = project.loop;
  if (loop?.on && st.beat < loop.to && beat >= loop.to && loop.to > loop.from) beat = loop.from + ((beat - loop.from) % (loop.to - loop.from));
  return beat;
}

/** The others' selected clips (dashed, in their colour) and playheads. */
function drawPeers (g: CanvasRenderingContext2D, h: number) {
  if (!session) return;
  for (const p of session.peers()) {
    const colour = p.user.colour;
    if (p.clip) {
      const ti = project.tracks.findIndex (t => t.clips.some (c => c.id === p.clip));
      const c = ti >= 0 ? project.tracks[ti].clips.find (c => c.id === p.clip)! : null;
      if (c) {
        const x = beatToX (c.start), w = Math.max (4, beatToX (c.length)), top = rulerH + ti * trackH + 2;
        g.save();
        g.strokeStyle = colour; g.lineWidth = 2; g.setLineDash ([5, 3]);
        g.strokeRect (x + 1, top + 1, w - 2, trackH - 6);
        g.setLineDash ([]);
        g.font = '600 10px system-ui';
        const label = p.user.name, lw = g.measureText (label).width + 8;
        g.fillStyle = colour; g.fillRect (x + w - lw - 2, top + trackH - 20, lw, 14);
        g.fillStyle = '#111'; g.fillText (label, x + w - lw + 2, top + trackH - 9.5);
        g.restore();
      }
    }
    const beat = peerBeat (p.id);
    if (beat !== null) {
      const px = Math.round (beatToX (beat)) + 0.5;
      g.strokeStyle = colour; g.globalAlpha = 0.8;
      g.beginPath (); g.moveTo (px, rulerH - 8); g.lineTo (px, h); g.stroke();
      g.globalAlpha = 1;
      g.fillStyle = colour; g.font = '700 9px system-ui';
      g.beginPath (); g.arc (px, rulerH - 8, 7, 0, Math.PI * 2); g.fill();
      g.fillStyle = '#111'; g.textAlign = 'center'; g.fillText (initials (p.user.name), px, rulerH - 5); g.textAlign = 'left';
    }
  }
}

function describePeer (p: Peer) {
  const t = p.track ? project.tracks.find (t => t.id === p.track) : undefined;
  const c = t && p.clip ? t.clips.find (c => c.id === p.clip) : undefined;
  const parts: string[] = [];
  if (c && t) parts.push (`editando ${t.name} · ${c.name}`);
  else if (t) parts.push (`na faixa ${t.name}`);
  if (peerBeat (p.id) !== null) parts.push ('tocando');
  return parts.join (', ');
}

function avatar (name: string, colour: string, title: string) {
  const a = document.createElement ('span');
  a.className = 'avatar';
  a.style.background = colour;
  a.textContent = initials (name);
  a.title = title;
  return a;
}

/** Top bar people, the Colaborar button and the dialog, as they are now. */
function updateCollab() {
  const people = $ ('people'), btn = $ ('collab');
  people.innerHTML = '';
  btn.classList.toggle ('live', !!session);
  if (!session) { btn.textContent = 'Colaborar'; return; }
  const peers = session.peers();
  const me = session.awareness.getLocalState() as { user: { name: string; colour: string } } | null;
  if (me) people.appendChild (avatar (me.user.name, me.user.colour, `${me.user.name} (você)`));
  for (const p of peers) people.appendChild (avatar (p.user.name, p.user.colour, [p.user.name, describePeer (p)].filter (Boolean).join (': ')));
  btn.textContent = peers.length ? `Sala (${peers.length + 1})` : 'Sala';
  btn.title = 'Link de convite e quem está na sala';
  if (!$ ('collabDialog').hidden) fillCollab();
}

function fillCollab() {
  const s = session;
  $ ('collabStart').hidden = !!s;
  $ ('collabStartButtons').hidden = !!s;
  $ ('collabRoom').hidden = !s;
  $ ('collabRoomButtons').hidden = !s;
  if (!s) return;
  $<HTMLInputElement> ('collabLink').value = roomLink (s.room);
  $ ('collabLeaveCopy').hidden = !s.ready;
  const peers = s.peers();
  $ ('collabState').textContent = !s.ready
    ? 'Entrando na sala. O projeto aparece assim que alguém que já está nela se conectar.'
    : peers.length ? `Você está na sala com ${peers.length === 1 ? '1 pessoa' : `${peers.length} pessoas`}.`
    : 'Ninguém mais está na sala agora. Mande o link para quem vai tocar com você.';
  const list = $ ('collabPeople');
  list.innerHTML = '';
  for (const p of peers) {
    const li = document.createElement ('li');
    li.appendChild (avatar (p.user.name, p.user.colour, p.user.name));
    const name = document.createElement ('span'); name.textContent = p.user.name;
    const what = document.createElement ('span'); what.className = 'what'; what.textContent = describePeer (p);
    li.append (name, what);
    list.appendChild (li);
  }
}

function showCollab() {
  $<HTMLInputElement> ('collabName').value = myName();
  $ ('collabCopy').textContent = 'Copiar';
  $ ('collabDialog').hidden = false;
  fillCollab();
}

$ ('collab').onclick = () => showCollab();
$ ('collabCancel').onclick = () => { $ ('collabDialog').hidden = true; };
$ ('collabClose').onclick = () => { $ ('collabDialog').hidden = true; };
$ ('collabDialog').onclick = (e) => { if (e.target === $ ('collabDialog') && !waitingDialog) $ ('collabDialog').hidden = true; };
$<HTMLInputElement> ('collabName').onchange = (e) => {
  const name = (e.target as HTMLInputElement).value.trim().slice (0, 24);
  localStorage.setItem (nameKey, name);
  if (session) {
    const me = session.awareness.getLocalState() as { user: { colour: string } };
    session.setPresence ({ user: { name: name || 'Convidado', colour: me.user.colour } });
    updateCollab();
  }
};
$ ('collabCreate').onclick = async () => {
  const name = $<HTMLInputElement> ('collabName').value.trim().slice (0, 24);
  localStorage.setItem (nameKey, name);
  const { newRoomId } = await import ('./collab');
  await joinRoom (newRoomId(), true);
  fillCollab();
};
$ ('collabCopy').onclick = async () => {
  const link = $<HTMLInputElement> ('collabLink');
  try { await navigator.clipboard.writeText (link.value); } catch { link.select(); document.execCommand ('copy'); }
  $ ('collabCopy').textContent = 'Copiado!';
};
$ ('collabLeaveBack').onclick = () => { waitingDialog = false; $ ('collabDialog').hidden = true; leaveRoom (false); };
$ ('collabLeaveCopy').onclick = () => { waitingDialog = false; $ ('collabDialog').hidden = true; leaveRoom (true); };
window.addEventListener ('hashchange', () => {
  const room = roomFromUrl();
  if (room && room !== session?.room) void joinRoom (room, false);
});
window.addEventListener ('pagehide', () => session?.leave());

// ---------------------------------------------------------------- keys and animation

window.addEventListener ('keydown', (e) => {
  const tag = (e.target as HTMLElement).tagName;
  if (e.key === 'Escape') { hideWelcome(); $ ('exportDialog').hidden = true; if (!waitingDialog) $ ('collabDialog').hidden = true; return; }
  if (!$ ('welcome').hidden || !$ ('exportDialog').hidden || !$ ('collabDialog').hidden) return;
  if (tag === 'INPUT' || tag === 'SELECT') return;
  const mod = e.metaKey || e.ctrlKey;
  if (e.code === 'Space') { e.preventDefault(); $ ('play').click(); }
  else if (mod && e.key.toLowerCase() === 'z') { e.preventDefault(); e.shiftKey ? redo() : undo(); }
  else if (mod && e.key.toLowerCase() === 'y') { e.preventDefault(); redo(); }
  else if (mod && e.key.toLowerCase() === 's') { e.preventDefault(); $ ('save').click(); }
  else if ((e.key === 'Delete' || e.key === 'Backspace') && selectedClip) {
    const t = trackOf (selectedClip);
    if (t) { remember(); t.clips = t.clips.filter (c => c !== selectedClip); selectedClip = null; changed(); }
  } else if (mod && e.key.toLowerCase() === 'd' && selectedClip) {
    e.preventDefault();
    const t = trackOf (selectedClip);
    if (t) {
      remember();
      const copy = { ...JSON.parse (JSON.stringify (selectedClip)), id: `${selectedClip.id}c${Date.now() % 100000}`, start: selectedClip.start + selectedClip.length } as Clip;
      t.clips.push (copy); selectedClip = copy; changed();
    }
  } else if (e.key === 'l' || e.key === 'L') $ ('loop').click();
});

function position (beat: number) {
  const bar = Math.floor (beat / 4) + 1, b = Math.floor (beat % 4) + 1, six = Math.floor ((beat % 1) * 4) + 1;
  return `${String (bar).padStart (3, '0')} . ${b} . ${six}`;
}

let lastBeat = -1;
function frame() {
  const beat = player.position();
  if (session) sharePlayhead (beat);
  $ ('position').textContent = position (beat);
  $ ('play').classList.toggle ('on', player.playing);
  $ ('play').textContent = player.playing ? 'Pausar' : 'Play';
  $ ('loop').classList.toggle ('on', !!player.loop);
  if (masterTab && player.playing) drawSpectrum();
  if (beat !== lastBeat || peersPlaying()) {
    lastBeat = beat;
    drawLanes();
    drawPiano();
    const c = selectedClip;
    if (c && c.type === 'step' && stepCells.length) {
      const inClip = beat - c.start;
      const step = player.playing && inClip >= 0 && inClip < c.length ? Math.floor ((inClip % (c.numSteps * c.stepLength)) / c.stepLength) : -1;
      for (const cell of stepCells) cell.el.classList.toggle ('now', cell.step === step);
    }
  }
  requestAnimationFrame (frame);
}

window.addEventListener ('resize', () => { drawLanes(); drawPiano(); if (masterTab) drawSpectrum(); });
buildWelcome();
setProject (project);
const invited = roomFromUrl();
if (invited) void joinRoom (invited, false);
else if (!saved || localStorage.getItem (welcomeHiddenKey) !== '1') showWelcome();
requestAnimationFrame (frame);
