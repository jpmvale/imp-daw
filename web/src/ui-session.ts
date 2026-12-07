// Session View: a grid of clip slots, one row per track (beside its header) and one column per
// scene. Clips loop when launched, on the next launch point; follow actions move on by themselves.
import type { App } from './ui-context';
import { el, select } from './ui-context';
import { Clip, Follow, Project, Track, newId, newMidiClip, newStepClip } from './project';
import { SlotState, describeFollow, followChoices, launchOptions, loopLength, sceneCount, slotClip } from './session';

const rulerH = 28, trackH = 64;
let cells: { track: Track; scene: number; el: HTMLElement; bar: HTMLElement | null }[] = [];
let sceneButtons: { scene: number; el: HTMLElement }[] = [];
let menu: HTMLElement | null = null;

export const isSlotClip = (p: Project, c: Clip) => p.tracks.some (t => Object.values (t.slots ?? {}).includes (c));

export function slotOf (p: Project, c: Clip): { track: Track; scene: number } | null {
  for (const t of p.tracks)
    for (const [k, v] of Object.entries (t.slots ?? {})) if (v === c) return { track: t, scene: Number (k) };
  return null;
}

function closeMenu() { menu?.remove(); menu = null; }
window.addEventListener ('mousedown', (e) => { if (menu && !menu.contains (e.target as Node)) closeMenu(); }, true);

function popup (x: number, y: number, items: [string, () => void][]) {
  closeMenu();
  menu = el ('div', { class: 'menu' });
  for (const [label, run] of items) {
    const b = el ('button', { text: label });
    b.onclick = () => { closeMenu(); run(); };
    menu.append (b);
  }
  menu.style.left = `${x}px`; menu.style.top = `${y}px`;
  document.body.append (menu);
}

/** A copy of a clip for a slot: starts at 0 and loops. */
export function clipForSlot (c: Clip): Clip {
  const copy = JSON.parse (JSON.stringify (c)) as Clip;
  copy.id = newId();
  copy.start = 0;
  if (copy.type === 'step') copy.length = copy.numSteps * copy.stepLength;
  return copy;
}

/** Copies a clip to the first free slot of its track (adding a scene if needed). */
export function copyToSession (p: Project, t: Track, c: Clip): number {
  const n = sceneCount (p);
  let scene = 0;
  while (scene < n && slotClip (t, scene)) ++scene;
  (t.slots ??= {})[scene] = clipForSlot (c);
  ensureScenes (p, scene + 1);
  return scene;
}

function ensureScenes (p: Project, n: number) {
  p.scenes ??= [];
  while (p.scenes.length < n) p.scenes.push ('');
  if (p.scenes.length < 8) while (p.scenes.length < 8) p.scenes.push ('');
}

/** Every clip of a scene into the arrangement at the end of the song, looped to the longest. */
function sceneToArrangement (p: Project, scene: number): number {
  let end = 0;
  for (const t of p.tracks) for (const c of t.clips) end = Math.max (end, c.start + c.length);
  const at = Math.ceil (end / 4) * 4;
  const clips = p.tracks.map (t => [t, slotClip (t, scene)] as const).filter (([, c]) => c);
  const len = Math.max (0, ...clips.map (([, c]) => loopLength (c!)));
  for (const [t, c] of clips) {
    const copy = JSON.parse (JSON.stringify (c)) as Clip;
    copy.id = newId(); copy.start = at; delete copy.follow;
    if (copy.type === 'midi') {
      // repeat the notes to fill the scene's length
      const loop = loopLength (c!), notes = copy.notes.filter (n => n.start < loop);
      copy.notes = [];
      for (let k = 0; k * loop < len; ++k) for (const n of notes) if (k * loop + n.start < len) copy.notes.push ({ ...n, start: k * loop + n.start });
    }
    copy.length = len;
    t.clips.push (copy);
  }
  return len;
}

export function renderSession (app: App, box: HTMLElement) {
  closeMenu();
  const p = app.project();
  ensureScenes (p, sceneCount (p));
  const scenes = p.scenes!.length;
  const player = app.player;
  cells = []; sceneButtons = [];
  box.innerHTML = '';
  box.style.gridTemplateColumns = `34px repeat(${scenes}, 132px) auto`;
  const edit = (f: () => void) => { app.remember(); f(); app.changed(); };

  // Scene row
  const stopAll = el ('button', { class: 'slot-stop', text: '■', title: 'Parar todos os clipes' });
  stopAll.onclick = () => player.stopAllSlots();
  box.append (el ('div', { class: 'scene corner' }, stopAll));
  for (let s = 0; s < scenes; ++s) {
    const name = p.scenes![s] || `Cena ${s + 1}`;
    const launch = el ('button', { class: 'launch', text: '▶', title: `Tocar a cena ${name}` });
    launch.onclick = () => void player.launchScene (s);
    const label = el ('span', { class: 'sname', text: name, title: 'Dois cliques para dar nome' });
    const head = el ('div', { class: 'scene' }, launch, label);
    head.ondblclick = () => { const n = prompt ('Nome da cena', p.scenes![s]); if (n !== null) edit (() => { p.scenes![s] = n; }); };
    head.oncontextmenu = (e) => {
      e.preventDefault();
      popup (e.clientX, e.clientY, [
        ['Copiar a cena para o arranjo', () => edit (() => { const len = sceneToArrangement (p, s); app.status (len ? `Cena copiada para o fim do arranjo (${len / 4} compassos)` : 'A cena está vazia'); })],
        ['Inserir cena antes', () => edit (() => { p.scenes!.splice (s, 0, ''); shiftSlots (p, s, 1); })],
        ['Apagar a cena', () => edit (() => { p.scenes!.splice (s, 1); shiftSlots (p, s, -1); })],
      ]);
    };
    sceneButtons.push ({ scene: s, el: head });
    box.append (head);
  }
  const tools = el ('div', { class: 'scene tools' });
  const addScene = el ('button', { text: '+ Cena' });
  addScene.onclick = () => edit (() => { p.scenes!.push (''); });
  const back = el ('button', { text: 'Voltar ao arranjo', title: 'Para os clipes e as faixas voltam a tocar o arranjo' });
  back.onclick = () => { player.backToArrangement(); app.changed (false); };
  tools.append (addScene, el ('span', { class: 'dim', text: 'Lançar em' }),
                select (launchOptions.map (o => [String (o.value), o.name]), String (p.launchQ ?? 1), v => edit (() => { if (Number (v) === 1) delete p.launchQ; else p.launchQ = Number (v); }),
                        'Os clipes começam no próximo ponto destes'), back);
  box.append (tools);

  // A row per track
  for (const t of p.tracks) {
    const stop = el ('button', { class: 'slot-stop', text: '■', title: 'Parar esta faixa' });
    stop.onclick = () => player.stopSlot (t);
    box.append (el ('div', { class: 'srow-start' }, t.kind === 'audio' ? '' : stop));
    for (let s = 0; s < scenes; ++s) {
      const c = slotClip (t, s);
      const cell = el ('div', { class: 'slot' + (c ? ' full' : '') + (c && c === app.selectedClip() ? ' selected' : '') });
      cell.style.setProperty ('--c', t.colour);
      let bar: HTMLElement | null = null;
      if (t.kind === 'audio') cell.classList.add ('off');
      else if (c) {
        const launch = el ('button', { class: 'launch', text: '▶', title: 'Tocar o clipe' });
        launch.onclick = (e) => { e.stopPropagation(); void player.launchSlot (t, s); };
        bar = el ('div', { class: 'progress' });
        const follow = describeFollow (c.follow);
        cell.append (launch, el ('div', { class: 'cname' }, el ('span', { text: c.name }), follow ? el ('small', { text: `↪ ${follow}` }) : ''), bar);
        cell.onclick = () => app.select (t, c);
        cell.draggable = true;
        cell.ondragstart = (e) => { e.dataTransfer!.setData ('text/imp-slot', JSON.stringify ({ track: t.id, scene: s })); e.dataTransfer!.effectAllowed = 'copyMove'; };
        cell.oncontextmenu = (e) => {
          e.preventDefault();
          popup (e.clientX, e.clientY, [
            ['Duplicar na cena de baixo', () => edit (() => { ensureScenes (p, s + 2); (t.slots ??= {})[s + 1] = clipForSlot (c); })],
            ['Copiar para o fim do arranjo', () => edit (() => {
              let end = 0; for (const x of t.clips) end = Math.max (end, x.start + x.length);
              const copy = clipForSlot (c); copy.start = Math.ceil (end / 4) * 4; delete copy.follow; t.clips.push (copy);
            })],
            ['Apagar', () => edit (() => { delete t.slots![s]; if (!Object.keys (t.slots!).length) delete t.slots; })],
          ]);
        };
      } else {
        cell.title = 'Dois cliques criam um clipe';
        cell.ondblclick = () => edit (() => {
          const clip = t.kind === 'drums' ? newStepClip (0, 1) : newMidiClip (0, 4);
          (t.slots ??= {})[s] = clip;
          app.select (t, clip);
        });
        cell.onclick = () => { if (player.session.isInSession (t) && player.playing) player.stopSlot (t); app.select (t, null); };
      }
      if (t.kind !== 'audio') {
        cell.ondragover = (e) => { if (e.dataTransfer?.types.includes ('text/imp-slot')) { e.preventDefault(); cell.classList.add ('drop'); } };
        cell.ondragleave = () => cell.classList.remove ('drop');
        cell.ondrop = (e) => {
          e.preventDefault();
          const from = JSON.parse (e.dataTransfer!.getData ('text/imp-slot')) as { track: string; scene: number };
          const ft = p.tracks.find (x => x.id === from.track);
          const fc = ft ? slotClip (ft, from.scene) : undefined;
          if (!ft || !fc || (ft === t && from.scene === s)) return;
          const fits = fc.type === 'midi' ? t.kind === 'instrument' : fc.type === 'step' ? t.kind === 'drums' : false;
          if (!fits) { app.status ('Esse clipe não toca nessa faixa'); return; }
          edit (() => {
            const copy = e.altKey ? clipForSlot (fc) : fc;
            if (!e.altKey) delete ft.slots![from.scene];
            (t.slots ??= {})[s] = copy;
          });
        };
      }
      cells.push ({ track: t, scene: s, el: cell, bar });
      box.append (cell);
    }
    box.append (el ('div', { class: 'srow-end' }));
  }
  box.style.gridTemplateRows = `${rulerH}px repeat(${p.tracks.length}, ${trackH}px)`;
}

function shiftSlots (p: Project, from: number, delta: number) {
  for (const t of p.tracks) {
    if (!t.slots) continue;
    const next: Record<number, Clip> = {};
    for (const [k, c] of Object.entries (t.slots)) {
      const i = Number (k);
      if (delta < 0 && i === from) continue;
      next[i >= from ? i + delta : i] = c;
    }
    t.slots = next;
    if (!Object.keys (next).length) delete t.slots;
  }
}

/** Lights the slots: playing, waiting for the launch point, stopping (call every frame). */
export function animateSession (app: App) {
  const player = app.player, beat = player.timelineBeat();
  const blink = Math.floor (performance.now() / 250) % 2 === 0;
  for (const c of cells) {
    const state: SlotState = player.session.slotState (c.track, c.scene);
    c.el.classList.toggle ('playing', state === 'playing' || state === 'stopping');
    c.el.classList.toggle ('queued', (state === 'queued' || state === 'stopping') && blink);
    if (c.bar) c.bar.style.width = state === 'playing' || state === 'stopping' ? `${player.session.progress (c.track, beat) * 100}%` : '0';
  }
  for (const s of sceneButtons)
    s.el.classList.toggle ('playing', app.project().tracks.some (t => player.session.playingScene (t) === s.scene && slotClip (t, s.scene)));
}

/** The follow action controls for a slot clip (in the editor's title). */
export function followControls (app: App, c: Clip): HTMLElement {
  const f: Follow = c.follow ?? { action: '', chance: 1, inLoops: true, amount: 1 };
  const box = el ('span', { class: 'follow' }, el ('span', { class: 'dim', text: 'Depois de' }));
  const set = (change: Partial<Follow>) => {
    app.remember();
    const next = { ...f, ...change };
    if (!next.action) delete c.follow; else c.follow = next;
    app.changed();
  };
  const amount = el ('input', { type: 'number', min: 0.25, step: 0.25, value: f.amount, class: 'num' }) as HTMLInputElement;
  amount.onchange = () => set ({ amount: Math.max (0.25, Number (amount.value) || 1) });
  box.append (amount, select ([['loops', 'voltas'], ['bars', 'compassos']], f.inLoops ? 'loops' : 'bars', v => set ({ inLoops: v === 'loops' })),
              select (followChoices.map (x => [x.id, x.name]), f.action, v => set ({ action: v }), 'O que fazer'));
  if (f.action) {
    const chance = el ('input', { type: 'number', min: 0, max: 100, step: 5, value: Math.round (f.chance * 100), class: 'num', title: 'Chance da primeira ação (%)' }) as HTMLInputElement;
    chance.onchange = () => set ({ chance: Math.max (0, Math.min (100, Number (chance.value))) / 100 });
    box.append (chance, el ('span', { class: 'dim', text: '% senão' }),
                select ([['', 'nada'], ...followChoices.filter (x => x.id).map (x => [x.id, x.name] as [string, string])], f.other ?? '', v => set ({ other: v || undefined, chance: v ? Math.min (f.chance, 0.7) : 1 }), 'Outra ação'));
  }
  return box;
}

export { slotClip };
