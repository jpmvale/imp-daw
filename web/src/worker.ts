// Makes the instruments' samples off the main thread (the strings take about a second).
import { makeInstrument, makeKit } from './dsp';

self.onmessage = (e: MessageEvent<{ id: number; kind: 'instrument' | 'kit'; name: string }>) => {
  const { id, kind, name } = e.data;
  try {
    if (kind === 'kit') {
      const kit = makeKit (name);
      const notes = [...kit.keys()], data = notes.map (n => kit.get (n)!);
      (self as unknown as Worker).postMessage ({ id, notes, data }, data.map (d => d.buffer));
    } else {
      const sound = makeInstrument (name);
      (self as unknown as Worker).postMessage ({ id, sound }, sound.zones.map (z => z.data.buffer));
    }
  } catch (err) {
    (self as unknown as Worker).postMessage ({ id, error: String (err) });
  }
};
