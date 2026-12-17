// .zip files: the project with its sounds in one download ("<nome>.impdaw" and the folder
// "<nome> - áudio"), like the app's "Salvar com todos os sons". Writes stored (uncompressed)
// entries, since WAV hardly shrinks; reads stored and deflated ones (any zip tool's).

export interface ZipEntry { name: string; data: Uint8Array }

let crcTable: Uint32Array | null = null;
function crc32 (data: Uint8Array): number {
  if (!crcTable) {
    crcTable = new Uint32Array (256);
    for (let n = 0; n < 256; ++n) {
      let c = n;
      for (let k = 0; k < 8; ++k) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
      crcTable[n] = c >>> 0;
    }
  }
  let c = 0xffffffff;
  for (let i = 0; i < data.length; ++i) c = crcTable[(c ^ data[i]) & 0xff] ^ (c >>> 8);
  return (c ^ 0xffffffff) >>> 0;
}

/** The zip's bytes. Names are UTF-8 (flag 11), folders separated by '/'. */
export function writeZip (entries: ZipEntry[], when = new Date()): Uint8Array {
  const enc = new TextEncoder();
  const parts: Uint8Array[] = [], central: Uint8Array[] = [];
  let offset = 0;
  // DOS date and time: now
  const d = when;
  const time = (d.getHours() << 11) | (d.getMinutes() << 5) | (d.getSeconds() >> 1);
  const date = ((d.getFullYear() - 1980) << 9) | ((d.getMonth() + 1) << 5) | d.getDate();
  for (const e of entries) {
    const name = enc.encode (e.name), crc = crc32 (e.data), size = e.data.length;
    const local = new Uint8Array (30 + name.length);
    const lv = new DataView (local.buffer);
    lv.setUint32 (0, 0x04034b50, true); lv.setUint16 (4, 20, true); lv.setUint16 (6, 0x0800, true); lv.setUint16 (8, 0, true);
    lv.setUint16 (10, time, true); lv.setUint16 (12, date, true);
    lv.setUint32 (14, crc, true); lv.setUint32 (18, size, true); lv.setUint32 (22, size, true);
    lv.setUint16 (26, name.length, true); lv.setUint16 (28, 0, true);
    local.set (name, 30);
    const dir = new Uint8Array (46 + name.length);
    const cv = new DataView (dir.buffer);
    cv.setUint32 (0, 0x02014b50, true); cv.setUint16 (4, 20, true); cv.setUint16 (6, 20, true); cv.setUint16 (8, 0x0800, true);
    cv.setUint16 (10, 0, true); cv.setUint16 (12, time, true); cv.setUint16 (14, date, true);
    cv.setUint32 (16, crc, true); cv.setUint32 (20, size, true); cv.setUint32 (24, size, true);
    cv.setUint16 (28, name.length, true); cv.setUint32 (42, offset, true);
    dir.set (name, 46);
    parts.push (local, e.data);
    central.push (dir);
    offset += local.length + size;
  }
  const dirSize = central.reduce ((s, c) => s + c.length, 0);
  const end = new Uint8Array (22);
  const ev = new DataView (end.buffer);
  ev.setUint32 (0, 0x06054b50, true);
  ev.setUint16 (8, entries.length, true); ev.setUint16 (10, entries.length, true);
  ev.setUint32 (12, dirSize, true); ev.setUint32 (16, offset, true);
  const out = new Uint8Array (offset + dirSize + 22);
  let at = 0;
  for (const p of [...parts, ...central, end]) { out.set (p, at); at += p.length; }
  return out;
}

async function inflate (data: Uint8Array): Promise<Uint8Array> {
  const input = new ReadableStream<Uint8Array> ({ start (c) { c.enqueue (data); c.close(); } });
  const reader = input.pipeThrough (new DecompressionStream ('deflate-raw') as unknown as ReadableWritablePair<Uint8Array, Uint8Array>).getReader();
  const parts: Uint8Array[] = [];
  let size = 0;
  for (;;) {
    const { done, value } = await reader.read();
    if (done) break;
    parts.push (value); size += value.length;
  }
  const out = new Uint8Array (size);
  let at = 0;
  for (const p of parts) { out.set (p, at); at += p.length; }
  return out;
}

/** Every file in the zip (folders left out). Throws if it isn't a zip. */
export async function readZip (bytes: Uint8Array): Promise<ZipEntry[]> {
  const v = new DataView (bytes.buffer, bytes.byteOffset, bytes.byteLength);
  let end = -1;
  for (let i = bytes.length - 22; i >= Math.max (0, bytes.length - 22 - 0xffff); --i)
    if (v.getUint32 (i, true) === 0x06054b50) { end = i; break; }
  if (end < 0) throw new Error ('Este arquivo não é um .zip.');
  const count = v.getUint16 (end + 10, true);
  let at = v.getUint32 (end + 16, true);
  // Names are UTF-8 when flagged; macOS writes UTF-8 without the flag, old Windows tools code page 437 (Latin-1 is close)
  const utf8 = new TextDecoder ('utf-8', { fatal: true }), latin = new TextDecoder ('latin1');
  const decodeName = (raw: Uint8Array) => { try { return utf8.decode (raw); } catch { return latin.decode (raw); } };
  const out: ZipEntry[] = [];
  for (let k = 0; k < count && at + 46 <= bytes.length; ++k) {
    if (v.getUint32 (at, true) !== 0x02014b50) break;
    const method = v.getUint16 (at + 10, true);
    const size = v.getUint32 (at + 20, true), nameLen = v.getUint16 (at + 28, true);
    const extraLen = v.getUint16 (at + 30, true), commentLen = v.getUint16 (at + 32, true);
    const localAt = v.getUint32 (at + 42, true);
    const rawName = bytes.subarray (at + 46, at + 46 + nameLen);
    const name = decodeName (rawName);
    at += 46 + nameLen + extraLen + commentLen;
    if (name.endsWith ('/') || name.startsWith ('__MACOSX/')) continue;
    const dataAt = localAt + 30 + v.getUint16 (localAt + 26, true) + v.getUint16 (localAt + 28, true);
    const raw = bytes.subarray (dataAt, dataAt + size);
    if (method === 0) out.push ({ name, data: raw });
    else if (method === 8) out.push ({ name, data: await inflate (raw) });
  }
  return out;
}
