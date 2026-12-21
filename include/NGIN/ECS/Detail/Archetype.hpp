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
#include <memory>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace NGIN::ECS
{
    inline constexpr NGIN::UIntSize kDefaultChunkBytes = 64 * 1024;
    inline constexpr NGIN::UIntSize kInvalidIndex      = (std::numeric_limits<NGIN::UIntSize>::max)();

    namespace detail
    {
        [[nodiscard]] inline constexpr bool TickIsAfter(NGIN::UInt64 tick,
                                                         NGIN::UInt64 baseline) noexcept
        {
            const auto distance = tick - baseline;
            return distance != 0 && distance < (NGIN::UInt64 {1} << 63);
        }

        struct TrackedFilter
        {
            TypeId Type;
            bool   Changed;
            bool operator==(const TrackedFilter&) const = default;
        };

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
            m_entities = std::make_unique<EntityId[]>(capacity);
            try
            {
                // One allocation holds both contiguous tick arrays for all columns.
                // Uniform columns use their summary until the first distinct tick.
                if (components.Size())
                {
                    m_tickBytes = CheckedMultiply(CheckedMultiply(2 * sizeof(NGIN::UInt64), capacity),
                                                  components.Size());
                    m_ticks = static_cast<NGIN::UInt64*>(
                        m_memory.Allocate(m_memory.Context, m_tickBytes, alignof(NGIN::UInt64)));
                    if (!m_ticks)
                    {
                        throw std::bad_alloc();
                    }
                }
                for (NGIN::UIntSize index = 0; index < components.Size(); ++index)
                {
                    auto& column = m_columns.EmplaceBack();
                    column.Info = components[index];
                    m_needsDestruction |= !column.Info.IsPOD && !column.Info.IsEmpty;
                    column.AddedTicks = m_ticks + 2 * index * capacity;
                    column.ChangedTicks = column.AddedTicks + capacity;
                    if (!column.Info.IsEmpty)
                    {
                        const auto componentBytes = CheckedMultiply(column.Info.Size, capacity);
                        column.Data = m_memory.Allocate(m_memory.Context, componentBytes, column.Info.Align);
                        if (!column.Data)
                        {
                            throw std::bad_alloc();
                        }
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
                const auto& column = m_columns[index];
                bytes += (2 * sizeof(NGIN::UInt64) + column.Added.BytesPerRow() +
                          column.Changed.BytesPerRow()) * m_capacity;
                if (!m_columns[index].Info.IsEmpty)
                {
                    bytes += m_columns[index].Info.Size * m_capacity;
                }
            }
            return bytes;
        }

        [[nodiscard]] EntityId EntityAt(NGIN::UIntSize row) const noexcept { return m_entities[row]; }
        [[nodiscard]] const EntityId* Entities() const noexcept { return m_entities.get(); }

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
            return m_columns[columnIndex].AddedAt(row);
        }

        [[nodiscard]] NGIN::UInt64 ChangedTick(NGIN::UIntSize columnIndex, NGIN::UIntSize row) const noexcept
        {
            return m_columns[columnIndex].ChangedAt(row);
        }

        [[nodiscard]] const NGIN::UInt64* AddedTickData(NGIN::UIntSize columnIndex) const noexcept
        {
            const auto& column = m_columns[columnIndex];
            column.MaterializeAdded(m_count);
            return column.AddedTicks;
        }

        [[nodiscard]] const NGIN::UInt64* ChangedTickData(NGIN::UIntSize columnIndex) const noexcept
        {
            const auto& column = m_columns[columnIndex];
            column.MaterializeChanged(m_count);
            return column.ChangedTicks;
        }

    private:
        friend class Archetype;

        // Allocate a finer clock only for scheduled filters, before dispatch.
        void TrackFilter(detail::TrackedFilter filter, bool wide)
        {
            const auto index = FindColumnIndex(filter.Type);
            if (index == kInvalidIndex)
            {
                return;
            }
            auto& column = m_columns[index];
            auto& versions = filter.Changed ? column.Changed : column.Added;
            if (!versions.Sequence)
            {
                auto low = std::make_unique_for_overwrite<NGIN::UInt32[]>(m_capacity);
                if (wide)
                {
                    versions.High = std::make_unique_for_overwrite<NGIN::UInt32[]>(m_capacity);
                }
                versions.Sequence = std::move(low);
            }
            else if (wide)
            {
                versions.Widen(m_capacity);
            }
            // Registration can be retried after another chunk failed to allocate.
            // Rebuild from the current rows, including any intervening migrations.
            versions.LatestSequence = 0;
            for (NGIN::UIntSize row = 0; row < m_count; ++row)
            {
                const auto initial = !filter.Changed || column.ChangedAt(row) != 0 ? 1U : 0U;
                versions.Store(row, initial);
                versions.LatestSequence |= initial;
            }
        }

    public:
        template<bool Changed>
        [[nodiscard]] bool MayMatch(NGIN::UIntSize index, NGIN::UInt64 baseline,
                                    bool scheduled) const noexcept
        {
            const auto& versions = Changed ? m_columns[index].Changed : m_columns[index].Added;
            return detail::TickIsAfter(scheduled ? versions.LatestSequence : versions.Latest, baseline);
        }

        template<bool Changed>
        [[nodiscard]] NGIN::UInt64 FilterTick(NGIN::UIntSize index, NGIN::UIntSize row,
                                              bool scheduled) const noexcept
        {
            const auto& column = m_columns[index];
            if (scheduled)
            {
                return (Changed ? column.Changed : column.Added).Load(row);
            }
            return Changed ? column.ChangedAt(row) : column.AddedAt(row);
        }

        // Find the matching prefix without checking the clock representation
        // inside the common compact-sequence scan.
        template<bool Changed>
        [[nodiscard]] NGIN::UIntSize MatchingPrefix(NGIN::UIntSize index, NGIN::UIntSize count,
                                                    NGIN::UInt64 baseline, bool scheduled) const noexcept
        {
            const auto& column = m_columns[index];
            const auto& versions = Changed ? column.Changed : column.Added;
            if (scheduled && !versions.High)
            {
                // Compact sequences are widened before the first carry.
                const auto* begin = versions.Sequence.get();
                const auto* end = std::find_if(begin, begin + count,
                    [baseline](NGIN::UInt32 tick) { return tick <= baseline; });
                return static_cast<NGIN::UIntSize>(end - begin);
            }
            if (!scheduled && !(Changed ? column.DenseChanged : column.DenseAdded))
            {
                return detail::TickIsAfter(versions.Latest, baseline) ? count : 0;
            }
            NGIN::UIntSize row = 0;
            while (row < count && detail::TickIsAfter(FilterTick<Changed>(index, row, scheduled), baseline))
            {
                ++row;
            }
            return row;
        }

        void InitializeRowTicks(NGIN::UIntSize index, NGIN::UIntSize row,
                                NGIN::UInt64 tick, NGIN::UInt64 sequence) noexcept
        {
            auto& column = m_columns[index];
            column.AppendTicks(row, 1, tick);
            column.Added.Latest = tick;
            if (column.Added.Sequence) [[unlikely]]
            {
                column.Added.Store(row, sequence);
                column.Added.LatestSequence = sequence;
            }
            if (column.Changed.Sequence) [[unlikely]]
            {
                column.Changed.Store(row, 0);
            }
        }

        void InitializeTicks(NGIN::UIntSize index, NGIN::UIntSize row, NGIN::UIntSize count,
                             NGIN::UInt64 tick, NGIN::UInt64 sequence) noexcept
        {
            auto& column = m_columns[index];
            column.AppendTicks(row, count, tick);
            column.Added.Record(row, count, tick, sequence);
            if (column.Changed.Sequence)
            {
                column.Changed.Fill(row, count, 0);
            }
        }

        void SetChangedTick(NGIN::UIntSize columnIndex, NGIN::UIntSize row,
                            NGIN::UInt64 tick, NGIN::UInt64 sequence) noexcept
        {
            PrepareWrite(columnIndex);
            SetPreparedChangedTick(columnIndex, row, tick, sequence);
        }

        void PrepareWrite(NGIN::UIntSize index) noexcept
        {
            m_columns[index].MaterializeChanged(m_count);
        }

        void SetPreparedChangedTick(NGIN::UIntSize columnIndex, NGIN::UIntSize row,
                                    NGIN::UInt64 tick, NGIN::UInt64 sequence) noexcept
        {
            auto& column = m_columns[columnIndex];
            column.ChangedTicks[row] = tick;
            column.Changed.Latest = tick;
            if (column.Changed.Sequence) [[unlikely]]
            {
                column.Changed.Store(row, sequence);
                column.Changed.LatestSequence = sequence;
            }
        }

        void SetChangedTickRange(NGIN::UIntSize columnIndex, NGIN::UIntSize firstRow,
                                 NGIN::UIntSize count, NGIN::UInt64 tick,
                                 NGIN::UInt64 sequence) noexcept
        {
            auto& column = m_columns[columnIndex];
            column.MaterializeChanged(m_count);
            std::fill_n(column.ChangedTicks + firstRow, count, tick);
            column.Changed.Record(firstRow, count, tick, sequence);
        }

        [[nodiscard]] NGIN::UIntSize BeginRow(EntityId entityId)
        {
            if (!HasRoom())
            {
                throw std::out_of_range("Chunk is full.");
            }
            const auto row = m_count;
            m_entities[row] = entityId;
            ++m_count;
            return row;
        }

        void AppendEntities(std::span<const EntityId> entities) noexcept
        {
            std::copy(entities.begin(), entities.end(), m_entities.get() + m_count);
            m_count += entities.size();
        }

        void DiscardLastRow() noexcept
        {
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

        // A transition consumes the source row. Fill its hole while the
        // source column and its version pointers are still in hand.
        template<bool Adding>
        [[nodiscard]] EntityId RelocateRowTo(
            NGIN::UIntSize row, Chunk& destination, NGIN::UIntSize destinationRow,
            NGIN::UIntSize changedColumn) noexcept
        {
            const auto last = m_count - 1;
            const auto retained = Adding ? m_columns.Size() : destination.m_columns.Size();
            for (NGIN::UIntSize index = 0; index < retained; ++index)
            {
                const auto shifted = index + static_cast<NGIN::UIntSize>(index >= changedColumn);
                auto& source = m_columns[Adding ? index : shifted];
                auto& output = destination.m_columns[Adding ? shifted : index];
                if (!source.Info.IsEmpty)
                {
                    source.Info.Migrate(output.Data, destinationRow, source.Data, row, last);
                }
                const auto added = source.AddedAt(row);
                const auto changed = source.ChangedAt(row);
                output.AppendTicks(destinationRow, 1, added, changed);
                output.Added.Import(source.Added, row, destinationRow, last, added);
                output.Changed.Import(source.Changed, row, destinationRow, last, changed);
                if (row != last)
                {
                    source.MoveTicks(last, row);
                }
            }
            if constexpr (!Adding)
            {
                DestroyElement(changedColumn, row);
                if (row != last)
                {
                    FillHole(m_columns[changedColumn], last, row);
                }
            }
            return FinishRemoval(row, last);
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

        // Called after destruction. Migration fills the same hole in its own loop.
        [[nodiscard]] EntityId FillVacatedRow(NGIN::UIntSize row) noexcept
        {
            const auto last = m_count - 1;
            if (row != last)
            {
                for (auto& column : m_columns)
                {
                    FillHole(column, last, row);
                }
            }
            return FinishRemoval(row, last);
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
            m_count = 0;
        }

    private:
        struct Versions
        {
            NGIN::UInt64 Latest {0};
            NGIN::UInt64 LatestSequence {0};
            std::unique_ptr<NGIN::UInt32[]> Sequence;
            std::unique_ptr<NGIN::UInt32[]> High;

            [[nodiscard]] NGIN::UIntSize BytesPerRow() const noexcept
            {
                return (bool(Sequence) + bool(High)) * sizeof(NGIN::UInt32);
            }

            // Before the first 32-bit carry, all existing high words are zero.
            // Prepare them outside the no-throw mutation and relocation paths.
            void Widen(NGIN::UIntSize capacity)
            {
                if (Sequence && !High)
                {
                    High = std::make_unique<NGIN::UInt32[]>(capacity);
                }
            }

            [[nodiscard]] NGIN::UInt64 Load(NGIN::UIntSize row) const noexcept
            {
                const NGIN::UInt64 low = Sequence[row];
                return High ? low | (NGIN::UInt64 {High[row]} << 32) : low;
            }

            void Store(NGIN::UIntSize row, NGIN::UInt64 sequence) noexcept
            {
                Sequence[row] = static_cast<NGIN::UInt32>(sequence);
                if (High) [[unlikely]]
                {
                    High[row] = static_cast<NGIN::UInt32>(sequence >> 32);
                }
            }

            void Fill(NGIN::UIntSize row, NGIN::UIntSize count, NGIN::UInt64 sequence) noexcept
            {
                std::fill_n(Sequence.get() + row, count, static_cast<NGIN::UInt32>(sequence));
                if (High) [[unlikely]]
                {
                    std::fill_n(High.get() + row, count, static_cast<NGIN::UInt32>(sequence >> 32));
                }
            }

            void Record(NGIN::UIntSize row, NGIN::UIntSize count, NGIN::UInt64 tick,
                        NGIN::UInt64 sequence) noexcept
            {
                Latest = tick;
                if (Sequence) [[unlikely]]
                {
                    Fill(row, count, sequence);
                    LatestSequence = sequence;
                }
            }

            // Migration can bring older values into a newer chunk. Removal
            // may leave an overestimate, which only costs an extra row scan.
            void Import(Versions& source, NGIN::UIntSize from, NGIN::UIntSize to,
                        NGIN::UIntSize last, NGIN::UInt64 tick) noexcept
            {
                if (detail::TickIsAfter(tick, Latest))
                {
                    Latest = tick;
                }
                // A failed filter registration can leave only one chunk tracked.
                if (Sequence) [[unlikely]]
                {
                    const auto sequence = source.Sequence ? source.Load(from) : 0;
                    Store(to, sequence);
                    if (detail::TickIsAfter(sequence, LatestSequence))
                    {
                        LatestSequence = sequence;
                    }
                }
                if (from != last)
                {
                    source.SwapRemove(last, from);
                }
            }

            void SwapRemove(NGIN::UIntSize from, NGIN::UIntSize to) noexcept
            {
                if (Sequence) [[unlikely]]
                {
                    Sequence[to] = Sequence[from];
                    if (High) [[unlikely]]
                    {
                        High[to] = High[from];
                    }
                }
            }
        };

        struct Column
        {
            ComponentInfo  Info {};
            void*          Data {nullptr};
            NGIN::UInt64*  AddedTicks {nullptr};
            NGIN::UInt64*  ChangedTicks {nullptr};
            Versions       Added;
            Versions       Changed;

            // The common value lives in Latest until rows diverge. Keep the
            // two clocks independent so a write never touches addition data.
            mutable bool DenseAdded {false};
            mutable bool DenseChanged {false};

            [[nodiscard]] NGIN::UInt64 AddedAt(NGIN::UIntSize row) const noexcept
            {
                return DenseAdded ? AddedTicks[row] : Added.Latest;
            }

            [[nodiscard]] NGIN::UInt64 ChangedAt(NGIN::UIntSize row) const noexcept
            {
                return DenseChanged ? ChangedTicks[row] : Changed.Latest;
            }

            void MaterializeAdded(NGIN::UIntSize count) const noexcept
            {
                if (!DenseAdded) [[unlikely]]
                {
                    std::fill_n(AddedTicks, count, Added.Latest);
                    DenseAdded = true;
                }
            }

            void MaterializeChanged(NGIN::UIntSize count) const noexcept
            {
                if (!DenseChanged) [[unlikely]]
                {
                    std::fill_n(ChangedTicks, count, Changed.Latest);
                    DenseChanged = true;
                }
            }

            void AppendTicks(NGIN::UIntSize row, NGIN::UIntSize count, NGIN::UInt64 added,
                             NGIN::UInt64 changed = 0) noexcept
            {
                if (row == 0)
                {
                    DenseAdded = false;
                    DenseChanged = false;
                    Added.Latest = added;
                    Changed.Latest = changed;
                    return;
                }
                if (DenseAdded || Added.Latest != added)
                {
                    MaterializeAdded(row);
                    std::fill_n(AddedTicks + row, count, added);
                }
                if (DenseChanged || Changed.Latest != changed)
                {
                    MaterializeChanged(row);
                    std::fill_n(ChangedTicks + row, count, changed);
                }
            }

            void MoveTicks(NGIN::UIntSize from, NGIN::UIntSize to) noexcept
            {
                if (DenseAdded)
                {
                    AddedTicks[to] = AddedTicks[from];
                }
                if (DenseChanged)
                {
                    ChangedTicks[to] = ChangedTicks[from];
                }
            }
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

        static void FillHole(Column& column, NGIN::UIntSize last, NGIN::UIntSize row) noexcept
        {
            if (!column.Info.IsEmpty)
            {
                auto* data = static_cast<std::byte*>(column.Data);
                column.Info.RelocateConstruct(data + row * column.Info.Size,
                                              data + last * column.Info.Size);
            }
            column.MoveTicks(last, row);
            column.Added.SwapRemove(last, row);
            column.Changed.SwapRemove(last, row);
        }

        [[nodiscard]] EntityId FinishRemoval(NGIN::UIntSize row, NGIN::UIntSize last) noexcept
        {
            EntityId moved;
            if (row != last)
            {
                moved = m_entities[last];
                m_entities[row] = moved;
            }
            DiscardLastRow();
            return moved;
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

        void ReleaseColumns() noexcept
        {
            for (auto& column : m_columns)
            {
                if (column.Data)
                {
                    m_memory.Deallocate(m_memory.Context, column.Data,
                                        column.Info.Size * m_capacity, column.Info.Align);
                }
            }
            if (m_ticks)
            {
                m_memory.Deallocate(m_memory.Context, m_ticks, m_tickBytes, alignof(NGIN::UInt64));
            }
        }

    private:
        Archetype*                             m_owner {nullptr};
        NGIN::UIntSize                         m_index {kInvalidIndex};
        detail::ChunkMemoryResource            m_memory {};
        NGIN::UInt64*                          m_ticks {nullptr};
        NGIN::UIntSize                         m_tickBytes {0};
        NGIN::Containers::Vector<Column>       m_columns;
        std::unique_ptr<EntityId[]>            m_entities;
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
            // Stay on the current chunk until it fills. Enter the allocation
            // path only for growth or first use of a reserved chunk.
            if (m_nextChunkWithRoom < m_chunks.Size())
            {
                auto* chunk = m_chunks[m_nextChunkWithRoom].Get();
                if (chunk->Count() != 0 && chunk->HasRoom()) [[likely]]
                {
                    return {chunk, chunk->BeginRow(entityId)};
                }
            }
            auto* chunk = EnsureChunkWithRoom();
            return {chunk, chunk->BeginRow(entityId)};
        }

        void AfterRemoval(Chunk& chunk) noexcept
        {
            const auto chunkIndex = chunk.Index();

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

        void TrackFilter(detail::TrackedFilter filter)
        {
            if (!HasComponent(filter.Type))
            {
                return;
            }
            for (auto& chunk : m_chunks)
            {
                if (chunk->Count())
                {
                    chunk->TrackFilter(filter, m_wideSequences);
                }
            }
            if (std::find(m_filters.begin(), m_filters.end(), filter) == m_filters.end())
            {
                m_filters.EmplaceBack(filter);
            }
        }

        void AppendChunk(NGIN::UIntSize capacity)
        {
            auto chunk = NGIN::Memory::MakeScoped<Chunk>(m_components, capacity);
            chunk->m_owner = this;
            chunk->m_index = m_chunks.Size();
            m_chunks.EmplaceBack(std::move(chunk));
        }

        void WidenSequences()
        {
            for (auto& chunk : m_chunks)
            {
                for (auto& column : chunk->m_columns)
                {
                    column.Added.Widen(chunk->Capacity());
                    column.Changed.Widen(chunk->Capacity());
                }
            }
            m_wideSequences = true;
        }

        // Reserving an archetype does not allocate per-system sequences.
        // Allocate before publishing the first live row (including bulk spawn).
        Chunk* PrepareChunk(Chunk* chunk)
        {
            if (chunk->Count() == 0)
            {
                for (const auto& filter : m_filters)
                {
                    chunk->TrackFilter(filter, m_wideSequences);
                }
            }
            return chunk;
        }

        [[nodiscard]] Chunk* EnsureChunkWithRoom()
        {
            while (m_nextChunkWithRoom < m_chunks.Size())
            {
                auto* chunk = m_chunks[m_nextChunkWithRoom].Get();
                if (chunk->HasRoom())
                {
                    return PrepareChunk(chunk);
                }
                ++m_nextChunkWithRoom;
            }
            AppendChunk(ComputeCapacityForChunkBytes(kDefaultChunkBytes));
            return PrepareChunk(m_chunks[m_nextChunkWithRoom].Get());
        }

    private:
        const detail::SpawnLayout*                              m_validatedLayout {nullptr};
        TypeId                                                  m_lastTransitionType {0};
        const detail::TransitionPlan*                           m_lastTransition {nullptr};
        NGIN::Containers::Vector<detail::TrackedFilter>          m_filters;
        ArchetypeSignature                                      m_signature;
        NGIN::Containers::Vector<ComponentInfo>                 m_components;
        NGIN::Containers::Vector<NGIN::Memory::Scoped<Chunk>>   m_chunks;
        NGIN::UIntSize                                          m_reservedChunkFloor {0};
        NGIN::UIntSize                                          m_nextChunkWithRoom {0};
        bool                                                    m_wideSequences {false};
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
