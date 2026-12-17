// The groove pool on a clip's "Groove" button and the piano roll's "Ferramentas" (humanise,
// transform, generate), the same menus as the app's.
import type { App } from './ui-context';
import type { MenuItem } from './ui-menu';
import type { MidiClip, Note, StepClip } from './project';
import { addGrooveToSong, allGrooves, commitMidiGroove, commitStepGroove, countGrooveUses, extractGroove, findGroove, grooveAmount } from './grooves';
import * as MT from './miditools';
import { describe as describeScale, isOn as isScaleOn } from './scales';

/** The groove of a clip, the song's amount, extracting and fixing a groove. */
export function grooveMenu (app: App, c: MidiClip | StepClip): MenuItem[] {
  const p = app.project();
  const uses = countGrooveUses (p);
  const current = c.groove;
  const pick = (id: string | undefined) => () => {
    app.remember();
    if (id) c.groove = id; else delete c.groove;
    app.changed();
    app.status (id ? `Groove: ${findGroove (p, id)?.name ?? id}` : 'Sem groove (reto)');
  };
  const swing16: MenuItem[] = [], swing8: MenuItem[] = [], styles: MenuItem[] = [], song: MenuItem[] = [];
  for (const g of allGrooves (p)) {
    const n = uses.get (g.id) ?? 0;
    const item: MenuItem = { label: g.name + (n ? `  · ${n} ${n === 1 ? 'clipe' : 'clipes'}` : ''), checked: g.id === current, run: pick (g.id) };
    (g.id.startsWith ('sw16') ? swing16 : g.id.startsWith ('sw8') ? swing8 : (p.grooves ?? []).includes (g) ? song : styles).push (item);
  }
  const now = grooveAmount (p);
  const items: MenuItem[] = [
    { header: true, label: 'Groove deste clipe (o jeito de tocar, sem mexer nas notas)' },
    { label: 'Nenhum (reto)', checked: !current, run: pick (undefined) },
    { label: 'Swing 1/16', sub: swing16 },
    { label: 'Swing 1/8', sub: swing8 },
    { label: 'Estilos', sub: styles },
  ];
  if (song.length) items.push ({ label: 'Tirados desta música', sub: song });
  items.push ({ separator: true, label: '' },
    { label: `Intensidade dos grooves (música inteira): ${Math.round (now * 100)}%`, sub: [0, 25, 50, 75, 100].map (pct => ({
      label: `${pct}%`, checked: Math.abs (now * 100 - pct) < 1, run: () => {
        app.remember();
        if (pct === 100) delete p.grooveAmount; else p.grooveAmount = pct / 100;
        app.changed();
      } })) });
  if (c.type === 'midi') {
    items.push ({ label: 'Tirar o groove deste clipe (para usar em outros)', disabled: c.notes.length < 4, run: () => {
      app.remember();
      const g = extractGroove (c, `Groove de ${c.name}`);
      addGrooveToSong (p, g);
      app.changed();
      app.status (`${g.name}: está em "Tirados desta música" no menu Groove`);
    } },
    { label: 'Fixar o groove nas notas (move as notas e aplica os acentos)', disabled: !current, run: () => {
      app.remember();
      commitMidiGroove (p, c);
      app.changed();
    } });
  } else {
    items.push ({ label: 'Aplicar os acentos do groove nos passos', disabled: !current, run: () => {
      app.remember();
      commitStepGroove (p, c);
      app.changed();
    } });
  }
  return items;
}

/** The Groove button's text: the clip's groove, when it has one. */
export function grooveLabel (app: App, c: MidiClip | StepClip): string {
  const g = findGroove (app.project(), c.groove);
  return g ? `Groove: ${g.name.replace (/ \(.*\)$/, '')}` : 'Groove';
}

/** The piano roll's tools, on every note of the clip. grid: the piano roll's grid in beats;
    selected: the note clicked last (the euclidean rhythm uses its pitch). */
export function toolsMenu (app: App, c: MidiClip, grid: number, selected: Note | null, select: (notes: Note[]) => void): MenuItem[] {
  const p = app.project();
  const scale = p.scale;
  const run = (fn: () => Note[] | void) => () => {
    app.remember();
    const made = fn();
    if (made && made.length) select (made);
    app.changed();
  };
  const pitchForRhythm = () => selected?.pitch ?? [...c.notes].sort ((a, b) => a.start - b.start)[0]?.pitch ?? 36;
  return [
    { header: true, label: 'Em todas as notas do clipe' },
    { label: 'Humanizar (tempo, força e tamanho)', sub: MT.humaniseLevels.map (l => ({
      label: l.name, run: run (() => MT.humanise (c, undefined, { ...l, seed: MT.newSeed() })) })) },
    { label: 'Velocity aleatória', sub: ([['Suave (70 a 100)', 70, 100], ['Médio (60 a 120)', 60, 120], ['Bem variado (30 a 127)', 30, 127]] as const).map (([name, lo, hi]) => ({
      label: name, run: run (() => MT.randomiseVelocity (c, undefined, lo, hi, MT.newSeed())) })) },
    { separator: true, label: '' },
    { label: 'Transformar', sub: [
      { label: 'Strum para cima (acordes como violão)', run: run (() => MT.strum (c, undefined, grid / 4, false)) },
      { label: 'Strum para baixo', run: run (() => MT.strum (c, undefined, grid / 4, true)) },
      { label: 'Flam (nota fantasma antes)', run: run (() => MT.flam (c, undefined, grid / 4)) },
      { label: 'Picotar (repetir cada nota)', sub: [2, 3, 4, 8].map (n => ({ label: `Em ${n}`, run: run (() => MT.chop (c, undefined, n)) })) },
      { label: 'Arpejar acordes (na grade)', sub: ([['Para cima', 'up'], ['Para baixo', 'down'], ['Sobe e desce', 'upDown']] as const).map (([name, order]) => ({
        label: name, run: run (() => MT.arpeggiate (c, undefined, grid, order)) })) },
      { separator: true, label: '' },
      { label: 'Tocar de trás para frente', run: run (() => MT.reverse (c)) },
      { label: 'Espelhar (melodia de cabeça para baixo)', run: run (() => MT.mirror (c, undefined, scale)) },
      { label: 'Legato (cada nota até a próxima)', run: run (() => MT.legato (c)) },
      { label: 'Variação (mexe em algumas notas)', sub: ([['Pouca', 0.3], ['Média', 0.6], ['Muita', 1]] as const).map (([name, amount]) => ({
        label: name, run: run (() => MT.vary (c, undefined, isScaleOn (scale) ? scale : { key: 0, scale: 0 }, amount, grid, MT.newSeed())) })) },
    ] },
    { label: 'Gerar ideias', sub: [
      { label: 'Ritmo euclidiano (na nota selecionada, na grade)', sub: MT.euclidRhythms.map (([pulses, steps, name]) => ({
        label: `${pulses} em ${steps}${name ? ` (${name})` : ''}`,
        run: run (() => MT.generateEuclid (c, pitchForRhythm(), pulses, steps, 0, grid, c.length, 100)) })) },
      { label: `Melodia na escala (${isScaleOn (scale) ? describeScale (scale) : 'C maior'})`, sub: ([['Calma', 0.35], ['Média', 0.6], ['Agitada', 0.85]] as const).map (([name, density]) => ({
        label: name, run: run (() => MT.generateMelody (c, { scale: isScaleOn (scale) ? scale : { key: 0, scale: 1 }, low: 60, high: 76,
                                                           stepBeats: Math.max (0.25, grid), density, lengthBeats: c.length, seed: MT.newSeed() })) })) },
      { separator: true, label: '' },
      { label: 'Gerar substitui as notas do clipe. Ctrl + Z desfaz; clique de novo para outra ideia', disabled: true },
    ] },
  ];
}
