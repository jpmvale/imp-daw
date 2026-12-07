// Grooves and chord progressions: the same ones the desktop app has (src/model/Patterns.cpp).

export interface Groove { name: string; bpm: number; rows: string[] }   // x = accent, o = soft, . = off

// Rows: kick, snare, clap, closed hat, open hat, tom, rim, crash (the order of drumRows)
export const grooves: Groove[] = [
  { name: 'Pop/Rock', bpm: 110, rows: ['x.......x.x.....', '....x.......x...', '................', 'x.x.x.x.x.x.x.x.',
                                       '................', '................', '................', 'x...............'] },
  { name: 'House', bpm: 124, rows: ['x...x...x...x...', '................', '....x.......x...', 'o.o.o.o.o.o.o.o.',
                                    '..x...x...x...x.', '................', '................', '................'] },
  { name: 'Trap', bpm: 140, rows: ['x......x..x.....', '................', '........x.......', 'x.x.x.x.x.x.xoxo',
                                   '................', '...............o', '................', '................'] },
  { name: 'Boom bap', bpm: 90, rows: ['x......x..x.....', '....x.......x...', '................', 'x.x.x.x.x.x.x.x.',
                                      '..............o.', '................', '..o.......o.....', '................'] },
  { name: 'Reggaeton (dembow)', bpm: 95, rows: ['x...x...x...x...', '...x..x....x..x.', '................', 'x.x.x.x.x.x.x.x.',
                                                '................', '................', '................', '................'] },
  { name: 'Breakbeat', bpm: 130, rows: ['x.x.......xx....', '....x..o.o..x..o', '................', 'x.x.x.x.x.x.x.x.',
                                        '................', '................', '................', 'x...............'] },
  { name: 'Drum and bass', bpm: 172, rows: ['x.........x.....', '....x.......x...', '................', 'x.x.x.x.x.x.x.x.',
                                            '..............x.', '................', '................', '................'] },
  { name: 'Lo-fi', bpm: 80, rows: ['x......x.x......', '....x.......x...', '................', 'x.xox.x.x.xox.x.',
                                   '................', '................', '...o........o...', '................'] },
  { name: 'Funk carioca', bpm: 130, rows: ['x..x..x...x..x..', '................', '....x.......x...', 'x.x.x.x.x.x.x.x.',
                                           '................', '..o....o..o....o', '.o...o...o...o..', '................'] },
  { name: 'Balada', bpm: 72, rows: ['x.......x.x.....', '....x.......x...', '................', 'o.o.o.o.o.o.o.o.',
                                    '................', '..............o.', '................', 'x...............'] },
  { name: 'Sertanejo', bpm: 96, rows: ['x.....x.x.....x.', '....x.......x...', '................', 'xoxoxoxoxoxoxoxo',
                                       '......o.......o.', '................', '................', 'x...............'] },
  { name: 'R&B', bpm: 85, rows: ['x......x..x.x...', '....x.......x...', '....o.......o...', 'x.x.x.x.x.xxx.x.',
                                 '................', '................', '.......o......o.', '................'] },
];

export const velocityFor = (c: string) => (c === 'x' ? 110 : c === 'o' ? 65 : 0);

/** The groove as velocities, 8 rows of 16 steps (0 = off). */
export function grooveSteps (index: number): number[][] {
  const g = grooves[Math.max (0, Math.min (grooves.length - 1, index))];
  return g.rows.map (r => Array.from ({ length: 16 }, (_, s) => velocityFor (r[s] ?? '.')));
}

export const grooveIndex = (start: string) => Math.max (0, grooves.findIndex (g => g.name.startsWith (start)));

// ---------------------------------------------------------------- chords

export interface Progression { name: string; minor: boolean; degrees: number[] }

export const progressions: Progression[] = [
  { name: 'Pop (I–V–vi–IV)', minor: false, degrees: [0, 4, 5, 3] },
  { name: 'Emotivo (vi–IV–I–V)', minor: false, degrees: [5, 3, 0, 4] },
  { name: 'Anos 50 (I–vi–IV–V)', minor: false, degrees: [0, 5, 3, 4] },
  { name: 'Simples (I–IV–V–IV)', minor: false, degrees: [0, 3, 4, 3] },
  { name: 'Jazz (ii–V–I–vi)', minor: false, degrees: [1, 4, 0, 5] },
  { name: 'Sombrio (i–VI–III–VII)', minor: true, degrees: [0, 5, 2, 6] },
  { name: 'Reggaeton (i–VII–VI–VII)', minor: true, degrees: [0, 6, 5, 6] },
  { name: 'Descendente (i–VII–VI–v)', minor: true, degrees: [0, 6, 5, 4] },
];

export const keyNames = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];

export const progressionIndex = (start: string) => Math.max (0, progressions.findIndex (p => p.name.startsWith (start)));

const majorScale = [0, 2, 4, 5, 7, 9, 11];
const minorScale = [0, 2, 3, 5, 7, 8, 10];

/** One triad per bar, each voiced close to the one before (around middle C), plus the root in the bass. */
export function progressionChords (index: number, key: number, withBass: boolean): number[][] {
  const prog = progressions[Math.max (0, Math.min (progressions.length - 1, index))];
  const scale = prog.minor ? minorScale : majorScale;
  const chords: number[][] = [];
  let previous: number[] = [];

  for (const degree of prog.degrees) {
    const pcs = [0, 1, 2].map (k => (key + scale[(degree + 2 * k) % 7]) % 12);
    let best: number[] = [], bestCost = 1e9;
    for (let inversion = 0; inversion < 3; ++inversion)
      for (const base of [52, 60]) {
        const v: number[] = [];
        let last = base - 1;
        for (let k = 0; k < 3; ++k) {
          let n = pcs[(inversion + k) % 3];
          while (n <= last) n += 12;
          v.push (n);
          last = n;
        }
        const cost = previous.length ? v.reduce ((s, n, k) => s + Math.abs (n - previous[k]), 0)
                                     : Math.abs ((v[0] + v[1] + v[2]) / 3 - 64);
        if (cost < bestCost) { bestCost = cost; best = v; }
      }
    previous = best;
    chords.push (withBass ? [36 + pcs[0], ...best] : [...best]);
  }
  return chords;
}
