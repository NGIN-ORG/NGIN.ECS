#pragma once

#include <NGIN/Primitives.hpp>
#include <NGIN/Containers/Vector.hpp>
#include <NGIN/Hashing/FNV.hpp>
#include <NGIN/Memory/SystemAllocator.hpp>
#include <NGIN/Memory/SmartPointers.hpp>
#include <NGIN/ECS/Entity.hpp>
#include <NGIN/ECS/TypeRegistry.hpp>

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace NGIN::ECS
{
    inline constexpr NGIN::UIntSize kDefaultChunkBytes = 64 * 1024;
    inline constexpr NGIN::UIntSize kInvalidIndex      = (std::numeric_limits<NGIN::UIntSize>::max)();

    namespace detail
    {
        struct ChunkMemoryResource
        {
            using AllocateFn = void* (*)(void*, NGIN::UIntSize, NGIN::UIntSize) noexcept;
            using DeallocateFn = void (*)(void*, void*, NGIN::UIntSize, NGIN::UIntSize) noexcept;

            void*        Context {nullptr};
            AllocateFn   Allocate {nullptr};
            DeallocateFn Deallocate {nullptr};

            [[nodiscard]] static ChunkMemoryResource System() noexcept
            {
                return ChunkMemoryResource {
                    .Context = nullptr,
                    .Allocate = [](void*, NGIN::UIntSize size, NGIN::UIntSize alignment) noexcept {
                        NGIN::Memory::SystemAllocator allocator;
                        return allocator.Allocate(size, alignment);
                    },
                    .Deallocate = [](void*,
                                     void* pointer,
                                     NGIN::UIntSize size,
                                     NGIN::UIntSize alignment) noexcept {
                        NGIN::Memory::SystemAllocator allocator;
                        allocator.Deallocate(pointer, size, alignment);
                    },
                };
            }
        };
    }

    struct ArchetypeSignature
    {
        NGIN::Containers::Vector<TypeId> Types;
        NGIN::UInt64                     Hash {0};

        [[nodiscard]] bool operator==(const ArchetypeSignature& other) const noexcept
        {
            if (Hash != other.Hash || Types.Size() != other.Types.Size())
            {
                return false;
            }
            for (NGIN::UIntSize i = 0; i < Types.Size(); ++i)
            {
                if (Types[i] != other.Types[i])
                {
                    return false;
                }
            }
            return true;
        }

        [[nodiscard]] static ArchetypeSignature FromUnordered(NGIN::Containers::Vector<TypeId> values)
        {
            if (values.Size() < 2)
            {
                return FromOrdered(std::move(values));
            }
            std::sort(values.begin(), values.end());
            auto last    = std::unique(values.begin(), values.end());
            auto newSize = static_cast<NGIN::UIntSize>(last - values.begin());
            while (values.Size() > newSize)
            {
                values.PopBack();
            }

            return FromOrdered(std::move(values));
        }

        [[nodiscard]] static ArchetypeSignature FromOrdered(
            NGIN::Containers::Vector<TypeId> values)
        {
            NGIN::UInt64 hash = 1469598103934665603ULL;
            for (const auto typeId : values)
            {
                const auto componentHash = NGIN::Hashing::FNV1a64(
                    reinterpret_cast<const char*>(&typeId),
                    sizeof(TypeId)
                );
                hash ^= componentHash + 0x9e3779b97f4a7c15ULL + (hash << 6) + (hash >> 2);
            }

            ArchetypeSignature signature {};
            signature.Types = std::move(values);
            signature.Hash  = hash;
            return signature;
        }
    };

    class Archetype;
    class Chunk;

    struct ArchetypeRowAddress
    {
        Chunk*         ChunkPtr {nullptr};
        NGIN::UIntSize RowIndex {kInvalidIndex};
    };

    class Chunk
    {
    public:
        explicit Chunk(
            const NGIN::Containers::Vector<ComponentInfo>& components,
            NGIN::UIntSize capacity,
            detail::ChunkMemoryResource memory = detail::ChunkMemoryResource::System())
            : m_memory(memory), m_capacity(capacity)
        {
            if (capacity == 0)
            {
                throw std::invalid_argument("ECS chunk capacity must be greater than zero.");
            }
            if (!m_memory.Allocate || !m_memory.Deallocate)
            {
                throw std::invalid_argument(
                    "ECS chunk memory resource requires allocate and deallocate callbacks.");
            }

            (void)CheckedMultiply(sizeof(EntityId), capacity);
            m_columns.Reserve(components.Size());
            m_entities.Reserve(capacity);
            try
            {
                for (NGIN::UIntSize columnIndex = 0; columnIndex < components.Size(); ++columnIndex)
                {
                    Column column {};
                    column.Info = components[columnIndex];
                    m_needsDestruction |= !column.Info.IsPOD && !column.Info.IsEmpty;
                    try
                    {
                        const auto tickBytes = CheckedMultiply(sizeof(NGIN::UInt64), capacity);
                        if (!column.Info.IsEmpty)
                        {
                            const auto componentBytes = CheckedMultiply(column.Info.Size, capacity);
                            column.Data = m_memory.Allocate(
                                m_memory.Context,
                                componentBytes,
                                column.Info.Align);
                            if (!column.Data)
                            {
                                throw std::bad_alloc();
                            }
                        }

                        column.AddedTicks = static_cast<NGIN::UInt64*>(
                            m_memory.Allocate(
                                m_memory.Context,
                                tickBytes,
                                alignof(NGIN::UInt64))
                        );
                        column.ChangedTicks = static_cast<NGIN::UInt64*>(
                            m_memory.Allocate(
                                m_memory.Context,
                                tickBytes,
                                alignof(NGIN::UInt64))
                        );
                        if (!column.AddedTicks || !column.ChangedTicks)
                        {
                            throw std::bad_alloc();
                        }

                        std::memset(column.AddedTicks, 0, tickBytes);
                        std::memset(column.ChangedTicks, 0, tickBytes);
                        m_columns.EmplaceBack(column);
                    }
                    catch (...)
                    {
                        ReleaseColumn(column);
                        throw;
                    }
                }
            }
            catch (...)
            {
                ReleaseColumns();
                throw;
            }
        }

        Chunk(const Chunk&)            = delete;
        Chunk& operator=(const Chunk&) = delete;
        Chunk(Chunk&&)                 = delete;
        Chunk& operator=(Chunk&&)      = delete;

        ~Chunk()
        {
            Reset();
            ReleaseColumns();
        }

        [[nodiscard]] Archetype* Owner() const noexcept { return m_owner; }
        [[nodiscard]] NGIN::UIntSize Index() const noexcept { return m_index; }

        [[nodiscard]] NGIN::UIntSize Capacity() const noexcept { return m_capacity; }
        [[nodiscard]] NGIN::UIntSize Count() const noexcept { return m_count; }
        [[nodiscard]] bool HasRoom() const noexcept { return m_count < m_capacity; }
        [[nodiscard]] NGIN::UIntSize AllocatedBytes() const noexcept
        {
            NGIN::UIntSize bytes = sizeof(EntityId) * m_capacity;
            for (NGIN::UIntSize index = 0; index < m_columns.Size(); ++index)
            {
                bytes += 2 * sizeof(NGIN::UInt64) * m_capacity;
                if (!m_columns[index].Info.IsEmpty)
                {
                    bytes += m_columns[index].Info.Size * m_capacity;
                }
            }
            return bytes;
        }

        [[nodiscard]] EntityId EntityAt(NGIN::UIntSize row) const noexcept { return m_entities[row]; }
        [[nodiscard]] const EntityId* Entities() const noexcept { return m_entities.data(); }

        [[nodiscard]] bool HasColumn(NGIN::UIntSize columnIndex) const noexcept
        {
            return columnIndex < m_columns.Size();
        }

        [[nodiscard]] const ComponentInfo& ColumnInfo(NGIN::UIntSize columnIndex) const noexcept
        {
            return m_columns[columnIndex].Info;
        }

        [[nodiscard]] NGIN::UIntSize FindColumnIndex(TypeId typeId) const noexcept
        {
            for (NGIN::UIntSize index = 0; index < m_columns.Size(); ++index)
            {
                if (m_columns[index].Info.id == typeId)
                {
                    return index;
                }
            }
            return kInvalidIndex;
        }

        // A typed lookup already knows the stride and that the column has data.
        template<typename T>
        [[nodiscard]] T* ComponentAt(NGIN::UIntSize columnIndex, NGIN::UIntSize row) noexcept
        {
            static_assert(!std::is_empty_v<T>);
            auto* data = static_cast<std::byte*>(m_columns[columnIndex].Data);
            return reinterpret_cast<T*>(data + row * sizeof(T));
        }

        [[nodiscard]] void* ComponentPtr(NGIN::UIntSize columnIndex, NGIN::UIntSize row) noexcept
        {
            auto& column = m_columns[columnIndex];
            if (column.Info.IsEmpty)
            {
                return nullptr;
            }
            return static_cast<std::byte*>(column.Data) + (row * column.Info.Size);
        }

        [[nodiscard]] const void* ComponentPtr(NGIN::UIntSize columnIndex, NGIN::UIntSize row) const noexcept
        {
            const auto& column = m_columns[columnIndex];
            if (column.Info.IsEmpty)
            {
                return nullptr;
            }
            return static_cast<const std::byte*>(column.Data) + (row * column.Info.Size);
        }

        [[nodiscard]] NGIN::UInt64 AddedTick(NGIN::UIntSize columnIndex, NGIN::UIntSize row) const noexcept
        {
            return m_columns[columnIndex].AddedTicks[row];
        }

        [[nodiscard]] NGIN::UInt64 ChangedTick(NGIN::UIntSize columnIndex, NGIN::UIntSize row) const noexcept
        {
            return m_columns[columnIndex].ChangedTicks[row];
        }

        [[nodiscard]] const NGIN::UInt64* AddedTickData(NGIN::UIntSize columnIndex) const noexcept
        {
            return m_columns[columnIndex].AddedTicks;
        }

        [[nodiscard]] const NGIN::UInt64* ChangedTickData(NGIN::UIntSize columnIndex) const noexcept
        {
            return m_columns[columnIndex].ChangedTicks;
        }

        void SetAddedTick(NGIN::UIntSize columnIndex, NGIN::UIntSize row, NGIN::UInt64 tick) noexcept
        {
            m_columns[columnIndex].AddedTicks[row] = tick;
        }

        void SetChangedTick(NGIN::UIntSize columnIndex, NGIN::UIntSize row, NGIN::UInt64 tick) noexcept
        {
            m_columns[columnIndex].ChangedTicks[row] = tick;
        }

        void SetChangedTickRange(
            NGIN::UIntSize columnIndex,
            NGIN::UIntSize firstRow,
            NGIN::UIntSize count,
            NGIN::UInt64 tick) noexcept
        {
            auto* ticks = m_columns[columnIndex].ChangedTicks + firstRow;
            std::fill_n(ticks, count, tick);
        }

        [[nodiscard]] NGIN::UIntSize BeginRow(EntityId entityId)
        {
            if (!HasRoom())
            {
                throw std::out_of_range("Chunk is full.");
            }
            const auto row = m_count;
            m_entities.EmplaceBack(entityId);
            ++m_count;
            return row;
        }

        void DiscardLastRow() noexcept
        {
            m_entities.PopBack();
            --m_count;
        }

        void RollbackNewRowInOrder(
            NGIN::UIntSize row,
            const NGIN::Containers::Vector<NGIN::UIntSize>& columnOrder,
            NGIN::UIntSize constructedCount) noexcept
        {
            while (constructedCount > 0)
            {
                --constructedCount;
                DestroyElement(columnOrder[constructedCount], row);
            }
            DiscardLastRow();
        }

        // The signatures are sorted and differ by exactly one column. The
        // added value has already been constructed, so relocation cannot fail.
        void RelocateRowTo(
            NGIN::UIntSize row,
            Chunk& destination,
            NGIN::UIntSize destinationRow,
            NGIN::UIntSize addedColumn,
            NGIN::UIntSize removedColumn) noexcept
        {
            NGIN::UIntSize target = 0;
            for (NGIN::UIntSize index = 0; index < m_columns.Size(); ++index)
            {
                if (index == removedColumn)
                {
                    DestroyElement(index, row);
                    continue;
                }
                if (target == addedColumn)
                {
                    ++target;
                }
                auto& source = m_columns[index];
                auto& output = destination.m_columns[target++];
                if (!source.Info.IsEmpty)
                {
                    source.Info.RelocateConstruct(
                        static_cast<std::byte*>(output.Data) + destinationRow * source.Info.Size,
                        static_cast<std::byte*>(source.Data) + row * source.Info.Size);
                }
                output.AddedTicks[destinationRow] = source.AddedTicks[row];
                output.ChangedTicks[destinationRow] = source.ChangedTicks[row];
            }
        }

        void DestroyRow(NGIN::UIntSize row) noexcept
        {
            if (!m_needsDestruction)
            {
                return;
            }
            for (NGIN::UIntSize columnIndex = 0; columnIndex < m_columns.Size(); ++columnIndex)
            {
                DestroyElement(columnIndex, row);
            }
        }

        // Called only once the old row has been destroyed or relocated.
        [[nodiscard]] EntityId FillVacatedRow(NGIN::UIntSize row) noexcept
        {
            const auto lastRow = m_count - 1;
            EntityId moved;
            if (row != lastRow)
            {
                moved = m_entities[lastRow];
                for (NGIN::UIntSize columnIndex = 0; columnIndex < m_columns.Size(); ++columnIndex)
                {
                    MoveElement(columnIndex, lastRow, row);
                    m_columns[columnIndex].AddedTicks[row]   = m_columns[columnIndex].AddedTicks[lastRow];
                    m_columns[columnIndex].ChangedTicks[row] = m_columns[columnIndex].ChangedTicks[lastRow];
                }
                m_entities[row] = moved;
            }
            DiscardLastRow();
            return moved;
        }

        void Reset() noexcept
        {
            if (m_needsDestruction)
            {
                for (NGIN::UIntSize row = 0; row < m_count; ++row)
                {
                    DestroyRow(row);
                }
            }
            m_entities.Clear();
            m_count = 0;
        }

    private:
        struct Column
        {
            ComponentInfo  Info {};
            void*          Data {nullptr};
            NGIN::UInt64*  AddedTicks {nullptr};
            NGIN::UInt64*  ChangedTicks {nullptr};
        };

        void DestroyElement(NGIN::UIntSize columnIndex, NGIN::UIntSize row) noexcept
        {
            auto& column = m_columns[columnIndex];
            if (column.Info.IsEmpty || column.Info.IsPOD || !column.Info.Destroy || row >= m_count)
            {
                return;
            }
            column.Info.Destroy(ComponentPtr(columnIndex, row));
        }

        void MoveElement(NGIN::UIntSize columnIndex,
                         NGIN::UIntSize sourceRow,
                         NGIN::UIntSize destinationRow) noexcept
        {
            auto& column = m_columns[columnIndex];
            if (column.Info.IsEmpty)
            {
                return;
            }

            auto* data = static_cast<std::byte*>(column.Data);
            column.Info.RelocateConstruct(
                data + destinationRow * column.Info.Size,
                data + sourceRow * column.Info.Size);
        }

        [[nodiscard]] static NGIN::UIntSize CheckedMultiply(NGIN::UIntSize left,
                                                             NGIN::UIntSize right)
        {
            if (right != 0 && left > (std::numeric_limits<NGIN::UIntSize>::max)() / right)
            {
                throw std::bad_array_new_length();
            }
            return left * right;
        }

        void ReleaseColumn(Column& column) noexcept
        {
            if (column.Data)
            {
                m_memory.Deallocate(m_memory.Context,
                                    column.Data,
                                    column.Info.Size * m_capacity,
                                    column.Info.Align);
                column.Data = nullptr;
            }
            if (column.AddedTicks)
            {
                m_memory.Deallocate(m_memory.Context,
                                    column.AddedTicks,
                                    sizeof(NGIN::UInt64) * m_capacity,
                                    alignof(NGIN::UInt64));
                column.AddedTicks = nullptr;
            }
            if (column.ChangedTicks)
            {
                m_memory.Deallocate(m_memory.Context,
                                    column.ChangedTicks,
                                    sizeof(NGIN::UInt64) * m_capacity,
                                    alignof(NGIN::UInt64));
                column.ChangedTicks = nullptr;
            }
        }

        void ReleaseColumns() noexcept
        {
            for (NGIN::UIntSize columnIndex = 0; columnIndex < m_columns.Size(); ++columnIndex)
            {
                ReleaseColumn(m_columns[columnIndex]);
            }
            m_columns.Clear();
        }

    private:
        friend class Archetype;
        Archetype*                             m_owner {nullptr};
        NGIN::UIntSize                         m_index {kInvalidIndex};
        detail::ChunkMemoryResource            m_memory {};
        NGIN::Containers::Vector<Column>       m_columns;
        NGIN::Containers::Vector<EntityId>     m_entities;
        NGIN::UIntSize                         m_count {0};
        NGIN::UIntSize                         m_capacity {0};
        bool                                   m_needsDestruction {false};
    };

    namespace detail
    {
        struct SpawnLayout;
        struct TransitionPlan;
    }

    class Archetype
    {
    public:
        explicit Archetype(ArchetypeSignature signature, NGIN::Containers::Vector<ComponentInfo> components)
            : m_signature(std::move(signature)), m_components(std::move(components))
        {
        }

        Archetype(const Archetype&)            = delete;
        Archetype& operator=(const Archetype&) = delete;
        Archetype(Archetype&&)                 = delete;
        Archetype& operator=(Archetype&&)      = delete;

        [[nodiscard]] const ArchetypeSignature& Signature() const noexcept { return m_signature; }
        [[nodiscard]] NGIN::UIntSize ComponentCount() const noexcept { return m_components.Size(); }
        [[nodiscard]] const ComponentInfo& ComponentAt(NGIN::UIntSize index) const noexcept { return m_components[index]; }
        [[nodiscard]] NGIN::UIntSize ChunkCount() const noexcept { return m_chunks.Size(); }
        [[nodiscard]] NGIN::UIntSize AllocatedBytes() const noexcept
        {
            NGIN::UIntSize bytes = 0;
            for (NGIN::UIntSize index = 0; index < m_chunks.Size(); ++index)
            {
                bytes += m_chunks[index]->AllocatedBytes();
            }
            return bytes;
        }

        [[nodiscard]] Chunk* GetChunk(NGIN::UIntSize index) const noexcept
        {
            return index < m_chunks.Size() ? m_chunks[index].Get() : nullptr;
        }

        [[nodiscard]] bool HasComponent(TypeId typeId) const noexcept
        {
            return FindColumnIndex(typeId) != kInvalidIndex;
        }

        [[nodiscard]] NGIN::UIntSize FindColumnIndex(TypeId typeId) const noexcept
        {
            for (NGIN::UIntSize index = 0; index < m_components.Size(); ++index)
            {
                if (m_components[index].id == typeId)
                {
                    return index;
                }
            }
            return kInvalidIndex;
        }

        [[nodiscard]] NGIN::UIntSize ColumnIndexOf(TypeId typeId) const
        {
            const auto index = FindColumnIndex(typeId);
            if (index == kInvalidIndex)
            {
                throw std::out_of_range("Component is not present in archetype.");
            }
            return index;
        }

        [[nodiscard]] NGIN::UIntSize ComputeCapacityForChunkBytes(NGIN::UIntSize chunkBytes) const noexcept
        {
            NGIN::UIntSize rowBytes = sizeof(EntityId);
            for (NGIN::UIntSize index = 0; index < m_components.Size(); ++index)
            {
                constexpr auto tickBytes = 2 * sizeof(NGIN::UInt64);
                if (rowBytes > (std::numeric_limits<NGIN::UIntSize>::max)() - tickBytes)
                {
                    return 1;
                }
                rowBytes += tickBytes;
                if (!m_components[index].IsEmpty)
                {
                    if (rowBytes > (std::numeric_limits<NGIN::UIntSize>::max)() - m_components[index].Size)
                    {
                        return 1;
                    }
                    rowBytes += m_components[index].Size;
                }
            }
            if (rowBytes == 0)
            {
                return 1;
            }
            const auto capacity = chunkBytes / rowBytes;
            return capacity == 0 ? 1 : capacity;
        }

        void ReserveRows(NGIN::UIntSize rowCapacity)
        {
            if (rowCapacity == 0)
            {
                return;
            }
            const auto chunkCapacity =
                ComputeCapacityForChunkBytes(kDefaultChunkBytes);
            const auto requiredChunks =
                rowCapacity / chunkCapacity +
                static_cast<NGIN::UIntSize>(rowCapacity % chunkCapacity != 0);
            if (requiredChunks <= m_reservedChunkFloor)
            {
                return;
            }

            const auto previousSize = m_chunks.Size();
            const auto previousFloor = m_reservedChunkFloor;
            try
            {
                m_chunks.Reserve(requiredChunks);
                while (m_chunks.Size() < requiredChunks)
                {
                    AppendChunk(chunkCapacity);
                }
                m_reservedChunkFloor = requiredChunks;
            }
            catch (...)
            {
                while (m_chunks.Size() > previousSize)
                {
                    m_chunks.PopBack();
                }
                m_reservedChunkFloor = previousFloor;
                throw;
            }
        }

        [[nodiscard]] ArchetypeRowAddress BeginRow(EntityId entityId)
        {
            auto* chunk = EnsureChunkWithRoom();
            return {chunk, chunk->BeginRow(entityId)};
        }

        void RemoveVacatedRow(Chunk& chunk, NGIN::UIntSize rowIndex, auto&& onSwap)
        {
            const auto chunkIndex = chunk.Index();
            if (const auto moved = chunk.FillVacatedRow(rowIndex))
            {
                onSwap(moved, rowIndex);
            }

            // All chunks before the cursor are full. A removal can open an
            // earlier hole, or move a partially filled tail into that hole.
            if (chunkIndex < m_nextChunkWithRoom)
            {
                m_nextChunkWithRoom = chunkIndex;
            }
            if (chunk.Count() == 0 && m_chunks.Size() > m_reservedChunkFloor &&
                m_chunks.Size() > 1)
            {
                const auto last = m_chunks.Size() - 1;
                if (chunkIndex != last)
                {
                    m_chunks[chunkIndex] = std::move(m_chunks[last]);
                    m_chunks[chunkIndex]->m_index = chunkIndex;
                }
                m_chunks.PopBack();
            }
        }

    private:
        friend class World;

        void AppendChunk(NGIN::UIntSize capacity)
        {
            auto chunk = NGIN::Memory::MakeScoped<Chunk>(m_components, capacity);
            chunk->m_owner = this;
            chunk->m_index = m_chunks.Size();
            m_chunks.EmplaceBack(std::move(chunk));
        }

        [[nodiscard]] Chunk* EnsureChunkWithRoom()
        {
            while (m_nextChunkWithRoom < m_chunks.Size())
            {
                auto* chunk = m_chunks[m_nextChunkWithRoom].Get();
                if (chunk->HasRoom())
                {
                    return chunk;
                }
                ++m_nextChunkWithRoom;
            }
            AppendChunk(ComputeCapacityForChunkBytes(kDefaultChunkBytes));
            return m_chunks[m_nextChunkWithRoom].Get();
        }

    private:
        const detail::SpawnLayout*                              m_validatedLayout {nullptr};
        TypeId                                                  m_lastTransitionType {0};
        const detail::TransitionPlan*                           m_lastTransition {nullptr};
        ArchetypeSignature                                      m_signature;
        NGIN::Containers::Vector<ComponentInfo>                 m_components;
        NGIN::Containers::Vector<NGIN::Memory::Scoped<Chunk>>   m_chunks;
        NGIN::UIntSize                                          m_reservedChunkFloor {0};
        NGIN::UIntSize                                          m_nextChunkWithRoom {0};
    };
}

namespace std
{
    template<>
    struct hash<NGIN::ECS::ArchetypeSignature>
    {
        size_t operator()(const NGIN::ECS::ArchetypeSignature& signature) const noexcept
        {
            return static_cast<size_t>(signature.Hash);
        }
    };
}
