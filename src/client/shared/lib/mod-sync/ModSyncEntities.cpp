#include "shared/lib/mod-sync/ModSyncEntities.h"

#include <algorithm>
#include <limits>

#include "common/lib/buffer/Buffer.h"

namespace coop::modsync::sdk {

bool EntityRegistry::Create(uint8_t localOwnerId, uint16_t entityId, EntityHandle& out) {
    if (localOwnerId == 255 || entityId == 0) return false;
    const Key key{localOwnerId, entityId};
    auto live = m_live.find(key);
    if (live != m_live.end()) return false;
    size_t count = 0;
    for (const auto& entry : m_live) if (entry.first.ownerId == localOwnerId) ++count;
    if (count >= kMaxEntitiesPerOwner) return false;
    uint32_t& generation = m_lastGeneration[key];
    if (generation == std::numeric_limits<uint32_t>::max()) return false;
    ++generation;
    if (generation == 0) return false;
    m_live.emplace(key, generation);
    out = {localOwnerId, entityId, generation};
    return true;
}

bool EntityRegistry::AcceptRemote(uint8_t senderId, const EntityHandle& handle) {
    if (senderId == 255 || handle.ownerId != senderId || handle.entityId == 0 || handle.generation == 0)
        return false;
    const Key key{senderId, handle.entityId};
    auto live = m_live.find(key);
    if (live != m_live.end()) {
        if (handle.generation == live->second) return true;
        if (handle.generation < live->second) return false;
        auto lastLive = m_lastGeneration.find(key);
        if (handle.generation > live->second && lastLive != m_lastGeneration.end() &&
            handle.generation <= lastLive->second) return false;
        live->second = handle.generation;
        m_lastGeneration[key] = handle.generation;
        return true;
    }
    auto last = m_lastGeneration.find(key);
    if (last != m_lastGeneration.end() && handle.generation <= last->second) return false;
    size_t count = 0;
    for (const auto& entry : m_live) if (entry.first.ownerId == senderId) ++count;
    if (count >= kMaxEntitiesPerOwner) return false;
    m_lastGeneration[key] = handle.generation;
    m_live.emplace(key, handle.generation);
    return true;
}

bool EntityRegistry::Retire(uint8_t senderId, const EntityHandle& handle) {
    if (senderId == 255 || handle.ownerId != senderId || handle.entityId == 0 || handle.generation == 0)
        return false;
    const Key key{senderId, handle.entityId};
    auto it = m_live.find(key);
    if (it == m_live.end() || it->second != handle.generation) return false;
    m_live.erase(it);
    return true;
}

bool EntityRegistry::IsLive(const EntityHandle& handle) const {
    if (handle.ownerId == 255 || handle.entityId == 0 || handle.generation == 0) return false;
    auto it = m_live.find(Key{handle.ownerId, handle.entityId});
    return it != m_live.end() && it->second == handle.generation;
}

void EntityRegistry::RemoveOwner(uint8_t ownerId) {
    for (auto it = m_live.begin(); it != m_live.end();) {
        if (it->first.ownerId == ownerId) it = m_live.erase(it);
        else ++it;
    }
    for (auto it = m_lastGeneration.begin(); it != m_lastGeneration.end();) {
        if (it->first.ownerId == ownerId) it = m_lastGeneration.erase(it);
        else ++it;
    }
}

void EntityRegistry::Clear() {
    m_live.clear();
    m_lastGeneration.clear();
}

bool EntityRegistry::BuildSnapshot(uint8_t ownerId, std::vector<uint8_t>& out) const {
    if (ownerId == 255) return false;
    size_t count = 0;
    for (const auto& entry : m_live) if (entry.first.ownerId == ownerId) ++count;
    if (count > kMaxEntitiesPerOwner) return false;
    Writer w;
    w.U8(1);
    w.U16(static_cast<uint16_t>(count));
    for (const auto& entry : m_live) {
        if (entry.first.ownerId != ownerId) continue;
        w.U16(entry.first.entityId);
        w.U32(entry.second);
    }
    if (w.Size() > kMaxSnapshotBytes) return false;
    out = w.Buffer();
    return true;
}

bool EntityRegistry::ApplySnapshot(uint8_t senderId, const uint8_t* data, size_t size) {
    if (senderId == 255 || !data || size < 3 || size > kMaxSnapshotBytes) return false;
    Reader r(data, size);
    const uint8_t version = r.U8();
    const uint16_t count = r.U16();
    if (!r.Ok() || version != 1 || count > kMaxEntitiesPerOwner ||
        r.Remaining() != static_cast<size_t>(count) * 6) return false;

    std::map<Key, uint32_t> replacement;
    std::map<Key, uint32_t> generations;
    for (uint16_t i = 0; i < count; ++i) {
        const uint16_t entityId = r.U16();
        const uint32_t generation = r.U32();
        if (!r.Ok() || entityId == 0 || generation == 0) return false;
        const Key key{senderId, entityId};
        if (!replacement.emplace(key, generation).second) return false;
        auto live = m_live.find(key);
        auto last = m_lastGeneration.find(key);
        if (live != m_live.end()) {
            if (generation < live->second) return false;
            if (generation > live->second && last != m_lastGeneration.end() &&
                generation <= last->second) return false;
        } else if (last != m_lastGeneration.end() && generation <= last->second) {
            // A snapshot must not resurrect an entity retired after that generation.
            return false;
        }
        generations.emplace(key, generation);
    }
    if (!r.Ok() || r.Remaining() != 0) return false;

    for (auto it = m_live.begin(); it != m_live.end();) {
        if (it->first.ownerId == senderId) it = m_live.erase(it);
        else ++it;
    }
    for (const auto& entry : replacement) m_live.emplace(entry.first, entry.second);
    for (const auto& entry : generations) {
        uint32_t& last = m_lastGeneration[entry.first];
        last = std::max(last, entry.second);
    }
    return true;
}

}  // namespace coop::modsync::sdk
