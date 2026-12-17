// Playing the song: a look-ahead scheduler for live playback, offline renders for export and
// "Masterizar". Each track is a strip (its sound, volume, pan, mute) into a bus (and the reverb
// by its send); instrument racks give a strip per layer. The bus goes through the master chain
// (master.ts): live inside an audio worklet, in exports on the rendered mix. The app's Wavetable
// and Granular synths run in the 'imp-synth' worklet; LFOs and macros move controls on time.
import { clipFeel } from './grooves';
import { AudioClip, Clip, Layer, MasterSettings, NoteExpr, Pad, PlayEvent, Project, Track, clipEvents, dbToGain, defaultMaster, eventsBetween, kitSound, padFor, padsOf, songLength } from './project';
import { ExprKey, ExprTimeline, Release, exprTimeline, playSynthNote, stepParam } from './sound';
import { bufferFor, loadInstrument, loadKit, loadWavetable, readyInstrument, readyKit, readyWavetable } from './samples';
import type { InstrumentSound } from './dsp';
import { applyMaster } from './master';
import { Target, measureBalance, measureIntegrated, measurePeakDb, masteringShelves } from './loudness';
import { SynthSettings, paramsOf } from './synths';
import { SynthEvent, granularSoundOf } from './synth-dsp';
import type { SynthOptions } from './synth-worklet';
import { baseOf, linksByTarget, modulationAt, valueOf } from './modulation';
import { SessionPlayer, loopLength } from './session';
import { AudioData, isMissing, loadAudio, readyAudio } from './audio';
import workletUrl from './master-worklet.ts?worker&url';
import synthWorkletUrl from './synth-worklet.ts?worker&url';
import fxWorkletUrl from './fx-worklet.ts?worker&url';
import type { SongClock } from './fx-worklet';
import { FxChain, activeEffects, buildEffects, connectSidechains, fxKey, hasAppVocalChain, needsFxWorklet, rebindEffects, sendSong, updateEffects } from './fx-graph';

export { encodeWav, wavBytes } from './wav';

// ---------------------------------------------------------------- sounds

const kitOf = (t: Track) => t.kit ?? 'eletronico';

/** What a track or a layer plays. */
export interface Sound { preset?: string; instrument?: string; synth?: SynthSettings }

export const trackSound = (t: Track): Sound =>
  (t.synth ? { synth: t.synth } : t.instrument ? { instrument: t.instrument } : { preset: t.preset });

/** The sounds an instrument track plays: its own, or its layers'. */
export const soundsOf = (t: Track): Sound[] =>
  (t.kind !== 'instrument' ? [] : t.rack?.layers.length ? t.rack.layers : [trackSound (t)]);

function loadSound (s: Sound): Promise<unknown> | null {
  if (s.synth?.type === 'wavetable') return Promise.all ([loadWavetable (s.synth.tableA ?? 'basico'), loadWavetable (s.synth.tableB ?? 'vogais')]);
  if (s.synth?.type === 'granular') return loadInstrument (s.synth.source ?? 'coral');
  if (s.instrument) return loadInstrument (s.instrument);
  return null;
}

function soundReady (s: Sound): boolean {
  if (s.synth?.type === 'wavetable') return !!readyWavetable (s.synth.tableA ?? 'basico') && !!readyWavetable (s.synth.tableB ?? 'vogais');
  if (s.synth?.type === 'granular') return !!readyInstrument (s.synth.source ?? 'coral');
  if (s.instrument) return !!readyInstrument (s.instrument);
  return true;
}

/** The kits and sound files a drum track's pads play. */
function drumSounds (t: Track): { kits: string[]; files: string[] } {
  const kits = new Set ([kitOf (t)]), files = new Set<string>();
  for (const pad of padsOf (t))
    if (pad.sample) { const k = kitSound (pad.sample); if (k) kits.add (k.kit); else files.add (pad.sample); }
  return { kits: [...kits], files: [...files] };
}

const loadDrums = (t: Track) => { const d = drumSounds (t); return [...d.kits.map (loadKit), ...d.files.map (loadAudio)]; };
const drumsReady = (t: Track) => { const d = drumSounds (t); return d.kits.every (k => !!readyKit (k)) && d.files.every (f => !!readyAudio (f) || isMissing (f)); };

/** Makes every sample and table the project plays (library instruments, drum kits, wavetables). */
export async function prepareSounds (p: Project): Promise<void> {
  await Promise.all ([...p.tracks.flatMap (t => (t.kind === 'drums' ? loadDrums (t) : soundsOf (t).map (loadSound))),
                      ...audioClips (p).map (c => loadAudio (c.source)), ...irFiles (p).map (loadAudio)]);
}

export const soundsReady = (p: Project) => p.tracks.every (t => (t.kind === 'drums' ? drumsReady (t) : soundsOf (t).every (soundReady)))
  && audioClips (p).every (c => !!readyAudio (c.source) || isMissing (c.source))
  && irFiles (p).every (f => !!readyAudio (f) || isMissing (f));

/** The impulse response files of the convolution reverbs that play. */
const irFiles = (p: Project) => p.tracks.flatMap (t => activeEffects (t).filter (e => e.room === -1 && e.irFile).map (e => e.irFile!));

/** The arrangement's audio clips. */
const audioClips = (p: Project) => p.tracks.flatMap (t => t.clips.filter ((c): c is AudioClip => c.type === 'audio'));

const impulses = new WeakMap<BaseAudioContext, AudioBuffer>();

/** The reverb's room: 2.2 s of decaying noise that darkens as it fades, after 15 ms. */
function reverbImpulse (ctx: BaseAudioContext): AudioBuffer {
  let b = impulses.get (ctx);
  if (b) return b;
  const sr = ctx.sampleRate, decay = 2.2, predelay = Math.round (0.015 * sr), n = Math.round ((decay + 0.4) * sr);
  b = ctx.createBuffer (2, n, sr);
  let seed = 22222;
  for (let c = 0; c < 2; ++c) {
    const d = b.getChannelData (c);
    let lp = 0, energy = 0;
    for (let i = predelay; i < n; ++i) {
      seed = (Math.imul (seed, 1664525) + 1013904223) | 0;
      const t = (i - predelay) / sr;
      const white = (seed >>> 0) / 0x80000000 - 1;
      const cutoff = 9000 * Math.exp (-t * 1.2) + 1500;                 // highs die first (damping)
      lp += (white - lp) * (1 - Math.exp (-2 * Math.PI * cutoff / sr));
      const v = lp * Math.exp (-6.9 * t / decay) * Math.min (1, t / 0.008);
      d[i] = v;
      energy += v * v;
    }
    const scale = Math.sqrt (1.6 / Math.max (1e-9, energy));
    for (let i = 0; i < n; ++i) d[i] *= scale;
  }
  impulses.set (ctx, b);
  return b;
}

// ---------------------------------------------------------------- worklets

const workletReady = new WeakMap<BaseAudioContext, Promise<boolean>>();
const synthReady = new WeakMap<BaseAudioContext, Promise<boolean>>();
const fxReady = new WeakMap<BaseAudioContext, Promise<boolean>>();

function loadWorklet (ctx: BaseAudioContext, url: string, cache: WeakMap<BaseAudioContext, Promise<boolean>>): Promise<boolean> {
  let p = cache.get (ctx);
  if (!p) {
    p = ctx.audioWorklet ? ctx.audioWorklet.addModule (url).then (() => true, () => false) : Promise.resolve (false);
    cache.set (ctx, p);
  }
  return p;
}

/** The options a synth node starts with: its tables or its sound, and (offline) all its notes. */
function synthOptions (s: SynthSettings, sampleRate: number, events: SynthEvent[] = []): SynthOptions {
  const o: SynthOptions = { type: s.type, voiceMode: s.voiceMode, filterType: s.filterType ?? 0, events };
  if (s.type === 'wavetable') o.tables = [readyWavetable (s.tableA ?? 'basico') ?? null, readyWavetable (s.tableB ?? 'vogais') ?? null];
  else {
    const inst = readyInstrument (s.source ?? 'coral');
    o.sound = inst ? granularSoundOf (inst.zones, 44100) : null;
  }
  void sampleRate;
  return o;
}

// ---------------------------------------------------------------- mixer

/** A sound's way out: its synth (if any), volume and pan. */
interface Strip {
  sound: Sound;
  input: GainNode;
  vol: GainNode;
  tail: AudioNode;           // what feeds the fader: the input, or the end of the vocal chain and the effects
  pan: StereoPannerNode;
  synth: AudioWorkletNode | null;
  synthKey: string;          // tables or source the node has
  pending: SynthEvent[];     // offline: notes collected before the node is made
}

interface Chain {
  track: Track;
  strip: Strip;              // the track: its own sound (no rack), volume and pan
  layers: Strip[];           // rack layers, into the track's input
  mute: GainNode;
  send: GainNode;
  noteStarts: number[];      // recent note starts (context seconds), for LFOs that restart on each note
  drums: DrumVoice[];        // drum hits that may still be ringing (chokes and gated pads stop them)
  fx: FxChain | null;        // the track's effects
}

interface Mixer { bus: GainNode; chains: Map<string, Chain>; nodes: AudioNode[]; offline: boolean; key: string; sources: AudioBufferSourceNode[] }

/** Between the strip's tail and its fader: `first` takes the sound, `last` gives it to the fader. */
function insertBeforeFader (strip: Strip, first: AudioNode, last: AudioNode) {
  strip.tail.disconnect (strip.vol);
  strip.tail.connect (first);
  last.connect (strip.vol);
  strip.tail = last;
}

const synthKey = (s: SynthSettings | undefined) => (s ? `${s.type}:${s.tableA}:${s.tableB}:${s.source}` : '');

/** When this changes the mixer is made again (tracks, sounds, layers). */
export const mixerKey = (p: Project) => JSON.stringify (p.tracks.map (t => [t.id, t.kind, t.vocal ?? (hasAppVocalChain (t) ? 'app' : ''), fxKey (t),
                                                                              soundsOf (t).map (s => s.synth ? s.synth.type : s.instrument ? 'i' : 'p')]));

function makeStrip (ctx: BaseAudioContext, sound: Sound, volume: number, pan: number, out: AudioNode, offline: boolean, live: boolean, nodes: AudioNode[]): Strip {
  const input = ctx.createGain(), vol = ctx.createGain(), p = ctx.createStereoPanner();
  vol.gain.value = volume;
  p.pan.value = Math.max (-1, Math.min (1, pan));
  input.connect (vol).connect (p).connect (out);
  nodes.push (input, vol, p);
  const strip: Strip = { sound, input, vol, tail: input, pan: p, synth: null, synthKey: soundReady (sound) ? synthKey (sound.synth) : '', pending: [] };
  if (sound.synth && !offline && live) strip.synth = makeSynthNode (ctx, strip, []);
  return strip;
}

function makeSynthNode (ctx: BaseAudioContext, strip: Strip, events: SynthEvent[]): AudioWorkletNode | null {
  const s = strip.sound.synth!;
  try {
    const node = new AudioWorkletNode (ctx, 'imp-synth', { numberOfInputs: 0, numberOfOutputs: 1, outputChannelCount: [2],
                                                           processorOptions: synthOptions (s, ctx.sampleRate, events) });
    for (const d of paramsOf (s.type)) node.parameters.get (d.id)!.value = s.p[d.id] ?? d.def;
    node.connect (strip.input);
    return node;
  } catch {
    return null;   // no worklets here: the synth stays quiet
  }
}

function buildMixer (ctx: BaseAudioContext, p: Project, out: AudioNode, offline: boolean, synths: boolean, fxOk: boolean, song: SongClock): Mixer {
  const nodes: AudioNode[] = [];
  const bus = ctx.createGain();
  bus.connect (out);
  const reverbIn = ctx.createGain();
  const convolver = ctx.createConvolver();
  convolver.normalize = false;
  convolver.buffer = reverbImpulse (ctx);
  reverbIn.connect (convolver).connect (bus);
  nodes.push (bus, reverbIn, convolver);
  const chains = new Map<string, Chain>();
  for (const t of p.tracks) {
    const mute = ctx.createGain();
    mute.gain.value = t.muted ? 0 : 1;
    mute.connect (bus);
    const send = ctx.createGain();   // post-fader, like the app's sends
    send.gain.value = t.reverb !== undefined ? dbToGain (t.reverb) : 0;
    mute.connect (send).connect (reverbIn);
    nodes.push (mute, send);
    const layered = t.kind === 'instrument' && !!t.rack?.layers.length;
    const strip = makeStrip (ctx, layered ? {} : trackSound (t), t.volume, t.pan ?? 0, mute, offline, synths && t.kind === 'instrument' && !layered, nodes);
    if (t.kind === 'audio' && (t.vocal || hasAppVocalChain (t))) insertVocalChain (ctx, strip, nodes);
    let fx: FxChain | null = null;
    if (activeEffects (t).length) {
      const into = ctx.createGain(), back = ctx.createGain();
      nodes.push (into, back);
      insertBeforeFader (strip, into, back);
      fx = buildEffects (ctx, t, into, back, fxOk, song, nodes);
    }
    const layers = layered ? t.rack!.layers.map (l => makeStrip (ctx, l, l.volume, l.pan, strip.input, offline, synths, nodes)) : [];
    chains.set (t.id, { track: t, strip, layers, mute, send, noteStarts: [], drums: [], fx });
  }
  // Vocoders talking with another track: its sound after the fader into their carrier input
  for (const c of chains.values()) if (c.fx) connectSidechains (c.fx, id => chains.get (id)?.mute);
  return { bus, chains, nodes, offline, key: mixerKey (p), sources: [] };
}

/** The app's "Voz pop" (gate and de-esser left out): EQ with a low cut, less mud, presence and air, and a
    gentle compressor with make-up gain, between the clip and the fader. */
function insertVocalChain (ctx: BaseAudioContext, strip: Strip, nodes: AudioNode[]) {
  const low = ctx.createBiquadFilter (), mud = ctx.createBiquadFilter (), presence = ctx.createBiquadFilter (), air = ctx.createBiquadFilter ();
  low.type = 'lowshelf'; low.frequency.value = 100; low.gain.value = -9;
  mud.type = 'peaking'; mud.frequency.value = 300; mud.Q.value = 0.7; mud.gain.value = -2;
  presence.type = 'peaking'; presence.frequency.value = 3500; presence.Q.value = 0.7; presence.gain.value = 3;
  air.type = 'highshelf'; air.frequency.value = 11000; air.gain.value = 3;
  const comp = ctx.createDynamicsCompressor();
  comp.threshold.value = -20; comp.ratio.value = 4; comp.knee.value = 6; comp.attack.value = 0.005; comp.release.value = 0.08;
  const makeup = ctx.createGain();
  makeup.gain.value = dbToGain (4);
  low.connect (mud).connect (presence).connect (air).connect (comp).connect (makeup);
  insertBeforeFader (strip, low, makeup);
  nodes.push (low, mud, presence, air, comp, makeup);
}

/** Offline: the synth nodes are made last, with every note they play. */
function finishSynths (ctx: BaseAudioContext, m: Mixer) {
  for (const c of m.chains.values())
    for (const s of [c.strip, ...c.layers])
      if (s.sound.synth && !s.synth) { s.synth = makeSynthNode (ctx, s, s.pending); s.pending = []; }
}

function disconnectMixer (m: Mixer) {
  for (const src of m.sources) { try { src.stop(); } catch { /* not started */ } }
  m.sources = [];
  for (const c of m.chains.values())
    for (const s of [c.strip, ...c.layers]) if (s.synth) { s.synth.port.postMessage ({ events: [{ t: 0, type: 'allOff' }] }); s.synth.disconnect(); }
  m.nodes.forEach (n => n.disconnect());
}

// ---------------------------------------------------------------- audio clips

const audioBuffers = new WeakMap<BaseAudioContext, WeakMap<AudioData, AudioBuffer>>();
function audioBuffer (ctx: BaseAudioContext, d: AudioData): AudioBuffer {
  let m = audioBuffers.get (ctx);
  if (!m) audioBuffers.set (ctx, m = new WeakMap());
  let b = m.get (d);
  if (!b) {
    b = ctx.createBuffer (d.chans.length, Math.max (1, d.chans[0]?.length ?? 1), d.sampleRate);
    d.chans.forEach ((ch, c) => b!.copyToChannel (ch as Float32Array<ArrayBuffer>, c));
    m.set (d, b);
  }
  return b;
}

/** Starts the audio clips that begin in [from, to) (song beats); at the start of a pass (play, or the loop
    coming round) also the ones already sounding there, from the middle. They stop at the clip's end or the loop's. */
function playAudioClips (ctx: BaseAudioContext, m: Mixer, p: Project, from: number, to: number, passStart: boolean, until: number,
                         timeOf: (beat: number) => number, spb: number, skip?: (t: Track) => boolean) {
  for (const t of p.tracks) {
    if (skip?.(t)) continue;
    const chain = m.chains.get (t.id);
    if (!chain) continue;
    for (const c of t.clips) {
      if (c.type !== 'audio') continue;
      const end = c.start + c.length;
      let begin: number;
      if (c.start >= from && c.start < to) begin = c.start;
      else if (passStart && c.start < from && end > from) begin = from;
      else continue;
      const data = readyAudio (c.source);
      const stopAt = Math.min (end, until);
      if (!data || stopAt <= begin) continue;
      const buffer = audioBuffer (ctx, data);
      let when = timeOf (begin), into = (c.offset ?? 0) + (begin - c.start) * spb, dur = (stopAt - begin) * spb;
      const late = ctx.currentTime - when;
      if (late > 0 && !m.offline) { when += late; into += late; dur -= late; }
      if (into >= buffer.duration || dur <= 0) continue;
      const src = ctx.createBufferSource();
      src.buffer = buffer;
      let out: AudioNode = src;
      if (c.gain) { const g = ctx.createGain(); g.gain.value = dbToGain (c.gain); src.connect (g); out = g; }
      out.connect (chain.strip.input);
      src.start (when, into, dur);
      src.onended = () => { const i = m.sources.indexOf (src); if (i >= 0) m.sources.splice (i, 1); out.disconnect(); };
      m.sources.push (src);
    }
  }
}

// ---------------------------------------------------------------- voices

/** The last note of each mono track (the 808 glides from it). */
type MonoState = Map<string, { rate: number; until: number; env: GainNode }>;

function zoneFor (s: InstrumentSound, note: number) {
  let best = s.zones[0], dist = 1000;
  for (const z of s.zones) {
    if (note >= z.low && note <= z.high) return z;
    if (Math.abs (note - z.root) < dist) { dist = Math.abs (note - z.root); best = z; }
  }
  return best;
}

/** One note of a library instrument: the zone's sample at the note's pitch, with the app's envelope and velocity. */
function playSample (ctx: BaseAudioContext, out: AudioNode, key: string, s: InstrumentSound, pitch: number, velocity: number,
                     when: number, seconds: number, mono: MonoState | null, expr: ExprTimeline | null): Release {
  const zone = zoneFor (s, pitch);
  const v = Math.max (0, Math.min (1, velocity / 127));
  const src = ctx.createBufferSource();
  src.buffer = bufferFor (ctx, zone.data);
  const rate = Math.pow (2, (pitch - zone.root) / 12);
  if (zone.loopStart >= 0 && zone.loopEnd > zone.loopStart + 1) {
    src.loop = true;
    src.loopStart = zone.loopStart / zone.data.length * src.buffer.duration;
    src.loopEnd = zone.loopEnd / zone.data.length * src.buffer.duration;
  }

  const env = ctx.createGain();
  env.gain.setValueAtTime (0, when);
  env.gain.linearRampToValueAtTime (v, when + Math.max (0.001, Number.isFinite (seconds) ? Math.min (s.attack, seconds) : s.attack));

  // Mono with glide (808): the new note slides from the one still sounding, which stops
  const last = mono?.get (key);
  if (last && last.until > when) {
    src.playbackRate.setValueAtTime (last.rate, when);
    src.playbackRate.setTargetAtTime (rate, when, 0.06);
    last.env.gain.cancelScheduledValues (when);
    last.env.gain.setValueAtTime (last.env.gain.value, when);
    last.env.gain.linearRampToValueAtTime (0, when + 0.005);
  } else {
    src.playbackRate.value = rate;
  }
  if (expr) stepParam (src.detune, expr.bend, x => 100 * x);

  let node: AudioNode = src;
  if (s.velocityTone) {   // softer notes are darker: the app's one-pole low pass
    const cutoff = 1200 * Math.pow (2, v * 4);
    if (cutoff < 16000) {
      const a = 1 - Math.exp (-2 * Math.PI * cutoff / ctx.sampleRate);
      const lp = ctx.createIIRFilter ([a], [1, -(1 - a)]);
      node = node.connect (lp);
    }
  }
  node = node.connect (env);
  let press: GainNode | null = null;
  if (expr) {
    press = ctx.createGain();
    stepParam (press.gain, expr.pres, x => 1 + 0.35 * x);
    node = node.connect (press);
  }
  node.connect (out);
  src.start (when);

  let released = false;
  const release: Release = (at) => {
    if (released) return;
    released = true;
    const end = Math.max (at, when + 0.005);
    env.gain.cancelScheduledValues (end);
    env.gain.setValueAtTime (v, end);
    env.gain.linearRampToValueAtTime (0, end + Math.max (0.005, s.release));   // linear, like JUCE's ADSR
    src.stop (end + s.release * 2 + 0.05);
    mono?.set (key, { rate, until: end + s.release, env });
  };
  mono?.set (key, { rate, until: Infinity, env });
  if (expr)
    release.express = (kind, x, at) => {
      if (kind === 'bend') src.detune.setTargetAtTime (100 * x, at, 0.004);
      else if (kind === 'pres') press?.gain.setTargetAtTime (1 + 0.35 * x, at, 0.01);
    };
  if (Number.isFinite (seconds)) release (when + Math.max (seconds, 0.005));
  return release;
}

/** A drum hit that may still be ringing. open: plays to its end whatever comes (one-shot, no choke group). */
interface DrumVoice { src: AudioBufferSourceNode; gain: GainNode; level: number; start: number; end: number; note: number; group: number; open: boolean }

/** The sound a pad plays: the track kit's, another kit's, or a sound file. */
function padBuffer (ctx: BaseAudioContext, t: Track, pad: Pad): AudioBuffer | null {
  if (!pad.sample) { const d = readyKit (kitOf (t))?.get (pad.note); return d ? bufferFor (ctx, d) : null; }
  const k = kitSound (pad.sample);
  if (k) { const d = readyKit (k.kit)?.get (k.note); return d ? bufferFor (ctx, d) : null; }
  const a = readyAudio (pad.sample);
  return a ? audioBuffer (ctx, a) : null;
}

/** One drum hit, as the app's sampler plays a pad: velocity and the pad's volume, its pan (linear
    law), its tuning (faster or slower). */
function playDrum (ctx: BaseAudioContext, out: AudioNode, buffer: AudioBuffer, pad: Pad, velocity: number, when: number): DrumVoice {
  const src = ctx.createBufferSource();
  src.buffer = buffer;
  const rate = Math.pow (2, (pad.tune ?? 0) / 12);
  src.playbackRate.value = rate;
  const g = ctx.createGain();
  const level = dbToGain ((pad.gain ?? 0) - 20 * (1 - Math.max (0, Math.min (1, velocity / 127))));
  g.gain.setValueAtTime (level, when);
  src.connect (g);
  const pan = Math.max (-1, Math.min (1, pad.pan ?? 0));
  if (pan) {
    const merger = ctx.createChannelMerger (2), left = ctx.createGain(), right = ctx.createGain();
    left.gain.value = 1 - pan; right.gain.value = 1 + pan;
    if (buffer.numberOfChannels > 1) {
      const split = ctx.createChannelSplitter (2);
      g.connect (split);
      split.connect (left, 0); split.connect (right, 1);
    } else {
      g.connect (left); g.connect (right);
    }
    left.connect (merger, 0, 0); right.connect (merger, 0, 1);
    merger.connect (out);
  } else {
    g.connect (out);
  }
  src.start (when);
  const group = pad.choke ?? 0;
  return { src, gain: g, level, start: when, end: when + buffer.duration / rate, note: pad.note, group, open: !pad.gated && group === 0 };
}

/** Stops a ringing hit at a time, with a few milliseconds of fade. */
function chokeDrum (v: DrumVoice, when: number) {
  if (when >= v.end) return;
  v.gain.gain.setValueAtTime (v.level, when);
  v.gain.gain.linearRampToValueAtTime (0, when + 0.003);
  try { v.src.stop (when + 0.01); } catch { /* already stopping */ }
}

let nextNoteId = 1;

/** A note on a strip's synth: on, expression steps, off (live: through the port; offline: collected). */
function playOnSynth (strip: Strip, pitch: number, velocity: number, when: number, seconds: number, expr: ExprTimeline | null): Release {
  const id = nextNoteId++;
  const events: SynthEvent[] = [{ t: when, type: 'on', id, note: pitch, vel: velocity,
                                  bend: expr?.bend[0][1], pres: expr?.pres[0][1], timb: expr?.timb[0][1] }];
  if (expr)
    for (const kind of ['bend', 'pres', 'timb'] as const)
      for (const [t, v] of expr[kind].slice (1)) events.push ({ t, type: 'expr', id, kind, v });
  const send = (e: SynthEvent[]) => {
    if (strip.synth) strip.synth.port.postMessage ({ events: e });
    else strip.pending.push (...e);
  };
  send (events);
  let released = false;
  const release: Release = (at) => { if (!released) { released = true; send ([{ t: Math.max (at, when + 0.001), type: 'off', id }]); } };
  release.express = (kind, v, at) => { if (!released) send ([{ t: at, type: 'expr', id, kind, v }]); };
  if (Number.isFinite (seconds)) release (when + Math.max (seconds, 0.005));
  return release;
}

function playOnStrip (ctx: BaseAudioContext, strip: Strip, key: string, pitch: number, velocity: number, when: number,
                      seconds: number, mono: MonoState | null, expr: ExprTimeline | null): Release | null {
  const s = strip.sound;
  if (s.synth) return playOnSynth (strip, pitch, velocity, when, seconds, expr);
  if (s.instrument) {
    const inst = readyInstrument (s.instrument);
    return inst ? playSample (ctx, strip.input, key, inst, pitch, velocity, when, seconds, s.instrument === '808' ? mono : null, expr) : null;
  }
  return playSynthNote (ctx, strip.input, s.preset ?? 'Pad suave', pitch, velocity, when, seconds, expr);
}

/** The layers a note plays: in its key range, not muted, the soloed ones when any is. */
function layersFor (layers: Layer[], pitch: number): number[] {
  const solo = layers.some (l => l.soloed);
  return layers.flatMap ((l, i) => ((solo ? l.soloed : !l.muted) && pitch >= l.low && pitch <= l.high ? [i] : []));
}

function trigger (ctx: BaseAudioContext, chain: Chain, pitch: number, velocity: number, when: number, seconds: number,
                  mono: MonoState | null, expr: NoteExpr | undefined, secondsPerBeat: number): Release {
  const track = chain.track;
  chain.noteStarts.push (when);
  if (chain.noteStarts.length > 64) chain.noteStarts.splice (0, 32);
  if (track.kind === 'drums') {
    const pad = padFor (track, pitch);
    const buffer = pad ? padBuffer (ctx, track, pad) : null;
    if (!pad || !buffer) return () => {};
    // As in the app: a hit stops the same pad still ringing unless it plays to its end on its own,
    // and the other pads of its choke group (the closed hi-hat cuts the open one)
    const group = pad.choke ?? 0;
    chain.drums = chain.drums.filter (v => v.end > when);
    for (const v of chain.drums)
      if (v.start <= when && (v.note === pitch ? !v.open : group > 0 && v.group === group)) chokeDrum (v, when);
    const voice = playDrum (ctx, chain.strip.input, buffer, pad, velocity, when);
    chain.drums.push (voice);
    if (!pad.gated) return () => {};
    if (Number.isFinite (seconds)) chokeDrum (voice, when + Math.max (seconds, 0.005));
    return (at) => chokeDrum (voice, Math.max (at, when + 0.005));
  }
  if (track.kind !== 'instrument') return () => {};
  const timeline = expr ? exprTimeline (expr, when, secondsPerBeat, Number.isFinite (seconds) ? seconds / secondsPerBeat : 1e9) : null;
  const releases: Release[] = [];
  if (track.rack?.layers.length) {
    for (const i of layersFor (track.rack.layers, pitch)) {
      const strip = chain.layers[i];
      const r = strip && playOnStrip (ctx, strip, `${track.id}:${i}`, pitch, velocity, when, seconds, mono, timeline);
      if (r) releases.push (r);
    }
  } else {
    const r = playOnStrip (ctx, chain.strip, track.id, pitch, velocity, when, seconds, mono, timeline);
    if (r) releases.push (r);
  }
  const all: Release = (at) => releases.forEach (r => r (at));
  all.express = (kind, v, at) => releases.forEach (r => r.express?.(kind, v, at));
  return all;
}

// ---------------------------------------------------------------- modulation

/** The AudioParam behind a link target, and how to turn a knob position into its value. */
function paramFor (chain: Chain, target: string): AudioParam | null {
  const m = /^layer\.(\d+)\.(.+)$/.exec (target);
  const strip = m ? chain.layers[Number (m[1])] : chain.strip;
  const control = m ? m[2] : target;
  if (!strip) return null;
  if (control === 'volume') return strip.vol.gain;
  if (control === 'pan') return strip.pan.pan;
  if (control.startsWith ('synth.')) return strip.synth?.parameters.get (control.slice (6)) ?? null;
  return null;
}

/** Schedules every modulated control between two context times, in 10 ms steps. */
function modulate (m: Mixer, p: Project, t0: number, t1: number, beatAt: (t: number) => number, playStart: number) {
  const step = 0.01;
  for (const chain of m.chains.values()) {
    const t = chain.track;
    if (!t.links?.length) continue;
    for (const [target, links] of linksByTarget (t)) {
      const param = paramFor (chain, target);
      const base = baseOf (t, target);
      if (!param || base === null) continue;
      const starts = chain.noteStarts;
      for (let time = Math.ceil (t0 / step) * step; time <= t1; time += step) {
        let last = -Infinity;
        for (const s of starts) if (s <= time && s > last) last = s;
        const sinceNote = Number.isFinite (last) ? time - last : time - playStart;
        const v = valueOf (t, target, base + modulationAt (t, links, beatAt (time), time - playStart, sinceNote, p.bpm));
        param.linearRampToValueAtTime (v, time);
      }
    }
  }
}

// ---------------------------------------------------------------- live

export interface MeterReading { momentary: number; shortTerm: number; integrated: number; peakDb: number; seconds: number; reductionDb: number }

/** A key held down (live MIDI or a click): release it with Player.noteOff. */
export interface HeldNote { release: Release }

export class Player {
  ctx: AudioContext | null = null;
  analyser: AnalyserNode | null = null;
  onMeter: ((m: MeterReading) => void) | null = null;
  readonly session: SessionPlayer;
  private master: AudioWorkletNode | null = null;
  private fallback: AudioNode | null = null;
  private synthsOk = false;
  private fxOk = false;
  private mixer: Mixer | null = null;
  private mono: MonoState = new Map();
  private timer: number | null = null;
  private startTime = 0;       // context time of beat `startBeat`
  private startBeat = 0;
  private scheduledUntil = 0;  // beat
  private modulatedUntil = 0;  // context time
  private passStart = true;    // the next window starts a pass: audio clips already sounding start from the middle
  playing = false;

  private current: Project;
  constructor (project: Project) {
    this.current = project;
    this.session = new SessionPlayer (project);
  }

  get project() { return this.current; }
  /** A new project: the Session View starts over (its tracks are others). */
  set project (p: Project) {
    if (p !== this.current) this.session.backToArrangement();
    this.current = p;
    this.session.project = p;
  }

  /** While recording audio the song plays straight through, without the loop. */
  ignoreLoop = false;
  get loop() { return !this.ignoreLoop && this.project.loop?.on ? this.project.loop : null; }

  /** The context time a beat plays at (while playing, before the loop comes round). */
  timeOfBeat (beat: number): number { return this.startTime + (beat - this.startBeat) / this.beatsPerSecond; }

  /** The context and the master chain, made once. */
  async ensureContext(): Promise<AudioContext> {
    if (this.ctx) return this.ctx;
    const ctx = new AudioContext ({ latencyHint: 'interactive' });
    this.ctx = ctx;
    this.analyser = ctx.createAnalyser();
    this.analyser.fftSize = 8192;
    this.analyser.smoothingTimeConstant = 0.6;
    this.analyser.connect (ctx.destination);
    const [masterOk, synthOk, fxOk] = await Promise.all ([loadWorklet (ctx, workletUrl, workletReady), loadWorklet (ctx, synthWorkletUrl, synthReady),
                                                          loadWorklet (ctx, fxWorkletUrl, fxReady)]);
    this.synthsOk = synthOk;
    this.fxOk = fxOk;
    if (masterOk) {
      this.master = new AudioWorkletNode (ctx, 'imp-master', { numberOfInputs: 1, numberOfOutputs: 1, outputChannelCount: [2] });
      this.master.port.onmessage = (e) => this.onMeter?.(e.data as MeterReading);
      this.master.connect (this.analyser);
      this.sendMaster();
    } else {
      // No worklets: a plain limiter so the song can be loud without clipping
      const limiter = ctx.createDynamicsCompressor();
      limiter.threshold.value = -1; limiter.knee.value = 0; limiter.ratio.value = 20;
      limiter.attack.value = 0.002; limiter.release.value = 0.1;
      limiter.connect (this.analyser);
      this.fallback = limiter;
    }
    return ctx;
  }

  private get masterInput(): AudioNode { return this.master ?? this.fallback!; }

  private sendMaster (extra: object = {}) {
    this.master?.port.postMessage ({ settings: this.project.master ?? defaultMaster(), ...extra });
  }

  get beatsPerSecond() { return this.project.bpm / 60; }

  /** Where the song is, for the LFO effects (they follow the beat while playing). */
  private songClock(): SongClock {
    const loop = this.loop;
    return { playing: this.playing, time: this.startTime, beat: this.startBeat, bpm: this.project.bpm,
             loop: loop && loop.to > loop.from ? { from: loop.from, to: loop.to } : null };
  }

  private sendSong (reset = false) {
    for (const c of this.mixer?.chains.values() ?? []) if (c.fx) sendSong (c.fx, this.songClock(), reset);
  }

  /** The mixer for the project as it is now (made again when tracks or sounds changed). */
  private ensureMixer(): Mixer | null {
    if (!this.ctx) return null;
    if (this.mixer && this.mixer.key === mixerKey (this.project)) return this.mixer;
    if (this.mixer) this.dropMixer (this.mixer);
    this.mixer = buildMixer (this.ctx, this.project, this.masterInput, false, this.synthsOk, this.fxOk, this.songClock());
    this.modulatedUntil = this.ctx.currentTime;
    if (this.playing) {
      // Made again while playing (a track added, a sound changed): the audio clips already scheduled went
      // with the old mixer, so the ones sounding now and in the look-ahead start again from here
      const spb = 1 / this.beatsPerSecond, now = this.ctx.currentTime + 0.01;
      const b = this.beatAtTime (now), loop = this.loop;
      const ahead = Math.max (0, this.scheduledUntil - this.timelineBeat());
      const until = loop && b < loop.to ? loop.to : Infinity;
      playAudioClips (this.ctx, this.mixer, this.project, b, Math.min (until, b + ahead), true, until,
                      beat => now + (beat - b) * spb, spb, t => this.session.isInSession (t));
    }
    return this.mixer;
  }

  private dropMixer (m: Mixer) {
    m.bus.gain.setTargetAtTime (0, this.ctx!.currentTime, 0.01);   // cut the tails quickly
    window.setTimeout (() => disconnectMixer (m), 150);
  }

  /** Where the playhead is, in beats. */
  position(): number {
    if (!this.playing || !this.ctx) return this.startBeat;
    return this.beatAtTime (this.ctx.currentTime);
  }

  /** The song beat (inside the loop) at a context time. */
  private beatAtTime (t: number): number {
    const beat = this.startBeat + (t - this.startTime) * this.beatsPerSecond;
    const loop = this.loop;
    if (loop && beat >= loop.to && this.startBeat < loop.to) {
      const len = loop.to - loop.from;
      return loop.from + ((beat - loop.from) % len);
    }
    return beat;
  }

  /** The unwrapped timeline beat now (Session View clips keep counting through the loop). */
  timelineBeat(): number {
    if (!this.playing || !this.ctx) return this.startBeat;
    return this.startBeat + (this.ctx.currentTime - this.startTime) * this.beatsPerSecond;
  }

  async play (fromBeat = this.startBeat) {
    const ctx = await this.ensureContext();
    await ctx.resume();
    await prepareSounds (this.project);
    this.stop (false);
    this.ensureMixer();
    this.mono = new Map();
    this.startBeat = fromBeat;
    this.startTime = ctx.currentTime + 0.05;
    this.scheduledUntil = fromBeat;
    this.passStart = true;
    this.modulatedUntil = this.startTime;
    this.playing = true;
    this.sendMaster ({ reset: true, playing: true });
    this.sendSong (true);
    this.schedule();
    this.timer = window.setInterval (() => this.schedule(), 25);
  }

  stop (rewind = true) {
    if (this.timer !== null) window.clearInterval (this.timer);
    this.timer = null;
    if (this.mixer && this.playing) { this.dropMixer (this.mixer); this.mixer = null; }
    if (this.playing && !rewind) this.startBeat = this.position();
    if (this.playing) this.master?.port.postMessage ({ playing: false });
    if (this.playing) this.session.reset();
    this.playing = false;
    this.sendSong();
    if (rewind) this.startBeat = 0;
  }

  seek (beat: number) {
    if (this.playing) void this.play (beat);
    else this.startBeat = beat;
  }

  /** Starts the loudness readings over, e.g. after the master changed. */
  resetMeter() { this.master?.port.postMessage ({ reset: true }); }

  /** Volume, pan, mute, send, synth knob and master changes while playing. */
  updateMix() {
    this.sendMaster();
    void prepareSounds (this.project).then (() => this.refreshSynths());
    if (!this.mixer || !this.ctx) return;
    if (this.mixer.key !== mixerKey (this.project)) { if (this.playing) this.ensureMixer(); return; }
    const now = this.ctx.currentTime;
    for (const t of this.project.tracks) {
      const c = this.mixer.chains.get (t.id);
      if (!c) continue;
      c.track = t;
      if (c.fx) { rebindEffects (c.fx, t); updateEffects (this.ctx, c.fx, now); sendSong (c.fx, this.songClock()); }
      const modulated = new Set ((t.links ?? []).map (l => l.target));
      const set = (param: AudioParam, target: string, v: number) => { if (!modulated.has (target)) param.setTargetAtTime (v, now, 0.02); };
      c.mute.gain.setTargetAtTime (t.muted ? 0 : 1, now, 0.02);
      c.send.gain.setTargetAtTime (t.reverb !== undefined ? dbToGain (t.reverb) : 0, now, 0.02);
      set (c.strip.vol.gain, 'volume', t.volume);
      set (c.strip.pan.pan, 'pan', t.pan ?? 0);
      const layered = t.kind === 'instrument' && !!t.rack?.layers.length;
      const updateSynth = (strip: Strip, s: SynthSettings | undefined, prefix: string) => {
        if (!s || !strip.synth) return;
        strip.sound = { synth: s };
        for (const d of paramsOf (s.type)) {
          const param = strip.synth.parameters.get (d.id);
          if (param && !modulated.has (`${prefix}synth.${d.id}`)) param.setTargetAtTime (s.p[d.id] ?? d.def, now, 0.01);
        }
        strip.synth.port.postMessage ({ voiceMode: s.voiceMode, filterType: s.filterType ?? 0 });
      };
      if (layered) {
        t.rack!.layers.forEach ((l, i) => {
          const strip = c.layers[i];
          if (!strip) return;
          strip.sound = l;
          set (strip.vol.gain, `layer.${i}.volume`, l.volume);
          set (strip.pan.pan, `layer.${i}.pan`, l.pan);
          updateSynth (strip, l.synth, `layer.${i}.`);
        });
      } else {
        c.strip.sound = trackSound (t);
        updateSynth (c.strip, t.synth, '');
      }
    }
  }

  /** New tables or a new granular sound reach the synths that play them. */
  private refreshSynths() {
    if (!this.mixer || !this.ctx) return;
    for (const c of this.mixer.chains.values())
      for (const strip of [c.strip, ...c.layers]) {
        const s = strip.sound.synth;
        if (!s || !strip.synth || synthKey (s) === strip.synthKey || !soundReady (strip.sound)) continue;
        strip.synthKey = synthKey (s);
        const o = synthOptions (s, this.ctx.sampleRate);
        strip.synth.port.postMessage ({ tables: o.tables, sound: o.sound });
      }
  }

  private schedule() {
    if (!this.ctx) return;
    const mixer = this.ensureMixer();
    if (!mixer) return;
    const spb = 1 / this.beatsPerSecond;
    const now = this.startBeat + (this.ctx.currentTime - this.startTime) * this.beatsPerSecond;
    const target = now + 0.12 * this.beatsPerSecond;
    while (this.scheduledUntil < target) {
      const from = this.scheduledUntil;
      let offset = 0, to = target;
      const loop = this.loop;
      if (loop && loop.to > loop.from && this.startBeat < loop.to) {
        // Past the loop end, the timeline keeps going but plays the loop again (offset = whole loops done)
        const len = loop.to - loop.from;
        const k = from < loop.to ? 0 : Math.floor ((from - loop.from) / len);
        offset = k * len;
        to = Math.min (target, offset + loop.to);
      }
      const inSession = (t: Track) => this.session.isInSession (t);
      const events = eventsBetween (this.project, from - offset, to - offset, inSession);
      const wraps = !!loop && loop.to > loop.from && this.startBeat < loop.to;
      playAudioClips (this.ctx, mixer, this.project, from - offset, to - offset, this.passStart, wraps ? loop!.to : Infinity,
                      b => this.startTime + (b + offset - this.startBeat) * spb, spb, inSession);
      this.passStart = wraps && to === offset + loop!.to;   // next: the loop comes round
      for (const e of events) e.time += offset;
      // Session View: launched clips, on the unwrapped timeline
      for (const piece of this.session.advance (from, to))
        if (!piece.track.muted)
          clipEvents (piece.track, piece.clip, piece.origin, piece.to, loopLength (piece.clip), piece.from, piece.to, events,
                      piece.clip.type === 'audio' ? null : clipFeel (this.project, piece.clip));
      events.sort ((a, b) => a.time - b.time);
      for (const e of events) {
        const chain = mixer.chains.get (e.track.id);
        if (!chain) continue;
        const when = this.startTime + (e.time - this.startBeat) * spb;
        trigger (this.ctx, chain, e.pitch, e.velocity, Math.max (when, this.ctx.currentTime), e.length * spb, this.mono, e.expr, spb);
      }
      this.scheduledUntil = to;
    }
    const until = this.startTime + (target - this.startBeat) * spb;
    if (until > this.modulatedUntil) {
      modulate (mixer, this.project, Math.max (this.modulatedUntil, this.ctx.currentTime), until, t => this.beatAtTime (t), this.startTime);
      this.modulatedUntil = until;
    }
    if (!this.loop && !this.session.anyInSession && now > songLength (this.project) + 1) this.stop();
  }

  // ------------------------------------------------------------ Session View

  /** Launches a slot (starts playback if stopped). */
  async launchSlot (t: Track, scene: number) {
    if (this.playing) this.session.launch (t, scene, this.timelineBeat());
    else { this.session.launch (t, scene, this.startBeat, true); await this.play(); }
  }

  async launchScene (scene: number) {
    if (this.playing) this.session.launchScene (scene, this.timelineBeat());
    else { this.session.launchScene (scene, this.startBeat, true); await this.play(); }
  }

  stopSlot (t: Track) { this.session.stop (t, this.timelineBeat(), !this.playing); }
  stopAllSlots() { this.session.stopAll (this.timelineBeat(), !this.playing); }
  backToArrangement() { this.session.backToArrangement(); }

  // ------------------------------------------------------------ live notes

  /** Starts a note now on a track (a MIDI key or a click); null if sound isn't ready yet. */
  noteOn (track: Track, pitch: number, velocity = 100, expr?: NoteExpr): HeldNote | null {
    if (!this.ctx) { void this.ensureContext(); return null; }
    if (this.ctx.state !== 'running') void this.ctx.resume();
    void prepareSounds (this.project);
    const mixer = this.ensureMixer();
    const chain = mixer?.chains.get (track.id);
    if (!chain) return null;
    const release = trigger (this.ctx, chain, pitch, velocity, this.ctx.currentTime + 0.005, Infinity, this.mono, expr, 60 / this.project.bpm);
    return { release };
  }

  noteOff (n: HeldNote | null) {
    if (n && this.ctx) n.release (this.ctx.currentTime + 0.005);
  }

  /** Changes a held note's MPE expression now (bend in semitones, pressure and timbre 0..1). */
  express (n: HeldNote | null, kind: ExprKey, v: number) {
    if (n && this.ctx) n.release.express?.(kind, v, this.ctx.currentTime + 0.003);
  }

  /** Plays one note now (clicking in the editors). */
  async preview (track: Track, pitch: number, velocity = 100) {
    const ctx = await this.ensureContext();
    await ctx.resume();
    if (track.kind === 'drums') await Promise.all (loadDrums (track));
    else await Promise.all (soundsOf (track).map (loadSound));
    this.refreshSynths();
    const held = this.noteOn (track, pitch, velocity);
    if (held) window.setTimeout (() => this.noteOff (held), track.kind === 'drums' ? 500 : 400);
  }
}

// ---------------------------------------------------------------- offline

export interface Rendered { chans: Float32Array[]; sampleRate: number }

/** The mix before the master chain: the whole song plus a tail for the reverb. */
export async function renderMix (p: Project, sampleRate = 44100): Promise<Rendered> {
  await prepareSounds (p);
  const beats = songLength (p);
  const tail = Math.max (2.5, ...p.tracks.flatMap (t => soundsOf (t).map (s => (s.synth ? (s.synth.p.release ?? 0) / 1000 + 0.5 : 0))));
  const seconds = beats * 60 / p.bpm + tail;
  const ctx = new OfflineAudioContext (2, Math.ceil (seconds * sampleRate), sampleRate);
  const needsSynth = p.tracks.some (t => soundsOf (t).some (s => s.synth));
  const synthsOk = needsSynth ? await loadWorklet (ctx, synthWorkletUrl, synthReady) : false;
  const fxOk = p.tracks.some (needsFxWorklet) ? await loadWorklet (ctx, fxWorkletUrl, fxReady) : false;
  const mixer = buildMixer (ctx, p, ctx.destination, true, synthsOk, fxOk, { playing: true, time: 0, beat: 0, bpm: p.bpm, loop: null });
  const mono: MonoState = new Map();
  const spb = 60 / p.bpm;
  for (const e of eventsBetween (p, 0, beats)) {
    const chain = mixer.chains.get (e.track.id);
    if (chain) trigger (ctx, chain, e.pitch, e.velocity, e.time * spb, e.length * spb, mono, e.expr, spb);
  }
  playAudioClips (ctx, mixer, p, 0, beats, true, Infinity, b => b * spb, spb);
  if (synthsOk) finishSynths (ctx, mixer);
  modulate (mixer, p, 0, seconds, t => t / spb, 0);
  const b = await ctx.startRendering();
  return { chans: [b.getChannelData (0), b.getChannelData (1)], sampleRate };
}

export interface ExportResult extends Rendered { lufs: number; peakDb: number }

/** What the export writes. level: as mixed, peak normalised to -0.3 dB, or aiming at a loudness target. */
export async function renderForExport (p: Project, level: 'mix' | 'peak' | Target = 'mix', mix?: Rendered): Promise<ExportResult> {
  const pre = mix ?? await renderMix (p);
  const settings = { ...(p.master ?? defaultMaster()) };
  let chans = applyMaster (pre.chans, pre.sampleRate, settings);
  if (level === 'peak') {
    const gain = dbToGain (-0.3 - measurePeakDb (chans));
    chans = chans.map (c => c.map (x => x * gain));
  } else if (level !== 'mix') {
    // Push the limiter until the song reaches the target, peaks under the target's ceiling
    settings.ceilingDb = Math.min (settings.ceilingDb, level.ceilingDb);
    for (let pass = 0; pass < 6; ++pass) {
      chans = applyMaster (pre.chans, pre.sampleRate, settings);
      const miss = level.lufs - measureIntegrated (chans, pre.sampleRate);
      if (Math.abs (miss) < 0.2) break;
      const next = Math.max (-30, Math.min (24, settings.limiterGainDb + miss));
      if (Math.abs (next - settings.limiterGainDb) < 0.05) break;
      settings.limiterGainDb = next;
    }
  }
  return { chans, sampleRate: pre.sampleRate, lufs: measureIntegrated (chans, pre.sampleRate), peakDb: measurePeakDb (chans) };
}

export interface MasteringReport { mixLufs: number; finalLufs: number; finalPeakDb: number; lowShelfDb: number; highShelfDb: number; limiterGainDb: number }

/** "Masterizar": listens to the mix, then sets the shelves, the glue compressor and the limiter's push for the target. */
export async function masterize (p: Project, target: Target): Promise<{ settings: MasterSettings; report: MasteringReport }> {
  const pre = await renderMix (p);
  const plain: MasterSettings = { ...defaultMaster(), ceilingDb: target.ceilingDb };
  const mix = applyMaster (pre.chans, pre.sampleRate, plain);
  const mixLufs = measureIntegrated (mix, pre.sampleRate);
  if (mixLufs <= -70) throw new Error ('A música está em silêncio: não há o que masterizar.');

  const shelves = masteringShelves (measureBalance (mix, pre.sampleRate));
  const settings: MasterSettings = { mastered: true, ...shelves, compThresholdDb: Math.max (-40, Math.min (0, mixLufs + 6)),
                                     limiterGainDb: target.lufs - mixLufs, ceilingDb: target.ceilingDb };
  let out = mix;
  for (let pass = 0; pass < 6; ++pass) {
    settings.limiterGainDb = Math.max (-10, Math.min (24, settings.limiterGainDb));
    out = applyMaster (pre.chans, pre.sampleRate, settings);
    const miss = target.lufs - measureIntegrated (out, pre.sampleRate);
    if (Math.abs (miss) < 0.3) break;
    const next = Math.max (-10, Math.min (24, settings.limiterGainDb + miss));
    if (Math.abs (next - settings.limiterGainDb) < 0.05) break;
    settings.limiterGainDb = next;
  }
  return { settings, report: { mixLufs, finalLufs: measureIntegrated (out, pre.sampleRate), finalPeakDb: measurePeakDb (out),
                               lowShelfDb: settings.lowShelfDb, highShelfDb: settings.highShelfDb, limiterGainDb: settings.limiterGainDb } };
}

export type { Clip, PlayEvent };
