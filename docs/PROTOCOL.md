# SA:COOP network protocol

The authoritative message ID enum and packet structures live in `src/common/api/protocol/Protocol.h`.

## Packet framing

Every ENet packet begins with a one-byte message ID.

- IDs below 64 are service messages handled by the server.
- IDs from 64 upward are relayed game messages. The server forwards them as `[id][u8 senderId][payload]` without interpreting the game payload.

Channels are declared in `Protocol.h`: reliable ordered events, unreliable sequenced state, voice, and reliable bulk transfer. The ENet MTU is 1200 bytes for direct connections and 576 bytes through the TURN relay; larger reliable messages may be fragmented by ENet, but application payloads must still have strict limits.

## UMS inventory service messages

The existing `C_HELLO` payload has an optional trailing `bool supportsModSync`; the existing `S_WELCOME` payload has an optional trailing `bool supportsModSync`. Older endpoints ignore these trailing fields, while new endpoints treat their absence as `false`.

| ID | Direction | Name | Payload |
| --- | --- | --- | --- |
| 13 | Client → server | `C_MOD_SYNC` | `u16 formatVersion, u16 byteCount, byte[byteCount] inventory` (`byteCount = 0` means this client cannot provide a bounded inventory) |
| 37 | Server → client | `S_MOD_SYNC` | `u8 senderId, u8 status, u16 formatVersion, u16 byteCount, byte[byteCount] inventory` |

`S_MOD_SYNC.status` is `0` (peer does not support UMS), `1` (peer supports UMS but its inventory has not arrived), or `2` (inventory follows). Statuses 0 and 1 require `byteCount = 0`; status 2 requires a non-empty bounded inventory. A client with the UMS protocol but an inventory exceeding its local bound sends `C_MOD_SYNC` with `byteCount = 0`; the server reports that peer as unsupported rather than leaving other clients waiting. The inventory is metadata only; it must never contain executable code, DLLs, CLEO bytecode, or arbitrary memory patches. The server validates sender membership, channel, format version, and maximum byte count before storing or forwarding it. Clients validate the full inventory structure.

## Compatibility

Older servers ignore the optional trailing hello field; the new client does not send `C_MOD_SYNC` when the welcome flag is absent. If an unknown service ID is received anyway, the legacy server logs it and ignores it without disconnecting. A new client connected to an older server sees the missing welcome flag and treats all peers as legacy; optional UMS capabilities remain disabled and required ones produce a compatibility mismatch. New servers identify old clients by the missing hello flag and explicitly report them as legacy to UMS-aware peers. Older clients ignore the optional trailing welcome flag and never receive UMS status packets. Existing message IDs and established payload fields are unchanged.


## Universal Mod Sync event relay

UMS custom events use relayed game message ID `G_MOD_EVENT = 189` (an unused ID in the current protocol table). The wire payload after the normal relayed sender byte is: bounded string fully-qualified capability key (maximum 193 bytes), `u16` sender-local sequence, and a length-prefixed byte payload (maximum 4096 bytes). Events may use only `CH_RELIABLE` or `CH_STATE`. The sender-local sequence is 16-bit and wraps modulo 65536; clients accept only forward sequence advances (half-range comparison) per sender/capability, rejecting duplicates and stale replays. The server forwards events only to peers that supplied a non-empty UMS inventory, rejects malformed/oversized envelopes, and limits each sender to 60 events per one-second window. This server-side gate is transport hygiene, not a substitute for client-side capability negotiation and authority checks.


UMS event capability keys are fully qualified as `mod-id:capability-id`; each side of the key follows the manifest's 96-byte identifier limit (193 bytes total including the separator). Payloads are length-prefixed and limited to 4096 bytes.

The server parses the bounded inventory metadata before marking a peer UMS-enabled. For each event it verifies that the sender declared the capability, that payload size and channel match the declaration, and that Host-authority events originate from the host. ServerValidated authority is rejected until a server-side validator API exists. A recipient receives an event only if its inventory declares the same mod version/API/content hash (when both hashes are present) and capability schema, authority, transport, and payload limit.
