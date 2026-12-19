#pragma once

#include <NGIN/ECS/Export.hpp>
#include <NGIN/ECS/Entity.hpp>
#include <NGIN/ECS/Detail/Archetype.hpp>
#include <NGIN/ECS/TypeRegistry.hpp>
#include <NGIN/Containers/FlatHashMap.hpp>
#include <NGIN/Containers/Vector.hpp>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <memory>
#include <new>
#include <span>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>

namespace NGIN::ECS
{
    namespace detail
    {
        struct WorldTestAccess;

        struct SpawnLayout
        {
            ArchetypeSignature Signature;
            NGIN::Containers::Vector<NGIN::UIntSize> Columns;
        };

        struct TransitionPlan
        {
            Archetype*           Destination;
            const ComponentInfo* AddedComponent;
            NGIN::UIntSize       ChangedColumn;
        };
    }

    template<typename... Terms>
    class Query;

    struct WorldStats
    {
        NGIN::UInt64   AliveEntities {0};
        NGIN::UIntSize Archetypes {0};
        NGIN::UIntSize Chunks {0};
        NGIN::UIntSize EstimatedStorageBytes {0};
    };

    class NGIN_ECS_API World
    {
    public:
        World() = default;
        World(const World&)            = delete;
        World& operator=(const World&) = delete;
        World(World&&)                 = delete;
        World& operator=(World&&)      = delete;

        [[nodiscard]] NGIN::UInt64 CurrentChangeVersion() const noexcept
        {
            return m_currentChangeVersion;
        }

        [[nodiscard]] NGIN::UInt64 PreviousChangeVersion() const noexcept
        {
            return m_previousChangeVersion;
        }

        [[nodiscard]] NGIN::UInt64 SchemaGeneration() const noexcept
        {
            return m_schemaGeneration;
        }

        void AdvanceChangeVersion() noexcept
        {
            m_previousChangeVersion = m_currentChangeVersion;
            ++m_currentChangeVersion;
        }

        void ReserveEntities(NGIN::UIntSize capacity)
        {
            ValidateStructuralMutation();
            m_entities.Reserve(capacity);
            m_slots.Reserve(capacity);
        }

        template<typename... Components>
        void ReserveArchetype(NGIN::UIntSize capacity)
        {
            static_assert(
                detail::UniqueComponentsV<Components...>,
                "World::ReserveArchetype cannot contain duplicate component types.");
            ValidateStructuralMutation();
            const auto& layout = LayoutFor<std::remove_cvref_t<Components>...>();
            ResolveArchetype<std::remove_cvref_t<Components>...>(layout).ReserveRows(capacity);
        }

        [[nodiscard]] EntityId Spawn()
        {
            return Spawn<>();
        }

        template<typename... Cs>
        [[nodiscard]] EntityId Spawn(Cs&&... components)
        {
            static_assert(detail::UniqueComponentsV<Cs...>,
                          "World::Spawn cannot contain duplicate component types.");
            ValidateStructuralMutation();
            const auto& layout = LayoutFor<std::remove_cvref_t<Cs>...>();
            auto& archetype = ResolveArchetype<std::remove_cvref_t<Cs>...>(layout);
            return SpawnRow(archetype, layout, std::forward<Cs>(components)...);
        }

        template<typename... Cs>
        [[nodiscard]] NGIN::Containers::Vector<EntityId> SpawnBatch(
            NGIN::UIntSize count,
            const Cs&... components)
        {
            static_assert(
                detail::UniqueComponentsV<Cs...>,
                "World::SpawnBatch cannot contain duplicate component types.");
            static_assert(
                (std::is_copy_constructible_v<std::remove_cvref_t<Cs>> && ...),
                "World::SpawnBatch component prototypes must be copy constructible.");
            ValidateStructuralMutation();

            const auto& layout = LayoutFor<std::remove_cvref_t<Cs>...>();
            auto& archetype = ResolveArchetype<std::remove_cvref_t<Cs>...>(layout);
            // Grow geometrically for repeated small batches, but fit a large
            // population in one allocation. Recycled slots count as capacity.
            constexpr NGIN::UInt64 limit = (std::min<NGIN::UInt64>)(
                detail::kEntityIndexMask + 1, kInvalidIndex);
            // Retired indices are neither alive nor reusable. Reserve against
            // the actual high water mark so the bulk path cannot allocate mid-run.
            const auto required = m_entities.RequiredCapacity(count);
            if (required > m_slots.Capacity())
            {
                const NGIN::UInt64 capacity = m_slots.Capacity();
                const auto growth = (std::min)(limit, capacity + capacity / 2);
                ReserveEntities((std::max)(static_cast<NGIN::UIntSize>(growth), required));
            }
            else
            {
                m_entities.Reserve(required);
            }

            NGIN::Containers::Vector<EntityId> entities;
            entities.Reserve(count);
            try
            {
                if constexpr ((std::is_trivially_copyable_v<Cs> && ...))
                {
                    while (entities.Size() < count)
                    {
                        auto* chunk = archetype.EnsureChunkWithRoom();
                        const auto row = chunk->Count();
                        const auto length = (std::min)(count - entities.Size(), chunk->Capacity() - row);
                        const auto first = entities.Size();
                        m_entities.CreateBatch(entities, length);
                        chunk->AppendEntities({entities.data() + first, length});
                        [[maybe_unused]] NGIN::UIntSize argument = 0;
                        (InitializeRange(*chunk, row, length, layout.Columns[argument++], components), ...);
                        for (NGIN::UIntSize offset = 0; offset < length; ++offset)
                        {
                            const auto id = entities[first + offset];
                            const EntitySlot slot {chunk, static_cast<NGIN::UInt32>(row + offset),
                                                   GetEntityGeneration(id)};
                            const auto index = GetEntityIndex(id);
                            if (index == m_slots.Size())
                            {
                                m_slots.EmplaceBack(slot);
                            }
                            else
                            {
                                EnsureEntitySlot(id);
                                m_slots[index] = slot;
                            }
                        }
                    }
                }
                else
                {
                    for (NGIN::UIntSize index = 0; index < count; ++index)
                    {
                        entities.EmplaceBack(SpawnRow(archetype, layout, components...));
                    }
                }
            }
            catch (...)
            {
                for (NGIN::UIntSize index = entities.Size(); index > 0; --index)
                {
                    Despawn(entities[index - 1]);
                }
                throw;
            }
            return entities;
        }

        void Despawn(EntityId entityId)
        {
            ValidateStructuralMutation();
            auto* slot = FindLiveSlot(entityId);
            if (!slot)
            {
                return;
            }

            slot->ChunkPtr->DestroyRow(slot->RowIndex);
            FinishRemoval(*slot, slot->ChunkPtr->FillVacatedRow(slot->RowIndex));
            m_entities.Destroy(entityId);
            *slot = {};
        }

        void DespawnBatch(std::span<const EntityId> entities)
        {
            ValidateStructuralMutation();
            for (const auto entity : entities)
            {
                Despawn(entity);
            }
        }

        [[nodiscard]] bool IsAlive(EntityId entityId) const noexcept
        {
            return FindLiveSlot(entityId) != nullptr;
        }

        [[nodiscard]] NGIN::UInt64 AliveCount() const noexcept
        {
            return m_entities.AliveCount();
        }

        void Clear()
        {
            ValidateStructuralMutation();
            m_entities.Clear();
            m_lastLayout = nullptr;
            m_lastArchetype = nullptr;
            m_archetypes.Clear();
            m_archIndex.Clear();
            m_slots.Clear();
            m_transitionPlans.Clear();
            ++m_schemaGeneration;
        }

        template<typename T>
        [[nodiscard]] bool Has(EntityId entityId) const noexcept
        {
            const auto* slot = FindLiveSlot(entityId);
            if (!slot)
            {
                return false;
            }
            return slot->ChunkPtr->FindColumnIndex(GetTypeId<T>()) != kInvalidIndex;
        }

        template<typename T>
        [[nodiscard]] const std::remove_cvref_t<T>* TryGet(EntityId entityId) const noexcept
        {
            using Component = std::remove_cvref_t<T>;
            const auto* slot = FindLiveSlot(entityId);
            if (!slot)
            {
                return nullptr;
            }
            const auto column = slot->ChunkPtr->FindColumnIndex(GetTypeId<Component>());
            if (column == kInvalidIndex)
            {
                return nullptr;
            }

            if constexpr (std::is_empty_v<Component>)
            {
                static Component instance {};
                return &instance;
            }
            else
            {
                return slot->ChunkPtr->ComponentAt<const Component>(column, slot->RowIndex);
            }
        }

        template<typename T>
        [[nodiscard]] std::remove_cvref_t<T>* TryGetMutable(EntityId entityId) noexcept
        {
            using Component = std::remove_cvref_t<T>;
            static_assert(std::is_same_v<T, Component>,
                          "Mutable component access requires an unqualified component type.");
            static_assert(!std::is_empty_v<Component>,
                          "Tag components do not expose mutable data.");
            if (m_iterationDepth != 0 ||
                (m_parallelQueries &&
                 m_parallelIterationDepth.load(std::memory_order_acquire) != 0))
            {
                return nullptr;
            }

            auto* slot = FindLiveSlot(entityId);
            if (!slot)
            {
                return nullptr;
            }
            const auto column = slot->ChunkPtr->FindColumnIndex(GetTypeId<Component>());
            if (column == kInvalidIndex)
            {
                return nullptr;
            }

            auto* chunk = slot->ChunkPtr;
            chunk->SetChangedTick(column, slot->RowIndex, m_currentChangeVersion, m_writeSequence);
            return chunk->ComponentAt<Component>(column, slot->RowIndex);
        }

        template<typename T>
        [[nodiscard]] const std::remove_cvref_t<T>& Get(EntityId entityId) const
        {
            if (const auto* component = TryGet<T>(entityId)) [[likely]]
            {
                return *component;
            }
            throw std::out_of_range(
                ComponentFailureMessage<T>("World::Get", entityId));
        }

        template<typename T>
        [[nodiscard]] std::remove_cvref_t<T>& GetMutable(EntityId entityId)
        {
            if (auto* component = TryGetMutable<T>(entityId))
            {
                return *component;
            }
            throw std::out_of_range(ComponentFailureMessage<T>(
                "World::GetMutable",
                entityId,
                "component is absent, entity is stale, or a query is active"));
        }

        template<typename T = void, typename U>
        void Add(EntityId entityId, U&& value)
        {
            ValidateStructuralMutation();
            auto* slot = RequireLiveSlot(entityId, "World::Add");
            using Component = detail::ComponentFor<T, U>;
            const auto& component = ComponentMetadata<Component>();
            const auto* transition = GetOrCreateTransition(
                *slot, component.id, &component);
            if (!transition)
            {
                throw std::invalid_argument(ComponentFailureMessage<Component>(
                    "World::Add",
                    entityId,
                    "component already exists"));
            }

            static_assert(std::is_same_v<std::remove_cvref_t<U>, Component>,
                          "World::Add requires the value type to match the component type.");
            const auto destination = transition->Destination->BeginRow(entityId);
            try
            {
                InitializeColumn(*destination.ChunkPtr, destination.RowIndex,
                                 transition->ChangedColumn, std::forward<U>(value));
            }
            catch (...)
            {
                destination.ChunkPtr->DiscardLastRow();
                throw;
            }
            FinishTransition<true>(*slot, destination, transition->ChangedColumn);
        }

        template<typename T>
        [[nodiscard]] bool Remove(EntityId entityId)
        {
            ValidateStructuralMutation();
            auto* slot = RequireLiveSlot(entityId, "World::Remove");
            const auto* transition = GetOrCreateTransition(
                *slot, GetTypeId<T>(), nullptr);
            if (!transition)
            {
                return false;
            }

            const auto destination = transition->Destination->BeginRow(entityId);
            FinishTransition<false>(*slot, destination, transition->ChangedColumn);
            return true;
        }

        template<typename T = void, typename U>
        void Set(EntityId entityId, U&& value)
        {
            ValidateDirectMutation();
            auto* slot = RequireLiveSlot(entityId, "World::Set");
            using Component = detail::ComponentFor<T, U>;
            static_assert(std::is_same_v<std::remove_cvref_t<U>, Component>,
                          "World::Set requires the value type to match the component type.");

            auto* chunk = slot->ChunkPtr;
            const auto column = chunk->FindColumnIndex(GetTypeId<Component>());
            if (column == kInvalidIndex)
            {
                throw std::out_of_range(ComponentFailureMessage<Component>(
                    "World::Set",
                    entityId));
            }

            const auto& info = chunk->ColumnInfo(column);
            if (info.Name.data() != NGIN::Meta::TypeName<Component>::qualifiedName.data())
            {
                ValidateComponentMetadata(info, ComponentMetadata<Component>());
            }
            if constexpr (!std::is_empty_v<Component>)
            {
                auto* component = chunk->ComponentAt<Component>(column, slot->RowIndex);
                if constexpr (std::is_trivially_copyable_v<Component>)
                {
                    // The value may be the component itself.
                    std::memmove(component, std::addressof(value), sizeof(Component));
                }
                else
                {
                    alignas(Component) std::byte replacement[sizeof(Component)];
                    ConstructValue(replacement, std::forward<U>(value));
                    // Both operations are noexcept by the component contract.
                    info.Destroy(component);
                    info.RelocateConstruct(component, replacement);
                }
            }
            chunk->SetChangedTick(column, slot->RowIndex, m_currentChangeVersion, m_writeSequence);
        }

        template<typename T>
        void MarkChanged(EntityId entityId)
        {
            ValidateDirectMutation();
            auto* slot = RequireLiveSlot(entityId, "World::MarkChanged");
            auto* archetype = slot->ChunkPtr->Owner();
            const auto column = archetype->ColumnIndexOf(GetTypeId<T>());
            auto* chunk = slot->ChunkPtr;
            chunk->SetChangedTick(
                column,
                slot->RowIndex,
                m_currentChangeVersion, m_writeSequence);
        }

        [[nodiscard]] WorldStats Stats() const noexcept
        {
            WorldStats stats {
                .AliveEntities = AliveCount(),
                .Archetypes = m_archetypes.Size(),
                .Chunks = 0,
                .EstimatedStorageBytes = 0,
            };
            for (NGIN::UIntSize index = 0; index < m_archetypes.Size(); ++index)
            {
                stats.Chunks += m_archetypes[index]->ChunkCount();
                stats.EstimatedStorageBytes += m_archetypes[index]->AllocatedBytes();
            }
            return stats;
        }

    private:
        // Chunk addresses are stable even when the archetype swaps two chunks.
        // A null chunk denotes a free slot, including failed spawns.
        struct EntitySlot
        {
            Chunk*       ChunkPtr {nullptr};
            NGIN::UInt32 RowIndex {0};
            NGIN::UInt32 Generation {0};
        };
        static_assert(kDefaultChunkBytes / sizeof(EntityId) <= detail::kEntityIndexMask);

        void FinishRemoval(EntitySlot source, EntityId moved) noexcept
        {
            if (moved)
            {
                m_slots[GetEntityIndex(moved)].RowIndex = source.RowIndex;
            }
            source.ChunkPtr->Owner()->AfterRemoval(*source.ChunkPtr);
        }

        template<typename T>
        [[nodiscard]] static const ComponentInfo& ComponentMetadata() noexcept
        {
            static const auto info = DescribeComponent<T>();
            return info;
        }

        static void ValidateComponentMetadata(
            const ComponentInfo& existing, const ComponentInfo& candidate)
        {
            if (!detail::ComponentMetadataCompatible(existing, candidate))
            {
                throw std::logic_error(
                    "ECS component TypeId collision between '" +
                    std::string(existing.Name) + "' and '" +
                    std::string(candidate.Name) + "'.");
            }
        }

        void RegisterComponent(const ComponentInfo& candidate)
        {
            if (const auto* existing = m_componentRegistry.GetPtr(candidate.id))
            {
                ValidateComponentMetadata(*existing, candidate);
                return;
            }
            m_componentRegistry.Insert(candidate.id, candidate);
        }

        const ComponentInfo& RequireComponentInfo(TypeId typeId) const
        {
            const auto* info = m_componentRegistry.GetPtr(typeId);
            if (!info)
            {
                throw std::out_of_range("Component type is not registered in this world.");
            }
            return *info;
        }

        template<typename T>
        static void ConstructValue(void* destination, T&& value)
        {
            using Component = std::remove_cvref_t<T>;
            if constexpr (std::is_trivially_copyable_v<Component>)
            {
                std::memcpy(destination, std::addressof(value), sizeof(Component));
            }
            else if constexpr (std::is_rvalue_reference_v<T&&> &&
                               !std::is_const_v<std::remove_reference_t<T>> &&
                               (std::is_nothrow_move_constructible_v<Component> ||
                                !std::is_copy_constructible_v<Component>))
            {
                ::new (destination) Component(std::forward<T>(value));
            }
            else if constexpr (std::is_copy_constructible_v<Component>)
            {
                ::new (destination) Component(static_cast<const Component&>(value));
            }
            else
            {
                throw std::invalid_argument("Component is not copy-constructible.");
            }
        }

        using SpawnLayout = detail::SpawnLayout;

        // Shared by all worlds, but contains no world-owned pointers. Map each
        // argument to its sorted column once, including tags and reordered packs.
        template<typename... Cs>
        [[nodiscard]] static const SpawnLayout& LayoutFor()
        {
            static const auto layout = [] {
                NGIN::Containers::Vector<TypeId> types;
                types.Reserve(sizeof...(Cs));
                (types.EmplaceBack(GetTypeId<Cs>()), ...);
                SpawnLayout result {ArchetypeSignature::FromUnordered(std::move(types)), {}};
                const auto& sorted = result.Signature.Types;
                if (sorted.Size() != sizeof...(Cs))
                {
                    throw std::logic_error("ECS component TypeId collision in spawn layout.");
                }
                result.Columns.Reserve(sizeof...(Cs));
                (result.Columns.EmplaceBack(static_cast<NGIN::UIntSize>(
                    std::lower_bound(sorted.begin(), sorted.end(), GetTypeId<Cs>()) -
                    sorted.begin())), ...);
                return result;
            }();
            return layout;
        }

        template<typename... Cs>
        [[nodiscard]] Archetype& ResolveArchetype(const SpawnLayout& layout)
        {
            if (m_lastLayout == &layout)
            {
                return *m_lastArchetype;
            }
            const auto& signature = layout.Signature;
            Archetype* archetype;
            if (const auto* existing = m_archIndex.GetPtr(signature))
            {
                archetype = m_archetypes[*existing].Get();
                // Alternating archetypes still reuse validation for the same
                // argument pack. A different pack can have a colliding type ID.
                if (archetype->m_validatedLayout != &layout)
                {
                    [[maybe_unused]] NGIN::UIntSize argument = 0;
                    (ValidateComponentMetadata(archetype->ComponentAt(layout.Columns[argument++]),
                                               ComponentMetadata<Cs>()), ...);
                }
            }
            else
            {
                (RegisterComponent(ComponentMetadata<Cs>()), ...);
                archetype = m_archetypes[GetOrCreateArchetypeIndex(signature)].Get();
            }
            archetype->m_validatedLayout = &layout;
            m_lastLayout = &layout;
            m_lastArchetype = archetype;
            return *archetype;
        }

        template<typename T>
        void InitializeColumn(Chunk& chunk, NGIN::UIntSize row, NGIN::UIntSize column, T&& value)
        {
            using Component = std::remove_cvref_t<T>;
            if constexpr (!std::is_empty_v<Component>)
            {
                auto* destination = chunk.ComponentAt<Component>(column, row);
                ConstructValue(destination, std::forward<T>(value));
            }
            chunk.InitializeRowTicks(column, row, m_currentChangeVersion, m_writeSequence);
        }

        template<typename T>
        void InitializeRange(Chunk& chunk, NGIN::UIntSize row, NGIN::UIntSize count,
                             NGIN::UIntSize column, const T& prototype) noexcept
        {
            if constexpr (!std::is_empty_v<T>)
            {
                auto* output = static_cast<std::byte*>(chunk.ComponentPtr(column, row));
                for (NGIN::UIntSize offset = 0; offset < count; ++offset)
                {
                    std::memcpy(output + offset * sizeof(T), std::addressof(prototype), sizeof(T));
                }
            }
            chunk.InitializeTicks(column, row, count, m_currentChangeVersion, m_writeSequence);
        }

        template<typename... Cs>
        [[nodiscard]] EntityId SpawnRow(
            Archetype& archetype, const SpawnLayout& layout, Cs&&... components)
        {
            const auto entityId = m_entities.Create();
            if (IsNull(entityId))
            {
                throw std::overflow_error("World entity capacity is exhausted.");
            }

            try
            {
                EnsureEntitySlot(entityId);
                const auto [chunk, row] = archetype.BeginRow(entityId);
                NGIN::UIntSize completed = 0;
                try
                {
                    ((InitializeColumn(*chunk, row, layout.Columns[completed],
                                       std::forward<Cs>(components)), ++completed), ...);
                }
                catch (...)
                {
                    chunk->RollbackNewRowInOrder(row, layout.Columns, completed);
                    throw;
                }
                m_slots[GetEntityIndex(entityId)] = {
                    chunk, static_cast<NGIN::UInt32>(row), GetEntityGeneration(entityId)};
            }
            catch (...)
            {
                m_entities.Destroy(entityId);
                throw;
            }
            return entityId;
        }

        void EnsureEntitySlot(EntityId entityId)
        {
            const auto entityIndex = GetEntityIndex(entityId);
            while (m_slots.Size() <= entityIndex)
            {
                m_slots.EmplaceBack();
            }
        }

        [[nodiscard]] const EntitySlot* FindLiveSlot(EntityId entityId) const noexcept
        {
            const auto index = GetEntityIndex(entityId);
            if (index >= m_slots.Size())
            {
                return nullptr;
            }
            const auto& slot = m_slots[index];
            return slot.Generation == GetEntityGeneration(entityId) && slot.ChunkPtr
                       ? &slot
                       : nullptr;
        }

        [[nodiscard]] EntitySlot* FindLiveSlot(EntityId entityId) noexcept
        {
            return const_cast<EntitySlot*>(
                std::as_const(*this).FindLiveSlot(entityId));
        }

        [[nodiscard]] EntitySlot* RequireLiveSlot(
            EntityId entityId,
            std::string_view operation)
        {
            if (auto* slot = FindLiveSlot(entityId))
            {
                return slot;
            }
            throw std::out_of_range(
                std::string(operation) +
                " failed: entity " +
                std::to_string(entityId.PackedValue()) +
                " is stale or not alive.");
        }

        template<typename T>
        [[nodiscard]] static std::string ComponentFailureMessage(
            std::string_view operation,
            EntityId entityId,
            std::string_view reason = "component is not present")
        {
            using Component = std::remove_cvref_t<T>;
            return std::string(operation) +
                   "<" +
                   std::string(NGIN::Meta::TypeName<Component>::qualifiedName) +
                   "> failed for entity " +
                   std::to_string(entityId.PackedValue()) +
                   ": " +
                   std::string(reason) +
                   ".";
        }

        [[nodiscard]] NGIN::UIntSize GetOrCreateArchetypeIndex(const ArchetypeSignature& signature)
        {
            if (const auto* existing = m_archIndex.GetPtr(signature))
            {
                return *existing;
            }

            NGIN::Containers::Vector<ComponentInfo> components;
            components.Reserve(signature.Types.Size());
            for (NGIN::UIntSize index = 0; index < signature.Types.Size(); ++index)
            {
                components.EmplaceBack(RequireComponentInfo(signature.Types[index]));
            }

            const auto archetypeIndex = m_archetypes.Size();
            m_archetypes.EmplaceBack(NGIN::Memory::MakeScoped<Archetype>(signature, std::move(components)));
            try
            {
                m_archetypes[archetypeIndex]->m_wideSequences = m_wideSequences;
                for (const auto& filter : m_filters)
                {
                    m_archetypes[archetypeIndex]->TrackFilter(filter);
                }
                m_archIndex.Insert(signature, archetypeIndex);
            }
            catch (...)
            {
                m_archetypes.PopBack();
                throw;
            }
            ++m_schemaGeneration;
            return archetypeIndex;
        }

        struct TransitionKey
        {
            const Archetype* SourceArchetype {nullptr};
            TypeId           Component {0};

            [[nodiscard]] bool operator==(const TransitionKey&) const noexcept = default;
        };

        struct TransitionKeyHash
        {
            [[nodiscard]] std::size_t operator()(const TransitionKey& key) const noexcept
            {
                auto hash = static_cast<std::size_t>(key.Component);
                hash ^= reinterpret_cast<NGIN::UIntSize>(key.SourceArchetype) +
                        0x9e3779b97f4a7c15ULL + (hash << 6U) + (hash >> 2U);
                return hash;
            }
        };

        using TransitionPlan = detail::TransitionPlan;

        [[nodiscard]] const TransitionPlan* GetOrCreateTransition(
            const EntitySlot& sourceLocation,
            TypeId component,
            const ComponentInfo* addedComponent)
        {
            auto& source = *sourceLocation.ChunkPtr->Owner();
            const auto* plan = source.m_lastTransition;
            if (!plan || source.m_lastTransitionType != component)
            {
                const TransitionKey key {&source, component};
                const auto* found = m_transitionPlans.GetPtr(key);
                plan = found ? found->Get() : CreateTransition(source, key, addedComponent);
                if (!plan)
                {
                    return nullptr;
                }
                source.m_lastTransitionType = component;
                source.m_lastTransition = plan;
            }
            // One direction is legal per signature. Check both cache paths
            // for a reversed operation or a colliding type ID.
            if (plan->AddedComponent != addedComponent)
            {
                if (!plan->AddedComponent || !addedComponent)
                {
                    return nullptr;
                }
                ValidateComponentMetadata(*plan->AddedComponent, *addedComponent);
            }
            return plan;
        }

        [[nodiscard]] const TransitionPlan* CreateTransition(
            const Archetype& source,
            TransitionKey key,
            const ComponentInfo* addedComponent)
        {
            const auto component = key.Component;
            const bool add = addedComponent != nullptr;
            if (source.HasComponent(component) == add)
            {
                return nullptr;
            }
            if (add)
            {
                RegisterComponent(*addedComponent);
            }

            const auto& sourceTypes = source.Signature().Types;
            NGIN::Containers::Vector<TypeId> destinationTypes;
            destinationTypes.Reserve(
                sourceTypes.Size() + static_cast<NGIN::UIntSize>(add));

            bool inserted = false;
            for (const auto sourceType : sourceTypes)
            {
                if (add && !inserted && component < sourceType)
                {
                    destinationTypes.EmplaceBack(component);
                    inserted = true;
                }
                if (!add && sourceType == component)
                {
                    continue;
                }
                destinationTypes.EmplaceBack(sourceType);
            }
            if (add && !inserted)
            {
                destinationTypes.EmplaceBack(component);
            }

            const auto destinationIndex = GetOrCreateArchetypeIndex(
                ArchetypeSignature::FromOrdered(std::move(destinationTypes)));
            auto* destination = m_archetypes[destinationIndex].Get();
            const auto column = (add ? *destination : source).ColumnIndexOf(component);
            auto plan = NGIN::Memory::MakeScoped<TransitionPlan>(
                TransitionPlan {destination, addedComponent, column});
            const auto* result = plan.Get();
            m_transitionPlans.Insert(key, std::move(plan));
            return result;
        }

        template<bool Adding>
        void FinishTransition(EntitySlot& slot, ArchetypeRowAddress destination,
                              NGIN::UIntSize changedColumn) noexcept
        {
            const auto source = slot;
            const auto moved = source.ChunkPtr->RelocateRowTo<Adding>(
                source.RowIndex, *destination.ChunkPtr, destination.RowIndex, changedColumn);
            slot.ChunkPtr = destination.ChunkPtr;
            slot.RowIndex = static_cast<NGIN::UInt32>(destination.RowIndex);
            FinishRemoval(source, moved);
        }

        void WidenSequences()
        {
            for (auto& archetype : m_archetypes)
            {
                archetype->WidenSequences();
            }
            m_wideSequences = true;
        }

        void TrackFilter(detail::TrackedFilter filter)
        {
            if (std::find(m_filters.begin(), m_filters.end(), filter) != m_filters.end())
            {
                return;
            }
            for (auto& archetype : m_archetypes)
            {
                archetype->TrackFilter(filter);
            }
            m_filters.EmplaceBack(filter);
        }

        void ValidateStructuralMutation() const
        {
            if (m_commandApplication)
            {
                return;
            }
            if (m_iterationDepth != 0 ||
                (m_parallelQueries &&
                 m_parallelIterationDepth.load(std::memory_order_acquire) != 0))
            {
                throw std::logic_error(
                    "Structural world mutation is not allowed while a query is active; use Commands.");
            }
        }

        void BeginCommandApplication()
        {
            if (m_commandApplication)
            {
                throw std::logic_error(
                    "Command application cannot be nested for one world.");
            }
            ValidateStructuralMutation();
            m_commandApplication = true;
        }

        void EndCommandApplication() noexcept
        {
            m_commandApplication = false;
        }

        void ValidateDirectMutation() const
        {
            if (m_iterationDepth != 0 ||
                (m_parallelQueries &&
                 m_parallelIterationDepth.load(std::memory_order_acquire) != 0))
            {
                throw std::logic_error(
                    "Direct mutable world access is not allowed while a query is active.");
            }
        }

        void BeginQueryIteration(bool writes)
        {
            if (m_parallelQueries)
            {
                m_parallelIterationDepth.fetch_add(1, std::memory_order_acq_rel);
                return;
            }
            if (writes && m_iterationDepth != 0)
            {
                throw std::logic_error(
                    "A mutable query cannot be nested inside another active query.");
            }
            ++m_iterationDepth;
        }

        void EndQueryIteration(bool) noexcept
        {
            if (m_parallelQueries)
            {
                m_parallelIterationDepth.fetch_sub(1, std::memory_order_acq_rel);
                return;
            }
            --m_iterationDepth;
        }

        void SetParallelQueries(bool enabled) noexcept
        {
            m_parallelQueries = enabled;
        }

        [[nodiscard]] const NGIN::Containers::Vector<NGIN::Memory::Scoped<Archetype>>&
        ArchetypesForQuery() const noexcept
        {
            return m_archetypes;
        }

    private:
        const SpawnLayout*                                           m_lastLayout {nullptr};
        Archetype*                                                   m_lastArchetype {nullptr};
        EntityAllocator                                              m_entities;
        NGIN::Containers::Vector<EntitySlot>                         m_slots;
        NGIN::Containers::Vector<NGIN::Memory::Scoped<Archetype>>    m_archetypes;
        NGIN::Containers::FlatHashMap<ArchetypeSignature, UIntSize>  m_archIndex;
        NGIN::Containers::FlatHashMap<TypeId, ComponentInfo>         m_componentRegistry;
        NGIN::Containers::FlatHashMap<
            TransitionKey, NGIN::Memory::Scoped<TransitionPlan>, TransitionKeyHash>
                                                                    m_transitionPlans;
        inline static std::atomic<NGIN::UInt64>                      s_nextIdentity {1};
        const NGIN::UInt64                                           m_identity {s_nextIdentity.fetch_add(1, std::memory_order_relaxed)};
        NGIN::Containers::Vector<detail::TrackedFilter>               m_filters;
        NGIN::UInt64                                                 m_writeSequence {1};
        NGIN::UInt64                                                 m_currentChangeVersion {1};
        NGIN::UInt64                                                 m_previousChangeVersion {0};
        NGIN::UInt64                                                 m_schemaGeneration {1};
        NGIN::UIntSize                                               m_iterationDepth {0};
        std::atomic<NGIN::UIntSize>                                  m_parallelIterationDepth {0};
        bool                                                         m_wideSequences {false};
        bool                                                         m_parallelQueries {false};
        bool                                                         m_commandApplication {false};

        template<typename... Terms>
        friend class Query;
        friend struct detail::WorldTestAccess;
        friend class Schedule;
        friend class Commands;
        friend class ParallelExecutor;
        friend class DeterministicParallelExecutor;
    };
}// namespace NGIN::ECS
