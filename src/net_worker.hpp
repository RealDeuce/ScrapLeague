// Shared SQLite values and attachment codecs for the native FTN worker.
#pragma once
extern "C" {
#include "network.h"
#include "names.h"
#include "ftn.h"
#include "profiles.h"
int register_net_functions(sqlite3 *db);
}
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

namespace net {
using Integer = sqlite3_int64;
using Bytes = std::vector<unsigned char>;
using Value = std::variant<std::nullptr_t,Integer,std::string,Bytes>;
using Row = std::vector<Value>;
using Rows = std::vector<Row>;

inline void require(bool ok,const std::string &message)
{
    if (!ok) throw std::runtime_error(message);
}
const std::string &text(const Value &v);
Integer integer(const Value &v);
const Bytes &bytes(const Value &v);
class Database {
public:
    explicit Database(const char *path,bool initialize);
    explicit Database(sqlite3 *opened):handle(opened) {}
    sqlite3 *connection() const { return handle; }
    ~Database();
    Database(const Database &) = delete;
    Database &operator=(const Database &) = delete;
    Rows query(const std::string &sql,const Row &params={});
    Value scalar(const std::string &sql,const Row &params={});
    void exec(const std::string &sql);
    int changes() const { return sqlite3_changes(handle); }
    Integer last_id() const { return sqlite3_last_insert_rowid(handle); }
private:
    sqlite3 *handle=nullptr;
};
struct MailSettings {
    std::string inbound, outbound, netmail;
    bool direct=false;
    std::string mailer="FRONTDOOR";
};
MailSettings mail_settings(Database &directory);
std::string nodes_path(const std::string &database);
bool reserved_local_database(const std::string &path);
void initialize(Database &db,const std::string &local,const std::string &hub,const std::string &channel,const std::string &board);
std::unique_ptr<Database> cup_control(const std::string &path);
void maintenance(Database &db);
void remove_team(Database &db,const std::string &team,bool ban);
int worker(int argc,char **argv);
void add_codecs(sqlite3 *db);
struct Attachment { std::string header; Bytes film; };
Bytes pack(const std::string &header,const Bytes &film);
Attachment unpack(const Bytes &packet);
std::string random_id();
Bytes read_file(const std::string &path);
void publish(const std::string &path,const Bytes &payload);
}
