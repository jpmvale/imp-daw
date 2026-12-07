// Session View playback: clips in slots loop, launched on the beat (launch quantisation), and
// follow actions move on to other clips. Mirrors the app's Session (Tracktion clip launcher).
// A track playing its slots is silent in the arrangement until "Voltar ao arranjo".
import type { Clip, Follow, Project, Track } from './project';

export const followChoices: { id: string; name: string; short: string }[] = [
  { id: '', name: 'Nenhuma (continua em loop)', short: '' },
  { id: 'trackNext', name: 'Próximo clipe (o de baixo)', short: 'Próximo' },
  { id: 'trackPrevious', name: 'Clipe anterior (o de cima)', short: 'Anterior' },
  { id: 'trackRoundRobin', name: 'Próximo, e do último volta ao primeiro', short: 'Em ciclo' },
  { id: 'trackFirst', name: 'Primeiro clipe da faixa', short: 'Primeiro' },
  { id: 'trackLast', name: 'Último clipe da faixa', short: 'Último' },
  { id: 'trackAny', name: 'Qualquer clipe (sorteado)', short: 'Qualquer' },
  { id: 'trackOther', name: 'Outro clipe (sorteado, nunca o mesmo)', short: 'Outro' },
  { id: 'globalPlayAgain', name: 'Tocar de novo do começo', short: 'De novo' },
  { id: 'globalStop', name: 'Parar', short: 'Parar' },
  { id: 'globalReturnToArrangement', name: 'Voltar a tocar o arranjo', short: 'Arranjo' },
  { id: 'currentGroupNext', name: 'Próximo do grupo', short: 'Próx. do grupo' },
  { id: 'currentGroupRoundRobin', name: 'Em ciclo dentro do grupo', short: 'Ciclo no grupo' },
  { id: 'currentGroupOther', name: 'Outro do grupo (sorteado)', short: 'Outro do grupo' },
  { id: 'nextGroupFirst', name: 'Primeiro do próximo grupo', short: 'Próximo grupo' },
  { id: 'previousGroupFirst', name: 'Primeiro do grupo anterior', short: 'Grupo anterior' },
  { id: 'otherGroupAny', name: 'Qualquer clipe de outro grupo', short: 'Outro grupo' },
];

export const launchOptions: { value: number; name: string }[] = [
  { value: 0, name: 'Nenhuma' }, { value: 4, name: '4 compassos' }, { value: 2, name: '2 compassos' }, { value: 1, name: '1 compasso' },
  { value: 0.5, name: '1/2' }, { value: 0.25, name: '1/4' }, { value: 0.125, name: '1/8' }, { value: 0.0625, name: '1/16' },
];

export function describeFollow (f: Follow | undefined): string {
  if (!f || !f.action) return '';
  const name = (id: string) => followChoices.find (c => c.id === id)?.short ?? id;
  let s = name (f.action);
  if (f.other && f.chance < 0.999) s += ` ${Math.round (f.chance * 100)}% / ${name (f.other)}`;
  return s;
}

export const sceneCount = (p: Project) =>
  Math.max (p.scenes?.length ?? 0, ...p.tracks.map (t => (t.slots ? Math.max (-1, ...Object.keys (t.slots).map (Number)) + 1 : 0)));

export const slotClip = (t: Track, scene: number): Clip | undefined => t.slots?.[scene];

/** Each track's clips play over and over: the loop length of a slot clip. */
export const loopLength = (c: Clip) => Math.max (0.25, c.type === 'step' ? c.numSteps * c.stepLength : c.length);

export type SlotState = 'empty' | 'stopped' | 'queued' | 'playing' | 'stopping';

interface TrackState {
  scene: number;            // the playing slot (-1: none)
  origin: number;           // song beat where the clip started
  followAt: number;         // when its follow action fires (Infinity: never)
  queued: { scene: number; at: number } | null;   // scene -1 = stop
  inSession: boolean;       // the arrangement is silent for this track
}

/** A piece of a slot clip to play: content beat 0 sits at song beat `origin`. */
export interface Piece { track: Track; clip: Clip; scene: number; origin: number; from: number; to: number }

export class SessionPlayer {
  private states = new Map<string, TrackState>();
  /** Called when a follow action sends the track back to the arrangement or something else changes on its own. */
  onChange: (() => void) | null = null;

  constructor (public project: Project, private random: () => number = Math.random) {}

  private stateOf (t: Track): TrackState {
    let s = this.states.get (t.id);
    if (!s) { s = { scene: -1, origin: 0, followAt: Infinity, queued: null, inSession: false }; this.states.set (t.id, s); }
    return s;
  }

  /** The next launch point at or after a beat. */
  quantise (beat: number): number {
    const q = (this.project.launchQ ?? 1) * 4;
    if (q <= 0) return beat;
    return Math.ceil (beat / q - 1e-6) * q;
  }

  isInSession (t: Track) { return this.states.get (t.id)?.inSession ?? false; }
  get anyInSession() { return this.project.tracks.some (t => this.isInSession (t)); }
  playingScene (t: Track) { return this.states.get (t.id)?.scene ?? -1; }

  slotState (t: Track, scene: number): SlotState {
    if (!slotClip (t, scene)) return 'empty';
    const s = this.states.get (t.id);
    if (!s) return 'stopped';
    if (s.queued && s.queued.scene === scene) return 'queued';
    if (s.scene === scene) return s.queued ? 'stopping' : 'playing';
    return 'stopped';
  }

  /** 0..1 through the playing clip's loop. */
  progress (t: Track, beat: number): number {
    const s = this.states.get (t.id);
    const c = s && s.scene >= 0 ? slotClip (t, s.scene) : undefined;
    if (!s || !c || beat < s.origin) return 0;
    const len = loopLength (c);
    return ((beat - s.origin) % len) / len;
  }

  /** Launch now (when stopped: `now` is where playback starts) or at the next launch point. */
  launch (t: Track, scene: number, now: number, immediately = false) {
    const s = this.stateOf (t);
    if (!slotClip (t, scene)) { this.stop (t, now, immediately); return; }
    s.inSession = true;
    s.queued = { scene, at: immediately ? now : this.quantise (now) };
  }

  stop (t: Track, now: number, immediately = false) {
    const s = this.stateOf (t);
    if (s.scene < 0 && !s.queued) return;
    s.queued = { scene: -1, at: immediately ? now : this.quantise (now) };
  }

  launchScene (scene: number, now: number, immediately = false) {
    for (const t of this.project.tracks) {
      if (t.kind === 'audio') continue;
      if (slotClip (t, scene)) this.launch (t, scene, now, immediately);
      else if (this.isInSession (t)) this.stop (t, now, immediately);
    }
  }

  stopAll (now: number, immediately = false) {
    for (const t of this.project.tracks) if (this.isInSession (t)) this.stop (t, now, immediately);
  }

  backToArrangement() { this.states.clear(); this.onChange?.(); }

  /** The transport stopped: every clip stops (the tracks stay off the arrangement, as in the app). */
  reset() {
    for (const s of this.states.values()) { s.scene = -1; s.followAt = Infinity; s.queued = null; }
  }

  // ------------------------------------------------------------ follow actions

  private followTarget (t: Track, from: number, action: string): number | null {
    const scenes = sceneCount (this.project);
    const filled: number[] = [];
    for (let i = 0; i < scenes; ++i) if (slotClip (t, i)) filled.push (i);
    const at = filled.indexOf (from);
    // groups: runs of clips with no empty slot between them
    const groups: number[][] = [];
    for (let i = 0; i < scenes; ++i) {
      if (!slotClip (t, i)) continue;
      if (groups.length && groups[groups.length - 1].at (-1) === i - 1) groups[groups.length - 1].push (i);
      else groups.push ([i]);
    }
    const gi = groups.findIndex (g => g.includes (from));
    const group = groups[gi] ?? [from];
    const inGroup = group.indexOf (from);
    const pick = (list: number[]) => list[Math.min (list.length - 1, Math.floor (this.random() * list.length))];
    switch (action) {
      case 'trackNext': return at >= 0 && at + 1 < filled.length ? filled[at + 1] : null;
      case 'trackPrevious': return at > 0 ? filled[at - 1] : null;
      case 'trackRoundRobin': return filled[(at + 1) % filled.length];
      case 'trackFirst': return filled[0] ?? null;
      case 'trackLast': return filled.at (-1) ?? null;
      case 'trackAny': return pick (filled);
      case 'trackOther': return filled.length > 1 ? pick (filled.filter (x => x !== from)) : null;
      case 'globalPlayAgain': return from;
      case 'currentGroupNext': return inGroup + 1 < group.length ? group[inGroup + 1] : null;
      case 'currentGroupRoundRobin': return group[(inGroup + 1) % group.length];
      case 'currentGroupOther': return group.length > 1 ? pick (group.filter (x => x !== from)) : null;
      case 'nextGroupFirst': return groups[gi + 1]?.[0] ?? null;
      case 'previousGroupFirst': return gi > 0 ? groups[gi - 1][0] : null;
      case 'otherGroupAny': {
        const others = groups.filter ((_, i) => i !== gi);
        return others.length ? pick (others[Math.min (others.length - 1, Math.floor (this.random() * others.length))]) : null;
      }
    }
    return null;
  }

  /** When the clip's follow action fires, it starts its target there (or stops). */
  private fireFollow (t: Track, s: TrackState, f: Follow, at: number) {
    const action = f.other && f.chance < 0.999 && this.random() >= f.chance ? f.other : f.action;
    if (action === 'globalReturnToArrangement') {
      this.states.delete (t.id);
      this.onChange?.();
      return;
    }
    const target = action === 'globalStop' ? null : this.followTarget (t, s.scene, action);
    s.queued = { scene: target ?? -1, at };
  }

  // ------------------------------------------------------------ playing

  /** Moves through launches, stops and follow actions up to `to` and returns what plays in [from, to). */
  advance (from: number, to: number): Piece[] {
    const pieces: Piece[] = [];
    for (const t of this.project.tracks) {
      const s = this.states.get (t.id);
      if (!s) continue;
      let cursor = from;
      for (let guard = 0; guard < 64; ++guard) {
        const next = Math.min (s.queued ? Math.max (s.queued.at, cursor) : Infinity, s.followAt);
        const end = Math.min (to, next);
        const clip = s.scene >= 0 ? slotClip (t, s.scene) : undefined;
        if (clip && end > cursor) pieces.push ({ track: t, clip, scene: s.scene, origin: s.origin, from: cursor, to: end });
        if (next >= to) break;
        cursor = next;
        if (s.queued && s.queued.at <= cursor + 1e-9) {
          const q = s.queued;
          s.queued = null;
          s.scene = q.scene;
          s.origin = cursor;
          const c = q.scene >= 0 ? slotClip (t, q.scene) : undefined;
          if (!c) { s.scene = -1; s.followAt = Infinity; continue; }
          const f = c.follow;
          s.followAt = f?.action ? cursor + Math.max (0.25, f.amount) * (f.inLoops ? loopLength (c) : 4) : Infinity;
        } else if (s.followAt <= cursor + 1e-9) {
          const c = slotClip (t, s.scene);
          s.followAt = Infinity;
          if (c?.follow) this.fireFollow (t, s, c.follow, cursor);
          if (!this.states.has (t.id)) break;
        }
      }
    }
    return pieces;
  }
}
