// Fase 3 in the LITE: the effects sound like the app's. The app ran the same input through its own
// effects (tests/TestMain.cpp writeFase6EffectsFixture -> fixtures/desktop-fx.json); here the LITE's
// port does the same and the results are compared sample by sample.
import { describe, expect, it } from 'vitest';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { FastRandom, convolutionReference, fxDefaults, makeProcessor, makeRoom, resampleIr, runProcessor } from '../src/fx-dsp';
import { JuceRandom } from '../src/miditools';
import { writeFileSync } from 'node:fs';
import { Project, newMidiClip, newTrack, parseImpdaw, soundFiles, toImpdaw } from '../src/project';
import { Effect, effectName, formatParam, fromProportion, fxParams, toProportion } from '../src/fx';
import { addEffect, addEffectItems, forgetSidechains } from '../src/ui-fx';

const fixture = (name: string) => readFileSync (join (__dirname, 'fixtures', name), 'utf8');

interface Case { name: string; type: string; side: boolean; params: Record<string, number>; L: number[]; R: number[]; rmsL: number[]; rmsR: number[] }
const data = JSON.parse (fixture ('desktop-fx.json')) as { rate: number; block: number; bpm: number; every: number; window: number; cases: Case[];
  rooms: { room: number; length: number; head0: number[]; head1: number[]; probe0: number[]; probe1: number[] }[] };

/** The same input as fxTestInput in the app's tests. */
function input (withSide: boolean) {
  const n = 44100, rate = 44100, twoPi = Math.PI * 2;
  const l = new Float32Array (n), r = new Float32Array (n), side = withSide ? new Float32Array (n) : null;
  const rnd = new FastRandom (5);
  for (let i = 0; i < n; ++i) {
    const t = i / rate, env = Math.exp (-(t % 0.25) * 8), sub = 0.05 * Math.sin (twoPi * 55 * t);
    const nl = Math.fround (rnd.nextFloat() * 2 - 1), nr = Math.fround (rnd.nextFloat() * 2 - 1);
    l[i] = 0.5 * Math.sin (twoPi * 220 * t) * env + 0.15 * nl * env + sub;
    r[i] = 0.4 * Math.sin (twoPi * 330 * t + 0.5) * env + 0.15 * nr * env + sub;
    if (side) {
      let c = 0;
      for (let k = 1; k <= 8; ++k) c += Math.sin (twoPi * 110 * k * t) / k;
      side[i] = 0.3 * c;
    }
  }
  return { l, r, side };
}

const rms = (x: Float32Array, from: number, n: number) => { let s = 0; for (let i = from; i < from + n; ++i) s += x[i] * x[i]; return Math.sqrt (s / n); };
const db = (x: number) => 20 * Math.log10 (Math.max (1e-9, x));

describe ('efeitos da Fase 3 na LITE', () => {
  it ('o gerador de números é o do app (juce::Random)', () => {
    for (const seed of [0, 1, 5, 77, 1234, 2041, 7919 + 1000]) {
      const a = new FastRandom (seed), b = new JuceRandom (seed);
      for (let i = 0; i < 200; ++i) expect (a.nextInt()).toBe (b.nextInt());
    }
  });

  for (const c of data.cases.filter (c => c.type !== 'impConvolution')) {
    it (`${c.name}: o mesmo som do app`, () => {
      const { l, r, side } = input (c.side);
      const p = { ...fxDefaults[c.type], ...c.params };
      const fx = makeProcessor (c.type, data.rate, p)!;
      const spb = 60 / data.bpm;
      runProcessor (fx, l, r, p, data.block, at => ({ playing: true, beat: at / data.rate / spb, bpm: data.bpm, beatsPerBar: 4 }), side);
      let worst = 0;
      for (const [mine, theirs] of [[l, c.L], [r, c.R]] as const)
        theirs.forEach ((v, k) => { worst = Math.max (worst, Math.abs (mine[k * data.every] - v)); });
      // The app computes in float, the LITE in double: only rounding apart (lo-fi's wobble ~2e-4, the rest < 3e-5)
      expect (worst, `maior diferença ${worst}`).toBeLessThan (1e-3);
      for (const [mine, theirs] of [[l, c.rmsL], [r, c.rmsR]] as const)
        theirs.forEach ((v, k) => expect (Math.abs (db (rms (mine, k * data.window, data.window)) - db (v))).toBeLessThan (0.05));
    });
  }

  it ('as salas do reverb de convolução são as do app', () => {
    for (const room of data.rooms) {
      const ir = makeRoom (room.room, 48000);
      expect (ir[0].length).toBe (room.length);
      for (const ch of [0, 1] as const) {
        const head = ch === 0 ? room.head0 : room.head1, probe = ch === 0 ? room.probe0 : room.probe1;
        head.forEach ((v, i) => expect (ir[ch][i]).toBeCloseTo (v, 5));
        probe.forEach ((v, k) => expect (ir[ch][k * 997]).toBeCloseTo (v, 5));
      }
    }
  });

  it ('o reverb de convolução soa como o do app', () => {
    const c = data.cases.find (c => c.type === 'impConvolution')!;
    const { l, r } = input (false);
    const n = 16384;   // the start is enough (direct convolution is slow)
    const ls = l.slice (0, n), rs = r.slice (0, n);
    const ir = resampleIr (makeRoom (2, 48000), 48000, data.rate);
    convolutionReference (ls, rs, ir, data.rate, { ...fxDefaults.impConvolution, ...c.params });
    for (const [mine, theirs] of [[ls, c.rmsL], [rs, c.rmsR]] as const)
      for (let k = 0; (k + 1) * data.window <= n; ++k)
        expect (Math.abs (db (rms (mine, k * data.window, data.window)) - db (theirs[k])), `janela ${k}`).toBeLessThan (0.5);
  });
});

// ---------------------------------------------------------------- the song file

const desktopSong = () => parseImpdaw (fixture ('desktop-fx.impdaw'), 'fx');
const plain = (e: Effect) => ({ type: e.type, on: e.on, p: e.p, room: e.room, irFile: e.irFile, pre: e.pre, raw: !!e.raw, inner: e.inner?.replace (/\s+/g, ' ') });

describe ('cadeia de efeitos do app na LITE', () => {
  it ('lê os efeitos do app: os da Fase 3 com os valores, os outros guardados inteiros', () => {
    const p = desktopSong();
    const voice = p.tracks.find (t => t.name === 'Voz')!, synth = p.tracks.find (t => t.name === 'Synth')!;
    expect (voice.effects!.map (e => e.type)).toEqual (['4bandEq', 'impMultiband', 'impTransient', 'impLoFi', 'impVocoder', 'impUtility']);
    const [eq, ott, transient, lofi, vocoder, util] = voice.effects!;
    expect (eq.raw).toMatch (/^<PLUGIN type="4bandEq"/);
    expect (effectName (eq)).toBe ('Equalizador');
    expect (ott.p.depth).toBeCloseTo (0.8, 6);
    expect (ott.p.lowSplit).toBe (90);
    expect (ott.p.highSplit).toBe (2500);   // the app's default (not in the file)
    expect (ott.inner).toContain ('<AUTOMATIONCURVE paramID="depth">');
    expect (transient.on).toBe (false);
    expect (transient.p.attack).toBeCloseTo (0.6, 6);
    expect (lofi.p).toMatchObject ({ bits: 10, rate: 22050 });
    expect (vocoder.sidechain).toBe (synth.id);
    expect (vocoder.p.carrier).toBe (0);
    expect (vocoder.p.formant).toBeCloseTo (-0.3, 6);
    expect (vocoder.inner).toBeUndefined();   // the wires are written again
    expect (util.p).toMatchObject ({ width: 0, gain: 2.5 });
    expect (synth.effects!.map (e => [e.type, !!e.pre])).toEqual ([['impArp', true], ['impAutoFilter', false], ['impAutoPan', false], ['impConvolution', false], ['impConvolution', false]]);
    const [, af, pan, room, file] = synth.effects!;
    expect (af.p).toMatchObject ({ rate: 6, shape: 1, cutoff: 1500, type: 0 });
    expect (pan.p.mode).toBe (1);
    expect (room.room).toBe (4);
    expect (room.p.mix).toBeCloseTo (0.4, 6);
    expect (file.room).toBe (-1);
    expect (file.irFile).toBe ('/tmp/imp-fase6/sala real.wav');
    expect (soundFiles (p).map (f => f.source)).toContain ('/tmp/imp-fase6/sala real.wav');
  });

  it ('devolve tudo ao app: ordem, valores, automação, sidechain e os efeitos que só o app toca', () => {
    const p = desktopSong();
    const text = toImpdaw (p);
    const back = parseImpdaw (text, 'fx');
    for (const name of ['Voz', 'Synth']) {
      const a = p.tracks.find (t => t.name === name)!, b = back.tracks.find (t => t.name === name)!;
      expect (b.effects!.map (plain)).toEqual (a.effects!.map (plain));
    }
    const synthId = /<TRACK id="(\d+)" name="Synth"/.exec (text)![1];
    expect (text).toContain (`sidechainSourceID="${synthId}"`);
    expect (text).toMatch (/<SIDECHAINCONNECTION srcChan="3" dstChan="2"\/>/);
    expect (back.tracks.find (t => t.name === 'Voz')!.effects![4].sidechain).toBe (synthId);
    // The arpeggiator stays before the instrument; the EQ comes back whole with a fresh id
    const synthXml = text.slice (text.indexOf ('name="Synth"'));
    expect (synthXml.indexOf ('type="impArp"')).toBeLessThan (synthXml.indexOf ('type="impAutoFilter"'));
    expect (text).toMatch (/<PLUGIN type="4bandEq" id="\d+" enabled="1" remapOnTempoChange="1" loFreq="80.0"/);
    expect (text).not.toContain ('id="1049"');
    // Again: the same text (nothing drifts)
    expect (toImpdaw (back)).toBe (text);
    // The app opens what the LITE wrote and finds its chains as it saved them (ImpTests reads this fixture)
    if (process.env.UPDATE_FIXTURES) writeFileSync (join (__dirname, 'fixtures', 'desktop-fx-volta.impdaw'), text);
    expect (text).toBe (fixture ('desktop-fx-volta.impdaw'));
  });

  it ('uma faixa apagada some dos vocoders que a escutavam', () => {
    const p = desktopSong();
    const synth = p.tracks.find (t => t.name === 'Synth')!;
    p.tracks = p.tracks.filter (t => t !== synth);
    forgetSidechains (p.tracks, synth.id);
    const voc = p.tracks.find (t => t.name === 'Voz')!.effects!.find (e => e.type === 'impVocoder')!;
    expect (voc.sidechain).toBeUndefined();
    expect (toImpdaw (p)).not.toContain ('sidechainSourceID');
  });
});

/** The LITE's own song with every effect, for the app's test (ImpTests reads fixtures/lite-fx.impdaw). */
function liteFx (): Project {
  const p: Project = { name: 'lite-fx', bpm: 100, tracks: [] };
  const voice = newTrack (p, 'audio', 'Voz');
  const synth = newTrack (p, 'instrument', 'Acordes');
  const set = (e: Effect, values: Record<string, number>) => Object.assign (e.p, values);
  set (addEffect (voice, 'impMultiband'), { depth: 0.7, highGain: 3 });
  set (addEffect (voice, 'impTransient'), { attack: -0.4 });
  const lofi = addEffect (voice, 'impLoFi');
  lofi.on = false;
  const voc = addEffect (voice, 'impVocoder');
  set (voc, { carrier: 0, formant: 0.5, release: 150 });
  voc.sidechain = synth.id;
  set (addEffect (voice, 'impUtility'), { width: 1.4, monoBelow: 120 });
  set (addEffect (synth, 'impAutoFilter'), { type: 1, rate: 7, shape: 2, cutoff: 900 });
  set (addEffect (synth, 'impAutoPan'), { depth: 0.5, rate: 0, hz: 4.5 });
  set (addEffect (synth, 'impConvolution'), { mix: 0.25 });
  const file = addEffect (synth, 'impConvolution');
  file.room = -1;
  file.irFile = 'lite-fx - áudio/sala (k3f9).wav';
  set (file, { predelay: 30, lowCut: 300 });
  const chords = newMidiClip (0, 4);
  chords.notes.push ({ pitch: 57, start: 0, length: 4, velocity: 100 });
  synth.clips.push (chords);
  return p;
}

describe ('a LITE escreve a Fase 3 para o app', () => {
  it ('projeto da LITE com efeitos, que o app abre (ImpTests lê a fixture)', () => {
    const p = liteFx();
    const text = toImpdaw (p);
    if (process.env.UPDATE_FIXTURES) writeFileSync (join (__dirname, 'fixtures', 'lite-fx.impdaw'), text);
    expect (text).toBe (fixture ('lite-fx.impdaw'));
    const back = parseImpdaw (text, p.name);
    for (const [a, b] of p.tracks.map ((t, i) => [t, back.tracks[i]] as const))
      expect (b.effects!.map (plain)).toEqual (a.effects!.map (plain));
    expect (text).toContain ('irFile="lite-fx - áudio/sala (k3f9).wav"');
  });

  it ('o menu "+ Efeito" tem as categorias do app com os efeitos da LITE', () => {
    const picked: string[] = [];
    const items = addEffectItems (t => picked.push (t));
    expect (items.map (i => i.label)).toEqual (['EQ e filtros', 'Dinâmica', 'Espaço', 'Modulação', 'Cor e lo-fi', 'Voz', 'Ferramentas']);
    items.flatMap (i => i.sub ?? []).forEach (i => i.run?.());
    expect (picked).toEqual (['impAutoFilter', 'impMultiband', 'impTransient', 'impConvolution', 'impAutoPan', 'impLoFi', 'impVocoder', 'impUtility']);
  });

  it ('os textos dos botões são os do app', () => {
    const fmt = (type: string, id: string, v: number) => formatParam (fxParams[type].find (d => d.id === id)!, v);
    expect (fmt ('impUtility', 'balance', -0.25)).toBe ('E 25%');
    expect (fmt ('impUtility', 'monoBelow', 10)).toBe ('Desligado');
    expect (fmt ('impLoFi', 'rate', 11025)).toBe ('11.0 kHz');
    expect (fmt ('impLoFi', 'tone', 0)).toBe ('1.0 kHz');
    expect (fmt ('impAutoFilter', 'hz', 1)).toBe ('1.00 Hz');
    expect (fmt ('impAutoFilter', 'rate', 10)).toBe ('1/8 tercina');
    expect (fmt ('impVocoder', 'note', 48)).toBe ('C3');
    expect (fmt ('impVocoder', 'formant', 0.25)).toBe ('+3 semitons');
    expect (fmt ('impMultiband', 'time', 0.1)).toBe ('Rápido 10%');
    // Knob positions with the app's skew go back to the same values
    for (const [type, defs] of Object.entries (fxParams))
      for (const d of defs.filter (d => !d.choices && !d.step)) {
        const v = fxDefaults[type][d.id];
        expect (fromProportion (d, toProportion (d, v))).toBeCloseTo (v, 6);
      }
  });
});
