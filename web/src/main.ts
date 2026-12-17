import './style.css';
import { AudioClip, Clip, MidiClip, Project, StepClip, Track, createDemo, dbToGain, defaultMaster, gainToDb, newMidiClip, newStepClip, newTrack, parseImpdaw, songLength, soundFiles, toImpdaw } from './project';
import type { Note, ExprKind } from './project';
import { Player, encodeWav, masterize, prepareSounds, renderForExport, soundsReady } from './engine';
import { kits } from './catalog';
import { grooveSteps, grooves, keyNames, progressionChords, progressions } from './patterns';
import { createFromTemplate, templates } from './templates';
import { targets } from './loudness';
import type { Peer, Session } from './collab';
import type { App } from './ui-context';
import { slotClip, loopLength } from './session';
import { slotOf, renderSession, animateSession, followControls, copyToSession } from './ui-session';
import { scaleNames, detect as detectScale, isOn as isScaleOn, describe as describeScale, snap as snapScale,
         contains as inScaleOf, isRoot as isScaleRoot } from './scales';
import { renderDevice, animateDevice, soundSelect, applySound, makeRack } from './ui-device';
import { forgetSidechains, renderEffects } from './ui-fx';
import { renderScore, animateScore, scoreKey, scoreShowsTrack } from './ui-score';
import { initMidi, releaseMidi, projectReplaced } from './midi';
import { chooseAudioFiles, drawAudioClip, drawLiveTake, importAudioFiles, renderAudioClipPanel, tickAudio } from './ui-audio';
import { audioExtensions, audioSeconds, baseName, getBytes, hasAudio, importFile, isMissing, putFile } from './audio';
import { readZip, writeZip } from './zip';
import { menuButton } from './ui-menu';
import { addPadButton, dropNewPad, humanisePattern, padLabel } from './ui-pads';
import { grooveLabel, grooveMenu, toolsMenu } from './ui-tools';
import { changeKit } from './drumpads';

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
  if (sessionView) renderSessionView();
  if (redrawEditor) {
    renderEditor();
    if (tab === 'device') renderDeviceTab();
    if (tab === 'fx') renderFxTab();
    if (tab === 'score') renderScoreTab();
  }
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
  selectedClip = allClips (project).find (c => c.id === selC) ?? null;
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
  projectReplaced();
}

/** The track a clip is on, in the arrangement or in a Session View slot. */
const trackOf = (clip: Clip) => project.tracks.find (t => t.clips.includes (clip) || Object.values (t.slots ?? {}).includes (clip)) ?? null;
const allClips = (p: Project) => p.tracks.flatMap (t => [...t.clips, ...Object.values (t.slots ?? {})]);

let statusTimer = 0;
/** A short message in the top bar that goes away by itself. */
function setStatus (text: string) {
  const box = $ ('status');
  box.textContent = text;
  window.clearTimeout (statusTimer);
  statusTimer = window.setTimeout (() => { if (box.textContent === text) box.textContent = ''; }, 2500);
}

/** What the panels (Session View, instrument, score, MIDI) use of the app. */
const app: App = {
  project: () => project,
  player,
  selectedTrack: () => selectedTrack,
  selectedClip: () => selectedClip,
  select: (t, c) => { selectedTrack = t; selectedClip = c ?? null; changed(); },
  remember: () => remember(),
  changed: (redraw = true) => changed (redraw),
  persist: () => { player.updateMix(); persist(); },
  trackOf: (c) => trackOf (c),
  status: (text) => setStatus (text),
};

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
  const input = e.target as HTMLInputElement;
  const files = [...(input.files ?? [])];
  input.value = '';
  if (files.length) await openFiles (files);
};

/** Opens a project: an .impdaw, a .zip with the project and its sounds, or an .impdaw chosen together
    with its sound files. Sound files alone go into the song. */
async function openFiles (files: File[]) {
  try {
    const bytesOf = async (f: File) => new Uint8Array (await f.arrayBuffer());
    let xml = '', name = 'Projeto';
    let sounds: { name: string; data: Uint8Array }[] = [];
    const zip = files.find (f => /\.zip$/i.test (f.name));
    const doc = files.find (f => /\.(impdaw|xml)$/i.test (f.name));
    if (zip) {
      const entries = await readZip (await bytesOf (zip));
      const proj = entries.find (en => /\.impdaw$/i.test (en.name));
      if (!proj) throw new Error ('Este .zip não tem um projeto .impdaw.');
      xml = new TextDecoder().decode (proj.data);
      name = baseName (proj.name).replace (/\.impdaw$/i, '');
      sounds = entries.filter (en => audioExtensions.test (en.name));
    } else if (doc) {
      xml = await doc.text();
      name = doc.name.replace (/\.(impdaw|xml)$/i, '');
      for (const f of files) if (f !== doc && audioExtensions.test (f.name)) sounds.push ({ name: f.name, data: await bytesOf (f) });
    } else {
      await importAudioFiles (app, files, selectedTrack?.kind === 'audio' ? selectedTrack : null, player.position());
      return;
    }
    const p = parseImpdaw (xml, name);
    if (!confirmReplaceRoom()) return;
    // The sounds go into this browser; one with a name already taken by another sound gets a new name
    const stored = new Map<string, string>();
    for (const snd of sounds) {
      const got = await importFile (baseName (snd.name), snd.data);
      if (got) stored.set (baseName (snd.name), got);
    }
    for (const f of soundFiles (p)) { const got = stored.get (baseName (f.source)); if (got && got !== baseName (f.source)) f.set (got); }
    remember();
    setProject (p, false);
    await prepareSounds (p);
    const lost = new Set (soundFiles (p).filter (f => isMissing (f.source)).map (f => baseName (f.source))).size;
    if (lost) alert (`${lost} som${lost > 1 ? 's' : ''} sem o arquivo (clipes de áudio ou pads da bateria). Abra o .zip do projeto (Salvar no LITE baixa o projeto com os sons) ou escolha o .impdaw junto com os arquivos de áudio.`);
    drawLanes();
  } catch (err) {
    alert ((err as Error).message);
  }
}

const safeName = (s: string) => s.replace (/[\\/:*?"<>|]/g, '-').trim() || 'projeto';

/** Salvar: the .impdaw, or with recorded or imported sounds a .zip with the project and its sounds
    ("<nome> - áudio"), as the app's "Salvar com todos os sons" leaves them. */
async function saveProject() {
  const name = safeName (project.name || 'projeto');
  const sources = [...new Set (soundFiles (project).map (f => f.source))];
  const files: { source: string; data: Uint8Array }[] = [];
  for (const src of sources) { const data = await getBytes (src); if (data) files.push ({ source: src, data }); }
  if (!files.length) {
    download (new Blob ([toImpdaw (project)], { type: 'application/xml' }), `${name}.impdaw`);
    return;
  }
  const folder = `${name} - áudio`;
  const have = new Set (files.map (f => f.source));
  const xml = toImpdaw (project, { source: src => (have.has (src) ? `${folder}/${baseName (src)}` : src) });
  const zip = writeZip ([{ name: `${name}.impdaw`, data: new TextEncoder().encode (xml) },
                         ...files.map (f => ({ name: `${folder}/${baseName (f.source)}`, data: f.data }))]);
  download (new Blob ([zip as Uint8Array<ArrayBuffer>], { type: 'application/zip' }), `${name}.zip`);
  setStatus (`Projeto e ${files.length} som${files.length > 1 ? 's' : ''} no ${name}.zip: o app abre o .zip direto`);
}
$ ('save').onclick = () => void saveProject();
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
$ ('addAudio').onclick = () => {
  remember();
  const t = newTrack (project, 'audio');
  selectedTrack = t; selectedClip = null;
  changed();
  setStatus ('Grave com Gravar, ou arraste arquivos de som para a faixa');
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
  finally { if (--loading === 0) { $ ('status').textContent = ''; drawLanes(); } }
}

// ---------------------------------------------------------------- track headers

/** The header's sound list (presets, instruments, Wavetable/Granular, layers). */
function headerSound (t: Track): HTMLSelectElement {
  return soundSelect (t, true, t.rack, (v) => {
    remember();
    if (v.startsWith ('rack:')) { if (v !== 'rack:current') t.rack = makeRack (t, v === 'rack:split' ? 'split' : 'layers'); }
    else {
      applySound (t, v);
      delete t.rack;
      if (t.links) { t.links = t.links.filter (l => !l.target.startsWith ('layer.') && !l.source.startsWith ('macro:')); if (!t.links.length) delete t.links; }
    }
    changed (false);
    if (tab === 'device') renderDeviceTab();
    void loadSounds().then (() => player.preview (t, 60));
  });
}

function kitSelect (t: Track): HTMLSelectElement {
  const sel = document.createElement ('select');
  sel.className = 'sound';
  sel.title = 'Kit de bateria';
  for (const k of kits) sel.add (new Option (`Kit ${k.name}`, k.id, false, k.id === (t.kit ?? 'eletronico')));
  sel.onclick = (e) => e.stopPropagation();
  sel.onchange = () => { remember(); changeKit (t, sel.value); changed (false); void loadSounds().then (() => player.preview (t, 36)); };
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
    const kind = t.kind === 'audio' ? (t.vocal ? 'Voz' : 'Áudio') : '';
    el.innerHTML = `<div class="row"><span class="tname"></span><button class="mute" title="Mudo">M</button><button class="del" title="Apagar faixa">x</button></div>
      <div class="row"><span class="kind">${kind}</span></div>
      <div class="row"><input class="vol" type="range" min="-40" max="6" step="0.5"><span class="mini">pan</span><input class="pan" type="range" min="-1" max="1" step="0.01"><span class="mini">rev</span><input class="rev" type="range" min="-40" max="0" step="1"></div>`;
    el.querySelector ('.tname')!.textContent = t.name;
    const mute = el.querySelector<HTMLButtonElement> ('.mute')!;
    mute.classList.toggle ('on', t.muted);
    mute.onclick = (e) => { e.stopPropagation(); remember(); t.muted = !t.muted; changed (false); };
    el.querySelector<HTMLButtonElement> ('.del')!.onclick = (e) => {
      e.stopPropagation();
      if (!confirm (`Apagar a faixa ${t.name}?`)) return;
      remember();
      project.tracks = project.tracks.filter (x => x !== t);
      forgetSidechains (project.tracks, t.id);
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
    const pan = el.querySelector<HTMLInputElement> ('.pan')!;
    const panTitle = () => { const v = t.pan ?? 0; return Math.abs (v) < 0.005 ? 'Pan: centro' : `Pan: ${Math.round (Math.abs (v) * 100)}% ${v < 0 ? 'esquerda' : 'direita'}`; };
    pan.value = String (t.pan ?? 0);
    pan.title = panTitle();
    pan.onpointerdown = () => remember();
    pan.oninput = () => {
      const v = Number (pan.value);
      if (Math.abs (v) < 0.03) delete t.pan; else t.pan = v;
      pan.title = panTitle();
      player.updateMix(); persist();
    };
    pan.ondblclick = (e) => { e.stopPropagation(); remember(); delete t.pan; pan.value = '0'; pan.title = panTitle(); player.updateMix(); persist(); };
    pan.onclick = (e) => e.stopPropagation();
    if (t.kind === 'instrument') el.querySelectorAll ('.row')[1].appendChild (headerSound (t));
    if (t.kind === 'drums') el.querySelectorAll ('.row')[1].appendChild (kitSelect (t));
    if (t.kind === 'audio') {
      const imp = document.createElement ('button');
      imp.textContent = 'Importar'; imp.title = 'Trazer arquivos de som para esta faixa (no cursor)';
      imp.onclick = (e) => { e.stopPropagation(); chooseAudioFiles (files => void importAudioFiles (app, files, t, player.position())); };
      el.querySelectorAll ('.row')[1].appendChild (imp);
    }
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
    if (player.session.isInSession (t)) {
      // The track plays its Session View clips: the arrangement is silent until "Voltar ao arranjo"
      g.fillStyle = 'rgba(17,19,22,0.6)'; g.fillRect (0, y, w, trackH - 1);
      g.fillStyle = '#8b9099'; g.font = '11px system-ui';
      g.fillText ('Tocando a Session View', lanesScroll.scrollLeft + 8, y + trackH - 10);
    }
  });

  drawLiveTake (g, app, beatToX, rulerH, trackH);
  drawPeers (g, h);

  // Playhead
  const px = Math.round (beatToX (player.position())) + 0.5;
  g.strokeStyle = '#fff'; g.beginPath (); g.moveTo (px, 0); g.lineTo (px, h); g.stroke();
}

function drawClip (g: CanvasRenderingContext2D, t: Track, c: Clip, y: number) {
  const x = beatToX (c.start), w = Math.max (4, beatToX (c.length));
  const top = y + 3, h = trackH - 6;
  g.fillStyle = t.colour + '55';
  g.fillRect (x, top, w, h);
  g.fillStyle = t.colour;
  g.fillRect (x, top, w, 15);
  g.strokeStyle = c === selectedClip ? '#fff' : t.colour;
  g.lineWidth = c === selectedClip ? 2 : 1;
  g.strokeRect (x + 0.5, top + 0.5, w - 1, h - 1);
  g.lineWidth = 1;
  g.save();
  g.beginPath (); g.rect (x, top, w, h); g.clip();
  g.fillStyle = '#111'; g.font = '600 11px system-ui';
  g.fillText (c.name, x + 4, top + 11);
  const bodyTop = top + 17, bodyH = h - 19;
  g.fillStyle = '#fff';
  if (c.type === 'audio') drawAudioClip (g, project, c, x, w, bodyTop, bodyH, pxPerBeat);
  else if (c.type === 'midi' && c.notes.length) {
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

type Drag = { kind: 'move' | 'resize' | 'trim'; clip: Clip; dx: number; startBeat: number; startLen: number; startOffset: number; moved: boolean }
         | { kind: 'loop'; from: number } | null;
let drag: Drag = null;

function hitClip (x: number, y: number): { track: Track; clip: Clip; edge: boolean; left: boolean } | null {
  const i = Math.floor ((y - rulerH) / trackH);
  const t = project.tracks[i];
  if (!t || y < rulerH) return null;
  for (const c of [...t.clips].reverse()) {
    const x0 = beatToX (c.start), x1 = beatToX (c.start + c.length);
    if (x >= x0 && x <= x1) return { track: t, clip: c, edge: x > x1 - 7, left: c.type === 'audio' && x < x0 + 7 && x1 - x0 > 20 };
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
    drag = { kind: hit.edge ? 'resize' : hit.left ? 'trim' : 'move', clip: hit.clip, dx: xToBeat (x) - hit.clip.start,
             startBeat: hit.clip.start, startLen: hit.clip.length, startOffset: hit.clip.type === 'audio' ? hit.clip.offset ?? 0 : 0, moved: false };
  }
  changed();
};

window.addEventListener ('mousemove', (e) => {
  if (!drag) {
    const { x, y } = localPos (e);
    const hit = e.target === lanes ? hitClip (x, y) : null;
    lanes.style.cursor = hit?.edge || hit?.left ? 'ew-resize' : hit ? 'grab' : 'default';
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
  } else if (drag.kind === 'trim' && drag.clip.type === 'audio') {
    // The left edge of an audio clip: later start, further into the file (or back, down to its beginning)
    const spb = 60 / project.bpm;
    const end = drag.startBeat + drag.startLen;
    let start = Math.min (end - snap, Math.max (0, Math.round (xToBeat (x) / snap) * snap));
    start = Math.max (start, drag.startBeat - drag.startOffset / spb);
    drag.clip.start = Math.round (start * 1e4) / 1e4;
    drag.clip.length = Math.round ((end - start) * 1e4) / 1e4;
    const offset = Math.max (0, drag.startOffset + (start - drag.startBeat) * spb);
    if (offset > 1e-6) drag.clip.offset = Math.round (offset * 1e6) / 1e6; else delete drag.clip.offset;
  } else {
    let len = Math.max (snap, Math.round ((xToBeat (x) - drag.clip.start) / snap) * snap);
    if (drag.clip.type === 'audio') {
      // No further than the end of the file
      const seconds = audioSeconds (drag.clip.source) - (drag.clip.offset ?? 0);
      if (seconds > 0) len = Math.min (len, Math.max (snap, Math.round (seconds * project.bpm / 60 * 1e4) / 1e4));
    }
    drag.clip.length = len;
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
  if (!t) return;
  if (t.kind === 'audio') { chooseAudioFiles (files => void importAudioFiles (app, files, t, Math.floor (xToBeat (x)))); return; }
  remember();
  const bar = Math.floor (xToBeat (x) / 4) * 4;
  const clip = t.kind === 'drums' ? newStepClip (bar, 1) : newMidiClip (bar, 4);
  t.clips.push (clip);
  selectedTrack = t; selectedClip = clip;
  changed();
};

// Sound files dropped on the arrangement: on the audio track under the pointer (or new tracks), at that beat
lanesScroll.addEventListener ('dragover', (e) => { if (e.dataTransfer?.types.includes ('Files')) { e.preventDefault(); e.dataTransfer.dropEffect = 'copy'; } });
lanesScroll.addEventListener ('drop', (e) => {
  const files = [...(e.dataTransfer?.files ?? [])];
  if (!files.length) return;
  e.preventDefault();
  if (files.some (f => /\.(impdaw|zip)$/i.test (f.name))) { void openFiles (files); return; }
  const { x, y } = localPos (e);
  const t = project.tracks[Math.floor ((y - rulerH) / trackH)];
  void importAudioFiles (app, files, t?.kind === 'audio' ? t : null, Math.max (0, Math.floor (xToBeat (x))));
});

lanes.addEventListener ('wheel', (e) => {
  if (!(e.ctrlKey || e.metaKey)) return;
  e.preventDefault();
  pxPerBeat = Math.max (6, Math.min (80, pxPerBeat * (e.deltaY < 0 ? 1.15 : 1 / 1.15)));
  drawLanes();
}, { passive: false });

lanesScroll.addEventListener ('scroll', () => { if (!sessionView) $ ('trackHeaders').style.transform = `translateY(${-lanesScroll.scrollTop}px)`; });

// ---------------------------------------------------------------- Session View

const sessionScroll = $ ('sessionScroll');
let sessionView = false;
const hints = {
  arrangement: 'Dois cliques numa faixa criam um clipe. Arraste para mover, a borda direita muda o tamanho, Delete apaga. Arquivos de som podem ser arrastados para cá; Gravar numa faixa de áudio grava a voz. Espaço toca e para. Tab: Session View.',
  session: 'Dois cliques num slot criam um clipe. ▶ lança o clipe, o ▶ da cena lança a linha toda. Arraste para mover (Alt copia), botão direito para mais opções. Tab volta ao arranjo.',
};

function renderSessionView() {
  lastSessionSignature = sessionSignature();
  renderSession (app, $ ('sessionGrid'));
}

function showSessionView (on: boolean) {
  sessionView = on;
  $ ('viewSession').classList.toggle ('on', on);
  lanesScroll.hidden = on;
  sessionScroll.hidden = !on;
  $ ('hint').textContent = on ? hints.session : hints.arrangement;
  if (on) renderSessionView();
  else drawLanes();
  $ ('trackHeaders').style.transform = `translateY(${-(on ? sessionScroll : lanesScroll).scrollTop}px)`;
}
$ ('viewSession').onclick = () => showSessionView (!sessionView);
sessionScroll.addEventListener ('scroll', () => { if (sessionView) $ ('trackHeaders').style.transform = `translateY(${-sessionScroll.scrollTop}px)`; });
player.session.onChange = () => drawLanes();

// ---------------------------------------------------------------- editors

function renderEditor() {
  lastEditorSignature = editorSignature();
  const title = $ ('editorTitle'), body = $ ('editorBody');
  body.ondragover = body.ondrop = null;
  const c = selectedClip;
  if (!c) {
    title.innerHTML = '';
    body.innerHTML = `<div class="empty">Selecione um clipe (ou dê dois cliques numa faixa para criar um).</div>`;
    pianoCanvas = null; stepCells = [];
    return;
  }
  if (c.type === 'audio') {
    title.innerHTML = '';
    pianoCanvas = null; stepCells = [];
    const label = document.createElement ('span');
    label.textContent = `${trackOf (c)?.name ?? ''} · ${c.name}`;
    title.append (label);
    renderAudioClipPanel (app, c, title, body);
    return;
  }
  const t = trackOf (c)!;
  title.innerHTML = '';
  const name = document.createElement ('span');
  const slot = slotOf (project, c);
  name.textContent = slot ? `${t.name} · ${c.name} (cena ${slot.scene + 1})` : `${t.name} · ${c.name}`;
  title.appendChild (name);
  if (c.type === 'step') renderSteps (c, t, title, body);
  else renderPiano (c, t, title, body);
  if (slotOf (project, c)) title.append (followControls (app, c));
  else {
    const toSession = document.createElement ('button');
    toSession.textContent = 'Copiar para a Session';
    toSession.title = 'Põe uma cópia deste clipe num slot livre da faixa, na Session View';
    toSession.onclick = () => {
      remember();
      const scene = copyToSession (project, t, c);
      changed (false);
      setStatus (`Copiado para a cena ${scene + 1} da Session View`);
    };
    title.append (toSession);
  }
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
  const beats = document.createElement ('select');
  beats.title = 'Trocar o padrão por uma batida pronta';
  beats.add (new Option ('Batida pronta...', ''));
  grooves.forEach ((g, i) => beats.add (new Option (`${g.name} (${g.bpm} BPM)`, String (i))));
  beats.onchange = () => {
    if (beats.value === '') return;
    remember();
    const steps = grooveSteps (Number (beats.value));
    c.numSteps = 16;
    c.stepLength = 0.25;
    c.rows.forEach ((r, i) => {
      const v = steps[i] ?? new Array (16).fill (0);
      r.steps = v.map (x => x > 0);
      r.vel = v.map (x => (x > 0 ? x : 127));
    });
    changed();
  };
  const feel = menuButton (grooveLabel (app, c), 'Groove: o jeito de tocar (swing, boom bap...), sem mexer nos passos', () => grooveMenu (app, c));
  const human = document.createElement ('button');
  human.textContent = 'Humanizar';
  human.title = 'Muda um pouco a força de cada passo, para soar tocado';
  human.onclick = () => humanisePattern (app, c);
  const hint = document.createElement ('span');
  hint.className = 'dim'; hint.textContent = 'Clique ou arraste para pintar, botão direito deixa a batida fraca ou forte, clique no nome para ouvir, ... para o som do pad.';
  title.append (steps, beats, feel, human, clear, addPadButton (app, t), hint);

  body.innerHTML = '';
  const grid = document.createElement ('div');
  grid.className = 'steps';
  grid.style.gridTemplateColumns = `110px repeat(${c.numSteps}, minmax(14px, 1fr))`;
  stepCells = [];
  c.rows.forEach (row => {
    grid.appendChild (padLabel (app, t, c, row));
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
  // A sound file dropped on the pattern (not on a row's name): a new row with it
  body.ondragover = (e) => { if (e.dataTransfer?.types.includes ('Files')) e.preventDefault(); };
  body.ondrop = (e) => { e.preventDefault(); dropNewPad (app, t, [...(e.dataTransfer?.files ?? [])]); };
}

let pianoCanvas: HTMLCanvasElement | null = null;
let exprCanvas: HTMLCanvasElement | null = null;
const lowNote = 24, highNote = 96, rowH = 12, keysW = 44, exprH = 96;
let pianoSel: Note | null = null;         // the note the expression lane edits
let exprKind: ExprKind = 'pitch';
let showGhosts = true;

/** Where a piano roll clip's notes sound in the song (arrangement) or its scene (Session View). */
function ghostNotes (c: MidiClip): { pitch: number; start: number; length: number; colour: string }[] {
  const out: { pitch: number; start: number; length: number; colour: string }[] = [];
  const slot = slotOf (project, c);
  for (const t of project.tracks) {
    if (t.kind !== 'instrument') continue;
    if (slot) {
      const other = slotClip (t, slot.scene);
      if (!other || other === c || other.type !== 'midi') continue;
      const loop = loopLength (other);
      for (let k = 0; k * loop < c.length; ++k)
        for (const n of other.notes) if (n.start < loop && k * loop + n.start < c.length) out.push ({ pitch: n.pitch, start: k * loop + n.start, length: n.length, colour: t.colour });
      continue;
    }
    for (const o of t.clips) {
      if (o === c || o.type !== 'midi' || o.start >= c.start + c.length || o.start + o.length <= c.start) continue;
      for (const n of o.notes) {
        const at = o.start + n.start - c.start;
        if (n.start < o.length && at + n.length > 0 && at < c.length) out.push ({ pitch: n.pitch, start: at, length: Math.min (n.length, o.length - n.start), colour: t.colour });
      }
    }
  }
  return out;
}

const exprRange = (k: ExprKind): [number, number] => (k === 'pitch' ? [-12, 12] : [0, 1]);
const exprDefault = (k: ExprKind) => (k === 'timbre' ? 0.5 : 0);
const exprKey = (k: ExprKind) => (k === 'pitch' ? 'bend' : k === 'pressure' ? 'pres' : 'timb') as 'bend' | 'pres' | 'timb';

/** A straight line of expression between two beats of a note (from its start), a point every 1/64. */
function drawExprLine (n: Note, k: ExprKind, b1: number, v1: number, b2: number, v2: number) {
  if (b2 < b1) [b1, v1, b2, v2] = [b2, v2, b1, v1];
  b1 = Math.max (0, b1); b2 = Math.min (n.length, b2);
  if (b2 < b1) return;
  const e = (n.expr ??= {});
  const kept = (e[k] ?? []).filter (p => p.b < b1 - 1e-9 || p.b > b2 + 1e-9);
  const step = 1 / 64;
  for (let b = b1; b <= b2 + 1e-9; b += step) {
    const t = b2 > b1 ? (b - b1) / (b2 - b1) : 0;
    kept.push ({ b: Math.round (b * 1e6) / 1e6, v: Math.round ((v1 + (v2 - v1) * t) * 1000) / 1000 });
  }
  e[k] = kept.sort ((a, b) => a.b - b.b);
}

function clearExpr (n: Note, k: ExprKind) {
  if (!n.expr) return;
  delete n.expr[k];
  delete n.expr[exprKey (k)];
  if (!Object.keys (n.expr).length) delete n.expr;
}

function exprValueAt (n: Note, k: ExprKind, b: number): number {
  let v = n.expr?.[exprKey (k)] ?? exprDefault (k);
  for (const p of n.expr?.[k] ?? []) if (p.b <= b + 1e-9) v = p.v;
  return v;
}

function renderPiano (c: MidiClip, t: Track, title: HTMLElement, body: HTMLElement) {
  stepCells = [];
  if (pianoSel && !c.notes.includes (pianoSel)) pianoSel = null;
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
    setStatus (`Acordes em ${keyNames[chordKey]}${minor ? ' menor' : ' maior'}`);
  };

  // The song's scale: rows out of it are darker, new and moved notes snap into it
  const sc = project.scale ?? { key: 0, scale: 0 };
  const key = document.createElement ('select');
  key.title = 'Tom da música (o piano roll e os acordes usam)';
  keyNames.forEach ((k, i) => key.add (new Option (k, String (i), false, i === sc.key)));
  const scale = document.createElement ('select');
  scale.title = 'Escala: as notas fora dela ficam escuras e as notas novas caem nela';
  scaleNames.forEach ((n, i) => scale.add (new Option (i === 0 ? 'Sem escala' : n, String (i), false, i === sc.scale)));
  const setScale = () => {
    remember();
    const s = { key: Number (key.value), scale: Number (scale.value) };
    if (s.scale > 0) project.scale = s; else delete project.scale;
    chordKey = s.key;
    changed();
  };
  key.onchange = setScale; scale.onchange = setScale;
  const detectBtn = document.createElement ('button');
  detectBtn.textContent = 'Detectar';
  detectBtn.title = 'Descobrir o tom e a escala pelas notas da música';
  detectBtn.onclick = () => {
    const all = project.tracks.filter (x => x.kind === 'instrument').flatMap (x => [...x.clips, ...Object.values (x.slots ?? {})])
      .flatMap (x => (x.type === 'midi' ? x.notes : []));
    const found = detectScale (all);
    if (!isScaleOn (found)) { setStatus ('Poucas notas para descobrir o tom'); return; }
    remember();
    project.scale = found;
    chordKey = found.key;
    changed();
    setStatus (`Tom: ${describeScale (found)}`);
  };
  const conform = document.createElement ('button');
  conform.textContent = 'Ajustar à escala';
  conform.title = 'Leva as notas fora da escala para a nota mais perto dentro dela';
  conform.disabled = !isScaleOn (project.scale);
  conform.onclick = () => {
    remember();
    let moved = 0;
    for (const n of c.notes) { const p = snapScale (project.scale, n.pitch); if (p !== n.pitch) { n.pitch = p; ++moved; } }
    changed();
    setStatus (moved ? `${moved} nota${moved > 1 ? 's' : ''} ajustada${moved > 1 ? 's' : ''}` : 'Todas as notas já estão na escala');
  };
  const ghosts = document.createElement ('label');
  ghosts.className = 'check';
  ghosts.title = 'Mostra em cinza as notas das outras faixas no mesmo trecho';
  ghosts.innerHTML = '<input type="checkbox"> Fantasmas';
  const ghostBox = ghosts.querySelector ('input')!;
  ghostBox.checked = showGhosts;
  ghostBox.onchange = () => { showGhosts = ghostBox.checked; drawPiano(); };
  const mpe = document.createElement ('label');
  mpe.className = 'check';
  mpe.title = 'MPE: cada nota com a sua própria altura (bend), pressão e timbre';
  mpe.innerHTML = '<input type="checkbox"> MPE';
  const mpeBox = mpe.querySelector ('input')!;
  mpeBox.checked = !!c.mpe;
  mpeBox.onchange = () => { remember(); if (mpeBox.checked) c.mpe = true; else delete c.mpe; changed(); };
  const feel = menuButton (grooveLabel (app, c), 'Groove: o jeito de tocar (swing, boom bap...), sem mexer nas notas', () => grooveMenu (app, c));
  const tools = menuButton ('Ferramentas', 'Humanizar, transformar e gerar ideias (em todas as notas do clipe)',
                            () => toolsMenu (app, c, pianoGrid, pianoSel, notes => { pianoSel = notes[0] ?? null; }));
  title.append (grid, quant, chords, feel, tools, key, scale, detectBtn, conform, ghosts, mpe);

  body.innerHTML = '';
  const canvas = document.createElement ('canvas');
  body.appendChild (canvas);
  pianoCanvas = canvas;
  exprCanvas = null;
  if (c.mpe) {
    const lane = document.createElement ('div');
    lane.className = 'expr-lane';
    const bar = document.createElement ('div');
    bar.className = 'expr-bar';
    const kind = document.createElement ('select');
    for (const [k, label] of [['pitch', 'Altura (bend)'], ['pressure', 'Pressão'], ['timbre', 'Timbre (slide)']] as const)
      kind.add (new Option (label, k, false, k === exprKind));
    kind.onchange = () => { exprKind = kind.value as ExprKind; drawPiano(); };
    const glide = document.createElement ('button');
    glide.textContent = 'Glide até a próxima';
    glide.title = 'A nota desliza até a altura da próxima no fim dela';
    glide.onclick = () => {
      const n = pianoSel;
      if (!n) { setStatus ('Clique numa nota primeiro'); return; }
      const end = n.start + n.length;
      const next = c.notes.filter (o => o !== n && o.start >= end - 0.02 && o.start <= end + 1)
        .sort ((a, b) => a.start - b.start || Math.abs (a.pitch - n.pitch) - Math.abs (b.pitch - n.pitch))[0];
      if (!next || next.pitch === n.pitch) { setStatus ('Não há uma nota logo depois desta'); return; }
      remember();
      clearExpr (n, 'pitch');
      const g = Math.max (1 / 64, Math.min (n.length, 0.25));
      if (n.length - g > 1e-6) drawExprLine (n, 'pitch', n.length - g, 0, n.length - g, 0);
      drawExprLine (n, 'pitch', n.length - g, 0, n.length, next.pitch - n.pitch);
      changed (false); drawPiano();
    };
    const vib = document.createElement ('button');
    vib.textContent = 'Vibrato';
    vib.title = 'Vibrato de meio tom depois de meio tempo';
    vib.onclick = () => {
      const n = pianoSel;
      if (!n) { setStatus ('Clique numa nota primeiro'); return; }
      remember();
      clearExpr (n, 'pitch');
      const e = (n.expr ??= {});
      const rate = 5 * 60 / project.bpm, delay = 0.5, step = 1 / (rate * 12);
      e.pitch = [];
      for (let b = 0; b <= n.length + 1e-9; b += step) {
        const tt = b - delay;
        const v = tt > 0 ? 0.5 * Math.min (1, tt / 0.5) * Math.sin (2 * Math.PI * rate * tt) : 0;
        e.pitch.push ({ b: Math.round (b * 1e6) / 1e6, v: Math.round (v * 1000) / 1000 });
      }
      changed (false); drawPiano();
    };
    const clear = document.createElement ('button');
    clear.textContent = 'Limpar';
    clear.onclick = () => { if (!pianoSel) return; remember(); clearExpr (pianoSel, exprKind); changed (false); drawPiano(); };
    const hint = document.createElement ('span');
    hint.className = 'dim';
    hint.textContent = 'Clique numa nota e desenhe a curva dela aqui. Botão direito apaga um trecho.';
    bar.append (kind, glide, vib, clear, hint);
    const ec = document.createElement ('canvas');
    lane.append (bar, ec);
    body.appendChild (lane);
    exprCanvas = ec;
    let line: { b: number; v: number; erase: boolean } | null = null;
    const epos = (e: MouseEvent) => {
      const r = ec.getBoundingClientRect();
      const [lo, hi] = exprRange (exprKind);
      const beat = (e.clientX - r.left - keysW) / pianoPx;
      const v = hi - Math.max (0, Math.min (1, (e.clientY - r.top) / exprH)) * (hi - lo);
      return { beat, v: exprKind === 'pitch' ? Math.round (v * 4) / 4 : v };
    };
    ec.oncontextmenu = (e) => e.preventDefault();
    ec.onmousedown = (e) => {
      const n = pianoSel;
      if (!n) { setStatus ('Clique numa nota primeiro'); return; }
      remember();
      const { beat, v } = epos (e);
      line = { b: beat - n.start, v, erase: e.button === 2 };
      if (!line.erase) { drawExprLine (n, exprKind, line.b, v, line.b, v); drawPiano(); }
    };
    ec.onmousemove = (e) => {
      const n = pianoSel;
      if (!line || !n) return;
      const { beat, v } = epos (e);
      const b = beat - n.start;
      if (line.erase) {
        const lo = Math.min (line.b, b), hi = Math.max (line.b, b);
        if (n.expr?.[exprKind]) n.expr[exprKind] = n.expr[exprKind]!.filter (p => p.b < lo || p.b > hi);
      } else {
        drawExprLine (n, exprKind, line.b, line.v, b, v);
        line = { b, v, erase: false };
      }
      drawPiano();
    };
    const end = () => { if (line) { line = null; changed (false); } };
    ec.onmouseup = end; ec.onmouseleave = end;
  }
  drawPiano();
  // Start scrolled to the notes (or around C4)
  const pitches = c.notes.map (n => n.pitch);
  const centre = pitches.length ? (Math.min (...pitches) + Math.max (...pitches)) / 2 : 60;
  body.scrollTop = (highNote - centre) * rowH - body.clientHeight / 2;

  let pdrag: { note: Note; mode: 'move' | 'resize'; dBeat: number; dPitch: number } | null = null;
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
    if (n) { remember(); c.notes = c.notes.filter (x => x !== n); if (pianoSel === n) pianoSel = null; changed(); }
  };
  canvas.onmousedown = (e) => {
    if (e.button !== 0) return;
    const { beat, x } = pos (e);
    let { pitch } = pos (e);
    if (x < 0) { void player.preview (t, pitch); return; }
    remember();
    let n = noteAt (beat, pitch);
    if (!n) {
      pitch = snapScale (project.scale, pitch);
      n = { pitch, start: Math.floor (beat / pianoGrid) * pianoGrid, length: lastLength, velocity: 100 };
      c.notes.push (n);
      if (n.start + n.length > c.length) c.length = Math.ceil ((n.start + n.length) / 4) * 4;
    }
    pianoSel = n;
    void player.preview (t, n.pitch);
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
      const p = Math.max (lowNote, Math.min (highNote, snapScale (project.scale, pitch)));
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

let pianoGrid = 0.25, lastLength = 0.5, pianoPx = 48, chordKey = project.scale?.key ?? 0;

/** Where the playhead is in a clip (Session View clips: in their loop while they play). */
function playheadIn (c: Clip): number {
  const slot = slotOf (project, c);
  if (slot) {
    if (!player.playing || player.session.playingScene (slot.track) !== slot.scene) return -1;
    return player.session.progress (slot.track, player.timelineBeat()) * loopLength (c);
  }
  return player.position() - c.start;
}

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
  const sc = project.scale;
  const scaleOn = isScaleOn (sc);
  for (let p = lowNote; p <= highNote; ++p) {
    const y = (highNote - p) * rowH;
    const black = [1, 3, 6, 8, 10].includes (p % 12);
    const inScale = inScaleOf (sc, p);
    g.fillStyle = scaleOn ? (inScale ? (isScaleRoot (sc, p) ? '#2c2a26' : '#23262c') : '#16181b') : black ? '#1b1d22' : '#202329';
    g.fillRect (keysW, y, w, rowH);
    g.fillStyle = black ? '#222' : '#ddd';
    g.fillRect (0, y, keysW - 2, rowH - 1);
    if (scaleOn && inScale) { g.fillStyle = isScaleRoot (sc, p) ? '#ff8a3d' : '#ff8a3d77'; g.fillRect (keysW - 6, y + 2, 3, rowH - 4); }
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
  // Other tracks' notes, in grey
  if (showGhosts)
    for (const n of ghostNotes (c)) {
      g.fillStyle = 'rgba(200,205,215,0.16)';
      g.fillRect (keysW + n.start * pianoPx + 1, (highNote - n.pitch) * rowH + 3, Math.max (3, n.length * pianoPx - 2), rowH - 6);
    }
  const t = trackOf (c)!;
  for (const n of c.notes) {
    const x = keysW + n.start * pianoPx, y = (highNote - n.pitch) * rowH;
    g.fillStyle = t.colour;
    g.globalAlpha = 0.5 + 0.5 * n.velocity / 127;
    g.fillRect (x + 1, y + 1, Math.max (3, n.length * pianoPx - 2), rowH - 2);
    g.globalAlpha = 1;
    if (n === pianoSel) { g.strokeStyle = '#fff'; g.strokeRect (x + 1.5, y + 1.5, Math.max (3, n.length * pianoPx - 3), rowH - 3); }
    // The pitch bend drawn over the note
    if (c.mpe && n.expr?.pitch?.length) {
      g.strokeStyle = '#fff'; g.lineWidth = 1.5;
      g.beginPath();
      g.moveTo (x, y + rowH / 2 - (n.expr.bend ?? 0) * rowH);
      for (const pnt of n.expr.pitch) if (pnt.b <= n.length) g.lineTo (x + pnt.b * pianoPx, y + rowH / 2 - pnt.v * rowH);
      g.stroke();
      g.lineWidth = 1;
    }
  }
  // Playhead
  const at = playheadIn (c);
  if (at >= 0 && at <= c.length) {
    g.strokeStyle = '#fff';
    const x = keysW + at * pianoPx + 0.5;
    g.beginPath (); g.moveTo (x, 0); g.lineTo (x, h); g.stroke();
  }
  drawExprLane (c, w, dpr);
}

function drawExprLane (c: MidiClip, w: number, dpr: number) {
  if (!exprCanvas) return;
  if (exprCanvas.width !== w * dpr || exprCanvas.height !== exprH * dpr) {
    exprCanvas.width = w * dpr; exprCanvas.height = exprH * dpr;
    exprCanvas.style.width = `${w}px`; exprCanvas.style.height = `${exprH}px`;
  }
  const g = exprCanvas.getContext ('2d')!;
  g.setTransform (dpr, 0, 0, dpr, 0, 0);
  g.fillStyle = '#111316'; g.fillRect (0, 0, w, exprH);
  const [lo, hi] = exprRange (exprKind);
  const yOf = (v: number) => (hi - Math.max (lo, Math.min (hi, v))) / (hi - lo) * exprH;
  g.fillStyle = '#8b9099'; g.font = '9px system-ui';
  g.fillText (exprKind === 'pitch' ? '+12' : '1', 4, 10);
  g.fillText (exprKind === 'pitch' ? '-12' : '0', 4, exprH - 3);
  g.strokeStyle = '#2a2e36';
  g.beginPath (); g.moveTo (keysW, yOf (exprDefault (exprKind)) + 0.5); g.lineTo (w, yOf (exprDefault (exprKind)) + 0.5); g.stroke();
  for (let b = 0; b <= c.length; ++b) {
    const x = keysW + Math.round (b * pianoPx) + 0.5;
    g.strokeStyle = b % 4 === 0 ? '#3a3f48' : '#1f2227';
    g.beginPath (); g.moveTo (x, 0); g.lineTo (x, exprH); g.stroke();
  }
  const t = trackOf (c)!;
  for (const n of c.notes) {
    const x0 = keysW + n.start * pianoPx;
    const sel = n === pianoSel;
    g.strokeStyle = sel ? '#fff' : t.colour + '88';
    g.lineWidth = sel ? 2 : 1;
    g.beginPath();
    g.moveTo (x0, yOf (exprValueAt (n, exprKind, 0)));
    const pts = (n.expr?.[exprKind] ?? []).filter (p => p.b <= n.length);
    let last = exprValueAt (n, exprKind, 0);
    for (const p of pts) { g.lineTo (x0 + p.b * pianoPx, yOf (last)); g.lineTo (x0 + p.b * pianoPx, yOf (p.v)); last = p.v; }
    g.lineTo (x0 + n.length * pianoPx, yOf (last));
    g.stroke();
    g.lineWidth = 1;
  }
}

// ---------------------------------------------------------------- master tab

type Tab = 'editor' | 'device' | 'fx' | 'score' | 'master';
let tab: Tab = 'editor';
const tabs: [Tab, string, string][] = [['editor', 'tabEditor', 'editorBody'], ['device', 'tabDevice', 'deviceBody'], ['fx', 'tabFx', 'fxBody'],
                                       ['score', 'tabScore', 'scoreBody'], ['master', 'tabMaster', 'masterBody']];
function showTab (which: Tab) {
  tab = which;
  for (const [name, button, body] of tabs) { $ (button).classList.toggle ('on', name === which); $ (body).hidden = name !== which; }
  $ ('editorTitle').style.visibility = which === 'editor' ? 'visible' : 'hidden';
  if (which === 'master') { updateMasterInfo(); drawSpectrum(); }
  if (which === 'device') renderDeviceTab();
  if (which === 'fx') renderFxTab();
  if (which === 'score') renderScoreTab();
  if (which === 'editor') drawPiano();
}
for (const [name, button] of tabs) $ (button).onclick = () => showTab (name);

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
  if (tab !== 'master') return;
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
  'Dica: com uma faixa de áudio selecionada, Gravar grava a sua voz. Use fones.',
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

/** The room's sound files: the recordings and imported sounds its audio clips play. */
const roomFiles = {
  needed: (p: Project) => soundFiles (p).map (f => baseName (f.source)),
  has: (name: string) => hasAudio (name),
  get: (name: string) => getBytes (name),
  put: async (name: string, data: Uint8Array) => { await putFile (name, data); },
};

async function joinRoom (room: string, create: boolean) {
  if (session) leaveRoom (true);
  const [{ Session, colours }, { connect }] = await Promise.all ([import ('./collab'), import ('./transport')]);
  // Tests point the browsers at a local relay
  const relays = import.meta.env.DEV ? new URLSearchParams (location.search).get ('relay')?.split (',') : undefined;
  let transport;
  try { transport = await connect (room, relays); }
  catch (err) { alert (`Não deu para entrar na sala: ${(err as Error).message}`); return; }
  soloBackup = JSON.stringify (project);
  const s = new Session ({ room, transport, me: { name: myName() || 'Convidado', colour: myColour (colours) }, seed: create ? project : undefined, files: roomFiles });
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
  s.onFile = () => { void loadSounds().then (() => { drawLanes(); if (selectedClip?.type === 'audio') renderEditor(); }); };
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
  if (sessionView && sessionSignature() !== lastSessionSignature) renderSessionView();
  if (tab === 'device' && deviceSignature() !== lastDeviceSignature) renderDeviceTab();
  if (tab === 'fx' && fxSignature() !== lastFxSignature) renderFxTab();
  if (tab === 'score') renderScoreTab();
  if (tab === 'master') updateMasterInfo();
  updateCollab();
}

// What the headers and the editor show, to redraw them only when it changed
let lastHeaderSignature = '', lastEditorSignature = '', lastSessionSignature = '', lastDeviceSignature = '', lastFxSignature = '';
const headerSignature = () => JSON.stringify ([selectedTrack?.id, project.tracks.map (t => ({ ...t, clips: undefined, slots: undefined, lfos: undefined, links: undefined, synth: undefined, effects: undefined }))]);
const sessionSignature = () => JSON.stringify ([selectedClip?.id, project.scenes, project.launchQ,
  project.tracks.map (t => [t.id, t.name, t.colour, t.kind, Object.entries (t.slots ?? {}).map (([k, c]) => [k, c.id, c.name, c.follow])])]);
const deviceSignature = () => { const t = selectedTrack; return JSON.stringify (t ? [t.id, t.kind, t.kit, t.preset, t.instrument, t.synth, t.rack, t.lfos, t.links] : null); };
function renderDeviceTab() { lastDeviceSignature = deviceSignature(); renderDevice (app, $ ('deviceBody')); }
const fxSignature = () => { const t = selectedTrack; return JSON.stringify (t ? [t.id, t.name, t.effects, project.tracks.map (x => [x.id, x.name])] : null); };
function renderFxTab() { lastFxSignature = fxSignature(); renderEffects (app, $ ('fxBody')); }
function renderScoreTab() { renderScore (app, $ ('scoreBody')); }
function editorSignature() {
  const c = selectedClip;
  if (!c) return '';
  const t = trackOf (c);
  // Notes are drawn on the canvas: re-rendering the piano roll would move its scroll
  return JSON.stringify ([t?.name, t?.colour, c.type === 'midi' ? { ...c, notes: undefined } : c, c.type === 'step' ? [t?.pads, t?.kit] : null,
                         c.type === 'audio' ? null : [project.grooves?.length, project.grooveAmount]]);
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
window.addEventListener ('pagehide', () => { session?.leave(); releaseMidi(); });

// ---------------------------------------------------------------- keys and animation

window.addEventListener ('keydown', (e) => {
  const tag = (e.target as HTMLElement).tagName;
  if (e.key === 'Escape') { hideWelcome(); $ ('exportDialog').hidden = true; if (!waitingDialog) $ ('collabDialog').hidden = true; return; }
  if (!$ ('welcome').hidden || !$ ('exportDialog').hidden || !$ ('collabDialog').hidden) return;
  if (tag === 'INPUT' || tag === 'SELECT') return;
  if (tab === 'score' && scoreKey (e)) { e.preventDefault(); return; }
  const mod = e.metaKey || e.ctrlKey;
  if (e.code === 'Space') { e.preventDefault(); $ ('play').click(); }
  else if (mod && e.key.toLowerCase() === 'z') { e.preventDefault(); e.shiftKey ? redo() : undo(); }
  else if (mod && e.key.toLowerCase() === 'y') { e.preventDefault(); redo(); }
  else if (mod && e.key.toLowerCase() === 's') { e.preventDefault(); $ ('save').click(); }
  else if (e.key === 'Tab' && !mod) { e.preventDefault(); showSessionView (!sessionView); }
  else if ((e.key === 'Delete' || e.key === 'Backspace') && selectedClip) {
    const t = trackOf (selectedClip), slot = slotOf (project, selectedClip);
    if (t) {
      remember();
      if (slot) { delete t.slots![slot.scene]; if (!Object.keys (t.slots!).length) delete t.slots; }
      else t.clips = t.clips.filter (c => c !== selectedClip);
      selectedClip = null; changed();
    }
  } else if (mod && e.key.toLowerCase() === 'd' && selectedClip) {
    e.preventDefault();
    const t = trackOf (selectedClip), slot = slotOf (project, selectedClip);
    if (t) {
      remember();
      const copy = { ...JSON.parse (JSON.stringify (selectedClip)), id: `${selectedClip.id}c${Date.now() % 100000}`, start: selectedClip.start + selectedClip.length } as Clip;
      if (slot) {
        // Into the next free slot below
        let s = slot.scene + 1;
        while (slotClip (t, s)) ++s;
        copy.start = 0;
        (t.slots ??= {})[s] = copy;
        project.scenes ??= [];
        while (project.scenes.length <= s) project.scenes.push ('');
      } else t.clips.push (copy);
      selectedClip = copy; changed();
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
  if (tab === 'master' && player.playing) drawSpectrum();
  tickAudio (app);
  if (sessionView) animateSession (app);
  if (tab === 'score') animateScore (!player.playing ? -1 : scoreShowsTrack() ? beat : selectedClip ? playheadIn (selectedClip) : -1);
  if (tab === 'device') animateDevice (player.timelineBeat(), performance.now() / 1000, project.bpm);
  if (beat !== lastBeat || peersPlaying()) {
    lastBeat = beat;
    drawLanes();
    drawPiano();
    const c = selectedClip;
    if (c && c.type === 'step' && stepCells.length) {
      const inSlot = playheadIn (c);
      const inClip = slotOf (project, c) ? (inSlot < 0 ? -1 : inSlot) : beat - c.start;
      const step = player.playing && inClip >= 0 && inClip < c.length ? Math.floor ((inClip % (c.numSteps * c.stepLength)) / c.stepLength) : -1;
      for (const cell of stepCells) cell.el.classList.toggle ('now', cell.step === step);
    }
  }
  requestAnimationFrame (frame);
}

window.addEventListener ('resize', () => { drawLanes(); drawPiano(); if (tab === 'master') drawSpectrum(); });
buildWelcome();
initMidi (app);
showSessionView (false);
setProject (project);
const invited = roomFromUrl();
if (invited) void joinRoom (invited, false);
else if (!saved || localStorage.getItem (welcomeHiddenKey) !== '1') showWelcome();
requestAnimationFrame (frame);
