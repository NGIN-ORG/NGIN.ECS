/// @file TypeRegistryTests.cpp
/// @brief Tests for component type description and TypeId.

#include <catch2/catch_test_macros.hpp>

#include <NGIN/ECS/TypeRegistry.hpp>
#include <NGIN/ECS/World.hpp>

namespace
{
    struct PODType
    {
        int a;
        float b;
    };
    struct NonPOD
    {
        NonPOD() {}
        ~NonPOD() {}
        NonPOD(const NonPOD&) noexcept {}
        NonPOD& operator=(const NonPOD&) { return *this; }
        int x;
    };
    struct TagType {};

    struct OtherType
    {
        double Value;
    };

    struct CollidingTypeIdPolicy
    {
        template<typename>
        [[nodiscard]] static NGIN::ECS::TypeId Get() noexcept
        {
            return 42;
        }
    };
}

template<>
NGIN::ECS::TypeId NGIN::ECS::GetTypeId<OtherType>() noexcept
{
    return GetTypeId<PODType>();
}

TEST_CASE("Type IDs are unique", "[ECS][TypeRegistry]")
{
    const auto id1 = NGIN::ECS::GetTypeId<PODType>();
    const auto id2 = NGIN::ECS::GetTypeId<NonPOD>();
    CHECK(id1 != id2);
    CHECK(NGIN::ECS::GetTypeId<const PODType&>() == id1);
}

TEST_CASE("Component descriptions distinguish POD, non-POD, and tags", "[ECS][TypeRegistry]")
{
    const auto i1 = NGIN::ECS::DescribeComponent<PODType>();
    CHECK(i1.IsPOD);
    CHECK_FALSE(i1.IsEmpty);
    CHECK(i1.IsBitwiseRelocatable);
    CHECK_FALSE(i1.Name.empty());
    CHECK(i1.CopyConstruct != nullptr);
    CHECK(i1.MoveConstruct != nullptr);
    CHECK(i1.RelocateConstruct != nullptr);
    CHECK(i1.Migrate != nullptr);
    CHECK(i1.Size == sizeof(PODType));
    CHECK(i1.Align == alignof(PODType));

    const auto i2 = NGIN::ECS::DescribeComponent<NonPOD>();
    CHECK_FALSE(i2.IsPOD);
    CHECK_FALSE(i2.IsEmpty);
    CHECK(i2.CopyConstruct != nullptr);
    CHECK(i2.MoveConstruct != nullptr);
    CHECK(i2.RelocateConstruct != nullptr);
    CHECK(i2.Destroy != nullptr);
    CHECK(i2.Migrate != nullptr);

    const auto tag = NGIN::ECS::DescribeComponent<TagType>();
    CHECK(tag.IsEmpty);
    CHECK(tag.Migrate == nullptr);
    CHECK(tag.Size == sizeof(TagType));
}

TEST_CASE("Injected type ID collisions reject incompatible metadata",
          "[ECS][TypeRegistry]")
{
    const auto first =
        NGIN::ECS::detail::DescribeComponentWithIdPolicy<
            PODType,
            CollidingTypeIdPolicy>();
    const auto same =
        NGIN::ECS::detail::DescribeComponentWithIdPolicy<
            PODType,
            CollidingTypeIdPolicy>();
    const auto collision =
        NGIN::ECS::detail::DescribeComponentWithIdPolicy<
            OtherType,
            CollidingTypeIdPolicy>();

    CHECK(NGIN::ECS::detail::ComponentMetadataCompatible(first, same));
    CHECK_FALSE(
        NGIN::ECS::detail::ComponentMetadataCompatible(first, collision));
}

TEST_CASE("Cached component additions still reject type ID collisions",
          "[ECS][TypeRegistry]")
{
    NGIN::ECS::World world;
    const auto first = world.Spawn();
    const auto second = world.Spawn();
    world.Add<PODType>(first, PODType {7, 3.0f});

    CHECK_FALSE(world.Remove<PODType>(second));
    CHECK_THROWS_AS(world.Add<OtherType>(second, OtherType {9.0}), std::logic_error);
    CHECK_FALSE(world.Has<PODType>(second));
    CHECK(world.Get<PODType>(first).a == 7);

    world.Add<PODType>(second, PODType {8, 5.0f});
    CHECK(world.Get<PODType>(second).a == 8);
    CHECK(world.Remove<PODType>(first));
    CHECK_THROWS_AS(world.Add<PODType>(second, PODType {}), std::invalid_argument);
}

TEST_CASE("Spawn layout caches reject incompatible component IDs",
          "[ECS][TypeRegistry]")
{
    NGIN::ECS::World world;
    const auto entity = world.Spawn(PODType {42, 0});
    CHECK_THROWS_AS((void)world.Spawn(OtherType {}), std::logic_error);
    CHECK_THROWS_AS((void)world.Spawn(PODType {}, OtherType {}), std::logic_error);
    CHECK_THROWS_AS(world.Set(entity, OtherType {}), std::logic_error);
    CHECK(world.Get<PODType>(entity).a == 42);
    CHECK(world.AliveCount() == 1);
}
