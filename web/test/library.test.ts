import { describe, expect, it } from 'vitest';
import { grooves, grooveSteps, progressionChords, progressions } from '../src/patterns';
import { templates, createFromTemplate } from '../src/templates';
import { categories, instruments, kits } from '../src/catalog';
import { drumNotes, hasRecipe, makeInstrument, makeKit, SR } from '../src/dsp';
import { presetNames } from '../src/sound';
import { eventsBetween } from '../src/project';

describe ('grooves e acordes (os mesmos do app)', () => {
  it ('12 grooves de 8 linhas com 16 passos', () => {
    expect (grooves).toHaveLength (12);
    for (const g of grooves) {
      expect (g.rows).toHaveLength (8);
      for (const r of g.rows) expect (r).toMatch (/^[xo.]{16}$/);
    }
    expect (grooveSteps (8)[0].slice (0, 4)).toEqual ([110, 0, 0, 110]);   // funk carioca
  });

  it ('8 progressões com a mesma condução de vozes do app', () => {
    expect (progressions).toHaveLength (8);
    // From the app's chord loops (Loops/Acordes)
    expect (progressionChords (0, 0, true)).toEqual ([[36, 60, 64, 67], [43, 59, 62, 67], [45, 60, 64, 69], [41, 60, 65, 69]]);
    expect (progressionChords (5, 9, true)).toEqual ([[45, 60, 64, 69], [41, 60, 65, 69], [36, 60, 64, 67], [43, 59, 62, 67]]);
    expect (progressionChords (4, 0, true)).toEqual ([[38, 62, 65, 69], [43, 62, 67, 71], [36, 64, 67, 72], [45, 64, 69, 72]]);
  });
});

describe ('modelos da tela de boas-vindas', () => {
  it ('5 beats, 5 músicas com voz, exemplo e vazio', () => {
    expect (templates.map (t => t.kind)).toEqual (['beat', 'beat', 'beat', 'beat', 'beat', 'song', 'song', 'song', 'song', 'song', 'example', 'empty']);
  });

  it ('cada estilo tem bateria, notas, reverb e loop; as músicas têm a voz', () => {
    for (const info of templates.filter (t => t.kind === 'beat' || t.kind === 'song')) {
      const p = createFromTemplate (info.kind, info.variant);
      const [drums, ...rest] = p.tracks;
      expect (drums.kind, info.name).toBe ('drums');
      expect (kits.map (k => k.id)).toContain (drums.kit);
      expect (rest.filter (t => t.clips.some (c => c.type === 'midi' && c.notes.length > 0)).length, info.name).toBeGreaterThanOrEqual (2);
      expect (p.tracks.some (t => t.reverb !== undefined), info.name).toBe (true);
      expect (p.loop).toEqual ({ from: 0, to: 16, on: true });
      const voices = p.tracks.filter (t => t.kind === 'audio');
      expect (voices.map (v => [v.name, v.vocal]), info.name).toEqual (info.kind === 'song' ? [['Voz', 'pop']] : []);
      for (const t of rest) {
        if (t.instrument) expect (hasRecipe (t.instrument), t.instrument).toBe (true);
        else if (t.kind === 'instrument') expect (presetNames, t.preset).toContain (t.preset);
      }
      expect (eventsBetween (p, 0, 16).length, info.name).toBeGreaterThan (40);
    }
  });

  it ('trap: 808 com 12 notas e pad escuro', () => {
    const p = createFromTemplate ('beat', 0);
    expect (p.bpm).toBe (140);
    expect (p.tracks.map (t => t.name)).toEqual (['Bateria', '808', 'Pad']);
    const bass = p.tracks[1].clips[0];
    expect (bass.type === 'midi' && bass.notes.length).toBe (12);
    expect (p.tracks[2].preset).toBe ('Pad escuro');
  });
});

/** Pitch by autocorrelation (YIN's difference function), in Hz. */
function pitchOf (d: Float32Array, from: number, length: number, minHz = 25, maxHz = 2500): number {
  const x = d.subarray (from, from + length);
  const maxLag = Math.floor (SR / minHz), minLag = Math.floor (SR / maxHz);
  const w = length - maxLag;
  const diff = new Float64Array (maxLag + 1);
  for (let lag = 1; lag <= maxLag; ++lag) {
    let s = 0;
    for (let i = 0; i < w; ++i) { const v = x[i] - x[i + lag]; s += v * v; }
    diff[lag] = s;
  }
  let running = 0;
  const cmnd = new Float64Array (maxLag + 1);
  for (let lag = 1; lag <= maxLag; ++lag) { running += diff[lag]; cmnd[lag] = diff[lag] * lag / (running || 1); }
  let best = -1;
  for (let lag = minLag; lag <= maxLag; ++lag)
    if (cmnd[lag] < 0.15) { while (lag + 1 <= maxLag && cmnd[lag + 1] < cmnd[lag]) ++lag; best = lag; break; }
  if (best < 0) { let m = Infinity; for (let lag = minLag; lag <= maxLag; ++lag) if (cmnd[lag] < m) { m = cmnd[lag]; best = lag; } }
  const a = cmnd[best - 1] ?? cmnd[best], b = cmnd[best], c = cmnd[best + 1] ?? cmnd[best];
  const shift = (a - c) / (2 * (a - 2 * b + c) || 1);
  return SR / (best + (Number.isFinite (shift) ? shift : 0));
}

describe ('instrumentos do Imp, feitos no navegador', () => {
  it ('os 25 do app em 6 categorias, mais o 808', () => {
    expect (instruments.filter (i => i.id !== '808')).toHaveLength (25);
    expect (categories).toEqual (['Teclas', 'Cordas', 'Violões e guitarras', 'Baixos', 'Sopros e vozes', 'Percussão melódica']);
    for (const i of instruments) expect (hasRecipe (i.id), i.id).toBe (true);
  });

  it ('afinados: a zona do meio de cada instrumento na nota certa', () => {
    for (const info of instruments) {
      const s = makeInstrument (info.id);
      expect (s.zones.length, info.id).toBeGreaterThan (0);
      const z = s.zones[Math.floor (s.zones.length / 2)];
      for (const v of z.data) if (!Number.isFinite (v)) throw new Error (`${info.id}: amostra inválida`);
      const expected = 440 * Math.pow (2, (z.root - 69) / 12);
      const hz = pitchOf (z.data, Math.floor (0.25 * SR), Math.min (8192, z.data.length - Math.floor (0.25 * SR)), expected / 2.5, expected * 2.5);
      const cents = 1200 * Math.log2 (hz / expected);
      expect (Math.abs (cents), `${info.id} nota ${z.root}: ${cents.toFixed (0)} cents`).toBeLessThan (25);
    }
  }, 60000);

  it ('4 kits com os 8 sons da bateria', () => {
    for (const k of kits) {
      const kit = makeKit (k.id);
      expect ([...kit.keys()].sort()).toEqual ([...drumNotes].sort());
      for (const d of kit.values()) expect (d.length).toBeGreaterThan (1000);
    }
  });
});
