import './style.css';
import { Clip, MidiClip, Project, StepClip, Track, createDemo, newMidiClip, newStepClip, newTrack, parseImpdaw, songLength, toImpdaw } from './project';
import { Player, encodeWav, renderSong } from './engine';
import { presetNames } from './sound';

const $ = <T extends HTMLElement = HTMLElement> (id: string) => document.getElementById (id) as T;
const storageKey = 'imp-lite-project';

// ---------------------------------------------------------------- state

let project: Project = load() ?? createDemo();
const player = new Player (project);
let selectedTrack: Track | null = project.tracks[0] ?? null;
let selectedClip: Clip | null = null;
const undoStack: string[] = [], redoStack: string[] = [];

function load(): Project | null {
  try {
    const s = localStorage.getItem (storageKey);
    return s ? (JSON.parse (s) as Project) : null;
  } catch { return null; }
}

let saveTimer = 0;
function changed (redrawEditor = true) {
  window.clearTimeout (saveTimer);
  saveTimer = window.setTimeout (() => localStorage.setItem (storageKey, JSON.stringify (project)), 300);
  player.updateMix();
  renderHeaders();
  drawLanes();
  if (redrawEditor) renderEditor();
}

/** Call before a change, so it can be undone. */
function remember() {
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

function undo() { const s = undoStack.pop(); if (s) { redoStack.push (JSON.stringify (project)); restore (s); } }
function redo() { const s = redoStack.pop(); if (s) { undoStack.push (JSON.stringify (project)); restore (s); } }

function setProject (p: Project, resetHistory = true) {
  player.stop();
  project = p;
  player.project = p;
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

$ ('new').onclick = () => {
  if (!confirm ('Começar um projeto novo? O atual fica no histórico (Ctrl+Z).')) return;
  remember();
  setProject (createDemo(), false);
};
$ ('open').onclick = () => $ ('file').click();
$<HTMLInputElement> ('file').onchange = async (e) => {
  const f = (e.target as HTMLInputElement).files?.[0];
  if (!f) return;
  try {
    const p = parseImpdaw (await f.text(), f.name.replace (/\.impdaw$/i, ''));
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
$ ('export').onclick = async () => {
  const b = $ ('export') as HTMLButtonElement;
  b.disabled = true; b.textContent = 'Exportando...';
  try { download (encodeWav (await renderSong (project)), `${project.name || 'musica'}.wav`); }
  finally { b.disabled = false; b.textContent = 'Exportar WAV'; }
};
$ ('play').onclick = () => (player.playing ? player.stop (false) : void player.play());
$ ('stop').onclick = () => player.stop (true);
$ ('toStart').onclick = () => player.seek (0);
$ ('loop').onclick = () => {
  player.loop = player.loop ? null : (loopRange ?? { from: 0, to: 16 });
  if (player.loop) loopRange = player.loop;
  if (player.playing) void player.play (player.position());
  drawLanes();
};
$<HTMLInputElement> ('bpm').onchange = (e) => {
  const v = Math.max (40, Math.min (240, Number ((e.target as HTMLInputElement).value) || 120));
  remember();
  const wasPlaying = player.playing, at = player.position();
  project.bpm = v;
  if (wasPlaying) void player.play (at);
  changed (false);
};
$ ('addInstrument').onclick = () => { remember(); selectedTrack = newTrack (project, 'instrument'); changed(); };
$ ('addDrums').onclick = () => {
  remember();
  const t = newTrack (project, 'drums');
  const clip = newStepClip (0, 4);
  t.clips.push (clip);
  selectedTrack = t; selectedClip = clip;
  changed();
};

// ---------------------------------------------------------------- track headers

function renderHeaders() {
  const box = $ ('trackHeaders');
  box.innerHTML = '';
  for (const t of project.tracks) {
    const el = document.createElement ('div');
    el.className = 'track' + (t === selectedTrack ? ' selected' : '');
    el.style.setProperty ('--c', t.colour);
    const kind = t.kind === 'drums' ? 'Bateria' : t.kind === 'audio' ? 'Áudio (só no app)' : 'Instrumento';
    el.innerHTML = `<div class="row"><span class="tname"></span><button class="mute">M</button><button class="del" title="Apagar faixa">x</button></div>
      <div class="row"><span class="kind">${kind}</span></div>
      <div class="row"><input class="vol" type="range" min="0" max="1.2" step="0.01" title="Volume"></div>`;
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
    vol.value = String (t.volume);
    vol.onpointerdown = () => remember();
    vol.oninput = () => { t.volume = Number (vol.value); player.updateMix(); localStorage.setItem (storageKey, JSON.stringify (project)); };
    vol.onclick = (e) => e.stopPropagation();
    if (t.kind === 'instrument') {
      const sel = document.createElement ('select');
      sel.title = 'Som do sintetizador';
      for (const n of presetNames) sel.add (new Option (n, n, false, n === t.preset));
      sel.onclick = (e) => e.stopPropagation();
      sel.onchange = () => { remember(); t.preset = sel.value; changed (false); void player.preview (t, 60); };
      el.querySelectorAll ('.row')[1].appendChild (sel);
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
let loopRange: { from: number; to: number } | null = null;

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
  if (loopRange) {
    g.fillStyle = player.loop ? 'rgba(255,138,61,0.45)' : 'rgba(255,255,255,0.12)';
    g.fillRect (beatToX (loopRange.from), 22, beatToX (loopRange.to - loopRange.from), 6);
  }

  // Tracks and clips
  project.tracks.forEach ((t, i) => {
    const y = rulerH + i * trackH;
    g.strokeStyle = '#2a2e36'; g.beginPath (); g.moveTo (0, y + trackH - 0.5); g.lineTo (w, y + trackH - 0.5); g.stroke();
    if (t === selectedTrack) { g.fillStyle = 'rgba(255,255,255,0.025)'; g.fillRect (0, y, w, trackH); }
    for (const c of t.clips) drawClip (g, t, c, y);
  });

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
    if (b !== drag.from) loopRange = { from: Math.max (0, Math.min (drag.from, b)), to: Math.max (drag.from, b) };
    if (player.loop && loopRange) player.loop = loopRange;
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
  if (drag) { drag = null; changed(); }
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
    c.rows.forEach (r => { r.steps = Array.from ({ length: n }, (_, i) => r.steps[i % c.numSteps] ?? false); });
    c.numSteps = n;
    changed();
  };
  const clear = document.createElement ('button');
  clear.textContent = 'Limpar';
  clear.onclick = () => { remember(); c.rows.forEach (r => r.steps.fill (false)); changed(); };
  const hint = document.createElement ('span');
  hint.className = 'dim'; hint.textContent = 'Clique ou arraste para pintar; clique no nome para ouvir.';
  title.append (steps, clear, hint);

  body.innerHTML = '';
  const grid = document.createElement ('div');
  grid.className = 'steps';
  grid.style.gridTemplateColumns = `110px repeat(${c.numSteps}, minmax(14px, 1fr))`;
  stepCells = [];
  c.rows.forEach (row => {
    const label = document.createElement ('div');
    label.className = 'label'; label.textContent = row.name;
    label.onclick = () => void player.preview (t, row.note);
    grid.appendChild (label);
    row.steps.forEach ((on, s) => {
      const b = document.createElement ('button');
      b.className = 'step' + (s % 4 === 0 ? ' beat' : '') + (on ? ' on' : '');
      const set = (value: boolean) => {
        if (row.steps[s] === value) return;
        row.steps[s] = value;
        b.classList.toggle ('on', value);
        if (value) void player.preview (t, row.note);
        changed (false);
      };
      b.onmousedown = (e) => { e.preventDefault(); remember(); paint = !row.steps[s]; set (paint); };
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
  const hint = document.createElement ('span');
  hint.className = 'dim'; hint.textContent = 'Clique cria nota, arraste move, borda direita estica, botão direito apaga.';
  title.append (grid, quant, hint);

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

let pianoGrid = 0.25, lastLength = 0.5, pianoPx = 48;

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

// ---------------------------------------------------------------- keys and animation

window.addEventListener ('keydown', (e) => {
  const tag = (e.target as HTMLElement).tagName;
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
  $ ('position').textContent = position (beat);
  $ ('play').classList.toggle ('on', player.playing);
  $ ('play').textContent = player.playing ? 'Pausar' : 'Play';
  $ ('loop').classList.toggle ('on', !!player.loop);
  if (beat !== lastBeat) {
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

window.addEventListener ('resize', () => { drawLanes(); drawPiano(); });
setProject (project);
requestAnimationFrame (frame);
