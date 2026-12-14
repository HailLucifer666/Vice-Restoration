#pragma once
// ---------------------------------------------------------------------------
// Entity <-> int handle bridge.
//
// GTA entities are 16-byte opaque references; the port seam uses ints because
// it mirrors the C# controllers. This fixed-size table is the bridge, and it is
// deliberately tiny: a full table returns 0 ("no handle") rather than a stale
// or truncated value.
//
// A slot must be released when its owner says the entity is no longer needed.
// Before 2026-12-15 nothing ever released one, so eight spawn/store cycles
// exhausted the table for the life of the process and the ninth delivery failed
// with "handle table is full". That looked like a spawn bug.
//
// Header-only and templated so the test target, which has no ViceHook, can
// exercise the exact class the adapter runs.
// ---------------------------------------------------------------------------

namespace gta6::game {

template <typename Entity, int kSlots = 8>
class HandleTable {
public:
    static constexpr int kCapacity = kSlots;

    // The id this entity already holds, or 0. Never allocates: a read that only
    // needs to look a handle up must not consume one of the eight slots.
    int Find(const Entity& entity) const {
        if (!entity.valid()) return 0;
        for (const Slot& slot : slots_) {
            if (slot.id != 0 && slot.entity == entity) return slot.id;
        }
        return 0;
    }

    // Allocates a slot for a new entity, or 0 when the table is full. Separate
    // from ToId so a caller that caches lookups can tell whether it owns the
    // slot (and may release it) instead of borrowing one another owner holds.
    int Allocate(const Entity& entity) {
        if (!entity.valid()) return 0;
        const int existing = Find(entity);
        if (existing != 0) return existing;
        for (Slot& slot : slots_) {
            if (slot.id == 0) {
                slot.id = NextId();
                slot.entity = entity;
                return slot.id;
            }
        }
        return 0;
    }

    // Returns the existing id for this entity, allocates a new one, or 0 when
    // the table is full.
    int ToId(const Entity& entity) { return Allocate(entity); }

    Entity FromId(int id) const {
        if (id <= 0) return Entity{};
        for (const Slot& slot : slots_) {
            if (slot.id == id) return slot.entity;
        }
        return Entity{};
    }

    // Idempotent: releasing an id that is already free does nothing. The game
    // entity itself is released by the caller; this only frees the slot.
    void Release(int id) {
        if (id <= 0) return;
        for (Slot& slot : slots_) {
            if (slot.id == id) {
                slot.id = 0;
                slot.entity = Entity{};
                return;
            }
        }
    }

    int Used() const {
        int used = 0;
        for (const Slot& slot : slots_) used += slot.id != 0 ? 1 : 0;
        return used;
    }

private:
    struct Slot {
        int id = 0;
        Entity entity{};
    };

    int NextId() {
        const int id = next_id_++;
        if (next_id_ <= 0) next_id_ = 1;  // wrap; ids are never 0
        return id;
    }

    Slot slots_[kSlots]{};
    int next_id_ = 1;
};

}  // namespace gta6::game
