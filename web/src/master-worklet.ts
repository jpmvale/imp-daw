// The master bus inside the audio thread: see master.ts. Posts the loudness readings ~10 times a second.
import { MasterChain } from './master';
import type { MasterSettings } from './project';

declare const sampleRate: number;
declare function registerProcessor (name: string, ctor: unknown): void;
declare class AudioWorkletProcessor { readonly port: MessagePort; constructor(); }

class MasterProcessor extends AudioWorkletProcessor {
  private chain = new MasterChain (sampleRate);
  private sinceReport = 0;
  private playing = false;

  constructor() {
    super();
    this.port.onmessage = (e: MessageEvent<{ settings?: MasterSettings; reset?: boolean; playing?: boolean }>) => {
      if (e.data.settings) this.chain.set (e.data.settings);
      if (e.data.reset) this.chain.meter.reset();
      if (e.data.playing !== undefined) this.playing = e.data.playing;
    };
  }

  process (inputs: Float32Array[][], outputs: Float32Array[][]) {
    const input = inputs[0], output = outputs[0];
    const left = output[0], right = output[1] ?? output[0];
    if (input && input.length) {
      left.set (input[0]);
      right.set (input[1] ?? input[0]);
    } else {
      left.fill (0);
      right.fill (0);
    }
    this.chain.process (left, right, 0, left.length, this.playing);
    this.sinceReport += left.length;
    if (this.sinceReport >= sampleRate / 10) {
      this.sinceReport = 0;
      const m = this.chain.meter;
      this.port.postMessage ({ momentary: m.momentary, shortTerm: m.shortTerm, integrated: m.integrated,
                               peakDb: m.peakDb, seconds: m.secondsMeasured, reductionDb: this.chain.limiter.gainReductionDb });
    }
    return true;
  }
}

registerProcessor ('imp-master', MasterProcessor);
