#pragma once

#include <NGIN/ECS/Export.hpp>
#include <NGIN/ECS/World.hpp>
#include <NGIN/Containers/Vector.hpp>

#include <array>
#include <cstddef>
#include <limits>
#include <memory_resource>
#include <new>
#include <stdexcept>
#include <tuple>
#include <type_traits>
#include <utility>

namespace NGIN::ECS
{
    class Commands;

    class DeferredEntity final
    {
    public:
        DeferredEntity() noexcept = default;

        [[nodiscard]] explicit operator bool() const noexcept
        {
            return m_owner != nullptr;
        }

        [[nodiscard]] auto operator<=>(const DeferredEntity&) const noexcept = default;

    private:
        DeferredEntity(const Commands* owner,
                       NGIN::UInt64 generation,
                       NGIN::UIntSize index) noexcept
            : m_owner(owner), m_generation(generation), m_index(index)
        {
        }

        const Commands* m_owner {nullptr};
        NGIN::UInt64    m_generation {0};
        NGIN::UIntSize  m_index {0};

        friend class Commands;
    };

    class NGIN_ECS_API Commands
    {
    public:
        Commands() = default;
        Commands(const Commands&) = delete;
        Commands& operator=(const Commands&) = delete;
        Commands(Commands&&) = delete;
        Commands& operator=(Commands&&) = delete;

        ~Commands()
        {
            Clear();
        }

        template<typename... Cs>
        DeferredEntity Spawn(Cs&&... components)
        {
            static_assert(detail::UniqueComponentsV<Cs...>,
                          "Commands::Spawn cannot contain duplicate component types.");
            const auto deferredIndex = m_deferredEntities.Size();
            m_deferredEntities.EmplaceBack(NullEntityId);
            using Operation = SpawnOperation<std::decay_t<Cs>...>;
            try
            {
                StoreOperation<Operation>(
                    deferredIndex,
                    std::forward<Cs>(components)...);
            }
            catch (...)
            {
                m_deferredEntities.PopBack();
                throw;
            }
            return DeferredEntity {this, m_generation, deferredIndex};
        }

        void Despawn(EntityId entity)
        {
            StoreOperation<DespawnOperation>(MakeTarget(entity));
        }

        void Despawn(DeferredEntity entity)
        {
            StoreOperation<DespawnOperation>(MakeTarget(entity));
        }

        template<typename T, typename U>
        void Add(EntityId entity, U&& value)
        {
            StoreAdd<T>(MakeTarget(entity), std::forward<U>(value));
        }

        template<typename T, typename U>
        void Add(DeferredEntity entity, U&& value)
        {
            StoreAdd<T>(MakeTarget(entity), std::forward<U>(value));
        }

        template<typename T>
        void Remove(EntityId entity)
        {
            StoreOperation<RemoveOperation<T>>(MakeTarget(entity));
        }

        template<typename T>
        void Remove(DeferredEntity entity)
        {
            StoreOperation<RemoveOperation<T>>(MakeTarget(entity));
        }

        template<typename T, typename U>
        void Set(EntityId entity, U&& value)
        {
            StoreSet<T>(MakeTarget(entity), std::forward<U>(value));
        }

        template<typename T, typename U>
        void Set(DeferredEntity entity, U&& value)
        {
            StoreSet<T>(MakeTarget(entity), std::forward<U>(value));
        }

        void Clear() noexcept
        {
            if (m_flushing || m_clearing)
            {
                return;
            }

            m_clearing = true;
            for (NGIN::UIntSize index = 0; index < m_records.Size(); ++index)
            {
                DestroyRecord(m_records[index]);
            }
            m_records.Clear();
            InvalidateDeferredEntities();
            m_arena.release();
            m_clearing = false;
        }

        void Flush(World& world)
        {
            if (m_flushing)
            {
                throw std::logic_error("Commands::Flush cannot be called reentrantly.");
            }

            world.BeginCommandApplication();
            m_flushing = true;
            NGIN::UIntSize index = 0;
            try
            {
                for (; index < m_records.Size(); ++index)
                {
                    auto& record = m_records[index];
                    record.Apply(record.Payload, world, *this);
                    DestroyRecord(record);
                }
            }
            catch (...)
            {
                for (; index < m_records.Size(); ++index)
                {
                    DestroyRecord(m_records[index]);
                }
                m_records.Clear();
                InvalidateDeferredEntities();
                m_arena.release();
                m_flushing = false;
                world.EndCommandApplication();
                throw;
            }

            m_records.Clear();
            InvalidateDeferredEntities();
            m_arena.release();
            m_flushing = false;
            world.EndCommandApplication();
        }

        [[nodiscard]] NGIN::UIntSize Size() const noexcept
        {
            return m_records.Size();
        }

        void Reserve(NGIN::UIntSize operationCount)
        {
            if (m_flushing || m_clearing)
            {
                throw std::logic_error(
                    "Commands cannot be reserved while flushing or clearing.");
            }
            m_records.Reserve(operationCount);
            m_deferredEntities.Reserve(operationCount);
        }

    private:
        struct EntityTarget
        {
            EntityId       Live {};
            DeferredEntity Deferred {};
            bool           IsDeferred {false};
        };

        using ApplyFn = void (*)(void* payload, World& world, Commands& commands);
        using DestroyFn = void (*)(void* payload) noexcept;

        struct Record
        {
            void*          Payload {nullptr};
            ApplyFn        Apply {nullptr};
            DestroyFn      Destroy {nullptr};
        };

        template<typename... Cs>
        struct SpawnOperation
        {
            template<typename... Args>
            SpawnOperation(NGIN::UIntSize deferredIndex, Args&&... components)
                : DeferredIndex(deferredIndex),
                  Components(std::forward<Args>(components)...)
            {
            }

            NGIN::UIntSize DeferredIndex {0};
            std::tuple<Cs...> Components;
        };

        struct DespawnOperation
        {
            explicit DespawnOperation(EntityTarget entity)
                : Entity(entity)
            {
            }

            EntityTarget Entity {};
        };

        template<typename T, typename U>
        struct AddOperation
        {
            AddOperation(EntityTarget entity, U&& value)
                : Entity(entity), Value(std::forward<U>(value))
            {
            }

            EntityTarget Entity {};
            U            Value;
        };

        template<typename T>
        struct RemoveOperation
        {
            explicit RemoveOperation(EntityTarget entity)
                : Entity(entity)
            {
            }

            EntityTarget Entity {};
        };

        template<typename T, typename U>
        struct SetOperation
        {
            SetOperation(EntityTarget entity, U&& value)
                : Entity(entity), Value(std::forward<U>(value))
            {
            }

            EntityTarget Entity {};
            U            Value;
        };

        template<typename Operation>
        struct OperationInvoker;

        template<typename Operation>
        static void DestroyPayload(void* payload) noexcept
        {
            static_cast<Operation*>(payload)->~Operation();
        }

        template<typename Operation, typename... Args>
        void StoreOperation(Args&&... args)
        {
            if (m_flushing || m_clearing)
            {
                throw std::logic_error("Commands cannot record operations while flushing or clearing.");
            }

            void* payload = m_arena.allocate(sizeof(Operation), alignof(Operation));

            try
            {
                ::new (payload) Operation(std::forward<Args>(args)...);
            }
            catch (...)
            {
                throw;
            }

            Record record {
                .Payload = payload,
                .Apply = &OperationInvoker<Operation>::Apply,
                .Destroy = &DestroyPayload<Operation>,
            };

            try
            {
                m_records.EmplaceBack(record);
            }
            catch (...)
            {
                DestroyRecord(record);
                throw;
            }
        }

        template<typename T, typename U>
        void StoreAdd(EntityTarget entity, U&& value)
        {
            using Value = std::decay_t<U>;
            static_assert(std::is_same_v<std::remove_cvref_t<T>, Value>,
                          "Commands::Add requires the value type to match the component type.");
            StoreOperation<AddOperation<std::remove_cvref_t<T>, Value>>(
                entity,
                std::forward<U>(value));
        }

        template<typename T, typename U>
        void StoreSet(EntityTarget entity, U&& value)
        {
            using Value = std::decay_t<U>;
            static_assert(std::is_same_v<std::remove_cvref_t<T>, Value>,
                          "Commands::Set requires the value type to match the component type.");
            StoreOperation<SetOperation<std::remove_cvref_t<T>, Value>>(
                entity,
                std::forward<U>(value));
        }

        static EntityTarget MakeTarget(EntityId entity) noexcept
        {
            return EntityTarget {
                .Live = entity,
                .Deferred = {},
                .IsDeferred = false,
            };
        }

        EntityTarget MakeTarget(DeferredEntity entity) const
        {
            ValidateDeferredEntity(entity);
            return EntityTarget {
                .Live = {},
                .Deferred = entity,
                .IsDeferred = true,
            };
        }

        void ValidateDeferredEntity(DeferredEntity entity) const
        {
            if (entity.m_owner != this ||
                entity.m_generation != m_generation ||
                entity.m_index >= m_deferredEntities.Size())
            {
                throw std::invalid_argument(
                    "DeferredEntity does not belong to the active Commands buffer.");
            }
        }

        [[nodiscard]] EntityId Resolve(EntityTarget target) const
        {
            if (!target.IsDeferred)
            {
                return target.Live;
            }
            ValidateDeferredEntity(target.Deferred);
            const auto resolved = m_deferredEntities[target.Deferred.m_index];
            if (IsNull(resolved))
            {
                throw std::logic_error(
                    "DeferredEntity was targeted before its spawn operation completed.");
            }
            return resolved;
        }

        void DestroyRecord(Record& record) noexcept
        {
            if (!record.Payload)
            {
                return;
            }
            record.Destroy(record.Payload);
            record.Payload = nullptr;
        }

        void InvalidateDeferredEntities() noexcept
        {
            m_deferredEntities.Clear();
            if (m_generation == (std::numeric_limits<NGIN::UInt64>::max)())
            {
                m_generation = 1;
            }
            else
            {
                ++m_generation;
            }
        }

        std::array<std::byte, 4096>           m_inlineStorage {};
        std::pmr::monotonic_buffer_resource  m_arena {
            m_inlineStorage.data(),
            m_inlineStorage.size()};
        NGIN::Containers::Vector<Record>     m_records;
        NGIN::Containers::Vector<EntityId>   m_deferredEntities;
        NGIN::UInt64                         m_generation {1};
        bool                                 m_flushing {false};
        bool                                 m_clearing {false};
    };

    template<typename... Cs>
    struct Commands::OperationInvoker<Commands::SpawnOperation<Cs...>>
    {
        static void Apply(void* payload, World& world, Commands& commands)
        {
            auto& operation = *static_cast<Commands::SpawnOperation<Cs...>*>(payload);
            const auto entity = std::apply([&](auto&... components) {
                return world.Spawn(std::move(components)...);
            }, operation.Components);
            commands.m_deferredEntities[operation.DeferredIndex] = entity;
        }
    };

    template<>
    struct Commands::OperationInvoker<Commands::DespawnOperation>
    {
        static void Apply(void* payload, World& world, Commands& commands)
        {
            const auto target =
                static_cast<Commands::DespawnOperation*>(payload)->Entity;
            world.Despawn(commands.Resolve(target));
        }
    };

    template<typename T, typename U>
    struct Commands::OperationInvoker<Commands::AddOperation<T, U>>
    {
        static void Apply(void* payload, World& world, Commands& commands)
        {
            auto& operation = *static_cast<Commands::AddOperation<T, U>*>(payload);
            world.template Add<T>(
                commands.Resolve(operation.Entity),
                std::move(operation.Value));
        }
    };

    template<typename T>
    struct Commands::OperationInvoker<Commands::RemoveOperation<T>>
    {
        static void Apply(void* payload, World& world, Commands& commands)
        {
            const auto target =
                static_cast<Commands::RemoveOperation<T>*>(payload)->Entity;
            (void)world.template Remove<T>(commands.Resolve(target));
        }
    };

    template<typename T, typename U>
    struct Commands::OperationInvoker<Commands::SetOperation<T, U>>
    {
        static void Apply(void* payload, World& world, Commands& commands)
        {
            auto& operation = *static_cast<Commands::SetOperation<T, U>*>(payload);
            world.template Set<T>(
                commands.Resolve(operation.Entity),
                std::move(operation.Value));
        }
    };
}
