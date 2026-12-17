// Records the microphone inside the audio thread: blocks of ~2048 frames, each with the context
// frame of its first sample, so the take lines up with the song exactly.
declare const currentFrame: number;
declare function registerProcessor (name: string, ctor: unknown): void;
declare class AudioWorkletProcessor { readonly port: MessagePort; constructor(); }

const blockFrames = 2048;

class RecorderProcessor extends AudioWorkletProcessor {
  private on = true;
  private chans: Float32Array[] = [];
  private filled = 0;
  private first = 0;
  private peak = 0;

  constructor() {
    super();
    this.port.onmessage = (e: MessageEvent<{ stop?: boolean }>) => {
      if (e.data.stop) { this.flush(); this.on = false; this.port.postMessage ({ done: true }); }
    };
  }

  private flush() {
    if (!this.filled) return;
    const chans = this.chans.map (c => c.slice (0, this.filled));
    this.port.postMessage ({ frame: this.first, chans, peak: this.peak }, chans.map (c => c.buffer));
    this.filled = 0; this.peak = 0;
  }

  process (inputs: Float32Array[][]) {
    const input = inputs[0];
    if (!this.on) return false;
    if (!input || !input.length) return true;
    if (this.chans.length !== input.length) { this.flush(); this.chans = input.map (() => new Float32Array (blockFrames)); }
    const n = input[0].length;
    if (this.filled + n > blockFrames) this.flush();
    if (this.filled === 0) this.first = currentFrame;
    input.forEach ((ch, c) => {
      this.chans[c].set (ch, this.filled);
      for (let i = 0; i < n; ++i) { const a = Math.abs (ch[i]); if (a > this.peak) this.peak = a; }
    });
    this.filled += n;
    return true;
  }
}

registerProcessor ('imp-recorder', RecorderProcessor);
