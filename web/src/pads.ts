// A grid controller (Novation Launchpad X, Mini MK3, Pro MK3, Ableton Push 2 or 3) as the Session
// View's clip launcher, a port of the app's PadController: the 8x8 pads are the slots (a column
// per track, a row per scene), the side buttons launch scenes, the arrows move the 8x8 window,
// and the pads light up in each track's colour, green while playing, blinking while waiting.
import type { App } from './ui-context';
import { sceneCount, slotClip } from './session';

export type Model = 'launchpadX' | 'launchpadMiniMk3' | 'launchpadProMk3' | 'push2' | 'push3';
export type Light = 'off' | 'colour' | 'dimColour' | 'playing' | 'queued' | 'stopping';

/** The model behind a MIDI port name, if it is one (and the port is the one to use). */
export function detect (portName: string): Model | null {
  const n = portName.toLowerCase();
  // Launchpads have a DAW port and a MIDI port: programmer mode lives on the MIDI one
  if (n.includes ('daw')) return null;
  if (n.includes ('lpx') || n.includes ('launchpad x')) return 'launchpadX';
  if (n.includes ('lpminimk3') || n.includes ('launchpad mini mk3')) return 'launchpadMiniMk3';
  if (n.includes ('lppromk3') || n.includes ('launchpad pro mk3')) return 'launchpadProMk3';
  // Push: the user port (or the only port, on Windows)
  if (n.includes ('live port')) return null;
  if (n.includes ('push 2')) return 'push2';
  if (n.includes ('push 3')) return 'push3';
  return null;
}

export const modelNames: Record<Model, string> = {
  launchpadX: 'Launchpad X', launchpadMiniMk3: 'Launchpad Mini MK3', launchpadProMk3: 'Launchpad Pro MK3', push2: 'Push 2', push3: 'Push 3',
};
export const isLaunchpad = (m: Model) => m !== 'push2' && m !== 'push3';

const launchpadDevice = (m: Model) => (m === 'launchpadMiniMk3' ? 0x0d : m === 'launchpadProMk3' ? 0x0e : 0x0c);
const sysex = (bytes: number[]) => [0xf0, ...bytes.map (b => b & 0x7f), 0xf7];

// Push: our own palette, programmed at start: 13 hues bright (1..13) and dim (14..26)
const pushWhite = 27, pushDimWhite = 28, pushGreen = 29, pushRed = 30;
const hues = [0, 25, 45, 75, 115, 150, 175, 195, 215, 235, 260, 285, 320];
// Launchpad's built-in palette: the brightest of each colour group
const lpOff = 0, lpRed = 5, lpGreen = 21;

const cc = { lpUp: 91, lpDown: 92, lpLeft: 93, lpRight: 94, pushLeft: 44, pushRight: 45, pushUp: 46, pushDown: 47, pushPlay: 85, pushStopClip: 29 };

function rgbOf (hex: string): [number, number, number] {
  const m = /^#?([0-9a-f]{6})/i.exec (hex);
  const v = m ? parseInt (m[1], 16) : 0xffffff;
  return [(v >> 16) & 255, (v >> 8) & 255, v & 255];
}
function hsv ([r, g, b]: [number, number, number]): { h: number; s: number } {
  const max = Math.max (r, g, b), min = Math.min (r, g, b), d = max - min;
  let h = 0;
  if (d > 0) h = max === r ? ((g - b) / d) % 6 : max === g ? (b - r) / d + 2 : (r - g) / d + 4;
  return { h: ((h * 60) + 360) % 360, s: max > 0 ? d / max : 0 };
}
function fromHsv (h: number, s: number, v: number): [number, number, number] {
  const c = v * s, x = c * (1 - Math.abs (((h / 60) % 2) - 1)), m = v - c;
  const [r, g, b] = h < 60 ? [c, x, 0] : h < 120 ? [x, c, 0] : h < 180 ? [0, c, x] : h < 240 ? [0, x, c] : h < 300 ? [x, 0, c] : [c, 0, x];
  return [Math.round ((r + m) * 255), Math.round ((g + m) * 255), Math.round ((b + m) * 255)];
}

export class PadController {
  trackOffset = 0;
  sceneOffset = 0;
  private running = false;
  private sentPads = new Map<number, string>();
  private sentButtons = new Map<number, string>();

  constructor (readonly model: Model, private app: App, private send: (bytes: number[]) => void) {}

  /** Pad note for a column (0 = left) and row (0 = top). */
  padNote (column: number, row: number) { return isLaunchpad (this.model) ? (8 - row) * 10 + column + 1 : 36 + (7 - row) * 8 + column; }

  padFromNote (note: number): [number, number] | null {
    if (isLaunchpad (this.model)) {
      const r = Math.floor (note / 10), c = note % 10;
      return r >= 1 && r <= 8 && c >= 1 && c <= 8 ? [c - 1, 8 - r] : null;
    }
    return note >= 36 && note <= 99 ? [(note - 36) % 8, 7 - Math.floor ((note - 36) / 8)] : null;
  }

  /** The button that launches the scene on a row (0 = top). */
  sceneButton (row: number) { return isLaunchpad (this.model) ? (8 - row) * 10 + 9 : 43 - row; }

  private columns() { return this.app.project().tracks; }
  private numScenes() { const p = this.app.project(); return Math.max (sceneCount (p), p.scenes?.length ?? 0); }

  padLight (column: number, row: number): Light {
    const t = this.columns()[this.trackOffset + column];
    if (!t || !slotClip (t, this.sceneOffset + row)) return 'off';
    const s = this.app.player.session.slotState (t, this.sceneOffset + row);
    return s === 'empty' ? 'off' : s === 'stopped' ? 'colour' : s;
  }

  private sendMode (takeOver: boolean) {
    if (isLaunchpad (this.model)) this.send (sysex ([0x00, 0x20, 0x29, 0x02, launchpadDevice (this.model), 0x0e, takeOver ? 1 : 0]));
    else this.send (sysex ([0x00, 0x21, 0x1d, 0x01, 0x01, 0x0a, takeOver ? 1 : 0]));   // MIDI mode: user / Live
  }

  private sendPushPalette() {
    const entry = (index: number, [r, g, b]: [number, number, number]) => {
      const w = Math.floor ((r + g + b) / 3);
      this.send (sysex ([0x00, 0x21, 0x1d, 0x01, 0x01, 0x03, index, r & 0x7f, r >> 7, g & 0x7f, g >> 7, b & 0x7f, b >> 7, w & 0x7f, w >> 7]));
    };
    hues.forEach ((h, i) => { entry (1 + i, fromHsv (h, 0.9, 1)); entry (1 + hues.length + i, fromHsv (h, 0.9, 0.22)); });
    entry (pushWhite, [255, 255, 255]);
    entry (pushDimWhite, [0x38, 0x38, 0x38]);
    entry (pushGreen, [0x00, 0xff, 0x20]);
    entry (pushRed, [0xff, 0x10, 0x00]);
    this.send (sysex ([0x00, 0x21, 0x1d, 0x01, 0x01, 0x05]));   // reapply the palette
  }

  /** Takes over the pads (programmer/user mode) and lights them. */
  start() {
    this.running = true;
    this.sendMode (true);
    if (!isLaunchpad (this.model)) this.sendPushPalette();
    this.invalidate();
    this.refresh();
  }

  /** Turns the lights off and gives the controller back to its own mode. */
  stop() {
    for (let row = 0; row < 8; ++row) {
      for (let col = 0; col < 8; ++col) this.setPad (this.padNote (col, row), 'off', '#000000');
      this.setButton (this.sceneButton (row), 'off', '#000000');
    }
    const buttons = isLaunchpad (this.model) ? [cc.lpUp, cc.lpDown, cc.lpLeft, cc.lpRight] : [cc.pushUp, cc.pushDown, cc.pushLeft, cc.pushRight, cc.pushPlay, cc.pushStopClip];
    for (const b of buttons) this.setButton (b, 'off', '#000000');
    this.sendMode (false);
    this.running = false;
  }

  invalidate() { this.sentPads.clear(); this.sentButtons.clear(); }

  private paletteIndexFor (colour: string, dim: boolean) {
    const { h, s } = hsv (rgbOf (colour));
    if (s < 0.15) return dim ? pushDimWhite : pushWhite;
    let best = 0, bestD = 1000;
    hues.forEach ((x, i) => { const d = Math.min (Math.abs (h - x), 360 - Math.abs (h - x)); if (d < bestD) { bestD = d; best = i; } });
    return 1 + best + (dim ? hues.length : 0);
  }

  private sendLed (isPad: boolean, number: number, light: Light, colour: string) {
    if (isLaunchpad (this.model)) {
      // LED SysEx: type 0 palette, 1 flashing (two colours), 2 pulsing, 3 RGB (0-127)
      let spec: number[];
      switch (light) {
        case 'off': spec = [0, number, lpOff]; break;
        case 'playing': spec = [2, number, lpGreen]; break;
        case 'queued': spec = [1, number, lpOff, lpGreen]; break;
        case 'stopping': spec = [1, number, lpOff, lpRed]; break;
        default: {
          const k = light === 'dimColour' ? 0.18 : 1;
          const rgb = hsv (rgbOf (colour)).s < 0.15 ? [255, 255, 255] : rgbOf (colour);
          spec = [3, number, ...rgb.map (x => Math.floor (x * k) >> 1)];
        }
      }
      this.send (sysex ([0x00, 0x20, 0x29, 0x02, launchpadDevice (this.model), 0x03, ...spec]));
      return;
    }
    // Push: the channel picks the animation (1 static, 10 pulsing 1/4, 14 blinking 1/8)
    let channel = 1, value = 0;
    switch (light) {
      case 'off': value = 0; break;
      case 'colour': value = this.paletteIndexFor (colour, false); break;
      case 'dimColour': value = this.paletteIndexFor (colour, true); break;
      case 'playing': value = pushGreen; channel = 10; break;
      case 'queued': value = pushGreen; channel = 14; break;
      case 'stopping': value = pushRed; channel = 14; break;
    }
    this.send ([(isPad ? 0x90 : 0xb0) | (channel - 1), number, value]);
  }

  private setPad (note: number, light: Light, colour: string) {
    const key = light === 'colour' || light === 'dimColour' ? `${light}${colour}` : light;
    if (this.sentPads.get (note) === key) return;
    this.sentPads.set (note, key);
    this.sendLed (true, note, light, colour);
  }

  private setButton (number: number, light: Light, colour: string) {
    const key = light === 'colour' || light === 'dimColour' ? `${light}${colour}` : light;
    if (this.sentButtons.get (number) === key) return;
    this.sentButtons.set (number, key);
    this.sendLed (false, number, light, colour);
  }

  /** Sends the lights that changed. Call about 20 times a second. */
  refresh() {
    if (!this.running) return;
    const columns = this.columns(), scenes = this.numScenes();
    for (let row = 0; row < 8; ++row) {
      let sceneHasClips = false;
      for (let col = 0; col < 8; ++col) {
        const t = columns[this.trackOffset + col];
        const light = this.padLight (col, row);
        this.setPad (this.padNote (col, row), light, t?.colour ?? '#000000');
        sceneHasClips ||= light !== 'off';
      }
      for (const t of columns) if (!sceneHasClips && slotClip (t, this.sceneOffset + row)) sceneHasClips = true;
      this.setButton (this.sceneButton (row), this.sceneOffset + row < scenes && sceneHasClips ? 'dimColour' : 'off', '#ffffff');
    }
    const arrow = (n: number, can: boolean) => this.setButton (n, can ? 'colour' : 'off', '#ffffff');
    const up = this.sceneOffset > 0, down = this.sceneOffset + 1 < scenes, left = this.trackOffset > 0, right = this.trackOffset + 1 < columns.length;
    if (isLaunchpad (this.model)) { arrow (cc.lpUp, up); arrow (cc.lpDown, down); arrow (cc.lpLeft, left); arrow (cc.lpRight, right); }
    else {
      arrow (cc.pushUp, up); arrow (cc.pushDown, down); arrow (cc.pushLeft, left); arrow (cc.pushRight, right);
      this.setButton (cc.pushPlay, this.app.player.playing ? 'playing' : 'colour', '#ffffff');
      this.setButton (cc.pushStopClip, this.app.player.session.anyInSession ? 'colour' : 'dimColour', '#ffffff');
    }
  }

  private scroll (tracks: number, scenes: number) {
    this.trackOffset = Math.max (0, Math.min (Math.max (0, this.columns().length - 1), this.trackOffset + tracks));
    this.sceneOffset = Math.max (0, Math.min (Math.max (0, this.numScenes() - 1), this.sceneOffset + scenes));
    this.refresh();
  }

  /** A message from the controller. True if it was used. */
  handle (data: Uint8Array | number[]): boolean {
    if (!this.running || data.length < 3) return false;
    const status = data[0] & 0xf0, number = data[1], value = data[2];
    const player = this.app.player;
    if (status === 0x90 && value > 0) {
      const pad = this.padFromNote (number);
      if (!pad) return false;
      const t = this.columns()[this.trackOffset + pad[0]];
      if (!t) return true;
      const scene = this.sceneOffset + pad[1];
      if (t.kind !== 'audio' && slotClip (t, scene)) void player.launchSlot (t, scene);
      else if (player.session.isInSession (t)) player.stopSlot (t);   // an empty slot stops the column, like in Live
      this.refresh();
      return true;
    }
    if (status === 0x80 || (status === 0x90 && value === 0)) return this.padFromNote (number) !== null;
    if (status === 0xb0) {
      if (value === 0) return true;   // button released
      for (let row = 0; row < 8; ++row)
        if (number === this.sceneButton (row)) {
          if (this.sceneOffset + row < this.numScenes()) void player.launchScene (this.sceneOffset + row);
          this.refresh();
          return true;
        }
      if (isLaunchpad (this.model)) {
        if (number === cc.lpUp) { this.scroll (0, -1); return true; }
        if (number === cc.lpDown) { this.scroll (0, 1); return true; }
        if (number === cc.lpLeft) { this.scroll (-1, 0); return true; }
        if (number === cc.lpRight) { this.scroll (1, 0); return true; }
      } else {
        if (number === cc.pushUp) { this.scroll (0, -1); return true; }
        if (number === cc.pushDown) { this.scroll (0, 1); return true; }
        if (number === cc.pushLeft) { this.scroll (-1, 0); return true; }
        if (number === cc.pushRight) { this.scroll (1, 0); return true; }
        if (number === cc.pushStopClip) { player.stopAllSlots(); this.refresh(); return true; }
        if (number === cc.pushPlay) { if (player.playing) player.stop (false); else void player.play(); this.refresh(); return true; }
      }
    }
    return false;
  }
}
