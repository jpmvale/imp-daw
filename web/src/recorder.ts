// Recording a voice or an instrument through the browser: the microphone (or the chosen input)
// goes through the 'imp-recorder' worklet, in the same audio context as the song, so every
// sample has its time. The take is then moved earlier by the input and output latency: what was
// sung along with what the singer heard lands where it was heard.
import workletUrl from './recorder-worklet.ts?worker&url';

export interface Take { chans: Float32Array[]; sampleRate: number; firstTime: number }   // firstTime: context time of the first sample
export interface LiveBlock { time: number; peak: number }

const latencyKey = 'imp-lite-latency-ms';
/** The user's own correction, in ms (positive: the takes land earlier). */
export const extraLatencyMs = () => Number (localStorage.getItem (latencyKey) ?? 0) || 0;
export const setExtraLatencyMs = (ms: number) => localStorage.setItem (latencyKey, String (Math.round (ms)));

const loaded = new WeakMap<BaseAudioContext, Promise<void>>();

export class AudioRecorder {
  /** The input's level now (peak of the last block, 0..1). */
  level = 0;
  /** One entry per block while recording: for drawing the take as it grows. */
  readonly live: LiveBlock[] = [];
  private stream: MediaStream | null = null;
  private source: MediaStreamAudioSourceNode | null = null;
  private node: AudioWorkletNode | null = null;
  private sink: GainNode | null = null;
  private blocks: { frame: number; chans: Float32Array[] }[] = [];
  private done: (() => void) | null = null;
  private ctx: AudioContext | null = null;

  /** The inputs the browser offers (names only once the user allowed the microphone). */
  static async inputs(): Promise<MediaDeviceInfo[]> {
    if (!navigator.mediaDevices?.enumerateDevices) return [];
    return (await navigator.mediaDevices.enumerateDevices()).filter (d => d.kind === 'audioinput');
  }

  /** Asks for the input and starts listening. Throws with a message for the user when it can't. */
  async open (ctx: AudioContext, deviceId?: string): Promise<void> {
    if (!navigator.mediaDevices?.getUserMedia) throw new Error ('Este navegador não grava áudio (ou a página não está em https).');
    try {
      this.stream = await navigator.mediaDevices.getUserMedia ({
        audio: { deviceId: deviceId ? { exact: deviceId } : undefined, echoCancellation: false, noiseSuppression: false, autoGainControl: false },
      });
    } catch (err) {
      const name = (err as DOMException).name;
      throw new Error (name === 'NotAllowedError' ? 'O navegador não deixou usar o microfone. Permita o acesso e tente de novo.'
                       : name === 'NotFoundError' || name === 'OverconstrainedError' ? 'Não achei o microfone escolhido.'
                       : `Não deu para abrir o microfone (${name}).`);
    }
    let p = loaded.get (ctx);
    if (!p) { p = ctx.audioWorklet.addModule (workletUrl); loaded.set (ctx, p); }
    await p;
    this.ctx = ctx;
    this.source = ctx.createMediaStreamSource (this.stream);
    this.node = new AudioWorkletNode (ctx, 'imp-recorder', { numberOfInputs: 1, numberOfOutputs: 1, outputChannelCount: [1] });
    this.node.port.onmessage = (e) => {
      if (e.data.done) { this.done?.(); return; }
      this.blocks.push ({ frame: e.data.frame, chans: e.data.chans });
      this.level = e.data.peak;
      this.live.push ({ time: e.data.frame / ctx.sampleRate, peak: e.data.peak });
    };
    // Silent, but pulled by the destination so the worklet runs everywhere
    this.sink = ctx.createGain();
    this.sink.gain.value = 0;
    this.source.connect (this.node).connect (this.sink).connect (ctx.destination);
  }

  get isOpen() { return !!this.node; }
  /** The input's name, as the browser gives it. */
  get inputName() { return this.stream?.getAudioTracks()[0]?.label ?? ''; }

  /** From the moment something is played until it comes back in, in seconds (the browser's estimate plus the user's correction). */
  latency(): number {
    const ctx = this.ctx;
    if (!ctx) return 0;
    const out = (ctx as AudioContext & { outputLatency?: number }).outputLatency || ctx.baseLatency || 0;
    const settings = this.stream?.getAudioTracks()[0]?.getSettings() as (MediaTrackSettings & { latency?: number }) | undefined;
    const input = settings?.latency ?? 0;
    return Math.max (0, out + input + extraLatencyMs() / 1000);
  }

  /** Stops and returns everything heard since open(). */
  async close(): Promise<Take | null> {
    const ctx = this.ctx, node = this.node;
    if (!ctx || !node) return null;
    await new Promise<void> (resolve => { this.done = resolve; node.port.postMessage ({ stop: true }); setTimeout (resolve, 500); });
    this.source?.disconnect(); node.disconnect(); this.sink?.disconnect();
    this.stream?.getTracks().forEach (t => t.stop());
    this.node = null; this.source = null; this.sink = null; this.stream = null;
    if (!this.blocks.length) return null;
    // Blocks in order, gaps (if the thread was late) filled with silence
    const first = this.blocks[0].frame;
    const last = this.blocks[this.blocks.length - 1];
    const frames = last.frame + last.chans[0].length - first;
    const nc = Math.max (...this.blocks.map (b => b.chans.length));
    const chans = Array.from ({ length: nc }, () => new Float32Array (frames));
    for (const b of this.blocks) b.chans.forEach ((ch, c) => chans[c].set (ch, b.frame - first));
    this.blocks = [];
    // A mono input in stereo slots (some browsers): keep one channel
    const take = nc === 2 && chans[1].every ((x, i) => x === chans[0][i]) ? [chans[0]] : chans;
    return { chans: take, sampleRate: ctx.sampleRate, firstTime: first / ctx.sampleRate };
  }
}

/** The part of a take from `startTime` (context time the clip starts) once the latency is taken out. */
export function trimTake (take: Take, startTime: number, latency: number): Float32Array[] {
  const skip = Math.max (0, Math.round ((startTime + latency - take.firstTime) * take.sampleRate));
  return take.chans.map (c => c.slice (Math.min (skip, c.length)));
}
