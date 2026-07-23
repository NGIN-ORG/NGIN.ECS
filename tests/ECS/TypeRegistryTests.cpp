/// @file TypeRegistryTests.cpp
/// @brief Tests for component type description and TypeId.

#include <catch2/catch_test_macros.hpp>

#include <NGIN/ECS/TypeRegistry.hpp>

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
    CHECK(i1.Size == sizeof(PODType));
    CHECK(i1.Align == alignof(PODType));

    const auto i2 = NGIN::ECS::DescribeComponent<NonPOD>();
    CHECK_FALSE(i2.IsPOD);
    CHECK_FALSE(i2.IsEmpty);
    CHECK(i2.CopyConstruct != nullptr);
    CHECK(i2.MoveConstruct != nullptr);
    CHECK(i2.RelocateConstruct != nullptr);
    CHECK(i2.Destroy != nullptr);
    CHECK(i2.RelocateConstruct != nullptr);

    const auto tag = NGIN::ECS::DescribeComponent<TagType>();
    CHECK(tag.IsEmpty);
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
