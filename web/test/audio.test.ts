import { describe, expect, it } from 'vitest';
import { readFileSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { decodeWav, wav24Bytes, wavBytes } from '../src/wav';
import { readZip, writeZip } from '../src/zip';
import { baseName, forgetDecoded, getBytes, importFile, isMissing, loadAudio, peaksOf, putAudio, readyAudio, uniqueName } from '../src/audio';
import { AudioClip, createDemo, newTrack, parseImpdaw, songLength, toImpdaw } from '../src/project';
import { trimTake } from '../src/recorder';

const fixturePath = (name: string) => join (__dirname, 'fixtures', name);
const fixture = (name: string) => new Uint8Array (readFileSync (fixturePath (name)));

describe ('arquivos WAV', () => {
  it ('24 bits: grava e lê de volta (mono e estéreo)', () => {
    const left = Float32Array.from ({ length: 1000 }, (_, i) => Math.sin (i / 10) * 0.9);
    const right = Float32Array.from ({ length: 1000 }, (_, i) => (i % 50) / 50 - 0.5);
    for (const chans of [[left], [left, right]]) {
      const back = decodeWav (wav24Bytes (chans, 48000))!;
      expect (back.sampleRate).toBe (48000);
      expect (back.chans).toHaveLength (chans.length);
      chans.forEach ((c, k) => c.forEach ((x, i) => expect (Math.abs (back.chans[k][i] - x)).toBeLessThan (1 / 4e6)));
    }
  });

  it ('lê 16 bits (o que o LITE exporta) e recusa o que não é WAV', () => {
    const data = Float32Array.from ({ length: 100 }, (_, i) => (i - 50) / 60);
    const pcm = { numberOfChannels: 1, length: 100, sampleRate: 44100, getChannelData: () => data };
    const back = decodeWav (new Uint8Array (wavBytes (pcm)))!;
    expect (back.chans).toHaveLength (1);
    expect (Math.abs (back.chans[0][10] - data[10])).toBeLessThan (1e-4);
    expect (decodeWav (new TextEncoder().encode ('não sou um wav, só texto qualquer'))).toBeNull();
  });
});

describe ('zip do projeto com os sons', () => {
  it ('escreve e lê de volta, com acentos nos nomes', async () => {
    const files = [
      { name: 'Música nova.impdaw', data: new TextEncoder().encode ('<EDIT/>') },
      { name: 'Música nova - áudio/Gravação 1.wav', data: new Uint8Array ([1, 2, 3, 250, 0]) },
    ];
    const back = await readZip (writeZip (files));
    expect (back.map (e => e.name)).toEqual (files.map (f => f.name));
    expect ([...back[1].data]).toEqual ([1, 2, 3, 250, 0]);
  });

  it ('lê um zip comprimido de outra ferramenta (pasta do app zipada), sem a sujeira do macOS', async () => {
    const entries = await readZip (fixture ('desktop-audio.zip'));
    expect (entries.map (e => e.name)).toEqual (['Projeto/Projeto.impdaw', 'Projeto/Projeto - áudio/tomada 1.wav']);
    const wav = decodeWav (entries[1].data)!;
    expect (wav.sampleRate).toBe (44100);
    expect (wav.chans[0].length).toBe (22050);
    expect (wav.chans[0][11025]).toBeCloseTo (0.8, 3);
  });

  it ('não é zip: avisa', async () => {
    await expect (readZip (new TextEncoder().encode ('<EDIT/>'))).rejects.toThrow ('.zip');
  });
});

describe ('sons guardados no navegador', () => {
  it ('guarda, acha pelo nome do arquivo (qualquer pasta) e desenha a onda', async () => {
    const chans = [Float32Array.from ({ length: 4800 }, (_, i) => (i === 1000 ? 0.5 : 0))];
    const name = await uniqueName ('Gravação', '.wav', true);
    expect (name).toBe ('Gravação 1.wav');
    await putAudio (name, { sampleRate: 48000, chans });
    expect (await uniqueName ('Gravação', '.wav', true)).toBe ('Gravação 2.wav');
    forgetDecoded();
    expect (readyAudio (`/Users/alguem/Projeto - áudio/${name}`)).toBeNull();
    const d = await loadAudio (`../Projeto - áudio/${name}`);
    expect (d?.chans[0].length).toBe (4800);
    expect (readyAudio (name)).not.toBeNull();
    const peaks = peaksOf (name)!;
    expect (Math.max (...peaks.max)).toBeCloseTo (0.5, 4);
    expect ((await getBytes (`C:\\Músicas\\${name}`))?.length).toBe (44 + 4800 * 3);
    expect (await loadAudio ('nao-existe.wav')).toBeNull();
    expect (isMissing ('pasta/nao-existe.wav')).toBe (true);
  });

  it ('um som de outro projeto com o mesmo nome não é trocado: o novo ganha outro nome', async () => {
    const a = wav24Bytes ([new Float32Array ([0.1, 0.2])], 44100), b = wav24Bytes ([new Float32Array ([0.3, 0.4, 0.5])], 44100);
    expect (await importFile ('kick.wav', a)).toBe ('kick.wav');
    expect (await importFile ('kick.wav', a)).toBe ('kick.wav');   // the same file again: the same name
    expect (await importFile ('kick.wav', b)).toBe ('kick 2.wav');
    expect ((await loadAudio ('kick.wav'))!.chans[0].length).toBe (2);
    expect ((await loadAudio ('kick 2.wav'))!.chans[0].length).toBe (3);
    expect (await importFile ('texto.wav', new TextEncoder().encode ('nada'))).toBeNull();
  });
});

describe ('clipes de áudio no arquivo do app', () => {
  it ('lê início, tamanho, o ponto do arquivo e o volume do clipe', () => {
    const p = parseImpdaw (`<EDIT><TEMPOSEQUENCE><TEMPO startBeat="0.0" bpm="120.0"/></TEMPOSEQUENCE>
      <TRACK id="5" name="Voz" impKind="audio"><AUDIOCLIP name="Tomada" start="2.0" length="0.4" offset="0.1" id="7" source="../X - áudio/tomada 1.wav" gain="-3.0"/></TRACK></EDIT>`);
    const c = p.tracks[0].clips[0] as AudioClip;
    expect (c).toMatchObject ({ type: 'audio', name: 'Tomada', start: 4, length: 0.8, offset: 0.1, gain: -3, source: '../X - áudio/tomada 1.wav' });
    expect (baseName (c.source)).toBe ('tomada 1.wav');
  });

  it ('escreve de volta, com o caminho do zip para os sons que vão junto', () => {
    const p = createDemo();
    const t = newTrack (p, 'audio', 'Voz');
    t.clips.push ({ type: 'audio', id: 'a1', name: 'Gravação 1', start: 8, length: 6, source: 'Gravação 1.wav', offset: 0.25, gain: 2.5 });
    t.clips.push ({ type: 'audio', id: 'a2', name: 'Do app', start: 16, length: 2, source: '/Users/x/voz.wav' });
    const xml = toImpdaw (p, { source: s => (s === 'Gravação 1.wav' ? `Sem título - áudio/${s}` : s) });
    expect (xml).toContain ('source="Sem título - áudio/Gravação 1.wav" gain="2.5"');
    expect (xml).toContain ('offset="0.25"');
    expect (xml).toContain ('source="/Users/x/voz.wav"');
    const back = parseImpdaw (xml).tracks.find (x => x.name === 'Voz')!;
    expect (back.clips[0]).toMatchObject ({ start: 8, length: 6, offset: 0.25, gain: 2.5 });
    expect (songLength (parseImpdaw (xml))).toBe (20);
  });
});

describe ('voz gravada na LITE, aberta no app', () => {
  it ('escreve o .zip do Salvar (ImpTests abre com o app: o som acha o lugar e toca)', async () => {
    const p = createDemo();
    p.name = 'lite-audio';
    const voz = newTrack (p, 'audio', 'Voz');
    voz.vocal = 'pop'; voz.reverb = -14;
    voz.clips.push ({ type: 'audio', id: 'g1', name: 'Gravação 1', start: 2, length: 2, source: 'Gravação 1 (abcd).wav', offset: 0.25, gain: -6 });
    // 1.25 s at 16 kHz: a quarter second of silence (the clip skips it), then an A
    const sr = 16000;
    const tone = Float32Array.from ({ length: sr * 1.25 }, (_, i) => (i < sr / 4 ? 0 : 0.5 * Math.sin (2 * Math.PI * 440 * i / sr)));
    const folder = 'lite-audio - áudio';
    const zip = writeZip ([{ name: 'lite-audio.impdaw', data: new TextEncoder().encode (toImpdaw (p, { source: s => `${folder}/${s}` })) },
                           { name: `${folder}/Gravação 1 (abcd).wav`, data: wav24Bytes ([tone], sr) }], new Date (2026, 11, 17, 12, 0, 0));
    if (process.env.UPDATE_FIXTURES) writeFileSync (fixturePath ('lite-audio.zip'), zip);
    expect ([...zip]).toEqual ([...fixture ('lite-audio.zip')]);
    const back = await readZip (zip);
    expect (new TextDecoder().decode (back[0].data)).toContain ('source="lite-audio - áudio/Gravação 1 (abcd).wav" gain="-6"');
  });
});

describe ('gravação', () => {
  it ('tira a latência: o que foi cantado junto com o que se ouviu cai no lugar', () => {
    const sr = 48000;
    // The input started 0.2 s before the song; a hit sung exactly on beat 1 (song start, 1.0 s on the context)
    // comes in 30 ms later (latency)
    const chans = [new Float32Array (sr * 2)];
    const firstTime = 0.8, startTime = 1.0, latency = 0.03;
    chans[0][Math.round ((startTime + latency - firstTime) * sr)] = 1;
    const out = trimTake ({ chans, sampleRate: sr, firstTime }, startTime, latency);
    expect (out[0][0]).toBe (1);
    expect (out[0].length).toBe (sr * 2 - Math.round (0.23 * sr));
  });
});
