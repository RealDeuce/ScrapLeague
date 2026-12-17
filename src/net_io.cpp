#include "net_worker.hpp"
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

namespace net {
// The outbound queue binds each complete attachment as one SQLite blob.
constexpr size_t max_attachment=std::numeric_limits<int>::max();
static constexpr char magic[]=SCRAP_PACKET_MAGIC;
using Statement=std::unique_ptr<sqlite3_stmt,decltype(&sqlite3_finalize)>;

const std::string &text(const Value &v)
{
    require(std::holds_alternative<std::string>(v),"expected text");
    return std::get<std::string>(v);
}
Integer integer(const Value &v)
{
    require(std::holds_alternative<Integer>(v),"expected integer");
    return std::get<Integer>(v);
}
const Bytes &bytes(const Value &v)
{
    require(std::holds_alternative<Bytes>(v),"expected binary data");
    return std::get<Bytes>(v);
}
MailSettings mail_settings(Database &directory)
{
    auto rows=directory.query("SELECT local_path(inbound),local_path(outbound),"
        "CASE WHEN netmail IS NULL THEN '' ELSE local_path(netmail) END,direct,mailer FROM mail_settings WHERE id=1");
    if(rows.empty()) return {};
    const auto &r=rows.front();
    return {text(r[0]),text(r[1]),text(r[2]),integer(r[3])!=0,text(r[4])};
}

bool reserved_local_database(const std::string &path)
{
    namespace fs=std::filesystem;
    auto resolved=fs::weakly_canonical(fs::absolute(path));
    if(default_league_filename(path.c_str()) || default_league_filename(resolved.string().c_str())) return true;
    auto local=fs::weakly_canonical(fs::absolute(default_league_path()));
    return resolved==local || (fs::exists(resolved) && fs::exists(local) && fs::equivalent(resolved,local));
}

Database::Database(const char *path,bool initialize)
{
    try {
        int rc=initialize ? open_league(path,&handle) : open_existing_league(path,&handle);
        require(rc==SQLITE_OK,sqlite3_errstr(rc));
        sqlite3_busy_timeout(handle,15000);
        require(register_net_functions(handle)==SQLITE_OK,sqlite3_errmsg(handle));
        add_codecs(handle);
        sqlite3_stmt *probe=nullptr;
        rc=sqlite3_prepare_v2(handle,"SELECT json_valid('{}')",-1,&probe,nullptr);
        sqlite3_finalize(probe);
        require(rc==SQLITE_OK,"scrap-net requires SQLite with built-in JSON support");
    } catch (...) {
        sqlite3_close(handle);
        throw;
    }
}
Database::~Database() { sqlite3_close(handle); }
void Database::exec(const std::string &sql)
{
    int rc=sqlite3_exec(handle,sql.c_str(),nullptr,nullptr,nullptr);
    require(rc==SQLITE_OK,sqlite3_errmsg(handle));
}
Rows Database::query(const std::string &sql,const Row &params)
{
    sqlite3_stmt *raw=nullptr;
    int rc=sqlite3_prepare_v2(handle,sql.c_str(),-1,&raw,nullptr);
    Statement stmt(raw,sqlite3_finalize);
    require(rc==SQLITE_OK,sqlite3_errmsg(handle));
    require(sqlite3_bind_parameter_count(raw)==static_cast<int>(params.size()),"incorrect SQL parameter count");
    int i=0;
    for(const auto &v:params) {
        ++i;
        if(std::holds_alternative<std::nullptr_t>(v)) rc=sqlite3_bind_null(raw,i);
        else if(auto n=std::get_if<Integer>(&v)) rc=sqlite3_bind_int64(raw,i,*n);
        else if(auto s=std::get_if<std::string>(&v))
            rc=sqlite3_bind_text(raw,i,s->data(),static_cast<int>(s->size()),SQLITE_STATIC);
        else {
            const auto &b=bytes(v);
            rc=b.empty() ? sqlite3_bind_zeroblob(raw,i,0) : sqlite3_bind_blob(raw,i,b.data(),static_cast<int>(b.size()),SQLITE_STATIC);
        }
        require(rc==SQLITE_OK,sqlite3_errmsg(handle));
    }
    Rows result;
    while((rc=sqlite3_step(raw))==SQLITE_ROW) {
        Row row;
        for(int col=0;col<sqlite3_column_count(raw);++col) {
            switch(sqlite3_column_type(raw,col)) {
            case SQLITE_NULL: row.emplace_back(nullptr); break;
            case SQLITE_INTEGER: row.emplace_back(sqlite3_column_int64(raw,col)); break;
            case SQLITE_TEXT:
                row.emplace_back(std::string(reinterpret_cast<const char*>(sqlite3_column_text(raw,col)),
                                             sqlite3_column_bytes(raw,col))); break;
            case SQLITE_BLOB: {
                auto p=static_cast<const unsigned char*>(sqlite3_column_blob(raw,col));
                row.emplace_back(p ? Bytes(p,p+sqlite3_column_bytes(raw,col)) : Bytes{}); break;
            }
            default: throw std::runtime_error("unexpected SQL value type");
            }
        }
        result.emplace_back(std::move(row));
    }
    require(rc==SQLITE_DONE,sqlite3_errmsg(handle));
    return result;
}
Value Database::scalar(const std::string &sql,const Row &params)
{
    auto rows=query(sql,params);
    require(rows.size()==1 && rows[0].size()==1,"expected one SQL value");
    return std::move(rows[0][0]);
}
static int nibble(unsigned char c)
{
    if(c>='0' && c<='9') return c-'0';
    if(c>='A' && c<='F') return c-'A'+10;
    if(c>='a' && c<='f') return c-'a'+10;
    return -1;
}
static void unhex(sqlite3_context *ctx,int,sqlite3_value **v)
{
    auto data=sqlite3_value_text(v[0]);
    int n=sqlite3_value_bytes(v[0]);
    if(!data || n%2) { sqlite3_result_error(ctx,"invalid hex field",-1); return; }
    if(!n) { sqlite3_result_zeroblob(ctx,0); return; }
    auto out=static_cast<unsigned char*>(sqlite3_malloc(n/2));
    if(!out) { sqlite3_result_error_nomem(ctx); return; }
    for(int i=0;i<n;i+=2) {
        int hi=nibble(data[i]),lo=nibble(data[i+1]);
        if(hi<0 || lo<0) { sqlite3_free(out); sqlite3_result_error(ctx,"invalid hex field",-1); return; }
        out[i/2]=static_cast<unsigned char>(16*hi+lo);
    }
    sqlite3_result_blob(ctx,out,n/2,sqlite3_free);
}
void add_codecs(sqlite3 *db)
{
    int rc=sqlite3_create_function(db,"sl_unhex",1,SQLITE_UTF8|SQLITE_DETERMINISTIC,nullptr,unhex,nullptr,nullptr);
    require(rc==SQLITE_OK,sqlite3_errmsg(db));
}
Bytes pack(const std::string &header,const Bytes &film)
{
    require(!header.empty() && header.size()<=max_attachment-12 &&
            film.size()<=max_attachment-12-header.size(),"invalid attachment size");
    Bytes out(magic,magic+8);
    out.reserve(12+header.size()+film.size());
    for(unsigned shift=0;shift<32;shift+=8)
        out.push_back(static_cast<unsigned char>(header.size()>>shift));
    out.insert(out.end(),header.begin(),header.end());
    out.insert(out.end(),film.begin(),film.end());
    return out;
}
Attachment unpack(const Bytes &packet)
{
    require(packet.size()>=12 && std::equal(magic,magic+8,packet.begin()),"invalid network attachment");
    uint32_t length=0;
    for(unsigned i=0;i<4;++i) length|=uint32_t(packet[8+i])<<(8*i);
    require(length>0 && length<=packet.size()-12 && packet.size()<=max_attachment,"invalid attachment length");
    auto body=packet.begin()+12;
    return {std::string(body,body+length),Bytes(body+length,packet.end())};
}
std::string random_id()
{
    unsigned char b[16];
    sqlite3_randomness(sizeof b,b);
    std::string id;
    constexpr char hex[]="0123456789abcdef";
    for(auto c:b) { id+=hex[c>>4]; id+=hex[c&15]; }
    return id;
}
Bytes read_file(const std::string &path)
{
    std::ifstream f(path,std::ios::binary|std::ios::ate);
    require(f.good(),"cannot open "+path);
    auto n=f.tellg();
    require(n>=0 && n<=static_cast<std::streamoff>(max_attachment),"invalid attachment size");
    Bytes data(static_cast<size_t>(n));
    f.seekg(0);
    require(static_cast<bool>(f.read(reinterpret_cast<char*>(data.data()),n)),"cannot read "+path);
    return data;
}
void publish(const std::string &path,const Bytes &payload)
{
    if(!std::filesystem::exists(path)) {
        auto temp=path+"."+random_id()+".tmp";
        FILE *f=std::fopen(temp.c_str(),"wbx");
        require(f!=nullptr,"cannot stage attachment in outbound directory");
        bool ok=std::fwrite(payload.data(),1,payload.size(),f)==payload.size() && !std::fflush(f);
#ifdef _WIN32
        if(ok) ok=_commit(_fileno(f))==0;
#else
        if(ok) ok=fsync(fileno(f))==0;
#endif
        if(std::fclose(f)) ok=false;
        int rc=ok ? publish_new_file(temp.c_str(),path.c_str()) : SQLITE_IOERR;
        std::remove(temp.c_str());
        require(rc==SQLITE_OK || rc==SQLITE_CONSTRAINT,"cannot publish outbound attachment");
    }
    require(read_file(path)==payload,"outbound attachment contents conflict");
}
}
