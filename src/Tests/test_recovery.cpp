// The copies of maps with unsaved changes: what a run that was cut off leaves for the next one.

#include "harness.hpp"

#include "../PUDForgeEditor/recovery.h"

#include <chrono>
#include <fstream>

TEST_GROUP("recovery")

namespace {

namespace fs = std::filesystem;

struct TempFolder {
    fs::path path = fs::temp_directory_path() /
                    ("pudforge-recovery-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    ~TempFolder() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

}  // namespace

TEST(a_copy_comes_back_as_it_was_written) {
    TempFolder t;
    CHECK(pfe::recoveryCopies(t.path).empty());  // no folder yet
    std::string error;
    const std::string bytes("a\0b\r\n\x1a!", 7);
    const pfe::RecoveryCopy c{pfe::newRecoveryKey(100), "C:\\maps\\\"q\" \xC3\xA5.pud", "\xC3\xA5.pud", 100};
    CHECK(pfe::writeRecovery(t.path, c, bytes, error));
    const auto found = pfe::recoveryCopies(t.path);
    CHECK_EQ(int(found.size()), 1);
    CHECK(found[0].path == c.path && found[0].name == c.name && found[0].time == 100);
    CHECK(pfe::readRecovery(t.path, found[0].key) == bytes);
}

// The same map again takes its copy's place; a second map has its own, and the oldest is first.
TEST(each_map_has_one_copy) {
    TempFolder t;
    std::string error;
    const std::string a = pfe::newRecoveryKey(50), b = pfe::newRecoveryKey(50);
    CHECK(a != b);
    CHECK(pfe::writeRecovery(t.path, {a, "", "Untitled", 50}, "one", error));
    CHECK(pfe::writeRecovery(t.path, {b, "", "Untitled", 60}, "two", error));
    CHECK(pfe::writeRecovery(t.path, {a, "", "Untitled", 70}, "three", error));
    const auto found = pfe::recoveryCopies(t.path);
    CHECK_EQ(int(found.size()), 2);
    CHECK(found[0].key == b && found[1].key == a);
    CHECK(pfe::readRecovery(t.path, a) == "three");
    pfe::removeRecovery(t.path, a);
    CHECK_EQ(int(pfe::recoveryCopies(t.path).size()), 1);
    CHECK(fs::exists(t.path / (b + ".pud")));
    CHECK(!fs::exists(t.path / (a + ".pud")));
}

// A copy cut off in the middle of its write is not offered.
TEST(half_a_copy_is_not_offered) {
    TempFolder t;
    fs::create_directories(t.path);
    std::ofstream(t.path / "1-1.pud") << "map with no record";
    std::ofstream(t.path / "1-2.json") << "{\"name\": \"no map\"}";
    std::ofstream(t.path / "1-3.pud") << "map";
    std::ofstream(t.path / "1-3.json") << "{\"name\": \"cut";
    std::ofstream(t.path / "1-4.pud");
    std::ofstream(t.path / "1-4.json") << "{\"name\": \"empty map\"}";
    CHECK(pfe::recoveryCopies(t.path).empty());
}

// A key is only ever a name in the folder.
TEST(a_key_cannot_leave_the_folder) {
    TempFolder t;
    std::string error;
    CHECK(!pfe::writeRecovery(t.path, {"../x", "", "", 1}, "map", error));
    CHECK(pfe::readRecovery(t.path, "../x").empty());
}
