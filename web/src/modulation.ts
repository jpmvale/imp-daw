// Free LFOs and rack macros moving a track's controls: the app's Modulation (Tracktion LFO
// modifiers and macro parameters). A link adds source x amount to the control, as a fraction
// of its range (in the knob's own, possibly skewed, scale).
import type { Layer, Lfo, ModLink, Track } from './project';
import { faderToGain, gainToFader, newId } from './project';
import { formatParam, fromNormalised, paramDef, paramsOf, toNormalised } from './synths';

export const waveNames = ['Seno', 'Triângulo', 'Serra subindo', 'Serra descendo', 'Quadrada', '4 degraus subindo', '4 degraus descendo',
  '8 degraus subindo', '8 degraus descendo', 'Aleatório', 'Aleatório suave'];
export const syncNames = ['Livre', 'Preso à música', 'Reinicia a cada nota'];
export const rateNames = (() => {
  const names = ['Hz', '4 compassos', '2 compassos', '1 compasso'];
  for (const f of ['1/2', '1/4', '1/8', '1/16', '1/32', '1/64']) names.push (`${f} tercina`, f, `${f} pontuada`);
  return names;
})();

/** Bars per LFO cycle for a rate type (Tracktion's ModifierCommon::getBarFraction). */
export function barFraction (rateType: number): number {
  if (rateType <= 0) return 1;
  if (rateType <= 3) return [4, 4, 2, 1][rateType];
  const i = rateType - 4, base = 1 / Math.pow (2, Math.floor (i / 3) + 1), kind = i % 3;
  return base * (kind === 0 ? 2 / 3 : kind === 1 ? 1 : 1.5);
}

/** What the app adds: sine, with the song, one cycle per bar, both ways. */
export const newLfo = (): Lfo => ({ id: newId(), wave: 0, sync: 1, rateType: 3, rate: 1, depth: 1, bipolar: true, phase: 0, offset: 0 });

const hash = (n: number) => {
  let x = Math.imul (n ^ 0x9e3779b9, 0x85ebca6b);
  x ^= x >>> 13; x = Math.imul (x, 0xc2b2ae35); x ^= x >>> 16;
  return (x >>> 0) / 4294967296;
};

/**
 * The LFO's output at a moment. beat: song position (beats); seconds: since playback started
 * (free LFOs); sinceNote: seconds since the track's last note started (note sync).
 */
export function lfoValue (l: Lfo, beat: number, seconds: number, sinceNote: number, bpm: number): number {
  let cycles: number;   // cycles done (whole and fraction)
  if (l.rateType === 0) {
    const t = l.sync === 2 ? sinceNote : l.sync === 1 ? beat * 60 / bpm : seconds;
    cycles = t * Math.max (0.001, l.rate);
  } else {
    const bars = l.sync === 1 ? beat / 4 : (l.sync === 2 ? sinceNote : seconds) * bpm / 60 / 4;
    cycles = bars * l.rate / barFraction (l.rateType);
  }
  let phase = cycles - Math.floor (cycles) + l.phase;
  phase -= Math.floor (phase);
  const cycle = Math.floor (cycles + (cycles - Math.floor (cycles) + l.phase >= 1 ? 1 : 0));
  const steps = (n: number, p: number) => Math.min (n - 1, Math.floor (p * n)) / (n - 1);
  let v: number;
  switch (l.wave) {
    case 0: v = (Math.sin (phase * 2 * Math.PI) + 1) / 2; break;
    case 1: v = phase < 0.5 ? 2 * phase : 2 - 2 * phase; break;
    case 2: v = phase; break;
    case 3: v = 1 - phase; break;
    case 4: v = phase < 0.5 ? 1 : 0; break;
    case 5: v = steps (4, phase); break;
    case 6: v = steps (4, 1 - phase); break;
    case 7: v = steps (8, phase); break;
    case 8: v = steps (8, 1 - phase); break;
    case 9: v = hash (cycle); break;
    default: { const a = hash (cycle - 1), b = hash (cycle); v = a + (b - a) * phase; }
  }
  v = v * l.depth + l.offset;
  return l.bipolar ? v * 2 - 1 : v;
}

// ---------------------------------------------------------------- what links can move

export interface Target { id: string; name: string }

function layerSynthTargets (prefix: string, label: string, synth: Layer['synth']): Target[] {
  return synth ? paramsOf (synth.type).map (d => ({ id: `${prefix}synth.${d.id}`, name: `${label}${d.name}` })) : [];
}

/** Every control of a track an LFO or macro can move. */
export function targetsOf (t: Track): Target[] {
  const out: Target[] = [{ id: 'volume', name: 'Volume da faixa' }, { id: 'pan', name: 'Pan da faixa' }];
  if (t.kind !== 'instrument') return out;
  if (t.rack?.layers.length) {
    t.rack.layers.forEach ((l, i) => {
      const label = `${l.name}: `;
      out.push ({ id: `layer.${i}.volume`, name: `${label}volume` }, { id: `layer.${i}.pan`, name: `${label}pan` });
      out.push (...layerSynthTargets (`layer.${i}.`, label, l.synth));
    });
  } else if (t.synth) {
    out.push (...layerSynthTargets ('', '', t.synth));
  }
  return out;
}

export const describeTarget = (t: Track, id: string) => targetsOf (t).find (x => x.id === id)?.name ?? id;

export function describeSource (t: Track, source: string): string {
  const [kind, id] = source.split (':');
  if (kind === 'macro') return `Macro ${Number (id) + 1}`;
  const i = (t.lfos ?? []).findIndex (l => l.id === id);
  return `LFO ${i + 1}`;
}

/** Splits 'layer.2.synth.cutoff' into its layer and control. */
function parseTarget (target: string): { layer: number; control: string } {
  const m = /^layer\.(\d+)\.(.+)$/.exec (target);
  return m ? { layer: Number (m[1]), control: m[2] } : { layer: -1, control: target };
}

/** The control's set value, as a knob position 0..1 (null if the target is gone). */
export function baseOf (t: Track, target: string): number | null {
  const { layer, control } = parseTarget (target);
  const l = layer >= 0 ? t.rack?.layers[layer] : undefined;
  if (layer >= 0 && !l) return null;
  const volume = l ? l.volume : t.volume, pan = l ? l.pan : (t.pan ?? 0);
  const synth = l ? l.synth : t.synth;
  if (control === 'volume') return gainToFader (volume);
  if (control === 'pan') return (pan + 1) / 2;
  if (control.startsWith ('synth.') && synth) {
    const d = paramDef (synth.type, control.slice (6));
    return d ? toNormalised (d, synth.p[d.id] ?? d.def) : null;
  }
  return null;
}

/** A knob position back to the control's value (gain, pan -1..1, the synth parameter). */
export function valueOf (t: Track, target: string, n: number): number {
  const { layer, control } = parseTarget (target);
  const x = Math.max (0, Math.min (1, n));
  if (control === 'volume') return faderToGain (x);
  if (control === 'pan') return x * 2 - 1;
  const synth = layer >= 0 ? t.rack?.layers[layer]?.synth : t.synth;
  const d = synth ? paramDef (synth.type, control.slice (6)) : undefined;
  return d ? fromNormalised (d, x) : 0;
}

export function formatTarget (t: Track, target: string, n: number): string {
  const { layer, control } = parseTarget (target);
  const v = valueOf (t, target, n);
  if (control === 'volume') return v > 0 ? `${(20 * Math.log10 (v)).toFixed (1).replace ('.', ',')} dB` : '-inf';
  if (control === 'pan') return Math.abs (v) < 0.01 ? 'centro' : `${Math.round (Math.abs (v) * 100)}% ${v < 0 ? 'esq.' : 'dir.'}`;
  const synth = layer >= 0 ? t.rack?.layers[layer]?.synth : t.synth;
  const d = synth ? paramDef (synth.type, control.slice (6)) : undefined;
  return d ? formatParam (d, v) : '';
}

/** The sum of every source on a target at a moment (in knob positions). */
export function modulationAt (t: Track, links: ModLink[], beat: number, seconds: number, sinceNote: number, bpm: number): number {
  let sum = 0;
  for (const link of links) {
    const [kind, id] = link.source.split (':');
    if (kind === 'macro') sum += (t.rack?.macros[Number (id)] ?? 0) * link.amount;
    else {
      const l = t.lfos?.find (x => x.id === id);
      if (l) sum += lfoValue (l, beat, seconds, sinceNote, bpm) * link.amount;
    }
  }
  return sum;
}

/** The links of a track grouped by target (only targets that still exist). */
export function linksByTarget (t: Track): Map<string, ModLink[]> {
  const m = new Map<string, ModLink[]>();
  for (const link of t.links ?? []) {
    if (baseOf (t, link.target) === null) continue;
    const [kind, id] = link.source.split (':');
    if (kind === 'lfo' && !t.lfos?.some (l => l.id === id)) continue;
    if (kind === 'macro' && !t.rack) continue;
    m.set (link.target, [...(m.get (link.target) ?? []), link]);
  }
  return m;
}

/** Sets (or with amount 0 removes) a link. */
export function setLink (t: Track, source: string, target: string, amount: number) {
  const links = (t.links ??= []);
  const i = links.findIndex (l => l.source === source && l.target === target);
  if (Math.abs (amount) < 1e-4) { if (i >= 0) links.splice (i, 1); }
  else if (i >= 0) links[i].amount = amount;
  else links.push ({ source, target, amount });
  if (!links.length) delete t.links;
}

/** Removes an LFO and what it was moving. */
export function removeLfo (t: Track, id: string) {
  t.lfos = (t.lfos ?? []).filter (l => l.id !== id);
  if (!t.lfos.length) delete t.lfos;
  if (t.links) { t.links = t.links.filter (l => l.source !== `lfo:${id}`); if (!t.links.length) delete t.links; }
}

/** After a layer is removed: its links go, the ones of later layers move up. */
export function layerRemoved (t: Track, index: number) {
  if (!t.links) return;
  t.links = t.links.flatMap (l => {
    const { layer, control } = parseTarget (l.target);
    if (layer < 0 || layer < index) return [l];
    if (layer === index) return [];
    return [{ ...l, target: `layer.${layer - 1}.${control}` }];
  });
  if (!t.links.length) delete t.links;
}
