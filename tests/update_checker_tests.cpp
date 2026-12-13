#include "steam_tunnel/update_checker.hpp"

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

using namespace steam_tunnel;

TEST_CASE("Stable versions compare numerically and reject invalid tags") {
    REQUIRE(is_newer_release("v0.4.10", "0.4.9"));
    REQUIRE(is_newer_release("1.0.0", "0.99.99"));
    REQUIRE_FALSE(is_newer_release("v0.4.2", "0.4.2"));
    REQUIRE_FALSE(is_newer_release("0.4.1", "0.4.2"));
    REQUIRE_FALSE(is_newer_release("0.4.3-beta.1", "0.4.2"));
    REQUIRE_FALSE(is_newer_release("0.4.", "0.4.2"));
    REQUIRE_FALSE(is_newer_release("0.4.4294967296", "0.4.2"));
}

TEST_CASE("Release checks trust only stable release pages in the project repository") {
    const std::string url = "https://github.com/TheLordn415/SteamP2PTunnel/releases/tag/v0.4.10";
    const nlohmann::json stable{
        {"tag_name", "v0.4.10"}, {"html_url", url}, {"draft", false}, {"prerelease", false}};
    const auto release = parse_published_release(stable.dump());
    CHECK(release.version == "v0.4.10");
    CHECK(release.url == url);

    auto unexpected = stable;
    unexpected["html_url"] = url + "?download=1";
    CHECK_THROWS(parse_published_release(unexpected.dump()));
    unexpected["html_url"] = "https://github.com/example/SteamP2PTunnel/releases/tag/v0.4.10";
    CHECK_THROWS(parse_published_release(unexpected.dump()));
    unexpected = stable;
    unexpected["prerelease"] = true;
    CHECK_THROWS(parse_published_release(unexpected.dump()));
    unexpected = stable;
    unexpected["draft"] = true;
    CHECK_THROWS(parse_published_release(unexpected.dump()));
    CHECK_THROWS(parse_published_release(R"({"message":"Not Found"})"));
}
