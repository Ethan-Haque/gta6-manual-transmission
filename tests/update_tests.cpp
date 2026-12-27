#include "config.hpp"
#include "core/update.hpp"
#include "test.hpp"

using namespace update;

TEST(versions_are_three_numbers_and_nothing_else) {
    CHECK(parse_version("0.2.0") == (Version{0, 2, 0}));
    CHECK(parse_version("v1.12.3") == (Version{1, 12, 3}));
    for (const char* text : {"", "v", "1", "1.2", "1.2.", "1.2.3.4", "1.2.3-beta", " 1.2.3", "1.-2.3", "a.b.c", "vv1.2.3", "99999999999.0.0"})
        CHECK(!parse_version(text));
    CHECK(to_string({1, 12, 3}) == "1.12.3");
}

TEST(versions_compare_by_number) {
    CHECK(*parse_version("0.10.0") > *parse_version("0.9.9"));
    CHECK(*parse_version("1.0.0") > *parse_version("0.99.0"));
    CHECK(!(*parse_version("v0.1.0") > *parse_version("0.1.0")));
}

TEST(the_latest_release_is_read_from_githubs_answer) {
    CHECK(latest_release(R"({"id":1,"tag_name":"v0.2.0","name":"x"})") == (Version{0, 2, 0}));
    CHECK(latest_release("{\n  \"tag_name\" : \"v0.2.0\"\n}") == (Version{0, 2, 0}));
    // Not inside CHECK: MSVC cannot make text of a raw string with backslashes.
    const char* const quoted = R"({"body":"\"tag_name\":\"v9.0.0\"","tag_name":"v0.2.0"})";
    CHECK(latest_release(quoted) == (Version{0, 2, 0}));
    for (const char* text : {"", "{}", R"({"message":"Not Found","status":"404"})", R"({"tag_name":null})", R"({"tag_name":"nightly"})",
             R"({"tag_name":"v0.2.0)", R"({"tag_name")", R"({"tag_name":)"})
        CHECK(!latest_release(text));
}

TEST(the_problem_form_gets_the_version) {
    CHECK(problem_page("0.1.0") == "https://github.com/Ethan-Haque/gta6-manual-transmission/issues/new?template=bug.yml&version=0.1.0");
}

TEST(the_update_check_is_on_unless_switched_off) {
    CHECK(parse_config("[general]\nenabled = true\n").check_updates); // a file from before it
    Config c = default_config();
    CHECK(parse_config(serialize_config(c)).update_told.empty());
    c.check_updates = false;
    c.update_told = "0.2.0";
    const auto saved = parse_config(serialize_config(c));
    CHECK(!saved.check_updates);
    CHECK(saved.update_told == "0.2.0");
}
