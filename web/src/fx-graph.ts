// A track's effect chain as audio nodes: runs of the app's effects in the 'imp-fx' worklet
// (fx-worklet.ts) and the convolution reverb made of the browser's own nodes (a ConvolverNode with
// the app's rooms or an IR file, pre-delay, low and high cut, width and mix, as ConvolutionReverbPlugin).
// Effects only the app plays (raw) and switched-off ones are left out.
import type { Effect } from './fx';
import { isLiteEffect, isVocalChainPlugin } from './fx';
import type { Track } from './project';
import { defaultRoom, makeRoom, normaliseIr, resampleIr, roomRate } from './fx-dsp';
import type { FxOptions, SongClock } from './fx-worklet';
import { isMissing, readyAudio } from './audio';

/** The effects that sound in the LITE, in order. */
export const activeEffects = (t: Track): Effect[] => (t.effects ?? []).filter (e => e.on && !e.raw && isLiteEffect (e.type));
/** Whether the track's chain needs the worklet. */
export const needsFxWorklet = (t: Track) => activeEffects (t).some (e => e.type !== 'impConvolution');
/** The app's vocal chain plugins (kept raw): the LITE plays its own "Voz pop" for them. */
export const hasAppVocalChain = (t: Track) => (t.effects ?? []).some (isVocalChainPlugin);

/** What the chain is made of (the mixer is made again when this changes; knob moves don't). */
export const fxKey = (t: Track) => activeEffects (t).map (e =>
  e.type === 'impConvolution' ? `c${e.room}:${e.room === -1 && e.irFile && readyAudio (e.irFile) ? e.irFile : ''}` : e.type === 'impVocoder' ? `v:${e.sidechain ?? ''}` : e.type).join ('|');

interface Run { kind: 'run'; node: AudioWorkletNode; effects: Effect[]; sidechain?: string }
interface Conv { kind: 'conv'; effect: Effect; dry: GainNode; wet: GainNode; delay: DelayNode; low: BiquadFilterNode; high: BiquadFilterNode; width: GainNode[] }
export interface FxChain { stages: (Run | Conv)[] }

// ---------------------------------------------------------------- impulse responses

const rooms = new WeakMap<BaseAudioContext, Map<string, AudioBuffer>>();

function toBuffer (ctx: BaseAudioContext, ir: Float32Array[]): AudioBuffer {
  const b = ctx.createBuffer (2, Math.max (1, ir[0].length), ctx.sampleRate);
  ir.forEach ((ch, c) => b.copyToChannel (ch as Float32Array<ArrayBuffer>, c));
  return b;
}

/** The IR a convolution reverb plays: its file (as the app reads it: 15 s at most, energy 1 per channel) or a built-in room. */
export function impulseFor (ctx: BaseAudioContext, e: Effect): AudioBuffer {
  let cache = rooms.get (ctx);
  if (!cache) rooms.set (ctx, cache = new Map());
  const file = e.room === -1 && e.irFile ? readyAudio (e.irFile) : null;
  const key = file ? `file:${e.irFile}` : `room:${e.room ?? defaultRoom}`;
  let b = cache.get (key);
  if (b) return b;
  let ir: Float32Array[] | null = null, rate = roomRate;
  if (file && file.chans.length) {
    const n = Math.min (file.chans[0].length, Math.floor (file.sampleRate * 15));
    ir = [file.chans[0].slice (0, n), (file.chans[1] ?? file.chans[0]).slice (0, n)];
    rate = file.sampleRate;
    if (!normaliseIr (ir)) ir = null;
  }
  if (!ir) { ir = makeRoom (e.room !== undefined && e.room >= 0 ? e.room : defaultRoom, roomRate); rate = roomRate; }
  b = toBuffer (ctx, resampleIr (ir, rate, ctx.sampleRate));
  cache.set (key, b);
  return b;
}

/** True if the IR file of an effect is still loading (the room plays meanwhile). */
export const irPending = (e: Effect) => e.room === -1 && !!e.irFile && !readyAudio (e.irFile) && !isMissing (e.irFile);

// ---------------------------------------------------------------- the chain

/** Builds the chain between `from` and `to` (from is already disconnected from to). */
export function buildEffects (ctx: BaseAudioContext, t: Track, from: AudioNode, to: AudioNode, workletOk: boolean, song: SongClock, nodes: AudioNode[]): FxChain {
  const chain: FxChain = { stages: [] };
  let end = from;
  let run: Effect[] = [];
  const flush = () => {
    if (!run.length) return;
    const effects = run;
    run = [];
    if (!workletOk) return;   // no worklets here: these effects stay out
    const sidechain = effects.find (e => e.type === 'impVocoder' && e.sidechain && e.sidechain !== t.id)?.sidechain;
    try {
      const options: FxOptions = { stages: effects.map (e => ({ type: e.type, p: { ...e.p } })), song };
      const node = new AudioWorkletNode (ctx, 'imp-fx', { numberOfInputs: sidechain ? 2 : 1, numberOfOutputs: 1, outputChannelCount: [2],
                                                          processorOptions: options });
      end.connect (node, 0, 0);
      end = node;
      nodes.push (node);
      chain.stages.push ({ kind: 'run', node, effects, sidechain });
    } catch { /* the worklet isn't there */ }
  };
  for (const e of activeEffects (t)) {
    if (e.type !== 'impConvolution') { run.push (e); continue; }
    flush();
    const conv = convolution (ctx, e, nodes);
    end.connect (conv.input);
    end = conv.output;
    chain.stages.push (conv.stage);
  }
  flush();
  end.connect (to);
  return chain;
}

function convolution (ctx: BaseAudioContext, e: Effect, nodes: AudioNode[]): { input: AudioNode; output: AudioNode; stage: Conv } {
  const input = ctx.createGain(), output = ctx.createGain(), dry = ctx.createGain(), wet = ctx.createGain();
  // The app sums the input to mono before the room
  const mono = ctx.createGain();
  mono.channelCount = 1; mono.channelCountMode = 'explicit'; mono.channelInterpretation = 'speakers';
  const delay = ctx.createDelay (0.3);
  const convolver = ctx.createConvolver();
  convolver.normalize = false;
  convolver.buffer = impulseFor (ctx, e);
  const low = ctx.createBiquadFilter (), high = ctx.createBiquadFilter ();
  low.type = 'highpass'; high.type = 'lowpass';
  low.Q.value = high.Q.value = -3.0103;   // dB: the app's state-variable filters at Q 0.707
  const split = ctx.createChannelSplitter (2), merge = ctx.createChannelMerger (2);
  const width = [0, 1, 2, 3].map (() => ctx.createGain());   // LL, RL, LR, RR
  input.connect (dry).connect (output);
  input.connect (mono).connect (delay).connect (convolver).connect (low).connect (high).connect (split);
  split.connect (width[0], 0); split.connect (width[1], 1); split.connect (width[2], 0); split.connect (width[3], 1);
  width[0].connect (merge, 0, 0); width[1].connect (merge, 0, 0); width[2].connect (merge, 0, 1); width[3].connect (merge, 0, 1);
  merge.connect (wet).connect (output);
  nodes.push (input, output, dry, wet, mono, delay, convolver, low, high, split, merge, ...width);
  const stage: Conv = { kind: 'conv', effect: e, dry, wet, delay, low, high, width };
  setConvolution (ctx, stage, e, null);
  return { input, output, stage };
}

function setConvolution (ctx: BaseAudioContext, c: Conv, e: Effect, now: number | null) {
  const p = e.p, sr = ctx.sampleRate, maxHz = sr * 0.45;
  const set = (param: AudioParam, v: number) => (now === null ? (param.value = v) : param.setTargetAtTime (v, now, 0.01));
  const lowHz = Math.min (p.lowCut, maxHz), highHz = Math.min (p.highCut, maxHz);
  set (c.low.frequency, lowHz > 20.5 ? lowHz : 1);                       // off: out of the way
  set (c.high.frequency, highHz < 19900 && highHz < maxHz ? highHz : sr / 2);
  const w = p.width;
  set (c.width[0].gain, 0.5 * (1 + w)); set (c.width[1].gain, 0.5 * (1 - w));
  set (c.width[2].gain, 0.5 * (1 - w)); set (c.width[3].gain, 0.5 * (1 + w));
  set (c.dry.gain, 1 - p.mix); set (c.wet.gain, p.mix);
  const samples = Math.max (0, Math.min (Math.round (0.25 * sr), Math.round (p.predelay * 0.001 * sr)));
  if (now === null) c.delay.delayTime.value = samples / sr; else c.delay.delayTime.setValueAtTime (samples / sr, now);
}

/** Knob changes while playing. */
export function updateEffects (ctx: BaseAudioContext, chain: FxChain, now: number) {
  for (const s of chain.stages) {
    if (s.kind === 'run') s.node.port.postMessage ({ params: s.effects.map (e => ({ ...e.p })) });
    else setConvolution (ctx, s, s.effect, now);
  }
}

/** The effects' knobs follow the project's (new) effect objects after an edit that kept the chain's shape. */
export function rebindEffects (chain: FxChain, t: Track) {
  const active = activeEffects (t);
  let i = 0;
  for (const s of chain.stages) {
    if (s.kind === 'run') s.effects = s.effects.map (() => active[i++]).filter (Boolean);
    else s.effect = active[i++] ?? s.effect;
  }
}

/** Where the song is, for the LFO effects. */
export function sendSong (chain: FxChain, song: SongClock, reset = false) {
  for (const s of chain.stages) if (s.kind === 'run') s.node.port.postMessage (reset ? { song, reset } : { song });
}

/** The vocoders' carrier tracks into their second input. output: a track's sound after its fader. */
export function connectSidechains (chain: FxChain, output: (trackId: string) => AudioNode | undefined) {
  for (const s of chain.stages)
    if (s.kind === 'run' && s.sidechain) {
      const src = output (s.sidechain);
      if (src) src.connect (s.node, 0, 1);
    }
}
