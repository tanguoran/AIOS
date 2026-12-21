#include "store.hpp"
#include "text.hpp"

#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace {

using aios::Store;

void check(bool ok, const char* expression, int line) {
    if (!ok) {
        std::fprintf(stderr, "Store test failed on line %d: %s\n", line, expression);
        std::exit(1);
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

void test_paths(const std::string& root) {
    Store disabled("");
    CHECK(!disabled.ready());
    std::string value;
    uint64_t revision;
    CHECK(disabled.get(7, "x", value, revision) == "storage");
    CHECK(disabled.put(7, "x", "value", revision) == "storage");
    CHECK(disabled.list(7, value) == "storage");
    CHECK(!Store(root + "/../objects").ready());
    CHECK(!Store(root + "/absent/objects").ready());
    CHECK(!Store(root + "/truncated" + '\0' + "name").ready());
    CHECK(access((root + "/truncated").c_str(), F_OK) < 0);
    const auto alias = root + "/alias";
    CHECK(symlink(root.c_str(), alias.c_str()) == 0);
    CHECK(!Store(alias).ready());
    CHECK(!Store(alias + "/objects").ready());
    CHECK(access((root + "/objects").c_str(), F_OK) < 0);
    const auto shared = root + "/shared";
    CHECK(mkdir(shared.c_str(), 0700) == 0);
    CHECK(chmod(shared.c_str(), 0755) == 0);
    CHECK(!Store(shared).ready());
    CHECK(symlink(root.c_str(), (root + "/.pending").c_str()) == 0);
    CHECK(!Store(root).ready());
}

void test_inputs(const std::string& dir) {
    Store store(dir);
    CHECK(store.ready());
    CHECK(!Store(dir).ready());
    std::string value = "unchanged";
    uint64_t revision = 123;
    for (const auto& key : std::vector<std::string>{
            "", "../x", ".", "a/b", "a b", "a.b", std::string(33, 'x'),
            std::string("x\0z", 3), "\x80"}) {
        CHECK(store.put(7, key, "abc", revision) == "invalid");
        CHECK(store.get(7, key, value, revision) == "invalid");
    }
    for (const auto& bad : std::vector<std::string>{
            "", std::string(257, 'a'), "hi\n", "x\t", "\x7f", "\x80", std::string("x\0", 2),
            "\x1b[H", "\xc0\x80", "\xc1\xbf", "\xc2\x80", "\xc2\x9f", "\xe0\x80\x80",
            "\xed\xa0\x80", "\xed\xbf\xbf", "\xf0\x80\x80\x80", "\xf4\x90\x80\x80",
            "\xf5\x80\x80\x80", "\xe0\xa0", "\xc2 ", "\xff", u8"\u061c", u8"\u200f",
            u8"\u2028", u8"\u2029", u8"\u202e", u8"\u2066", u8"\u2069"}) {
        if (!bad.empty() && bad.size() <= 256) CHECK(!aios::valid_text(bad));
        CHECK(store.put(7, "abc", bad, revision) == "invalid");
    }
    CHECK(store.get(7, "abc", value, revision) == "not_found");
    CHECK(revision == 123 && value == "unchanged");
    CHECK(store.list(7, value).empty() && value.empty());
    const std::string max_key(32, 'Z'), max_value(256, '~');
    CHECK(store.put(7, max_key, max_value, revision).empty() && revision == 1);
    CHECK(store.get(7, max_key, value, revision).empty() && value == max_value);
    CHECK(store.put(7, "0_a-Z", " ", revision).empty());
    CHECK(store.get(7, "0_a-Z", value, revision).empty() && value == " ");
    CHECK(aios::valid_text("\xc2\xa0\xdf\xbf\xe0\xa0\x80\xed\x9f\xbf\xf4\x8f\xbf\xbf"));
    const std::string unicode = u8"\u4f60\u597d \U0001f600";
    const std::string full = std::string(256 - unicode.size(), 'A') + unicode;
    CHECK(store.put(7, "unicode", full, revision).empty());
    CHECK(store.get(7, "unicode", value, revision).empty() && value == full);
    CHECK(store.put(7, "unicode", full + "x", revision) == "invalid");
}

void test_recovery(const std::string& dir) {
    uint64_t revision;
    std::string value;
    const auto pending = dir + "/.pending";
    // Simulate service death between writing a new temporary file and rename.
    pid_t child = fork();
    CHECK(child >= 0);
    if (child == 0) {
        Store store(dir);
        CHECK(store.put(7, "a", "old", revision).empty() && revision == 1);
        CHECK(store.put(7, "a", " latest ", revision).empty() && revision == 2);
        int fd = open(pending.c_str(), O_CREAT | O_EXCL | O_WRONLY, 0600);
        CHECK(fd >= 0 && write(fd, "AIO1", 4) == 4 && fsync(fd) == 0);
        _exit(0);
    }
    int status;
    CHECK(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    CHECK(access(pending.c_str(), F_OK) == 0);
    {
        Store store(dir);
        CHECK(store.ready() && access(pending.c_str(), F_OK) < 0);
        CHECK(store.get(7, "a", value, revision).empty() && value == " latest " && revision == 2);
        CHECK(store.get(70, "a", value, revision) == "not_found");
        CHECK(store.put(70, "a", "private", revision).empty() && revision == 1);
        CHECK(store.put(7, "a", "fresh", revision).empty() && revision == 3);
        CHECK(store.put(7, "A", "upper", revision).empty() && revision == 1);
        CHECK(store.put(7, "Z", "last", revision).empty());
        CHECK(store.list(7, value).empty() && value == "A Z a");
        CHECK(store.list(7, value).empty() && value == "A Z a");
        CHECK(store.list(70, value).empty() && value == "a");
    }
    Store reopened(dir);
    CHECK(reopened.get(7, "a", value, revision).empty() && value == "fresh" && revision == 3);
    CHECK(reopened.get(70, "a", value, revision).empty() && value == "private" && revision == 1);
}

void test_corruption(const std::string& dir) {
    Store store(dir);
    uint64_t revision;
    std::string value;
    CHECK(store.put(7, "A", "original", revision).empty());
    const auto original = dir + "/7-41";
    const auto other = dir + "/7-42";
    struct stat st{};
    CHECK(stat(dir.c_str(), &st) == 0 && (st.st_mode & 07777) == 0700);
    CHECK(stat(original.c_str(), &st) == 0 && (st.st_mode & 07777) == 0600);
    CHECK(chmod(original.c_str(), 0644) == 0);
    CHECK(store.get(7, "A", value, revision) == "corrupt");
    CHECK(chmod(original.c_str(), 0600) == 0);
    CHECK(link(original.c_str(), other.c_str()) == 0);
    CHECK(store.put(7, "B", "overwritten", revision) == "corrupt");
    CHECK(unlink(other.c_str()) == 0);
    CHECK(symlink(original.c_str(), other.c_str()) == 0);
    CHECK(store.get(7, "B", value, revision) == "corrupt");
    CHECK(store.put(7, "B", "overwritten", revision) == "corrupt");
    CHECK(unlink(other.c_str()) == 0);
    CHECK(store.get(7, "A", value, revision).empty() && value == "original");
    CHECK(rename(original.c_str(), other.c_str()) == 0);
    CHECK(store.get(7, "B", value, revision) == "corrupt");
    CHECK(rename(other.c_str(), original.c_str()) == 0);
    int fd = open(original.c_str(), O_WRONLY);
    CHECK(fd >= 0 && pwrite(fd, "O", 1, 12) == 1 && close(fd) == 0);
    CHECK(store.get(7, "A", value, revision) == "corrupt");
    CHECK(store.put(7, "A", "overwritten", revision) == "corrupt");
    CHECK(store.list(7, value) == "corrupt");
    CHECK(store.list(70, value).empty() && value.empty());
    CHECK(truncate(original.c_str(), 3) == 0);
    CHECK(store.get(7, "A", value, revision) == "corrupt");
    CHECK(truncate(original.c_str(), 300) == 0);
    CHECK(store.get(7, "A", value, revision) == "corrupt");
}

void test_prefabs(const std::string& dir) {
    const auto kind = Store::Kind::prefab;
    const std::string name(24, 'A');
    const auto payload = std::string("{\"x\":\"") + std::string(16376, 'x') + "\"}";
    CHECK(payload.size() == 16384);
    std::string value;
    uint64_t rev = 0;
    CHECK(Store("", kind).put(7, name, payload, rev) == "storage");
    {
        Store prefab(dir, kind);
        CHECK(prefab.ready());
        CHECK(prefab.put(7, name + "A", payload, rev) == "invalid");
        CHECK(prefab.put(7, name, "{\n}", rev) == "invalid");
        CHECK(prefab.put(7, name, payload.substr(0, payload.size()-1) + " }", rev) == "invalid");
        CHECK(prefab.put(7, name, payload, rev).empty() && rev == 1);
        CHECK(prefab.put(7, name, "{}", rev) == "conflict");
        CHECK(prefab.get(70, name, value, rev) == "not_found");
        CHECK(prefab.put(70, name, "{}", rev).empty());
    }
    Store reopened(dir, kind);
    CHECK(reopened.get(7, name, value, rev).empty() && value == payload && rev == 1);
    CHECK(reopened.get(70, name, value, rev).empty() && value == "{}");
}

void test_capacity(const std::string& dir) {
    Store store(dir);
    uint64_t revision;
    std::string keys, expected;
    for (int i = 0; i < 64; ++i) {
        auto key = std::to_string(i + 100);
        CHECK(store.put(7, key, "value", revision).empty() && revision == 1);
        if (i) expected += ' ';
        expected += key;
    }
    CHECK(store.put(7, "full", "value", revision) == "limit");
    CHECK(store.put(7, "100", "new", revision).empty() && revision == 2);
    CHECK(store.list(7, keys).empty() && keys == expected);
    CHECK(store.put(70, "full", "independent", revision).empty() && revision == 1);
}

} // namespace

int main() {
#ifdef __APPLE__
    char path[] = "/private/tmp/aios-store-XXXXXX";
#else
    char path[] = "/tmp/aios-store-XXXXXX";
#endif
    CHECK(mkdtemp(path));
    const std::string root = path;
    test_paths(root);
    test_inputs(root + "/inputs");
    test_recovery(root + "/recovery");
    test_corruption(root + "/corruption");
    test_capacity(root + "/capacity");
    test_prefabs(root + "/prefabs");
    std::error_code error;
    std::filesystem::remove_all(root, error);
    CHECK(!error);
    std::puts("Store tests passed.");
}
