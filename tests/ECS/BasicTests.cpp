/// @file BasicTests.cpp
/// @brief Basic smoke tests for NGIN.ECS skeleton.

#include <catch2/catch_test_macros.hpp>

#include <NGIN/ECS/ECS.hpp>

TEST_CASE("Library name", "[ECS][Basic]")
{
    CHECK(NGIN::ECS::LibraryName() == std::string_view{"NGIN.ECS"});
}

TEST_CASE("ParseInt accepts valid integers", "[ECS][Basic]")
{
    CHECK(NGIN::ECS::ParseInt("-7") == -7);
}

TEST_CASE("ParseInt rejects invalid integers", "[ECS][Basic]")
{
    CHECK_THROWS_AS((void)NGIN::ECS::ParseInt("oops"), std::invalid_argument);
}

