#pragma once

#include <NGIN/ECS/TypeRegistry.hpp>
#include <NGIN/ECS/World.hpp>

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace NGIN::ECS
{
    template<typename T>
    struct Read
    {
        static_assert(std::is_same_v<T, std::remove_cvref_t<T>>,
                      "Query component types must not have cv/ref qualifiers.");
        using Type = T;
    };

    template<typename T>
    struct Write
    {
        static_assert(std::is_same_v<T, std::remove_cvref_t<T>>,
                      "Query component types must not have cv/ref qualifiers.");
        static_assert(!std::is_empty_v<T>, "Tag components cannot be queried for mutable data.");
        using Type = T;
    };

    template<typename T>
    struct Optional
    {
        static_assert(std::is_same_v<T, std::remove_cvref_t<T>>,
                      "Query component types must not have cv/ref qualifiers.");
        using Type = T;
    };

    template<typename T>
    struct With
    {
        static_assert(std::is_same_v<T, std::remove_cvref_t<T>>,
                      "Query component types must not have cv/ref qualifiers.");
        using Type = T;
    };

    template<typename T>
    struct Without
    {
        static_assert(std::is_same_v<T, std::remove_cvref_t<T>>,
                      "Query component types must not have cv/ref qualifiers.");
        using Type = T;
    };

    template<typename T>
    struct Changed
    {
        static_assert(std::is_same_v<T, std::remove_cvref_t<T>>,
                      "Query component types must not have cv/ref qualifiers.");
        using Type = T;
    };

    template<typename T>
    struct Added
    {
        static_assert(std::is_same_v<T, std::remove_cvref_t<T>>,
                      "Query component types must not have cv/ref qualifiers.");
        using Type = T;
    };

    namespace detail
    {
        template<class Vec>
        inline void SortUnique(Vec& values)
        {
            std::sort(values.begin(), values.end());
            auto last = std::unique(values.begin(), values.end());
            const auto newSize = static_cast<NGIN::UIntSize>(last - values.begin());
            while (values.Size() > newSize)
            {
                values.PopBack();
            }
        }

        struct QueryTermMetadata
        {
            NGIN::Containers::Vector<TypeId> Required;
            NGIN::Containers::Vector<TypeId> Optional;
            NGIN::Containers::Vector<TypeId> With;
            NGIN::Containers::Vector<TypeId> Without;
            NGIN::Containers::Vector<TypeId> Reads;
            NGIN::Containers::Vector<TypeId> Writes;
            NGIN::Containers::Vector<TypeId> Changed;
            NGIN::Containers::Vector<TypeId> Added;
        };

        template<typename>
        inline constexpr bool IsQueryTermV = false;

        template<typename T>
        inline constexpr bool IsQueryTermV<Read<T>> = true;
        template<typename T>
        inline constexpr bool IsQueryTermV<Write<T>> = true;
        template<typename T>
        inline constexpr bool IsQueryTermV<Optional<T>> = true;
        template<typename T>
        inline constexpr bool IsQueryTermV<With<T>> = true;
        template<typename T>
        inline constexpr bool IsQueryTermV<Without<T>> = true;
        template<typename T>
        inline constexpr bool IsQueryTermV<Changed<T>> = true;
        template<typename T>
        inline constexpr bool IsQueryTermV<Added<T>> = true;

        template<typename T, typename Term>
        inline constexpr bool IsReadForV = false;
        template<typename T>
        inline constexpr bool IsReadForV<T, Read<T>> = true;

        template<typename T, typename Term>
        inline constexpr bool IsWriteForV = false;
        template<typename T>
        inline constexpr bool IsWriteForV<T, Write<T>> = true;

        template<typename T, typename Term>
        inline constexpr bool IsOptionalForV = false;
        template<typename T>
        inline constexpr bool IsOptionalForV<T, Optional<T>> = true;

        template<typename T, typename Term>
        inline constexpr bool IsWithForV = false;
        template<typename T>
        inline constexpr bool IsWithForV<T, With<T>> = true;

        template<typename T, typename Term>
        inline constexpr bool IsWithoutForV = false;
        template<typename T>
        inline constexpr bool IsWithoutForV<T, Without<T>> = true;

        template<typename T, typename Term>
        inline constexpr bool IsChangedForV = false;
        template<typename T>
        inline constexpr bool IsChangedForV<T, Changed<T>> = true;

        template<typename T, typename Term>
        inline constexpr bool IsAddedForV = false;
        template<typename T>
        inline constexpr bool IsAddedForV<T, Added<T>> = true;

        template<typename T, typename... Terms>
        inline constexpr NGIN::UIntSize ReadCountV =
            (NGIN::UIntSize {0} + ... + static_cast<NGIN::UIntSize>(IsReadForV<T, Terms>));
        template<typename T, typename... Terms>
        inline constexpr NGIN::UIntSize WriteCountV =
            (NGIN::UIntSize {0} + ... + static_cast<NGIN::UIntSize>(IsWriteForV<T, Terms>));
        template<typename T, typename... Terms>
        inline constexpr NGIN::UIntSize OptionalCountV =
            (NGIN::UIntSize {0} + ... + static_cast<NGIN::UIntSize>(IsOptionalForV<T, Terms>));
        template<typename T, typename... Terms>
        inline constexpr NGIN::UIntSize WithCountV =
            (NGIN::UIntSize {0} + ... + static_cast<NGIN::UIntSize>(IsWithForV<T, Terms>));
        template<typename T, typename... Terms>
        inline constexpr NGIN::UIntSize WithoutCountV =
            (NGIN::UIntSize {0} + ... + static_cast<NGIN::UIntSize>(IsWithoutForV<T, Terms>));
        template<typename T, typename... Terms>
        inline constexpr NGIN::UIntSize ChangedCountV =
            (NGIN::UIntSize {0} + ... + static_cast<NGIN::UIntSize>(IsChangedForV<T, Terms>));
        template<typename T, typename... Terms>
        inline constexpr NGIN::UIntSize AddedCountV =
            (NGIN::UIntSize {0} + ... + static_cast<NGIN::UIntSize>(IsAddedForV<T, Terms>));

        template<typename T, typename... Terms>
        inline constexpr bool HasReadV = ReadCountV<T, Terms...> == 1;
        template<typename T, typename... Terms>
        inline constexpr bool HasWriteV = WriteCountV<T, Terms...> == 1;
        template<typename T, typename... Terms>
        inline constexpr bool HasOptionalV = OptionalCountV<T, Terms...> == 1;

        template<typename T, typename... Terms>
        inline constexpr bool ComponentTermsValidV =
            ReadCountV<T, Terms...> <= 1 &&
            WriteCountV<T, Terms...> <= 1 &&
            OptionalCountV<T, Terms...> <= 1 &&
            WithCountV<T, Terms...> <= 1 &&
            WithoutCountV<T, Terms...> <= 1 &&
            ChangedCountV<T, Terms...> <= 1 &&
            AddedCountV<T, Terms...> <= 1 &&
            (ReadCountV<T, Terms...> + WriteCountV<T, Terms...> +
             OptionalCountV<T, Terms...> <= 1) &&
            !(WithCountV<T, Terms...> != 0 && WithoutCountV<T, Terms...> != 0) &&
            !(OptionalCountV<T, Terms...> != 0 &&
              (WithCountV<T, Terms...> != 0 ||
               ChangedCountV<T, Terms...> != 0 ||
               AddedCountV<T, Terms...> != 0)) &&
            !(WithCountV<T, Terms...> != 0 &&
              (ReadCountV<T, Terms...> != 0 ||
               WriteCountV<T, Terms...> != 0 ||
               ChangedCountV<T, Terms...> != 0 ||
               AddedCountV<T, Terms...> != 0)) &&
            !(WithoutCountV<T, Terms...> != 0 &&
              (ReadCountV<T, Terms...> != 0 ||
               WriteCountV<T, Terms...> != 0 ||
               ChangedCountV<T, Terms...> != 0 ||
               AddedCountV<T, Terms...> != 0));

        template<typename... Terms>
        inline constexpr bool QueryTermsValidV =
            (IsQueryTermV<Terms> && ...) &&
            (ComponentTermsValidV<typename Terms::Type, Terms...> && ...);

        template<typename Term>
        struct TermMetadataCollector;

        template<typename T>
        struct TermMetadataCollector<Read<T>>
        {
            static void Collect(QueryTermMetadata& metadata)
            {
                metadata.Required.EmplaceBack(GetTypeId<T>());
                metadata.Reads.EmplaceBack(GetTypeId<T>());
            }
        };

        template<typename T>
        struct TermMetadataCollector<Write<T>>
        {
            static void Collect(QueryTermMetadata& metadata)
            {
                metadata.Required.EmplaceBack(GetTypeId<T>());
                metadata.Writes.EmplaceBack(GetTypeId<T>());
            }
        };

        template<typename T>
        struct TermMetadataCollector<Optional<T>>
        {
            static void Collect(QueryTermMetadata& metadata)
            {
                metadata.Optional.EmplaceBack(GetTypeId<T>());
                metadata.Reads.EmplaceBack(GetTypeId<T>());
            }
        };

        template<typename T>
        struct TermMetadataCollector<With<T>>
        {
            static void Collect(QueryTermMetadata& metadata)
            {
                metadata.With.EmplaceBack(GetTypeId<T>());
            }
        };

        template<typename T>
        struct TermMetadataCollector<Without<T>>
        {
            static void Collect(QueryTermMetadata& metadata)
            {
                metadata.Without.EmplaceBack(GetTypeId<T>());
            }
        };

        template<typename T>
        struct TermMetadataCollector<Changed<T>>
        {
            static void Collect(QueryTermMetadata& metadata)
            {
                metadata.Required.EmplaceBack(GetTypeId<T>());
                metadata.Changed.EmplaceBack(GetTypeId<T>());
            }
        };

        template<typename T>
        struct TermMetadataCollector<Added<T>>
        {
            static void Collect(QueryTermMetadata& metadata)
            {
                metadata.Required.EmplaceBack(GetTypeId<T>());
                metadata.Added.EmplaceBack(GetTypeId<T>());
            }
        };

        template<typename... Terms>
        [[nodiscard]] inline QueryTermMetadata BuildQueryMetadata()
        {
            static_assert(QueryTermsValidV<Terms...>,
                          "Query contains duplicate or contradictory terms.");
            QueryTermMetadata metadata {};
            (TermMetadataCollector<Terms>::Collect(metadata), ...);
            SortUnique(metadata.Required);
            SortUnique(metadata.Optional);
            SortUnique(metadata.With);
            SortUnique(metadata.Without);
            SortUnique(metadata.Reads);
            SortUnique(metadata.Writes);
            SortUnique(metadata.Changed);
            SortUnique(metadata.Added);
            return metadata;
        }

        template<typename T>
        [[nodiscard]] inline const T* EmptyComponentInstance() noexcept
        {
            static const T instance {};
            return &instance;
        }

        [[nodiscard]] inline constexpr bool TickIsAfter(NGIN::UInt64 tick,
                                                         NGIN::UInt64 baseline) noexcept
        {
            const auto distance = tick - baseline;
            return distance != 0 && distance < (NGIN::UInt64 {1} << 63);
        }
    }

    template<typename... Terms>
    class ChunkView;

    template<typename... Terms>
    class RowView
    {
    public:
        RowView(const RowView&) = delete;
        RowView& operator=(const RowView&) = delete;
        RowView(RowView&&) noexcept = default;
        RowView& operator=(RowView&&) noexcept = default;

        [[nodiscard]] EntityId Entity() const noexcept
        {
            return m_chunkView->EntityAt(m_logicalIndex);
        }

        template<typename T>
            requires(detail::HasReadV<std::remove_cvref_t<T>, Terms...> ||
                     detail::HasWriteV<std::remove_cvref_t<T>, Terms...>)
        [[nodiscard]] decltype(auto) Get() const
        {
            return m_chunkView->template Get<T>(m_logicalIndex);
        }

        template<typename T>
            requires detail::HasOptionalV<std::remove_cvref_t<T>, Terms...>
        [[nodiscard]] const std::remove_cvref_t<T>* TryGet() const
        {
            return m_chunkView->template TryGet<T>(m_logicalIndex);
        }

        template<typename T>
            requires detail::HasWriteV<std::remove_cvref_t<T>, Terms...>
        void MarkChanged() const
        {
            m_chunkView->template MarkChanged<T>(m_logicalIndex);
        }

    private:
        RowView(const ChunkView<Terms...>* chunkView, NGIN::UIntSize logicalIndex) noexcept
            : m_chunkView(chunkView), m_logicalIndex(logicalIndex)
        {
        }

        const ChunkView<Terms...>* m_chunkView {nullptr};
        NGIN::UIntSize             m_logicalIndex {0};

        friend class ChunkView<Terms...>;
    };

    template<typename... Terms>
    class ChunkView
    {
    public:
        ChunkView(const ChunkView&) = delete;
        ChunkView& operator=(const ChunkView&) = delete;
        ChunkView(ChunkView&&) noexcept = default;
        ChunkView& operator=(ChunkView&&) noexcept = default;

        [[nodiscard]] NGIN::UIntSize Count() const noexcept
        {
            return m_rows ? m_rows->Size() : 0;
        }

        [[nodiscard]] RowView<Terms...> Row(NGIN::UIntSize logicalIndex) const
        {
            if (logicalIndex >= Count())
            {
                throw std::out_of_range("Query row index is out of range.");
            }
            return RowView<Terms...>(this, logicalIndex);
        }

        [[nodiscard]] EntityId EntityAt(NGIN::UIntSize logicalIndex) const noexcept
        {
            return m_chunk->EntityAt(PhysicalRow(logicalIndex));
        }

        template<typename T>
        [[nodiscard]] bool Has() const noexcept
        {
            return m_archetype->HasComponent(GetTypeId<std::remove_cvref_t<T>>());
        }

        template<typename T>
            requires(detail::HasReadV<std::remove_cvref_t<T>, Terms...> ||
                     detail::HasWriteV<std::remove_cvref_t<T>, Terms...>)
        [[nodiscard]] decltype(auto) Get(NGIN::UIntSize logicalIndex) const
        {
            using Component = std::remove_cvref_t<T>;
            const auto columnIndex = m_archetype->ColumnIndexOf(GetTypeId<Component>());
            const auto physicalRow = PhysicalRow(logicalIndex);
            if constexpr (detail::HasWriteV<Component, Terms...>)
            {
                m_chunk->SetChangedTick(columnIndex, physicalRow, m_markTick);
                return *static_cast<Component*>(
                    m_chunk->ComponentPtr(columnIndex, physicalRow));
            }
            else
            {
                if constexpr (std::is_empty_v<Component>)
                {
                    return *detail::EmptyComponentInstance<Component>();
                }
                else
                {
                    return *static_cast<const Component*>(
                        m_chunk->ComponentPtr(columnIndex, physicalRow));
                }
            }
        }

        template<typename T>
            requires detail::HasOptionalV<std::remove_cvref_t<T>, Terms...>
        [[nodiscard]] const std::remove_cvref_t<T>* TryGet(NGIN::UIntSize logicalIndex) const
        {
            using Component = std::remove_cvref_t<T>;
            const auto columnIndex = m_archetype->FindColumnIndex(GetTypeId<Component>());
            if (columnIndex == kInvalidIndex)
            {
                return nullptr;
            }
            if constexpr (std::is_empty_v<Component>)
            {
                return detail::EmptyComponentInstance<Component>();
            }
            else
            {
                return static_cast<const Component*>(
                    m_chunk->ComponentPtr(columnIndex, PhysicalRow(logicalIndex)));
            }
        }

        template<typename T>
            requires detail::HasWriteV<std::remove_cvref_t<T>, Terms...>
        void MarkChanged(NGIN::UIntSize logicalIndex) const
        {
            using Component = std::remove_cvref_t<T>;
            const auto columnIndex = m_archetype->ColumnIndexOf(GetTypeId<Component>());
            m_chunk->SetChangedTick(columnIndex, PhysicalRow(logicalIndex), m_markTick);
        }

    private:
        ChunkView(Archetype* archetype,
                  Chunk* chunk,
                  const NGIN::Containers::Vector<NGIN::UIntSize>* rows,
                  NGIN::UInt64 markTick) noexcept
            : m_archetype(archetype), m_chunk(chunk), m_rows(rows), m_markTick(markTick)
        {
        }

        [[nodiscard]] NGIN::UIntSize PhysicalRow(NGIN::UIntSize logicalIndex) const noexcept
        {
            return (*m_rows)[logicalIndex];
        }

        Archetype*                                      m_archetype {nullptr};
        Chunk*                                          m_chunk {nullptr};
        const NGIN::Containers::Vector<NGIN::UIntSize>* m_rows {nullptr};
        NGIN::UInt64                                    m_markTick {0};

        template<typename...>
        friend class Query;
    };

    template<typename... Terms>
    class Query
    {
    public:
        static_assert(detail::QueryTermsValidV<Terms...>,
                      "Query contains duplicate or contradictory terms.");

        static inline constexpr NGIN::UInt64 kAutoSinceTick =
            (std::numeric_limits<NGIN::UInt64>::max)();

        explicit Query(World& world, NGIN::UInt64 sinceTick = kAutoSinceTick)
            : m_world(world),
              m_sinceTick(sinceTick == kAutoSinceTick ? world.PreviousTick() : sinceTick),
              m_metadata(detail::BuildQueryMetadata<Terms...>())
        {
        }

        Query(const Query&) = delete;
        Query& operator=(const Query&) = delete;
        Query(Query&&) noexcept = default;
        Query& operator=(Query&&) = delete;

        [[nodiscard]] NGIN::UInt64 SinceTick() const noexcept
        {
            return m_sinceTick;
        }

        [[nodiscard]] const detail::QueryTermMetadata& Metadata() const noexcept
        {
            return m_metadata;
        }

        template<typename F>
        void ForEachChunk(F&& function)
        {
            IterationScope iterationScope {m_world};
            const auto& archetypes = m_world.ArchetypesForQuery();
            for (NGIN::UIntSize archetypeIndex = 0;
                 archetypeIndex < archetypes.Size();
                 ++archetypeIndex)
            {
                auto* archetype = archetypes[archetypeIndex].Get();
                if (!archetype || !Matches(*archetype))
                {
                    continue;
                }

                for (NGIN::UIntSize chunkIndex = 0;
                     chunkIndex < archetype->ChunkCount();
                     ++chunkIndex)
                {
                    auto* chunk = archetype->GetChunk(chunkIndex);
                    if (!chunk || chunk->Count() == 0)
                    {
                        continue;
                    }

                    m_rowScratch.Clear();
                    for (NGIN::UIntSize row = 0; row < chunk->Count(); ++row)
                    {
                        if (PassesFilters(*archetype, *chunk, row))
                        {
                            m_rowScratch.EmplaceBack(row);
                        }
                    }

                    if (m_rowScratch.Size() == 0)
                    {
                        continue;
                    }

                    ChunkView<Terms...> view {
                        archetype,
                        chunk,
                        &m_rowScratch,
                        m_world.CurrentTick(),
                    };
                    function(view);
                }
            }
        }

        template<typename F>
        void ForEach(F&& function)
        {
            ForEachChunk([&](const ChunkView<Terms...>& chunkView) {
                for (NGIN::UIntSize logicalIndex = 0;
                     logicalIndex < chunkView.Count();
                     ++logicalIndex)
                {
                    function(chunkView.Row(logicalIndex));
                }
            });
        }

    private:
        class IterationScope
        {
        public:
            explicit IterationScope(World& world)
                : m_world(world),
                  m_writes((detail::HasWriteV<typename Terms::Type, Terms...> || ...))
            {
                m_world.BeginQueryIteration(m_writes);
            }

            ~IterationScope()
            {
                m_world.EndQueryIteration(m_writes);
            }

            IterationScope(const IterationScope&) = delete;
            IterationScope& operator=(const IterationScope&) = delete;

        private:
            World& m_world;
            bool   m_writes {false};
        };

        [[nodiscard]] bool Matches(const Archetype& archetype) const
        {
            const auto& types = archetype.Signature().Types;
            const auto containsAll = [&](const NGIN::Containers::Vector<TypeId>& required) {
                for (NGIN::UIntSize index = 0; index < required.Size(); ++index)
                {
                    if (!std::binary_search(types.begin(), types.end(), required[index]))
                    {
                        return false;
                    }
                }
                return true;
            };

            const auto containsNone = [&](const NGIN::Containers::Vector<TypeId>& disallowed) {
                for (NGIN::UIntSize index = 0; index < disallowed.Size(); ++index)
                {
                    if (std::binary_search(types.begin(), types.end(), disallowed[index]))
                    {
                        return false;
                    }
                }
                return true;
            };

            return containsAll(m_metadata.Required) &&
                   containsAll(m_metadata.With) &&
                   containsNone(m_metadata.Without);
        }

        [[nodiscard]] bool PassesFilters(const Archetype& archetype,
                                         const Chunk& chunk,
                                         NGIN::UIntSize row) const
        {
            for (NGIN::UIntSize index = 0; index < m_metadata.Changed.Size(); ++index)
            {
                const auto columnIndex = archetype.ColumnIndexOf(m_metadata.Changed[index]);
                if (!detail::TickIsAfter(chunk.ChangedTick(columnIndex, row), m_sinceTick))
                {
                    return false;
                }
            }

            for (NGIN::UIntSize index = 0; index < m_metadata.Added.Size(); ++index)
            {
                const auto columnIndex = archetype.ColumnIndexOf(m_metadata.Added[index]);
                if (!detail::TickIsAfter(chunk.AddedTick(columnIndex, row), m_sinceTick))
                {
                    return false;
                }
            }

            return true;
        }

        World&                                   m_world;
        NGIN::UInt64                             m_sinceTick {0};
        detail::QueryTermMetadata                m_metadata;
        NGIN::Containers::Vector<NGIN::UIntSize> m_rowScratch;
    };
}
