# SA:COOP network protocol

The authoritative message ID enum and packet structures live in `src/common/api/protocol/Protocol.h`.

## Packet framing

Every ENet packet begins with a one-byte message ID.

- IDs below 64 are service messages handled by the server.
- IDs from 64 upward are relayed game messages. The server forwards them as `[id][u8 senderId][payload]` without interpreting the game payload.

Channels are declared in `Protocol.h`: reliable ordered events, unreliable sequenced state, voice, and reliable bulk transfer. The ENet MTU is 1200 bytes for direct connections and 576 bytes through the TURN relay; larger reliable messages may be fragmented by ENet, but application payloads must still have strict limits.

## UMS inventory service messages

| ID | Direction | Name | Payload |
| --- | --- | --- | --- |
| 13 | Client → server | `C_MOD_SYNC` | `u16 formatVersion, u16 byteCount, byte[byteCount] inventory` |
| 37 | Server → client | `S_MOD_SYNC` | `u8 senderId, u16 formatVersion, u16 byteCount, byte[byteCount] inventory` |

These IDs are reserved for the Universal Mod Sync inventory exchange. The inventory is metadata only; it must never contain executable code, DLLs, CLEO bytecode, or arbitrary memory patches. The server must validate sender membership, channel, format version, and the maximum byte count before storing or forwarding it. Inventory exchange does not by itself authorize mod events; event policy and per-capability negotiation remain separate work.

## Compatibility

Older servers ignore unknown client service IDs and older clients ignore unknown server service IDs, but they do not participate in UMS. UMS must remain optional for sessions with legacy peers. Existing message IDs and payloads must not be changed.
