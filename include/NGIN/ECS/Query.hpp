#pragma once

#include <NGIN/ECS/TypeRegistry.hpp>
#include <NGIN/ECS/World.hpp>
#include <NGIN/ECS/Detail/WorkerPool.hpp>

#include <algorithm>
#include <array>
#include <limits>
#include <memory>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace NGIN::ECS
{
    struct QueryRunStats
    {
        NGIN::UIntSize MatchedArchetypes {0};
        NGIN::UIntSize ChunksVisited {0};
        NGIN::UIntSize RowsVisited {0};
    };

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
    class OptionalComponent
    {
    public:
        OptionalComponent() noexcept = default;
        explicit OptionalComponent(const T* value) noexcept
            : m_value(value)
        {
        }

        [[nodiscard]] explicit operator bool() const noexcept
        {
            return m_value != nullptr;
        }

        [[nodiscard]] const T* Get() const noexcept { return m_value; }
        [[nodiscard]] const T* operator->() const noexcept { return m_value; }
        [[nodiscard]] const T& operator*() const { return *m_value; }

    private:
        const T* m_value {nullptr};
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

        template<typename T, typename Term>
        inline constexpr bool IsAccessForV =
            IsReadForV<T, Term> || IsWriteForV<T, Term> || IsOptionalForV<T, Term>;

        template<typename T, std::size_t Index, typename... Terms>
        struct AccessTermIndex;

        template<typename T, std::size_t Index, typename First, typename... Rest>
        struct AccessTermIndex<T, Index, First, Rest...>
        {
            static inline constexpr std::size_t Value =
                IsAccessForV<T, First>
                    ? Index
                    : AccessTermIndex<T, Index + 1, Rest...>::Value;
        };

        template<typename T, std::size_t Index>
        struct AccessTermIndex<T, Index>
        {
            static inline constexpr std::size_t Value = Index;
        };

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
                // Reading the change tick conflicts with mutable acquisition.
                metadata.Reads.EmplaceBack(GetTypeId<T>());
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

        template<typename... Terms>
        [[nodiscard]] inline const QueryTermMetadata& StaticQueryMetadata()
        {
            static const QueryTermMetadata metadata =
                BuildQueryMetadata<Terms...>();
            return metadata;
        }

        template<typename T>
        [[nodiscard]] inline const T* EmptyComponentInstance() noexcept
        {
            static const T instance {};
            return &instance;
        }

        struct ChangeBaseline
        {
            NGIN::UInt64 Version {0};
            NGIN::UInt64 Sequence {0};
        };

        template<NGIN::UIntSize TermCount>
        struct QueryPlanMatch
        {
            Archetype*                                  ArchetypePtr {nullptr};
            std::array<NGIN::UIntSize, TermCount>        TermColumns {};
        };

        template<typename... Terms>
        struct QueryPlan
        {
            struct Task
            {
                const QueryPlanMatch<sizeof...(Terms)>* Match;
                Chunk* ChunkPtr;
                NGIN::UIntSize Rows;
            };

            NGIN::UInt64 WorldIdentity {0};
            NGIN::Containers::Vector<Task> Tasks;
            NGIN::UInt64 SchemaGeneration {0};
            NGIN::Containers::Vector<QueryPlanMatch<sizeof...(Terms)>> Matches;
        };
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
            return m_rows ? m_rows->Size() : m_chunk->Count();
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

        [[nodiscard]] std::span<const EntityId> Entities() const
        {
            RequireDenseSpans();
            return {m_chunk->Entities(), m_chunk->Count()};
        }

        template<typename T>
            requires(detail::HasReadV<std::remove_cvref_t<T>, Terms...> ||
                     detail::HasWriteV<std::remove_cvref_t<T>, Terms...>)
        [[nodiscard]] std::span<const std::remove_cvref_t<T>> ReadSpan() const
        {
            using Component = std::remove_cvref_t<T>;
            static_assert(
                !std::is_empty_v<Component>,
                "Tag components do not have dense data spans.");
            RequireDenseSpans();
            constexpr auto termIndex =
                detail::AccessTermIndex<Component, 0, Terms...>::Value;
            static_assert(termIndex < sizeof...(Terms));
            return {
                static_cast<const Component*>(
                    m_chunk->ComponentPtr(m_termColumns[termIndex], 0)),
                m_chunk->Count()};
        }

        template<typename T>
            requires detail::HasWriteV<std::remove_cvref_t<T>, Terms...>
        [[nodiscard]] std::span<std::remove_cvref_t<T>> WriteSpan() const
        {
            using Component = std::remove_cvref_t<T>;
            RequireDenseSpans();
            constexpr auto termIndex =
                detail::AccessTermIndex<Component, 0, Terms...>::Value;
            static_assert(termIndex < sizeof...(Terms));
            const auto columnIndex = m_termColumns[termIndex];
            m_chunk->SetChangedTickRange(
                columnIndex,
                0,
                m_chunk->Count(),
                m_markTick, m_sequence);
            return {
                static_cast<Component*>(m_chunk->ComponentPtr(columnIndex, 0)),
                m_chunk->Count()};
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
            constexpr auto termIndex =
                detail::AccessTermIndex<Component, 0, Terms...>::Value;
            static_assert(termIndex < sizeof...(Terms));
            const auto columnIndex = m_termColumns[termIndex];
            const auto physicalRow = PhysicalRow(logicalIndex);
            if constexpr (detail::HasWriteV<Component, Terms...>)
            {
                m_chunk->SetPreparedChangedTick(columnIndex, physicalRow, m_markTick, m_sequence);
                return *m_chunk->ComponentAt<Component>(columnIndex, physicalRow);
            }
            else
            {
                if constexpr (std::is_empty_v<Component>)
                {
                    return *detail::EmptyComponentInstance<Component>();
                }
                else
                {
                    return *m_chunk->ComponentAt<const Component>(columnIndex, physicalRow);
                }
            }
        }

        template<typename T>
            requires detail::HasOptionalV<std::remove_cvref_t<T>, Terms...>
        [[nodiscard]] const std::remove_cvref_t<T>* TryGet(NGIN::UIntSize logicalIndex) const
        {
            using Component = std::remove_cvref_t<T>;
            constexpr auto termIndex =
                detail::AccessTermIndex<Component, 0, Terms...>::Value;
            static_assert(termIndex < sizeof...(Terms));
            const auto columnIndex = m_termColumns[termIndex];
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
                return m_chunk->ComponentAt<const Component>(columnIndex, PhysicalRow(logicalIndex));
            }
        }

        template<typename T>
            requires detail::HasWriteV<std::remove_cvref_t<T>, Terms...>
        void MarkChanged(NGIN::UIntSize logicalIndex) const
        {
            using Component = std::remove_cvref_t<T>;
            constexpr auto termIndex =
                detail::AccessTermIndex<Component, 0, Terms...>::Value;
            static_assert(termIndex < sizeof...(Terms));
            const auto columnIndex = m_termColumns[termIndex];
            m_chunk->SetPreparedChangedTick(columnIndex, PhysicalRow(logicalIndex), m_markTick, m_sequence);
        }

    private:
        ChunkView(Archetype* archetype,
                  Chunk* chunk,
                  const NGIN::Containers::Vector<NGIN::UIntSize>* rows,
                  NGIN::UInt64 markTick, NGIN::UInt64 sequence,
                  const std::array<NGIN::UIntSize, sizeof...(Terms)>& termColumns) noexcept
            : m_archetype(archetype),
              m_chunk(chunk),
              m_rows(rows),
              m_markTick(markTick),
              m_sequence(sequence),
              m_termColumns(termColumns)
        {
            // Prepare each writable column once. The row loop still marks
            // only the values the callback actually acquires for writing.
            [[maybe_unused]] NGIN::UIntSize index = 0;
            (PrepareTerm<Terms>(termColumns[index++]), ...);
        }

        template<typename Term>
        void PrepareTerm(NGIN::UIntSize column) noexcept
        {
            if constexpr (detail::IsWriteForV<typename Term::Type, Term>)
            {
                m_chunk->PrepareWrite(column);
            }
        }

        [[nodiscard]] NGIN::UIntSize PhysicalRow(NGIN::UIntSize logicalIndex) const noexcept
        {
            return m_rows ? (*m_rows)[logicalIndex] : logicalIndex;
        }

        static constexpr bool HasRowFilters =
            ((detail::IsChangedForV<typename Terms::Type, Terms> ||
              detail::IsAddedForV<typename Terms::Type, Terms>) || ...);

        void RequireDenseSpans() const
        {
            if constexpr (HasRowFilters)
            {
                throw std::logic_error(
                    "Typed chunk spans require a dense query without Added or Changed row filters.");
            }
        }

        Archetype*                                      m_archetype {nullptr};
        Chunk*                                          m_chunk {nullptr};
        const NGIN::Containers::Vector<NGIN::UIntSize>* m_rows {nullptr};
        NGIN::UInt64                                    m_markTick {0};
        NGIN::UInt64                                    m_sequence {0};
        std::array<NGIN::UIntSize, sizeof...(Terms)>     m_termColumns {};

        template<typename...>
        friend class Query;
    };

    template<typename... Terms>
    class Query
    {
    public:
        static_assert(detail::QueryTermsValidV<Terms...>,
                      "Query contains duplicate or contradictory terms.");

        static inline constexpr NGIN::UInt64 kAutoSinceChangeVersion =
            (std::numeric_limits<NGIN::UInt64>::max)();

        explicit Query(
            World& world,
            NGIN::UInt64 sinceChangeVersion = kAutoSinceChangeVersion)
            : m_world(world),
              m_sinceChangeVersion(
                  sinceChangeVersion == kAutoSinceChangeVersion
                      ? world.PreviousChangeVersion()
                      : sinceChangeVersion),
              m_metadata(detail::StaticQueryMetadata<Terms...>()),
              m_plan(std::make_shared<detail::QueryPlan<Terms...>>())
        {
        }

        Query(
            World& world,
            NGIN::UInt64 sinceChangeVersion,
            std::shared_ptr<detail::QueryPlan<Terms...>> plan)
            : m_world(world),
              m_sinceChangeVersion(sinceChangeVersion),
              m_metadata(detail::StaticQueryMetadata<Terms...>()),
              m_plan(std::move(plan))
        {
            if (!m_plan)
            {
                throw std::invalid_argument("Query plan storage cannot be null.");
            }
        }

        Query(World& world, detail::ChangeBaseline baseline,
              std::shared_ptr<detail::QueryPlan<Terms...>> plan)
            : Query(world, baseline.Version, std::move(plan))
        {
            m_scheduled = true;
            m_sinceSequence = baseline.Sequence;
        }

        Query(const Query&) = delete;
        Query& operator=(const Query&) = delete;
        Query(Query&&) noexcept = default;
        Query& operator=(Query&&) = delete;

        [[nodiscard]] NGIN::UInt64 SinceChangeVersion() const noexcept
        {
            return m_sinceChangeVersion;
        }

        [[nodiscard]] const detail::QueryTermMetadata& Metadata() const noexcept
        {
            return m_metadata;
        }

        [[nodiscard]] const QueryRunStats& LastRunStats() const noexcept
        {
            return m_lastRunStats;
        }

        [[nodiscard]] NGIN::UIntSize Count()
        {
            return CountMatches<false>();
        }

        [[nodiscard]] bool Any()
        {
            return CountMatches<true>() != 0;
        }

        template<typename F>
        void ForEachChunk(F&& function)
        {
            IterationScope iterationScope {m_world};
            RefreshPlan();
            m_lastRunStats = {
                .MatchedArchetypes = m_plan->Matches.Size(),
            };
            ForEachChunkWithoutScope(std::forward<F>(function));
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

        template<typename F>
        void ForEachChunkParallel(
            detail::WorkerPool& workers,
            NGIN::UIntSize minimumRows,
            F&& function)
        {
            IterationScope iterationScope {m_world};
            RefreshPlan();
            m_lastRunStats = {
                .MatchedArchetypes = m_plan->Matches.Size(),
            };

            auto& tasks = m_plan->Tasks;
            tasks.Clear();
            NGIN::UIntSize rowCount = 0;
            for (const auto& match : m_plan->Matches)
            {
                const auto& archetype = *match.ArchetypePtr;
                for (NGIN::UIntSize index = 0; index < archetype.ChunkCount(); ++index)
                {
                    auto* chunk = archetype.GetChunk(index);
                    if (chunk->Count() && MayMatch(*chunk, match.TermColumns))
                    {
                        tasks.EmplaceBack(&match, chunk, chunk->Count());
                        rowCount += chunk->Count();
                    }
                }
            }
            if (workers.WorkerCount() == 0 || tasks.Size() < 2 || rowCount < minimumRows)
            {
                ForEachChunkWithoutScope(std::forward<F>(function));
                return;
            }

            workers.Execute(tasks.Size(), [&](NGIN::UIntSize index) {
                auto& task = tasks[index];
                const auto& match = *task.Match;
                const NGIN::Containers::Vector<NGIN::UIntSize>* rows = nullptr;
                if constexpr (HasRowFilters)
                {
                    thread_local NGIN::Containers::Vector<NGIN::UIntSize> scratch;
                    rows = CollectRows(*task.ChunkPtr, match.TermColumns, scratch);
                    task.Rows = rows ? rows->Size() : task.ChunkPtr->Count();
                    if (!task.Rows)
                    {
                        return;
                    }
                }
                ChunkView<Terms...> view {
                    match.ArchetypePtr, task.ChunkPtr, rows,
                    m_world.CurrentChangeVersion(), m_world.m_writeSequence, match.TermColumns};
                function(view);
            });
            if constexpr (HasRowFilters)
            {
                for (const auto& task : tasks)
                {
                    m_lastRunStats.ChunksVisited += task.Rows != 0;
                    m_lastRunStats.RowsVisited += task.Rows;
                }
            }
            else
            {
                m_lastRunStats.ChunksVisited = tasks.Size();
                m_lastRunStats.RowsVisited = rowCount;
            }
        }

        template<typename F>
        void ForEachParallel(
            detail::WorkerPool& workers,
            NGIN::UIntSize minimumRows,
            F&& function)
        {
            ForEachChunkParallel(
                workers,
                minimumRows,
                [&](const ChunkView<Terms...>& chunkView) {
                    for (NGIN::UIntSize logicalIndex = 0;
                         logicalIndex < chunkView.Count();
                         ++logicalIndex)
                    {
                        function(chunkView.Row(logicalIndex));
                    }
                });
        }

    private:
        static constexpr bool HasRowFilters = ChunkView<Terms...>::HasRowFilters;

        template<bool StopAtFirst>
        [[nodiscard]] NGIN::UIntSize CountMatches()
        {
            IterationScope iterationScope {m_world};
            RefreshPlan();
            m_lastRunStats = {.MatchedArchetypes = m_plan->Matches.Size()};
            for (const auto& match : m_plan->Matches)
            {
                const auto& archetype = *match.ArchetypePtr;
                for (NGIN::UIntSize index = 0; index < archetype.ChunkCount(); ++index)
                {
                    const auto& chunk = *archetype.GetChunk(index);
                    auto count = chunk.Count();
                    if constexpr (HasRowFilters)
                    {
                        if (!count || !MayMatch(chunk, match.TermColumns))
                        {
                            continue;
                        }
                        count = 0;
                        for (NGIN::UIntSize row = 0; row < chunk.Count(); ++row)
                        {
                            if (PassesFilters(chunk, row, match.TermColumns))
                            {
                                ++count;
                                if constexpr (StopAtFirst)
                                {
                                    break;
                                }
                            }
                        }
                    }
                    if (count != 0)
                    {
                        ++m_lastRunStats.ChunksVisited;
                        if constexpr (StopAtFirst)
                        {
                            m_lastRunStats.RowsVisited = 1;
                            return 1;
                        }
                        m_lastRunStats.RowsVisited += count;
                    }
                }
            }
            return m_lastRunStats.RowsVisited;
        }

        template<typename F>
        void ForEachChunkWithoutScope(F&& function)
        {
            for (const auto& match : m_plan->Matches)
            {
                auto* archetype = match.ArchetypePtr;
                for (NGIN::UIntSize chunkIndex = 0;
                     chunkIndex < archetype->ChunkCount();
                     ++chunkIndex)
                {
                    auto* chunk = archetype->GetChunk(chunkIndex);
                    if (!chunk || chunk->Count() == 0)
                    {
                        continue;
                    }
                    const NGIN::Containers::Vector<NGIN::UIntSize>* rows = nullptr;
                    if constexpr (HasRowFilters)
                    {
                        if (!MayMatch(*chunk, match.TermColumns))
                        {
                            continue;
                        }
                        rows = CollectRows(*chunk, match.TermColumns, m_rowScratch);
                        if (rows && rows->Size() == 0)
                        {
                            continue;
                        }
                    }
                    ChunkView<Terms...> view {
                        archetype,
                        chunk,
                        rows,
                        m_world.CurrentChangeVersion(), m_world.m_writeSequence,
                        match.TermColumns,
                    };
                    function(view);
                    ++m_lastRunStats.ChunksVisited;
                    m_lastRunStats.RowsVisited += view.Count();
                }
            }
        }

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

        void RefreshPlan()
        {
            if (m_plan->WorldIdentity == m_world.m_identity &&
                m_plan->SchemaGeneration == m_world.SchemaGeneration())
            {
                return;
            }

            m_plan->WorldIdentity = 0;
            m_plan->Matches.Clear();
            const auto& archetypes = m_world.ArchetypesForQuery();
            for (NGIN::UIntSize index = 0; index < archetypes.Size(); ++index)
            {
                auto* archetype = archetypes[index].Get();
                if (archetype && Matches(*archetype))
                {
                    detail::QueryPlanMatch<sizeof...(Terms)> match {};
                    match.ArchetypePtr = archetype;
                    PopulateTermColumns(
                        *archetype,
                        match.TermColumns,
                        std::index_sequence_for<Terms...> {});
                    m_plan->Matches.EmplaceBack(std::move(match));
                }
            }
            m_plan->WorldIdentity = m_world.m_identity;
            m_plan->SchemaGeneration = m_world.SchemaGeneration();
        }

        template<std::size_t... Indices>
        static void PopulateTermColumns(
            const Archetype& archetype,
            std::array<NGIN::UIntSize, sizeof...(Terms)>& columns,
            std::index_sequence<Indices...>) noexcept
        {
            ((columns[Indices] = archetype.FindColumnIndex(
                  GetTypeId<typename Terms::Type>())), ...);
        }

        using Columns = std::array<NGIN::UIntSize, sizeof...(Terms)>;

        template<bool Summary, typename Term>
        [[nodiscard]] bool PassesTermFilter(const Chunk& chunk, NGIN::UIntSize row,
                                            NGIN::UIntSize column) const noexcept
        {
            constexpr bool changed = detail::IsChangedForV<typename Term::Type, Term>;
            if constexpr (changed || detail::IsAddedForV<typename Term::Type, Term>)
            {
                const auto baseline = m_scheduled ? m_sinceSequence : m_sinceChangeVersion;
                if constexpr (Summary)
                {
                    return chunk.MayMatch<changed>(column, baseline, m_scheduled);
                }
                return detail::TickIsAfter(chunk.FilterTick<changed>(column, row, m_scheduled), baseline);
            }
            return true;
        }

        template<bool Summary, std::size_t... Indices>
        [[nodiscard]] bool PassesFiltersImpl(const Chunk& chunk, NGIN::UIntSize row,
                                              const Columns& columns,
                                              std::index_sequence<Indices...>) const noexcept
        {
            return (PassesTermFilter<Summary, Terms>(chunk, row, columns[Indices]) && ...);
        }

        [[nodiscard]] bool MayMatch(const Chunk& chunk, const Columns& columns) const noexcept
        {
            return PassesFiltersImpl<true>(chunk, 0, columns, std::index_sequence_for<Terms...> {});
        }

        [[nodiscard]] bool PassesFilters(const Chunk& chunk, NGIN::UIntSize row,
                                         const Columns& columns) const noexcept
        {
            return PassesFiltersImpl<false>(chunk, row, columns, std::index_sequence_for<Terms...> {});
        }

        template<typename Term>
        void RestrictPrefix(const Chunk& chunk, NGIN::UIntSize column, NGIN::UIntSize& count) const noexcept
        {
            constexpr bool changed = detail::IsChangedForV<typename Term::Type, Term>;
            if constexpr (changed || detail::IsAddedForV<typename Term::Type, Term>)
            {
                const auto baseline = m_scheduled ? m_sinceSequence : m_sinceChangeVersion;
                count = chunk.MatchingPrefix<changed>(column, count, baseline, m_scheduled);
            }
        }

        // A null index list means every row passed. Delay materializing
        // indices until the first miss, common after a full-column write.
        [[nodiscard]] const NGIN::Containers::Vector<NGIN::UIntSize>* CollectRows(
            const Chunk& chunk, const Columns& columns,
            NGIN::Containers::Vector<NGIN::UIntSize>& rows) const
        {
            auto firstMiss = chunk.Count();
            NGIN::UIntSize index = 0;
            (RestrictPrefix<Terms>(chunk, columns[index++], firstMiss), ...);
            if (firstMiss == chunk.Count())
            {
                return nullptr;
            }
            rows.Clear();
            for (NGIN::UIntSize row = 0; row < firstMiss; ++row)
            {
                rows.EmplaceBack(row);
            }
            for (auto row = firstMiss + 1; row < chunk.Count(); ++row)
            {
                if (PassesFilters(chunk, row, columns))
                {
                    rows.EmplaceBack(row);
                }
            }
            return &rows;
        }

        World&                                   m_world;
        NGIN::UInt64                             m_sinceChangeVersion {0};
        NGIN::UInt64                             m_sinceSequence {0};
        bool                                     m_scheduled {false};
        const detail::QueryTermMetadata&         m_metadata;
        std::shared_ptr<detail::QueryPlan<Terms...>> m_plan;
        NGIN::Containers::Vector<NGIN::UIntSize> m_rowScratch;
        QueryRunStats                            m_lastRunStats {};
    };
}
