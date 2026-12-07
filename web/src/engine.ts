// Playing the song: a look-ahead scheduler for live playback, offline renders for export and
// "Masterizar". Tracks go to a bus (and to the reverb by their send); the bus goes through the
// master chain (master.ts): live inside an audio worklet, in exports on the rendered mix.
import { MasterSettings, Project, Track, dbToGain, defaultMaster, eventsBetween, songLength } from './project';
import { playSynthNote } from './sound';
import { bufferFor, loadInstrument, loadKit, readyInstrument, readyKit } from './samples';
import type { InstrumentSound } from './dsp';
import { applyMaster } from './master';
import { Target, measureBalance, measureIntegrated, measurePeakDb, masteringShelves } from './loudness';
import workletUrl from './master-worklet.ts?worker&url';

export { encodeWav, wavBytes } from './wav';

// ---------------------------------------------------------------- sounds

const kitOf = (t: Track) => t.kit ?? 'eletronico';

/** Makes every sample the project plays (library instruments and drum kits). */
export async function prepareSounds (p: Project): Promise<void> {
  await Promise.all (p.tracks.map (t =>
    t.kind === 'drums' ? loadKit (kitOf (t)) : t.kind === 'instrument' && t.instrument ? loadInstrument (t.instrument) : null));
}

export const soundsReady = (p: Project) => p.tracks.every (t =>
  t.kind === 'drums' ? !!readyKit (kitOf (t)) : t.kind === 'instrument' && t.instrument ? !!readyInstrument (t.instrument) : true);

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

// ---------------------------------------------------------------- mixer

interface Mixer { bus: GainNode; tracks: Map<string, GainNode>; sends: Map<string, GainNode>; nodes: AudioNode[] }

function buildMixer (ctx: BaseAudioContext, p: Project, out: AudioNode): Mixer {
  const bus = ctx.createGain();
  bus.connect (out);
  const reverbIn = ctx.createGain();
  const convolver = ctx.createConvolver();
  convolver.normalize = false;
  convolver.buffer = reverbImpulse (ctx);
  reverbIn.connect (convolver).connect (bus);
  const tracks = new Map<string, GainNode>(), sends = new Map<string, GainNode>();
  for (const t of p.tracks) {
    const g = ctx.createGain();
    g.gain.value = t.muted ? 0 : t.volume;
    g.connect (bus);
    tracks.set (t.id, g);
    const s = ctx.createGain();   // post-fader, like the app's sends
    s.gain.value = t.reverb !== undefined ? dbToGain (t.reverb) : 0;
    g.connect (s).connect (reverbIn);
    sends.set (t.id, s);
  }
  return { bus, tracks, sends, nodes: [bus, reverbIn, convolver] };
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
function playSample (ctx: BaseAudioContext, out: AudioNode, track: Track, s: InstrumentSound, pitch: number, velocity: number,
                     when: number, seconds: number, mono: MonoState | null) {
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
  const end = when + Math.max (seconds, 0.005);
  env.gain.setValueAtTime (0, when);
  env.gain.linearRampToValueAtTime (v, when + Math.max (0.001, Math.min (s.attack, seconds)));
  env.gain.setValueAtTime (v, end);
  env.gain.linearRampToValueAtTime (0, end + Math.max (0.005, s.release));   // linear, like JUCE's ADSR

  // Mono with glide (808): the new note slides from the one still sounding, which stops
  const last = mono?.get (track.id);
  if (last && last.until > when) {
    src.playbackRate.setValueAtTime (last.rate, when);
    src.playbackRate.setTargetAtTime (rate, when, 0.06);
    last.env.gain.cancelScheduledValues (when);
    last.env.gain.setValueAtTime (last.env.gain.value, when);
    last.env.gain.linearRampToValueAtTime (0, when + 0.005);
  } else {
    src.playbackRate.value = rate;
  }
  mono?.set (track.id, { rate, until: end + s.release, env });

  let node: AudioNode = src;
  if (s.velocityTone) {   // softer notes are darker: the app's one-pole low pass
    const cutoff = 1200 * Math.pow (2, v * 4);
    if (cutoff < 16000) {
      const a = 1 - Math.exp (-2 * Math.PI * cutoff / ctx.sampleRate);
      const lp = ctx.createIIRFilter ([a], [1, -(1 - a)]);
      node = node.connect (lp);
    }
  }
  node.connect (env).connect (out);
  src.start (when);
  src.stop (end + s.release * 2 + 0.05);
}

/** One drum hit: cut at the end of the step, as the app's sampler does. */
function playDrum (ctx: BaseAudioContext, out: AudioNode, data: Float32Array, velocity: number, when: number, seconds: number) {
  const src = ctx.createBufferSource();
  src.buffer = bufferFor (ctx, data);
  const g = ctx.createGain();
  const level = dbToGain (-20 * (1 - Math.max (0, Math.min (1, velocity / 127))));
  const end = when + Math.max (0.01, seconds);
  g.gain.setValueAtTime (level, when);
  g.gain.setValueAtTime (level, end);
  g.gain.linearRampToValueAtTime (0, end + 0.003);
  src.connect (g).connect (out);
  src.start (when);
  src.stop (end + 0.01);
}

function trigger (ctx: BaseAudioContext, out: AudioNode, track: Track, pitch: number, velocity: number, when: number,
                  seconds: number, mono: MonoState | null) {
  if (track.kind === 'drums') {
    const data = readyKit (kitOf (track))?.get (pitch);
    if (data) playDrum (ctx, out, data, velocity, when, seconds);
  } else if (track.kind === 'instrument') {
    if (track.instrument) {
      const s = readyInstrument (track.instrument);
      if (s) playSample (ctx, out, track, s, pitch, velocity, when, seconds, track.instrument === '808' ? mono : null);
    } else {
      playSynthNote (ctx, out, track.preset, pitch, velocity, when, seconds);
    }
  }
}

// ---------------------------------------------------------------- live

export interface MeterReading { momentary: number; shortTerm: number; integrated: number; peakDb: number; seconds: number; reductionDb: number }

const workletReady = new WeakMap<BaseAudioContext, Promise<boolean>>();

function loadWorklet (ctx: BaseAudioContext): Promise<boolean> {
  let p = workletReady.get (ctx);
  if (!p) {
    p = ctx.audioWorklet ? ctx.audioWorklet.addModule (workletUrl).then (() => true, () => false) : Promise.resolve (false);
    workletReady.set (ctx, p);
  }
  return p;
}

export class Player {
  ctx: AudioContext | null = null;
  analyser: AnalyserNode | null = null;
  onMeter: ((m: MeterReading) => void) | null = null;
  private master: AudioWorkletNode | null = null;
  private fallback: AudioNode | null = null;
  private mixer: Mixer | null = null;
  private mono: MonoState = new Map();
  private timer: number | null = null;
  private startTime = 0;       // context time of beat `startBeat`
  private startBeat = 0;
  private scheduledUntil = 0;  // beat
  playing = false;

  constructor (public project: Project) {}

  get loop() { return this.project.loop?.on ? this.project.loop : null; }

  /** The context and the master chain, made once. */
  async ensureContext(): Promise<AudioContext> {
    if (this.ctx) return this.ctx;
    const ctx = new AudioContext ({ latencyHint: 'interactive' });
    this.ctx = ctx;
    this.analyser = ctx.createAnalyser();
    this.analyser.fftSize = 8192;
    this.analyser.smoothingTimeConstant = 0.6;
    this.analyser.connect (ctx.destination);
    if (await loadWorklet (ctx)) {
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

  /** Where the playhead is, in beats. */
  position(): number {
    if (!this.playing || !this.ctx) return this.startBeat;
    const beat = this.startBeat + (this.ctx.currentTime - this.startTime) * this.beatsPerSecond;
    const loop = this.loop;
    if (loop && beat >= loop.to) {
      const len = loop.to - loop.from;
      return loop.from + ((beat - loop.from) % len);
    }
    return beat;
  }

  async play (fromBeat = this.startBeat) {
    const ctx = await this.ensureContext();
    await ctx.resume();
    await prepareSounds (this.project);
    this.stop (false);
    this.mixer = buildMixer (ctx, this.project, this.masterInput);
    this.mono = new Map();
    this.startBeat = fromBeat;
    this.startTime = ctx.currentTime + 0.05;
    this.scheduledUntil = fromBeat;
    this.playing = true;
    this.sendMaster ({ reset: true, playing: true });
    this.schedule();
    this.timer = window.setInterval (() => this.schedule(), 25);
  }

  stop (rewind = true) {
    if (this.timer !== null) window.clearInterval (this.timer);
    this.timer = null;
    if (this.mixer) {
      const m = this.mixer;
      const ctx = this.ctx!;
      m.bus.gain.setTargetAtTime (0, ctx.currentTime, 0.01);   // cut the tails quickly
      window.setTimeout (() => m.nodes.forEach (n => n.disconnect()), 150);
    }
    this.mixer = null;
    if (this.playing && !rewind) this.startBeat = this.position();
    if (this.playing) this.master?.port.postMessage ({ playing: false });
    this.playing = false;
    if (rewind) this.startBeat = 0;
  }

  seek (beat: number) {
    if (this.playing) void this.play (beat);
    else this.startBeat = beat;
  }

  /** Starts the loudness readings over, e.g. after the master changed. */
  resetMeter() { this.master?.port.postMessage ({ reset: true }); }

  /** Volume, mute, send and master changes while playing. */
  updateMix() {
    this.sendMaster();
    if (!this.mixer || !this.ctx) return;
    const now = this.ctx.currentTime;
    for (const t of this.project.tracks) {
      this.mixer.tracks.get (t.id)?.gain.setTargetAtTime (t.muted ? 0 : t.volume, now, 0.02);
      this.mixer.sends.get (t.id)?.gain.setTargetAtTime (t.reverb !== undefined ? dbToGain (t.reverb) : 0, now, 0.02);
    }
    // A track added while playing joins at the next play; its sounds start loading now
    void prepareSounds (this.project);
  }

  private schedule() {
    if (!this.ctx || !this.mixer) return;
    const now = this.startBeat + (this.ctx.currentTime - this.startTime) * this.beatsPerSecond;
    const target = now + 0.12 * this.beatsPerSecond;
    while (this.scheduledUntil < target) {
      const from = this.scheduledUntil;
      let offset = 0, to = target;
      const loop = this.loop;
      if (loop && loop.to > loop.from) {
        // Past the loop end, the timeline keeps going but plays the loop again (offset = whole loops done)
        const len = loop.to - loop.from;
        const k = from < loop.to ? 0 : Math.floor ((from - loop.from) / len);
        offset = k * len;
        to = Math.min (target, offset + loop.to);
      }
      for (const e of eventsBetween (this.project, from - offset, to - offset)) {
        const g = this.mixer.tracks.get (e.track.id);
        if (!g) continue;
        const when = this.startTime + (e.time + offset - this.startBeat) / this.beatsPerSecond;
        trigger (this.ctx, g, e.track, e.pitch, e.velocity, Math.max (when, this.ctx.currentTime), e.length / this.beatsPerSecond, this.mono);
      }
      this.scheduledUntil = to;
    }
    if (!this.loop && now > songLength (this.project) + 1) this.stop();
  }

  /** Plays one note now (clicking in the editors). */
  async preview (track: Track, pitch: number, velocity = 100) {
    const ctx = await this.ensureContext();
    await ctx.resume();
    if (track.kind === 'drums') await loadKit (kitOf (track));
    else if (track.instrument) await loadInstrument (track.instrument);
    const g = ctx.createGain();
    g.gain.value = track.volume;
    g.connect (this.masterInput);
    trigger (ctx, g, track, pitch, velocity, ctx.currentTime + 0.005, track.kind === 'drums' ? 0.5 : 0.4, null);
    window.setTimeout (() => g.disconnect(), 4000);
  }
}

// ---------------------------------------------------------------- offline

export interface Rendered { chans: Float32Array[]; sampleRate: number }

/** The mix before the master chain: the whole song plus a tail for the reverb. */
export async function renderMix (p: Project, sampleRate = 44100): Promise<Rendered> {
  await prepareSounds (p);
  const beats = songLength (p);
  const seconds = beats * 60 / p.bpm + 2.5;
  const ctx = new OfflineAudioContext (2, Math.ceil (seconds * sampleRate), sampleRate);
  const mixer = buildMixer (ctx, p, ctx.destination);
  const mono: MonoState = new Map();
  for (const e of eventsBetween (p, 0, beats)) {
    const g = mixer.tracks.get (e.track.id);
    if (g) trigger (ctx, g, e.track, e.pitch, e.velocity, e.time * 60 / p.bpm, e.length * 60 / p.bpm, mono);
  }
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
