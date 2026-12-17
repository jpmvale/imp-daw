// A run of a track's effects inside the audio thread (fx-dsp.ts). Input 0 is the track's sound;
// input 1, when a vocoder has a carrier track, that track's sound. The LFO effects follow the song:
// the page sends where the song is (a context time and the beat playing then, the loop) and each
// block works out its beat from currentTime, as the app's TempoLfo does from the edit time.
import { FxProcessor, Params, SongPosition, makeProcessor } from './fx-dsp';

declare const sampleRate: number;
declare const currentTime: number;
declare function registerProcessor (name: string, ctor: unknown): void;
declare class AudioWorkletProcessor { readonly port: MessagePort; constructor (options?: unknown); }

/** Where the song is: `beat` plays at context time `time` while playing. */
export interface SongClock { playing: boolean; time: number; beat: number; bpm: number; loop: { from: number; to: number } | null }
export interface FxStage { type: string; p: Params }
export interface FxOptions { stages: FxStage[]; song: SongClock }

class FxChainProcessor extends AudioWorkletProcessor {
  private fx: (FxProcessor | null)[];
  private params: Params[];
  private song: SongClock;
  private l = new Float32Array (128); private r = new Float32Array (128); private side = new Float32Array (128);

  constructor (options: { processorOptions: FxOptions }) {
    super (options);
    const o = options.processorOptions;
    this.params = o.stages.map (s => ({ ...s.p }));
    this.fx = o.stages.map ((s, i) => makeProcessor (s.type, sampleRate, this.params[i]));
    this.song = o.song;
    this.port.onmessage = (e: MessageEvent<{ params?: Params[]; song?: SongClock; reset?: boolean }>) => {
      if (e.data.params) e.data.params.forEach ((p, i) => { if (this.params[i]) Object.assign (this.params[i], p); });
      if (e.data.song) this.song = e.data.song;
      if (e.data.reset) this.fx.forEach (f => f?.reset());
    };
  }

  private position(): SongPosition {
    const s = this.song;
    let beat = s.beat + (currentTime - s.time) * s.bpm / 60;
    if (s.loop && s.loop.to > s.loop.from && beat >= s.loop.to && s.beat < s.loop.to)
      beat = s.loop.from + ((beat - s.loop.from) % (s.loop.to - s.loop.from));
    return { playing: s.playing && currentTime >= s.time, beat: Math.max (0, beat), bpm: s.bpm, beatsPerBar: 4 };
  }

  process (inputs: Float32Array[][], outputs: Float32Array[][]) {
    const input = inputs[0], output = outputs[0];
    const n = output[0].length;
    if (this.l.length < n) { this.l = new Float32Array (n); this.r = new Float32Array (n); this.side = new Float32Array (n); }
    const l = this.l, r = this.r;
    if (input && input.length) { l.set (input[0]); r.set (input[1] ?? input[0]); } else { l.fill (0, 0, n); r.fill (0, 0, n); }
    // The carrier track, summed to one channel (both its sides go into the vocoder's carrier input)
    const sideIn = inputs[1];
    let side: Float32Array | null = null;
    if (sideIn && sideIn.length) {
      side = this.side;
      for (let i = 0; i < n; ++i) side[i] = sideIn[0][i] + (sideIn[1] ? sideIn[1][i] : 0);
    }
    const song = this.position();
    for (let k = 0; k < this.fx.length; ++k) this.fx[k]?.process (l, r, 0, n, this.params[k], song, side);
    output[0].set (l.subarray (0, n));
    if (output[1]) output[1].set (r.subarray (0, n));
    return true;
  }
}

registerProcessor ('imp-fx', FxChainProcessor);
