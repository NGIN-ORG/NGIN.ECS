#pragma once

#include <NGIN/ECS/Export.hpp>
#include <NGIN/ECS/Entity.hpp>
#include <NGIN/ECS/Detail/Archetype.hpp>
#include <NGIN/ECS/TypeRegistry.hpp>
#include <NGIN/Containers/HashMap.hpp>
#include <NGIN/Containers/Vector.hpp>

#include <atomic>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <unordered_map>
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

        [[nodiscard]] EntityId Spawn()
        {
            ValidateStructuralMutation();
            NGIN::Containers::Vector<ComponentPayload> payloads;
            return SpawnWithPayloads(payloads);
        }

        template<typename... Cs>
        [[nodiscard]] EntityId Spawn(Cs&&... components)
        {
            static_assert(detail::UniqueComponentsV<Cs...>,
                          "World::Spawn cannot contain duplicate component types.");
            ValidateStructuralMutation();
            NGIN::Containers::Vector<ComponentPayload> payloads;
            payloads.Reserve(sizeof...(Cs));
            (payloads.EmplaceBack(CapturePayload(std::forward<Cs>(components))), ...);
            return SpawnWithPayloads(payloads);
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

            NGIN::Containers::Vector<ComponentPayload> payloads;
            payloads.Reserve(sizeof...(Cs));
            (payloads.EmplaceBack(CapturePayload(components)), ...);
            const auto archetypeIndex =
                GetOrCreateArchetypeIndex(BuildSignatureFromPayloads(payloads));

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
            if (!IsAlive(entityId))
            {
                return;
            }

            const auto entityIndex = GetEntityIndex(entityId);
            auto&      slot        = m_slots[entityIndex];
            auto       location    = slot.Location;
            auto*      archetype   = m_archetypes[location.ArchetypeIndex].Get();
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
            slot.Generation = m_entities.GenerationAtIndex(entityIndex);
            slot.Alive      = false;
            slot.Location   = {};
        }

        [[nodiscard]] bool IsAlive(EntityId entityId) const noexcept
        {
            return m_entities.IsAlive(entityId);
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
            m_transitionPlans.clear();
            ++m_schemaGeneration;
        }

        template<typename T>
        [[nodiscard]] bool Has(EntityId entityId) const noexcept
        {
            if (!IsAlive(entityId))
            {
                return false;
            }

            const auto& slot = m_slots[GetEntityIndex(entityId)];
            if (!slot.Location.IsValid())
            {
                return false;
            }

            const auto* archetype = m_archetypes[slot.Location.ArchetypeIndex].Get();
            return archetype->HasComponent(GetTypeId<T>());
        }

        template<typename T>
        [[nodiscard]] const std::remove_cvref_t<T>* TryGet(EntityId entityId) const noexcept
        {
            using Component = std::remove_cvref_t<T>;
            if (!IsAlive(entityId))
            {
                return nullptr;
            }

            const auto& slot = m_slots[GetEntityIndex(entityId)];
            if (!slot.Location.IsValid())
            {
                return nullptr;
            }

            const auto* archetype = m_archetypes[slot.Location.ArchetypeIndex].Get();
            const auto  column    = archetype->FindColumnIndex(GetTypeId<T>());
            if (column == kInvalidIndex)
            {
                return nullptr;
            }

            if constexpr (std::is_empty_v<Component>)
            {
                static Component instance {};
                return &instance;
            }

            const auto* chunk = archetype->GetChunk(slot.Location.ChunkIndex);
            return static_cast<const Component*>(
                chunk->ComponentPtr(column, slot.Location.RowIndex));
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
                 m_parallelIterationDepth.load(std::memory_order_acquire) != 0) ||
                !IsAlive(entityId))
            {
                return nullptr;
            }

            const auto& slot = m_slots[GetEntityIndex(entityId)];
            if (!slot.Location.IsValid())
            {
                return nullptr;
            }

            auto* archetype = m_archetypes[slot.Location.ArchetypeIndex].Get();
            const auto column = archetype->FindColumnIndex(GetTypeId<T>());
            if (column == kInvalidIndex)
            {
                return nullptr;
            }

            auto* chunk = archetype->GetChunk(slot.Location.ChunkIndex);
            chunk->SetChangedTick(column, slot.Location.RowIndex, m_currentChangeVersion);
            return static_cast<Component*>(
                chunk->ComponentPtr(column, slot.Location.RowIndex));
        }

        template<typename T>
        [[nodiscard]] const std::remove_cvref_t<T>& Get(EntityId entityId) const
        {
            if (const auto* component = TryGet<T>(entityId))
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

        template<typename T, typename U>
        void Add(EntityId entityId, U&& value)
        {
            ValidateStructuralMutation();
            ValidateAlive(entityId, "World::Add");
            if (Has<T>(entityId))
            {
                throw std::invalid_argument(ComponentFailureMessage<T>(
                    "World::Add",
                    entityId,
                    "component already exists"));
            }

            NGIN::Containers::Vector<ComponentPayload> payloads;
            payloads.EmplaceBack(CaptureTypedPayload<T>(std::forward<U>(value)));
            MoveEntityToSignature(entityId, BuildSignatureWithAdded<T>(entityId), payloads);
        }

        template<typename T>
        [[nodiscard]] bool Remove(EntityId entityId)
        {
            ValidateStructuralMutation();
            ValidateAlive(entityId, "World::Remove");
            if (!Has<T>(entityId))
            {
                return false;
            }

            MoveEntityToSignature(entityId, BuildSignatureWithRemoved<T>(entityId), {});
            return true;
        }

        template<typename T, typename U>
        void Set(EntityId entityId, U&& value)
        {
            ValidateDirectMutation();
            ValidateAlive(entityId, "World::Set");
            using Component = std::remove_cvref_t<T>;
            static_assert(std::is_same_v<std::remove_cvref_t<U>, Component>,
                          "World::Set requires the value type to match the component type.");

            const auto& slot = m_slots[GetEntityIndex(entityId)];
            auto* archetype = m_archetypes[slot.Location.ArchetypeIndex].Get();
            const auto column = archetype->FindColumnIndex(GetTypeId<Component>());
            if (column == kInvalidIndex)
            {
                throw std::out_of_range(ComponentFailureMessage<Component>(
                    "World::Set",
                    entityId));
            }

            if constexpr (std::is_empty_v<Component>)
            {
                auto* chunk = archetype->GetChunk(slot.Location.ChunkIndex);
                chunk->SetChangedTick(
                    column,
                    slot.Location.RowIndex,
                    m_currentChangeVersion);
                return;
            }

            auto* chunk = archetype->GetChunk(slot.Location.ChunkIndex);
            auto* component = static_cast<Component*>(
                chunk->ComponentPtr(column, slot.Location.RowIndex));
            if (!component)
            {
                throw std::out_of_range(ComponentFailureMessage<Component>(
                    "World::Set",
                    entityId,
                    "component storage is unavailable"));
            }

            const auto& info = archetype->ComponentAt(column);
            alignas(Component) std::byte replacementStorage[sizeof(Component)];
            auto replacementPayload = CaptureTypedPayload<Component>(std::forward<U>(value));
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
                slot.Location.RowIndex,
                m_currentChangeVersion);
        }

        template<typename T>
        void MarkChanged(EntityId entityId)
        {
            ValidateDirectMutation();
            ValidateAlive(entityId, "World::MarkChanged");
            auto* archetype = m_archetypes[m_slots[GetEntityIndex(entityId)].Location.ArchetypeIndex].Get();
            const auto column = archetype->ColumnIndexOf(GetTypeId<T>());
            auto* chunk = archetype->GetChunk(m_slots[GetEntityIndex(entityId)].Location.ChunkIndex);
            chunk->SetChangedTick(
                column,
                m_slots[GetEntityIndex(entityId)].Location.RowIndex,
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

            [[nodiscard]] bool IsValid() const noexcept
            {
                return ArchetypeIndex != kInvalidIndex && ChunkIndex != kInvalidIndex && RowIndex != kInvalidIndex;
            }
        };

        struct EntitySlot
        {
            NGIN::UInt32   Generation {0};
            bool           Alive {false};
            EntityLocation Location {};
        };

        template<typename T>
        const ComponentInfo& RegisterComponent()
        {
            const auto typeId = GetTypeId<T>();
            if (const auto* existing = m_componentRegistry.GetPtr(typeId))
            {
                const auto candidate = DescribeComponent<T>();
                if (!detail::ComponentMetadataCompatible(*existing, candidate))
                {
                    throw std::logic_error(
                        "ECS component TypeId collision between '" +
                        std::string(existing->Name) + "' and '" +
                        std::string(candidate.Name) + "'.");
                }
                return *existing;
            }
            m_componentRegistry.Insert(typeId, DescribeComponent<T>());
            return *m_componentRegistry.GetPtr(typeId);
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
        [[nodiscard]] ComponentPayload CapturePayload(T&& value)
        {
            using Component = std::remove_cvref_t<T>;
            const auto& info = RegisterComponent<Component>();
            return ComponentPayload {
                .id = info.id,
                .Info = info,
                .Data = std::addressof(value),
                .MoveConstruct = std::is_rvalue_reference_v<T&&>,
            };
        }

        template<typename T, typename U>
        [[nodiscard]] ComponentPayload CaptureTypedPayload(U&& value)
        {
            using Component = std::remove_cvref_t<T>;
            static_assert(std::is_same_v<std::remove_cvref_t<U>, Component>,
                          "World::Add/Set currently require the value type to match the component type exactly.");
            return CapturePayload(std::forward<U>(value));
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

        [[nodiscard]] EntityId SpawnWithPayloads(
            const NGIN::Containers::Vector<ComponentPayload>& payloads)
        {
            return SpawnWithPayloads(
                payloads,
                GetOrCreateArchetypeIndex(
                    BuildSignatureFromPayloads(payloads)));
        }

        [[nodiscard]] EntityId SpawnWithPayloads(
            const NGIN::Containers::Vector<ComponentPayload>& payloads,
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
            return entityId;
        }

        [[nodiscard]] ArchetypeSignature BuildSignatureFromPayloads(const NGIN::Containers::Vector<ComponentPayload>& payloads)
        {
            NGIN::Containers::Vector<TypeId> types;
            types.Reserve(payloads.Size());
            for (NGIN::UIntSize index = 0; index < payloads.Size(); ++index)
            {
                types.EmplaceBack(payloads[index].id);
            }
            return ArchetypeSignature::FromUnordered(std::move(types));
        }

        void EnsureEntitySlot(EntityId entityId)
        {
            const auto entityIndex = GetEntityIndex(entityId);
            while (m_slots.Size() <= entityIndex)
            {
                m_slots.EmplaceBack();
            }
        }

        void ValidateAlive(EntityId entityId, std::string_view operation) const
        {
            if (!IsAlive(entityId))
            {
                throw std::out_of_range(
                    std::string(operation) +
                    " failed: entity " +
                    std::to_string(entityId.PackedValue()) +
                    " is stale or not alive.");
            }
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

        [[nodiscard]] const ComponentPayload* FindPayload(const NGIN::Containers::Vector<ComponentPayload>& payloads, TypeId typeId) const noexcept
        {
            for (NGIN::UIntSize index = 0; index < payloads.Size(); ++index)
            {
                if (payloads[index].id == typeId)
                {
                    return &payloads[index];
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
                                                                    const NGIN::Containers::Vector<ComponentPayload>& payloads)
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

        template<typename T>
        [[nodiscard]] ArchetypeSignature BuildSignatureWithAdded(EntityId entityId)
        {
            RegisterComponent<T>();
            auto types = m_archetypes[m_slots[GetEntityIndex(entityId)].Location.ArchetypeIndex]->Signature().Types;
            types.EmplaceBack(GetTypeId<T>());
            return ArchetypeSignature::FromUnordered(std::move(types));
        }

        template<typename T>
        [[nodiscard]] ArchetypeSignature BuildSignatureWithRemoved(EntityId entityId)
        {
            auto types = m_archetypes[m_slots[GetEntityIndex(entityId)].Location.ArchetypeIndex]->Signature().Types;
            const auto typeId = GetTypeId<T>();
            NGIN::Containers::Vector<TypeId> filtered;
            filtered.Reserve(types.Size());
            for (NGIN::UIntSize index = 0; index < types.Size(); ++index)
            {
                if (types[index] != typeId)
                {
                    filtered.EmplaceBack(types[index]);
                }
            }
            return ArchetypeSignature::FromUnordered(std::move(filtered));
        }

        void MoveEntityToSignature(EntityId entityId,
                                   const ArchetypeSignature& destinationSignature,
                                   const NGIN::Containers::Vector<ComponentPayload>& payloads)
        {
            const auto entityIndex        = GetEntityIndex(entityId);
            const auto sourceLocation     = m_slots[entityIndex].Location;
            const auto destinationIndex   = GetOrCreateArchetypeIndex(destinationSignature);
            auto*      sourceArchetype    = m_archetypes[sourceLocation.ArchetypeIndex].Get();
            auto*      destinationArchetype = m_archetypes[destinationIndex].Get();
            auto*      sourceChunk        = sourceArchetype->GetChunk(sourceLocation.ChunkIndex);
            const auto& transition = GetTransitionPlan(
                sourceLocation.ArchetypeIndex,
                destinationIndex);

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
                            auto* sourcePtr      = const_cast<void*>(sourceChunk->ComponentPtr(sourceColumn, sourceLocation.RowIndex));
                            if (destinationInfo.CopyConstruct)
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

                    const auto* payload = FindPayload(payloads, destinationInfo.id);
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

            m_slots[entityIndex].Location.ArchetypeIndex = destinationIndex;
            m_slots[entityIndex].Location.ChunkIndex     = destinationAddress.ChunkIndex;
            m_slots[entityIndex].Location.RowIndex       = destinationAddress.RowIndex;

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

        struct TransitionPlan
        {
            NGIN::Containers::Vector<NGIN::UIntSize> DestinationColumnOrder;
            NGIN::Containers::Vector<NGIN::UIntSize> SourceColumnByDestination;
            NGIN::Containers::Vector<NGIN::UIntSize> RelocatedSourceColumns;
        };

        [[nodiscard]] const TransitionPlan& GetTransitionPlan(
            NGIN::UIntSize sourceIndex,
            NGIN::UIntSize destinationIndex)
        {
            const auto key =
                (static_cast<NGIN::UInt64>(sourceIndex) << 32U) |
                static_cast<NGIN::UInt64>(destinationIndex);
            if (const auto found = m_transitionPlans.find(key);
                found != m_transitionPlans.end())
            {
                return found->second;
            }

            const auto* source = m_archetypes[sourceIndex].Get();
            const auto* destination = m_archetypes[destinationIndex].Get();
            TransitionPlan plan;
            plan.DestinationColumnOrder.Reserve(destination->ComponentCount());
            plan.SourceColumnByDestination.Reserve(destination->ComponentCount());
            for (NGIN::UIntSize column = 0;
                 column < destination->ComponentCount();
                 ++column)
            {
                plan.SourceColumnByDestination.EmplaceBack(
                    source->FindColumnIndex(destination->ComponentAt(column).id));
            }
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
            return m_transitionPlans.emplace(key, std::move(plan)).first->second;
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
        std::unordered_map<NGIN::UInt64, TransitionPlan>             m_transitionPlans;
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
