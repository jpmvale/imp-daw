// The browsers find each other through public Nostr relays (only the encrypted handshake goes
// through them) and then talk directly over WebRTC. Loaded only when someone collaborates.
import type { Transport } from './collab';

const appId = 'github.com/jpmvale/imp-daw';

const bytesOf = (data: unknown): Uint8Array | null => {
  if (data instanceof Uint8Array) return data;
  if (data instanceof ArrayBuffer) return new Uint8Array (data);
  if (ArrayBuffer.isView (data)) return new Uint8Array (data.buffer, data.byteOffset, data.byteLength);
  return null;
};

export async function connect (room: string, relayUrls?: string[]): Promise<Transport> {
  const { joinRoom } = await import ('trystero');
  const r = joinRoom ({
    appId,
    password: room,          // encrypts the handshake: only people with the link can join
    identity: 'none',        // every tab is its own participant
    relayConfig: relayUrls ? { urls: relayUrls, warnOnRelayFailure: false } : { warnOnRelayFailure: false },
  }, room);
  const action = r.makeAction<Uint8Array> ('imp');
  return {
    send (data, to) { action.send (data, to ? { target: to } : undefined).catch (err => console.warn ('Envio para a sala falhou', err)); },
    onMessage (cb) { action.onMessage ((data, ctx) => { const b = bytesOf (data); if (b) cb (b, ctx.peerId); }); },
    onJoin (cb) { r.onPeerJoin (ctx => cb (ctx.peerId)); },
    onLeave (cb) { r.onPeerLeave (ctx => cb (ctx.peerId)); },
    close () { void r.leave(); },
  };
}
