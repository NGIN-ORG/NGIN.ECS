#pragma once

#include <NGIN/ECS/Export.hpp>
#include <NGIN/ECS/World.hpp>
#include <NGIN/ECS/TypeRegistry.hpp>
#include <NGIN/ECS/Query.hpp>
#include <NGIN/ECS/Commands.hpp>
#include <NGIN/ECS/SystemParameters.hpp>
#include <NGIN/ECS/Diagnostics.hpp>
#include <NGIN/Containers/Vector.hpp>
#include <NGIN/Meta/FunctionTraits.hpp>

#include <algorithm>
#include <chrono>
#include <compare>
#include <functional>
#include <limits>
#include <stdexcept>
#include <sstream>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace NGIN::ECS
{
    struct FrameInfo
    {
        double       DeltaTime {0.0};
        NGIN::UInt64 FrameIndex {0};
    };

    struct FixedStepInfo
    {
        double       DeltaTime {0.0};
        NGIN::UInt64 SubstepIndex {0};
    };

    struct RunContext
    {
        FrameInfo     Frame {};
        FixedStepInfo FixedStep {};
        NGIN::UInt64  SimulationTick {0};
        NGIN::UInt64  ChangeVersion {0};
        bool          IsFixedStep {false};
        detail::ResourceStore* Resources {nullptr};
        detail::EventStore* Events {nullptr};
        DiagnosticsMode Diagnostics {DiagnosticsMode::Disabled};
    };

    struct RunResult
    {
        NGIN::UIntSize SystemsCompleted {0};
        NGIN::UIntSize CommandsApplied {0};
        NGIN::UInt64   ChangeVersion {0};
    };

    enum class ExecutionMode
    {
        Serial,
        Parallel,
        DeterministicParallel,
    };

    enum class IterationPolicy
    {
        Serial,
        ParallelChunks,
    };

    class Schedule;

    class NGIN_ECS_API Executor
    {
    public:
        virtual ~Executor() = default;

        [[nodiscard]] virtual ExecutionMode Mode() const noexcept = 0;
        [[nodiscard]] virtual NGIN::UIntSize WorkerCount() const noexcept = 0;
        virtual RunResult Execute(
            Schedule& schedule,
            World& world,
            const RunContext& context) = 0;
    };

    class NGIN_ECS_API SerialExecutor final : public Executor
    {
    public:
        [[nodiscard]] ExecutionMode Mode() const noexcept override
        {
            return ExecutionMode::Serial;
        }

        [[nodiscard]] NGIN::UIntSize WorkerCount() const noexcept override
        {
            return 0;
        }

        RunResult Execute(
            Schedule& schedule,
            World& world,
            const RunContext& context) override;
    };

    class NGIN_ECS_API ParallelExecutor final : public Executor
    {
    public:
        explicit ParallelExecutor(NGIN::UIntSize workerCount = 0)
            : m_workers(workerCount)
        {
        }

        [[nodiscard]] NGIN::UIntSize WorkerCount() const noexcept override
        {
            return m_workers.WorkerCount();
        }

        [[nodiscard]] ExecutionMode Mode() const noexcept override
        {
            return ExecutionMode::Parallel;
        }

        RunResult Execute(
            Schedule& schedule,
            World& world,
            const RunContext& context) override;

    private:
        detail::WorkerPool m_workers;
    };

    class NGIN_ECS_API DeterministicParallelExecutor final : public Executor
    {
    public:
        explicit DeterministicParallelExecutor(NGIN::UIntSize workerCount = 0)
            : m_workers(workerCount)
        {
        }

        [[nodiscard]] NGIN::UIntSize WorkerCount() const noexcept override
        {
            return m_workers.WorkerCount();
        }

        [[nodiscard]] ExecutionMode Mode() const noexcept override
        {
            return ExecutionMode::DeterministicParallel;
        }

        RunResult Execute(
            Schedule& schedule,
            World& world,
            const RunContext& context) override;

    private:
        detail::WorkerPool m_workers;
    };

    class ExecutionError : public std::runtime_error
    {
    public:
        ExecutionError(std::string message, RunResult committed)
            : std::runtime_error(std::move(message)), Committed(committed)
        {
        }

        RunResult Committed;
    };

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

        friend class Schedule;
    };

    struct SystemGroupId final
    {
        constexpr SystemGroupId() noexcept = default;

        [[nodiscard]] explicit constexpr operator bool() const noexcept
        {
            return m_value != (std::numeric_limits<NGIN::UInt32>::max)();
        }

        [[nodiscard]] constexpr auto operator<=>(const SystemGroupId&) const noexcept = default;
        [[nodiscard]] constexpr NGIN::UInt32 Index() const noexcept { return m_value; }

    private:
        explicit constexpr SystemGroupId(NGIN::UInt32 value) noexcept
            : m_value(value)
        {
        }

        NGIN::UInt32 m_value {(std::numeric_limits<NGIN::UInt32>::max)()};
        friend class Schedule;
    };

    enum class ConditionResult
    {
        NotEvaluated,
        Passed,
        Skipped,
    };

    enum class ExecutionConstraintKind
    {
        ExplicitOrdering,
        ComponentConflict,
        ResourceConflict,
        Barrier,
    };

    struct ExecutionConstraint
    {
        SystemId               Source;
        SystemId               Destination;
        ExecutionConstraintKind Kind {ExecutionConstraintKind::ExplicitOrdering};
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

    namespace detail
    {
        struct RuntimeQueryStats
        {
            std::atomic<NGIN::UIntSize> MatchedArchetypes {0};
            std::atomic<NGIN::UIntSize> ChunksVisited {0};
            std::atomic<NGIN::UIntSize> RowsVisited {0};
        };
    }

    struct SystemDescriptor
    {
        std::string                                      Name;
        NGIN::Containers::Vector<TypeId>                 Reads;
        NGIN::Containers::Vector<TypeId>                 Writes;
        NGIN::Containers::Vector<TypeId>                 ResourceReads;
        NGIN::Containers::Vector<TypeId>                 ResourceWrites;
        NGIN::Containers::Vector<TypeId>                 EventReads;
        NGIN::Containers::Vector<TypeId>                 EventWrites;
        bool                                             Exclusive {false};
        bool                                             MainThread {false};
        bool                                             Structural {false};
        bool                                             ImmediateEventBarrier {false};
        IterationPolicy                                  Iteration {
            IterationPolicy::Serial};
        NGIN::UIntSize                                   ParallelMinimumRows {4096};
        std::move_only_function<void(
            World&,
            Commands&,
            const RunContext&,
            detail::ChangeBaseline)>                     Run;
        std::move_only_function<void(
            World&,
            const RunContext&,
            detail::ChangeBaseline,
            detail::WorkerPool&,
            NGIN::UIntSize)>                             ParallelRun;
        detail::ChangeBaseline                           LastSuccessful;
        NGIN::Containers::Vector<detail::TrackedFilter>   Filters;
        std::shared_ptr<detail::SystemState>              State;
        std::shared_ptr<detail::RuntimeQueryStats>        QueryStats;
        std::move_only_function<bool(const RunContext&)>  Condition;
        ConditionResult                                  LastCondition {
            ConditionResult::NotEvaluated};
        NGIN::UInt64                                     LastDurationNanoseconds {0};
        NGIN::UIntSize                                   LastCommandCount {0};
        bool                                             LastRunFailed {false};
    };

    namespace detail
    {
        template<typename... Types>
        struct TypeList
        {
        };

        template<typename Fn>
        inline constexpr bool HasUnambiguousEachSignatureV =
            std::is_pointer_v<Fn> || std::is_function_v<Fn> ||
            requires { &Fn::operator(); };

        template<typename Fn, bool = HasUnambiguousEachSignatureV<Fn>>
        struct EachCallableTraits;

        template<typename Fn>
        struct EachCallableTraits<Fn, true>
        {
            using Type = NGIN::Meta::FunctionTraits<Fn>;
        };

        template<typename Fn>
        struct EachCallableTraits<Fn, false>
        {
            static_assert(
                !std::is_same_v<Fn, Fn>,
                "Schedule::Each requires a non-generic callable with one unambiguous signature; use Schedule::System with an explicit Query for generic or overloaded callables.");
            using Type = NGIN::Meta::FunctionTraitsBase<void>;
        };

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

        inline void DescribeQuery(SystemDescriptor& descriptor, const QueryTermMetadata& metadata)
        {
            AppendUnique(descriptor.Reads, metadata.Reads);
            AppendUnique(descriptor.Writes, metadata.Writes);
            for (const auto type : metadata.Added)
            {
                descriptor.Filters.EmplaceBack(TrackedFilter {type, false});
            }
            for (const auto type : metadata.Changed)
            {
                descriptor.Filters.EmplaceBack(TrackedFilter {type, true});
            }
        }

        template<typename... Terms>
        struct SystemParamBinder<Query<Terms...>>
        {
            using StorageType = Query<Terms...>;

            static void Describe(SystemDescriptor& descriptor)
            {
                DescribeQuery(descriptor, StaticQueryMetadata<Terms...>());
            }

            std::shared_ptr<QueryPlan<Terms...>> Plan = std::make_shared<QueryPlan<Terms...>>();

            StorageType Create(
                World& world,
                Commands&,
                const RunContext&,
                SystemState&,
                ChangeBaseline baseline)
            {
                return StorageType {world, baseline, Plan};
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

            static StorageType Create(
                World&,
                Commands& commands,
                const RunContext&,
                SystemState&,
                ChangeBaseline)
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

            static StorageType Create(
                World& world,
                Commands&,
                const RunContext&,
                SystemState&,
                ChangeBaseline)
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

        template<>
        struct SystemParamBinder<const RunContext&>
        {
            using StorageType = std::reference_wrapper<const RunContext>;

            static void Describe(SystemDescriptor&)
            {
            }

            static StorageType Create(
                World&,
                Commands&,
                const RunContext& context,
                SystemState&,
                ChangeBaseline)
            {
                return std::cref(context);
            }
        };

        template<>
        struct SystemParamBinder<const FrameInfo&>
        {
            using StorageType = std::reference_wrapper<const FrameInfo>;

            static void Describe(SystemDescriptor&)
            {
            }

            static StorageType Create(
                World&,
                Commands&,
                const RunContext& context,
                SystemState&,
                ChangeBaseline)
            {
                return std::cref(context.Frame);
            }
        };

        template<>
        struct SystemParamBinder<const FixedStepInfo&>
        {
            using StorageType = std::reference_wrapper<const FixedStepInfo>;

            static void Describe(SystemDescriptor&)
            {
            }

            static StorageType Create(
                World&,
                Commands&,
                const RunContext& context,
                SystemState&,
                ChangeBaseline)
            {
                if (!context.IsFixedStep)
                {
                    throw std::logic_error(
                        "FixedStepInfo is only available during a fixed-step schedule.");
                }
                return std::cref(context.FixedStep);
            }
        };

        template<typename T>
        struct SystemParamBinder<Resource<T>>
        {
            using Value = std::remove_const_t<T>;
            using StorageType = Resource<T>;

            static void Describe(SystemDescriptor& descriptor)
            {
                if constexpr (std::is_const_v<T>)
                {
                    descriptor.ResourceReads.EmplaceBack(GetTypeId<Value>());
                }
                else
                {
                    descriptor.ResourceWrites.EmplaceBack(GetTypeId<Value>());
                }
            }

            static StorageType Create(
                World&,
                Commands&,
                const RunContext& context,
                SystemState&,
                ChangeBaseline)
            {
                if (!context.Resources)
                {
                    throw std::logic_error(
                        "Resource parameters require a Simulation resource store.");
                }
                return StorageType {context.Resources->template Get<T>()};
            }
        };

        template<typename T>
        struct SystemParamBinder<Local<T>>
        {
            using StorageType = Local<T>;

            static void Describe(SystemDescriptor&)
            {
            }

            static StorageType Create(
                World&,
                Commands&,
                const RunContext&,
                SystemState& state,
                ChangeBaseline)
            {
                return StorageType {state.Locals.template GetOrCreate<T>()};
            }
        };

        template<typename T>
        struct SystemParamBinder<EventReader<T>>
        {
            using StorageType = EventReader<T>;

            static void Describe(SystemDescriptor& descriptor)
            {
                descriptor.EventReads.EmplaceBack(GetTypeId<T>());
            }

            static StorageType Create(
                World&,
                Commands&,
                const RunContext& context,
                SystemState&,
                ChangeBaseline baseline)
            {
                if (!context.Events)
                {
                    throw std::logic_error(
                        "Event parameters require a Simulation event store.");
                }
                if (baseline.Version == context.ChangeVersion)
                {
                    return StorageType {};
                }
                const auto& events = context.Events->template Channel<T>().Current;
                return StorageType {std::span<const T> {events}};
            }
        };

        template<typename T>
        struct SystemParamBinder<EventWriter<T>>
        {
            using StorageType = EventWriter<T>;

            static void Describe(SystemDescriptor& descriptor)
            {
                descriptor.EventWrites.EmplaceBack(GetTypeId<T>());
            }

            static StorageType Create(
                World&,
                Commands&,
                const RunContext& context,
                SystemState&,
                ChangeBaseline)
            {
                if (!context.Events)
                {
                    throw std::logic_error(
                        "Event parameters require a Simulation event store.");
                }
                return StorageType {
                    context.Events->template Channel<T>().Pending};
            }
        };

        template<typename T>
        struct SystemParamBinder<ImmediateEventWriter<T>>
        {
            using StorageType = ImmediateEventWriter<T>;

            static void Describe(SystemDescriptor& descriptor)
            {
                descriptor.EventWrites.EmplaceBack(GetTypeId<T>());
                descriptor.ImmediateEventBarrier = true;
            }

            static StorageType Create(
                World&,
                Commands&,
                const RunContext& context,
                SystemState&,
                ChangeBaseline)
            {
                if (!context.Events)
                {
                    throw std::logic_error(
                        "Event parameters require a Simulation event store.");
                }
                return StorageType {
                    context.Events->template Channel<T>().Current};
            }
        };

        template<typename Traits, std::size_t... Indices>
        void DescribeSystemArgs(SystemDescriptor& descriptor,
                                std::index_sequence<Indices...>)
        {
            (SystemParamBinder<
                typename Traits::template ArgNType<Indices>>::Describe(descriptor), ...);
            SortUnique(descriptor.Reads);
            SortUnique(descriptor.Writes);
            SortUnique(descriptor.ResourceReads);
            SortUnique(descriptor.ResourceWrites);
            SortUnique(descriptor.EventReads);
            SortUnique(descriptor.EventWrites);
        }

        template<typename Traits, std::size_t... Indices>
        auto MakeBinders(std::index_sequence<Indices...>)
        {
            return std::tuple<SystemParamBinder<typename Traits::template ArgNType<Indices>>...> {};
        }

        template<typename Traits, std::size_t... Indices>
        auto MakeBoundArgs(auto& binders, World& world,
                           Commands& commands,
                           const RunContext& context,
                           SystemState& state,
                           ChangeBaseline baseline,
                           std::index_sequence<Indices...>)
        {
            return std::tuple<
                typename SystemParamBinder<
                    typename Traits::template ArgNType<Indices>>::StorageType...> {
                std::get<Indices>(binders).Create(
                        world,
                        commands,
                        context,
                        state,
                        baseline)...
            };
        }

        template<typename Callable, typename Traits, std::size_t... Indices>
        void InvokeSystem(Callable& callable, auto& binders,
                          World& world,
                          Commands& commands,
                          const RunContext& context,
                          SystemState& state,
                          ChangeBaseline baseline,
                          std::index_sequence<Indices...>)
        {
            auto args = MakeBoundArgs<Traits>(
                binders,
                world,
                commands,
                context,
                state,
                baseline,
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
            descriptor.State = std::make_shared<SystemState>();

            descriptor.Run =
                [fn = std::forward<Callable>(callable), state = descriptor.State,
                 binders = MakeBinders<Traits>(std::make_index_sequence<Traits::NUM_ARGS> {})](
                    World& world,
                    Commands& commands,
                    const RunContext& context,
                    ChangeBaseline baseline) mutable {
                    InvokeSystem<Fn, Traits>(
                        fn, binders,
                        world,
                        commands,
                        context,
                        *state,
                        baseline,
                        std::make_index_sequence<Traits::NUM_ARGS> {});
                };
            return descriptor;
        }

        template<typename Arg>
        inline constexpr bool IsEachContextArgV =
            std::is_same_v<Arg, EntityId> ||
            std::is_same_v<Arg, const RunContext&> ||
            std::is_same_v<Arg, const FrameInfo&> ||
            std::is_same_v<Arg, const FixedStepInfo&>;

        template<typename Arg>
        inline constexpr bool IsEachOptionalArgV = false;

        template<typename T>
        inline constexpr bool IsEachOptionalArgV<OptionalComponent<T>> = true;

        template<typename Arg>
        inline constexpr bool IsEachResourceArgV = false;

        template<typename T>
        inline constexpr bool IsEachResourceArgV<Resource<T>> = true;

        template<typename Arg>
        struct EachOptionalTerm;

        template<typename T>
        struct EachOptionalTerm<OptionalComponent<T>>
        {
            using Type = Optional<T>;
        };

        template<typename Arg>
        struct EachComponentTerm
        {
            static_assert(
                std::is_lvalue_reference_v<Arg>,
                "Schedule::Each parameters must be T&, const T&, EntityId, or a supported execution context.");
            using Component = std::remove_cvref_t<Arg>;
            static_assert(
                std::is_object_v<Component>,
                "Schedule::Each component parameters must refer to object types.");
            using Type = std::conditional_t<
                std::is_const_v<std::remove_reference_t<Arg>>,
                Read<Component>,
                Write<Component>>;
        };

        template<typename Traits, std::size_t Index, typename... Terms>
        [[nodiscard]] consteval auto BuildEachTypeList()
        {
            if constexpr (Index == Traits::NUM_ARGS)
            {
                return TypeList<Terms...> {};
            }
            else
            {
                using Arg = typename Traits::template ArgNType<Index>;
                if constexpr (IsEachContextArgV<Arg>)
                {
                    return BuildEachTypeList<Traits, Index + 1, Terms...>();
                }
                else if constexpr (IsEachResourceArgV<Arg>)
                {
                    return BuildEachTypeList<Traits, Index + 1, Terms...>();
                }
                else if constexpr (IsEachOptionalArgV<Arg>)
                {
                    using Term = typename EachOptionalTerm<Arg>::Type;
                    return BuildEachTypeList<Traits, Index + 1, Terms..., Term>();
                }
                else
                {
                    using Term = typename EachComponentTerm<Arg>::Type;
                    return BuildEachTypeList<Traits, Index + 1, Terms..., Term>();
                }
            }
        }

        template<typename Arg>
        struct EachPreboundArg
        {
            using Type = std::nullptr_t;

            [[nodiscard]] static Type Create(const RunContext&) noexcept
            {
                return nullptr;
            }
        };

        template<typename T>
        struct EachPreboundArg<Resource<T>>
        {
            using Type = Resource<T>;

            [[nodiscard]] static Type Create(const RunContext& context)
            {
                if (!context.Resources)
                {
                    throw std::logic_error(
                            "Resource parameters require a Simulation resource store.");
                }
                return Type {context.Resources->template Get<T>()};
            }
        };

        template<typename Traits, std::size_t... Indices>
        [[nodiscard]] auto MakeEachPreboundArgs(
                const RunContext& context,
                std::index_sequence<Indices...>)
        {
            return std::tuple<typename EachPreboundArg<
                    typename Traits::template ArgNType<Indices>>::Type...> {
                    EachPreboundArg<
                            typename Traits::template ArgNType<Indices>>::Create(context)...};
        }

        template<typename Arg>
        void DescribeEachArg(SystemDescriptor& descriptor)
        {
            if constexpr (IsEachResourceArgV<Arg>)
            {
                SystemParamBinder<Arg>::Describe(descriptor);
            }
        }

        template<typename Traits, std::size_t... Indices>
        void DescribeEachArgs(SystemDescriptor& descriptor,
                              std::index_sequence<Indices...>)
        {
            (DescribeEachArg<
                     typename Traits::template ArgNType<Indices>>(descriptor),
             ...);
            SortUnique(descriptor.ResourceReads);
            SortUnique(descriptor.ResourceWrites);
        }

        template<typename Arg>
        struct EachArgBinder
        {
            template<typename Row, typename Bound>
            [[nodiscard]] static decltype(auto) Get(
                    Row& row,
                    const RunContext&,
                    Bound&)
            {
                using Component = std::remove_cvref_t<Arg>;
                return row.template Get<Component>();
            }
        };

        template<>
        struct EachArgBinder<EntityId>
        {
            template<typename Row, typename Bound>
            [[nodiscard]] static EntityId Get(
                    Row& row,
                    const RunContext&,
                    Bound&)
            {
                return row.Entity();
            }
        };

        template<typename T>
        struct EachArgBinder<OptionalComponent<T>>
        {
            template<typename Row, typename Bound>
            [[nodiscard]] static OptionalComponent<T> Get(
                    Row& row,
                    const RunContext&,
                    Bound&)
            {
                return OptionalComponent<T> {row.template TryGet<T>()};
            }
        };

        template<typename T>
        struct EachArgBinder<Resource<T>>
        {
            template<typename Row>
            [[nodiscard]] static Resource<T> Get(
                    Row&,
                    const RunContext&,
                    Resource<T>& resource) noexcept
            {
                return resource;
            }
        };

        template<>
        struct EachArgBinder<const RunContext&>
        {
            template<typename Row, typename Bound>
            [[nodiscard]] static const RunContext& Get(
                    Row&,
                    const RunContext& context,
                    Bound&)
            {
                return context;
            }
        };

        template<>
        struct EachArgBinder<const FrameInfo&>
        {
            template<typename Row, typename Bound>
            [[nodiscard]] static const FrameInfo& Get(
                    Row&,
                    const RunContext& context,
                    Bound&)
            {
                return context.Frame;
            }
        };

        template<>
        struct EachArgBinder<const FixedStepInfo&>
        {
            template<typename Row, typename Bound>
            [[nodiscard]] static const FixedStepInfo& Get(
                    Row&,
                    const RunContext& context,
                    Bound&)
            {
                if (!context.IsFixedStep)
                {
                    throw std::logic_error(
                        "FixedStepInfo is only available during a fixed-step schedule.");
                }
                return context.FixedStep;
            }
        };

        template<typename Callable, typename Traits, typename Row,
                 typename BoundArgs, std::size_t... Indices>
        void InvokeEach(
                Callable&         callable,
                Row&              row,
                const RunContext& context,
                BoundArgs&        boundArgs,
                std::index_sequence<Indices...>)
        {
            callable(EachArgBinder<
                     typename Traits::template ArgNType<Indices>>::Get(row,
                                                                       context,
                                                                       std::get<Indices>(boundArgs))...);
        }

        template<typename Callable, typename... Terms>
        [[nodiscard]] SystemDescriptor MakeEachDescriptor(
            std::string_view name,
            Callable&& callable,
            TypeList<Terms...>)
        {
            using Fn = std::decay_t<Callable>;
            using Traits = typename EachCallableTraits<Fn>::Type;
            static_assert(
                std::is_void_v<typename Traits::ReturnType>,
                "Schedule::Each callables must return void.");

            SystemDescriptor descriptor {};
            descriptor.Name = std::string(name);
            DescribeQuery(descriptor, StaticQueryMetadata<Terms...>());
            DescribeEachArgs<Traits>(
                    descriptor,
                    std::make_index_sequence<Traits::NUM_ARGS> {});
            auto fn = std::make_shared<Fn>(std::forward<Callable>(callable));
            auto plan = std::make_shared<QueryPlan<Terms...>>();
            auto runtimeStats = std::make_shared<RuntimeQueryStats>();
            descriptor.QueryStats = runtimeStats;
            descriptor.Run =
                [fn, plan, runtimeStats](
                    World& world,
                    Commands&,
                    const RunContext& context,
                    ChangeBaseline baseline) {
                    Query<Terms...> query {world, baseline, plan};
                    auto            boundArgs = MakeEachPreboundArgs<Traits>(
                            context,
                            std::make_index_sequence<Traits::NUM_ARGS> {});
                    query.ForEach([&](auto row) {
                        InvokeEach<Fn, Traits>(
                                *fn,
                                row,
                                context,
                                boundArgs,
                                std::make_index_sequence<Traits::NUM_ARGS> {});
                    });
                    const auto& stats = query.LastRunStats();
                    runtimeStats->MatchedArchetypes.store(
                        stats.MatchedArchetypes,
                        std::memory_order_relaxed);
                    runtimeStats->ChunksVisited.store(
                        stats.ChunksVisited,
                        std::memory_order_relaxed);
                    runtimeStats->RowsVisited.store(
                        stats.RowsVisited,
                        std::memory_order_relaxed);
                };
            descriptor.ParallelRun =
                [fn, plan, runtimeStats](
                    World& world,
                    const RunContext& context,
                    ChangeBaseline baseline,
                    WorkerPool& workers,
                    NGIN::UIntSize minimumRows) {
                    Query<Terms...> query {world, baseline, plan};
                    auto            boundArgs = MakeEachPreboundArgs<Traits>(
                            context,
                            std::make_index_sequence<Traits::NUM_ARGS> {});
                    query.ForEachParallel(
                            workers,
                            minimumRows,
                            [&](auto row) {
                                InvokeEach<Fn, Traits>(
                                        *fn,
                                        row,
                                        context,
                                        boundArgs,
                                        std::make_index_sequence<Traits::NUM_ARGS> {});
                            });
                    const auto& stats = query.LastRunStats();
                    runtimeStats->MatchedArchetypes.store(
                        stats.MatchedArchetypes,
                        std::memory_order_relaxed);
                    runtimeStats->ChunksVisited.store(
                        stats.ChunksVisited,
                        std::memory_order_relaxed);
                    runtimeStats->RowsVisited.store(
                        stats.RowsVisited,
                        std::memory_order_relaxed);
                };
            return descriptor;
        }
    }

    class NGIN_ECS_API Schedule
    {
    public:
        Schedule() = default;
        Schedule(const Schedule&) = delete;
        Schedule& operator=(const Schedule&) = delete;
        Schedule(Schedule&&) = delete;
        Schedule& operator=(Schedule&&) = delete;

        void SetDiagnosticName(std::string_view name)
        {
            if (name.empty())
            {
                throw std::invalid_argument(
                    "ECS schedule diagnostic names cannot be empty.");
            }
            m_diagnosticName = std::string(name);
        }

        [[nodiscard]] std::string_view DiagnosticName() const noexcept
        {
            return m_diagnosticName;
        }

        template<typename Callable>
        [[nodiscard]] SystemId System(std::string_view name, Callable&& callable)
        {
            return AddSystemImpl(
                detail::MakeSystemDescriptor(
                    name,
                    std::forward<Callable>(callable),
                    false));
        }

        template<typename... Filters, typename Callable>
        [[nodiscard]] SystemId Each(std::string_view name, Callable&& callable)
        {
            static_assert(
                (detail::IsQueryTermV<Filters> && ...),
                "Schedule::Each explicit template arguments must be query terms such as Without<T>.");
            using Fn = std::decay_t<Callable>;
            using Traits = typename detail::EachCallableTraits<Fn>::Type;
            using Terms = decltype(
                detail::BuildEachTypeList<Traits, 0, Filters...>());
            return AddSystemImpl(detail::MakeEachDescriptor(
                name,
                std::forward<Callable>(callable),
                Terms {}));
        }

        void SetIterationPolicy(
            SystemId system,
            IterationPolicy policy,
            NGIN::UIntSize minimumRows = 4096)
        {
            ValidateSystemId(system);
            auto& descriptor = m_systems[system.Index()];
            if (policy == IterationPolicy::ParallelChunks &&
                !descriptor.ParallelRun)
            {
                throw std::invalid_argument(
                    "ParallelChunks is supported only by Schedule::Each systems.");
            }
            if (minimumRows == 0)
            {
                throw std::invalid_argument(
                    "Parallel chunk iteration requires a non-zero row threshold.");
            }
            descriptor.Iteration = policy;
            descriptor.ParallelMinimumRows = minimumRows;
        }

        [[nodiscard]] IterationPolicy SystemIterationPolicy(SystemId system) const
        {
            ValidateSystemId(system);
            return m_systems[system.Index()].Iteration;
        }

        template<typename Callable>
        [[nodiscard]] SystemId ExclusiveSystem(std::string_view name,
                                               Callable&& callable)
        {
            return AddSystemImpl(
                detail::MakeSystemDescriptor(
                    name,
                    std::forward<Callable>(callable),
                    true));
        }

        template<typename Callable>
        [[nodiscard]] SystemId MainThreadSystem(
            std::string_view name,
            Callable&& callable)
        {
            auto descriptor = detail::MakeSystemDescriptor(
                name,
                std::forward<Callable>(callable),
                false);
            descriptor.MainThread = true;
            return AddSystemImpl(std::move(descriptor));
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

        template<typename Condition>
        void RunIf(SystemId system, Condition&& condition)
        {
            ValidateSystemId(system);
            static_assert(
                std::is_invocable_r_v<bool, Condition&, const RunContext&>,
                "Schedule run conditions must be callable as bool(const RunContext&).");
            m_systems[system.Index()].Condition =
                std::forward<Condition>(condition);
            m_dirty = true;
        }

        template<typename Condition>
        void SetRunCondition(Condition&& condition)
        {
            static_assert(
                std::is_invocable_r_v<bool, Condition&, const RunContext&>,
                "Schedule conditions must be callable as bool(const RunContext&).");
            m_condition = std::forward<Condition>(condition);
        }

        [[nodiscard]] SystemGroupId CreateGroup(std::string_view name)
        {
            if (name.empty())
            {
                throw std::invalid_argument("ECS system group names cannot be empty.");
            }
            for (const auto& group : m_groups)
            {
                if (group.Name == name)
                {
                    throw std::invalid_argument(
                        "Duplicate ECS system group name: " + std::string(name));
                }
            }
            const auto id = SystemGroupId {
                static_cast<NGIN::UInt32>(m_groups.size())};
            m_groups.push_back({std::string(name), {}});
            return id;
        }

        void AddToGroup(SystemId system, SystemGroupId group)
        {
            ValidateSystemId(system);
            ValidateGroupId(group);
            auto& systems = m_groups[group.Index()].Systems;
            if (std::find(systems.begin(), systems.end(), system.Index()) == systems.end())
            {
                systems.push_back(system.Index());
            }
        }

        void BeforeGroup(SystemGroupId first, SystemGroupId second)
        {
            ValidateGroupId(first);
            ValidateGroupId(second);
            for (const auto source : m_groups[first.Index()].Systems)
            {
                for (const auto destination : m_groups[second.Index()].Systems)
                {
                    Before(SystemId {source}, SystemId {destination});
                }
            }
        }

        void AfterGroup(SystemGroupId first, SystemGroupId second)
        {
            BeforeGroup(second, first);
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

            m_executionConstraints.clear();
            for (const auto& [source, destination] : m_explicitEdges)
            {
                m_executionConstraints.push_back({
                    SystemId {static_cast<NGIN::UInt32>(source)},
                    SystemId {static_cast<NGIN::UInt32>(destination)},
                    ExecutionConstraintKind::ExplicitOrdering});
            }
            for (std::size_t left = 0; left < order.size(); ++left)
            {
                for (std::size_t right = left + 1; right < order.size(); ++right)
                {
                    const auto source = order[left];
                    const auto destination = order[right];
                    const auto& sourceSystem = m_systems[source];
                    const auto& destinationSystem = m_systems[destination];
                    if (ComponentConflicts(sourceSystem, destinationSystem))
                    {
                        m_executionConstraints.push_back({
                            SystemId {static_cast<NGIN::UInt32>(source)},
                            SystemId {static_cast<NGIN::UInt32>(destination)},
                            ExecutionConstraintKind::ComponentConflict});
                    }
                    if (ResourceConflicts(sourceSystem, destinationSystem))
                    {
                        m_executionConstraints.push_back({
                            SystemId {static_cast<NGIN::UInt32>(source)},
                            SystemId {static_cast<NGIN::UInt32>(destination)},
                            ExecutionConstraintKind::ResourceConflict});
                    }
                    if (RequiresBarrier(sourceSystem) ||
                        RequiresBarrier(destinationSystem))
                    {
                        m_executionConstraints.push_back({
                            SystemId {static_cast<NGIN::UInt32>(source)},
                            SystemId {static_cast<NGIN::UInt32>(destination)},
                            ExecutionConstraintKind::Barrier});
                    }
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

        RunResult Run(
            World& world,
            Executor& executor,
            const RunContext& context)
        {
            if (m_dirty)
            {
                Build();
            }

            if (context.ChangeVersion != world.CurrentChangeVersion())
            {
                throw std::invalid_argument(
                    "RunContext change version must match the world's current change version.");
            }
            m_lastExecutionMode = executor.Mode();
            if (m_condition && !m_condition(context))
            {
                return RunResult {.ChangeVersion = context.ChangeVersion};
            }
            return executor.Execute(*this, world, context);
        }

        RunResult Run(
            World& world,
            SerialExecutor& executor,
            const RunContext& context)
        {
            return Run(world, static_cast<Executor&>(executor), context);
        }

        [[nodiscard]] ExecutionMode LastExecutionMode() const noexcept
        {
            return m_lastExecutionMode;
        }

        [[nodiscard]] ScheduleProfile CaptureProfile(
            NGIN::UIntSize workerCount = 0) const
        {
            RequireBuiltDiagnostics();
            ScheduleProfile profile {};
            profile.Name = m_diagnosticName;
            profile.Executor = std::string(ExecutionModeName(m_lastExecutionMode));
            profile.WorkerCount = workerCount;
            profile.Stages.reserve(m_stages.size());
            for (NGIN::UIntSize stageIndex = 0;
                 stageIndex < m_stages.size();
                 ++stageIndex)
            {
                StageProfile stageProfile {};
                stageProfile.StageIndex = stageIndex;
                stageProfile.Systems.reserve(m_stages[stageIndex].size());
                for (const auto systemIndex : m_stages[stageIndex])
                {
                    const auto& system = m_systems[systemIndex];
                    SystemProfile systemProfile {};
                    systemProfile.Name = system.Name;
                    systemProfile.SystemIndex = systemIndex;
                    systemProfile.StageIndex = stageIndex;
                    systemProfile.DurationNanoseconds =
                        system.LastDurationNanoseconds;
                    systemProfile.CommandsRecorded = system.LastCommandCount;
                    systemProfile.Ran =
                        system.LastCondition == ConditionResult::Passed;
                    systemProfile.Failed = system.LastRunFailed;
                    systemProfile.ParallelChunks =
                        system.Iteration == IterationPolicy::ParallelChunks;
                    systemProfile.Structural = system.Structural;
                    systemProfile.MainThread = system.MainThread;
                    systemProfile.Barrier = RequiresBarrier(system);
                    if (system.QueryStats)
                    {
                        systemProfile.MatchedArchetypes =
                            system.QueryStats->MatchedArchetypes.load(
                                std::memory_order_relaxed);
                        systemProfile.ChunksVisited =
                            system.QueryStats->ChunksVisited.load(
                                std::memory_order_relaxed);
                        systemProfile.RowsVisited =
                            system.QueryStats->RowsVisited.load(
                                std::memory_order_relaxed);
                    }
                    profile.CommandsApplied += system.LastCommandCount;
                    if (m_lastExecutionMode == ExecutionMode::Serial)
                    {
                        stageProfile.DurationNanoseconds +=
                            system.LastDurationNanoseconds;
                    }
                    else
                    {
                        stageProfile.DurationNanoseconds = std::max(
                            stageProfile.DurationNanoseconds,
                            system.LastDurationNanoseconds);
                    }
                    stageProfile.Systems.push_back(std::move(systemProfile));
                }
                profile.DurationNanoseconds += stageProfile.DurationNanoseconds;
                profile.Stages.push_back(std::move(stageProfile));
            }
            return profile;
        }

        [[nodiscard]] NGIN::UInt64 SystemLastSuccessfulChangeVersion(
            SystemId id) const
        {
            ValidateSystemId(id);
            return m_systems[id.Index()].LastSuccessful.Version;
        }

    private:
        void BindWorld(World& world)
        {
            if (m_worldIdentity != world.m_identity)
            {
                m_worldIdentity = world.m_identity;
                m_boundSystems = 0;
                for (auto& system : m_systems)
                {
                    system.LastSuccessful = {};
                }
            }
            for (; m_boundSystems < m_systems.Size(); ++m_boundSystems)
            {
                for (const auto& filter : m_systems[m_boundSystems].Filters)
                {
                    world.TrackFilter(filter);
                }
            }
        }

        // All systems in a stage have disjoint writes. Give subsequent stages,
        // command playback and direct writes a later stamp, even on failure.
        struct StageClock
        {
            World& Target;
            detail::ChangeBaseline Baseline {Target.CurrentChangeVersion(), Target.m_writeSequence};

            explicit StageClock(World& world)
                : Target(world)
            {
                if (Baseline.Sequence == (std::numeric_limits<NGIN::UInt32>::max)()) [[unlikely]]
                {
                    world.WidenSequences();
                }
            }

            void Finish() noexcept
            {
                if (Target.m_writeSequence == Baseline.Sequence)
                {
                    ++Target.m_writeSequence;
                }
            }

            ~StageClock() { Finish(); }
        };

        RunResult RunSerial(
            World& world,
            const RunContext& context,
            ExecutionMode mode)
        {
            BindWorld(world);
            RunResult result {};
            result.ChangeVersion = context.ChangeVersion;
            Commands commands;
            for (const auto& stage : m_stages)
            {
                StageClock clock {world};
                for (const auto systemIndex : stage)
                {
                    auto& system = m_systems[systemIndex];
                    if (system.Condition && !system.Condition(context))
                    {
                        system.LastCondition = ConditionResult::Skipped;
                        continue;
                    }
                    system.LastCondition = ConditionResult::Passed;
                    system.LastRunFailed = false;
                    const auto commandCountBefore = commands.Size();
                    const bool profile =
                        context.Diagnostics != DiagnosticsMode::Disabled;
                    const auto started = profile
                        ? std::chrono::steady_clock::now()
                        : std::chrono::steady_clock::time_point {};
                    try
                    {
                        system.Run(
                            world,
                            commands,
                            context,
                            system.LastSuccessful);
                    }
                    catch (...)
                    {
                        system.LastDurationNanoseconds = profile
                            ? static_cast<NGIN::UInt64>(
                                  std::chrono::duration_cast<std::chrono::nanoseconds>(
                                      std::chrono::steady_clock::now() - started)
                                      .count())
                            : 0;
                        system.LastRunFailed = true;
                        throw;
                    }
                    system.LastDurationNanoseconds = profile
                        ? static_cast<NGIN::UInt64>(
                              std::chrono::duration_cast<std::chrono::nanoseconds>(
                                  std::chrono::steady_clock::now() - started)
                                  .count())
                        : 0;
                    system.LastCommandCount = commands.Size() - commandCountBefore;
                    if (!system.Structural)
                    {
                        system.LastSuccessful = clock.Baseline;
                        ++result.SystemsCompleted;
                    }
                }

                clock.Finish();
                result.CommandsApplied += commands.Size();
                commands.Flush(world);
                for (const auto systemIndex : stage)
                {
                    if (m_systems[systemIndex].Structural &&
                        m_systems[systemIndex].LastCondition == ConditionResult::Passed)
                    {
                        m_systems[systemIndex].LastSuccessful = clock.Baseline;
                        ++result.SystemsCompleted;
                    }
                }
            }
            m_lastExecutionMode = mode;
            return result;
        }

        RunResult RunParallel(
            World& world,
            const RunContext& context,
            ExecutionMode mode,
            detail::WorkerPool& workers)
        {
            BindWorld(world);
            RunResult result {};
            result.ChangeVersion = context.ChangeVersion;

            for (const auto& stage : m_stages)
            {
                StageClock clock {world};
                if (stage.size() == 1)
                {
                    auto& system = m_systems[stage.front()];
                    if (system.Iteration == IterationPolicy::ParallelChunks)
                    {
                        const bool shouldRun =
                            !system.Condition || system.Condition(context);
                        system.LastCondition = shouldRun
                                                   ? ConditionResult::Passed
                                                   : ConditionResult::Skipped;
                        if (!shouldRun)
                        {
                            continue;
                        }
                        system.LastRunFailed = false;
                        const bool profile =
                            context.Diagnostics != DiagnosticsMode::Disabled;
                        const auto started = profile
                            ? std::chrono::steady_clock::now()
                            : std::chrono::steady_clock::time_point {};
                        world.SetParallelQueries(true);
                        try
                        {
                            system.ParallelRun(
                                world,
                                context,
                                system.LastSuccessful,
                                workers,
                                system.ParallelMinimumRows);
                        }
                        catch (...)
                        {
                            world.SetParallelQueries(false);
                            system.LastRunFailed = true;
                            system.LastDurationNanoseconds = profile
                                ? static_cast<NGIN::UInt64>(
                                      std::chrono::duration_cast<
                                          std::chrono::nanoseconds>(
                                          std::chrono::steady_clock::now() - started)
                                          .count())
                                : 0;
                            m_lastExecutionMode = mode;
                            throw ExecutionError(
                                "Parallel ECS chunk system failed in: " +
                                    system.Name,
                                result);
                        }
                        world.SetParallelQueries(false);
                        system.LastDurationNanoseconds = profile
                            ? static_cast<NGIN::UInt64>(
                                  std::chrono::duration_cast<
                                      std::chrono::nanoseconds>(
                                      std::chrono::steady_clock::now() - started)
                                      .count())
                            : 0;
                        system.LastCommandCount = 0;
                        system.LastSuccessful = clock.Baseline;
                        ++result.SystemsCompleted;
                        continue;
                    }
                }

                std::vector<std::unique_ptr<Commands>> commandBuffers;
                std::vector<bool> ran;
                commandBuffers.reserve(stage.size());
                ran.reserve(stage.size());
                std::vector<std::exception_ptr> failures(stage.size());

                for (const auto systemIndex : stage)
                {
                    commandBuffers.push_back(std::make_unique<Commands>());
                    auto& system = m_systems[systemIndex];
                    const bool shouldRun =
                        !system.Condition || system.Condition(context);
                    ran.push_back(shouldRun);
                    system.LastCondition = shouldRun
                                               ? ConditionResult::Passed
                                               : ConditionResult::Skipped;
                }

                const auto runSystem = [&](std::size_t stageIndex) {
                    if (!ran[stageIndex])
                    {
                        return;
                    }
                    const auto systemIndex = stage[stageIndex];
                    auto& system = m_systems[systemIndex];
                    auto& commands = *commandBuffers[stageIndex];
                    system.LastRunFailed = false;
                    const bool profile =
                        context.Diagnostics != DiagnosticsMode::Disabled;
                    const auto started = profile
                        ? std::chrono::steady_clock::now()
                        : std::chrono::steady_clock::time_point {};
                    try
                    {
                        if (system.Iteration == IterationPolicy::ParallelChunks)
                        {
                            system.ParallelRun(
                                world,
                                context,
                                system.LastSuccessful,
                                workers,
                                system.ParallelMinimumRows);
                        }
                        else
                        {
                            system.Run(
                                world,
                                commands,
                                context,
                                system.LastSuccessful);
                        }
                    }
                    catch (...)
                    {
                        system.LastRunFailed = true;
                        failures[stageIndex] = std::current_exception();
                    }
                    system.LastDurationNanoseconds = profile
                        ? static_cast<NGIN::UInt64>(
                              std::chrono::duration_cast<std::chrono::nanoseconds>(
                                  std::chrono::steady_clock::now() - started)
                                  .count())
                        : 0;
                    system.LastCommandCount = commands.Size();
                };

                world.SetParallelQueries(true);
                try
                {
                    NGIN::UIntSize workerSystems = 0;
                    for (std::size_t stageIndex = 0;
                         stageIndex < stage.size();
                         ++stageIndex)
                    {
                        const auto& system = m_systems[stage[stageIndex]];
                        workerSystems += static_cast<NGIN::UIntSize>(
                            ran[stageIndex] &&
                            !system.Exclusive &&
                            !system.MainThread &&
                            system.Iteration != IterationPolicy::ParallelChunks);
                    }
                    if (workerSystems != 0)
                    {
                        workers.Execute(stage.size(), [&](NGIN::UIntSize stageIndex) {
                            const auto& system = m_systems[stage[stageIndex]];
                            if (!system.Exclusive && !system.MainThread &&
                                system.Iteration != IterationPolicy::ParallelChunks)
                            {
                                runSystem(stageIndex);
                            }
                        });
                    }
                    for (std::size_t stageIndex = 0;
                         stageIndex < stage.size();
                         ++stageIndex)
                    {
                        const auto& system = m_systems[stage[stageIndex]];
                        if (system.Exclusive || system.MainThread ||
                            system.Iteration == IterationPolicy::ParallelChunks)
                        {
                            runSystem(stageIndex);
                        }
                    }
                }
                catch (...)
                {
                    world.SetParallelQueries(false);
                    throw;
                }
                world.SetParallelQueries(false);

                std::string failureMessage;
                for (std::size_t index = 0; index < failures.size(); ++index)
                {
                    if (failures[index])
                    {
                        if (failureMessage.empty())
                        {
                            failureMessage = "Parallel ECS stage failed in:";
                        }
                        failureMessage += " ";
                        failureMessage += m_systems[stage[index]].Name;
                    }
                    else if (ran[index] && !m_systems[stage[index]].Structural)
                    {
                        m_systems[stage[index]].LastSuccessful = clock.Baseline;
                        ++result.SystemsCompleted;
                    }
                }

                if (!failureMessage.empty())
                {
                    m_lastExecutionMode = mode;
                    throw ExecutionError(std::move(failureMessage), result);
                }

                clock.Finish();
                for (std::size_t index = 0; index < commandBuffers.size(); ++index)
                {
                    const auto commandCount = commandBuffers[index]->Size();
                    try
                    {
                        commandBuffers[index]->Flush(world);
                    }
                    catch (...)
                    {
                        m_systems[stage[index]].LastRunFailed = true;
                        m_lastExecutionMode = mode;
                        throw ExecutionError(
                            "Parallel ECS command application failed in: " +
                                m_systems[stage[index]].Name,
                            result);
                    }
                    result.CommandsApplied += commandCount;
                    if (ran[index] && m_systems[stage[index]].Structural)
                    {
                        m_systems[stage[index]].LastSuccessful = clock.Baseline;
                        ++result.SystemsCompleted;
                    }
                }
            }
            m_lastExecutionMode = mode;
            return result;
        }

    public:

        [[nodiscard]] NGIN::UIntSize StageCount() const noexcept
        {
            return m_stages.size();
        }

        [[nodiscard]] NGIN::UIntSize StageSystemCount(NGIN::UIntSize stage) const
        {
            if (stage >= m_stages.size())
            {
                throw std::out_of_range("Schedule stage index is out of range.");
            }
            return m_stages[stage].size();
        }

        [[nodiscard]] SystemId StageSystemId(NGIN::UIntSize stage,
                                             NGIN::UIntSize index) const
        {
            if (stage >= m_stages.size() || index >= m_stages[stage].size())
            {
                throw std::out_of_range("Schedule stage system index is out of range.");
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
                    "Schedule diagnostics require a built plan.");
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

        [[nodiscard]] bool SystemRequiresMainThread(SystemId id) const
        {
            ValidateSystemId(id);
            return m_systems[id.Index()].MainThread;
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
                throw std::out_of_range("Schedule read-access index is out of range.");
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
                throw std::out_of_range("Schedule write-access index is out of range.");
            }
            return writes[index];
        }

        [[nodiscard]] ConditionResult SystemLastCondition(SystemId id) const
        {
            ValidateSystemId(id);
            return m_systems[id.Index()].LastCondition;
        }

        [[nodiscard]] NGIN::UInt64 SystemLastDurationNanoseconds(SystemId id) const
        {
            ValidateSystemId(id);
            return m_systems[id.Index()].LastDurationNanoseconds;
        }

        [[nodiscard]] NGIN::UIntSize SystemLastCommandCount(SystemId id) const
        {
            ValidateSystemId(id);
            return m_systems[id.Index()].LastCommandCount;
        }

        [[nodiscard]] bool SystemLastRunFailed(SystemId id) const
        {
            ValidateSystemId(id);
            return m_systems[id.Index()].LastRunFailed;
        }

        [[nodiscard]] NGIN::UIntSize SystemResourceReadCount(SystemId id) const
        {
            ValidateSystemId(id);
            return m_systems[id.Index()].ResourceReads.Size();
        }

        [[nodiscard]] NGIN::UIntSize SystemResourceWriteCount(SystemId id) const
        {
            ValidateSystemId(id);
            return m_systems[id.Index()].ResourceWrites.Size();
        }

        [[nodiscard]] NGIN::UIntSize ConstraintCount() const
        {
            RequireBuiltDiagnostics();
            return m_executionConstraints.size();
        }

        [[nodiscard]] const ExecutionConstraint& ConstraintAt(
            NGIN::UIntSize index) const
        {
            RequireBuiltDiagnostics();
            if (index >= m_executionConstraints.size())
            {
                throw std::out_of_range(
                    "Schedule execution-constraint index is out of range.");
            }
            return m_executionConstraints[index];
        }

        [[nodiscard]] std::string DiagnosticsText() const
        {
            RequireBuiltDiagnostics();
            std::ostringstream output;
            output << "schedule=\"" << m_diagnosticName << "\" executor="
                   << ExecutionModeName(m_lastExecutionMode)
                   << " systems=" << m_systems.Size()
                   << " stages=" << m_stages.size() << '\n';
            for (NGIN::UIntSize index = 0; index < m_systems.Size(); ++index)
            {
                const auto& system = m_systems[index];
                output << "system " << index << " name=\"" << system.Name
                       << "\" stage=" << m_stageBySystem[index]
                       << " durationNs=" << system.LastDurationNanoseconds
                       << " commands=" << system.LastCommandCount << '\n';
            }
            for (const auto& constraint : m_executionConstraints)
            {
                output << "edge " << constraint.Source.Index() << " -> "
                       << constraint.Destination.Index() << " reason="
                       << ConstraintKindName(constraint.Kind) << '\n';
            }
            return output.str();
        }

        [[nodiscard]] std::string DiagnosticsJson() const
        {
            RequireBuiltDiagnostics();
            std::ostringstream output;
            output << "{\"schemaVersion\":1,\"schedule\":\""
                   << EscapeJson(m_diagnosticName) << "\",\"executor\":\""
                   << ExecutionModeName(m_lastExecutionMode) << "\",\"systems\":[";
            for (NGIN::UIntSize index = 0; index < m_systems.Size(); ++index)
            {
                if (index != 0)
                {
                    output << ',';
                }
                const auto& system = m_systems[index];
                output << "{\"id\":" << index << ",\"name\":\""
                       << EscapeJson(system.Name) << "\",\"stage\":"
                       << m_stageBySystem[index] << ",\"durationNanoseconds\":"
                       << system.LastDurationNanoseconds << ",\"commandCount\":"
                       << system.LastCommandCount << '}';
            }
            output << "],\"constraints\":[";
            for (std::size_t index = 0; index < m_executionConstraints.size(); ++index)
            {
                if (index != 0)
                {
                    output << ',';
                }
                const auto& constraint = m_executionConstraints[index];
                output << "{\"source\":" << constraint.Source.Index()
                       << ",\"destination\":" << constraint.Destination.Index()
                       << ",\"reason\":\"" << ConstraintKindName(constraint.Kind)
                       << "\"}";
            }
            output << "]}";
            return output.str();
        }

        [[nodiscard]] std::string DiagnosticsDot() const
        {
            RequireBuiltDiagnostics();
            std::ostringstream output;
            output << "digraph Schedule {\n  label=\""
                   << EscapeJson(m_diagnosticName) << "\";\n";
            for (NGIN::UIntSize index = 0; index < m_systems.Size(); ++index)
            {
                output << "  s" << index << " [label=\""
                       << EscapeJson(m_systems[index].Name) << "\"];\n";
            }
            for (const auto& constraint : m_executionConstraints)
            {
                output << "  s" << constraint.Source.Index() << " -> s"
                       << constraint.Destination.Index() << " [label=\""
                       << ConstraintKindName(constraint.Kind) << "\"];\n";
            }
            output << "}\n";
            return output.str();
        }

        [[nodiscard]] NGIN::UIntSize ExplicitOrderingCount() const noexcept
        {
            return m_explicitEdges.size();
        }

        [[nodiscard]] SystemId ExplicitOrderingSource(NGIN::UIntSize index) const
        {
            if (index >= m_explicitEdges.size())
            {
                throw std::out_of_range("Schedule ordering index is out of range.");
            }
            return SystemId {static_cast<NGIN::UInt32>(m_explicitEdges[index].first)};
        }

        [[nodiscard]] SystemId ExplicitOrderingDestination(NGIN::UIntSize index) const
        {
            if (index >= m_explicitEdges.size())
            {
                throw std::out_of_range("Schedule ordering index is out of range.");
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
                throw std::overflow_error("ECS schedule system capacity is exhausted.");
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
                throw std::out_of_range("ECS SystemId is invalid for this schedule.");
            }
        }

        void ValidateGroupId(SystemGroupId id) const
        {
            if (!id || id.Index() >= m_groups.size())
            {
                throw std::out_of_range(
                    "ECS SystemGroupId is invalid for this schedule.");
            }
        }

        void RequireBuiltDiagnostics() const
        {
            if (m_dirty)
            {
                throw std::logic_error(
                    "Schedule diagnostics require a built plan.");
            }
        }

        [[nodiscard]] static std::string_view ExecutionModeName(
            ExecutionMode mode) noexcept
        {
            switch (mode)
            {
            case ExecutionMode::Serial:
                return "serial";
            case ExecutionMode::Parallel:
                return "parallel";
            case ExecutionMode::DeterministicParallel:
                return "deterministic-parallel";
            }
            return "unknown";
        }

        [[nodiscard]] static std::string_view ConstraintKindName(
            ExecutionConstraintKind kind) noexcept
        {
            switch (kind)
            {
            case ExecutionConstraintKind::ExplicitOrdering:
                return "explicit-ordering";
            case ExecutionConstraintKind::ComponentConflict:
                return "component-conflict";
            case ExecutionConstraintKind::ResourceConflict:
                return "resource-conflict";
            case ExecutionConstraintKind::Barrier:
                return "barrier";
            }
            return "unknown";
        }

        [[nodiscard]] static std::string EscapeJson(std::string_view value)
        {
            std::string escaped;
            escaped.reserve(value.size());
            for (const char character : value)
            {
                switch (character)
                {
                case '\\':
                    escaped += "\\\\";
                    break;
                case '"':
                    escaped += "\\\"";
                    break;
                case '\n':
                    escaped += "\\n";
                    break;
                case '\r':
                    escaped += "\\r";
                    break;
                case '\t':
                    escaped += "\\t";
                    break;
                default:
                    escaped += character;
                    break;
                }
            }
            return escaped;
        }

        [[nodiscard]] std::string BuildCycleMessage(
            const std::vector<std::size_t>& indegree,
            const std::vector<bool>& emitted) const
        {
            std::string message = "ECS schedule ordering cycle involving:";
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
            return ComponentConflicts(left, right) ||
                   ResourceConflicts(left, right) ||
                   Intersects(left.EventWrites, right.EventWrites) ||
                   (left.ImmediateEventBarrier &&
                    Intersects(left.EventWrites, right.EventReads)) ||
                   (right.ImmediateEventBarrier &&
                    Intersects(left.EventReads, right.EventWrites));
        }

        [[nodiscard]] static bool ComponentConflicts(
            const SystemDescriptor& left,
            const SystemDescriptor& right)
        {
            return Intersects(left.Writes, right.Writes) ||
                   Intersects(left.Writes, right.Reads) ||
                   Intersects(left.Reads, right.Writes);
        }

        [[nodiscard]] static bool ResourceConflicts(
            const SystemDescriptor& left,
            const SystemDescriptor& right)
        {
            return Intersects(left.ResourceWrites, right.ResourceWrites) ||
                   Intersects(left.ResourceWrites, right.ResourceReads) ||
                   Intersects(left.ResourceReads, right.ResourceWrites);
        }

        [[nodiscard]] static bool RequiresBarrier(const SystemDescriptor& system)
        {
            return system.Exclusive || system.MainThread || system.Structural ||
                   system.ImmediateEventBarrier;
        }

        NGIN::UInt64                                         m_worldIdentity {0};
        NGIN::UIntSize                                       m_boundSystems {0};
        NGIN::Containers::Vector<SystemDescriptor>          m_systems;
        struct SystemGroup
        {
            std::string Name;
            std::vector<NGIN::UInt32> Systems;
        };
        std::vector<SystemGroup>                             m_groups;
        std::vector<std::pair<std::size_t, std::size_t>>    m_explicitEdges;
        std::vector<ExecutionConstraint>                    m_executionConstraints;
        std::vector<std::size_t>                            m_stageBySystem;
        std::vector<std::vector<NGIN::UInt32>>              m_stages;
        bool                                                m_dirty {true};
        ExecutionMode                                       m_lastExecutionMode {
            ExecutionMode::Serial};
        std::move_only_function<bool(const RunContext&)>     m_condition;
        std::string                                          m_diagnosticName {
            "Schedule"};

        friend class SerialExecutor;
        friend class ParallelExecutor;
        friend class DeterministicParallelExecutor;
    };

    inline RunResult SerialExecutor::Execute(
        Schedule& schedule,
        World& world,
        const RunContext& context)
    {
        return schedule.RunSerial(world, context, Mode());
    }

    inline RunResult ParallelExecutor::Execute(
        Schedule& schedule,
        World& world,
        const RunContext& context)
    {
        return schedule.RunParallel(world, context, Mode(), m_workers);
    }

    inline RunResult DeterministicParallelExecutor::Execute(
        Schedule& schedule,
        World& world,
        const RunContext& context)
    {
        return schedule.RunParallel(world, context, Mode(), m_workers);
    }
}
