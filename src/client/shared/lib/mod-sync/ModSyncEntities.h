#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <vector>

namespace coop::modsync::sdk {

// A network identity is scoped to its owning peer. entityId may be reused only with
// a strictly newer generation, preventing delayed events from targeting a replacement.
struct EntityHandle {
    uint8_t ownerId = 255;
    uint16_t entityId = 0;
    uint32_t generation = 0;

    bool operator==(const EntityHandle& other) const {
        return ownerId == other.ownerId && entityId == other.entityId && generation == other.generation;
    }
    bool operator!=(const EntityHandle& other) const { return !(*this == other); }
};

class EntityRegistry {
public:
    static constexpr size_t kMaxEntitiesPerOwner = 1024;
    static constexpr size_t kMaxSnapshotBytes = 8192;

    // Creates/reuses a local owner's ID and advances its generation.
    bool Create(uint8_t localOwnerId, uint16_t entityId, EntityHandle& out);
    // Accept only handles whose owner is the authenticated sender of the event/snapshot.
    bool AcceptRemote(uint8_t senderId, const EntityHandle& handle);
    bool Retire(uint8_t senderId, const EntityHandle& handle);
    bool IsLive(const EntityHandle& handle) const;
    void RemoveOwner(uint8_t ownerId);
    void Clear();

    // Snapshot format v1: u8 version, u16 count, repeated (u16 entityId, u32 generation).
    // Owner ID is bound to the authenticated sender and is deliberately not trusted from payload.
    bool BuildSnapshot(uint8_t ownerId, std::vector<uint8_t>& out) const;
    // Validates the complete snapshot before atomically replacing that owner's live set.
    bool ApplySnapshot(uint8_t senderId, const uint8_t* data, size_t size);

private:
    struct Key {
        uint8_t ownerId;
        uint16_t entityId;
        bool operator<(const Key& other) const {
            return ownerId != other.ownerId ? ownerId < other.ownerId : entityId < other.entityId;
        }
    };
    std::map<Key, uint32_t> m_live;
    std::map<Key, uint32_t> m_lastGeneration;
};

}  // namespace coop::modsync::sdk
