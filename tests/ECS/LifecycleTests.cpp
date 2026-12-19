/// @file LifecycleTests.cpp
/// @brief Non-trivial and move-only component lifetime coverage.

#include <catch2/catch_test_macros.hpp>

#include <NGIN/ECS/World.hpp>
#include <NGIN/ECS/Commands.hpp>
#include <NGIN/ECS/Query.hpp>

#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace LifecycleTestTypes
{
    struct BitwiseOwner
    {
        static inline int Alive = 0;

        explicit BitwiseOwner(int value)
            : Value(new int(value))
        {
            ++Alive;
        }

        BitwiseOwner(BitwiseOwner&& other) noexcept(false)
            : Value(std::exchange(other.Value, nullptr))
        {
        }

        BitwiseOwner(const BitwiseOwner&) = delete;
        BitwiseOwner& operator=(const BitwiseOwner&) = delete;
        BitwiseOwner& operator=(BitwiseOwner&&) = delete;

        ~BitwiseOwner() noexcept
        {
            if (Value)
            {
                delete Value;
                --Alive;
            }
        }

        int* Value {nullptr};
    };
}

namespace NGIN::Meta
{
    template<>
    struct TypeTraits<LifecycleTestTypes::BitwiseOwner>
    {
        static constexpr bool IsBitwiseRelocatable() noexcept { return true; }
    };
}

namespace
{
    struct Tag
    {
    };

    struct MoveOnly
    {
        static inline int Alive = 0;

        explicit MoveOnly(int input)
            : Value(std::make_unique<int>(input))
        {
            ++Alive;
        }

        MoveOnly(MoveOnly&& other) noexcept
            : Value(std::move(other.Value))
        {
            ++Alive;
        }

        MoveOnly& operator=(MoveOnly&& other) noexcept
        {
            Value = std::move(other.Value);
            return *this;
        }

        MoveOnly(const MoveOnly&)            = delete;
        MoveOnly& operator=(const MoveOnly&) = delete;

        ~MoveOnly()
        {
            --Alive;
        }

        std::unique_ptr<int> Value;
    };

    struct CopyOnly
    {
        explicit CopyOnly(int value)
            : Value(value)
        {
        }

        CopyOnly(const CopyOnly&) noexcept = default;
        CopyOnly& operator=(const CopyOnly&) noexcept = default;
        CopyOnly(CopyOnly&&) = delete;
        CopyOnly& operator=(CopyOnly&&) = delete;

        int Value {0};
    };

    struct ThrowingCopy
    {
        static inline bool Throw = false;

        explicit ThrowingCopy(int value)
            : Value(value)
        {
        }

        ThrowingCopy(const ThrowingCopy& other)
            : Value(other.Value)
        {
            if (Throw)
            {
                throw std::runtime_error("copy failed");
            }
        }

        ThrowingCopy(ThrowingCopy&&) noexcept = default;
        ThrowingCopy& operator=(ThrowingCopy&&) noexcept = default;

        int Value {0};
    };

    struct ThrowingMoveSafeCopy
    {
        static inline int Copies = 0;
        static inline int Moves = 0;

        explicit ThrowingMoveSafeCopy(int value)
            : Value(value)
        {
        }

        ThrowingMoveSafeCopy(const ThrowingMoveSafeCopy& other) noexcept
            : Value(other.Value)
        {
            ++Copies;
        }

        ThrowingMoveSafeCopy(ThrowingMoveSafeCopy&&)
        {
            ++Moves;
            throw std::runtime_error("move should not be selected");
        }

        int Value {0};
    };
}

TEST_CASE("Non-trivial components survive migration and clear", "[ECS][Lifecycle]")
{
    CHECK(MoveOnly::Alive == 0);

    {
        NGIN::ECS::World world;
        const auto entity = world.Spawn(std::string{"alpha"}, std::vector<int>{1, 2, 3}, MoveOnly{7});

        CHECK(world.Get<std::string>(entity) == std::string{"alpha"});
        CHECK(world.Get<std::vector<int>>(entity).size() == std::size_t{3});
        CHECK(*world.Get<MoveOnly>(entity).Value == 7);

        world.Add<Tag>(entity, Tag{});
        CHECK(world.Has<Tag>(entity));
        CHECK(world.Get<std::string>(entity) == std::string{"alpha"});

        CHECK(world.Remove<Tag>(entity));
        CHECK_FALSE(world.Has<Tag>(entity));

        world.Set<std::string>(entity, std::string{"beta"});
        CHECK(world.Get<std::string>(entity) == std::string{"beta"});

        auto& values = world.GetMutable<std::vector<int>>(entity);
        values.push_back(4);

        NGIN::ECS::Commands commands;
        commands.Spawn(std::string{"gamma"}, std::vector<int>{9}, MoveOnly{11});
        commands.Flush(world);

        NGIN::UIntSize rows = 0;
        NGIN::ECS::Query<NGIN::ECS::Read<std::string>, NGIN::ECS::Read<MoveOnly>> query {world};
        query.ForEach([&](auto row) {
          ++rows;
          CHECK(row.template Get<std::string>().size() >= std::size_t {4});
          CHECK(row.template Get<MoveOnly>().Value != nullptr);
        });
        CHECK(rows == 2U);

        world.Clear();
        CHECK(world.AliveCount() == 0ULL);
    }

    CHECK(MoveOnly::Alive == 0);
}

TEST_CASE("Copy-only components can spawn and migrate", "[ECS][Lifecycle]")
{
    NGIN::ECS::World world;
    CopyOnly value {7};
    const auto entity = world.Spawn(value);

    world.Add<Tag>(entity, Tag {});
    CHECK(world.Get<CopyOnly>(entity).Value == 7);
    CHECK(world.Remove<Tag>(entity));
    CHECK(world.Get<CopyOnly>(entity).Value == 7);
}

TEST_CASE("Failed spawn and replacement leave the world valid", "[ECS][Lifecycle]")
{
    NGIN::ECS::World world;
    ThrowingCopy source {11};

    ThrowingCopy::Throw = true;
    CHECK_THROWS_AS((void)world.Spawn(source), std::runtime_error);
    CHECK(world.AliveCount() == 0U);

    ThrowingCopy::Throw = false;
    const auto entity = world.Spawn(ThrowingCopy {3});
    CHECK(world.Get<ThrowingCopy>(entity).Value == 3);

    ThrowingCopy replacement {9};
    ThrowingCopy::Throw = true;
    CHECK_THROWS_AS(
        world.Set<ThrowingCopy>(entity, replacement),
        std::runtime_error);
    CHECK(world.Get<ThrowingCopy>(entity).Value == 3);

    ThrowingCopy::Throw = false;
}

TEST_CASE("Failed migration does not consume existing move-only components",
          "[ECS][Lifecycle]")
{
    CHECK(MoveOnly::Alive == 0);

    {
        NGIN::ECS::World world;
        const auto entity = world.Spawn(MoveOnly {17});
        ThrowingCopy added {9};

        ThrowingCopy::Throw = true;
        CHECK_THROWS_AS(world.Add<ThrowingCopy>(entity, added), std::runtime_error);
        ThrowingCopy::Throw = false;

        REQUIRE(world.IsAlive(entity));
        CHECK_FALSE(world.Has<ThrowingCopy>(entity));
        REQUIRE(world.Get<MoveOnly>(entity).Value != nullptr);
        CHECK(*world.Get<MoveOnly>(entity).Value == 17);

        world.Add<ThrowingCopy>(entity, added);
        CHECK(world.Get<ThrowingCopy>(entity).Value == 9);
        CHECK(world.Remove<ThrowingCopy>(entity));

        ThrowingCopy::Throw = true;
        CHECK_THROWS_AS(world.Add<ThrowingCopy>(entity, added), std::runtime_error);
        ThrowingCopy::Throw = false;
        CHECK_FALSE(world.Has<ThrowingCopy>(entity));
        REQUIRE(world.Get<MoveOnly>(entity).Value != nullptr);
        CHECK(*world.Get<MoveOnly>(entity).Value == 17);
    }

    CHECK(MoveOnly::Alive == 0);
}

TEST_CASE("Explicit bitwise relocation abandons source storage exactly once",
          "[ECS][Lifecycle]")
{
    using LifecycleTestTypes::BitwiseOwner;
    CHECK(BitwiseOwner::Alive == 0);

    {
        NGIN::ECS::World world;
        const auto entity = world.Spawn(BitwiseOwner {23});

        world.Add<Tag>(entity, Tag {});
        REQUIRE(world.Get<BitwiseOwner>(entity).Value != nullptr);
        CHECK(*world.Get<BitwiseOwner>(entity).Value == 23);

        CHECK(world.Remove<Tag>(entity));
        REQUIRE(world.Get<BitwiseOwner>(entity).Value != nullptr);
        CHECK(*world.Get<BitwiseOwner>(entity).Value == 23);
    }

    CHECK(BitwiseOwner::Alive == 0);
}

TEST_CASE("Payload construction prefers safe copy over throwing move",
          "[ECS][Lifecycle]")
{
    ThrowingMoveSafeCopy::Copies = 0;
    ThrowingMoveSafeCopy::Moves = 0;

    NGIN::ECS::World world;
    const auto entity = world.Spawn(ThrowingMoveSafeCopy {7});
    CHECK(world.Get<ThrowingMoveSafeCopy>(entity).Value == 7);
    CHECK(ThrowingMoveSafeCopy::Copies == 1);
    CHECK(ThrowingMoveSafeCopy::Moves == 0);

    NGIN::ECS::Commands commands;
    const ThrowingMoveSafeCopy value {11};
    (void)commands.Spawn(value);
    commands.Flush(world);
    CHECK(ThrowingMoveSafeCopy::Moves == 0);
}

TEST_CASE("Migrations relocate retained values without calling a throwing copy",
          "[ECS][Lifecycle]")
{
    using namespace NGIN::ECS;
    World world;
    const auto entity = world.Spawn(ThrowingCopy {11}, MoveOnly {12});
    const auto other = world.Spawn(MoveOnly {13}, ThrowingCopy {14});
    ThrowingCopy::Throw = true;
    CHECK_NOTHROW(world.Add(entity, Tag {}));
    CHECK(world.Remove<Tag>(entity));
    ThrowingCopy::Throw = false;
    CHECK(world.Get<ThrowingCopy>(entity).Value == 11);
    CHECK(*world.Get<MoveOnly>(other).Value == 13);
    CHECK(world.Remove<MoveOnly>(entity));
    CHECK(MoveOnly::Alive == 1);
    world.Clear();
    CHECK(MoveOnly::Alive == 0);
}

TEST_CASE("Batch rollback destroys completed rows and partially built columns",
          "[ECS][Lifecycle]")
{
    struct Tracked
    {
        int* live;
        int* copies;
        explicit Tracked(int& count, int& attempts) : live(&count), copies(&attempts) { ++*live; }
        Tracked(const Tracked& other) : live(other.live), copies(other.copies)
        {
            if (++*copies == 4)
            {
                throw std::runtime_error("copy failed");
            }
            ++*live;
        }
        Tracked(Tracked&& other) noexcept : live(other.live), copies(other.copies) { ++*live; }
        ~Tracked() { --*live; }
    };
    int live = 0;
    int copies = 0;
    const Tracked prototype {live, copies};
    NGIN::ECS::World world;
    const auto original = world.Spawn(Tag {});
    CHECK_THROWS_AS((void)world.SpawnBatch(8, std::string {"name"}, prototype, Tag {}),
                    std::runtime_error);
    CHECK(live == 1);
    CHECK(world.AliveCount() == 1);
    CHECK(world.IsAlive(original));
    const auto retry = world.SpawnBatch(8, std::string {"retry"}, prototype, Tag {});
    CHECK(world.Get<std::string>(retry[3]) == "retry");
    CHECK(live == 9);
    world.Clear();
    CHECK(live == 1);
}

TEST_CASE("Migration fills a middle hole without duplicating component ownership",
          "[ECS][Lifecycle]")
{
    using LifecycleTestTypes::BitwiseOwner;
    NGIN::ECS::World world;
    const auto first = world.Spawn(MoveOnly {1}, BitwiseOwner {11});
    const auto middle = world.Spawn(MoveOnly {2}, BitwiseOwner {12});
    const auto last = world.Spawn(MoveOnly {3}, BitwiseOwner {13});
    world.Add(middle, Tag {});
    CHECK(*world.Get<MoveOnly>(last).Value == 3);
    CHECK(*world.Get<BitwiseOwner>(last).Value == 13);
    world.Add(first, Tag {});
    REQUIRE(world.Remove<BitwiseOwner>(middle));
    CHECK(BitwiseOwner::Alive == 2);
    CHECK(MoveOnly::Alive == 3);
    CHECK(*world.Get<MoveOnly>(middle).Value == 2);
    CHECK(*world.Get<MoveOnly>(first).Value == 1);
    CHECK(*world.Get<BitwiseOwner>(first).Value == 11);
    world.Clear();
    CHECK(BitwiseOwner::Alive == 0);
    CHECK(MoveOnly::Alive == 0);
}
