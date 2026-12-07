import { describe, expect, it } from 'vitest';
import { readFileSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { createDemo, dbToGain, eventsBetween, faderToGain, gainToFader, newStepClip, newTrack, parseImpdaw, songLength, toImpdaw } from '../src/project';
import { createFromTemplate } from '../src/templates';
import { presetNames } from '../src/sound';
import { wavBytes } from '../src/wav';

const fixture = (name: string) => join (__dirname, 'fixtures', name);

describe ('projetos do app (.impdaw)', () => {
  const desktop = parseImpdaw (readFileSync (fixture ('desktop.impdaw'), 'utf8'), 'demo');

  it ('lê o projeto de exemplo do app', () => {
    expect (desktop.bpm).toBe (120);
    expect (desktop.tracks.map (t => [t.name, t.kind])).toEqual ([['Bateria', 'drums'], ['Sintetizador', 'instrument']]);   // the return track stays in the app
    const [drums, synth] = desktop.tracks;
    expect (drums.clips).toHaveLength (1);   // only the arrangement, not the Session View slots
    const beat = drums.clips[0];
    expect (beat.type).toBe ('step');
    if (beat.type === 'step') {
      expect (beat.start).toBe (0);
      expect (beat.length).toBe (16);   // 8 s at 120 BPM
      expect (beat.rows.map (r => r.note)).toEqual ([36, 38, 39, 42, 46, 45, 37, 49]);
      expect (beat.rows[0].steps.map (Number).join ('')).toBe ('1000100010001000');
    }
    const line = synth.clips[0];
    expect (line.type === 'midi' && line.notes.length).toBe (12);
    expect (drums.volume).toBeGreaterThan (0.3);
  });

  it ('volta do fader do Tracktion', () => {
    expect (faderToGain (gainToFader (0.5))).toBeCloseTo (0.5, 5);
    expect (20 * Math.log10 (faderToGain (1))).toBeCloseTo (6, 5);
  });

  it ('salva e lê de novo sem perder nada', () => {
    const p = createDemo();
    p.tracks[1].preset = 'Acid';
    p.tracks[0].muted = true;
    p.tracks[0].kit = 'lofi';
    const keys = newTrack (p, 'instrument', 'Piano');
    keys.instrument = 'piano';
    keys.reverb = -12.5;
    const voice = newTrack (p, 'audio', 'Voz');
    voice.vocal = 'pop';
    const beat = p.tracks[0].clips[0];
    if (beat.type === 'step') { beat.rows[3].vel = new Array (16).fill (127); beat.rows[3].vel[2] = 65; }
    p.loop = { from: 4, to: 12, on: true };
    p.master = { mastered: true, lowShelfDb: 1.2, highShelfDb: -0.8, compThresholdDb: -14, limiterGainDb: 5.5, ceilingDb: -1 };
    p.loudnessTarget = 2;
    const again = parseImpdaw (toImpdaw (p), 'x');
    expect (again.bpm).toBe (p.bpm);
    const look = (x: typeof p) => x.tracks.map (t => [t.name, t.kind, t.colour, t.preset, t.muted, t.instrument, t.kit, t.reverb, t.vocal]);
    expect (look (again)).toEqual (look (p));
    expect ([again.loop, again.master, again.loudnessTarget]).toEqual ([p.loop, p.master, p.loudnessTarget]);
    expect (again.tracks[0].volume).toBeCloseTo (p.tracks[0].volume, 4);
    const strip = (x: typeof p) => x.tracks.map (t => t.clips.map (c => ({ ...c, id: '' })));
    expect (strip (again)).toEqual (strip (p));
  });

  it ('nomes com acentos e símbolos', () => {
    const p = createDemo();
    p.tracks[0].name = 'Bateria "<Pré>" & cia';
    expect (parseImpdaw (toImpdaw (p)).tracks[0].name).toBe ('Bateria "<Pré>" & cia');
  });

  it ('arquivo que não é projeto', () => {
    expect (() => parseImpdaw ('<html></html>')).toThrow (/não é um projeto/);
  });

  it ('os arquivos que o app desktop testa continuam iguais', () => {
    const text = toImpdaw (createDemo());
    // A song template, mastered: library instruments, acoustic kit, voice, reverb sends and the master
    const song = createFromTemplate ('song', 2);
    song.master = { mastered: true, lowShelfDb: 1, highShelfDb: -0.5, compThresholdDb: -14, limiterGainDb: 6, ceilingDb: -1 };
    song.loudnessTarget = 0;
    const template = toImpdaw (song);
    if (process.env.UPDATE_FIXTURES) {
      writeFileSync (fixture ('lite.impdaw'), text);
      writeFileSync (fixture ('lite-template.impdaw'), template);
    }
    expect (text).toBe (readFileSync (fixture ('lite.impdaw'), 'utf8'));
    expect (template).toBe (readFileSync (fixture ('lite-template.impdaw'), 'utf8'));
  });

  it ('lê um modelo da v0.2 masterizado no app', () => {
    const p = parseImpdaw (readFileSync (fixture ('desktop-v02.impdaw'), 'utf8'), 'boom bap');
    expect (p.bpm).toBe (90);
    expect (p.tracks.map (t => [t.name, t.kind, t.instrument ?? t.kit])).toEqual ([
      ['Bateria', 'drums', 'acustico'], ['Piano elétrico', 'instrument', 'piano-eletrico'], ['Baixo', 'instrument', 'baixo'], ['Vibrafone', 'instrument', 'vibrafone']]);
    expect (p.tracks.map (t => t.reverb)).toEqual ([undefined, -14, undefined, -10]);
    expect (p.tracks[3].volume).toBeCloseTo (dbToGain (-4), 3);
    expect (p.loop).toEqual ({ from: 0, to: 16, on: true });
    expect (p.master?.mastered).toBe (true);
    expect (p.master?.ceilingDb).toBeCloseTo (-1, 3);
    expect (p.master!.highShelfDb).toBeCloseTo (3, 3);
    expect (p.master!.limiterGainDb).toBeLessThan (-3);   // the boom bap is loud: Masterizar turns it down to -14 LUFS
    const beat = p.tracks[0].clips[0];
    expect (beat.type === 'step' && beat.rows[6].vel?.[2]).toBe (65);   // the boom bap's soft rim
    // The web builds the same song
    const web = createFromTemplate ('beat', 1);
    const notes = (x: typeof p) => x.tracks.map (t => t.clips.flatMap (c => (c.type === 'midi' ? c.notes : []))
      .map (n => `${n.pitch}@${n.start.toFixed (3)}/${n.length.toFixed (3)}/${n.velocity}`).sort());
    expect (notes (web)).toEqual (notes (p));
    const steps = (x: typeof p) => x.tracks[0].clips.map (c => (c.type === 'step' ? c.rows.map (r => r.steps.map ((on, i) => (on ? r.vel?.[i] ?? 127 : 0)).join (',')) : []));
    expect (steps (web)).toEqual (steps (p));
  });
});

describe ('o que tocar', () => {
  it ('padrão de bateria repete ao longo do clipe', () => {
    const p = createDemo();
    const kicks = eventsBetween (p, 0, 16).filter (e => e.pitch === 36);
    expect (kicks.map (e => e.time)).toEqual ([0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15]);
    expect (eventsBetween (p, 2, 3).filter (e => e.pitch === 36).map (e => e.time)).toEqual ([2]);
  });

  it ('notas fora do clipe não tocam e faixa muda fica quieta', () => {
    const p = createDemo();
    const clip = p.tracks[1].clips[0];
    if (clip.type === 'midi') clip.length = 4;
    expect (eventsBetween (p, 0, 16).filter (e => e.track === p.tracks[1]).length).toBe (3);
    p.tracks[0].muted = true;
    expect (eventsBetween (p, 0, 16).some (e => e.track === p.tracks[0])).toBe (false);
  });

  it ('tamanho da música em compassos inteiros', () => {
    const p = createDemo();
    const t = newTrack (p, 'drums');
    t.clips.push (newStepClip (17, 1));
    expect (songLength (p)).toBe (24);
  });

  it ('todos os 26 presets do app existem', () => {
    expect (presetNames).toEqual (['Básico', 'Pad suave', 'Baixo', 'Lead', 'Pluck', 'Órgão', 'Supersaw', 'Piano elétrico', 'Sino', 'Cordas', 'Sub grave', 'Acid', 'Metais', 'Pad escuro',
                                   'Baixo reese', 'Pluck house', 'Chiptune', 'Arpejo cristal', 'Pad etéreo', 'Lead gritante', 'Teclado lo-fi', 'Baixo funk', 'Flauta sintética',
                                   'Riser de ruído', 'Pad de vidro', 'Synth anos 80']);
  });

  it ('passos fortes e fracos tocam com a velocidade do app', () => {
    const p = createDemo();
    const beat = p.tracks[0].clips[0];
    if (beat.type !== 'step') throw new Error();
    beat.rows[0].vel = new Array (16).fill (127);
    beat.rows[0].vel[4] = 65;
    const kicks = eventsBetween (p, 0, 4).filter (e => e.pitch === 36);
    expect (kicks.map (e => e.velocity)).toEqual ([96, 49, 96, 96]);   // step velocity x channel velocity (96)
  });
});

describe ('WAV', () => {
  it ('cabeçalho e amostras', async () => {
    const n = 100;
    const data = [new Float32Array (n).fill (0.5), new Float32Array (n).fill (-1)];
    const fake = { numberOfChannels: 2, length: n, sampleRate: 44100, getChannelData: (c: number) => data[c] } as unknown as AudioBuffer;
    const bytes = new DataView (wavBytes (fake));
    expect (bytes.byteLength).toBe (44 + n * 4);
    expect (bytes.getUint32 (24, true)).toBe (44100);
    expect (bytes.getInt16 (44, true)).toBe (Math.round (0.5 * 0x7fff - 0.5));
    expect (bytes.getInt16 (46, true)).toBe (-0x8000);
  });
});
