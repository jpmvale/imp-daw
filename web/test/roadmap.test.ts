import { describe, expect, it } from 'vitest';
import { readFileSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { Project, createDemo, eventsBetween, newMidiClip, newStepClip, newTrack, parseImpdaw, toImpdaw } from '../src/project';
import { SessionPlayer } from '../src/session';
import { lfoValue, newLfo, setLink } from '../src/modulation';
import { detect, snap } from '../src/scales';
import { synthFromPreset } from '../src/synths';
import { build, describeKey, keyFor, spell, splitDurations, writeMusicXml } from '../src/notation';
import { ScoreLayout } from '../src/score-layout';
import { PadController, detect as detectPad } from '../src/pads';
import type { App } from '../src/ui-context';

const fixture = (name: string) => join (__dirname, 'fixtures', name);

describe ('roadmap do app no formato do arquivo', () => {
  const desktop = parseImpdaw (readFileSync (fixture ('desktop-roadmap.impdaw'), 'utf8'), 'roadmap');

  it ('lê escala, Session View, sintetizadores, camadas, LFO e MPE escritos pelo app', () => {
    expect (desktop.scale).toEqual ({ key: 9, scale: 2 });   // A minor
    expect (desktop.launchQ).toBe (0.5);
    expect (desktop.scenes?.slice (0, 2)).toEqual (['Verso', 'Refrão']);
    const [lead, cloud, layers, drums] = desktop.tracks;
    expect (lead.synth?.type).toBe ('wavetable');
    expect (lead.synth?.voiceMode).toBe (1);
    expect (lead.synth?.tableA).toBe ('sync');
    expect (lead.lfos).toHaveLength (1);
    expect (lead.links?.[0]).toMatchObject ({ source: `lfo:${lead.lfos![0].id}`, target: 'synth.cutoff' });
    expect (lead.links![0].amount).toBeCloseTo (0.3, 5);
    const mpe = lead.clips[0];
    expect (mpe.type === 'midi' && mpe.mpe).toBe (true);
    if (mpe.type === 'midi') expect (mpe.notes.some (n => n.expr?.pitch?.length)).toBe (true);
    expect (cloud.synth?.type).toBe ('granular');
    expect (cloud.synth?.source).toBe ('cordas');
    expect (layers.rack?.layers.map (l => [l.name, l.low, l.high, l.instrument ?? l.preset])).toEqual ([
      ['Mão direita', 60, 127, 'Pad suave'], ['Mão esquerda', 0, 59, 'baixo']]);
    expect (layers.links?.[0]).toMatchObject ({ source: 'macro:0', target: 'layer.1.volume', amount: 0.5 });
    const slot = drums.slots?.[0];
    expect (slot?.follow).toMatchObject ({ action: 'trackNext', other: 'trackOther', inLoops: true, amount: 2 });
    expect (slot?.follow?.chance).toBeCloseTo (0.7, 5);
    expect (lead.clips[0].length).toBe (8);   // no float noise from the seconds
  });

  it ('salva e lê de novo do mesmo jeito', () => {
    const again = parseImpdaw (toImpdaw (desktop), 'roadmap');
    // ids are new, and numbers come back rounded (the app stores 32-bit floats)
    const plain = (p: Project) => JSON.parse (JSON.stringify (p, (k, v) =>
      (k === 'id' || k === 'source' && typeof v === 'string' && v.startsWith ('lfo:') ? undefined : typeof v === 'number' ? Math.round (v * 1e5) / 1e5 : v)));
    expect (plain (again)).toEqual (plain (desktop));
  });

  it ('escreve um projeto da LITE com tudo isso, que o app abre (ImpTests lê a fixture)', () => {
    const p = liteRoadmap();
    const text = toImpdaw (p);
    if (process.env.UPDATE_FIXTURES) writeFileSync (fixture ('lite-roadmap.impdaw'), text);
    expect (text).toBe (readFileSync (fixture ('lite-roadmap.impdaw'), 'utf8'));
    const back = parseImpdaw (text, p.name);
    expect (back.tracks[0].rack?.layers.map (l => l.synth?.type ?? l.instrument ?? l.preset)).toEqual (['wavetable', 'piano', 'Pad suave']);
    expect (back.tracks[0].lfos?.[0].rateType).toBe (4);
    expect (back.tracks[1].slots?.[1]?.follow?.action).toBe ('trackRoundRobin');
    expect (back.scenes).toEqual (['A', 'B']);
  });
});

/** The project the LITE writes for the app (ids fixed so the file stays the same). */
function liteRoadmap(): Project {
  const p: Project = { name: 'LITE roadmap', bpm: 100, tracks: [] };
  p.scale = { key: 2, scale: 1 };   // D major
  p.launchQ = 0.25;
  p.scenes = ['A', 'B'];
  const keys = newTrack (p, 'instrument', 'Camadas');
  keys.id = 'k1';
  keys.rack = { name: 'Camadas', macros: [0.25, 0, 0, 0, 0, 0, 0, 0], layers: [
    { name: 'Wavetable', synth: synthFromPreset ('wavetable', 1), low: 0, high: 127, volume: 1, pan: -0.3 },
    { name: 'Piano', instrument: 'piano', low: 48, high: 96, volume: 0.7, pan: 0.3 },
    { name: 'Pad', preset: 'Pad suave', low: 0, high: 127, volume: 0.5, pan: 0, muted: true },
  ] };
  const lfo = { ...newLfo(), id: 'l1', rateType: 4, wave: 1, depth: 0.8 };
  keys.lfos = [lfo];
  setLink (keys, 'lfo:l1', 'layer.0.synth.cutoff', 0.4);
  setLink (keys, 'macro:0', 'layer.1.volume', -0.5);
  const clip = newMidiClip (0, 4);
  clip.id = 'c1';
  clip.mpe = true;
  clip.notes = [
    { pitch: 62, start: 0, length: 2, velocity: 100, expr: { bend: 0, pressure: [{ b: 0, v: 0.2 }, { b: 1, v: 0.8 }], pitch: [{ b: 1.5, v: 2 }] } },
    { pitch: 66, start: 2, length: 2, velocity: 90, expr: { timb: 0.7 } },
  ];
  keys.clips.push (clip);
  const drums = newTrack (p, 'drums', 'Bateria');
  drums.id = 'd1';
  const a = newStepClip (0, 1), b = newStepClip (0, 1);
  a.id = 's1'; b.id = 's2';
  a.rows[0].steps[0] = true; b.rows[1].steps[4] = true;
  a.follow = { action: 'trackNext', chance: 1, inLoops: true, amount: 2 };
  b.follow = { action: 'trackRoundRobin', other: 'globalStop', chance: 0.75, inLoops: false, amount: 1 };
  drums.slots = { 0: a, 1: b };
  return p;
}

describe ('Session View: ações de seguimento', () => {
  const project = () => {
    const p = createDemo();
    const t = p.tracks.find (x => x.kind === 'drums')!;
    const a = newStepClip (0, 1), b = newStepClip (0, 1);
    a.follow = { action: 'trackNext', chance: 1, inLoops: true, amount: 2 };
    t.slots = { 0: a, 1: b };
    return { p, t };
  };

  it ('o clipe começa no próximo compasso e depois de 2 voltas passa para o de baixo', () => {
    const { p, t } = project();
    const s = new SessionPlayer (p);
    s.launch (t, 0, 1.5);
    expect (s.slotState (t, 0)).toBe ('queued');
    const pieces = s.advance (0, 20);
    expect (pieces.filter (x => x.track === t).map (x => [x.scene, x.from, x.to])).toEqual ([[0, 4, 12], [1, 12, 20]]);
    expect (s.slotState (t, 1)).toBe ('playing');
  });

  it ('a faixa na Session fica muda no arranjo até voltar', () => {
    const { p, t } = project();
    const s = new SessionPlayer (p);
    s.launch (t, 0, 0, true);
    s.advance (0, 1);
    expect (eventsBetween (p, 0, 4, x => s.isInSession (x)).some (e => e.track === t)).toBe (false);
    s.backToArrangement();
    expect (eventsBetween (p, 0, 4, x => s.isInSession (x)).some (e => e.track === t)).toBe (true);
  });

  it ('sem clipe abaixo, "próximo" para a faixa', () => {
    const { p, t } = project();
    t.slots![1].follow = { action: 'trackNext', chance: 1, inLoops: true, amount: 1 };
    const s = new SessionPlayer (p);
    s.launch (t, 1, 0, true);
    const pieces = s.advance (0, 12).filter (x => x.track === t);
    expect (pieces.map (x => [x.scene, x.from, x.to])).toEqual ([[1, 0, 4]]);
    expect (s.playingScene (t)).toBe (-1);
  });
});

describe ('escala e LFO', () => {
  it ('acha o tom e encaixa as notas', () => {
    const cMajor = [60, 62, 64, 65, 67, 69, 71, 72, 64, 67].map (pitch => ({ pitch, length: 1 }));
    expect (detect (cMajor)).toEqual ({ key: 0, scale: 1 });
    expect (snap ({ key: 0, scale: 1 }, 61)).toBe (60);   // ties go down
    expect (snap ({ key: 0, scale: 1 }, 66)).toBe (65);
  });

  it ('LFO preso à música: um compasso por volta', () => {
    const l = newLfo();
    expect (lfoValue (l, 0, 0, 0, 120)).toBeCloseTo (0, 5);
    expect (lfoValue (l, 1, 0, 0, 120)).toBeCloseTo (1, 5);    // a quarter of the cycle: the top
    expect (lfoValue (l, 3, 0, 0, 120)).toBeCloseTo (-1, 5);
  });
});

describe ('partitura', () => {
  it ('soletra no tom e acha a armadura', () => {
    expect (keyFor ({ key: 9, scale: 2 })).toEqual ({ fifths: 0, minor: true });
    expect (keyFor ({ key: 7, scale: 1 })).toEqual ({ fifths: 1, minor: false });
    expect (describeKey ({ fifths: -3, minor: false })).toBe ('Mi bemol maior');
    expect (spell (66, { fifths: 1, minor: false })).toEqual ({ step: 3, alter: 1, octave: 4 });   // F#4
    expect (spell (70, { fifths: 0, minor: false })).toEqual ({ step: 6, alter: -1, octave: 4 });  // B flat
  });

  it ('divide as durações mostrando os tempos', () => {
    expect (splitDurations (0.5, 1, 4)).toEqual ([{ value: 'eighth', dots: 0 }, { value: 'eighth', dots: 0 }]);
    expect (splitDurations (0, 3, 4)).toEqual ([{ value: 'half', dots: 1 }]);
    expect (splitDurations (1, 2, 4)).toEqual ([{ value: 'quarter', dots: 0 }, { value: 'quarter', dots: 0 }]);   // the middle of the bar shows
  });

  it ('liga as notas que passam da barra e agrupa colcheias', () => {
    const score = build ([
      { start: 3, length: 2, pitch: 72, velocity: 100, source: 0 },
      ...[0, 0.5, 1, 1.5].map ((start, i) => ({ start: 4 + 2 + start, length: 0.5, pitch: 74 + i, velocity: 100, source: i + 1 })),
    ], 8, { clef: 'treble' });
    expect (score.measures).toHaveLength (2);
    const first = score.measures[0].staves[0], second = score.measures[1].staves[0];
    expect (first.at (-1)!.tieToNext).toBe (true);
    expect (second[0].tiedFromPrevious).toBe (true);
    const beams = second.filter (e => e.pitches.length && e.duration.value === 'eighth').map (e => e.beam);
    expect (new Set (beams).size).toBe (1);   // 4 eighths in the second half of a 4/4 bar: one beam
    const layout = new ScoreLayout (score, { width: 800 });
    expect (layout.heads.length).toBe (6);
    const head = layout.heads.find (h => h.source === 3)!;
    expect (layout.noteAt (head.x + head.w / 2, head.y + head.h / 2)?.source).toBe (3);
    const place = layout.placeAt (head.x + head.w / 2, head.y + head.h / 2);
    expect (place?.pitch).toBe (head.pitch);
    expect (layout.toSvg()).toContain ('&#xe0a4;');
  });

  it ('MusicXML como o app escreve', () => {
    const score = build ([{ start: 0, length: 3, pitch: 66, velocity: 100, source: 0 }, { start: 3, length: 1, pitch: 67, velocity: 100, source: 1 }], 4,
                         { key: { fifths: 0, minor: false }, bpm: 96, title: 'Teste' });
    const xml = writeMusicXml ([{ name: 'Lead', score }], 'Teste', new Date ('2026-12-07'));
    expect (xml).toContain ('<score-partwise version="4.0">');
    expect (xml).toContain ('<pitch><step>F</step><alter>1</alter><octave>4</octave></pitch>');
    expect (xml).toContain ('<accidental>sharp</accidental>');
    expect (xml).toContain ('<type>half</type><dot/>');
    expect (xml).toContain ('<per-minute>96</per-minute>');
    expect (new DOMParser().parseFromString (xml, 'application/xml').querySelector ('parsererror')).toBeNull();
  });
});

describe ('Launchpad e Push', () => {
  const fakeApp = (p: Project) => {
    const launched: [string, number][] = [];
    const player = {
      playing: false,
      session: new SessionPlayer (p),
      launchSlot: async (t: { name: string }, s: number) => { launched.push ([t.name, s]); },
      launchScene: async (s: number) => { launched.push (['scene', s]); },
      stopSlot: () => {}, stopAllSlots: () => {}, play: async () => {}, stop: () => {},
    };
    return { app: { project: () => p, player } as unknown as App, launched };
  };

  it ('reconhece as portas certas', () => {
    expect (detectPad ('Launchpad X LPX MIDI Out')).toBe ('launchpadX');
    expect (detectPad ('Launchpad X LPX DAW Out')).toBeNull();
    expect (detectPad ('Ableton Push 2 User Port')).toBe ('push2');
    expect (detectPad ('Ableton Push 2 Live Port')).toBeNull();
    expect (detectPad ('MPK mini 3')).toBeNull();
  });

  it ('os pads são os slots e acendem na cor da faixa', () => {
    const p = createDemo();
    const t = p.tracks[0];
    t.slots = { 1: t.kind === 'drums' ? newStepClip (0, 1) : newMidiClip (0, 4) };
    p.scenes = ['', ''];
    const sent: number[][] = [];
    const { app, launched } = fakeApp (p);
    const pad = new PadController ('launchpadX', app, b => sent.push (b));
    expect (pad.padNote (0, 0)).toBe (81);
    expect (pad.padFromNote (11)).toEqual ([0, 7]);
    expect (pad.sceneButton (0)).toBe (89);
    pad.start();
    expect (sent[0]).toEqual ([0xf0, 0x00, 0x20, 0x29, 0x02, 0x0c, 0x0e, 0x01, 0xf7]);   // programmer mode
    const lit = sent.find (m => m[6] === 0x03 && m[8] === pad.padNote (0, 1));
    expect (lit?.[7]).toBe (3);   // RGB in the track's colour
    pad.handle ([0x90, pad.padNote (0, 1), 100]);
    pad.handle ([0xb0, pad.sceneButton (1), 127]);
    expect (launched).toEqual ([[t.name, 1], ['scene', 1]]);
    const push = new PadController ('push2', app, () => {});
    expect (push.padNote (0, 0)).toBe (92);
    expect (push.padFromNote (36)).toEqual ([0, 7]);
  });
});
