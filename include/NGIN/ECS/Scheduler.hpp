#pragma once

#include <NGIN/ECS/Export.hpp>
#include <NGIN/ECS/World.hpp>
#include <NGIN/ECS/TypeRegistry.hpp>
#include <NGIN/ECS/Query.hpp>
#include <NGIN/ECS/Commands.hpp>
#include <NGIN/Containers/Vector.hpp>
#include <NGIN/Meta/FunctionTraits.hpp>

#include <algorithm>
#include <compare>
#include <functional>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace NGIN::ECS
{
    struct SystemId final
    {
        constexpr SystemId() noexcept = default;

        [[nodiscard]] explicit constexpr operator bool() const noexcept
        {
            return m_value != (std::numeric_limits<NGIN::UInt32>::max)();
        }

        [[nodiscard]] constexpr auto operator<=>(const SystemId&) const noexcept = default;

        [[nodiscard]] constexpr NGIN::UInt32 Index() const noexcept
        {
            return m_value;
        }

    private:
        explicit constexpr SystemId(NGIN::UInt32 value) noexcept
            : m_value(value)
        {
        }

        NGIN::UInt32 m_value {(std::numeric_limits<NGIN::UInt32>::max)()};

        friend class Scheduler;
    };

    class ExclusiveWorld
    {
    public:
        explicit ExclusiveWorld(World& world) noexcept
            : m_world(&world)
        {
        }

        [[nodiscard]] World& Get() const noexcept { return *m_world; }
        [[nodiscard]] World* operator->() const noexcept { return m_world; }
        [[nodiscard]] World& operator*() const noexcept { return *m_world; }

    private:
        World* m_world {nullptr};
    };

    struct SystemDescriptor
    {
        std::string                                      Name;
        NGIN::Containers::Vector<TypeId>                 Reads;
        NGIN::Containers::Vector<TypeId>                 Writes;
        bool                                             Exclusive {false};
        bool                                             Structural {false};
        std::move_only_function<void(World&, Commands&, NGIN::UInt64)> Run;
        NGIN::UInt64                                     LastRunTick {0};
    };

    namespace detail
    {
        inline void AppendUnique(NGIN::Containers::Vector<TypeId>& destination,
                                 const NGIN::Containers::Vector<TypeId>& source)
        {
            for (NGIN::UIntSize index = 0; index < source.Size(); ++index)
            {
                destination.EmplaceBack(source[index]);
            }
            SortUnique(destination);
        }

        template<typename Arg>
        struct SystemParamBinder
        {
            static_assert(!std::is_same_v<Arg, Arg>,
                          "Unsupported ECS system parameter. Use Query<...>&, Commands&, "
                          "or ExclusiveWorld.");
        };

        template<typename... Terms>
        struct SystemParamBinder<Query<Terms...>>
        {
            using StorageType = Query<Terms...>;

            static void Describe(SystemDescriptor& descriptor)
            {
                const auto metadata = BuildQueryMetadata<Terms...>();
                AppendUnique(descriptor.Reads, metadata.Reads);
                AppendUnique(descriptor.Writes, metadata.Writes);
            }

            static StorageType Create(World& world, Commands&, NGIN::UInt64 sinceTick)
            {
                return StorageType {world, sinceTick};
            }
        };

        template<typename... Terms>
        struct SystemParamBinder<Query<Terms...>&> : SystemParamBinder<Query<Terms...>>
        {
        };

        template<typename... Terms>
        struct SystemParamBinder<const Query<Terms...>&> : SystemParamBinder<Query<Terms...>>
        {
        };

        template<>
        struct SystemParamBinder<Commands&>
        {
            using StorageType = std::reference_wrapper<Commands>;

            static void Describe(SystemDescriptor& descriptor)
            {
                descriptor.Structural = true;
            }

            static StorageType Create(World&, Commands& commands, NGIN::UInt64)
            {
                return std::ref(commands);
            }
        };

        template<>
        struct SystemParamBinder<ExclusiveWorld>
        {
            using StorageType = ExclusiveWorld;

            static void Describe(SystemDescriptor& descriptor)
            {
                descriptor.Exclusive = true;
            }

            static StorageType Create(World& world, Commands&, NGIN::UInt64)
            {
                return ExclusiveWorld {world};
            }
        };

        template<>
        struct SystemParamBinder<ExclusiveWorld&> : SystemParamBinder<ExclusiveWorld>
        {
        };

        template<>
        struct SystemParamBinder<const ExclusiveWorld&> : SystemParamBinder<ExclusiveWorld>
        {
        };

        template<typename Traits, std::size_t... Indices>
        void DescribeSystemArgs(SystemDescriptor& descriptor,
                                std::index_sequence<Indices...>)
        {
            (SystemParamBinder<
                typename Traits::template ArgNType<Indices>>::Describe(descriptor), ...);
            SortUnique(descriptor.Reads);
            SortUnique(descriptor.Writes);
        }

        template<typename Traits, std::size_t... Indices>
        auto MakeBoundArgs(World& world,
                           Commands& commands,
                           NGIN::UInt64 sinceTick,
                           std::index_sequence<Indices...>)
        {
            return std::tuple<
                typename SystemParamBinder<
                    typename Traits::template ArgNType<Indices>>::StorageType...> {
                SystemParamBinder<
                    typename Traits::template ArgNType<Indices>>::Create(
                        world,
                        commands,
                        sinceTick)...
            };
        }

        template<typename Callable, typename Traits, std::size_t... Indices>
        void InvokeSystem(Callable& callable,
                          World& world,
                          Commands& commands,
                          NGIN::UInt64 sinceTick,
                          std::index_sequence<Indices...>)
        {
            auto args = MakeBoundArgs<Traits>(
                world,
                commands,
                sinceTick,
                std::index_sequence<Indices...> {});
            std::apply([&](auto&&... boundArgs) {
                callable(std::forward<decltype(boundArgs)>(boundArgs)...);
            }, args);
        }

        template<typename Callable>
        [[nodiscard]] SystemDescriptor MakeSystemDescriptor(std::string_view name,
                                                            Callable&& callable,
                                                            bool forceExclusive)
        {
            using Fn = std::decay_t<Callable>;
            using Traits = NGIN::Meta::FunctionTraits<Fn>;

            SystemDescriptor descriptor {};
            descriptor.Name = std::string(name);
            DescribeSystemArgs<Traits>(
                descriptor,
                std::make_index_sequence<Traits::NUM_ARGS> {});
            descriptor.Exclusive = descriptor.Exclusive || forceExclusive;

            descriptor.Run =
                [fn = std::forward<Callable>(callable)](
                    World& world,
                    Commands& commands,
                    NGIN::UInt64 sinceTick) mutable {
                    InvokeSystem<Fn, Traits>(
                        fn,
                        world,
                        commands,
                        sinceTick,
                        std::make_index_sequence<Traits::NUM_ARGS> {});
                };
            return descriptor;
        }
    }

    class NGIN_ECS_API Scheduler
    {
    public:
        Scheduler() = default;
        Scheduler(const Scheduler&) = delete;
        Scheduler& operator=(const Scheduler&) = delete;
        Scheduler(Scheduler&&) = delete;
        Scheduler& operator=(Scheduler&&) = delete;

        template<typename Callable>
        [[nodiscard]] SystemId AddSystem(std::string_view name, Callable&& callable)
        {
            return AddSystemImpl(
                detail::MakeSystemDescriptor(
                    name,
                    std::forward<Callable>(callable),
                    false));
        }

        template<typename Callable>
        [[nodiscard]] SystemId AddExclusiveSystem(std::string_view name,
                                                  Callable&& callable)
        {
            return AddSystemImpl(
                detail::MakeSystemDescriptor(
                    name,
                    std::forward<Callable>(callable),
                    true));
        }

        void Before(SystemId first, SystemId second)
        {
            ValidateSystemId(first);
            ValidateSystemId(second);
            if (first == second)
            {
                throw std::invalid_argument("A system cannot be ordered before itself.");
            }
            m_explicitEdges.emplace_back(first.Index(), second.Index());
            m_dirty = true;
        }

        void After(SystemId first, SystemId second)
        {
            Before(second, first);
        }

        void Build()
        {
            const auto systemCount = static_cast<std::size_t>(m_systems.Size());
            std::vector<std::vector<std::size_t>> outgoing(systemCount);
            std::vector<std::vector<std::size_t>> incoming(systemCount);
            std::vector<std::size_t> indegree(systemCount, 0);

            const auto addEdge = [&](std::size_t source, std::size_t destination) {
                auto& edges = outgoing[source];
                if (std::find(edges.begin(), edges.end(), destination) != edges.end())
                {
                    return;
                }
                edges.push_back(destination);
                incoming[destination].push_back(source);
                ++indegree[destination];
            };

            for (const auto& [source, destination] : m_explicitEdges)
            {
                addEdge(source, destination);
            }

            std::vector<std::size_t> order;
            order.reserve(systemCount);
            std::vector<bool> emitted(systemCount, false);
            while (order.size() < systemCount)
            {
                std::size_t selected = systemCount;
                for (std::size_t index = 0; index < systemCount; ++index)
                {
                    if (!emitted[index] && indegree[index] == 0)
                    {
                        selected = index;
                        break;
                    }
                }

                if (selected == systemCount)
                {
                    throw std::logic_error(BuildCycleMessage(indegree, emitted));
                }

                emitted[selected] = true;
                order.push_back(selected);
                for (const auto destination : outgoing[selected])
                {
                    --indegree[destination];
                }
            }

            m_stageBySystem.assign(systemCount, 0);
            m_stages.clear();
            for (const auto systemIndex : order)
            {
                std::size_t stage = m_stages.empty() ? 0 : m_stages.size() - 1;
                bool advanceStage = false;
                if (!m_stages.empty() && !m_stages[stage].empty())
                {
                    const auto& system = m_systems[systemIndex];
                    for (const auto existingIndex : m_stages[stage])
                    {
                        const auto& existing = m_systems[existingIndex];
                        if (Conflicts(existing, system) ||
                            RequiresBarrier(existing) ||
                            RequiresBarrier(system))
                        {
                            advanceStage = true;
                            break;
                        }
                    }

                    if (!advanceStage)
                    {
                        for (const auto predecessor : incoming[systemIndex])
                        {
                            if (m_stageBySystem[predecessor] == stage)
                            {
                                advanceStage = true;
                                break;
                            }
                        }
                    }
                }

                if (advanceStage)
                {
                    ++stage;
                }
                if (m_stages.size() == stage)
                {
                    m_stages.emplace_back();
                }
                m_stageBySystem[systemIndex] = stage;
                m_stages[stage].push_back(static_cast<NGIN::UInt32>(systemIndex));
            }

            m_dirty = false;
        }

        void Run(World& world)
        {
            if (m_dirty)
            {
                Build();
            }

            world.AdvanceTick();
            Commands commands;
            for (const auto& stage : m_stages)
            {
                for (const auto systemIndex : stage)
                {
                    auto& system = m_systems[systemIndex];
                    system.Run(world, commands, system.LastRunTick);
                    if (!system.Structural)
                    {
                        system.LastRunTick = world.CurrentTick();
                    }
                }

                commands.Flush(world);
                for (const auto systemIndex : stage)
                {
                    if (m_systems[systemIndex].Structural)
                    {
                        m_systems[systemIndex].LastRunTick = world.CurrentTick();
                    }
                }
            }
        }

        [[nodiscard]] NGIN::UIntSize StageCount() const noexcept
        {
            return m_stages.size();
        }

        [[nodiscard]] NGIN::UIntSize StageSystemCount(NGIN::UIntSize stage) const
        {
            if (stage >= m_stages.size())
            {
                throw std::out_of_range("Scheduler stage index is out of range.");
            }
            return m_stages[stage].size();
        }

        [[nodiscard]] SystemId StageSystemId(NGIN::UIntSize stage,
                                             NGIN::UIntSize index) const
        {
            if (stage >= m_stages.size() || index >= m_stages[stage].size())
            {
                throw std::out_of_range("Scheduler stage system index is out of range.");
            }
            return SystemId {m_stages[stage][index]};
        }

        [[nodiscard]] std::string_view SystemName(SystemId id) const
        {
            ValidateSystemId(id);
            return m_systems[id.Index()].Name;
        }

        [[nodiscard]] NGIN::UIntSize SystemCount() const noexcept
        {
            return m_systems.Size();
        }

        [[nodiscard]] bool IsPlanDirty() const noexcept
        {
            return m_dirty;
        }

        [[nodiscard]] NGIN::UIntSize SystemStage(SystemId id) const
        {
            ValidateSystemId(id);
            if (m_dirty)
            {
                throw std::logic_error(
                    "Scheduler diagnostics require a built plan.");
            }
            return m_stageBySystem[id.Index()];
        }

        [[nodiscard]] bool SystemIsExclusive(SystemId id) const
        {
            ValidateSystemId(id);
            return m_systems[id.Index()].Exclusive;
        }

        [[nodiscard]] bool SystemIsStructural(SystemId id) const
        {
            ValidateSystemId(id);
            return m_systems[id.Index()].Structural;
        }

        [[nodiscard]] NGIN::UInt64 SystemLastRunTick(SystemId id) const
        {
            ValidateSystemId(id);
            return m_systems[id.Index()].LastRunTick;
        }

        [[nodiscard]] NGIN::UIntSize SystemReadCount(SystemId id) const
        {
            ValidateSystemId(id);
            return m_systems[id.Index()].Reads.Size();
        }

        [[nodiscard]] TypeId SystemReadAt(SystemId id, NGIN::UIntSize index) const
        {
            ValidateSystemId(id);
            const auto& reads = m_systems[id.Index()].Reads;
            if (index >= reads.Size())
            {
                throw std::out_of_range("Scheduler read-access index is out of range.");
            }
            return reads[index];
        }

        [[nodiscard]] NGIN::UIntSize SystemWriteCount(SystemId id) const
        {
            ValidateSystemId(id);
            return m_systems[id.Index()].Writes.Size();
        }

        [[nodiscard]] TypeId SystemWriteAt(SystemId id, NGIN::UIntSize index) const
        {
            ValidateSystemId(id);
            const auto& writes = m_systems[id.Index()].Writes;
            if (index >= writes.Size())
            {
                throw std::out_of_range("Scheduler write-access index is out of range.");
            }
            return writes[index];
        }

        [[nodiscard]] NGIN::UIntSize ExplicitOrderingCount() const noexcept
        {
            return m_explicitEdges.size();
        }

        [[nodiscard]] SystemId ExplicitOrderingSource(NGIN::UIntSize index) const
        {
            if (index >= m_explicitEdges.size())
            {
                throw std::out_of_range("Scheduler ordering index is out of range.");
            }
            return SystemId {static_cast<NGIN::UInt32>(m_explicitEdges[index].first)};
        }

        [[nodiscard]] SystemId ExplicitOrderingDestination(NGIN::UIntSize index) const
        {
            if (index >= m_explicitEdges.size())
            {
                throw std::out_of_range("Scheduler ordering index is out of range.");
            }
            return SystemId {static_cast<NGIN::UInt32>(m_explicitEdges[index].second)};
        }

    private:
        [[nodiscard]] SystemId AddSystemImpl(SystemDescriptor descriptor)
        {
            if (descriptor.Name.empty())
            {
                throw std::invalid_argument("ECS system names cannot be empty.");
            }
            for (NGIN::UIntSize index = 0; index < m_systems.Size(); ++index)
            {
                if (m_systems[index].Name == descriptor.Name)
                {
                    throw std::invalid_argument(
                        "Duplicate ECS system name: " + descriptor.Name);
                }
            }
            if (m_systems.Size() >=
                static_cast<NGIN::UIntSize>(
                    (std::numeric_limits<NGIN::UInt32>::max)()))
            {
                throw std::overflow_error("ECS scheduler system capacity is exhausted.");
            }

            const auto id = SystemId {
                static_cast<NGIN::UInt32>(m_systems.Size())
            };
            m_systems.EmplaceBack(std::move(descriptor));
            m_dirty = true;
            return id;
        }

        void ValidateSystemId(SystemId id) const
        {
            if (!id || id.Index() >= m_systems.Size())
            {
                throw std::out_of_range("ECS SystemId is invalid for this scheduler.");
            }
        }

        [[nodiscard]] std::string BuildCycleMessage(
            const std::vector<std::size_t>& indegree,
            const std::vector<bool>& emitted) const
        {
            std::string message = "ECS scheduler ordering cycle involving:";
            for (std::size_t index = 0; index < indegree.size(); ++index)
            {
                if (!emitted[index] && indegree[index] != 0)
                {
                    message += " ";
                    message += m_systems[index].Name;
                }
            }
            return message;
        }

        [[nodiscard]] static bool Intersects(
            const NGIN::Containers::Vector<TypeId>& left,
            const NGIN::Containers::Vector<TypeId>& right)
        {
            for (NGIN::UIntSize leftIndex = 0; leftIndex < left.Size(); ++leftIndex)
            {
                for (NGIN::UIntSize rightIndex = 0;
                     rightIndex < right.Size();
                     ++rightIndex)
                {
                    if (left[leftIndex] == right[rightIndex])
                    {
                        return true;
                    }
                }
            }
            return false;
        }

        [[nodiscard]] static bool Conflicts(const SystemDescriptor& left,
                                            const SystemDescriptor& right)
        {
            return Intersects(left.Writes, right.Writes) ||
                   Intersects(left.Writes, right.Reads) ||
                   Intersects(left.Reads, right.Writes);
        }

        [[nodiscard]] static bool RequiresBarrier(const SystemDescriptor& system)
        {
            return system.Exclusive || system.Structural;
        }

        NGIN::Containers::Vector<SystemDescriptor>          m_systems;
        std::vector<std::pair<std::size_t, std::size_t>>    m_explicitEdges;
        std::vector<std::size_t>                            m_stageBySystem;
        std::vector<std::vector<NGIN::UInt32>>              m_stages;
        bool                                                m_dirty {true};
    };
}
