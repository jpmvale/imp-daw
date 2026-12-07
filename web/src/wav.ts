// 16-bit stereo WAV files.

export interface Pcm { numberOfChannels: number; length: number; sampleRate: number; getChannelData (c: number): Float32Array }

export function encodeWav (buffer: Pcm): Blob {
  return new Blob ([wavBytes (buffer)], { type: 'audio/wav' });
}

export function wavBytes (buffer: Pcm): ArrayBuffer {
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
