// The step sequencer's pads, as in the app: each row's name opens its pad's menu (sound, volume,
// pan, tuning, choke group, whole sound or gated, remove), a sound file dropped on a row goes on
// its pad, and "+ Linha com som" adds a row with a sound of your own.
import type { App } from './ui-context';
import { el } from './ui-context';
import { MenuItem, showMenu } from './ui-menu';
import { Pad, StepClip, StepRow, Track, drumRows, kitSound, kitSoundSource, padFor } from './project';
import { addPad, changeKit, kitSoundName, removePad, setPadSound, setPadValue } from './drumpads';
import { kitName, kits } from './catalog';
import { isMissing, loadAudio } from './audio';
import { chooseAudioFiles, isSoundFile, storeSoundFile } from './ui-audio';
import { JuceRandom, newSeed } from './miditools';

const describePad = (pad: Pad | undefined) => {
  if (!pad) return 'Sem som: escolha um no menu (...) ou arraste um arquivo de áudio para cá';
  const bits: string[] = [];
  if (pad.gain) bits.push (`${pad.gain > 0 ? '+' : ''}${pad.gain} dB`);
  if (pad.pan) bits.push (`pan ${pad.pan > 0 ? 'direita' : 'esquerda'} ${Math.round (Math.abs (pad.pan) * 100)}%`);
  if (pad.tune) bits.push (`${pad.tune > 0 ? '+' : ''}${pad.tune} st`);
  if (pad.choke) bits.push (`grupo de choke ${pad.choke}`);
  if (pad.gated) bits.push ('para no fim do passo');
  return `Clique para ouvir. ${bits.length ? bits.join (', ') + '. ' : ''}Arraste um arquivo de áudio para trocar o som.`;
};

/** A sound file from the computer on a pad (a new row when note < 0). */
async function loadPadFile (app: App, t: Track, note: number, f: File) {
  const stored = await storeSoundFile (f);
  if (!stored) { alert (`O navegador não conseguiu ler ${f.name}`); return; }
  await loadAudio (stored.name);
  app.remember();
  const n = note >= 0 ? note : addPad (t, stored.name, stored.stem);
  if (note >= 0) setPadSound (t, note, stored.name, stored.stem);
  app.changed();
  if (n >= 0) void app.player.preview (t, n, 96);
  app.status (note >= 0 ? `${stored.stem} no pad` : `Linha nova com ${stored.stem}`);
}

function padMenu (app: App, t: Track, c: StepClip, row: StepRow): MenuItem[] {
  const pad = padFor (t, row.note);
  const note = row.note;
  const change = (fn: () => void) => () => { app.remember(); fn(); app.changed(); void app.player.preview (t, note, 96); };
  const ownKit = t.kit ?? 'eletronico';
  const sound: MenuItem[] = [
    { label: 'Arquivo do computador...', run: () => chooseAudioFiles (files => { const f = files.find (isSoundFile); if (f) void loadPadFile (app, t, note, f); }) },
    { label: `Som do kit da faixa (${kitName (ownKit)})`, checked: !!pad && !pad.sample, disabled: !kitSoundSource (ownKit, note),
      run: change (() => setPadSound (t, note, undefined, kitSoundName (note))) },
    { separator: true, label: '' },
    ...kits.map (k => ({ label: `Kit ${k.name}`, sub: drumRows.map (r => {
      const src = kitSoundSource (k.id, r.note)!;
      const isThis = pad && (pad.sample ?? kitSoundSource (ownKit, note)) === src;
      return { label: r.name, checked: !!isThis, run: change (() => setPadSound (t, note, src, k.id === ownKit ? r.name : `${r.name} (${k.name})`)) };
    }) })),
  ];
  const items: MenuItem[] = [
    { header: true, label: row.name },
    { label: 'Ouvir', run: () => void app.player.preview (t, note, 96) },
    { label: 'Trocar som', sub: sound },
    { separator: true, label: '' },
  ];
  if (pad) {
    const gain = pad.gain ?? 0, pan = pad.pan ?? 0, tune = pad.tune ?? 0, choke = pad.choke ?? 0;
    items.push (
      { label: `Volume (${Math.round (gain)} dB)`, sub: [6, 3, 0, -3, -6, -9, -12, -18].map (db => (
        { label: `${db > 0 ? '+' : ''}${db} dB`, checked: Math.abs (gain - db) < 0.1, run: change (() => setPadValue (t, note, 'gain', db)) })) },
      { label: 'Pan', sub: ([[-1, 'Esquerda'], [-0.5, 'Meio esquerda'], [0, 'Centro'], [0.5, 'Meio direita'], [1, 'Direita']] as const).map (([v, name]) => (
        { label: name, checked: Math.abs (pan - v) < 0.05, run: change (() => setPadValue (t, note, 'pan', v)) })) },
      { label: `Afinação${tune ? ` (${tune > 0 ? '+' : ''}${tune})` : ''}`, sub: [12, 7, 5, 3, 2, 1, 0, -1, -2, -3, -5, -7, -12].map (st => (
        { label: `${st > 0 ? '+' : ''}${st} ${Math.abs (st) === 1 ? 'semitom' : 'semitons'}`, checked: tune === st, run: change (() => setPadValue (t, note, 'tune', st)) })) },
      { label: `Grupo de choke${choke ? ` (${choke})` : ''}`, sub: [
        { label: 'Nenhum', checked: choke === 0, run: change (() => setPadValue (t, note, 'choke', 0)) },
        ...[1, 2, 3, 4].map (g => ({ label: `Grupo ${g}`, checked: choke === g, run: change (() => setPadValue (t, note, 'choke', g)) })),
        { separator: true, label: '' },
        { label: 'Um som do grupo corta os outros: o chimbal fechado corta o aberto', disabled: true },
      ] },
      { label: 'Tocar o som inteiro', checked: !pad.gated, run: change (() => setPadValue (t, note, 'gated', !pad.gated)) },
    );
  }
  items.push ({ separator: true, label: '' },
    { label: 'Remover linha', disabled: c.rows.length <= 1, run: () => { app.remember(); removePad (t, note); app.changed(); } });
  return items;
}

/** A step row's name: click to hear it, "..." for its pad's menu, drop a sound file to swap the sound. */
export function padLabel (app: App, t: Track, c: StepClip, row: StepRow): HTMLElement {
  const pad = padFor (t, row.note);
  const label = el ('div', { class: 'label' });
  const name = el ('span', { class: 'pname', text: row.name, title: describePad (pad) });
  name.onclick = () => void app.player.preview (t, row.note, 96);
  label.append (name);
  if (pad?.choke) label.append (el ('span', { class: 'choke', text: `C${pad.choke}`, title: `Grupo de choke ${pad.choke}` }));
  const more = el ('button', { class: 'more', text: '...', title: 'Som, volume, pan, afinação e choke deste pad' });
  more.onclick = (e) => {
    e.stopPropagation();
    const r = more.getBoundingClientRect();
    showMenu (r.left, r.bottom + 2, padMenu (app, t, c, row));
  };
  label.oncontextmenu = (e) => { e.preventDefault(); showMenu (e.clientX, e.clientY, padMenu (app, t, c, row)); };
  label.append (more);
  if (!pad || (pad.sample && !kitSound (pad.sample) && isMissing (pad.sample))) {
    label.classList.add ('missing');
    if (pad?.sample) name.title = `Falta o arquivo ${pad.sample}. ${name.title}`;
  }
  label.ondragover = (e) => { if (e.dataTransfer?.types.includes ('Files')) { e.preventDefault(); label.classList.add ('drop'); } };
  label.ondragleave = () => label.classList.remove ('drop');
  label.ondrop = (e) => {
    e.preventDefault(); e.stopPropagation();
    label.classList.remove ('drop');
    const f = [...(e.dataTransfer?.files ?? [])].find (isSoundFile);
    if (f) void loadPadFile (app, t, row.note, f);
  };
  return label;
}

/** "+ Linha com som": a new row (on every pattern of the track) with a sound file. */
export function addPadButton (app: App, t: Track): HTMLButtonElement {
  const b = el ('button', { text: '+ Linha com som', title: 'Uma linha nova com um som seu (WAV, MP3...): ela entra em todos os padrões da faixa' });
  b.onclick = () => chooseAudioFiles (files => { const f = files.find (isSoundFile); if (f) void loadPadFile (app, t, -1, f); });
  return b;
}

/** A sound file dropped below the rows: a new row with it. */
export function dropNewPad (app: App, t: Track, files: File[]) {
  const f = files.find (isSoundFile);
  if (f) void loadPadFile (app, t, -1, f);
}

/** "Humanizar" on a pattern: every step's strength moves a little up or down (as the app does). */
export function humanisePattern (app: App, c: StepClip) {
  app.remember();
  const r = new JuceRandom (newSeed());
  for (const row of c.rows)
    row.steps.forEach ((on, s) => {
      if (!on) return;
      row.vel ??= new Array (c.numSteps).fill (127);
      row.vel[s] = Math.max (1, Math.min (127, (row.vel[s] ?? 127) + r.nextInt (25) - 12));
    });
  app.changed();
}

/** The track's kit: sounds from the kits follow it, the user's own sounds stay (as in the app). */
export function setTrackKit (app: App, t: Track, kit: string) {
  app.remember();
  changeKit (t, kit);
  app.changed();
}

