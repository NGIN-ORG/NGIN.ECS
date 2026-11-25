#pragma once

#include <NGIN/ECS/Export.hpp>
#include <NGIN/ECS/Entity.hpp>
#include <NGIN/ECS/Detail/Archetype.hpp>
#include <NGIN/ECS/TypeRegistry.hpp>
#include <NGIN/Containers/FlatHashMap.hpp>
#include <NGIN/Containers/Vector.hpp>

#include <array>
#include <atomic>
#include <cstring>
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
            const auto archetypeIndex =
                GetOrCreateArchetypeFor<std::remove_cvref_t<Components>...>();
            m_archetypes[archetypeIndex]->ReserveRows(capacity);
        }

        [[nodiscard]] EntityId Spawn()
        {
            ValidateStructuralMutation();
            const std::array<ComponentPayload, 0> payloads {};
            return SpawnWithPayloads(
                payloads,
                GetOrCreateArchetypeFor<>());
        }

        template<typename... Cs>
        [[nodiscard]] EntityId Spawn(Cs&&... components)
        {
            static_assert(detail::UniqueComponentsV<Cs...>,
                          "World::Spawn cannot contain duplicate component types.");
            ValidateStructuralMutation();
            const auto archetypeIndex =
                GetOrCreateArchetypeFor<std::remove_cvref_t<Cs>...>();
            const std::array<ComponentPayload, sizeof...(Cs)> payloads {
                MakePayload(std::forward<Cs>(components))...};
            return SpawnWithPayloads(payloads, archetypeIndex);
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

            const auto archetypeIndex =
                GetOrCreateArchetypeFor<std::remove_cvref_t<Cs>...>();
            const std::array<ComponentPayload, sizeof...(Cs)> payloads {
                MakePayload(components)...};

            NGIN::Containers::Vector<EntityId> entities;
            entities.Reserve(count);
            try
            {
                for (NGIN::UIntSize index = 0; index < count; ++index)
                {
                    entities.EmplaceBack(
                        SpawnWithPayloads(payloads, archetypeIndex));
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

            const auto entityIndex = GetEntityIndex(entityId);
            auto       location    = slot->Location;
            auto*      archetype   = location.ArchetypePtr;
            if (archetype)
            {
                archetype->RemoveRow(location.ChunkIndex, location.RowIndex, [&](EntityId movedEntity,
                                                                                 NGIN::UIntSize chunkIndex,
                                                                                 NGIN::UIntSize rowIndex) {
                    auto& movedSlot             = m_slots[GetEntityIndex(movedEntity)];
                    movedSlot.Location.ChunkIndex = chunkIndex;
                    movedSlot.Location.RowIndex   = rowIndex;
                });
            }

            m_entities.Destroy(entityId);
            slot->Generation = m_entities.GenerationAtIndex(entityIndex);
            slot->Alive      = false;
            slot->Location   = {};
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
            return slot->Location.ArchetypePtr->HasComponent(GetTypeId<T>());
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
            const auto* archetype = slot->Location.ArchetypePtr;
            const auto column =
                archetype->FindColumnIndex(GetTypeId<Component>());
            if (column == kInvalidIndex)
            {
                return nullptr;
            }

            if constexpr (std::is_empty_v<Component>)
            {
                static Component instance {};
                return &instance;
            }

            const auto* chunk = slot->Location.ChunkPtr;
            return static_cast<const Component*>(
                chunk->ComponentPtr(column, slot->Location.RowIndex));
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
            auto* archetype = slot->Location.ArchetypePtr;
            const auto column =
                archetype->FindColumnIndex(GetTypeId<Component>());
            if (column == kInvalidIndex)
            {
                return nullptr;
            }

            auto* chunk = slot->Location.ChunkPtr;
            chunk->SetChangedTick(column, slot->Location.RowIndex, m_currentChangeVersion);
            return static_cast<Component*>(
                chunk->ComponentPtr(column, slot->Location.RowIndex));
        }

        template<typename T>
        [[nodiscard]] const std::remove_cvref_t<T>& Get(EntityId entityId) const
        {
            using Component = std::remove_cvref_t<T>;
            if (const auto* slot = FindLiveSlot(entityId); slot) [[likely]]
            {
                const auto* archetype = slot->Location.ArchetypePtr;
                const auto column =
                    archetype->FindColumnIndex(GetTypeId<Component>());
                if (column != kInvalidIndex) [[likely]]
                {
                    if constexpr (std::is_empty_v<Component>)
                    {
                        static Component instance {};
                        return instance;
                    }
                    return *static_cast<const Component*>(
                        slot->Location.ChunkPtr->ComponentPtr(
                            column,
                            slot->Location.RowIndex));
                }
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

        template<typename T, typename U>
        void Add(EntityId entityId, U&& value)
        {
            ValidateStructuralMutation();
            auto* slot = RequireLiveSlot(entityId, "World::Add");
            using Component = std::remove_cvref_t<T>;
            const auto& component = ComponentMetadata<Component>();
            const auto* transition = GetOrCreateTransition(
                slot->Location, component.id, &component);
            if (!transition)
            {
                throw std::invalid_argument(ComponentFailureMessage<T>(
                    "World::Add",
                    entityId,
                    "component already exists"));
            }

            const auto payload = MakeTypedPayload<T>(std::forward<U>(value));
            MoveEntityToArchetype(entityId, slot->Location, *transition, &payload);
        }

        template<typename T>
        [[nodiscard]] bool Remove(EntityId entityId)
        {
            ValidateStructuralMutation();
            auto* slot = RequireLiveSlot(entityId, "World::Remove");
            const auto* transition = GetOrCreateTransition(
                slot->Location, GetTypeId<T>(), nullptr);
            if (!transition)
            {
                return false;
            }

            MoveEntityToArchetype(entityId, slot->Location, *transition, nullptr);
            return true;
        }

        template<typename T, typename U>
        void Set(EntityId entityId, U&& value)
        {
            ValidateDirectMutation();
            auto* slot = RequireLiveSlot(entityId, "World::Set");
            using Component = std::remove_cvref_t<T>;
            static_assert(std::is_same_v<std::remove_cvref_t<U>, Component>,
                          "World::Set requires the value type to match the component type.");

            auto* archetype = slot->Location.ArchetypePtr;
            const auto column = archetype->FindColumnIndex(GetTypeId<Component>());
            if (column == kInvalidIndex)
            {
                throw std::out_of_range(ComponentFailureMessage<Component>(
                    "World::Set",
                    entityId));
            }

            if constexpr (std::is_empty_v<Component>)
            {
                auto* chunk = slot->Location.ChunkPtr;
                chunk->SetChangedTick(
                    column,
                    slot->Location.RowIndex,
                    m_currentChangeVersion);
                return;
            }

            auto* chunk = slot->Location.ChunkPtr;
            auto* component = static_cast<Component*>(
                chunk->ComponentPtr(column, slot->Location.RowIndex));
            if (!component)
            {
                throw std::out_of_range(ComponentFailureMessage<Component>(
                    "World::Set",
                    entityId,
                    "component storage is unavailable"));
            }

            const auto& info = archetype->ComponentAt(column);
            alignas(Component) std::byte replacementStorage[sizeof(Component)];
            auto replacementPayload = MakeTypedPayload<Component>(std::forward<U>(value));
            ConstructFromPayload(info, replacementStorage, replacementPayload);
            try
            {
                info.Destroy(component);
                info.RelocateConstruct(component, replacementStorage);
            }
            catch (...)
            {
                info.Destroy(replacementStorage);
                throw;
            }
            chunk->SetChangedTick(
                column,
                slot->Location.RowIndex,
                m_currentChangeVersion);
        }

        template<typename T>
        void MarkChanged(EntityId entityId)
        {
            ValidateDirectMutation();
            auto* slot = RequireLiveSlot(entityId, "World::MarkChanged");
            auto* archetype = slot->Location.ArchetypePtr;
            const auto column = archetype->ColumnIndexOf(GetTypeId<T>());
            auto* chunk = slot->Location.ChunkPtr;
            chunk->SetChangedTick(
                column,
                slot->Location.RowIndex,
                m_currentChangeVersion);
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
        struct EntityLocation
        {
            NGIN::UIntSize ArchetypeIndex {kInvalidIndex};
            NGIN::UIntSize ChunkIndex {kInvalidIndex};
            NGIN::UIntSize RowIndex {kInvalidIndex};
            Archetype*     ArchetypePtr {nullptr};
            Chunk*         ChunkPtr {nullptr};

            [[nodiscard]] bool IsValid() const noexcept
            {
                return ArchetypeIndex != kInvalidIndex &&
                       ChunkIndex != kInvalidIndex &&
                       RowIndex != kInvalidIndex &&
                       ArchetypePtr != nullptr &&
                       ChunkPtr != nullptr;
            }
        };

        struct EntitySlot
        {
            NGIN::UInt32   Generation {0};
            bool           Alive {false};
            EntityLocation Location {};
        };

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

        const ComponentInfo& RegisterComponent(const ComponentInfo& candidate)
        {
            if (const auto* existing = m_componentRegistry.GetPtr(candidate.id))
            {
                ValidateComponentMetadata(*existing, candidate);
                return *existing;
            }
            m_componentRegistry.Insert(candidate.id, candidate);
            return *m_componentRegistry.GetPtr(candidate.id);
        }

        template<typename T>
        const ComponentInfo& RegisterComponent()
        {
            return RegisterComponent(DescribeComponent<T>());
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
        [[nodiscard]] static ComponentPayload MakePayload(T&& value) noexcept
        {
            return ComponentPayload {
                .id = GetTypeId<std::remove_cvref_t<T>>(),
                .Data = std::addressof(value),
                .MoveConstruct = std::is_rvalue_reference_v<T&&>,
            };
        }

        template<typename T, typename U>
        [[nodiscard]] static ComponentPayload MakeTypedPayload(U&& value) noexcept
        {
            using Component = std::remove_cvref_t<T>;
            static_assert(std::is_same_v<std::remove_cvref_t<U>, Component>,
                          "World::Add/Set currently require the value type to match the component type exactly.");
            return MakePayload(std::forward<U>(value));
        }

        template<typename... Cs>
        static ArchetypeSignature BuildSignature()
        {
            static_assert(detail::UniqueComponentsV<Cs...>,
                          "An archetype signature cannot contain duplicate component types.");
            NGIN::Containers::Vector<TypeId> types;
            types.Reserve(sizeof...(Cs));
            (types.EmplaceBack(GetTypeId<Cs>()), ...);
            return ArchetypeSignature::FromUnordered(std::move(types));
        }

        template<typename... Components>
        [[nodiscard]] NGIN::UIntSize GetOrCreateArchetypeFor()
        {
            static const ArchetypeSignature signature =
                BuildSignature<Components...>();
            if (const auto* existing = m_archIndex.GetPtr(signature))
            {
                return *existing;
            }
            (RegisterComponent<Components>(), ...);
            return GetOrCreateArchetypeIndex(signature);
        }

        [[nodiscard]] EntityId SpawnWithPayloads(
            std::span<const ComponentPayload> payloads,
            NGIN::UIntSize archetypeIndex)
        {
            const auto entityId = m_entities.Create();
            if (IsNull(entityId))
            {
                throw std::overflow_error("World entity capacity is exhausted.");
            }

            ArchetypeRowAddress rowAddress {};
            try
            {
                EnsureEntitySlot(entityId);
                rowAddress = InsertEntityIntoArchetype(entityId, archetypeIndex, payloads);
            }
            catch (...)
            {
                m_entities.Destroy(entityId);
                throw;
            }

            auto& slot              = m_slots[GetEntityIndex(entityId)];
            slot.Generation         = GetEntityGeneration(entityId);
            slot.Alive              = true;
            slot.Location.ArchetypeIndex = archetypeIndex;
            slot.Location.ChunkIndex     = rowAddress.ChunkIndex;
            slot.Location.RowIndex       = rowAddress.RowIndex;
            slot.Location.ArchetypePtr   = m_archetypes[archetypeIndex].Get();
            slot.Location.ChunkPtr       =
                slot.Location.ArchetypePtr->GetChunk(rowAddress.ChunkIndex);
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
            return slot.Alive &&
                           slot.Generation == GetEntityGeneration(entityId) &&
                           slot.Location.ArchetypePtr != nullptr &&
                           slot.Location.ChunkPtr != nullptr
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

        [[nodiscard]] static const ComponentPayload* FindPayload(
            std::span<const ComponentPayload> payloads,
            TypeId typeId) noexcept
        {
            for (const auto& payload : payloads)
            {
                if (payload.id == typeId)
                {
                    return &payload;
                }
            }
            return nullptr;
        }

        void ConstructFromPayload(const ComponentInfo& info, void* destination, const ComponentPayload& payload)
        {
            if (info.IsEmpty)
            {
                return;
            }

            if (info.IsPOD)
            {
                std::memcpy(destination, payload.Data, info.Size);
                return;
            }

            if (payload.MoveConstruct)
            {
                if (info.MoveConstruct && info.IsNothrowMoveConstructible)
                {
                    info.MoveConstruct(destination, const_cast<void*>(payload.Data));
                    return;
                }
                if (info.CopyConstruct)
                {
                    info.CopyConstruct(destination, payload.Data);
                    return;
                }
                if (info.MoveConstruct)
                {
                    info.MoveConstruct(destination, const_cast<void*>(payload.Data));
                    return;
                }
                throw std::invalid_argument(
                    "Component is neither move-constructible nor copy-constructible.");
            }
            if (!info.CopyConstruct)
            {
                throw std::invalid_argument("Component is not copy-constructible.");
            }
            info.CopyConstruct(destination, payload.Data);
        }

        [[nodiscard]] ArchetypeRowAddress InsertEntityIntoArchetype(EntityId entityId,
                                                                    NGIN::UIntSize archetypeIndex,
                                                                    std::span<const ComponentPayload> payloads)
        {
            auto* archetype = m_archetypes[archetypeIndex].Get();
            return archetype->EmplaceRow(entityId,
                                         [&](Chunk& chunk,
                                             NGIN::UIntSize,
                                             NGIN::UIntSize row,
                                             NGIN::UIntSize columnIndex,
                                             const ComponentInfo& info) {
                const auto* payload = FindPayload(payloads, info.id);
                if (info.IsEmpty)
                {
                    chunk.SetAddedTick(columnIndex, row, m_currentChangeVersion);
                    chunk.SetChangedTick(columnIndex, row, 0);
                    return;
                }
                if (!payload)
                {
                    throw std::invalid_argument("Missing payload for archetype column.");
                }
                ConstructFromPayload(info, chunk.ComponentPtr(columnIndex, row), *payload);
                chunk.SetAddedTick(columnIndex, row, m_currentChangeVersion);
                chunk.SetChangedTick(columnIndex, row, 0);
            });
        }

        struct TransitionKey
        {
            NGIN::UIntSize SourceArchetype {0};
            TypeId         Component {0};

            [[nodiscard]] bool operator==(const TransitionKey&) const noexcept = default;
        };

        struct TransitionKeyHash
        {
            [[nodiscard]] std::size_t operator()(const TransitionKey& key) const noexcept
            {
                auto hash = static_cast<std::size_t>(key.Component);
                hash ^= static_cast<std::size_t>(key.SourceArchetype) +
                        0x9e3779b97f4a7c15ULL + (hash << 6U) + (hash >> 2U);
                return hash;
            }
        };

        struct TransitionPlan
        {
            NGIN::UIntSize DestinationIndex;
            Archetype* Destination;
            const ComponentInfo* AddedComponent;
            NGIN::Containers::Vector<NGIN::UIntSize> DestinationColumnOrder;
            NGIN::Containers::Vector<NGIN::UIntSize> SourceColumnByDestination;
            NGIN::Containers::Vector<NGIN::UIntSize> RelocatedSourceColumns;
        };

        [[nodiscard]] const TransitionPlan* GetOrCreateTransition(
            const EntityLocation& sourceLocation,
            TypeId component,
            const ComponentInfo* addedComponent)
        {
            // A component can only be added or removed from a given signature.
            const TransitionKey key {sourceLocation.ArchetypeIndex, component};
            if (const auto* found = m_transitionPlans.GetPtr(key))
            {
                const auto* plan = found->Get();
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

            const bool add = addedComponent != nullptr;
            const auto& source = *sourceLocation.ArchetypePtr;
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
            auto plan = NGIN::Memory::MakeScoped<TransitionPlan>(
                MakeTransitionPlan(source, destinationIndex, addedComponent));
            const auto* result = plan.Get();
            m_transitionPlans.Insert(key, std::move(plan));
            return result;
        }

        void MoveEntityToArchetype(
            EntityId entityId,
            EntityLocation sourceLocation,
            const TransitionPlan& transition,
            const ComponentPayload* payload)
        {
            auto* sourceArchetype = sourceLocation.ArchetypePtr;
            auto* destinationArchetype = transition.Destination;
            auto* sourceChunk = sourceLocation.ChunkPtr;

            const auto destinationAddress = destinationArchetype->EmplaceRowInOrder(
                entityId,
                transition.DestinationColumnOrder,
                [&](Chunk& destinationChunk,
                    NGIN::UIntSize,
                    NGIN::UIntSize destinationRow,
                    NGIN::UIntSize destinationColumn,
                    const ComponentInfo& destinationInfo) {
                    const auto sourceColumn =
                        transition.SourceColumnByDestination[destinationColumn];
                    if (sourceColumn != kInvalidIndex)
                    {
                        if (!destinationInfo.IsEmpty)
                        {
                            auto* destinationPtr = destinationChunk.ComponentPtr(destinationColumn, destinationRow);
                            auto* sourcePtr = sourceChunk->ComponentPtr(sourceColumn, sourceLocation.RowIndex);
                            if (destinationInfo.IsPOD)
                            {
                                std::memcpy(
                                    destinationPtr,
                                    sourcePtr,
                                    destinationInfo.Size);
                            }
                            else if (destinationInfo.CopyConstruct)
                            {
                                destinationInfo.CopyConstruct(destinationPtr, sourcePtr);
                            }
                            else
                            {
                                destinationInfo.RelocateConstruct(destinationPtr, sourcePtr);
                            }
                        }

                        destinationChunk.SetAddedTick(destinationColumn,
                                                      destinationRow,
                                                      sourceChunk->AddedTick(sourceColumn, sourceLocation.RowIndex));
                        destinationChunk.SetChangedTick(destinationColumn,
                                                        destinationRow,
                                                        sourceChunk->ChangedTick(sourceColumn, sourceLocation.RowIndex));
                        return;
                    }

                    if (!payload)
                    {
                        throw std::invalid_argument("Missing payload for migrated component.");
                    }
                    ConstructFromPayload(destinationInfo,
                                         destinationChunk.ComponentPtr(destinationColumn, destinationRow),
                                         *payload);
                    destinationChunk.SetAddedTick(
                        destinationColumn,
                        destinationRow,
                        m_currentChangeVersion);
                    destinationChunk.SetChangedTick(destinationColumn, destinationRow, 0);
                }
            );

            m_slots[GetEntityIndex(entityId)].Location = EntityLocation {
                .ArchetypeIndex = transition.DestinationIndex,
                .ChunkIndex = destinationAddress.ChunkIndex,
                .RowIndex = destinationAddress.RowIndex,
                .ArchetypePtr = destinationArchetype,
                .ChunkPtr = destinationArchetype->GetChunk(destinationAddress.ChunkIndex),
            };

            sourceArchetype->RemoveRowAfterRelocation(
                sourceLocation.ChunkIndex,
                sourceLocation.RowIndex,
                transition.RelocatedSourceColumns,
                [&](EntityId movedEntity, NGIN::UIntSize chunkIndex, NGIN::UIntSize rowIndex) {
                auto& movedSlot = m_slots[GetEntityIndex(movedEntity)];
                if (movedEntity == entityId)
                {
                    return;
                }
                movedSlot.Location.ChunkIndex = chunkIndex;
                movedSlot.Location.RowIndex   = rowIndex;
            });
        }

        [[nodiscard]] TransitionPlan MakeTransitionPlan(
            const Archetype& source,
            NGIN::UIntSize destinationIndex,
            const ComponentInfo* addedComponent)
        {
            auto* destination = m_archetypes[destinationIndex].Get();
            TransitionPlan plan {
                .DestinationIndex = destinationIndex,
                .Destination = destination,
                .AddedComponent = addedComponent,
                .DestinationColumnOrder = {},
                .SourceColumnByDestination = {},
                .RelocatedSourceColumns = {},
            };
            plan.DestinationColumnOrder.Reserve(destination->ComponentCount());
            plan.SourceColumnByDestination.Reserve(destination->ComponentCount());
            for (NGIN::UIntSize column = 0;
                 column < destination->ComponentCount();
                 ++column)
            {
                plan.SourceColumnByDestination.EmplaceBack(
                    source.FindColumnIndex(destination->ComponentAt(column).id));
            }
            // Complete all potentially throwing construction before consuming
            // existing components whose ownership must be relocated.
            for (int relocationPass = 0; relocationPass < 2; ++relocationPass)
            {
                for (NGIN::UIntSize destinationColumn = 0;
                     destinationColumn < destination->ComponentCount();
                     ++destinationColumn)
                {
                    const auto& info = destination->ComponentAt(destinationColumn);
                    const auto sourceColumn =
                        plan.SourceColumnByDestination[destinationColumn];
                    const bool consumesSource =
                        sourceColumn != kInvalidIndex &&
                        !info.IsEmpty &&
                        !info.CopyConstruct;
                    if (consumesSource == (relocationPass != 0))
                    {
                        plan.DestinationColumnOrder.EmplaceBack(destinationColumn);
                    }
                    if (relocationPass == 1 && consumesSource)
                    {
                        plan.RelocatedSourceColumns.EmplaceBack(sourceColumn);
                    }
                }
            }
            return plan;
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
        EntityAllocator                                              m_entities;
        NGIN::Containers::Vector<EntitySlot>                         m_slots;
        NGIN::Containers::Vector<NGIN::Memory::Scoped<Archetype>>    m_archetypes;
        NGIN::Containers::FlatHashMap<ArchetypeSignature, UIntSize>  m_archIndex;
        NGIN::Containers::FlatHashMap<TypeId, ComponentInfo>         m_componentRegistry;
        NGIN::Containers::FlatHashMap<
            TransitionKey, NGIN::Memory::Scoped<TransitionPlan>, TransitionKeyHash>
                                                                    m_transitionPlans;
        NGIN::UInt64                                                 m_currentChangeVersion {1};
        NGIN::UInt64                                                 m_previousChangeVersion {0};
        NGIN::UInt64                                                 m_schemaGeneration {1};
        NGIN::UIntSize                                               m_iterationDepth {0};
        std::atomic<NGIN::UIntSize>                                  m_parallelIterationDepth {0};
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
