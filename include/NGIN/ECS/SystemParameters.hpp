#pragma once

#include <NGIN/ECS/TypeRegistry.hpp>

#include <memory>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace NGIN::ECS
{
    template<typename T>
    class Resource
    {
    public:
        using ValueType = std::remove_const_t<T>;

        explicit Resource(T& value) noexcept
            : m_value(&value)
        {
        }

        [[nodiscard]] T& Get() const noexcept { return *m_value; }
        [[nodiscard]] T* operator->() const noexcept { return m_value; }
        [[nodiscard]] T& operator*() const noexcept { return *m_value; }

    private:
        T* m_value {nullptr};
    };

    template<typename T>
    class Local
    {
    public:
        explicit Local(T& value) noexcept
            : m_value(&value)
        {
        }

        [[nodiscard]] T& Get() const noexcept { return *m_value; }
        [[nodiscard]] T* operator->() const noexcept { return m_value; }
        [[nodiscard]] T& operator*() const noexcept { return *m_value; }

    private:
        T* m_value {nullptr};
    };

    template<typename T>
    class EventReader
    {
    public:
        EventReader() noexcept = default;
        explicit EventReader(std::span<const T> events) noexcept
            : m_events(events)
        {
        }

        [[nodiscard]] auto begin() const noexcept { return m_events.begin(); }
        [[nodiscard]] auto end() const noexcept { return m_events.end(); }
        [[nodiscard]] bool Empty() const noexcept { return m_events.empty(); }
        [[nodiscard]] NGIN::UIntSize Size() const noexcept { return m_events.size(); }
        [[nodiscard]] const T& operator[](NGIN::UIntSize index) const
        {
            return m_events[index];
        }

    private:
        std::span<const T> m_events;
    };

    template<typename T>
    class EventWriter
    {
    public:
        explicit EventWriter(std::vector<T>& events) noexcept
            : m_events(&events)
        {
        }

        template<typename U>
        void Send(U&& event)
        {
            m_events->emplace_back(std::forward<U>(event));
        }

    private:
        std::vector<T>* m_events {nullptr};
    };

    template<typename T>
    class ImmediateEventWriter
    {
    public:
        explicit ImmediateEventWriter(std::vector<T>& events) noexcept
            : m_events(&events)
        {
        }

        template<typename U>
        void Send(U&& event)
        {
            m_events->emplace_back(std::forward<U>(event));
        }

    private:
        std::vector<T>* m_events {nullptr};
    };

    namespace detail
    {
        struct StoredValue
        {
            virtual ~StoredValue() = default;
        };

        template<typename T>
        struct TypedStoredValue final : StoredValue
        {
            template<typename U>
            explicit TypedStoredValue(U&& value)
                : Value(std::forward<U>(value))
            {
            }

            T Value;
        };

        class ResourceStore
        {
        public:
            template<typename T>
            void Insert(T&& value)
            {
                using Value = std::remove_cvref_t<T>;
                m_values[GetTypeId<Value>()] =
                    std::make_unique<TypedStoredValue<Value>>(
                        std::forward<T>(value));
                ++m_generation;
            }

            template<typename T>
            [[nodiscard]] bool Contains() const noexcept
            {
                return m_values.contains(GetTypeId<std::remove_cv_t<T>>());
            }

            template<typename T>
            [[nodiscard]] T& Get() const
            {
                using Value = std::remove_const_t<T>;
                const auto found = m_values.find(GetTypeId<Value>());
                if (found == m_values.end())
                {
                    throw std::out_of_range("Required ECS resource is not registered.");
                }
                auto* stored = static_cast<TypedStoredValue<Value>*>(found->second.get());
                if constexpr (std::is_const_v<T>)
                {
                    return static_cast<const Value&>(stored->Value);
                }
                else
                {
                    return stored->Value;
                }
            }

            [[nodiscard]] NGIN::UInt64 Generation() const noexcept
            {
                return m_generation;
            }

        private:
            std::unordered_map<TypeId, std::unique_ptr<StoredValue>> m_values;
            NGIN::UInt64 m_generation {1};
        };

        class LocalStore
        {
        public:
            template<typename T>
            [[nodiscard]] T& GetOrCreate()
            {
                static_assert(
                    std::is_default_constructible_v<T>,
                    "Local<T> requires T to be default constructible.");
                const auto type = GetTypeId<T>();
                const auto found = m_values.find(type);
                if (found != m_values.end())
                {
                    return static_cast<TypedStoredValue<T>*>(found->second.get())->Value;
                }
                auto stored = std::make_unique<TypedStoredValue<T>>(T {});
                auto* result = &stored->Value;
                m_values.emplace(type, std::move(stored));
                return *result;
            }

        private:
            std::unordered_map<TypeId, std::unique_ptr<StoredValue>> m_values;
        };

        struct EventChannelBase
        {
            virtual ~EventChannelBase() = default;
            virtual void AdvanceBoundary() = 0;
        };

        template<typename T>
        struct EventChannel final : EventChannelBase
        {
            void AdvanceBoundary() override
            {
                Current = std::move(Pending);
                Pending.clear();
            }

            std::vector<T> Current;
            std::vector<T> Pending;
        };

        class EventStore
        {
        public:
            void AdvanceBoundary()
            {
                for (auto& [type, channel] : m_channels)
                {
                    static_cast<void>(type);
                    channel->AdvanceBoundary();
                }
            }

            template<typename T>
            [[nodiscard]] EventChannel<T>& Channel()
            {
                const auto type = GetTypeId<T>();
                const auto found = m_channels.find(type);
                if (found != m_channels.end())
                {
                    return *static_cast<EventChannel<T>*>(found->second.get());
                }
                auto channel = std::make_unique<EventChannel<T>>();
                auto* result = channel.get();
                m_channels.emplace(type, std::move(channel));
                return *result;
            }

        private:
            std::unordered_map<TypeId, std::unique_ptr<EventChannelBase>> m_channels;
        };

        struct SystemState
        {
            LocalStore Locals;
        };
    }
}
