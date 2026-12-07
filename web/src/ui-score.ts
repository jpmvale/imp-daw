// The "Partitura" tab: the selected clip (or the whole track) as sheet music, like the app's
// NotationView. Click the staff to write a note with the chosen figure, drag a note to change
// it, arrows move it, Delete removes it. Downloads MusicXML (clip, track or the whole song) and
// prints. Uses the Bravura music font (SIL Open Font License), loaded when the tab opens.
import type { App } from './ui-context';
import { el, select } from './ui-context';
import type { Clip, MidiClip, Project, Track } from './project';
import { Clef, NNote, Part, Score, Value, beatsOf, build, describeKey, diatonicOf, keyFor, pitchOfDiatonic, spell, writeMusicXml } from './notation';
import { ScoreLayout } from './score-layout';
import { detect } from './scales';
import bravuraUrl from '../../resources/fonts/Bravura.otf?url';

let fontReady: Promise<void> | null = null;
function loadFont(): Promise<void> {
  fontReady ??= (async () => {
    try {
      const face = new FontFace ('Bravura', `url(${bravuraUrl})`);
      document.fonts.add (await face.load());
    } catch (err) { console.error ('Bravura', err); }
  })();
  return fontReady;
}

// ---------------------------------------------------------------- notes of clips and tracks

const eps = 1e-6;

/** Notes of a clip in its own beats; source = index in the clip's notes (MIDI clips only). */
export function notesOfClip (c: Clip): { notes: NNote[]; length: number } {
  if (c.type === 'midi')
    return { notes: c.notes.map ((n, i) => ({ start: n.start, length: n.length, pitch: n.pitch, velocity: n.velocity, source: i })).filter (n => n.start < c.length - eps),
             length: c.length };
  if (c.type === 'step') {
    const loop = c.numSteps * c.stepLength, notes: NNote[] = [];
    for (let k = 0; k * loop < c.length - eps; ++k)
      for (const r of c.rows)
        r.steps.forEach ((on, s) => {
          const b = k * loop + s * c.stepLength;
          if (on && b < c.length - eps) notes.push ({ start: b, length: c.stepLength, pitch: r.note, velocity: r.vel?.[s] ?? 127, source: -1 });
        });
    return { notes, length: c.length };
  }
  return { notes: [], length: c.length };
}

/** Every MIDI and step clip of a track in the arrangement, in song beats. */
export function notesOfTrack (t: Track): { notes: NNote[]; length: number } {
  const notes: NNote[] = [];
  let length = 0;
  for (const c of t.clips) {
    if (c.type === 'audio') continue;
    const n = notesOfClip (c);
    for (const x of n.notes) notes.push ({ ...x, start: x.start + c.start, length: Math.min (x.length, c.length - x.start), source: -1 });
    length = Math.max (length, c.start + c.length);
  }
  return { notes, length };
}

const keyOf = (p: Project, notes: NNote[]) => keyFor (p.scale ?? (notes.length ? detect (notes) : undefined));

/** Every instrument and drum track with notes, as parts of one score (MusicXML of the song). */
export function partsOfSong (p: Project, grid = 0.25): Part[] {
  const sources = p.tracks.filter (t => t.kind !== 'audio').map (t => ({ t, ...notesOfTrack (t) })).filter (s => s.notes.length);
  const songLength = Math.max (0, ...sources.map (s => s.length));
  const key = keyOf (p, sources.filter (s => s.t.kind !== 'drums').flatMap (s => s.notes));
  return sources.map (s => ({
    name: s.t.name,
    score: build (s.notes, songLength, { grid, bpm: p.bpm, key, clef: s.t.kind === 'drums' ? 'percussion' : 'automatic' }),
  }));
}

// ---------------------------------------------------------------- the tab

interface State { wholeTrack: boolean; clef: Clef; grid: number; value: Value; dot: boolean; zoom: number; selected: Set<number> }
const state: State = { wholeTrack: false, clef: 'automatic', grid: 0.25, value: 'quarter', dot: false, zoom: 1, selected: new Set() };

let current: { app: App; layout: ScoreLayout; track: Track; clip: Clip | null; editable: boolean; box: HTMLElement; svgBox: HTMLElement; playhead: HTMLElement } | null = null;
let lastClipId = '';

const figureGlyphs: [Value, string, string][] = [
  ['whole', '', 'Semibreve (4 tempos)'], ['half', '', 'Mínima (2 tempos)'], ['quarter', '', 'Semínima (1 tempo)'],
  ['eighth', '', 'Colcheia (1/2 tempo)'], ['sixteenth', '', 'Semicolcheia (1/4 de tempo)'],
];

function download (text: string, name: string) {
  const a = document.createElement ('a');
  a.href = URL.createObjectURL (new Blob ([text], { type: 'application/vnd.recordare.musicxml+xml' }));
  a.download = name;
  a.click();
  window.setTimeout (() => URL.revokeObjectURL (a.href), 5000);
}

const fileName = (s: string) => (s || 'partitura').replace (/[\\/:*?"<>|]/g, '_');

function scoreFor (app: App, t: Track, c: Clip | null): Score | null {
  const p = app.project();
  const src = state.wholeTrack || !c ? notesOfTrack (t) : notesOfClip (c);
  if (!src.notes.length && (state.wholeTrack || !c)) return null;
  const clef: Clef = state.clef !== 'automatic' ? state.clef : t.kind === 'drums' ? 'percussion' : 'automatic';
  const key = keyOf (p, t.kind === 'drums' ? [] : src.notes);
  return build (src.notes, Math.max (src.length, 4), {
    grid: state.grid, bpm: p.bpm, key, clef,
    title: state.wholeTrack || !c ? t.name : `${t.name} · ${c.name}`,
    subtitle: t.kind === 'drums' ? '' : describeKey (key),
  });
}

export function renderScore (app: App, body: HTMLElement) {
  const t = app.selectedTrack();
  const sel = app.selectedClip();
  const clip = sel && sel.type !== 'audio' && app.trackOf (sel) === t ? sel : null;
  if ((clip?.id ?? '') !== lastClipId) { state.selected.clear(); lastClipId = clip?.id ?? ''; }
  body.innerHTML = '';
  current = null;
  if (!t || t.kind === 'audio') { body.append (el ('div', { class: 'empty', text: 'Selecione um clipe MIDI ou uma faixa para ver a partitura.' })); return; }

  const editable = !state.wholeTrack && clip?.type === 'midi';
  const bar = el ('div', { class: 'score-bar' });
  bar.append (
    select ([['clip', 'Este clipe'], ['track', 'Faixa inteira']], state.wholeTrack || !clip ? 'track' : 'clip', v => { state.wholeTrack = v === 'track'; renderScore (app, body); }, 'O que mostrar'),
    select ([['automatic', 'Clave: automática'], ['treble', 'Clave de sol'], ['bass', 'Clave de fá'], ['piano', 'Piano (sol e fá)'], ['percussion', 'Bateria']], state.clef,
            v => { state.clef = v as Clef; renderScore (app, body); }, 'Clave'),
    select ([['0.5', 'Grade 1/8'], ['0.25', 'Grade 1/16'], ['0.125', 'Grade 1/32']], String (state.grid), v => { state.grid = Number (v); renderScore (app, body); }, 'As notas são arredondadas para esta grade'),
  );
  const figures = el ('span', { class: 'figures' });
  for (const [v, glyph, name] of figureGlyphs) {
    const b = el ('button', { class: 'fig' + (state.value === v ? ' on' : ''), text: glyph, title: `Escrever ${name.toLowerCase()}. Clique na pauta para pôr a nota` });
    b.disabled = !editable;
    b.onclick = () => { state.value = v; renderScore (app, body); };
    figures.append (b);
  }
  const dot = el ('button', { class: 'fig' + (state.dot ? ' on' : ''), text: '', title: 'Nota pontuada (mais metade)' });
  dot.disabled = !editable;
  dot.onclick = () => { state.dot = !state.dot; renderScore (app, body); };
  figures.append (dot);
  const zoomOut = el ('button', { text: '−', title: 'Menor' }), zoomIn = el ('button', { text: '+', title: 'Maior' });
  zoomOut.onclick = () => { state.zoom = Math.max (0.6, state.zoom / 1.15); renderScore (app, body); };
  zoomIn.onclick = () => { state.zoom = Math.min (2.2, state.zoom * 1.15); renderScore (app, body); };
  const xmlMenu = select ([['', 'MusicXML...'], ['this', state.wholeTrack || !clip ? 'MusicXML desta faixa' : 'MusicXML deste clipe'], ['song', 'MusicXML da música inteira']], '', v => {
    if (!v) return;
    const p = app.project();
    if (v === 'song') {
      const parts = partsOfSong (p, state.grid);
      if (!parts.length) { app.status ('Não há notas para exportar'); return; }
      download (writeMusicXml (parts, p.name), `${fileName (p.name)}.musicxml`);
    } else if (current) {
      download (writeMusicXml ([{ name: t.name, score: current.layout.score }], current.layout.score.title), `${fileName (current.layout.score.title)}.musicxml`);
    }
    renderScore (app, body);
  }, 'Baixar em MusicXML, que abre no MuseScore, Sibelius, Finale e Dorico');
  const print = el ('button', { text: 'Imprimir', title: 'Imprimir ou salvar em PDF' });
  print.onclick = () => printScore();
  const keyLabel = el ('span', { class: 'dim' });
  bar.append (figures, zoomOut, zoomIn, xmlMenu, print, keyLabel);
  body.append (bar);

  const box = el ('div', { class: 'score-scroll' });
  const svgBox = el ('div', { class: 'score-page' });
  const playhead = el ('div', { class: 'score-playhead' });
  box.append (svgBox);
  svgBox.append (playhead);
  const hint = el ('div', { class: 'score-hint dim', text: state.wholeTrack || !clip ? 'Faixa inteira: para ver, tocar e imprimir. Para editar, escolha "Este clipe".'
    : editable ? 'Clique na pauta para escrever. Arraste uma nota para mudar, setas mudam a nota (Shift: oitava, Alt: meio tom), Delete apaga.'
    : 'Clipe de bateria: edite os passos no Editor.' });
  body.append (box, hint);

  const score = scoreFor (app, t, clip);
  if (!score) { svgBox.append (el ('div', { class: 'empty', text: 'Esta faixa ainda não tem notas.' })); return; }
  keyLabel.textContent = score.clef === 'percussion' ? 'Bateria' : `Tom: ${describeKey (score.key)}`;
  void loadFont().then (() => {
    if (!body.isConnected) return;
    const width = Math.max (520, (box.clientWidth || 900) - 24);
    const layout = new ScoreLayout (score, { width, space: 8 * state.zoom, margin: 24, top: 16 });
    current = { app, layout, track: t, clip, editable, box, svgBox, playhead };
    drawSvg();
    hookMouse();
  });
}

function drawSvg() {
  if (!current) return;
  const { layout, svgBox, playhead } = current;
  svgBox.innerHTML = layout.toSvg (undefined, s => state.selected.has (s));
  svgBox.append (playhead);
}

/** The score as it is now after a change to the clip (keeps the scroll). */
function refresh (changedClip: boolean) {
  if (!current) return;
  const { app } = current;
  if (changedClip) app.changed (false);
  const scroll = current.box.scrollTop;
  const score = scoreFor (app, current.track, current.clip);
  if (!score) return;
  current.layout = new ScoreLayout (score, current.layout.options);
  drawSvg();
  current.box.scrollTop = scroll;
}

function hookMouse() {
  if (!current) return;
  const { svgBox } = current;
  let drag: { pitch: number } | null = null;
  const pos = (e: MouseEvent) => { const r = svgBox.getBoundingClientRect(); return { x: e.clientX - r.left, y: e.clientY - r.top }; };
  svgBox.onmousedown = (e) => {
    const cur = current;
    if (!cur || e.button !== 0) return;
    const { x, y } = pos (e);
    const hit = cur.layout.noteAt (x, y);
    const c = cur.clip as MidiClip | null;
    if (hit) {
      if (cur.editable && hit.source >= 0) {
        if (e.shiftKey) { if (state.selected.has (hit.source)) state.selected.delete (hit.source); else state.selected.add (hit.source); }
        else if (!state.selected.has (hit.source)) state.selected = new Set ([hit.source]);
        cur.app.remember();
        drag = { pitch: hit.pitch };
      }
      void cur.app.player.preview (cur.track, hit.pitch);
      drawSvg();
      return;
    }
    if (!e.shiftKey) state.selected.clear();
    if (cur.editable && c) {
      const place = cur.layout.placeAt (x, y);
      if (place) addNote (c, place.beat, place.pitch);
    }
    drawSvg();
  };
  svgBox.onmousemove = (e) => {
    const cur = current;
    if (!drag || !cur?.editable) return;
    const { x, y } = pos (e);
    const place = cur.layout.placeAt (x, y);
    if (!place || place.pitch === drag.pitch) return;
    const delta = place.pitch - drag.pitch;
    drag.pitch = place.pitch;
    const c = cur.clip as MidiClip;
    for (const i of state.selected) if (c.notes[i]) c.notes[i].pitch = Math.max (0, Math.min (127, c.notes[i].pitch + delta));
    void cur.app.player.preview (cur.track, place.pitch);
    refresh (true);
  };
  const end = () => { drag = null; };
  svgBox.onmouseup = end;
  svgBox.onmouseleave = end;
}

function addNote (c: MidiClip, beat: number, pitch: number) {
  const cur = current!;
  const same = c.notes.findIndex (n => n.pitch === pitch && Math.abs (n.start - beat) < state.grid * 0.5);
  if (same >= 0) { state.selected = new Set ([same]); void cur.app.player.preview (cur.track, pitch); return; }
  cur.app.remember();
  let length = beatsOf (state.value) * (state.dot ? 1.5 : 1);
  length = Math.min (length, Math.max (state.grid, c.length - beat));
  const velocity = c.notes.length ? c.notes[c.notes.length - 1].velocity : 100;
  c.notes.push ({ pitch, start: beat, length, velocity });
  state.selected = new Set ([c.notes.length - 1]);
  void cur.app.player.preview (cur.track, pitch);
  refresh (true);
}

/** Keys for the score (true when used): Delete, arrows. */
export function scoreKey (e: KeyboardEvent): boolean {
  const cur = current;
  if (!cur?.editable || !state.selected.size || !cur.clip || cur.clip.type !== 'midi') return false;
  const c = cur.clip;
  if (e.key === 'Delete' || e.key === 'Backspace') {
    cur.app.remember();
    c.notes = c.notes.filter ((_, i) => !state.selected.has (i));
    state.selected.clear();
    refresh (true);
    return true;
  }
  const vertical = e.key === 'ArrowUp' ? 1 : e.key === 'ArrowDown' ? -1 : 0;
  const horizontal = e.key === 'ArrowRight' ? 1 : e.key === 'ArrowLeft' ? -1 : 0;
  if (!vertical && !horizontal) return false;
  cur.app.remember();
  const key = cur.layout.score.key, drums = cur.layout.score.clef === 'percussion';
  let last = -1;
  for (const i of state.selected) {
    const n = c.notes[i];
    if (!n) continue;
    if (vertical) {
      if (e.shiftKey) n.pitch += 12 * vertical;
      else if (e.altKey || drums) n.pitch += vertical;
      else n.pitch = pitchOfDiatonic (diatonicOf (spell (n.pitch, key)) + vertical, key);
      n.pitch = Math.max (0, Math.min (127, n.pitch));
      last = n.pitch;
    }
    if (horizontal) n.start = Math.max (0, Math.min (c.length - state.grid, n.start + horizontal * state.grid));
  }
  if (last >= 0) void cur.app.player.preview (cur.track, last);
  refresh (true);
  return true;
}

/** Moves the playhead (beat inside the score, or -1). */
export function animateScore (beat: number) {
  const cur = current;
  if (!cur) return;
  const pt = beat >= 0 ? cur.layout.pointForBeat (beat) : null;
  if (!pt) { cur.playhead.style.display = 'none'; return; }
  const sys = cur.layout.systems[pt.system];
  cur.playhead.style.display = 'block';
  cur.playhead.style.left = `${pt.x}px`;
  cur.playhead.style.top = `${sys.staffTop[0] - cur.layout.sp}px`;
  cur.playhead.style.height = `${(sys.staffTop[sys.staffTop[1] ? 1 : 0] + 5 * cur.layout.sp) - (sys.staffTop[0] - cur.layout.sp)}px`;
}

/** Whether the score shows the whole track (song beats) or one clip (its own beats). */
export const scoreShowsTrack = () => !!current && (state.wholeTrack || !current.clip);

/** Prints the score on A4 pages (the browser can also save it as PDF). */
function printScore() {
  if (!current) return;
  const score = current.layout.score;
  const pageW = 1240, pageH = 1754, top = pageH * 0.05, bottomMargin = pageH * 0.07;
  const layout = new ScoreLayout (score, { width: pageW, space: pageW / 118, margin: pageW * 0.08, top, justifyLast: false });
  const svg = layout.toSvg ({ paper: '#fff', ink: '#000', faint: '#666', selected: '#000' });
  const inner = svg.replace (/^<svg[^>]*>/, '').replace (/<\/svg>$/, '');
  // Pages: the lines flow from page to page (the first keeps the title)
  const pages: [number, number][] = [];
  let first = 0, pageTop = 0;
  layout.systems.forEach ((s, i) => {
    if (i > first && s.bottom - pageTop > pageH - bottomMargin) { pages.push ([first, i - 1]); first = i; pageTop = s.top - top; }
  });
  pages.push ([first, layout.systems.length - 1]);
  const box = document.getElementById ('scorePrint') ?? document.body.appendChild (el ('div', { id: 'scorePrint' }));
  box.innerHTML = pages.map (([a, b], i) => {
    const y0 = i === 0 ? 0 : layout.systems[a].top - top, y1 = layout.systems[b].bottom + 2;
    return `<svg class="score-print-page" xmlns="http://www.w3.org/2000/svg" viewBox="0 ${y0} ${pageW} ${pageH}">`
         + `<defs><clipPath id="page${i}"><rect x="0" y="${y0}" width="${pageW}" height="${y1 - y0}"/></clipPath></defs>`
         + `<rect x="0" y="${y0}" width="${pageW}" height="${pageH}" fill="#fff"/><g clip-path="url(#page${i})">${inner}</g>`
         + (pages.length > 1 ? `<text x="${pageW / 2}" y="${y0 + pageH - bottomMargin * 0.5}" font-size="${pageW / 118 * 1.4}" text-anchor="middle" font-family="system-ui">${i + 1} / ${pages.length}</text>` : '')
         + '</svg>';
  }).join ('');
  document.body.classList.add ('printing-score');
  const done = () => { document.body.classList.remove ('printing-score'); window.removeEventListener ('afterprint', done); };
  window.addEventListener ('afterprint', done);
  window.setTimeout (() => window.print(), 50);
}
