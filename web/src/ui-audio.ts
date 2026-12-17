// Audio in the LITE: recording a voice into an audio track, bringing in sound files (drop them
// on the arrangement or use Importar), the clip's waveform, and the audio clip's panel.
import type { App } from './ui-context';
import { el } from './ui-context';
import { AudioClip, Project, Track, dbToGain, gainToDb, newId, newTrack } from './project';
import { AudioRecorder, extraLatencyMs, setExtraLatencyMs, trimTake } from './recorder';
import { audioExtensions, audioSeconds, baseName, isMissing, peaksOf, putAudio, putFile, readyAudio, uniqueName } from './audio';

const $ = (id: string) => document.getElementById (id)!;
const inputKey = 'imp-lite-input';

let recorder: AudioRecorder | null = null;
let rec: { track: Track; from: number; startTime: number } | null = null;
let starting = false;

export const isRecordingAudio = () => !!rec || starting;

const round = (x: number) => Math.round (x * 1e4) / 1e4;

/** A short random tag in the file's name: two people's "Gravação 1" are never taken for the same file
    (in a room each browser keeps the files by name). */
const tag = () => Array.from (crypto.getRandomValues (new Uint8Array (4)), b => 'abcdefghijkmnpqrstuvwxyz23456789'[b % 32]).join ('');

/** The next "Gravação N" of the song. */
function nextTakeName (p: Project): string {
  let n = 0;
  for (const t of p.tracks) for (const c of t.clips) { const m = /^Gravação (\d+)$/.exec (c.name); if (m) n = Math.max (n, Number (m[1])); }
  return `Gravação ${n + 1}`;
}
const secondsToBeats = (p: Project, s: number) => round (s * p.bpm / 60);

/** The audio track to record into: the selected one, else the first, else a new "Voz". */
export function recordTarget (app: App): Track {
  const p = app.project();
  const sel = app.selectedTrack();
  if (sel?.kind === 'audio') return sel;
  const first = p.tracks.find (t => t.kind === 'audio');
  if (first) return first;
  app.remember();
  const t = newTrack (p, 'audio', 'Voz');
  t.vocal = 'pop';
  t.reverb = -14;
  app.changed (false);
  return t;
}

/** Gravar on an audio track: plays from the playhead (straight through, no loop) and records the input. */
export async function startAudioRecording (app: App, track: Track) {
  if (rec || starting) return;
  starting = true;
  const player = app.player;
  try {
    const ctx = await player.ensureContext();
    await ctx.resume();
    recorder = new AudioRecorder();
    await recorder.open (ctx, localStorage.getItem (inputKey) || undefined);
    const from = player.position();
    player.ignoreLoop = true;
    await player.play (from);
    rec = { track, from, startTime: player.timeOfBeat (from) };
    app.select (track, app.selectedClip());
    $ ('record').classList.add ('on');
    app.status (`Gravando em ${track.name}${recorder.inputName ? ` (${recorder.inputName})` : ''}`);
  } catch (err) {
    player.ignoreLoop = false;
    void recorder?.close();
    recorder = null;
    alert ((err as Error).message);
  } finally {
    starting = false;
  }
}

/** Stops: the take (latency taken out) becomes a clip where the recording started. */
export async function finishAudioRecording (app: App) {
  const r = rec, input = recorder;
  if (!r || !input) return;
  rec = null; recorder = null;
  const player = app.player;
  const latency = input.latency();
  if (player.playing) player.stop (false);
  player.ignoreLoop = false;
  $ ('record').classList.remove ('on');
  const take = await input.close();
  const chans = take ? trimTake (take, r.startTime, latency) : [];
  if (!take || !chans.length || chans[0].length < take.sampleRate * 0.2) { app.status ('Nada gravado'); app.changed (false); return; }
  const p = app.project();
  const clipName = nextTakeName (p);
  const name = await uniqueName (`${clipName} (${tag()})`);
  try {
    await putAudio (name, { sampleRate: take.sampleRate, chans });
  } catch (err) {
    alert (`Não deu para guardar a gravação no navegador: ${(err as Error).message}`);
    return;
  }
  const seconds = chans[0].length / take.sampleRate;
  const clip: AudioClip = { type: 'audio', id: newId(), name: clipName, start: round (r.from), length: secondsToBeats (p, seconds), source: name };
  app.remember();
  r.track.clips.push (clip);
  app.select (r.track, clip);
  app.status (`${clip.name}: ${seconds.toFixed (1).replace ('.', ',')} s`);
}

/** Every frame: the transport stopped (Stop, space) ends the recording too. */
export function tickAudio (app: App) {
  if (rec && !app.player.playing) void finishAudioRecording (app);
}

/** The take growing on its track while recording. */
export function drawLiveTake (g: CanvasRenderingContext2D, app: App, beatToX: (b: number) => number, rulerH: number, trackH: number) {
  if (!rec || !recorder) return;
  const p = app.project();
  const i = p.tracks.indexOf (rec.track);
  if (i < 0) return;
  const now = app.player.position();
  const x0 = beatToX (rec.from), x1 = beatToX (Math.max (rec.from, now));
  const top = rulerH + i * trackH + 3, h = trackH - 6;
  g.fillStyle = 'rgba(229,57,53,0.35)'; g.fillRect (x0, top, Math.max (2, x1 - x0), h);
  g.fillStyle = '#e53935'; g.fillRect (x0, top, Math.max (2, x1 - x0), 15);
  g.fillStyle = '#fff'; g.font = '600 11px system-ui'; g.fillText ('Gravando', x0 + 4, top + 11);
  const bps = p.bpm / 60, latency = recorder.latency(), mid = top + 17 + (h - 19) / 2;
  g.fillStyle = '#ffcdd2';
  for (const b of recorder.live) {
    const beat = rec.from + (b.time - latency - rec.startTime) * bps;
    if (beat < rec.from) continue;
    const a = Math.min (1, b.peak) * (h - 21) / 2;
    g.fillRect (beatToX (beat), mid - a, 2, Math.max (1, 2 * a));
  }
}

/** The clip's waveform inside its box (or why it's silent). */
export function drawAudioClip (g: CanvasRenderingContext2D, p: Project, c: AudioClip, x: number, w: number, top: number, h: number, pxPerBeat: number) {
  const peaks = peaksOf (c.source);
  if (!peaks) {
    g.fillStyle = '#8b9099'; g.font = '11px system-ui';
    g.fillText (isMissing (c.source) ? `sem o arquivo ${baseName (c.source)}` : 'carregando...', x + 4, top + h / 2 + 4);
    return;
  }
  const spb = 60 / p.bpm, gain = c.gain ? dbToGain (c.gain) : 1;
  const mid = top + h / 2, half = h / 2 - 1;
  g.fillStyle = '#cfd8dc';
  const startX = Math.max (x, -1e9);
  for (let px = 0; px < w; ++px) {
    const t0 = (c.offset ?? 0) + (px / pxPerBeat) * spb, t1 = t0 + spb / pxPerBeat;
    const k0 = Math.floor (t0 * peaks.sampleRate / peaks.bucket), k1 = Math.max (k0 + 1, Math.ceil (t1 * peaks.sampleRate / peaks.bucket));
    if (k0 >= peaks.min.length) break;
    let lo = 0, hi = 0;
    for (let k = k0; k < Math.min (k1, peaks.min.length); ++k) { if (peaks.min[k] < lo) lo = peaks.min[k]; if (peaks.max[k] > hi) hi = peaks.max[k]; }
    const yHi = mid - Math.min (1, hi * gain) * half, yLo = mid - Math.max (-1, lo * gain) * half;
    g.fillRect (startX + px, yHi, 1, Math.max (1, yLo - yHi));
  }
}

/** Brings sound files into the song: on `track` (or a new audio track per file) from `atBeat`, one after the other. */
/** Keeps a sound file in this browser under a name of its own ("kick (k3f9).wav"). Returns the
    stored name and the name to show, or null when the browser can't read it. */
export async function storeSoundFile (f: File): Promise<{ name: string; stem: string } | null> {
  const dot = f.name.lastIndexOf ('.');
  const stem = dot > 0 ? f.name.slice (0, dot) : f.name, ext = dot > 0 ? f.name.slice (dot) : '.wav';
  const name = await putFile (await uniqueName (`${stem} (${tag()})`, ext), new Uint8Array (await f.arrayBuffer())).catch (() => null);
  return name ? { name, stem } : null;
}

export const isSoundFile = (f: File) => audioExtensions.test (f.name) || f.type.startsWith ('audio/');

export async function importAudioFiles (app: App, files: File[], track: Track | null, atBeat: number) {
  const sounds = files.filter (isSoundFile);
  if (!sounds.length) return;
  app.status ('Trazendo o áudio...');
  const p = app.project();
  const added: { track: Track; clip: AudioClip }[] = [];
  let at = atBeat;
  const failed: string[] = [];
  for (const f of sounds) {
    const stored = await storeSoundFile (f);
    if (!stored) { failed.push (f.name); continue; }
    const { name, stem } = stored;
    const seconds = audioSeconds (name);
    const clip: AudioClip = { type: 'audio', id: newId(), name: stem, start: round (at), length: Math.max (0.25, secondsToBeats (p, seconds)), source: name };
    added.push ({ track: track as Track, clip });
    if (track) at += clip.length;
  }
  if (added.length) {
    app.remember();
    for (const a of added) {
      if (!a.track) a.track = newTrack (p, 'audio', a.clip.name);
      a.track.clips.push (a.clip);
    }
    const last = added[added.length - 1];
    app.select (last.track, last.clip);
    app.status (added.length === 1 ? `${last.clip.name} no compasso ${Math.floor (last.clip.start / 4) + 1}` : `${added.length} sons trazidos`);
  }
  if (failed.length) alert (`O navegador não conseguiu ler: ${failed.join (', ')}`);
}

/** A file chooser for sound files. */
export function chooseAudioFiles (onFiles: (files: File[]) => void) {
  const input = el ('input', { type: 'file', accept: 'audio/*,.wav,.aif,.aiff,.mp3,.ogg,.flac,.m4a', multiple: true });
  input.onchange = () => { if (input.files?.length) onFiles ([...input.files]); };
  input.click();
}

/** The editor panel of an audio clip: its file, its volume, and the recording settings. */
export function renderAudioClipPanel (app: App, c: AudioClip, title: HTMLElement, body: HTMLElement) {
  const p = app.project();
  const d = readyAudio (c.source);
  const fileInfo = d
    ? `${baseName (c.source)}: ${(d.chans[0].length / d.sampleRate).toFixed (1).replace ('.', ',')} s, ${Math.round (d.sampleRate / 100) / 10} kHz, ${d.chans.length === 1 ? 'mono' : 'estéreo'}`
    : isMissing (c.source) ? `${baseName (c.source)}: o arquivo não está neste navegador (abra o .zip do projeto, com os sons)` : baseName (c.source);
  const gainOut = el ('span', { class: 'dim', text: `${(c.gain ?? 0).toFixed (1).replace ('.', ',')} dB` });
  const gain = el ('input', { type: 'range', min: -24, max: 12, step: 0.5, value: c.gain ?? 0, title: 'Volume do clipe' });
  gain.onpointerdown = () => app.remember();
  gain.oninput = () => {
    const v = Number (gain.value);
    if (Math.abs (v) < 0.01) delete c.gain; else c.gain = v;
    gainOut.textContent = `${v.toFixed (1).replace ('.', ',')} dB`;
    app.changed (false);
  };
  const fit = el ('button', { text: 'Tamanho do som', title: 'O clipe do começo ao fim do arquivo' });
  fit.disabled = !d;
  fit.onclick = () => {
    if (!d) return;
    app.remember();
    c.length = Math.max (0.25, secondsToBeats (p, d.chans[0].length / d.sampleRate - (c.offset ?? 0)));
    app.changed();
  };
  const normal = el ('button', { text: 'Normalizar', title: 'O volume do clipe para o pico chegar a -1 dB' });
  normal.disabled = !d;
  normal.onclick = () => {
    if (!d) return;
    let peak = 0;
    for (const ch of d.chans) for (const x of ch) { const a = Math.abs (x); if (a > peak) peak = a; }
    if (peak <= 0) return;
    app.remember();
    const v = Math.round ((-1 - gainToDb (peak)) * 10) / 10;
    if (Math.abs (v) < 0.05) delete c.gain; else c.gain = v;
    app.changed();
  };
  title.append (el ('span', { class: 'dim', text: 'Volume do clipe' }), gain, gainOut, fit, normal);

  body.innerHTML = '';
  const inputs = el ('select', { title: 'De onde vem o som gravado' });
  inputs.add (new Option ('Entrada padrão do sistema', ''));
  const fillInputs = async () => {
    const list = await AudioRecorder.inputs();
    const chosen = localStorage.getItem (inputKey) ?? '';
    inputs.length = 1;
    list.forEach ((dev, i) => { if (dev.deviceId && dev.deviceId !== 'default') inputs.add (new Option (dev.label || `Entrada ${i + 1}`, dev.deviceId, false, dev.deviceId === chosen)); });
  };
  void fillInputs();
  inputs.onfocus = () => void fillInputs();
  inputs.onchange = () => localStorage.setItem (inputKey, inputs.value);
  const lat = el ('input', { type: 'number', min: -500, max: 500, step: 1, value: extraLatencyMs(), title: 'Milissegundos' });
  lat.style.width = '5em';
  lat.onchange = () => setExtraLatencyMs (Number (lat.value) || 0);
  body.append (el ('div', { class: 'audio-panel' },
    el ('p', { text: fileInfo }),
    el ('p', { class: 'dim', text: 'Arraste o clipe para mover, as bordas cortam o começo e o fim. Ctrl/Cmd + D duplica, Delete apaga.' }),
    el ('h3', { text: 'Gravação' }),
    el ('label', {}, 'Entrada ', inputs),
    el ('label', {}, ' Ajuste da latência ', lat, ' ms'),
    el ('p', { class: 'dim', text: 'Gravar com uma faixa de áudio selecionada grava a entrada a partir do cursor. Use fones: o som da música não pode voltar para o microfone. Se a voz gravada ficar atrasada em relação à batida, aumente o ajuste; se ficar adiantada, diminua.' })));
}
