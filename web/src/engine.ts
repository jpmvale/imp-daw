// Playing the song: a look-ahead scheduler for live playback, and an offline render for WAV.
import { Project, Track, eventsBetween, songLength } from './project';
import { playDrum, playSynthNote } from './sound';

interface Mixer { master: GainNode; tracks: Map<string, GainNode> }

function buildMixer (ctx: BaseAudioContext, p: Project): Mixer {
  // Master: a gentle limiter so the song can be loud without clipping
  const limiter = ctx.createDynamicsCompressor();
  limiter.threshold.value = -3; limiter.knee.value = 0; limiter.ratio.value = 20;
  limiter.attack.value = 0.002; limiter.release.value = 0.1;
  const master = ctx.createGain();
  master.gain.value = 0.9;
  master.connect (limiter).connect (ctx.destination);
  const tracks = new Map<string, GainNode>();
  for (const t of p.tracks) {
    const g = ctx.createGain();
    g.gain.value = t.muted ? 0 : t.volume;
    g.connect (master);
    tracks.set (t.id, g);
  }
  return { master, tracks };
}

function trigger (ctx: BaseAudioContext, out: AudioNode, track: Track, pitch: number, velocity: number, when: number, seconds: number) {
  if (track.kind === 'drums') playDrum (ctx, out, pitch, velocity, when);
  else if (track.kind === 'instrument') playSynthNote (ctx, out, track.preset, pitch, velocity, when, seconds);
}

export class Player {
  ctx: AudioContext | null = null;
  private mixer: Mixer | null = null;
  private timer: number | null = null;
  private startTime = 0;       // context time of beat `startBeat`
  private startBeat = 0;
  private scheduledUntil = 0;  // beat
  playing = false;
  loop: { from: number; to: number } | null = null;

  constructor (public project: Project) {}

  private ensureContext() {
    if (!this.ctx) this.ctx = new AudioContext();
    return this.ctx;
  }

  get beatsPerSecond() { return this.project.bpm / 60; }

  /** Where the playhead is, in beats. */
  position(): number {
    if (!this.playing || !this.ctx) return this.startBeat;
    const beat = this.startBeat + (this.ctx.currentTime - this.startTime) * this.beatsPerSecond;
    if (this.loop && beat >= this.loop.to) {
      const len = this.loop.to - this.loop.from;
      return this.loop.from + ((beat - this.loop.from) % len);
    }
    return beat;
  }

  async play (fromBeat = this.startBeat) {
    const ctx = this.ensureContext();
    await ctx.resume();
    this.stop (false);
    this.mixer = buildMixer (ctx, this.project);
    this.startBeat = fromBeat;
    this.startTime = ctx.currentTime + 0.05;
    this.scheduledUntil = fromBeat;
    this.playing = true;
    this.schedule();
    this.timer = window.setInterval (() => this.schedule(), 25);
  }

  stop (rewind = true) {
    if (this.timer !== null) window.clearInterval (this.timer);
    this.timer = null;
    if (this.mixer) {
      const m = this.mixer;
      const ctx = this.ctx!;
      m.master.gain.setTargetAtTime (0, ctx.currentTime, 0.01);   // cut the tails quickly
      window.setTimeout (() => m.master.disconnect(), 100);
    }
    this.mixer = null;
    if (this.playing && !rewind) this.startBeat = this.position();
    this.playing = false;
    if (rewind) this.startBeat = 0;
  }

  seek (beat: number) {
    if (this.playing) void this.play (beat);
    else this.startBeat = beat;
  }

  /** Volume and mute changes while playing. */
  updateMix() {
    if (!this.mixer || !this.ctx) return;
    for (const t of this.project.tracks)
      this.mixer.tracks.get (t.id)?.gain.setTargetAtTime (t.muted ? 0 : t.volume, this.ctx.currentTime, 0.02);
  }

  private schedule() {
    if (!this.ctx || !this.mixer) return;
    const now = this.startBeat + (this.ctx.currentTime - this.startTime) * this.beatsPerSecond;
    const target = now + 0.12 * this.beatsPerSecond;
    while (this.scheduledUntil < target) {
      const from = this.scheduledUntil;
      let offset = 0, to = target;
      if (this.loop) {
        // Past the loop end, the timeline keeps going but plays the loop again (offset = whole loops done)
        const { from: lf, to: lt } = this.loop;
        const len = lt - lf;
        const k = from < lt ? 0 : Math.floor ((from - lf) / len);
        offset = k * len;
        to = Math.min (target, offset + lt);
      }
      for (const e of eventsBetween (this.project, from - offset, to - offset)) {
        const g = this.mixer.tracks.get (e.track.id);
        if (!g) continue;
        const when = this.startTime + (e.time + offset - this.startBeat) / this.beatsPerSecond;
        trigger (this.ctx, g, e.track, e.pitch, e.velocity, Math.max (when, this.ctx.currentTime), e.length / this.beatsPerSecond);
      }
      this.scheduledUntil = to;
    }
    if (!this.loop && now > songLength (this.project) + 1) this.stop();
  }

  /** Plays one note now (clicking in the editors). */
  async preview (track: Track, pitch: number, velocity = 100) {
    const ctx = this.ensureContext();
    await ctx.resume();
    const g = ctx.createGain();
    g.gain.value = track.volume;
    g.connect (ctx.destination);
    trigger (ctx, g, track, pitch, velocity, ctx.currentTime + 0.005, 0.3);
    window.setTimeout (() => g.disconnect(), 3000);
  }
}

/** Renders the whole song (plus a short tail) offline. */
export async function renderSong (p: Project, sampleRate = 44100): Promise<AudioBuffer> {
  const beats = songLength (p);
  const seconds = beats * 60 / p.bpm + 2;
  const ctx = new OfflineAudioContext (2, Math.ceil (seconds * sampleRate), sampleRate);
  const mixer = buildMixer (ctx, p);
  for (const e of eventsBetween (p, 0, beats)) {
    const g = mixer.tracks.get (e.track.id);
    if (g) trigger (ctx, g, e.track, e.pitch, e.velocity, e.time * 60 / p.bpm, e.length * 60 / p.bpm);
  }
  return ctx.startRendering();
}

/** 16-bit stereo WAV. */
export function encodeWav (buffer: AudioBuffer): Blob {
  return new Blob ([wavBytes (buffer)], { type: 'audio/wav' });
}

export function wavBytes (buffer: AudioBuffer): ArrayBuffer {
  const chans = Math.min (2, buffer.numberOfChannels), n = buffer.length, rate = buffer.sampleRate;
  const bytes = new ArrayBuffer (44 + n * chans * 2);
  const v = new DataView (bytes);
  const str = (at: number, s: string) => [...s].forEach ((c, i) => v.setUint8 (at + i, c.charCodeAt (0)));
  str (0, 'RIFF'); v.setUint32 (4, 36 + n * chans * 2, true); str (8, 'WAVE');
  str (12, 'fmt '); v.setUint32 (16, 16, true); v.setUint16 (20, 1, true); v.setUint16 (22, chans, true);
  v.setUint32 (24, rate, true); v.setUint32 (28, rate * chans * 2, true); v.setUint16 (32, chans * 2, true); v.setUint16 (34, 16, true);
  str (36, 'data'); v.setUint32 (40, n * chans * 2, true);
  const data = Array.from ({ length: chans }, (_, c) => buffer.getChannelData (c));
  let at = 44;
  for (let i = 0; i < n; ++i)
    for (let c = 0; c < chans; ++c, at += 2) {
      const s = Math.max (-1, Math.min (1, data[c][i]));
      v.setInt16 (at, s < 0 ? s * 0x8000 : s * 0x7fff, true);
    }
  return bytes;
}
