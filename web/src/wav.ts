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

/** 24-bit WAV of any number of channels (recordings and imported sounds: what the app reads). */
export function wav24Bytes (chans: Float32Array[], sampleRate: number): Uint8Array {
  const nc = chans.length, n = chans[0]?.length ?? 0, block = nc * 3;
  const out = new Uint8Array (44 + n * block);
  const v = new DataView (out.buffer);
  const str = (at: number, s: string) => [...s].forEach ((c, i) => v.setUint8 (at + i, c.charCodeAt (0)));
  str (0, 'RIFF'); v.setUint32 (4, 36 + n * block, true); str (8, 'WAVE');
  str (12, 'fmt '); v.setUint32 (16, 16, true); v.setUint16 (20, 1, true); v.setUint16 (22, nc, true);
  v.setUint32 (24, sampleRate, true); v.setUint32 (28, sampleRate * block, true); v.setUint16 (32, block, true); v.setUint16 (34, 24, true);
  str (36, 'data'); v.setUint32 (40, n * block, true);
  let at = 44;
  for (let i = 0; i < n; ++i)
    for (let c = 0; c < nc; ++c, at += 3) {
      const s = Math.max (-1, Math.min (1, chans[c][i]));
      const x = Math.round (s < 0 ? s * 0x800000 : s * 0x7fffff);
      out[at] = x & 0xff; out[at + 1] = (x >> 8) & 0xff; out[at + 2] = (x >> 16) & 0xff;
    }
  return out;
}

/** Reads a WAV file: PCM 8/16/24/32 bits or float 32/64, plain or extensible. Null if it isn't one of those. */
export function decodeWav (bytes: Uint8Array): { sampleRate: number; chans: Float32Array[] } | null {
  if (bytes.length < 12) return null;
  const v = new DataView (bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const tag = (at: number) => String.fromCharCode (bytes[at], bytes[at + 1], bytes[at + 2], bytes[at + 3]);
  if (tag (0) !== 'RIFF' || tag (8) !== 'WAVE') return null;
  let format = 0, nc = 0, rate = 0, bits = 0, dataAt = -1, dataLen = 0;
  for (let at = 12; at + 8 <= bytes.length;) {
    const id = tag (at), len = v.getUint32 (at + 4, true);
    if (id === 'fmt ' && len >= 16) {
      format = v.getUint16 (at + 8, true); nc = v.getUint16 (at + 10, true);
      rate = v.getUint32 (at + 12, true); bits = v.getUint16 (at + 22, true);
      if (format === 0xfffe && len >= 26) format = v.getUint16 (at + 32, true);   // extensible: the sub-format
    } else if (id === 'data') {
      dataAt = at + 8; dataLen = Math.min (len, bytes.length - dataAt);
      break;
    }
    at += 8 + len + (len & 1);
  }
  if (dataAt < 0 || nc < 1 || rate < 1 || !((format === 1 && [8, 16, 24, 32].includes (bits)) || (format === 3 && (bits === 32 || bits === 64))))
    return null;
  const bytesPer = bits / 8, n = Math.floor (dataLen / (bytesPer * nc));
  const chans = Array.from ({ length: nc }, () => new Float32Array (n));
  let at = dataAt;
  for (let i = 0; i < n; ++i)
    for (let c = 0; c < nc; ++c, at += bytesPer) {
      let x: number;
      if (format === 3) x = bits === 32 ? v.getFloat32 (at, true) : v.getFloat64 (at, true);
      else if (bits === 8) x = (bytes[at] - 128) / 128;
      else if (bits === 16) x = v.getInt16 (at, true) / 32768;
      else if (bits === 24) x = (((bytes[at + 2] << 24) | (bytes[at + 1] << 16) | (bytes[at] << 8)) >> 8) / 8388608;
      else x = v.getInt32 (at, true) / 2147483648;
      chans[c][i] = x;
    }
  return { sampleRate: rate, chans };
}
