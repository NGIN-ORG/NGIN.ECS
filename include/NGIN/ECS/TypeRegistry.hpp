#pragma once

#include <NGIN/Primitives.hpp>
#include <NGIN/Hashing/FNV.hpp>
#include <NGIN/Meta/TypeName.hpp>
#include <NGIN/Meta/TypeTraits.hpp>

#include <cstddef>
#include <cstring>
#include <new>
#include <string_view>
#include <type_traits>
#include <utility>

namespace NGIN::ECS
{
    using TypeId = NGIN::UInt64;

    using CopyConstructFn     = void (*)(void* destination, const void* source);
    using MoveConstructFn     = void (*)(void* destination, void* source);
    using RelocateConstructFn = void (*)(void* destination, void* source) noexcept;
    using MigrateFn           = void (*)(void* destination, NGIN::UIntSize destinationRow,
                                       void* source, NGIN::UIntSize row, NGIN::UIntSize last) noexcept;
    using DestroyFn           = void (*)(void* instance) noexcept;

    template<typename T>
    [[nodiscard]] inline TypeId GetTypeId() noexcept
    {
        using Component = std::remove_cvref_t<T>;
        static const TypeId kId = [] {
            const auto sv = NGIN::Meta::TypeName<Component>::qualifiedName;
            return NGIN::Hashing::FNV1a64(sv.data(), sv.size());
        }();
        return kId;
    }

    struct ComponentInfo
    {
        TypeId              id {0};
        NGIN::UIntSize      Size {0};
        NGIN::UIntSize      Align {1};
        bool                IsPOD {false};
        bool                IsEmpty {false};
        bool                IsBitwiseRelocatable {false};
        bool                IsNothrowCopyConstructible {false};
        bool                IsNothrowMoveConstructible {false};
        std::string_view    Name {};
        CopyConstructFn     CopyConstruct {nullptr};
        MoveConstructFn     MoveConstruct {nullptr};
        RelocateConstructFn RelocateConstruct {nullptr};
        DestroyFn           Destroy {nullptr};
        MigrateFn           Migrate {nullptr};
    };

    namespace detail
    {
        [[nodiscard]] inline bool ComponentMetadataCompatible(
            const ComponentInfo& left,
            const ComponentInfo& right) noexcept
        {
            return left.id == right.id &&
                   left.Size == right.Size &&
                   left.Align == right.Align &&
                   left.IsPOD == right.IsPOD &&
                   left.IsEmpty == right.IsEmpty &&
                   left.IsBitwiseRelocatable == right.IsBitwiseRelocatable &&
                   left.IsNothrowCopyConstructible == right.IsNothrowCopyConstructible &&
                   left.IsNothrowMoveConstructible == right.IsNothrowMoveConstructible &&
                   left.Name == right.Name &&
                   static_cast<bool>(left.CopyConstruct) == static_cast<bool>(right.CopyConstruct) &&
                   static_cast<bool>(left.MoveConstruct) == static_cast<bool>(right.MoveConstruct) &&
                   static_cast<bool>(left.RelocateConstruct) == static_cast<bool>(right.RelocateConstruct) &&
                   static_cast<bool>(left.Migrate) == static_cast<bool>(right.Migrate) &&
                   static_cast<bool>(left.Destroy) == static_cast<bool>(right.Destroy);
        }

        template<typename T>
        inline void CopyConstructImpl(void* destination, const void* source)
        {
            ::new (destination) T(*static_cast<const T*>(source));
        }

        template<typename T>
        inline void MoveConstructImpl(void* destination, void* source)
        {
            if constexpr (std::is_move_constructible_v<T>)
            {
                ::new (destination) T(std::move(*static_cast<T*>(source)));
            }
            else
            {
                ::new (destination) T(*static_cast<const T*>(source));
            }
        }

        template<typename T>
        inline void RelocateConstructImpl(void* destination, void* source) noexcept
        {
            if constexpr (NGIN::Meta::TypeTraits<T>::IsBitwiseRelocatable())
            {
                std::memcpy(destination, source, sizeof(T));
                return;
            }
            else if constexpr (std::is_nothrow_move_constructible_v<T>)
            {
                ::new (destination) T(std::move(*static_cast<T*>(source)));
            }
            else
            {
                static_assert(std::is_nothrow_copy_constructible_v<T>);
                ::new (destination) T(*static_cast<const T*>(source));
            }
            if constexpr (!std::is_trivially_destructible_v<T>)
            {
                static_cast<T*>(source)->~T();
            }
        }

        template<typename T>
        inline void BitwiseCopyImpl(void* destination, const void* source)
        {
            std::memcpy(destination, source, sizeof(T));
        }

        template<typename T>
        inline void BitwiseMoveImpl(void* destination, void* source)
        {
            std::memcpy(destination, source, sizeof(T));
        }

        template<typename T>
        inline void MigrateImpl(void* destination, NGIN::UIntSize destinationRow, void* source,
                                NGIN::UIntSize row, NGIN::UIntSize last) noexcept
        {
            auto* data = static_cast<std::byte*>(source);
            auto* value = data + row * sizeof(T);
            RelocateConstructImpl<T>(static_cast<std::byte*>(destination) + destinationRow * sizeof(T), value);
            if (row != last)
            {
                RelocateConstructImpl<T>(value, data + last * sizeof(T));
            }
        }

        template<typename T>
        inline void DestroyImpl(void* instance) noexcept
        {
            if constexpr (!std::is_trivially_destructible_v<T>)
            {
                static_cast<T*>(instance)->~T();
            }
        }
    }// namespace detail

    template<typename T>
    [[nodiscard]] inline ComponentInfo DescribeComponent() noexcept
    {
        using Component = std::remove_cvref_t<T>;
        static_assert(std::is_object_v<Component>, "ECS components must be object types.");
        static_assert(std::is_destructible_v<Component>, "ECS components must be destructible.");
        static_assert(std::is_nothrow_destructible_v<Component>,
                      "ECS component destructors must be noexcept.");
        static_assert(std::is_move_constructible_v<Component> || std::is_copy_constructible_v<Component>,
                      "ECS components must be move-constructible or copy-constructible.");
        static_assert(
            NGIN::Meta::TypeTraits<Component>::IsBitwiseRelocatable() ||
            std::is_nothrow_move_constructible_v<Component> ||
            std::is_nothrow_copy_constructible_v<Component>,
            "ECS components must be bitwise relocatable, nothrow move-constructible, "
            "or nothrow copy-constructible.");

        ComponentInfo info {};
        info.id                   = GetTypeId<Component>();
        info.Size                 = sizeof(Component);
        info.Align                = alignof(Component);
        info.IsPOD                = std::is_trivially_copyable_v<Component> && std::is_trivially_destructible_v<Component>;
        info.IsEmpty              = std::is_empty_v<Component>;
        info.IsBitwiseRelocatable = NGIN::Meta::TypeTraits<Component>::IsBitwiseRelocatable();
        info.IsNothrowCopyConstructible =
            std::is_nothrow_copy_constructible_v<Component>;
        info.IsNothrowMoveConstructible =
            std::is_nothrow_move_constructible_v<Component>;
        info.Name                 = NGIN::Meta::TypeName<Component>::qualifiedName;

        if constexpr (!std::is_empty_v<Component>)
        {
            info.RelocateConstruct = &detail::RelocateConstructImpl<Component>;
            info.Migrate = &detail::MigrateImpl<Component>;

            if constexpr (std::is_copy_constructible_v<Component>)
            {
                info.CopyConstruct = &detail::CopyConstructImpl<Component>;
            }
            if constexpr (std::is_move_constructible_v<Component>)
            {
                info.MoveConstruct = &detail::MoveConstructImpl<Component>;
            }
            info.Destroy = &detail::DestroyImpl<Component>;
        }
        return info;
    }

    namespace detail
    {
        template<typename T, typename IdPolicy>
        [[nodiscard]] inline ComponentInfo DescribeComponentWithIdPolicy() noexcept
        {
            using Component = std::remove_cvref_t<T>;
            auto info = DescribeComponent<Component>();
            info.id = IdPolicy::template Get<Component>();
            return info;
        }

        // Add and Set accept an optional explicit component type. Preserve
        // exact type checking when supplied, including for deferred commands.
        template<typename T, typename Value>
        using ComponentFor = std::remove_cvref_t<std::conditional_t<std::is_void_v<T>, Value, T>>;

        template<typename T, typename... Others>
        inline constexpr bool IsDifferentFromAll =
            (!std::is_same_v<std::remove_cvref_t<T>, std::remove_cvref_t<Others>> && ...);

        template<typename... Components>
        struct UniqueComponents;

        template<>
        struct UniqueComponents<>
        {
            static inline constexpr bool Value = true;
        };

        template<typename First, typename... Rest>
        struct UniqueComponents<First, Rest...>
        {
            static inline constexpr bool Value =
                IsDifferentFromAll<First, Rest...> && UniqueComponents<Rest...>::Value;
        };

        template<typename... Components>
        inline constexpr bool UniqueComponentsV = UniqueComponents<Components...>::Value;
    }
}// namespace NGIN::ECS
