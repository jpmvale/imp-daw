// The app's Wavetable and Granular synths inside the audio thread (see synth-dsp.ts). Notes and
// expression arrive as timed events (live through the port, offline in the options); the
// parameters are AudioParams, so LFOs and macros move them on time.
import { SynthCore, SynthEvent, Wavetable, GranularSound } from './synth-dsp';
import { granularParams, wavetableParams } from './synths';

declare const sampleRate: number;
declare const currentTime: number;
declare function registerProcessor (name: string, ctor: unknown): void;
declare class AudioWorkletProcessor { readonly port: MessagePort; constructor (options?: unknown); }

const allParams = [...wavetableParams, ...granularParams.filter (g => !wavetableParams.some (w => w.id === g.id))];

export interface SynthOptions {
  type: 'wavetable' | 'granular';
  voiceMode: number; filterType?: number;
  tables?: [Wavetable | null, Wavetable | null];
  sound?: GranularSound | null;
  events?: SynthEvent[];
}

class SynthProcessor extends AudioWorkletProcessor {
  private core: SynthCore;

  static get parameterDescriptors() {
    return allParams.map (d => ({ name: d.id, defaultValue: d.def, minValue: d.min, maxValue: d.max, automationRate: 'k-rate' }));
  }

  constructor (options: { processorOptions: SynthOptions }) {
    super (options);
    const o = options.processorOptions;
    this.core = new SynthCore (sampleRate, o.type);
    this.apply (o);
    this.port.onmessage = (e: MessageEvent<Partial<SynthOptions>>) => this.apply (e.data);
  }

  private apply (o: Partial<SynthOptions>) {
    if (o.voiceMode !== undefined) this.core.voiceMode = o.voiceMode;
    if (o.filterType !== undefined) this.core.filterType = o.filterType;
    if (o.tables) this.core.tables = o.tables;
    if (o.sound !== undefined) this.core.sound = o.sound;
    if (o.events?.length) this.core.add (o.events);
  }

  process (_inputs: Float32Array[][], outputs: Float32Array[][], parameters: Record<string, Float32Array>) {
    const out = outputs[0];
    const left = out[0], right = out[1] ?? out[0];
    left.fill (0);
    if (right !== left) right.fill (0);
    for (const id in parameters) this.core.p[id] = parameters[id][0];
    this.core.process (left, right, currentTime);
    return true;
  }
}

registerProcessor ('imp-synth', SynthProcessor);
