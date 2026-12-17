// The "Efeitos" tab: the selected track's effect chain, as in the app's device chain. The app's
// Fase 3 effects play here with the same knobs and texts; the app's other effects show as cards
// that the LITE keeps (and sends back to the app in the file) but doesn't play.
import type { App } from './ui-context';
import { el, select } from './ui-context';
import { MenuItem, menuButton } from './ui-menu';
import type { Track } from './project';
import { newId } from './project';
import { Effect, effectName, formatParam, fromProportion, fxParams, isLiteEffect, liteEffects, newEffect, roomNames, toProportion } from './fx';
import { slider } from './ui-device';
import { isMissing, loadAudio } from './audio';
import { chooseAudioFiles, isSoundFile, storeSoundFile } from './ui-audio';
import { irPending } from './fx-graph';

const baseName = (s: string) => s.split (/[\\/]/).pop() ?? s;

/** The "+ Efeito" menu: the app's submenus, with the effects the LITE plays. */
export function addEffectItems (onPick: (type: string) => void): MenuItem[] {
  const categories = [...new Set (liteEffects.map (e => e.category))];
  return categories.map (c => ({ label: c, sub: liteEffects.filter (e => e.category === c).map (e => ({ label: e.name, run: () => onPick (e.type) })) }));
}

export function addEffect (t: Track, type: string): Effect {
  const e = newEffect (type, newId());
  (t.effects ??= []).push (e);
  return e;
}

/** A track that goes away: vocoders that listened to it go back to their own carrier. */
export function forgetSidechains (tracks: Track[], gone: string) {
  for (const t of tracks) for (const e of t.effects ?? []) if (e.sidechain === gone) delete e.sidechain;
}

export function renderEffects (app: App, body: HTMLElement) {
  body.innerHTML = '';
  const t = app.selectedTrack();
  if (!t) { body.append (el ('div', { class: 'empty', text: 'Selecione uma faixa.' })); return; }
  const redraw = () => renderEffects (app, body);
  const edit = (f: () => void) => { app.remember(); f(); app.changed (false); redraw(); };
  const wrap = el ('div', { class: 'device' });
  body.append (wrap);

  const head = el ('div', { class: 'dev-row' }, el ('b', { text: t.name }), el ('span', { class: 'dim', text: 'Efeitos' }));
  head.append (menuButton ('+ Efeito', 'Os efeitos do Imp, os mesmos do app', () => addEffectItems (type => edit (() => addEffect (t, type)))));
  wrap.append (head);

  const effects = t.effects ?? [];
  if (!effects.length)
    wrap.append (el ('p', { class: 'dim', text: 'Nenhum efeito nesta faixa. Os efeitos da LITE são os do app (Multibanda (OTT), Transientes, Lo-fi, Auto-filtro, Auto-pan e tremolo, Utilidade, Reverb de convolução e Vocoder): soam igual e vão e voltam no arquivo.' }));
  const appOnly = effects.filter (e => e.raw);
  if (appOnly.length)
    wrap.append (el ('p', { class: 'dim', text: `${appOnly.length === 1 ? 'Um efeito só toca' : `${appOnly.length} efeitos só tocam`} no app: a LITE guarda e devolve ao app no arquivo, mas não toca.` }));

  const list = el ('div', { class: 'fxlist' });
  effects.forEach ((e, i) => list.append (effectCard (app, t, e, i, edit)));
  wrap.append (list);
}

function effectCard (app: App, t: Track, e: Effect, index: number, edit: (f: () => void) => void): HTMLElement {
  const effects = t.effects!;
  const card = el ('div', { class: 'fx' + (e.on ? '' : ' off') + (e.raw ? ' raw' : '') });
  const top = el ('div', { class: 'fxhead' });
  const power = el ('input', { type: 'checkbox', title: e.raw ? 'Ligado no app' : 'Ligar ou desligar' }) as HTMLInputElement;
  power.checked = e.on;
  power.disabled = !!e.raw;
  power.onchange = () => edit (() => { e.on = power.checked; });
  top.append (power, el ('b', { text: effectName (e) }));
  if (e.raw) top.append (el ('span', { class: 'dim', text: e.pre ? 'só no app (antes do instrumento)' : 'só no app' }));
  const move = (to: number) => edit (() => { effects.splice (index, 1); effects.splice (to, 0, e); });
  const left = el ('button', { text: '◀', title: 'Antes na cadeia' }) as HTMLButtonElement;
  const right = el ('button', { text: '▶', title: 'Depois na cadeia' }) as HTMLButtonElement;
  left.disabled = !!e.pre || index === 0 || !!effects[index - 1]?.pre;
  right.disabled = !!e.pre || index === effects.length - 1;
  left.onclick = () => move (index - 1);
  right.onclick = () => move (index + 1);
  const remove = el ('button', { text: '✕', title: 'Tirar o efeito' });
  remove.onclick = () => edit (() => { effects.splice (index, 1); if (!effects.length) delete t.effects; });
  top.append (el ('span', { class: 'grow' }), left, right, remove);
  card.append (top);
  if (e.raw || !isLiteEffect (e.type)) return card;

  // Choices first (type, rhythm, shape, room...), then the knobs
  const choices = el ('div', { class: 'dev-row' });
  const knobs = el ('div', { class: 'knobs' });
  for (const d of fxParams[e.type] ?? []) {
    const v = e.p[d.id];
    if (d.choices) {
      choices.append (el ('span', { class: 'dim', text: d.name }),
                      select (d.choices.map ((c, i) => [String (d.min + i), c]), String (Math.round (v)), x => edit (() => { e.p[d.id] = Number (x); }), d.name));
      continue;
    }
    const k = slider (d.name, toProportion (d, v), formatParam (d, v), n => {
      e.p[d.id] = fromProportion (d, n);
      app.persist();
      return formatParam (d, e.p[d.id]);
    });
    k.input.onpointerdown = () => app.remember();
    k.input.ondblclick = () => edit (() => { e.p[d.id] = newEffect (e.type, '').p[d.id]; });
    knobs.append (k.wrap);
  }
  if (e.type === 'impConvolution') choices.prepend (...roomChoice (app, e, edit));
  if (e.type === 'impVocoder') choices.append (...carrierTrack (app, t, e, edit));
  if (choices.childElementCount) card.append (choices);
  card.append (knobs);
  return card;
}

/** The convolution reverb's space: a built-in room or an IR file. */
function roomChoice (app: App, e: Effect, edit: (f: () => void) => void): HTMLElement[] {
  const options: [string, string][] = roomNames.map ((n, i) => [String (i), n]);
  const file = e.room === -1 && e.irFile ? e.irFile : null;
  if (file) options.push (['-1', `Arquivo: ${baseName (file).replace (/ \([a-z0-9]{4}\)(?=\.[^.]+$)/, '')}`]);
  options.push (['file', 'Arquivo de IR...']);
  const s = select (options, String (file ? -1 : e.room ?? 2), v => {
    if (v !== 'file') { edit (() => { e.room = Number (v); if (e.room >= 0) delete e.irFile; }); return; }
    s.value = String (file ? -1 : e.room ?? 2);
    chooseAudioFiles (files => {
      const f = files.find (isSoundFile);
      if (!f) return;
      void storeSoundFile (f).then (async stored => {
        if (!stored) { alert (`O navegador não conseguiu ler ${f.name}`); return; }
        await loadAudio (stored.name);
        edit (() => { e.room = -1; e.irFile = stored.name; });
        app.status (`Reverb com a resposta de ${stored.stem}`);
      });
    });
  }, 'Espaço: uma sala do Imp ou um arquivo de resposta ao impulso (IR)');
  const out: HTMLElement[] = [el ('span', { class: 'dim', text: 'Espaço' }), s];
  if (file && isMissing (file)) out.push (el ('span', { class: 'missing', text: 'arquivo não encontrado: toca a Sala' }));
  else if (irPending (e)) out.push (el ('span', { class: 'dim', text: 'carregando...' }));
  return out;
}

/** The vocoder's carrier track (the sidechain). */
function carrierTrack (app: App, t: Track, e: Effect, edit: (f: () => void) => void): HTMLElement[] {
  const others = app.project().tracks.filter (o => o !== t);
  const options: [string, string][] = [['', 'Nenhuma'], ...others.map (o => [o.id, o.name] as [string, string])];
  return [el ('span', { class: 'dim', text: 'Faixa' }), select (options, e.sidechain ?? '', v => edit (() => {
    if (v) { e.sidechain = v; e.p.carrier = 0; } else { delete e.sidechain; if (e.p.carrier === 0) e.p.carrier = 1; }
  }), 'A faixa que fala pela voz (portadora): um synth tocando acordes, por exemplo')];
}
