// The project's sound files: recordings and imported audio. Kept in the browser by file name
// (IndexedDB between visits, decoded in memory while the page is open). A clip's source is the
// path the app reads; the file is found by its name alone, so a project from the app finds its
// sounds whatever folder they were in.
import { decodeWav, wav24Bytes } from './wav';

export interface AudioData { sampleRate: number; chans: Float32Array[] }

/** Min and max of every `bucket` samples (all channels), for drawing the waveform. */
export interface Peaks { bucket: number; min: Float32Array; max: Float32Array; sampleRate: number; frames: number }

export const baseName = (source: string) => source.split (/[\\/]/).pop() ?? source;
export const audioExtensions = /\.(wav|wave|aif|aiff|mp3|ogg|oga|opus|flac|m4a|aac|webm)$/i;

const decoded = new Map<string, AudioData>();
const peaks = new Map<string, Peaks>();
const loading = new Map<string, Promise<AudioData | null>>();
const memory = new Map<string, Uint8Array>();
const missing = new Set<string>();   // asked for, but the browser doesn't have it   // when there is no IndexedDB (tests, private windows)

// ---------------------------------------------------------------- IndexedDB

let dbPromise: Promise<IDBDatabase | null> | null = null;
function db(): Promise<IDBDatabase | null> {
  if (!dbPromise)
    dbPromise = new Promise (resolve => {
      try {
        if (typeof indexedDB === 'undefined') { resolve (null); return; }
        const req = indexedDB.open ('imp-lite', 1);
        req.onupgradeneeded = () => req.result.createObjectStore ('audio');
        req.onsuccess = () => resolve (req.result);
        req.onerror = () => resolve (null);
      } catch { resolve (null); }
    });
  return dbPromise;
}

async function dbGet (name: string): Promise<Uint8Array | null> {
  const d = await db();
  if (!d) return memory.get (name) ?? null;
  return new Promise (resolve => {
    const req = d.transaction ('audio').objectStore ('audio').get (name);
    req.onsuccess = () => resolve (req.result instanceof Uint8Array ? req.result : req.result instanceof ArrayBuffer ? new Uint8Array (req.result) : null);
    req.onerror = () => resolve (null);
  });
}

async function dbPut (name: string, bytes: Uint8Array): Promise<void> {
  const d = await db();
  if (!d) { memory.set (name, bytes); return; }
  await new Promise<void> ((resolve, reject) => {
    const tr = d.transaction ('audio', 'readwrite');
    tr.objectStore ('audio').put (bytes, name);
    tr.oncomplete = () => resolve();
    tr.onerror = () => reject (tr.error ?? new Error ('Não deu para guardar o áudio no navegador.'));
  });
}

async function dbHas (name: string): Promise<boolean> {
  const d = await db();
  if (!d) return memory.has (name);
  return new Promise (resolve => {
    const req = d.transaction ('audio').objectStore ('audio').count (name);
    req.onsuccess = () => resolve (req.result > 0);
    req.onerror = () => resolve (false);
  });
}

// ---------------------------------------------------------------- the store

function remember (name: string, data: AudioData) {
  decoded.set (name, data);
  missing.delete (name);
  peaks.delete (name);
}

/** Keeps a sound (a recording or an imported file, already decoded) as a 24-bit WAV under this name. */
export async function putAudio (name: string, data: AudioData): Promise<void> {
  await dbPut (name, wav24Bytes (data.chans, data.sampleRate));
  remember (name, data);
}

/** Keeps a file's bytes: a WAV as it is, under its name; anything else the browser decodes, made a
    WAV under the same name with ".wav". Returns the name it got, null if it isn't a sound the browser reads. */
export async function putFile (name: string, bytes: Uint8Array): Promise<string | null> {
  const wav = decodeWav (bytes);
  if (wav) {
    await dbPut (name, bytes);
    remember (name, wav);
    return name;
  }
  const data = await decodeOther (bytes);
  if (!data) return null;
  const dot = name.lastIndexOf ('.');
  const target = await uniqueName (dot > 0 ? name.slice (0, dot) : name);
  await putAudio (target, data);
  return target;
}

/** MP3, AAC, Ogg, FLAC...: the browser's own decoder. */
async function decodeOther (bytes: Uint8Array): Promise<AudioData | null> {
  if (typeof OfflineAudioContext === 'undefined') return null;
  try {
    const ctx = new OfflineAudioContext (1, 1, 44100);
    const b = await ctx.decodeAudioData (bytes.slice().buffer);
    return { sampleRate: b.sampleRate, chans: Array.from ({ length: b.numberOfChannels }, (_, c) => b.getChannelData (c).slice()) };
  } catch { return null; }
}

/** The file's bytes (for saving the project with its sounds, or sending it to the room). */
export async function getBytes (source: string): Promise<Uint8Array | null> {
  return dbGet (baseName (source));
}

export const hasAudio = (source: string) => dbHas (baseName (source));

/** The decoded sound, if it is already in memory. */
export const readyAudio = (source: string): AudioData | null => decoded.get (baseName (source)) ?? null;

/** Decodes a sound from the store (once). Null when the browser doesn't have it. */
export function loadAudio (source: string): Promise<AudioData | null> {
  const name = baseName (source);
  const have = decoded.get (name);
  if (have) return Promise.resolve (have);
  let p = loading.get (name);
  if (!p) {
    p = dbGet (name).then (bytes => {
      const data = bytes ? decodeWav (bytes) : null;
      if (data) remember (name, data);
      else missing.add (name);
      loading.delete (name);
      return data;
    });
    loading.set (name, p);
  }
  return p;
}

/** A file name not used yet: "kick.wav", then "kick 2.wav"; numbered: "Gravação 1.wav", "Gravação 2.wav". */
export async function uniqueName (base: string, ext = '.wav', numbered = false): Promise<string> {
  const clean = base.replace (/[\\/:*?"<>|]/g, '-').trim() || 'Áudio';
  for (let n = numbered ? 1 : 0; ; ++n) {
    if (n === 1 && !numbered) continue;
    const name = n === 0 ? `${clean}${ext}` : `${clean} ${n}${ext}`;
    if (!decoded.has (name) && !(await dbHas (name))) return name;
  }
}

const sameBytes = (a: Uint8Array, b: Uint8Array) => a.length === b.length && a.every ((x, i) => x === b[i]);

/** Brings in a file that came with a project (a .zip, the room): under its own name, unless the
    browser already has another sound by that name. Returns the name it got, null if it isn't a sound. */
export async function importFile (name: string, bytes: Uint8Array): Promise<string | null> {
  const have = await dbGet (name);
  if (have && sameBytes (have, bytes)) return (await loadAudio (name)) ? name : null;
  if (!have) return putFile (name, bytes);
  const dot = name.lastIndexOf ('.');
  return putFile (await uniqueName (dot > 0 ? name.slice (0, dot) : name, dot > 0 ? name.slice (dot) : ''), bytes);
}

/** The clip's file was looked for and isn't in this browser. */
export const isMissing = (source: string) => missing.has (baseName (source));

/** The sound's length in seconds (0 if not loaded). */
export function audioSeconds (source: string): number {
  const d = readyAudio (source);
  return d && d.chans.length ? d.chans[0].length / d.sampleRate : 0;
}

export function peaksOf (source: string): Peaks | null {
  const name = baseName (source);
  const have = peaks.get (name);
  if (have) return have;
  const d = decoded.get (name);
  if (!d || !d.chans.length) return null;
  const frames = d.chans[0].length, bucket = 256;
  const count = Math.ceil (frames / bucket);
  const min = new Float32Array (count), max = new Float32Array (count);
  for (let k = 0; k < count; ++k) {
    let lo = 0, hi = 0;
    const end = Math.min (frames, (k + 1) * bucket);
    for (const ch of d.chans)
      for (let i = k * bucket; i < end; ++i) { const x = ch[i]; if (x < lo) lo = x; else if (x > hi) hi = x; }
    min[k] = lo; max[k] = hi;
  }
  const p = { bucket, min, max, sampleRate: d.sampleRate, frames };
  peaks.set (name, p);
  return p;
}

/** For tests: forget what is in memory (the store keeps it). */
export function forgetDecoded() { decoded.clear(); peaks.clear(); loading.clear(); }
