#pragma once

#include "personal_sql.hpp"
#include <nlohmann/json.hpp>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace aios::files {
using Json = nlohmann::json;
using std::string;
using personal::sql::Statement;
using personal::sql::Transaction;
using personal::sql::run;
using Number = int64_t;
constexpr Number max_chunk = 16384;
constexpr Number max_bytes = 16LL << 30;
constexpr int max_depth = 64;
constexpr Number reserve_bytes = 2 << 20;

string token();
string numbered_name(const string& original,int index);
Number now_ms();
Number monotonic();
Number available();
bool key(const string& id);
bool valid_name(const string& name);
bool short_text(const string& text);
string str(const Json& j, const char* k);
Number number(const Json& j, const char* k, Number fallback = -1);
bool fields(const Json& j, std::initializer_list<const char*> allowed);
Json fail(const string& code);
Json ok();
string file_error();
string sql_error(sqlite3* db);

struct BlobWriter {
    int dir, fd = -1;
    string blob;
    Number total, received = 0;
    uint32_t crc = 0;
    bool published = false;
    bool keep_both = false; // only for a new file, never a version update
    explicit BlobWriter(int directory, Number length);
    ~BlobWriter();
    BlobWriter(const BlobWriter&) = delete;
    BlobWriter& operator=(const BlobWriter&) = delete;
    string append(const string& bytes);
    string publish();
};

string read_blob(int dir, const string& blob, Number total, Number offset, Number size, string& bytes);
string hex(std::string_view data);
bool decode(const string& hex_data, string& bytes);

struct Node {
    string id, parent, name, original;
    bool dir = false, favorite = false;
    Number rev = 0, edge = 0, children = 0, content = 0, size = 0, modified = 0, trashed = 0;
    Json describe() const;
};

class Home;
class FileStore {
    friend class Home;
    std::unique_ptr<Home> home;
    sqlite3* db = nullptr;
    int bytes_dir = -1;
    const bool readonly;
    string issue, root_id;
    Number retry_home=0;
    struct Plan {
        string operation, confirmation;
        Number seq, expires;
        Json actions;
    };
    struct Stream {
        string node, version, blob, operation, lineage;
        Number size = 0, expires = 0;
        Json action;
        std::unique_ptr<BlobWriter> writer;
        std::shared_ptr<int> native;
        string stamp;
    };
    struct Page {
        Json query;
        Number seq, offset, expires;
        bool previous=false; // offset is the exclusive upper bound for a backward page
    };
    std::map<string, Plan> plans;
    std::map<string, Stream> streams;
    std::map<string, Page> pages;
    std::set<string> damaged;

    string initialize(const string& volume);
    string read_checked(const string& blob, Number total, Number offset, Number length, string& bytes);
    string seed(const string& volume);
    bool collect();
    Number sequence() const;
    bool fetch(const string& id, Node& node) const;
    bool live(const string& id, Node& node, string* lineage = nullptr, Json* parents = nullptr) const;
    bool child(const string& parent, const string& name, string& id) const;
    bool touch(const string& parent);
    string parent_check(const string& target, const string& moving) const;
    Json query(const Json& request);
    Json page(const Json& request);
    Json transfer(const Json& request,int buffer);
    Json operations(const Json& request);
    Json receipt(const string& operation);
    Json batch(const Json& actions, const string& operation, bool preview, BlobWriter* supplied = nullptr);
    struct Batch {
        bool preview, streaming;
        std::map<string,string> aliases;
        // Temporary versions in a dry run have no bytes on disk yet.
        std::set<string> simulated;
    };
    string change(const Json& action, Batch& batch, BlobWriter* writer, Json& result);
    Json dispatch(const Json& request,int buffer);

public:
    FileStore(const string& volume, bool ro, int home_fd=-1);
    FileStore(const FileStore&) = delete;
    FileStore& operator=(const FileStore&) = delete;
    ~FileStore();
    void expire();
    string call(const string& request,int buffer=-1);
};
} // namespace aios::files
