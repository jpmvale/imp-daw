// The "Instrumento" tab: what the selected track plays (a synth preset, an Imp instrument, the
// app's Wavetable or Granular synth, or layers of them in a rack), its macros and its LFOs.
import type { App } from './ui-context';
import { changeKit } from './drumpads';
import { el, noteName, select } from './ui-context';
import type { Layer, Rack, Track } from './project';
import { presetNames } from './sound';
import { categories, instruments, kits } from './catalog';
import { ParamDef, SynthSettings, SynthType, filterNames, formatParam, fromNormalised, granularSources, paramsOf, presetsOf,
         synthFromPreset, synthTypeName, toNormalised, wavetables } from './synths';
import { describeSource, describeTarget, formatTarget, layerRemoved, lfoValue, newLfo, rateNames, removeLfo, setLink,
         syncNames, targetsOf, waveNames } from './modulation';

type SoundHolder = { preset?: string; instrument?: string; synth?: SynthSettings };

/** The choices of a sound list: synth presets, Imp instruments, Wavetable and Granular presets (and layers, for tracks). */
export function soundOptions (withRack: boolean): { group: string; items: [string, string][] }[] {
  const groups: { group: string; items: [string, string][] }[] = [];
  for (const c of categories) groups.push ({ group: c, items: instruments.filter (i => i.category === c).map (i => [`inst:${i.id}`, i.name]) });
  groups.push ({ group: 'Sintetizador', items: presetNames.map (n => [`preset:${n}`, n]) });
  for (const type of ['wavetable', 'granular'] as const)
    groups.push ({ group: `${synthTypeName (type)} (do Imp)`, items: presetsOf (type).map ((p, i) => [`${type === 'wavetable' ? 'wt' : 'gr'}:${i}`, `${p.name}`]) });
  if (withRack) groups.push ({ group: 'Camadas', items: [['rack:layers', 'Camadas (sons juntos)'], ['rack:split', 'Divisão de teclado']] });
  return groups;
}

/** The option value that shows what a holder plays. */
export function soundValue (s: SoundHolder, rack?: Rack): string {
  if (rack?.layers.length) return 'rack:current';
  if (s.synth) {
    const i = presetsOf (s.synth.type).findIndex (p => p.name === s.synth!.preset);
    return i >= 0 ? `${s.synth.type === 'wavetable' ? 'wt' : 'gr'}:${i}` : 'synth:current';
  }
  return s.instrument ? `inst:${s.instrument}` : `preset:${s.preset ?? 'Pad suave'}`;
}

/** Sets what a holder plays from an option value. False for the rack choices (the caller makes the rack). */
export function applySound (s: SoundHolder, value: string): boolean {
  const i = value.indexOf (':'), kind = value.slice (0, i), v = value.slice (i + 1);
  if (kind === 'rack') return false;
  if (kind === 'synth') return true;   // the synth as it is (made or changed in the app)
  delete s.instrument; delete s.synth;
  if (kind === 'inst') s.instrument = v;
  else if (kind === 'preset') s.preset = v;
  else s.synth = synthFromPreset (kind === 'wt' ? 'wavetable' : 'granular', Number (v));
  return true;
}

export function soundSelect (s: SoundHolder, withRack: boolean, rack: Rack | undefined, onChange: (value: string) => void): HTMLSelectElement {
  const sel = el ('select', { class: 'sound', title: 'Som' });
  const current = soundValue (s, rack);
  if (current === 'rack:current') sel.add (new Option (`Camadas: ${rack!.name}`, current, false, true));
  if (current === 'synth:current') sel.add (new Option (`${synthTypeName (s.synth!.type)}: ${s.synth!.preset || 'ajustado'}`, current, false, true));
  for (const g of soundOptions (withRack)) {
    const og = el ('optgroup');
    og.label = g.group;
    for (const [v, label] of g.items) og.appendChild (new Option (label, v, false, v === current));
    sel.appendChild (og);
  }
  sel.onclick = (e) => e.stopPropagation();
  sel.onchange = () => onChange (sel.value);
  return sel;
}

/** A rack from the track's current sound: the same sound twice (layers) or split at middle C. */
export function makeRack (t: Track, kind: 'layers' | 'split'): Rack {
  const base: Layer = { name: 'Camada 1', low: 0, high: 127, volume: 1, pan: 0 };
  if (t.synth) base.synth = JSON.parse (JSON.stringify (t.synth)); else if (t.instrument) base.instrument = t.instrument; else base.preset = t.preset || 'Pad suave';
  if (kind === 'split')
    return { name: 'Divisão de teclado', macros: new Array (8).fill (0), layers: [
      { ...base, name: 'Mão direita', low: 60, high: 127 },
      { name: 'Mão esquerda', instrument: 'baixo', low: 0, high: 59, volume: 1, pan: 0 },
    ] };
  return { name: 'Camadas', macros: new Array (8).fill (0), layers: [
    base, { name: 'Camada 2', preset: 'Pad suave', low: 0, high: 127, volume: 0.7, pan: 0 },
  ] };
}

// ---------------------------------------------------------------- knobs

const gainDb = (g: number) => (g > 0 ? 20 * Math.log10 (g) : -100);

export function slider (label: string, n: number, text: string, onInput: (n: number) => string, opts: { modulated?: boolean; title?: string } = {}) {
  const input = el ('input', { type: 'range', min: 0, max: 1, step: 0.001 }) as HTMLInputElement;
  input.value = String (n);
  const value = el ('span', { class: 'value', text });
  const wrap = el ('label', { class: 'knob' + (opts.modulated ? ' mod' : ''), title: opts.title ?? '' }, el ('span', { class: 'kl', text: label }), input, value);
  input.oninput = () => { value.textContent = onInput (Number (input.value)); };
  input.onclick = (e) => e.stopPropagation();
  return { wrap, input };
}

// ---------------------------------------------------------------- the panel

let openLayer = -1;
let lfoMeters: { lfo: Track['lfos'] extends (infer L)[] | undefined ? L : never; bar: HTMLElement }[] = [];

export function renderDevice (app: App, body: HTMLElement) {
  lfoMeters = [];
  body.innerHTML = '';
  const t = app.selectedTrack();
  if (!t) { body.append (el ('div', { class: 'empty', text: 'Selecione uma faixa.' })); return; }
  if (t.kind === 'audio') { body.append (el ('div', { class: 'empty', text: 'Faixas de áudio (voz) ficam no app completo.' })); return; }
  const modulated = new Set ((t.links ?? []).map (l => l.target));
  const edit = (f: () => void, redraw = true) => { app.remember(); f(); app.changed (false); if (redraw) renderDevice (app, body); };
  const wrap = el ('div', { class: 'device' });
  body.append (wrap);

  // What the track plays
  const head = el ('div', { class: 'dev-row' }, el ('b', { text: t.name }));
  if (t.kind === 'drums') {
    head.append (select (kits.map (k => [k.id, `Kit ${k.name}`]), t.kit ?? 'eletronico', v => edit (() => changeKit (t, v)), 'Kit de bateria'));
  } else {
    head.append (el ('span', { class: 'dim', text: 'Som' }), soundSelect (t, true, t.rack, v => edit (() => {
      if (v.startsWith ('rack:')) { if (v !== 'rack:current') t.rack = makeRack (t, v === 'rack:split' ? 'split' : 'layers'); }
      else { applySound (t, v); delete t.rack; if (t.links) { t.links = t.links.filter (l => !l.target.startsWith ('layer.') && !l.source.startsWith ('macro:')); if (!t.links.length) delete t.links; } }
      void app.player.preview (t, 60);
    })));
    if (t.rack) head.append (el ('button', { text: 'Tirar as camadas', title: 'Volta a tocar só a primeira camada' }));
    const unrack = head.querySelector ('button');
    if (unrack) unrack.onclick = () => edit (() => {
      const first = t.rack!.layers[0];
      delete t.rack;
      delete t.synth; delete t.instrument;
      if (first?.synth) t.synth = first.synth; else if (first?.instrument) t.instrument = first.instrument; else t.preset = first?.preset ?? t.preset;
      if (t.links) { t.links = t.links.filter (l => !l.target.startsWith ('layer.') && !l.source.startsWith ('macro:')); if (!t.links.length) delete t.links; }
    });
  }
  wrap.append (head);

  if (t.kind === 'instrument') {
    if (t.rack) wrap.append (rackEditor (app, t, t.rack, modulated, body));
    else if (t.synth) wrap.append (synthEditor (app, t, t.synth, 'synth.', modulated, () => renderDevice (app, body)));
    else wrap.append (el ('p', { class: 'dim', text: t.instrument ? 'Instrumento do Imp (amostras feitas no navegador). Para mais controle, escolha um Wavetable ou Granular, ou monte camadas.'
                                                                 : 'Sintetizador simples (os presets do 4OSC do app). Wavetable e Granular são os sintetizadores do Imp; Camadas junta ou divide sons.' }));
  }
  wrap.append (lfoSection (app, t, body));
}

/** Moves the LFO meters (call every frame). */
export function animateDevice (beat: number, seconds: number, bpm: number) {
  for (const m of lfoMeters) {
    const v = lfoValue (m.lfo, beat, seconds, seconds, bpm);
    const x = m.lfo.bipolar ? (v + 1) / 2 : v;
    m.bar.style.left = `${Math.max (0, Math.min (1, x)) * 100}%`;
  }
}

function synthEditor (app: App, t: Track, s: SynthSettings, prefix: string, modulated: Set<string>, redraw: () => void): HTMLElement {
  const box = el ('div', { class: 'synth' });
  const set = (f: () => void) => { app.remember(); f(); app.changed (false); redraw(); };
  const row = el ('div', { class: 'dev-row' }, el ('b', { text: synthTypeName (s.type) }));
  const presets = presetsOf (s.type);
  row.append (select ([['', 'Preset...'], ...presets.map ((p, i) => [String (i), p.name] as [string, string])], '', v => {
    if (v === '') return;
    set (() => { const fresh = synthFromPreset (s.type, Number (v)); for (const k of Object.keys (s) as (keyof SynthSettings)[]) delete s[k]; Object.assign (s, fresh); });
    void app.player.preview (t, 60);
  }, 'Começar de um preset'));
  if (s.preset) row.append (el ('span', { class: 'dim', text: s.preset }));
  if (s.type === 'wavetable') {
    row.append (el ('span', { class: 'dim', text: 'Tabela A' }), select (wavetables.map (w => [w.id, w.name]), s.tableA ?? 'basico', v => set (() => { s.tableA = v; })));
    row.append (el ('span', { class: 'dim', text: 'B' }), select (wavetables.map (w => [w.id, w.name]), s.tableB ?? 'vogais', v => set (() => { s.tableB = v; })));
    row.append (select (filterNames.map ((n, i) => [String (i), n]), String (s.filterType ?? 0), v => set (() => { s.filterType = Number (v); }), 'Tipo de filtro'));
  } else {
    row.append (el ('span', { class: 'dim', text: 'Som' }), select (granularSources.map (g => [g.id, g.name]), s.source ?? 'coral', v => set (() => { s.source = v; })));
  }
  row.append (select ([['0', 'Polifônico'], ['1', 'Mono com glide']], String (s.voiceMode), v => set (() => { s.voiceMode = Number (v); })));
  box.append (row);

  const groups: [string, string[]][] = s.type === 'wavetable'
    ? [['Osciladores', ['posA', 'levelA', 'posB', 'levelB', 'semiB', 'unison', 'detune', 'width']],
       ['Filtro', ['cutoff', 'resonance', 'envAmount', 'fAttack', 'fDecay', 'fSustain', 'fRelease']],
       ['Volume', ['attack', 'decay', 'sustain', 'release', 'glide', 'gain']], ['LFO da posição', ['lfoRate', 'lfoAmount']]]
    : [['Grãos', ['position', 'spray', 'size', 'density', 'scan', 'pitchRand', 'spread', 'reverse']],
       ['Volume', ['attack', 'decay', 'sustain', 'release', 'glide', 'gain']]];
  const defs = paramsOf (s.type);
  const knobs = el ('div', { class: 'knobs' });
  for (const [title, ids] of groups) {
    const g = el ('div', { class: 'kgroup' }, el ('div', { class: 'kt', text: title }));
    for (const id of ids) {
      const d = defs.find (x => x.id === id) as ParamDef;
      const k = slider (d.name, toNormalised (d, s.p[id] ?? d.def), formatParam (d, s.p[id] ?? d.def), n => {
        s.p[id] = fromNormalised (d, n);
        app.persist();
        return formatParam (d, s.p[id]);
      }, { modulated: modulated.has (prefix + id), title: modulated.has (prefix + id) ? 'Modulado por um LFO ou macro' : '' });
      k.input.onpointerdown = () => app.remember();
      g.append (k.wrap);
    }
    knobs.append (g);
  }
  box.append (knobs);
  return box;
}

function rackEditor (app: App, t: Track, r: Rack, modulated: Set<string>, body: HTMLElement): HTMLElement {
  const redraw = () => renderDevice (app, body);
  const edit = (f: () => void) => { app.remember(); f(); app.changed (false); redraw(); };
  const box = el ('div', { class: 'rack' });
  const name = el ('input', { value: r.name, class: 'rname', title: 'Nome das camadas' }) as HTMLInputElement;
  name.onchange = () => edit (() => { r.name = name.value || 'Camadas'; });
  box.append (el ('div', { class: 'dev-row' }, el ('b', { text: 'Camadas' }), name,
                  el ('span', { class: 'dim', text: 'Cada camada toca as notas da sua faixa de teclas, com volume e pan próprios.' })));

  const notes = Array.from ({ length: 128 }, (_, i) => [String (i), noteName (i)] as [string, string]);
  r.layers.forEach ((l, i) => {
    const row = el ('div', { class: 'layer' });
    const lname = el ('input', { value: l.name, class: 'lname' }) as HTMLInputElement;
    lname.onchange = () => edit (() => { l.name = lname.value || `Camada ${i + 1}`; });
    row.append (lname, soundSelect (l, false, undefined, v => { edit (() => { applySound (l, v); }); void app.player.preview (t, Math.round ((l.low + l.high) / 2)); }));
    row.append (el ('span', { class: 'dim', text: 'teclas' }),
                select (notes, String (l.low), v => edit (() => { l.low = Math.min (Number (v), l.high); }), 'Nota mais grave'),
                select (notes, String (l.high), v => edit (() => { l.high = Math.max (Number (v), l.low); }), 'Nota mais aguda'));
    const vol = slider ('vol', Math.max (0, Math.min (1, (gainDb (l.volume) + 40) / 46)), `${gainDb (l.volume).toFixed (1).replace ('.', ',')} dB`, n => {
      const db = n * 46 - 40;
      l.volume = db <= -39.9 ? 0 : Math.pow (10, db / 20);
      app.persist();
      return `${db.toFixed (1).replace ('.', ',')} dB`;
    }, { modulated: modulated.has (`layer.${i}.volume`) });
    vol.input.onpointerdown = () => app.remember();
    const pan = slider ('pan', (l.pan + 1) / 2, formatTarget (t, `layer.${i}.pan`, (l.pan + 1) / 2), n => {
      l.pan = Math.round ((n * 2 - 1) * 100) / 100;
      app.persist();
      return formatTarget (t, `layer.${i}.pan`, n);
    }, { modulated: modulated.has (`layer.${i}.pan`) });
    pan.input.onpointerdown = () => app.remember();
    const mute = el ('button', { text: 'M', title: 'Mudo', class: l.muted ? 'on' : '' });
    mute.onclick = () => edit (() => { if (l.muted) delete l.muted; else l.muted = true; });
    const solo = el ('button', { text: 'S', title: 'Solo', class: l.soloed ? 'on' : '' });
    solo.onclick = () => edit (() => { if (l.soloed) delete l.soloed; else l.soloed = true; });
    const del = el ('button', { text: 'x', title: 'Apagar a camada' });
    del.disabled = r.layers.length <= 1;
    del.onclick = () => edit (() => { r.layers.splice (i, 1); layerRemoved (t, i); if (openLayer === i) openLayer = -1; });
    row.append (vol.wrap, pan.wrap, mute, solo, del);
    if (l.synth) {
      const open = el ('button', { text: openLayer === i ? 'Fechar' : 'Ajustar', title: 'Os controles do sintetizador desta camada' });
      open.onclick = () => { openLayer = openLayer === i ? -1 : i; redraw(); };
      row.append (open);
    }
    box.append (row);
    if (l.synth && openLayer === i) box.append (synthEditor (app, t, l.synth, `layer.${i}.synth.`, modulated, redraw));
  });
  const add = el ('button', { text: '+ Camada' });
  add.onclick = () => edit (() => { r.layers.push ({ name: `Camada ${r.layers.length + 1}`, preset: 'Pad suave', low: 0, high: 127, volume: 0.7, pan: 0 }); });
  box.append (add);

  // Macros: eight knobs that move what they are linked to
  const macros = el ('div', { class: 'macros' }, el ('div', { class: 'kt', text: 'Macros' }));
  r.macros.forEach ((v, i) => {
    const m = el ('div', { class: 'macro' });
    const k = slider (`Macro ${i + 1}`, v, `${Math.round (v * 100)}%`, n => { r.macros[i] = n; app.persist(); return `${Math.round (n * 100)}%`; });
    k.input.onpointerdown = () => app.remember();
    m.append (k.wrap, linkList (app, t, `macro:${i}`, redraw));
    macros.append (m);
  });
  box.append (macros);
  return box;
}

/** The controls a source moves, each with its amount, and a way to add one. */
function linkList (app: App, t: Track, source: string, redraw: () => void): HTMLElement {
  const box = el ('div', { class: 'links' });
  const targets = targetsOf (t);
  for (const link of (t.links ?? []).filter (l => l.source === source)) {
    const row = el ('div', { class: 'link' });
    const amount = slider ('', (link.amount + 1) / 2, `${Math.round (link.amount * 100)}%`, n => {
      link.amount = Math.round ((n * 2 - 1) * 100) / 100;
      app.persist();
      return `${Math.round (link.amount * 100)}%`;
    }, { title: 'Quanto move (do alcance do controle); negativo move ao contrário' });
    amount.input.onpointerdown = () => app.remember();
    const del = el ('button', { text: 'x', title: 'Desligar' });
    del.onclick = () => { app.remember (); setLink (t, source, link.target, 0); app.changed (false); redraw(); };
    row.append (el ('span', { class: 'target', text: describeTarget (t, link.target) }), amount.wrap, del);
    box.append (row);
  }
  const free = targets.filter (x => !(t.links ?? []).some (l => l.source === source && l.target === x.id));
  if (free.length) {
    const add = select ([['', '+ Modular...'], ...free.map (x => [x.id, x.name] as [string, string])], '', v => {
      if (!v) return;
      app.remember();
      setLink (t, source, v, source.startsWith ('macro') ? 0.5 : 0.25);
      app.changed (false);
      redraw();
    }, `O que ${describeSource (t, source)} move`);
    box.append (add);
  }
  return box;
}

function lfoSection (app: App, t: Track, body: HTMLElement): HTMLElement {
  const redraw = () => renderDevice (app, body);
  const edit = (f: () => void) => { app.remember(); f(); app.changed (false); redraw(); };
  const box = el ('div', { class: 'lfos' });
  const add = el ('button', { text: '+ LFO' });
  add.onclick = () => edit (() => {
    const l = newLfo();
    (t.lfos ??= []).push (l);
    const target = t.synth ? (t.synth.type === 'wavetable' ? 'synth.cutoff' : 'synth.position') : 'volume';
    setLink (t, `lfo:${l.id}`, target, target === 'volume' ? 0.15 : 0.25);
  });
  box.append (el ('div', { class: 'dev-row' }, el ('b', { text: 'LFOs' }), add,
                  el ('span', { class: 'dim', text: 'Um LFO move controles da faixa sozinho, preso ao andamento ou livre.' })));
  (t.lfos ?? []).forEach ((l, i) => {
    const card = el ('div', { class: 'lfo' });
    const meter = el ('div', { class: 'lfo-meter' }, el ('div', { class: 'lfo-dot' }));
    lfoMeters.push ({ lfo: l, bar: meter.firstElementChild as HTMLElement });
    const row = el ('div', { class: 'dev-row' }, el ('b', { text: `LFO ${i + 1}` }), meter,
      select (waveNames.map ((n, k) => [String (k), n]), String (l.wave), v => edit (() => { l.wave = Number (v); }), 'Forma de onda'),
      select (syncNames.map ((n, k) => [String (k), n]), String (l.sync), v => edit (() => { l.sync = Number (v); }), 'Sincronia'),
      select (rateNames.map ((n, k) => [String (k), n]), String (l.rateType), v => edit (() => { l.rateType = Number (v); }), 'Velocidade'));
    const rateDef = { min: 0.05, max: 20, skew: 0.35 };
    if (l.rateType === 0) {
      const rate = slider ('Hz', toNormalised (rateDef, l.rate), `${l.rate.toFixed (2).replace ('.', ',')} Hz`, n => {
        l.rate = Math.round (fromNormalised (rateDef, n) * 100) / 100; app.persist(); return `${l.rate.toFixed (2).replace ('.', ',')} Hz`;
      });
      rate.input.onpointerdown = () => app.remember();
      row.append (rate.wrap);
    }
    const depth = slider ('Prof.', l.depth, `${Math.round (l.depth * 100)}%`, n => { l.depth = n; app.persist(); return `${Math.round (n * 100)}%`; });
    depth.input.onpointerdown = () => app.remember();
    const phase = slider ('Fase', l.phase, `${Math.round (l.phase * 360)}°`, n => { l.phase = n; app.persist(); return `${Math.round (n * 360)}°`; });
    phase.input.onpointerdown = () => app.remember();
    const bip = el ('label', { class: 'check' }, el ('input', { type: 'checkbox' }), 'Para os dois lados');
    const cb = bip.querySelector ('input')!;
    cb.checked = l.bipolar;
    cb.onchange = () => edit (() => { l.bipolar = cb.checked; });
    const del = el ('button', { text: 'x', title: 'Apagar o LFO (e o que ele movia)' });
    del.onclick = () => edit (() => removeLfo (t, l.id));
    row.append (depth.wrap, phase.wrap, bip, del);
    card.append (row, linkList (app, t, `lfo:${l.id}`, redraw));
    box.append (card);
  });
  return box;
}
