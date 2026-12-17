// Live collaboration: everyone in a room edits the same project, each one hearing it on their
// own computer. The project lives in a Yjs document that the browsers exchange directly
// (WebRTC, see transport.ts); presence (names, colours, selection, playhead) goes through
// Yjs awareness. Each browser also keeps a copy of the room, so it reopens instantly.
import * as Y from 'yjs';
import * as awarenessProtocol from 'y-protocols/awareness';
import * as decoding from 'lib0/decoding';
import { Binder } from './ysync';
import type { Project } from './project';

export interface Transport {
  /** Sends to one peer, or to everybody. */
  send (data: Uint8Array, to?: string): void;
  onMessage (cb: (data: Uint8Array, from: string) => void): void;
  onJoin (cb: (peer: string) => void): void;
  onLeave (cb: (peer: string) => void): void;
  close (): void;
}

export interface Person { name: string; colour: string }
export interface Presence {
  user: Person;
  track?: string; clip?: string;              // what they have selected
  play?: { on: boolean; beat: number; n: number };   // playhead; n changes on every re-anchor
}
export interface Peer extends Presence { id: number; seenAt: number }

const LOCAL = 'local', SEED = 'seed', REMOTE = 'remote', LOAD = 'load';
const enum Msg { stateVector = 0, update = 1, awareness = 2, fileWant = 3, file = 4 }

const frame = (type: Msg, payload: Uint8Array) => {
  const out = new Uint8Array (payload.length + 1);
  out[0] = type;
  out.set (payload, 1);
  return out;
};

export const colours = ['#ff7a59', '#4fc3f7', '#9ccc65', '#ffca28', '#ba68c8', '#4db6ac', '#f06292', '#7986cb'];

/** A random room name, hard to guess (it is also the password that encrypts the handshake). */
export function newRoomId(): string {
  const abc = 'abcdefghijkmnpqrstuvwxyz23456789';
  const bytes = crypto.getRandomValues (new Uint8Array (12));
  return Array.from (bytes, b => abc[b % abc.length]).join ('');
}

export const roomStorageKey = (room: string) => `imp-lite-room:${room}`;

const toBase64 = (u: Uint8Array) => { let s = ''; for (let i = 0; i < u.length; i += 0x8000) s += String.fromCharCode (...u.subarray (i, i + 0x8000)); return btoa (s); };
const fromBase64 = (s: string) => Uint8Array.from (atob (s), c => c.charCodeAt (0));

export interface SessionOptions {
  room: string;
  transport: Transport;
  me: Person;
  /** Starts the room with this project (whoever creates the room). Otherwise waits for the others. */
  seed?: Project;
  /** Where the room's copy is kept between visits (localStorage when absent). */
  storage?: { get (key: string): string | null; set (key: string, value: string): void };
  /** The sound files the project's audio clips play: whoever doesn't have one asks the room, whoever has it sends it. */
  files?: RoomFiles;
}

export interface RoomFiles {
  /** The file names the project needs. */
  needed (p: Project): string[];
  has (name: string): Promise<boolean>;
  get (name: string): Promise<Uint8Array | null>;
  put (name: string, data: Uint8Array): Promise<void>;
}

const enc = new TextEncoder(), dec = new TextDecoder();
/** A file on the wire: name length (2 bytes), the name (UTF-8), the bytes. */
function packFile (name: string, data: Uint8Array): Uint8Array {
  const n = enc.encode (name);
  const out = new Uint8Array (3 + n.length + data.length);
  out[0] = Msg.file; out[1] = n.length >> 8; out[2] = n.length & 0xff;
  out.set (n, 3); out.set (data, 3 + n.length);
  return out;
}

export class Session {
  readonly doc = new Y.Doc();
  readonly awareness = new awarenessProtocol.Awareness (this.doc);
  readonly room: string;
  /** The project everyone edits: the same object while the session lasts. */
  project: Project | null = null;
  /** Called once the project is there (right away for the creator, after the first sync for the others). */
  onReady: (p: Project) => void = () => {};
  /** Called after someone else (or undo) changed the project. */
  onRemoteChange: () => void = () => {};
  /** Called when people join, leave or change what they are doing. */
  onPeers: () => void = () => {};
  /** Called when a sound file arrived from the room. */
  onFile: (name: string) => void = () => {};

  private binder: Binder;
  private undoManager: Y.UndoManager;
  private transport: Transport;
  private storage: NonNullable<SessionOptions['storage']>;
  private peerClients = new Map<string, Set<number>>();
  private connected = new Set<string>();
  private outbox: Uint8Array[] = [];
  private flushTimer: ReturnType<typeof setTimeout> | null = null;
  private saveTimer: ReturnType<typeof setTimeout> | null = null;
  private closed = false;
  private started = false;
  private files: RoomFiles | null;
  private asked = new Map<string, number>();   // file name -> when it was last asked for

  constructor (opts: SessionOptions) {
    this.room = opts.room;
    this.transport = opts.transport;
    this.files = opts.files ?? null;
    this.storage = opts.storage ?? { get: k => localStorage.getItem (k), set: (k, v) => localStorage.setItem (k, v) };
    const root = this.doc.getMap ('project');
    this.binder = new Binder (root);
    this.undoManager = new Y.UndoManager (root, { trackedOrigins: new Set ([LOCAL]), captureTimeout: 1e9 });
    this.awareness.setLocalState ({ user: opts.me } satisfies Presence);

    this.doc.on ('update', (update: Uint8Array, origin: unknown) => {
      if (origin !== REMOTE) this.queue (frame (Msg.update, update));
      this.scheduleSave();
    });
    this.doc.on ('afterTransaction', (tr: Y.Transaction) => {
      if (tr.origin === LOCAL || tr.origin === SEED || this.closed) return;
      if (tr.changed.size === 0 && tr.deleteSet.clients.size === 0) return;
      if (!this.project) { if (this.started) this.checkReady(); return; }
      this.binder.pull (this.project);
      this.onRemoteChange();
      void this.askForFiles();
    });
    this.awareness.on ('update', ({ added, updated, removed }: { added: number[]; updated: number[]; removed: number[] }, origin: unknown) => {
      if (origin === 'local') this.transport.send (frame (Msg.awareness, awarenessProtocol.encodeAwarenessUpdate (this.awareness, [...added, ...updated, ...removed])));
    });
    this.awareness.on ('change', () => this.onPeers());

    this.transport.onJoin (peer => {
      this.connected.add (peer);
      this.transport.send (frame (Msg.stateVector, Y.encodeStateVector (this.doc)), peer);
      this.transport.send (frame (Msg.awareness, awarenessProtocol.encodeAwarenessUpdate (this.awareness, [this.doc.clientID])), peer);
      this.onPeers();
      this.asked.clear();   // someone new may have what was missing
      void this.askForFiles();
    });
    this.transport.onLeave (peer => {
      this.connected.delete (peer);
      const ids = this.peerClients.get (peer);
      if (ids) awarenessProtocol.removeAwarenessStates (this.awareness, [...ids], 'leave');
      this.peerClients.delete (peer);
      this.onPeers();
    });
    this.transport.onMessage ((data, from) => this.receive (data, from));

    // The room as this browser last saw it, then the creator's project
    const stored = this.storage.get (roomStorageKey (this.room));
    if (stored) {
      try { Y.applyUpdate (this.doc, fromBase64 (stored), LOAD); } catch (err) { console.warn ('Cópia da sala ilegível', err); }
    }
    if (opts.seed && !this.hasProject()) {
      this.doc.transact (() => {
        this.binder.push (opts.seed!);
        this.doc.getMap ('meta').set ('v', 1);
      }, SEED);
    }
  }

  /** Call once the callbacks are set. */
  start() { this.started = true; this.checkReady(); }

  get ready() { return this.project !== null; }
  get peerCount() { return this.connected.size; }

  private hasProject() { return this.doc.getMap ('meta').has ('v'); }

  private checkReady() {
    if (this.project || !this.hasProject()) return;
    this.project = this.binder.read<Project>();
    this.onReady (this.project);
    void this.askForFiles();
  }

  /** Asks the room for the sound files this browser lacks (each at most every 10 s). */
  async askForFiles() {
    if (!this.files || !this.project || this.closed || !this.connected.size) return;
    const now = Date.now();
    for (const name of new Set (this.files.needed (this.project))) {
      if (now - (this.asked.get (name) ?? 0) < 10000 || await this.files.has (name)) continue;
      this.asked.set (name, now);
      this.transport.send (frame (Msg.fileWant, enc.encode (name)));
    }
  }

  /** Sends the local edits. Call after every change to the project. */
  commit() {
    if (!this.project || this.closed) return;
    this.doc.transact (() => this.binder.push (this.project!), LOCAL);
  }

  /** Starts a new undo step (call before a change, like the solo undo). */
  checkpoint() { this.undoManager.stopCapturing(); }
  undo() { this.undoManager.undo(); }
  redo() { this.undoManager.redo(); }

  setPresence (fields: Partial<Presence>) {
    const cur = (this.awareness.getLocalState() ?? {}) as Presence;
    this.awareness.setLocalState ({ ...cur, ...fields });
  }

  /** The other people in the room. */
  peers(): Peer[] {
    const out: Peer[] = [];
    const meta = this.awareness.meta;
    this.awareness.getStates().forEach ((s, id) => {
      if (id === this.doc.clientID || !(s as Presence).user) return;
      out.push ({ ...(s as Presence), id, seenAt: meta.get (id)?.lastUpdated ?? 0 });
    });
    return out.sort ((a, b) => a.id - b.id);
  }

  leave() {
    if (this.closed) return;
    this.save();
    awarenessProtocol.removeAwarenessStates (this.awareness, [this.doc.clientID], 'local');
    this.flush();
    this.closed = true;
    this.transport.close();
    this.awareness.destroy();
    this.undoManager.destroy();
  }

  // ---------------------------------------------------------------- wire

  private receive (data: Uint8Array, from: string) {
    if (this.closed || data.length < 1) return;
    const body = data.subarray (1);
    try {
      switch (data[0]) {
        case Msg.stateVector:
          this.transport.send (frame (Msg.update, Y.encodeStateAsUpdate (this.doc, body)), from);
          break;
        case Msg.update:
          Y.applyUpdate (this.doc, body, REMOTE);
          break;
        case Msg.fileWant: {
          const name = dec.decode (body);
          void this.files?.get (name).then (data => { if (data && !this.closed) this.transport.send (packFile (name, data), from); });
          break;
        }
        case Msg.file: {
          const len = (body[0] << 8) | body[1];
          const name = dec.decode (body.subarray (2, 2 + len));
          const files = this.files;
          if (files && this.project && files.needed (this.project).includes (name))
            void files.has (name).then (have => (have ? undefined : files.put (name, body.slice (2 + len)).then (() => this.onFile (name))));
          break;
        }
        case Msg.awareness: {
          // Remember which clients this peer speaks for, to drop them when it leaves
          const ids = this.peerClients.get (from) ?? new Set<number>();
          const d = decoding.createDecoder (body);
          for (let n = decoding.readVarUint (d); n > 0; --n) {
            const id = decoding.readVarUint (d);
            decoding.readVarUint (d);
            decoding.readVarString (d);
            if (id !== this.doc.clientID) ids.add (id);
          }
          this.peerClients.set (from, ids);
          awarenessProtocol.applyAwarenessUpdate (this.awareness, body, from);
          break;
        }
      }
    } catch (err) {
      console.warn ('Mensagem da sala ignorada', err);
    }
  }

  /** Edits made while dragging go out together, every 40 ms. */
  private queue (msg: Uint8Array) {
    this.outbox.push (msg);
    if (this.flushTimer === null) this.flushTimer = setTimeout (() => this.flush(), 40);
  }

  private flush() {
    if (this.flushTimer !== null) clearTimeout (this.flushTimer);
    this.flushTimer = null;
    if (!this.outbox.length || this.closed) { this.outbox = []; return; }
    const updates = this.outbox.map (m => m.subarray (1));
    this.outbox = [];
    this.transport.send (frame (Msg.update, updates.length === 1 ? updates[0] : Y.mergeUpdates (updates)));
  }

  private scheduleSave() {
    if (this.saveTimer !== null) return;
    this.saveTimer = setTimeout (() => { this.saveTimer = null; this.save(); }, 500);
  }

  private save() {
    if (this.saveTimer !== null) { clearTimeout (this.saveTimer); this.saveTimer = null; }
    if (!this.hasProject()) return;
    try { this.storage.set (roomStorageKey (this.room), toBase64 (Y.encodeStateAsUpdate (this.doc))); }
    catch (err) { console.warn ('Não deu para guardar a cópia da sala', err); }
  }
}
