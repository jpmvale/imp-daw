// Keeps the plain project object (what the whole app edits) and a Yjs document in step.
//
// push() turns local edits into the smallest Yjs changes, so two people editing different
// notes, steps or tracks at the same time both keep their work. pull() writes remote changes
// back into the same JS objects (a clip being dragged stays the same object), which is why
// every object is bound to its Y type.
//
// Objects become Y.Maps and arrays Y.Arrays. Per-step arrays (steps, vel) become Y.Maps keyed
// by index, so toggling two different steps at once never shifts the pattern.
import * as Y from 'yjs';

type Obj = Record<string, unknown>;
type YType = Y.Map<unknown> | Y.Array<unknown>;

const indexedKeys = new Set (['steps', 'vel']);
const isObject = (v: unknown): v is Obj => typeof v === 'object' && v !== null && !Array.isArray (v);

/** Longest increasing subsequence of a list of numbers: the positions to keep. */
function longestIncreasing (seq: number[]): Set<number> {
  const tails: number[] = [], prev = new Array<number> (seq.length).fill (-1);
  for (let i = 0; i < seq.length; ++i) {
    let lo = 0, hi = tails.length;
    while (lo < hi) { const mid = (lo + hi) >> 1; if (seq[tails[mid]] < seq[i]) lo = mid + 1; else hi = mid; }
    if (lo > 0) prev[i] = tails[lo - 1];
    tails[lo] = i;
  }
  const keep = new Set<number>();
  for (let i = tails.length ? tails[tails.length - 1] : -1; i >= 0; i = prev[i]) keep.add (i);
  return keep;
}

export class Binder {
  private toLocal = new WeakMap<YType, object>();
  private toShared = new WeakMap<object, YType>();

  constructor (readonly root: Y.Map<unknown>) {}

  /** The document as a fresh plain object, bound to it. */
  read<T extends object>(): T {
    const o = this.fromY (this.root) as T;
    return o;
  }

  /** Local object -> document. Call inside a transaction. */
  push (obj: object) {
    this.bind (this.root, obj);
    this.pushMap (this.root, obj as Obj);
  }

  /** Document -> the same local object, in place. */
  pull (obj: object) {
    this.bind (this.root, obj);
    this.pullMap (this.root, obj as Obj);
  }

  private bind (y: YType, o: object) { this.toLocal.set (y, o); this.toShared.set (o, y); }

  // ---------------------------------------------------------------- building

  private toY (v: unknown, key?: string): unknown {
    if (Array.isArray (v)) {
      if (key !== undefined && indexedKeys.has (key)) {
        const m = new Y.Map<unknown>();
        m.set ('n', v.length);
        v.forEach ((x, i) => { if (x !== undefined) m.set (String (i), x); });
        this.bind (m, v);
        return m;
      }
      const a = new Y.Array<unknown>();
      a.push (v.map (x => this.toY (x)));
      this.bind (a, v);
      return a;
    }
    if (isObject (v)) {
      const m = new Y.Map<unknown>();
      for (const [k, x] of Object.entries (v)) if (x !== undefined) m.set (k, this.toY (x, k));
      this.bind (m, v);
      return m;
    }
    return v;
  }

  private fromY (y: unknown, key?: string): unknown {
    if (y instanceof Y.Map) {
      if (key !== undefined && indexedKeys.has (key)) {
        const n = Number (y.get ('n') ?? 0);
        const a = Array.from ({ length: n }, (_, i) => y.get (String (i)));
        this.bind (y, a);
        return a;
      }
      const o: Obj = {};
      y.forEach ((x, k) => { o[k] = this.fromY (x, k); });
      this.bind (y, o);
      return o;
    }
    if (y instanceof Y.Array) {
      const a = y.toArray().map (x => this.fromY (x));
      this.bind (y, a);
      return a;
    }
    return y;
  }

  // ---------------------------------------------------------------- local -> shared

  private pushValue (parent: Y.Map<unknown>, key: string, v: unknown) {
    const cur = parent.get (key);
    if (Array.isArray (v) && indexedKeys.has (key)) {
      if (cur instanceof Y.Map) { this.bind (cur, v); this.pushIndexed (cur, v); } else parent.set (key, this.toY (v, key));
    } else if (Array.isArray (v)) {
      if (cur instanceof Y.Array) { this.bind (cur, v); this.pushArray (cur, v); } else parent.set (key, this.toY (v));
    } else if (isObject (v)) {
      if (cur instanceof Y.Map) { this.bind (cur, v); this.pushMap (cur, v); } else parent.set (key, this.toY (v));
    } else if (cur !== v) {
      parent.set (key, v);
    }
  }

  private pushMap (m: Y.Map<unknown>, o: Obj) {
    for (const [k, v] of Object.entries (o)) {
      if (v === undefined) { if (m.has (k)) m.delete (k); }
      else this.pushValue (m, k, v);
    }
    for (const k of [...m.keys()]) if (o[k] === undefined) m.delete (k);
  }

  private pushIndexed (m: Y.Map<unknown>, a: unknown[]) {
    if (m.get ('n') !== a.length) m.set ('n', a.length);
    a.forEach ((x, i) => {
      const k = String (i);
      if (x === undefined) { if (m.has (k)) m.delete (k); }
      else if (m.get (k) !== x) m.set (k, x);
    });
    for (const k of [...m.keys()]) if (k !== 'n' && Number (k) >= a.length) m.delete (k);
  }

  private pushArray (arr: Y.Array<unknown>, list: unknown[]) {
    const items = arr.toArray();
    const index = new Map<unknown, number>();
    items.forEach ((y, i) => { if (y instanceof Y.Map) index.set (y, i); });
    // Which shared item each local element is: the one it is bound to, else the one with its id
    const used = new Set<number>();
    const match = list.map (o => {
      if (!isObject (o)) return -1;
      let i = index.get (this.toShared.get (o));
      if (i === undefined && typeof o.id === 'string')
        i = items.findIndex ((y, j) => !used.has (j) && y instanceof Y.Map && y.get ('id') === o.id);
      if (i === undefined || i < 0 || used.has (i)) return -1;
      used.add (i);
      return i;
    });
    // Keep the longest run already in order; everything else is deleted and inserted again
    const matched = match.map ((i, at) => ({ i, at })).filter (x => x.i >= 0);
    const keepAt = longestIncreasing (matched.map (x => x.i));
    const keep = new Set (matched.filter ((_, j) => keepAt.has (j)).map (x => x.i));
    for (let i = items.length - 1; i >= 0; --i) if (!keep.has (i)) arr.delete (i, 1);
    list.forEach ((o, at) => {
      const i = match[at];
      if (i >= 0 && keep.has (i)) {
        const y = items[i] as Y.Map<unknown>;
        this.bind (y, o as object);
        this.pushMap (y, o as Obj);
      } else {
        arr.insert (at, [this.toY (o)]);
      }
    });
  }

  // ---------------------------------------------------------------- shared -> local

  private pullMap (m: Y.Map<unknown>, o: Obj) {
    m.forEach ((y, k) => {
      const cur = o[k];
      if (y instanceof Y.Map && indexedKeys.has (k)) {
        if (Array.isArray (cur)) { this.bind (y, cur); this.pullIndexed (y, cur); } else o[k] = this.fromY (y, k);
      } else if (y instanceof Y.Array) {
        if (Array.isArray (cur)) { this.bind (y, cur); this.pullArray (y, cur); } else o[k] = this.fromY (y);
      } else if (y instanceof Y.Map) {
        if (isObject (cur)) { this.bind (y, cur); this.pullMap (y, cur); } else o[k] = this.fromY (y);
      } else if (cur !== y) {
        o[k] = y;
      }
    });
    for (const k of Object.keys (o)) if (!m.has (k)) delete o[k];
  }

  private pullIndexed (m: Y.Map<unknown>, a: unknown[]) {
    const n = Number (m.get ('n') ?? 0);
    a.length = n;
    for (let i = 0; i < n; ++i) a[i] = m.get (String (i));
  }

  private pullArray (arr: Y.Array<unknown>, list: unknown[]) {
    const next = arr.toArray().map (y => {
      if (y instanceof Y.Map) {
        const o = this.toLocal.get (y);
        if (isObject (o)) { this.pullMap (y, o); return o; }
      }
      return this.fromY (y);
    });
    list.length = 0;
    list.push (...next);
  }
}
