// What the panels (Session View, instrument, score, MIDI) need from the app: the project,
// the player, the selection and the edit cycle (remember before, changed after).
import type { Clip, Project, Track } from './project';
import type { Player } from './engine';

export interface App {
  project(): Project;
  player: Player;
  selectedTrack(): Track | null;
  selectedClip(): Clip | null;
  select (track: Track | null, clip?: Clip | null): void;
  /** Call before a change, so it can be undone. */
  remember(): void;
  /** After a change: saves, updates the mix and redraws. */
  changed (redrawEditor?: boolean): void;
  /** Saves and updates the mix without redrawing (while a slider moves). */
  persist(): void;
  trackOf (c: Clip): Track | null;
  status (text: string): void;
}

/** A small DOM helper: el ('div', { class: 'x' }, child, 'text'). */
export function el<K extends keyof HTMLElementTagNameMap> (tag: K, attrs: Record<string, string | number | boolean> = {},
                                                          ...children: (Node | string | null | undefined | false)[]): HTMLElementTagNameMap[K] {
  const e = document.createElement (tag);
  for (const [k, v] of Object.entries (attrs)) {
    if (v === false) continue;
    if (k === 'class') e.className = String (v);
    else if (k === 'text') e.textContent = String (v);
    else e.setAttribute (k, v === true ? '' : String (v));
  }
  for (const c of children) if (c !== null && c !== undefined && c !== false) e.append (c);
  return e;
}

export function select (options: [string, string][], value: string, onChange: (v: string) => void, title = ''): HTMLSelectElement {
  const s = el ('select', title ? { title } : {});
  for (const [v, label] of options) s.add (new Option (label, v, false, v === value));
  s.onchange = () => onChange (s.value);
  return s;
}

export const noteName = (p: number) => `${['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'][((p % 12) + 12) % 12]}${Math.floor (p / 12) - 1}`;
