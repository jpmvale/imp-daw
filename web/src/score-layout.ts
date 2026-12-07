// The score engraved into lines (systems) of a given width, a port of the app's ScoreLayout
// (src/model/ScoreLayout.cpp): glyphs of the Bravura music font (SMuFL), lines and paths, plus
// where each note head is, for clicking. Drawn as SVG.
import { NEvent, Score, Value, diatonicOf, drumPlace, flagsOf, isRest, keyAlter, numStaves, pitchOfDiatonic, spell, staffClef } from './notation';

const eps = 1e-6;

// SMuFL code points (Bravura)
export const G = {
  brace: 0xE000, gClef: 0xE050, fClef: 0xE062, percClef: 0xE069, timeSig0: 0xE080,
  headWhole: 0xE0A2, headHalf: 0xE0A3, headBlack: 0xE0A4, headX: 0xE0A9, dot: 0xE1E7, flag8Up: 0xE240, flag8Down: 0xE241,
  flat: 0xE260, natural: 0xE261, sharp: 0xE262, doubleSharp: 0xE263, doubleFlat: 0xE264,
  restWhole: 0xE4E3, restHalf: 0xE4E4, restQuarter: 0xE4E5, rest8: 0xE4E6, metQuarter: 0xECA5,
};

/** Right edge of a glyph in staff spaces (Bravura metadata), for what is placed after it. */
const glyphRight: Record<number, number> = {
  [G.restWhole]: 1.128, [G.restHalf]: 1.128, [G.restQuarter]: 1.08, [G.rest8]: 0.988, [G.rest8 + 1]: 1.28, [G.rest8 + 2]: 1.452,
};
const glyphWidth = (c: number) => glyphRight[c] ?? 1.2;

function accidentalGlyph (alter: number) {
  return alter === -2 ? G.doubleFlat : alter === -1 ? G.flat : alter === 1 ? G.sharp : alter === 2 ? G.doubleSharp : G.natural;
}

export interface LayoutOptions { width: number; space: number; margin: number; top: number; showTitle: boolean; justifyLast: boolean }
export const defaultLayout: LayoutOptions = { width: 1000, space: 8, margin: 30, top: 20, showTitle: true, justifyLast: false };

export type Item =
  | { kind: 'glyph'; glyph: number; x: number; y: number; scale: number; source: number }
  | { kind: 'line'; x1: number; y1: number; x2: number; y2: number; thickness: number }
  | { kind: 'path'; d: string; source: number }
  | { kind: 'text'; text: string; x: number; y: number; size: number; bold: boolean; faint: boolean; anchor: 'start' | 'middle' };

export interface System { top: number; bottom: number; staffTop: [number, number]; left: number; right: number; firstMeasure: number; lastMeasure: number }
export interface NoteHit { source: number; pitch: number; start: number; staff: number; x: number; y: number; w: number; h: number }
export interface Place { beat: number; pitch: number; staff: number; diatonic: number; system: number; y: number }

interface NoteInfo { pitch: number; source: number; line: number; alter: number; showAccidental: boolean; cross: boolean; x: number; y: number; accX: number }
interface EventInfo {
  event: NEvent; measure: number; staff: number; system: number;
  notes: NoteInfo[]; accColumns: number; shiftLeft: boolean; shiftRight: boolean; up: boolean;
  x: number; headW: number; head: number; stemX: number; stemTip: number; hasStem: boolean;
}

const spaceFor = (beats: number) => 1.4 + 2.7 * Math.pow (Math.max (0.03125, beats), 0.62);

export class ScoreLayout {
  readonly score: Score;
  readonly options: LayoutOptions;
  readonly sp: number;
  height = 0;
  titleBottom = 0;
  items: Item[][] = [];         // per system
  titleItems: Item[] = [];
  systems: System[] = [];
  heads: NoteHit[] = [];
  private measures: { system: number; x: number; width: number; slots: { beat: number; x: number }[] }[] = [];

  constructor (score: Score, options: Partial<LayoutOptions> = {}) {
    this.score = score;
    this.options = { ...defaultLayout, ...options };
    this.sp = this.options.space;
    this.layout();
  }

  private bottomDiatonic (staff: number) { return staffClef (this.score, staff) === 'bass' ? 18 : 30; }   // G2 or E4 on the bottom line
  private lineY (system: number, staff: number, line: number) { return this.systems[system].staffTop[staff] + 4 * this.sp - line * this.sp * 0.5; }

  private layout() {
    const score = this.score, sp = this.sp, o = this.options;
    const staves = numStaves (score);
    const drums = score.clef === 'percussion';
    const key = score.key;

    // Notes: staff lines and accidentals (they reset at each bar)
    const info: EventInfo[][][] = score.measures.map ((m, mi) => {
      const per: EventInfo[][] = [[], []];
      for (let staff = 0; staff < staves; ++staff) {
        const current = new Map<number, number>();
        const alterIn = (d: number) => (current.has (d) ? current.get (d)! : keyAlter (key, ((d % 7) + 7) % 7));
        for (const e of m.staves[staff]) {
          const ei: EventInfo = { event: e, measure: mi, staff, system: 0, notes: [], accColumns: 0, shiftLeft: false, shiftRight: false, up: true,
                                  x: 0, headW: 1.18, head: G.headBlack, stemX: 0, stemTip: 0, hasStem: false };
          e.pitches.forEach ((pitch, i) => {
            const n: NoteInfo = { pitch, source: e.sources[i], line: 0, alter: 0, showAccidental: false, cross: false, x: 0, y: 0, accX: 0 };
            if (drums) {
              const place = drumPlace (pitch);
              n.line = place.diatonic - 30;
              n.cross = place.cross;
            } else {
              const spelt = spell (pitch, key);
              const d = diatonicOf (spelt);
              n.line = d - this.bottomDiatonic (staff);
              n.alter = spelt.alter;
              n.showAccidental = !e.tiedFromPrevious && alterIn (d) !== spelt.alter;
              current.set (d, spelt.alter);
            }
            ei.notes.push (n);
          });
          ei.notes.sort ((a, b) => a.line - b.line);
          // Accidentals in columns, top down, so close ones don't overlap
          const columns: number[][] = [];
          for (let k = ei.notes.length - 1; k >= 0; --k) {
            const n = ei.notes[k];
            if (!n.showAccidental) continue;
            let c = 0;
            for (; c < columns.length; ++c) if (!columns[c].some (other => Math.abs (other - n.line) < 6)) break;
            if (c === columns.length) columns.push ([]);
            columns[c].push (n.line);
            n.accX = c;
          }
          ei.accColumns = columns.length;
          if (!isRest (e)) {
            ei.head = e.duration.value === 'whole' ? G.headWhole : e.duration.value === 'half' ? G.headHalf : G.headBlack;
            ei.headW = e.duration.value === 'whole' ? 1.688 : 1.18;
            const lo = ei.notes[0].line, hi = ei.notes[ei.notes.length - 1].line;
            ei.up = drums || lo + hi < 8;
            for (let i = 1; i < ei.notes.length; ++i)
              if (ei.notes[i].line - ei.notes[i - 1].line === 1) { if (ei.up) ei.shiftRight = true; else ei.shiftLeft = true; }
          }
          per[staff].push (ei);
        }
      }
      return per;
    });

    // Horizontal spacing of each measure (in staff spaces, before justifying)
    interface Spacing { beats: number[]; before: number[]; gaps: number[]; lead: number; timeSig: number; wholeRest: boolean }
    const spacing: Spacing[] = score.measures.map ((m, mi) => {
      const s: Spacing = { beats: [], before: [], gaps: [], lead: 1, timeSig: 0, wholeRest: false };
      for (let staff = 0; staff < staves; ++staff)
        for (const e of m.staves[staff]) if (!s.beats.some (b => Math.abs (b - e.start) < eps)) s.beats.push (e.start);
      s.beats.sort ((a, b) => a - b);
      if (!s.beats.length) s.beats.push (m.start);
      let allWhole = true;
      for (let staff = 0; staff < staves; ++staff)
        allWhole = allWhole && m.staves[staff].length === 1 && isRest (m.staves[staff][0]) && m.staves[staff][0].duration.value === 'whole';
      s.wholeRest = allWhole;
      const after = new Array (s.beats.length).fill (0);
      s.before = new Array (s.beats.length).fill (0);
      for (let staff = 0; staff < staves; ++staff)
        for (const ei of info[mi][staff]) {
          const i = s.beats.findIndex (b => Math.abs (b - ei.event.start) < eps);
          const before = ei.accColumns * 1.15 + (ei.accColumns > 0 ? 0.25 : 0) + (ei.shiftLeft ? 1.1 : 0);
          let aft = isRest (ei.event) ? 1.3 : ei.headW + (ei.shiftRight ? 1.1 : 0);
          aft += ei.event.duration.dots * 0.55 + (ei.event.duration.dots > 0 ? 0.2 : 0);
          if (!isRest (ei.event) && ei.up && flagsOf (ei.event.duration.value) > 0 && ei.event.beam < 0) aft += 1;
          s.before[i] = Math.max (s.before[i], before);
          after[i] = Math.max (after[i], aft);
        }
      s.timeSig = m.showTime && mi > 0 ? 2.8 : 0;
      s.lead = 1.1 + s.before[0] + s.timeSig;
      for (let i = 0; i < s.beats.length; ++i) {
        const next = i + 1 < s.beats.length ? s.beats[i + 1] : m.start + m.beats;
        const gap = spaceFor (next - s.beats[i]);
        const need = after[i] + (i + 1 < s.beats.length ? 0.45 + s.before[i + 1] : 0.9);
        s.gaps.push (Math.max (gap, need));
      }
      if (s.wholeRest) { s.lead = 1 + s.timeSig; s.gaps = [Math.max (8, spaceFor (m.beats) * 1.4)]; }
      return s;
    });
    const naturalWidth = (mi: number) => spacing[mi].lead + spacing[mi].gaps.reduce ((a, b) => a + b, 0);

    // Lines (systems)
    const clefW = 3.6;
    const keyW = Math.abs (key.fifths) * 1.05 + (key.fifths !== 0 ? 0.7 : 0);
    const headerWidth = (first: number) => 0.8 + clefW + keyW + (score.measures[first].showTime ? 2.8 : 0) + 0.6;
    const available = (o.width - 2 * o.margin) / sp;
    const lines: { first: number; last: number; header: number }[] = [];
    for (let mi = 0; mi < score.measures.length;) {
      const header = headerWidth (mi);
      let used = header, last = mi;
      for (let k = mi; k < score.measures.length; ++k) {
        const w = naturalWidth (k) - (k === mi ? spacing[k].timeSig : 0);
        if (k > mi && used + w > available) break;
        used += w;
        last = k;
      }
      lines.push ({ first: mi, last, header });
      mi = last + 1;
    }

    // Title and tempo
    let y = o.top;
    if (o.showTitle && score.title) {
      this.titleItems.push ({ kind: 'text', text: score.title, x: o.width / 2, y: y + 3 * sp, size: 3 * sp, bold: true, faint: false, anchor: 'middle' });
      y += 4.2 * sp;
      if (score.subtitle) {
        this.titleItems.push ({ kind: 'text', text: score.subtitle, x: o.width / 2, y: y + 1.8 * sp, size: 1.8 * sp, bold: false, faint: false, anchor: 'middle' });
        y += 2.6 * sp;
      }
    }
    this.titleItems.push ({ kind: 'glyph', glyph: G.metQuarter, x: o.margin + 0.5 * sp, y: y + 2.4 * sp, scale: 0.75, source: -1 });
    this.titleItems.push ({ kind: 'text', text: `= ${Math.round (score.bpm)}`, x: o.margin + 1.8 * sp, y: y + 2.4 * sp, size: 1.7 * sp, bold: true, faint: false, anchor: 'start' });
    y += 3 * sp;
    this.titleBottom = y;

    // Place the lines
    this.measures = score.measures.map (() => ({ system: 0, x: 0, width: 0, slots: [] }));
    const staffOrder: EventInfo[][] = [[], []];

    lines.forEach ((ln, li) => {
      const sysIndex = li;
      const hi = [8, 8], lo = [0, 0];
      for (let mi = ln.first; mi <= ln.last; ++mi)
        for (let staff = 0; staff < staves; ++staff)
          for (const ei of info[mi][staff])
            for (const n of ei.notes) { hi[staff] = Math.max (hi[staff], n.line + (ei.up ? 7 : 0)); lo[staff] = Math.min (lo[staff], n.line - (ei.up ? 0 : 7)); }
      const roomAbove = (staff: number) => Math.max (3.2, (hi[staff] - 8) * 0.5 + 1.2);
      const roomBelow = (staff: number) => Math.max (3.0, -lo[staff] * 0.5 + 1.2);
      const sys: System = { top: y, bottom: 0, staffTop: [y + roomAbove (0) * sp, 0], left: o.margin, right: o.width - o.margin, firstMeasure: ln.first, lastMeasure: ln.last };
      if (staves === 2) sys.staffTop[1] = sys.staffTop[0] + (4 + Math.max (6.5, roomBelow (0) + roomAbove (1))) * sp;
      sys.bottom = sys.staffTop[staves - 1] + (4 + roomBelow (staves - 1)) * sp;
      this.systems.push (sys);
      const out: Item[] = [];
      this.items.push (out);

      // Justify
      let natural = 0, gapsTotal = 0;
      for (let mi = ln.first; mi <= ln.last; ++mi) {
        natural += naturalWidth (mi) - (mi === ln.first ? spacing[mi].timeSig : 0);
        gapsTotal += spacing[mi].gaps.reduce ((a, b) => a + b, 0);
      }
      const lastLine = li + 1 === lines.length;
      const spare = available - ln.header - natural;
      let stretch = 1;
      if (gapsTotal > 0 && spare > 0 && (!lastLine || o.justifyLast || spare < 0.3 * available)) stretch = 1 + spare / gapsTotal;

      const x0 = sys.left;
      let contentRight = x0 + ln.header * sp;
      for (let mi = ln.first; mi <= ln.last; ++mi) {
        contentRight += (spacing[mi].lead - (mi === ln.first ? spacing[mi].timeSig : 0)) * sp;
        for (const g of spacing[mi].gaps) contentRight += g * stretch * sp;
      }
      sys.right = Math.min (sys.right, contentRight);

      const addLine = (x1: number, y1: number, x2: number, y2: number, thickness: number) => out.push ({ kind: 'line', x1, y1, x2, y2, thickness });
      const addGlyph = (glyph: number, gx: number, gy: number, source = -1, scale = 1) => out.push ({ kind: 'glyph', glyph, x: gx, y: gy, scale, source });
      const addPath = (d: string, source = -1) => out.push ({ kind: 'path', d, source });

      for (let staff = 0; staff < staves; ++staff) {
        for (let l = 0; l < 5; ++l) { const ly = sys.staffTop[staff] + l * sp; addLine (x0, ly, sys.right, ly, 0.13 * sp); }
        const clef = staffClef (score, staff);
        const cx = x0 + 0.8 * sp;
        if (clef === 'bass') addGlyph (G.fClef, cx, this.lineY (sysIndex, staff, 6));
        else if (clef === 'percussion') addGlyph (G.percClef, cx + 0.6 * sp, this.lineY (sysIndex, staff, 4));
        else addGlyph (G.gClef, cx, this.lineY (sysIndex, staff, 2));
        if (clef !== 'percussion' && key.fifths !== 0) {
          const sharpLines = [8, 5, 9, 6, 3, 7, 4], flatLines = [4, 7, 3, 6, 2, 5, 1];
          const shift = clef === 'bass' ? -2 : 0;
          for (let i = 0; i < Math.abs (key.fifths); ++i) {
            const l = (key.fifths > 0 ? sharpLines[i] : flatLines[i]) + shift;
            addGlyph (key.fifths > 0 ? G.sharp : G.flat, x0 + (0.8 + clefW + 0.3 + i * 1.05) * sp, this.lineY (sysIndex, staff, l));
          }
        }
        if (score.measures[ln.first].showTime) {
          const tx = x0 + (0.8 + clefW + keyW + 0.3) * sp;
          addGlyph (G.timeSig0 + Math.max (0, Math.min (9, score.measures[ln.first].beats)), tx, this.lineY (sysIndex, staff, 6));
          addGlyph (G.timeSig0 + 4, tx, this.lineY (sysIndex, staff, 2));
        }
      }
      if (staves === 2) {
        // Brace and the line that joins the staves
        const top = sys.staffTop[0], bottom = sys.staffTop[1] + 4 * sp;
        addLine (x0, top, x0, bottom, 0.16 * sp);
        const ky = (bottom - top) / (3.992 * sp), kx = ky * 0.9;
        out.push ({ kind: 'glyph', glyph: G.brace, x: x0 - 0.35 * sp - 0.328 * sp * kx, y: bottom - 0.004 * sp * ky, scale: -ky, source: -1 });
      }
      if (ln.first > 0)
        out.push ({ kind: 'text', text: String (score.measures[ln.first].number), x: x0, y: sys.staffTop[0] - 1.0 * sp, size: 1.25 * sp, bold: false, faint: true, anchor: 'start' });

      // Measures
      let mx = x0 + ln.header * sp;
      for (let mi = ln.first; mi <= ln.last; ++mi) {
        const m = score.measures[mi], s = spacing[mi], geo = this.measures[mi];
        geo.system = sysIndex;
        geo.x = mx;
        const timeSig = mi === ln.first ? 0 : s.timeSig;
        if (timeSig > 0)
          for (let staff = 0; staff < staves; ++staff) {
            addGlyph (G.timeSig0 + Math.max (0, Math.min (9, m.beats)), mx + 0.6 * sp, this.lineY (sysIndex, staff, 6));
            addGlyph (G.timeSig0 + 4, mx + 0.6 * sp, this.lineY (sysIndex, staff, 2));
          }
        let x = mx + (s.lead - (mi === ln.first ? s.timeSig : 0)) * sp;
        s.beats.forEach ((b, i) => { geo.slots.push ({ beat: b, x }); x += s.gaps[i] * stretch * sp; });
        geo.width = x - mx;
        mx = x;
        // Bar line
        const top = sys.staffTop[0], bottom = sys.staffTop[staves - 1] + 4 * sp;
        if (mi + 1 === score.measures.length) {
          addLine (x - 0.75 * sp, top, x - 0.75 * sp, bottom, 0.16 * sp);
          addPath (`M${x - 0.5 * sp} ${top}h${0.5 * sp}v${bottom - top}h${-0.5 * sp}Z`);
        } else addLine (x, top, x, bottom, 0.16 * sp);
        for (let staff = 0; staff < staves; ++staff)
          for (const ei of info[mi][staff]) {
            ei.system = sysIndex;
            ei.x = (geo.slots.find (sl => Math.abs (sl.beat - ei.event.start) < eps) ?? geo.slots[0]).x;
            staffOrder[staff].push (ei);
          }
      }

      // Draw the events of this line
      for (let mi = ln.first; mi <= ln.last; ++mi) {
        const geo = this.measures[mi], m = score.measures[mi];
        for (let staff = 0; staff < staves; ++staff) {
          const evs = info[mi][staff];
          for (const ei of evs) {
            const e = ei.event;
            if (isRest (e)) {
              let rx = ei.x, line = 4;
              const restGlyph: Record<Value, number> = { whole: G.restWhole, half: G.restHalf, quarter: G.restQuarter, eighth: G.rest8, sixteenth: G.rest8 + 1, thirtySecond: G.rest8 + 2 };
              const glyph = restGlyph[e.duration.value];
              if (e.duration.value === 'whole') line = 6;
              if (e.duration.value === 'whole' && e.length >= m.beats - eps) rx = geo.x + (geo.width - 1.13 * sp) * 0.5 + 0.4 * sp;
              addGlyph (glyph, rx, this.lineY (sysIndex, staff, line));
              for (let d = 0; d < e.duration.dots; ++d) addGlyph (G.dot, rx + (glyphWidth (glyph) + 0.35 + 0.5 * d) * sp, this.lineY (sysIndex, staff, 5));
              continue;
            }
            // Heads (seconds on the other side of the stem)
            const w = ei.headW * sp;
            let previousShifted = false;
            ei.notes.forEach ((n, i) => {
              n.x = ei.x;
              n.y = this.lineY (sysIndex, staff, n.line);
              const second = i > 0 && n.line - ei.notes[i - 1].line === 1;
              if (ei.up && second && !previousShifted) { n.x = ei.x + w - 0.12 * sp; previousShifted = true; } else previousShifted = false;
            });
            if (!ei.up) {
              previousShifted = false;
              for (let i = ei.notes.length - 2; i >= 0; --i) {
                const n = ei.notes[i];
                const second = ei.notes[i + 1].line - n.line === 1;
                if (second && !previousShifted) { n.x = ei.x - w + 0.12 * sp; previousShifted = true; } else previousShifted = false;
              }
            }
            let minX = ei.x, maxX = ei.x + w;
            for (const n of ei.notes) { minX = Math.min (minX, n.x); maxX = Math.max (maxX, n.x + w); }
            // Ledger lines
            const lo2 = ei.notes[0].line, hi2 = ei.notes[ei.notes.length - 1].line;
            for (let l = -2; l >= lo2; l -= 2) addLine (minX - 0.4 * sp, this.lineY (sysIndex, staff, l), maxX + 0.4 * sp, this.lineY (sysIndex, staff, l), 0.16 * sp);
            for (let l = 10; l <= hi2; l += 2) addLine (minX - 0.4 * sp, this.lineY (sysIndex, staff, l), maxX + 0.4 * sp, this.lineY (sysIndex, staff, l), 0.16 * sp);
            for (const n of ei.notes) {
              addGlyph (n.cross ? G.headX : ei.head, n.x, n.y, n.source);
              this.heads.push ({ source: n.source, pitch: n.pitch, start: e.start, staff, x: n.x, y: n.y - 0.5 * sp, w, h: sp });
              if (n.showAccidental) addGlyph (accidentalGlyph (n.alter), minX - (0.25 + (n.accX + 1) * 1.15) * sp, n.y, n.source);
              for (let d = 0; d < e.duration.dots; ++d) addGlyph (G.dot, maxX + (0.35 + 0.55 * d) * sp, n.y + (n.line % 2 === 0 ? -0.5 * sp : 0), n.source);
            }
            // Stems (beamed ones later)
            if (e.duration.value === 'whole') continue;
            ei.hasStem = true;
            const stemW = 0.12 * sp;
            ei.stemX = ei.up ? ei.x + w - stemW * 0.5 : ei.x + stemW * 0.5;
            if (e.beam >= 0) continue;
            const flags = flagsOf (e.duration.value);
            const extra = flags >= 2 ? (flags - 1) * 0.75 * sp : 0;
            const topY = ei.notes[ei.notes.length - 1].y, bottomY = ei.notes[0].y;
            const middle = this.lineY (sysIndex, staff, 4);
            if (ei.up) {
              ei.stemTip = topY - 3.5 * sp - extra;
              if (hi2 < 0) ei.stemTip = Math.min (ei.stemTip, middle);
              addLine (ei.stemX, bottomY - 0.17 * sp, ei.stemX, ei.stemTip, stemW);
            } else {
              ei.stemTip = bottomY + 3.5 * sp + extra;
              if (lo2 > 8) ei.stemTip = Math.max (ei.stemTip, middle);
              addLine (ei.stemX, topY + 0.17 * sp, ei.stemX, ei.stemTip, stemW);
            }
            if (flags > 0) addGlyph (G.flag8Up + 2 * (flags - 1) + (ei.up ? 0 : 1), ei.stemX - stemW * 0.5, ei.stemTip, ei.notes[ei.notes.length - 1].source);
          }

          // Beams
          const groups = new Map<number, EventInfo[]> ();
          for (const ei of evs) if (ei.event.beam >= 0 && !isRest (ei.event)) { const g = groups.get (ei.event.beam) ?? []; g.push (ei); groups.set (ei.event.beam, g); }
          for (const group of groups.values()) {
            if (group.length < 2) continue;
            let lineSum = 0, count = 0, maxFlags = 1;
            for (const ei of group) { for (const n of ei.notes) { lineSum += n.line; ++count; } maxFlags = Math.max (maxFlags, flagsOf (ei.event.duration.value)); }
            const up = drums || lineSum / Math.max (1, count) < 4;
            const stemW = 0.12 * sp;
            for (const ei of group) { ei.up = up; ei.stemX = up ? ei.x + ei.headW * sp - stemW * 0.5 : ei.x + stemW * 0.5; }
            const tipOf = (ei: EventInfo) => (up ? ei.notes[ei.notes.length - 1].y - 3.5 * sp : ei.notes[0].y + 3.5 * sp);
            const xa = group[0].stemX, xb = group[group.length - 1].stemX;
            let ya = tipOf (group[0]);
            const yb0 = tipOf (group[group.length - 1]);
            const dy = Math.max (-sp, Math.min (sp, yb0 - ya));
            const slope = xb > xa ? dy / (xb - xa) : 0;
            const need = (2.6 + 0.75 * (maxFlags - 1)) * sp;
            let shift = 0;
            for (const ei of group) {
              const by = ya + slope * (ei.stemX - xa);
              if (up) shift = Math.max (shift, by - (ei.notes[ei.notes.length - 1].y - need));
              else shift = Math.min (shift, by - (ei.notes[0].y + need));
            }
            ya -= shift;
            const beamY = (bx: number) => ya + slope * (bx - xa);
            for (const ei of group) {
              ei.stemTip = beamY (ei.stemX);
              const from = up ? ei.notes[0].y - 0.17 * sp : ei.notes[ei.notes.length - 1].y + 0.17 * sp;
              addLine (ei.stemX, from, ei.stemX, ei.stemTip, stemW);
            }
            const thick = 0.5 * sp;
            const beamSegment = (bx0: number, bx1: number, level: number) => {
              const off = level * 0.75 * sp * (up ? 1 : -1);
              const y0 = beamY (bx0) + off, y1 = beamY (bx1) + off, t = up ? thick : -thick;
              addPath (`M${bx0} ${y0}L${bx1} ${y1}L${bx1} ${y1 + t}L${bx0} ${y0 + t}Z`);
            };
            beamSegment (xa - stemW * 0.5, xb + stemW * 0.5, 0);
            for (let level = 1; level < maxFlags; ++level)
              group.forEach ((ei, i) => {
                if (flagsOf (ei.event.duration.value) <= level) return;
                const nextHas = i + 1 < group.length && flagsOf (group[i + 1].event.duration.value) > level;
                const prevHas = i > 0 && flagsOf (group[i - 1].event.duration.value) > level;
                if (nextHas) beamSegment (ei.stemX - stemW * 0.5, group[i + 1].stemX + stemW * 0.5, level);
                else if (!prevHas) {
                  const stub = 1.1 * sp;
                  if (i === 0) beamSegment (ei.stemX - stemW * 0.5, ei.stemX + stub, level);
                  else beamSegment (ei.stemX - stub, ei.stemX + stemW * 0.5, level);
                }
              });
          }
        }
      }
      y = sys.bottom + 1.2 * sp;
    });

    // Ties (they can cross to the next line)
    for (let staff = 0; staff < staves; ++staff) {
      const order = staffOrder[staff];
      for (let i = 0; i + 1 < order.length; ++i) {
        const a = order[i];
        if (!a.event.tieToNext) continue;
        const b = order[i + 1];
        a.notes.forEach ((na, k) => {
          const nb = b.notes.find (n => n.pitch === na.pitch);
          if (!nb) return;
          const above = a.notes.length === 1 ? !a.up : k >= a.notes.length / 2;
          const dir = above ? -1 : 1;
          const tie = (system: number, tx0: number, tx1: number, ty: number) => {
            if (tx1 - tx0 < 0.5 * sp) return;
            const h = Math.min (1.1 * sp, 0.12 * (tx1 - tx0) + 0.35 * sp);
            const yy = ty + dir * 0.55 * sp, xm = (tx0 + tx1) / 2;
            this.items[system].push ({ kind: 'path', source: -1,
              d: `M${tx0} ${yy}Q${xm} ${yy + dir * 2 * h} ${tx1} ${yy}Q${xm} ${yy + dir * (2 * h - 0.44 * sp)} ${tx0} ${yy}Z` });
          };
          const startX = na.x + a.headW * sp + 0.1 * sp;
          if (a.system === b.system) tie (a.system, startX, nb.x - 0.1 * sp, na.y);
          else {
            tie (a.system, startX, this.systems[a.system].right - 0.3 * sp, na.y);
            tie (b.system, this.measures[b.measure].x - 0.8 * sp, nb.x - 0.1 * sp, nb.y);
          }
        });
      }
    }
    this.height = (this.systems.length ? this.systems[this.systems.length - 1].bottom : y) + 2 * sp;
  }

  /** The note head at a point (the nearest one). */
  noteAt (px: number, py: number): NoteHit | null {
    let best: NoteHit | null = null, bestD = 1e9;
    const m = 0.35 * this.sp;
    for (const h of this.heads) {
      if (px < h.x - m || px > h.x + h.w + m || py < h.y - m || py > h.y + h.h + m) continue;
      const d = Math.hypot (h.x + h.w / 2 - px, h.y + h.h / 2 - py);
      if (d < bestD) { bestD = d; best = h; }
    }
    return best;
  }

  /** Where a click would put a note: beat (on the grid) and pitch (in the key). */
  placeAt (px: number, py: number): Place | null {
    const sp = this.sp, score = this.score;
    for (let s = 0; s < this.systems.length; ++s) {
      const sys = this.systems[s];
      if (py < sys.top || py > sys.bottom || px < sys.left || px > sys.right) continue;
      let staff = 0;
      if (numStaves (score) === 2) staff = py > (sys.staffTop[0] + 4 * sp + sys.staffTop[1]) * 0.5 ? 1 : 0;
      const bottom = sys.staffTop[staff] + 4 * sp;
      const line = Math.round ((bottom - py) / (sp * 0.5));
      const place: Place = { beat: 0, pitch: 60, staff, diatonic: this.bottomDiatonic (staff) + line, system: s, y: bottom - line * sp * 0.5 };
      if (score.clef === 'percussion') {
        let bestPitch = 38, bestDist = 1000;
        for (const d of [36, 38, 42, 49, 51, 48, 45, 41, 44]) {
          const dist = Math.abs (drumPlace (d).diatonic - place.diatonic);
          if (dist < bestDist) { bestDist = dist; bestPitch = d; }
        }
        place.pitch = bestPitch;
      } else place.pitch = Math.max (0, Math.min (127, pitchOfDiatonic (place.diatonic, score.key)));
      for (let mi = sys.firstMeasure; mi <= sys.lastMeasure; ++mi) {
        const geo = this.measures[mi];
        if (px < geo.x || px > geo.x + geo.width) continue;
        const m = score.measures[mi];
        let beat = m.start;
        geo.slots.forEach ((sl, i) => {
          const b1 = i + 1 < geo.slots.length ? geo.slots[i + 1].beat : m.start + m.beats;
          const x0 = sl.x - 0.6 * sp, x1 = i + 1 < geo.slots.length ? geo.slots[i + 1].x - 0.6 * sp : geo.x + geo.width;
          if (px >= x0 && px < x1) beat = sl.beat + (b1 - sl.beat) * ((px - x0) / Math.max (1, x1 - x0));
        });
        const g = score.grid;
        beat = m.start + Math.floor ((beat - m.start) / g + 1e-6) * g;
        place.beat = Math.max (m.start, Math.min (m.start + m.beats - g, beat));
        return place;
      }
    }
    return null;
  }

  /** The x of a beat and the line it is on (for the playhead), if inside the score. */
  pointForBeat (beat: number): { system: number; x: number } | null {
    for (let mi = 0; mi < this.score.measures.length; ++mi) {
      const m = this.score.measures[mi];
      if (beat < m.start - eps || beat >= m.start + m.beats - eps) continue;
      const geo = this.measures[mi];
      let b0 = m.start, x0 = geo.slots.length ? geo.slots[0].x : geo.x, nextBeat = m.start + m.beats, x1 = geo.x + geo.width;
      geo.slots.forEach ((sl, i) => {
        if (sl.beat > beat + eps) return;
        b0 = sl.beat; x0 = sl.x;
        nextBeat = i + 1 < geo.slots.length ? geo.slots[i + 1].beat : m.start + m.beats;
        x1 = i + 1 < geo.slots.length ? geo.slots[i + 1].x : geo.x + geo.width;
      });
      return { system: geo.system, x: x0 + ((beat - b0) / Math.max (1e-6, nextBeat - b0)) * (x1 - x0) };
    }
    return null;
  }

  /** The whole score as SVG (glyphs as Bravura text). Note parts carry data-source for colouring. */
  toSvg (colours: { paper: string; ink: string; faint: string; selected: string } = { paper: '#fdfcf8', ink: '#1d1d1f', faint: '#8a8a8e', selected: '#2f7de1' },
         isSelected: (source: number) => boolean = () => false): string {
    const sp = this.sp, w = this.options.width, h = Math.ceil (this.height);
    const parts: string[] = [];
    const fmt = (v: number) => (Math.round (v * 100) / 100).toString();
    const draw = (it: Item) => {
      switch (it.kind) {
        case 'glyph': {
          const fill = it.source >= 0 && isSelected (it.source) ? ` fill="${colours.selected}"` : '';
          const src = it.source >= 0 ? ` data-source="${it.source}"` : '';
          if (it.scale < 0) {
            // the brace: stretched to the staves (scale = -vertical factor, 0.9 of it across)
            const ky = -it.scale, kx = ky * 0.9;
            parts.push (`<text class="m" transform="translate(${fmt (it.x)} ${fmt (it.y)}) scale(${fmt (kx)} ${fmt (ky)})" font-size="${fmt (4 * sp)}">&#x${it.glyph.toString (16)};</text>`);
          } else parts.push (`<text class="m" x="${fmt (it.x)}" y="${fmt (it.y)}" font-size="${fmt (4 * sp * it.scale)}"${fill}${src}>&#x${it.glyph.toString (16)};</text>`);
          break;
        }
        case 'line':
          parts.push (`<line x1="${fmt (it.x1)}" y1="${fmt (it.y1)}" x2="${fmt (it.x2)}" y2="${fmt (it.y2)}" stroke="${colours.ink}" stroke-width="${fmt (Math.max (1, it.thickness))}"/>`);
          break;
        case 'path':
          parts.push (`<path d="${it.d}"${it.source >= 0 && isSelected (it.source) ? ` fill="${colours.selected}"` : ''}/>`);
          break;
        case 'text': {
          const t = it.text.replace (/&/g, '&amp;').replace (/</g, '&lt;');
          parts.push (`<text class="t" x="${fmt (it.x)}" y="${fmt (it.y)}" font-size="${fmt (it.size)}"${it.bold ? ' font-weight="700"' : ''}${it.faint ? ` fill="${colours.faint}"` : ''}${it.anchor === 'middle' ? ' text-anchor="middle"' : ''}>${t}</text>`);
          break;
        }
      }
    };
    for (const it of this.titleItems) draw (it);
    for (const sys of this.items) for (const it of sys) draw (it);
    return `<svg xmlns="http://www.w3.org/2000/svg" width="${w}" height="${h}" viewBox="0 0 ${w} ${h}">`
         + `<rect width="${w}" height="${h}" fill="${colours.paper}"/>`
         + `<g fill="${colours.ink}">${parts.join ('')}</g></svg>`;
  }
}

export type { NEvent };
