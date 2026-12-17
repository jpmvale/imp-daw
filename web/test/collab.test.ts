import { describe, expect, it } from 'vitest';
import * as Y from 'yjs';
import { Binder } from '../src/ysync';
import { Session, Transport, roomStorageKey } from '../src/collab';
import { MidiClip, Project, StepClip, createDemo, newMidiClip, newTrack, toImpdaw } from '../src/project';
import { createFromTemplate } from '../src/templates';

/** Browsers on a fake network: messages are delivered when flushed, like real latency. */
class Network {
  private queue: (() => void)[] = [];
  private nodes = new Map<string, { msg: ((d: Uint8Array, from: string) => void)[]; join: ((p: string) => void)[]; leave: ((p: string) => void)[]; open: boolean }>();

  transport (id: string): Transport {
    const node = { msg: [] as ((d: Uint8Array, from: string) => void)[], join: [] as ((p: string) => void)[], leave: [] as ((p: string) => void)[], open: true };
    this.nodes.set (id, node);
    const net = this;
    return {
      send (data, to) {
        const copy = data.slice();
        for (const [other, n] of net.nodes)
          if (other !== id && (!to || to === other)) net.queue.push (() => { if (n.open && node.open) n.msg.forEach (cb => cb (copy, id)); });
      },
      onMessage (cb) { node.msg.push (cb); },
      onJoin (cb) { node.join.push (cb); },
      onLeave (cb) { node.leave.push (cb); },
      close () {
        node.open = false;
        for (const [other, n] of net.nodes) if (other !== id && n.open) net.queue.push (() => n.leave.forEach (cb => cb (id)));
      },
    };
  }

  /** Both sides see each other join (WebRTC connected). */
  connect (a: string, b: string) {
    const na = this.nodes.get (a)!, nb = this.nodes.get (b)!;
    this.queue.push (() => { na.join.forEach (cb => cb (b)); nb.join.forEach (cb => cb (a)); });
  }

  async settle() {
    for (let round = 0; round < 50; ++round) {
      await new Promise (r => setTimeout (r, 50));   // lets the 40 ms batches go out
      if (!this.queue.length) return;
      const q = this.queue; this.queue = [];
      q.forEach (f => f());
    }
  }
}

const memoryStorage = () => { const m = new Map<string, string>(); return { get: (k: string) => m.get (k) ?? null, set: (k: string, v: string) => void m.set (k, v), map: m }; };

function pair (seed: Project) {
  const net = new Network();
  const a = new Session ({ room: 'sala', transport: net.transport ('a'), me: { name: 'Ana', colour: '#ff7a59' }, seed, storage: memoryStorage() });
  const b = new Session ({ room: 'sala', transport: net.transport ('b'), me: { name: 'Bia', colour: '#4fc3f7' }, storage: memoryStorage() });
  let remoteA = 0, remoteB = 0;
  a.onRemoteChange = () => ++remoteA;
  b.onRemoteChange = () => ++remoteB;
  a.start(); b.start();
  net.connect ('a', 'b');
  return { net, a, b, remote: () => ({ a: remoteA, b: remoteB }) };
}

const json = (p: Project | null) => JSON.parse (JSON.stringify (p));

describe ('sincronizar o projeto (Yjs)', () => {
  it ('o documento guarda o projeto inteiro e volta igual', () => {
    const doc = new Y.Doc();
    const binder = new Binder (doc.getMap ('project'));
    const p = createFromTemplate ('song', 2);
    doc.transact (() => binder.push (p));
    const back = new Binder (doc.getMap ('project')).read<Project>();
    expect (back).toEqual (json (p));
    expect (toImpdaw (back)).toBe (toImpdaw (p));
  });

  it ('mudar uma nota gera uma mudança pequena', () => {
    const doc = new Y.Doc();
    const binder = new Binder (doc.getMap ('project'));
    const p = createFromTemplate ('beat', 1);
    doc.transact (() => binder.push (p));
    const clip = p.tracks.find (t => t.kind === 'instrument')!.clips[0] as MidiClip;
    let size = 0;
    doc.on ('update', (u: Uint8Array) => { size += u.length; });
    clip.notes[3].pitch += 1;
    doc.transact (() => binder.push (p));
    expect (size).toBeGreaterThan (0);
    expect (size).toBeLessThan (80);
    size = 0;
    doc.transact (() => binder.push (p));   // nothing changed, nothing sent
    expect (size).toBe (0);
  });
});

describe ('colaboração ao vivo', () => {
  it ('quem entra recebe o projeto de quem criou a sala', async () => {
    const seed = createFromTemplate ('song', 0);
    const { net, a, b } = pair (seed);
    let readyB: Project | null = null;
    b.onReady = p => { readyB = p; };
    expect (a.ready).toBe (true);
    expect (b.ready).toBe (false);
    await net.settle();
    expect (b.ready).toBe (true);
    expect (readyB).toBe (b.project);
    expect (json (b.project)).toEqual (json (a.project));
    expect (toImpdaw (b.project!)).toBe (toImpdaw (seed));
  });

  it ('edições ao mesmo tempo nos dois lados ficam todas', async () => {
    const { net, a, b } = pair (createDemo());
    await net.settle();
    const pa = a.project!, pb = b.project!;
    // Ana adds a note and toggles step 1 of the kick; Bia toggles step 2 of the same row and adds a track
    (pa.tracks[1].clips[0] as MidiClip).notes.push ({ pitch: 72, start: 1, length: 1, velocity: 100 });
    (pa.tracks[0].clips[0] as StepClip).rows[0].steps[1] = true;
    a.commit();
    (pb.tracks[0].clips[0] as StepClip).rows[0].steps[2] = true;
    (pb.tracks[1].clips[0] as MidiClip).notes.push ({ pitch: 48, start: 2, length: 1, velocity: 90 });
    const t = newTrack (pb, 'instrument', 'Baixo');
    t.clips.push (newMidiClip (0, 4));
    b.commit();
    await net.settle();
    expect (json (pa)).toEqual (json (pb));
    const row = (pa.tracks[0].clips[0] as StepClip).rows[0].steps;
    expect (row.slice (0, 5)).toEqual ([true, true, true, false, true]);
    expect (row.length).toBe (16);
    const pitches = (pa.tracks[1].clips[0] as MidiClip).notes.map (n => n.pitch);
    expect (pitches).toContain (72);
    expect (pitches).toContain (48);
    expect (pa.tracks.map (t => t.name)).toEqual (['Bateria', 'Synth', 'Baixo']);
  });

  it ('o mesmo passo marcado pelos dois não duplica', async () => {
    const { net, a, b } = pair (createDemo());
    await net.settle();
    (a.project!.tracks[0].clips[0] as StepClip).rows[2].steps[5] = true; a.commit();
    (b.project!.tracks[0].clips[0] as StepClip).rows[2].steps[5] = true; b.commit();
    await net.settle();
    for (const s of [a, b]) {
      const steps = (s.project!.tracks[0].clips[0] as StepClip).rows[2].steps;
      expect (steps.length).toBe (16);
      expect (steps.filter (Boolean).length).toBe (1);
    }
  });

  it ('mudanças de fora entram nos mesmos objetos (o clipe selecionado continua valendo)', async () => {
    const { net, a, b, remote } = pair (createDemo());
    await net.settle();
    const clipB = b.project!.tracks[1].clips[0] as MidiClip;
    const noteB = clipB.notes[0];
    const before = remote().b;
    const clipA = a.project!.tracks[1].clips[0] as MidiClip;
    clipA.start = 8;
    clipA.notes[0].velocity = 30;
    clipA.notes.splice (1, 1);
    a.project!.bpm = 96;
    a.commit();
    await net.settle();
    expect (remote().b).toBeGreaterThan (before);
    expect (b.project!.tracks[1].clips[0]).toBe (clipB);
    expect (clipB.start).toBe (8);
    expect (clipB.notes[0]).toBe (noteB);
    expect (noteB.velocity).toBe (30);
    expect (clipB.notes.length).toBe (11);
    expect (b.project!.bpm).toBe (96);
  });

  it ('mover um clipe para outra faixa e apagar faixa', async () => {
    const seed = createDemo();
    newTrack (seed, 'instrument', 'Outro');
    const { net, a, b } = pair (seed);
    await net.settle();
    const pa = a.project!;
    const clip = pa.tracks[1].clips[0];
    pa.tracks[1].clips = pa.tracks[1].clips.filter (c => c !== clip);
    pa.tracks[2].clips.push (clip);
    a.commit();
    await net.settle();
    expect (b.project!.tracks[1].clips.length).toBe (0);
    expect (b.project!.tracks[2].clips.length).toBe (1);
    expect ((b.project!.tracks[2].clips[0] as MidiClip).notes.length).toBe (12);
    b.project!.tracks = b.project!.tracks.filter (t => t.name !== 'Bateria');
    b.commit();
    await net.settle();
    expect (pa.tracks.map (t => t.name)).toEqual (['Synth', 'Outro']);
    expect (json (pa)).toEqual (json (b.project));
  });

  it ('desfazer desfaz só o que você fez', async () => {
    const { net, a, b } = pair (createDemo());
    await net.settle();
    a.checkpoint();
    a.project!.bpm = 100; a.commit();
    b.checkpoint();
    b.project!.tracks[1].name = 'Teclado'; b.commit();
    await net.settle();
    a.undo();
    await net.settle();
    expect (a.project!.bpm).toBe (120);
    expect (b.project!.bpm).toBe (120);
    expect (a.project!.tracks[1].name).toBe ('Teclado');
    a.redo();
    await net.settle();
    expect (b.project!.bpm).toBe (100);
  });

  it ('presença: nome, cor e seleção de quem está na sala; some quando sai', async () => {
    const { net, a, b } = pair (createDemo());
    await net.settle();
    b.setPresence ({ clip: b.project!.tracks[1].clips[0].id, track: b.project!.tracks[1].id });
    await net.settle();
    const seen = a.peers();
    expect (seen.length).toBe (1);
    expect (seen[0].user.name).toBe ('Bia');
    expect (seen[0].clip).toBe (a.project!.tracks[1].clips[0].id);
    expect (b.peers()[0].user.name).toBe ('Ana');
    b.leave();
    await net.settle();
    expect (a.peers().length).toBe (0);
  });

  it ('a cópia da sala fica guardada e reabre sem esperar ninguém', async () => {
    const storage = memoryStorage();
    const net = new Network();
    const a = new Session ({ room: 'sala2', transport: net.transport ('a'), me: { name: 'Ana', colour: '#fff' }, seed: createDemo(), storage });
    a.start();
    a.project!.bpm = 77; a.commit();
    a.leave();
    expect (storage.map.has (roomStorageKey ('sala2'))).toBe (true);
    const again = new Session ({ room: 'sala2', transport: new Network().transport ('a2'), me: { name: 'Ana', colour: '#fff' }, storage });
    again.start();
    expect (again.ready).toBe (true);
    expect (again.project!.bpm).toBe (77);
    // The creator's seed is not added twice when the room already exists
    const third = new Session ({ room: 'sala2', transport: new Network().transport ('a3'), me: { name: 'Ana', colour: '#fff' }, seed: createDemo(), storage });
    third.start();
    expect (third.project!.tracks.length).toBe (2);
    expect (third.project!.bpm).toBe (77);
  });
});

describe ('sons gravados na sala', () => {
  /** Each browser's own sound files (in memory). */
  const files = (own: Record<string, number[]>) => {
    const m = new Map<string, Uint8Array> (Object.entries (own).map (([k, v]) => [k, new Uint8Array (v)]));
    return {
      map: m,
      needed: (p: Project) => p.tracks.flatMap (t => t.clips).filter (c => c.type === 'audio').map (c => (c as { source: string }).source.split ('/').pop()!),
      has: async (n: string) => m.has (n),
      get: async (n: string) => m.get (n) ?? null,
      put: async (n: string, d: Uint8Array) => void m.set (n, d),
    };
  };

  it ('quem não tem o arquivo de um clipe pede, quem tem manda; um arquivo fora do projeto não é aceito', async () => {
    const net = new Network();
    const seed = createDemo();
    const fa = files ({ 'Gravação 1 (abcd).wav': [1, 2, 3, 4, 5] }), fb = files ({});
    const a = new Session ({ room: 'sala', transport: net.transport ('a'), me: { name: 'Ana', colour: '#ff7a59' }, seed, storage: memoryStorage(), files: fa });
    const b = new Session ({ room: 'sala', transport: net.transport ('b'), me: { name: 'Bia', colour: '#4fc3f7' }, storage: memoryStorage(), files: fb });
    const arrived: string[] = [];
    b.onFile = (n) => arrived.push (n);
    a.start(); b.start();
    net.connect ('a', 'b');
    await net.settle();
    expect (fb.map.size).toBe (0);   // no audio clips yet: nothing asked

    // Ana records: the clip reaches Bia, Bia asks for the file, Ana sends it
    const voz = newTrack (a.project!, 'audio', 'Voz');
    voz.clips.push ({ type: 'audio', id: 'g1', name: 'Gravação 1', start: 0, length: 4, source: 'Gravação 1 (abcd).wav' });
    a.commit();
    await net.settle();
    expect ([...(fb.map.get ('Gravação 1 (abcd).wav') ?? [])]).toEqual ([1, 2, 3, 4, 5]);
    expect (arrived).toEqual (['Gravação 1 (abcd).wav']);

    // A file nobody's clip uses is dropped
    (b as unknown as { receive (d: Uint8Array, f: string): void }).receive (
      (() => { const n = new TextEncoder().encode ('intruso.wav'); const m = new Uint8Array (3 + n.length + 2); m[0] = 4; m[2] = n.length; m.set (n, 3); return m; })(), 'a');
    await net.settle();
    expect (fb.map.has ('intruso.wav')).toBe (false);
    a.leave(); b.leave();
  });
});
