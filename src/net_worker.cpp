#include "net_worker.hpp"
#include "inbound.hpp"
#include "maintenance.h"
#include <algorithm>
#include <climits>
#include <ctime>
#include <filesystem>
#include <iostream>
#include <fstream>
#include <sstream>
#include <map>

namespace net {
static const char schema[]=R"SQL(
CREATE TABLE IF NOT EXISTS net_nodes(number INTEGER PRIMARY KEY CHECK(number BETWEEN 0 AND 1295),address TEXT NOT NULL UNIQUE);
CREATE TABLE IF NOT EXISTS net_number_history(number INTEGER PRIMARY KEY,address TEXT UNIQUE NOT NULL);
CREATE TABLE IF NOT EXISTS net_peer(address TEXT PRIMARY KEY,cursor INTEGER DEFAULT 0,catalog TEXT);
CREATE TABLE IF NOT EXISTS net_owner(team TEXT PRIMARY KEY,board TEXT NOT NULL,revision INTEGER DEFAULT 0);
CREATE TABLE IF NOT EXISTS net_sent(id INTEGER PRIMARY KEY AUTOINCREMENT,dest TEXT,payload BLOB);
CREATE TABLE IF NOT EXISTS net_imported(source TEXT,name TEXT,id TEXT NOT NULL,PRIMARY KEY(source,name));
CREATE TABLE IF NOT EXISTS net_seen(source TEXT,id TEXT,PRIMARY KEY(source,id));
CREATE TABLE IF NOT EXISTS net_state(revision INTEGER NOT NULL);
INSERT INTO net_state SELECT 0 WHERE NOT EXISTS(SELECT 1 FROM net_state);
)SQL";

struct Site {
    std::string local,hub;
    bool central() const { return local==hub; }
};
static bool address(const std::string &name)
{
    Address a;
    return name.find('\0')==std::string::npos && ftn_address(name.c_str(),&a);
}
static int board_number(const std::string &s)
{
    require(!s.empty() && s.size()<=4 && s.find_first_not_of("0123456789")==s.npos,
            "board number must be a decimal number from 0 to 1295");
    int n=std::stoi(s);
    require(n<=1295,"board number exceeds 1295");
    return n;
}

std::string nodes_path(const std::string &database)
{
    std::filesystem::path path(database);
    if(sqlite3_stricmp(path.extension().string().c_str(),".db")==0)
        return path.replace_extension(".nodes").string();
    return database+".nodes";
}

static std::string node_list(Database &db)
{
    std::string list;
    for(const auto &r:db.query("SELECT number,address FROM net_nodes ORDER BY number"))
        list+=std::to_string(integer(r[0]))+" "+text(r[1])+"\n";
    return list;
}

// The coordinator edits the hub copy. Import the entire file in the caller's
// transaction before processing mail. Never silently reassign a sender prefix.
static void read_hub_nodes(Database &db,const Site &site)
{
    auto path=nodes_path(sqlite3_db_filename(db.connection(),"main"));
    std::ifstream file(path);
    require(file.is_open(),"cannot read board directory "+path);
    std::map<int,std::string> nodes;
    std::string line;
    while(std::getline(file,line)) {
        auto comment=line.find('#');
        if(comment!=line.npos) line.resize(comment);
        std::istringstream row(line);
        std::string number,addr,extra;
        if(!(row>>number)) continue;
        require((row>>addr) && !(row>>extra) && address(addr),"invalid board directory line: "+line);
        require(nodes.emplace(board_number(number),addr).second,"duplicate board number: "+number);
    }
    require(file.eof() && !file.bad(),"error reading board directory");
    require(nodes.count(0) && nodes.at(0)==site.hub,"board 0 must be the hub");
    // Keep retired prefixes reserved so an old packet can never share a
    // filename with a new board. Re-enabling the same assignment is safe.
    db.exec("INSERT OR IGNORE INTO net_number_history SELECT number,address FROM net_nodes");
    for(const auto &r:db.query("SELECT number,address FROM net_nodes")) {
        int n=int(integer(r[0]));
        auto it=nodes.find(n);
        if(it==nodes.end()) {
            db.query("DELETE FROM net_peer WHERE address=?",{r[1]});
            db.query("DELETE FROM net_sent WHERE dest=?",{r[1]});
            db.query("DELETE FROM net_nodes WHERE number=?",{n});
        } else {
            require(it->second==text(r[1]),"board number already assigned to another address");
            nodes.erase(it);
        }
    }
    for(const auto &entry:nodes) {
        Row mapping={entry.first,entry.second};
        db.query("INSERT OR IGNORE INTO net_number_history VALUES(?,?)",mapping);
        require(integer(db.scalar("SELECT count(*) FROM net_number_history WHERE number=? AND address=?",mapping))==1,
                "board number or address already assigned");
        db.query("INSERT INTO net_nodes VALUES(?,?)",mapping);
    }
}

static void write_member_nodes(Database &db)
{
    auto path=nodes_path(sqlite3_db_filename(db.connection(),"main"));
    auto list=node_list(db);
    Bytes data(list.begin(),list.end());
    if(std::filesystem::exists(path) && read_file(path)==data) return;
    auto temp=path+"."+random_id()+".tmp";
    publish(temp,data);
    try { std::filesystem::rename(temp,path); }
    catch(...) { std::filesystem::remove(temp); throw; }
}

static std::string packet_name(Integer board,Integer sequence,const std::string &league)
{
    constexpr char digits[]="0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    constexpr Integer sequence_limit=36*36*36*36;
    require(board>=0 && board<36*36 && sequence>0 && sequence<sequence_limit,
            "packet filename sequence exhausted or invalid board number");
    std::string name="SW000000."+league;
    name[2]=digits[board/36];
    name[3]=digits[board%36];
    for(int i=7;i>=4;--i) {
        name[i]=digits[sequence%36];
        sequence/=36;
    }
    return name;
}

static bool identifier(const std::string &s)
{
    return s.size()==32 && s.find_first_not_of("0123456789abcdef")==s.npos;
}
static Row fields(Database &db,const std::string &json,std::initializer_list<const char*> paths)
{
    std::string sql="SELECT ";
    for(auto path:paths) sql+="json_extract(?1,'$."+std::string(path)+"'),";
    sql.pop_back();
    return db.query(sql,{json}).at(0);
}
static void enqueue(Database &db,const Site &site,const Value &dest,const Value &kind,const Value &body,const Bytes &film={})
{
    auto msg=db.scalar("SELECT json_object('source',?,'dest',?,'kind',?,'rules',?,'id',?,'body',json(?),'league',(SELECT id FROM net_channel),'board',(SELECT number FROM net_nodes WHERE address=?))",
                       {site.local,dest,kind,RULESET,random_id(),body,site.local});
    db.query("INSERT INTO net_sent(dest,payload) VALUES(?,?)",{dest,pack(text(msg),film)});
}
static Value published(Database &db,const Value &team,const Value &rev,const Value &lineup,
                       const Value &retired,const Value &learned)
{
    return db.scalar(R"SQL(SELECT json_object('team',?1,'rev',?2,'lineup',hex(?3),'retired',?4,
        'learned',json(?5),'names',json((SELECT json_group_array(json_array(kind,hex(label))) FROM
        (SELECT kind,label FROM names WHERE board='' AND account=?1 AND kind<=?4+3 ORDER BY kind)))))SQL",
        {team,rev,lineup,retired,learned});
}
static Value learned_for(Database &db,const Value &team)
{
    return db.scalar("SELECT json_group_array(json_array(unit,skill)) FROM net_published_skills WHERE team=?",{team});
}
static void club_jobs(Database &db,const Site &site)
{
    const auto jobs=db.query(R"SQL(SELECT j.id,j.kind,j.team,j.rev,j.lineup,j.retired,j.practice_opponent,j.welcome_opponent,j.game
        FROM net_jobs j JOIN net_login l ON l.team=j.team JOIN team_claims c ON c.account=j.team
        WHERE l.last_names IS NOT NULL ORDER BY j.id)SQL");
    for(const auto &j:jobs) {
        auto learned=db.scalar("SELECT json_group_array(json_array(unit,skill)) FROM net_job_skills WHERE job=?",{j[0]});
        Value body;
        if(text(j[1])=="welcome") {
            auto last=db.query("SELECT rev,last_team,last_retired FROM net_login WHERE team=?",{j[2]}).at(0);
            body=published(db,j[2],last[0],last[1],last[2],learned_for(db,j[2]));
            body=db.scalar("SELECT json_set(?,'$.opponent',?)",{body,j[7]});
        } else if(text(j[1])=="play") {
            auto last=db.query("SELECT rev,last_team,last_retired FROM net_login WHERE team=?",{j[2]}).at(0);
            body=published(db,j[2],last[0],last[1],last[2],learned_for(db,j[2]));
            body=db.scalar(R"SQL(SELECT json_set(?,'$.trial',hex(?),'$.generation',?,
                '$.trial_skills',json(?),'$.opponent',?))SQL",
                {body,j[4],j[5],learned,j[6]});
        } else {
            body=published(db,j[2],j[3],j[4],j[5],learned);
            if(text(j[1])=="config") body=db.scalar("SELECT json_set(?,'$.game',?)",{body,j[8]});
        }
        enqueue(db,site,site.hub,j[1],body);
        db.query("DELETE FROM net_jobs WHERE id=?",{j[0]});
    }
}
static void check_training(Database &db,const Value &team,const Value &lineup,Integer generation,
                           const Value &ledger,bool commit)
{
    require(generation>=0 && generation<=INT_MAX-SQUAD,"invalid roster generation");
    db.exec("CREATE TEMP TABLE IF NOT EXISTS claimed(unit INTEGER,skill INTEGER,PRIMARY KEY(unit,skill)); DELETE FROM claimed");
    require(text(db.scalar("SELECT json_type(?)",{ledger}))=="array","invalid training ledger");
    auto entries=db.query("SELECT json_extract(value,'$[0]'),json_extract(value,'$[1]') FROM json_each(?)",{ledger});
    for(const auto &r:entries) {
        Integer unit=integer(r[0]),skill=integer(r[1]);
        require(unit>0 && unit<=generation+SQUAD && skill>0 && skill<=0x8000 &&
                !(skill & (skill-1)) && (skill & TRAINING_MASK),"invalid training entry");
        db.query("INSERT OR IGNORE INTO claimed VALUES(?,?)",r);
    }
    auto club=db.scalar("SELECT id FROM clubs WHERE coach=?",{team});
    std::string missing="SELECT unit,skill FROM claimed EXCEPT SELECT unit,skill FROM training_spent WHERE club=?1";
    require(integer(db.scalar("SELECT count(*)<=sl_balance(?2) FROM ("+missing+")",{club,team})),
            "insufficient earned training credits");
    for(int slot=0;slot<SQUAD;++slot) {
        auto unit=generation+1+(slot+SQUAD-generation%SQUAD)%SQUAD;
        require(integer(db.scalar("SELECT coalesce(sum(skill),0)=sl_skills(?,?) FROM claimed WHERE unit=?",
                                  {lineup,slot,unit})),"training ledger and lineup disagree");
    }
    if(commit) {
        require(!integer(db.scalar("SELECT EXISTS(SELECT unit,skill FROM training_spent WHERE club=? EXCEPT SELECT unit,skill FROM claimed)",{club})),
                "new revision lost a training purchase");
        db.query("INSERT INTO training_spent SELECT ?1,unit,skill FROM ("+missing+")",{club});
    }
}
static bool register_team(Database &db,const std::string &source,const std::string &body,Integer received)
{
    auto r=fields(db,body,{"team","rev","retired","lineup","learned","names"});
    const auto &team=r[0];
    require(identifier(text(team)) && integer(r[1])>0,"invalid team revision");
    require(!integer(db.scalar("SELECT count(*) FROM net_login WHERE team=?",{team})),"team belongs to hub");
    auto owner=db.query("SELECT board,revision FROM net_owner WHERE team=?",{team});
    if(integer(db.scalar("SELECT EXISTS(SELECT 1 FROM removed_teams WHERE team=?)",{team}))) return false;
    if(!owner.empty())
        require(text(owner[0][0])==source,"team belongs to another board");
    const auto names=db.query("SELECT json_extract(value,'$[0]'),sl_unhex(json_extract(value,'$[1]')) FROM json_each(?)",{r[5]});
    const Row *claim=nullptr;
    for(const auto &name:names) {
        if(integer(name[0])==TEAM_NAME) {
            require(!claim,"multiple team names in registration");
            claim=&name;
        }
    }
    require(claim,"registration is missing its team name");
    auto accepted=db.query("SELECT label FROM names WHERE board='' AND kind=0 AND account=?",{team});
    if(!accepted.empty() && accepted[0][0]!=claim->at(1)) return false;
    if(integer(db.scalar("SELECT EXISTS(SELECT 1 FROM team_claims WHERE key=sl_team_key(?) AND account IS NOT ?)",
                         {claim->at(1),team}))) return false;
    if(!owner.empty() && integer(owner[0][1])>=integer(r[1])) return !accepted.empty();
    db.scalar("SELECT sl_admit(?,?)",{team,received});
    auto current=db.scalar("SELECT retired FROM clubs WHERE coach=?",{team});
    auto lineup=db.scalar("SELECT sl_unhex(?)",{r[3]});
    check_training(db,team,lineup,integer(r[2]),r[4],true);
    lineup=db.scalar("SELECT sl_advance(?,?,?)",{lineup,r[2],current});
    for(const auto &name:names) {
        const auto &label=bytes(name[1]);
        require(integer(name[0])>=-1 && integer(name[0])<=integer(current)+3 && !label.empty() && label.size()<36 &&
                label.front()!=' ' && label.back()!=' ' &&
                std::none_of(label.begin(),label.end(),[](unsigned c){return c<32 || c==127 || c==255;}),"invalid roster name");
        db.query("INSERT OR IGNORE INTO names VALUES('',?,?,?)",{team,name[0],name[1]});
    }
    db.query("UPDATE coaches_v1 SET draft=?1,published=?1 WHERE name=?2",{lineup,team});
    db.query("INSERT OR REPLACE INTO net_owner VALUES(?,?,?)",{team,source,r[1]});
    return true;
}
struct Side {
    Value name,lineup,retired;
    int cpu;
    std::string board;
};
struct Match {
    Integer id;
    Bytes stats;
};
static Match play(Database &db,const Value &season,const Value &seed,const Side &home,const Side &away)
{
    db.query(R"SQL(INSERT INTO fixtures(rules,season,seed,home,away,home_cpu,cpu,left_team,right_team,
                    home_retired,away_retired) VALUES(?,?,?,?,?,?,?,?,?,?,?))SQL",
        {RULESET,season,seed,home.name,away.name,home.cpu,away.cpu,home.lineup,away.lineup,home.retired,away.retired});
    auto id=db.last_id();
    auto film=db.scalar("SELECT sl_pack(?,?,?)",{home.lineup,away.lineup,seed});
    auto stats=bytes(db.scalar("SELECT sl_stats(?)",{film}));
    db.query("INSERT INTO net_film VALUES(?,NULL,?,?,?)",{id,film,int(stats.at(0)),int(stats.at(1))});
    return {id,std::move(stats)};
}
static void exhibition(Database &db,const std::string &body)
{
    auto r=fields(db,body,{"team","opponent","generation","trial_skills","trial"});
    auto cpu=db.query("SELECT cpu_team,retired FROM clubs WHERE id<=0 AND cpu_name=?",{r[1]});
    require(cpu.size()==1,"unknown practice opponent");
    Side away{r[1],cpu[0][0],cpu[0][1],1,{}};
    auto retired=db.scalar("SELECT retired FROM clubs WHERE coach=?",{r[0]});
    auto trial=db.scalar("SELECT sl_unhex(?)",{r[4]});
    check_training(db,r[0],trial,integer(r[2]),r[3],false);
    Side home{r[0],db.scalar("SELECT sl_advance(?,?,?)",{trial,r[2],retired}),retired,0,{}};
    uint32_t seed;
    sqlite3_randomness(sizeof seed,&seed);
    auto m=play(db,db.scalar("SELECT max(id) FROM seasons"),Integer(seed),home,away);
    db.query("INSERT INTO exhibition_scores VALUES(?,?,?)",{m.id,int(m.stats[0]),int(m.stats[1])});
}

struct CatalogTable { const char *name,*columns,*source; };
static const CatalogTable tables[]={
    {"net_nodes","number,address","net_nodes"},
    {"seasons","id,start,days","seasons"},{"clubs","id,coach,retired,cpu_name","clubs"},
    {"training_floor","season,club,earned","training_floor"},
    {"removed_teams","team,banned","removed_teams"},{"early_close","season,stamp","early_close"},
    {"void_games","game","void_games"},
    {"club_byes","season,club,week,mask","club_byes"},
    {"late_entries","season,club,opening,choice,film","late_entries"},
    {"entries","season,club","entries"},{"season_games","id,season,kickoff,home,away,seed","season_games"},
    {"names","account,kind,hex(label)","names WHERE board=''"}
};
static Value catalog(Database &db)
{
    std::string sql="SELECT json_object(";
    for(const auto &t:tables) {
        sql+="'"+std::string(t.name)+"',json((SELECT json_group_array(json(a)) FROM (SELECT json_array("+
            t.columns+") a FROM "+t.source+" ORDER BY "+std::string(t.columns)+"))),";
    }
    sql.back()=')';
    return db.scalar(sql);
}
static Value enqueue_films(Database &db,const Site &site,const Value &dest,Value cursor)
{
    std::string manifest="[";
    Bytes payload;
    for(;;) {
        auto films=db.query(R"SQL(SELECT f.id,json_object('id',f.id,'season',f.season,'seed',f.seed,
        'teams',json_array(home,away),'cpu',json_array(home_cpu,cpu),'retired',json_array(home_retired,away_retired),
        'private',json_array(CASE WHEN home_cpu=0 AND h.board=?2 THEN hex(left_team) ELSE '' END,
                             CASE WHEN cpu=0 AND a.board=?2 THEN hex(right_team) ELSE '' END),
        'game',n.game,'cup',json((SELECT json_array(round,hboard,aboard,hp,ap,id IN (SELECT film FROM net_final))
            FROM cup_games WHERE id=f.id)),'bytes',length(n.data)),n.data
        FROM fixtures f JOIN net_film n ON n.id=f.id LEFT JOIN net_owner h ON h.team=f.home
        LEFT JOIN net_owner a ON a.team=f.away WHERE f.id>?1 ORDER BY f.id LIMIT 64)SQL",
            {cursor,dest});
        if(films.empty()) break;
        for(const auto &film:films) {
            const auto &data=bytes(film[2]);
            require(!data.empty() && data.size()<=FILM_MAX,"invalid stored film length");
            if(manifest.size()>1) manifest+=',';
            manifest+=text(film[1]);
            payload.insert(payload.end(),data.begin(),data.end());
        }
        cursor=films.back()[0];
    }
    if(!payload.empty()) {
        manifest+=']';
        enqueue(db,site,dest,"films",manifest,payload);
    }
    return cursor;
}
static void distribute(Database &db,const Site &site)
{
    auto peers=db.query("SELECT address,cursor,catalog FROM net_peer");
    if(peers.empty()) return;
    // Keep one exact snapshot. Every peer cursor refers to its revision.
    db.exec("CREATE TABLE IF NOT EXISTS net_catalog_cache(id INTEGER PRIMARY KEY CHECK(id=1),data TEXT NOT NULL)");
    auto data=catalog(db);
    db.query("INSERT INTO net_catalog_cache VALUES(1,?) ON CONFLICT(id) DO UPDATE SET data=excluded.data WHERE data<>excluded.data",{data});
    const bool changed=db.changes()!=0;
    Integer rev=integer(db.scalar("SELECT revision FROM net_state"));
    const Value previous_stamp=std::to_string(rev);
    const bool requested=std::any_of(peers.begin(),peers.end(),[&](const Row &p){return p[2]!=previous_stamp;});
    // A forced resync must be newer even when the catalog contents are identical.
    if(changed || requested) db.query("UPDATE net_state SET revision=?",{++rev});
    auto stamp=std::to_string(rev);
    for(const auto &p:peers) {
        const auto &dest=p[0];
        if(changed || p[2]!=previous_stamp)
            enqueue(db,site,dest,"catalog",db.scalar("SELECT json_object('revision',?,"
                "'tables',json_set(?, '$.net_nodes',json((SELECT json_group_array(json_array(number,address))"
                " FROM net_nodes WHERE number=0 OR address=?))))",{rev,data,dest}));
        auto cursor=enqueue_films(db,site,dest,p[1]);
        db.query("UPDATE net_peer SET cursor=?,catalog=? WHERE address=?",{cursor,stamp,dest});
    }
}
static void apply_catalog(Database &db,const std::string &body)
{
    auto r=fields(db,body,{"revision","tables"});
    if(integer(r[0])<=integer(db.scalar("SELECT revision FROM net_state"))) return;
    for(const auto &t:tables) {
        require(text(db.scalar("SELECT json_type(?,?)",{r[1],std::string("$.")+t.name}))=="array","incomplete scouting catalog");
    }
    for(const auto &g:db.query(R"SQL(SELECT p.name,coalesce(c.retired,0),json_extract(value,'$[2]')
        FROM json_each(?,'$.clubs') JOIN coaches_v1 p ON p.name=json_extract(value,'$[1]')
        LEFT JOIN clubs c ON c.coach=p.name WHERE coalesce(c.retired,0)<>json_extract(value,'$[2]'))SQL",{r[1]}))
        db.query("UPDATE coaches_v1 SET draft=sl_advance(draft,?2,?3),published=sl_advance(published,?2,?3) WHERE name=?1",g);
    // Release provisional claims before the hub's names are inserted. A late
    // catalog can displace only the name it conflicts with, never a fresh choice.
    db.exec("CREATE TEMP TABLE IF NOT EXISTS official_names(account TEXT PRIMARY KEY COLLATE NOCASE,label BLOB,key BLOB UNIQUE);"
            "DELETE FROM official_names");
    db.query(R"SQL(INSERT INTO official_names SELECT account,label,sl_team_key(label) FROM
        (SELECT json_extract(value,'$[0]') account,sl_unhex(json_extract(value,'$[2]')) label
         FROM json_each(?,'$.names') WHERE json_extract(value,'$[1]')=0))SQL",{r[1]});
    db.exec(R"SQL(DELETE FROM names WHERE board='' AND kind=0 AND (
        EXISTS(SELECT 1 FROM official_names o WHERE o.key=sl_team_key(names.label) AND o.account<>names.account)
        OR EXISTS(SELECT 1 FROM official_names o WHERE o.account=names.account AND o.label<>names.label)
        OR (account NOT IN (SELECT team FROM net_login) AND account NOT IN (SELECT account FROM official_names))))SQL");
    db.exec("DELETE FROM entries;DELETE FROM late_entries");
    for(const auto &t:tables) {
        std::string sql;
        if(std::string(t.name)=="names")
            sql="INSERT OR IGNORE INTO names SELECT '',json_extract(value,'$[0]'),json_extract(value,'$[1]'),sl_unhex(json_extract(value,'$[2]'))";
        else {
            sql="INSERT OR REPLACE INTO "+std::string(t.name)+"("+t.columns+") SELECT ";
            size_t count=1+std::count(t.columns,t.columns+std::char_traits<char>::length(t.columns),',');
            for(size_t i=0;i<count;++i) sql+="json_extract(value,'$["+std::to_string(i)+"]'),";
            sql.pop_back();
        }
        sql+=" FROM json_each(?,?)";
        if(std::string(t.name)=="removed_teams") sql+=" WHERE true ON CONFLICT(team) DO UPDATE SET banned=max(banned,excluded.banned)";
        db.query(sql,{r[1],std::string("$.")+t.name});

    }
    db.exec("DELETE FROM net_jobs WHERE team IN (SELECT team FROM removed_teams);"
            "DELETE FROM coaches_v1 WHERE name IN (SELECT team FROM removed_teams);"
            "DELETE FROM coach_books WHERE coach IN (SELECT team FROM removed_teams)");
    db.exec("UPDATE season_games SET (film,hg,ag)=(SELECT id,hg,ag FROM net_film WHERE game=season_games.id) WHERE EXISTS(SELECT 1 FROM net_film WHERE game=season_games.id)");
    db.query("UPDATE net_state SET revision=?",{r[0]});
}
static void tally(Database &db,const Value &season,const Side &side,const Bytes &stats,int offset)
{
    const int start=2+offset*5*SQUAD;
    require(stats.size()==2+10*SQUAD,"invalid game statistics");
    db.scalar("SELECT sl_tally(?,?,?,?,?,?)",
              {season,side.board,side.name,side.cpu,side.retired,Bytes(stats.begin()+start,stats.begin()+start+5*SQUAD)});
}
static void cup_row(Database &db,const Value &film,const Value &season,const Side &home,const Side &away,
                    const Value &seed,const Value &round,int hg,int ag,const Value &hp,const Value &ap,bool final)
{
    if(final) db.query("INSERT INTO net_final VALUES(?,?)",{season,film});
    db.query("INSERT INTO cup_games(id,season,round,home,away,hboard,aboard,hg,ag,hp,ap,seed) VALUES(?,?,?,?,?,?,?,?,?,?,?,?)",
             {film,season,round,home.name,away.name,home.board,away.board,hg,ag,hp,ap,seed});
}
static void receive_film(Database &db,const std::string &body,const Bytes &film)
{
    auto r=fields(db,body,{"id","season","seed","game","cup","teams[0]","teams[1]",
                           "cpu[0]","cpu[1]","retired[0]","retired[1]","private[0]","private[1]"});
    if(integer(db.scalar("SELECT EXISTS(SELECT 1 FROM net_film WHERE id=?)",{r[0]}))) return;
    auto stats=bytes(db.scalar("SELECT sl_stats(?)",{film}));
    int hg=stats.at(0),ag=stats.at(1);
    Side home{r[5],r[11],r[9],int(integer(r[7])),""};
    Side away{r[6],r[12],r[10],int(integer(r[8])),""};
    db.query(R"SQL(INSERT INTO fixtures(id,rules,season,seed,home,away,home_cpu,cpu,home_retired,away_retired,
        left_team,right_team) VALUES(?,?,?,?,?,?,?,?,?,?,sl_unhex(?),sl_unhex(?)))SQL",
        {r[0],RULESET,r[1],r[2],home.name,away.name,r[7],r[8],r[9],r[10],r[11],r[12]});
    db.query("INSERT INTO net_film VALUES(?,?,?,?,?)",{r[0],r[3],film,hg,ag});
    if(!std::holds_alternative<std::nullptr_t>(r[4])) {
        auto cup=db.query(R"SQL(SELECT json_extract(?1,'$[0]'),json_extract(?1,'$[1]'),json_extract(?1,'$[2]'),
            json_extract(?1,'$[3]'),json_extract(?1,'$[4]'),json_extract(?1,'$[5]'))SQL",{r[4]}).at(0);
        home.board=text(cup[1]); away.board=text(cup[2]);
        cup_row(db,r[0],r[1],home,away,r[2],cup[0],hg,ag,cup[3],cup[4],integer(cup[5])!=0);
    } else if(!std::holds_alternative<std::nullptr_t>(r[3])) {
        db.query("UPDATE season_games SET film=?,hg=?,ag=? WHERE id=?",{r[0],hg,ag,r[3]});
    } else {
        db.query("INSERT INTO exhibition_scores VALUES(?,?,?)",{r[0],hg,ag});
        return;
    }
    tally(db,r[1],home,stats,0);
    tally(db,r[1],away,stats,1);
}
static void receive_films(Database &db,const std::string &manifest,const Bytes &payload)
{
    require(integer(db.scalar("SELECT json_type(?1)='array' AND json_array_length(?1)>0",
                              {manifest}))==1,"invalid film count");
    auto films=db.query("SELECT value,json_extract(value,'$.bytes') FROM json_each(?) ORDER BY key",{manifest});
    size_t offset=0;
    for(const auto &film:films) {
        Integer size=integer(film[1]);
        require(size>0 && size<=FILM_MAX && size_t(size)<=payload.size()-offset,"invalid film length");
        auto start=payload.begin()+offset;
        receive_film(db,text(film[0]),Bytes(start,start+size));
        offset+=size_t(size);
    }
    require(offset==payload.size(),"unexpected data after films");
}
// A sysop must be able to signal a running cup while its worker owns the
// league write transaction. An exclusive SQLite lock on this sidecar also
// releases automatically if the sysop process exits before committing.
std::unique_ptr<Database> cup_control(const std::string &path)
{
    sqlite3 *raw=nullptr;
    int rc=sqlite3_open((path+".cup-lock").c_str(),&raw);
    auto control=std::make_unique<Database>(raw);
    require(rc==SQLITE_OK,"cannot open cup control beside league database");
    return control;
}
static bool cancellation_requested(Database &control)
{
    int rc=sqlite3_exec(control.connection(),"SELECT count(*) FROM sqlite_master",nullptr,nullptr,nullptr);
    if(rc==SQLITE_BUSY) return true;
    require(rc==SQLITE_OK,sqlite3_errstr(rc));
    return false;
}

static void playoffs(Database &db,const Site &site)
{
    for(const auto &s:db.query("SELECT DISTINCT season FROM finalists WHERE season NOT IN (SELECT season FROM net_final)")) {
        auto season=s[0];
        auto finalists=db.query(R"SQL(SELECT coach,f.team,retired,coalesce(o.board,?2) FROM finalists f
            LEFT JOIN net_owner o ON o.team=f.coach WHERE f.season=?1 ORDER BY place)SQL",{season,site.local});
        std::map<std::pair<int,std::string>,Side> qualified;
        std::map<std::string,int> ranks;
        for(const auto &r:finalists) {
            auto board=text(r[3]);
            int rank=++ranks[board];
            if(rank<=2) qualified[{rank,board}]={r[0],r[1],r[2],0,board};
        }
        if(qualified.size()<2) continue;
        auto control=cup_control(sqlite3_db_filename(db.connection(),"main"));
        if(cancellation_requested(*control)) return;
        db.exec("SAVEPOINT cup_bracket");
        std::vector<const Side*> teams;
        for(const auto &entry:qualified) teams.push_back(&entry.second);
        std::vector<size_t> order{0};
        while(order.size()<teams.size()) {
            std::vector<size_t> next;
            for(auto seed:order) { next.push_back(seed); next.push_back(2*order.size()-1-seed); }
            order=std::move(next);
        }
        std::vector<const Side*> bracket;
        for(auto index:order) bracket.push_back(index<teams.size() ? teams[index] : nullptr);
        for(int round=1;bracket.size()>1;++round) {
            std::vector<const Side*> next;
            for(size_t i=0;i<bracket.size();i+=2) {
                auto home=bracket[i],away=bracket[i+1];
                if(!home || !away) { next.push_back(home ? home : away); continue; }
                if(cancellation_requested(*control)) {
                    db.exec("ROLLBACK TO cup_bracket; RELEASE cup_bracket");
                    return;
                }
                uint32_t seed;
                sqlite3_randomness(sizeof seed,&seed);
                auto m=play(db,season,Integer(seed),*home,*away);
                int hg=m.stats[0],ag=m.stats[1];
                uint8_t pens[2]={};
                if(hg==ag) cup_shootout(seed,pens);
                cup_row(db,m.id,season,*home,*away,Integer(seed),round,hg,ag,int(pens[0]),int(pens[1]),bracket.size()==2);
                tally(db,season,*home,m.stats,0);
                tally(db,season,*away,m.stats,1);
                next.push_back(hg>ag || (hg==ag && pens[0]>pens[1]) ? home : away);
            }
            bracket=std::move(next);
        }
        if(cancellation_requested(*control)) {
            db.exec("ROLLBACK TO cup_bracket; RELEASE cup_bracket");
            return;
        }
        db.exec("RELEASE cup_bracket");
    }
}
// Tombstones retain the team identity for historical films and make old
// configuration packets harmless, even if withdrawal arrives before the join.
static void withdraw(Database &db,const Value &team,bool ban)
{
    db.query("INSERT INTO removed_teams VALUES(?,?) ON CONFLICT(team) DO UPDATE SET banned=max(banned,excluded.banned)",{team,int(ban)});
    db.query("DELETE FROM net_jobs WHERE team=?",{team});
    db.query("DELETE FROM coach_books WHERE coach=?",{team});
    db.query("DELETE FROM coaches_v1 WHERE name=?",{team});
    if(network_mode(db.connection())==MEMBER) return;
    db.query("DELETE FROM finalists WHERE coach=? AND season NOT IN (SELECT season FROM net_final)",{team});
    if(network_mode(db.connection())==STANDALONE)
        db.exec("UPDATE finalists SET place=1 WHERE place=2 AND season NOT IN (SELECT season FROM net_final)"
                " AND season NOT IN (SELECT season FROM finalists WHERE place=1)");
    db.query("INSERT OR IGNORE INTO void_games SELECT g.id FROM season_games g JOIN clubs c"
             " ON c.id IN (g.home,g.away) WHERE c.coach=? AND g.film IS NULL",{team});
    db.query("DELETE FROM late_entries WHERE club=(SELECT id FROM clubs WHERE coach=?) AND film IS NULL",{team});
    db.query("UPDATE late_entries SET choice=NULL WHERE choice=(SELECT id FROM clubs WHERE coach=?) AND film IS NULL",{team});
}

void remove_team(Database &db,const std::string &team,bool ban)
{
    auto site=db.query("SELECT local,hub FROM net_site");
    if(!site.empty() && site[0][0]!=site[0][1]) {
        require(integer(db.scalar("SELECT EXISTS(SELECT 1 FROM net_login WHERE team=?)",{team})),
                "members can remove only their own teams");
        enqueue(db,{text(site[0][0]),text(site[0][1])},site[0][1],"remove",
                db.scalar("SELECT json_object('team',?,'ban',?)",{team,int(ban)}));
    } else db.scalar("SELECT sl_tick(?)",{Integer(std::time(nullptr))});
    withdraw(db,team,ban);
}

void maintenance(Database &db)
{
    db.exec("BEGIN IMMEDIATE");
    auto config=db.query("SELECT local,hub FROM net_site");
    require(config.empty() || config[0][0]==config[0][1],"scheduled games run on the hub");
    db.scalar("SELECT sl_tick(?)",{Integer(std::time(nullptr))});
    if(!config.empty()) {
        Site site{text(config[0][0]),text(config[0][1])};
        read_hub_nodes(db,site);
        playoffs(db,site);
    }
    db.exec("COMMIT");
}

static void receive(Database &db,const Site &site,const std::string &from,const Attachment &attachment,Integer received)
{
    const auto &json=attachment.header;
    auto r=fields(db,json,{"source","dest","rules","id","kind","body"});
    require(text(r[0])==from && text(r[1])==site.local && integer(r[2])==RULESET,"sender, destination or rules mismatch");
    require(integer(db.scalar("SELECT json_extract(?,'$.league') IS (SELECT id FROM net_channel)",{json}))!=0,"wrong league");
    require((text(r[4])=="films")==!attachment.film.empty(),"unexpected or missing film data");
    require(identifier(text(r[3])),"invalid packet id");
    require(site.central() ? from!=site.hub && address(from) : from==site.hub,"unexpected sending board");
    auto sender_number=db.scalar("SELECT json_extract(?,'$.board')",{json});
    require(std::holds_alternative<Integer>(sender_number) &&
            integer(db.scalar("SELECT count(*) FROM net_nodes WHERE number=? AND address=?",{sender_number,from}))==1,
            "sender does not match the board directory");
    db.query("INSERT OR IGNORE INTO net_seen VALUES(?,?)",{from,r[3]});
    if(!db.changes()) return;
    auto kind=text(r[4]);
    auto &body=text(r[5]);
    if(site.central()) {
        if(kind=="enroll") {
            db.query("INSERT INTO net_peer(address) VALUES(?) ON CONFLICT(address) DO UPDATE SET cursor=0,catalog=NULL",{from});
            return;
        }
        if(kind=="remove") {
            auto values=fields(db,body,{"team","ban"});
            require(identifier(text(values[0])) && (integer(values[1])==0 || integer(values[1])==1),"invalid withdrawal");
            require(!integer(db.scalar("SELECT EXISTS(SELECT 1 FROM net_login WHERE team=?)",{values[0]})),"hub owns this team");
            db.query("INSERT OR IGNORE INTO net_owner(team,board) VALUES(?,?)",{values[0],from});
            require(db.scalar("SELECT board FROM net_owner WHERE team=?",{values[0]})==Value(from),"wrong team owner");
            db.scalar("SELECT sl_tick(?)",{received});
            withdraw(db,values[0],integer(values[1])!=0);
            return;
        }
        require(kind=="join" || kind=="config" || kind=="play" || kind=="welcome","unknown member packet");
        db.scalar("SELECT sl_tick(?)",{received});
        bool accepted=register_team(db,from,body,received);
        db.query("INSERT OR IGNORE INTO net_peer(address) VALUES(?)",{from});
        if(!accepted) {
            // A newer catalog gives this BBS the winning claim and reopens the
            // team-name prompt. Do not consume a schedule slot for the claimant.
            db.query("UPDATE net_peer SET catalog=NULL WHERE address=?",{from});
            return;
        }
        if(kind=="config") {
            auto mark=fields(db,body,{"game","team","rev"});
            db.query("INSERT OR IGNORE INTO game_orders(game,club) SELECT g.id,c.id FROM clubs c"
                " JOIN net_owner o ON o.team=c.coach JOIN live_games g ON c.id IN (g.home,g.away)"
                " WHERE g.id=? AND c.coach=? AND o.revision=? AND g.film IS NULL"
                " AND g.kickoff>?4 AND g.kickoff<=?4+86400",{mark[0],mark[1],mark[2],received});
        }
        if(kind=="play") exhibition(db,body);
        if(kind=="welcome") {
            auto choice=fields(db,body,{"team","opponent"});
            db.scalar("SELECT sl_welcome(?,?,?)",{choice[0],choice[1],received});
        }
    } else if(kind=="catalog") apply_catalog(db,body);
    else if(kind=="films") receive_films(db,body,attachment.film);
    else throw std::runtime_error("unknown hub packet");
}
// Each attachment is independent. A broken delivery stays in the inbound
// spool, while other imports, games and outgoing replies can still commit.
static std::vector<InboundMail> import_mail(Database &db,const Site &site,const MailSettings &settings,bool &errors)
{
    auto league=text(db.scalar("SELECT id FROM net_channel"));
    std::vector<InboundMail> imported;
    for(auto &mail:inbound_mail(settings,league,site.local,site.hub,errors)) {
        db.exec("SAVEPOINT incoming");
        try {
            if(mail.message.empty()) {
                auto node=db.query("SELECT address FROM net_nodes WHERE number=?",{mail.board});
                require(node.size()==1,"unregistered sender board");
                mail.sender=text(node[0][0]);
                mail.original=read_file(mail.attachment.string());
            }
            auto receipt=db.query("SELECT id FROM net_imported WHERE source=? AND name=?",{mail.sender,mail.name});
            if(mail.attachment.empty()) {
                require(!receipt.empty(),"waiting for attachment "+mail.name);
            } else {
                auto packet=mail.message.empty() ? unpack(mail.original) : unpack(read_file(mail.attachment.string()));
                auto header=fields(db,packet.header,{"id","board"});
                require(integer(header[1])==mail.board,"filename and sender board number disagree");
                require(receipt.empty() || receipt[0][0]==header[0],"packet filename reused");
                receive(db,site,mail.sender,packet,mail.arrived);
                db.query("INSERT OR IGNORE INTO net_imported VALUES(?,?,?)",{mail.sender,mail.name,header[0]});
            }
        } catch(const std::exception &e) {
            db.exec("ROLLBACK TO incoming; RELEASE incoming");
            std::cerr<<mail.input_path()<<": "<<e.what()<<"\n";
            errors=true;
            continue;
        }
        db.exec("RELEASE incoming");
        imported.push_back(std::move(mail));
    }
    return imported;
}
static void dispatch(Database &db,const Site &site,const MailSettings &settings)
{
    for(;;) {
        db.exec("BEGIN IMMEDIATE");
        auto rows=db.query("SELECT id,dest,payload FROM net_sent ORDER BY id LIMIT 1");
        if(rows.empty()) { db.exec("COMMIT"); return; }
        const auto &row=rows[0];
        const auto &payload=bytes(row[2]);
        // AUTOINCREMENT is never reused, including after a successful dispatch.
        // A retry of this row gets the same filename and the same envelope.
        auto identity=db.query("SELECT number,id FROM net_nodes,net_channel WHERE address=?",{site.local});
        require(identity.size()==1,"missing local board number or League ID");
        auto filename=packet_name(integer(identity[0][0]),integer(row[0]),text(identity[0][1]));
        auto path=(std::filesystem::canonical(settings.outbound)/filename).string();
        const bool binkley=settings.mailer=="BINKLEY";
        if(settings.mailer!="NONE") {
            auto limit=ftn_path_limit(binkley);
            require(path.size()<=limit,"outbound attachment path exceeds "+std::to_string(limit)+" bytes for "+settings.mailer);
        }
        publish(path,payload);
        if(settings.mailer=="NONE") {
            std::cout<<text(row[1])<<" "<<path<<std::endl;
            require(std::cout.good(),"cannot write outbound packet route");
        } else {
            int rc=ftn_attach(site.local.c_str(),text(row[1]).c_str(),settings.netmail.c_str(),path.c_str(),binkley);
            require(rc==SQLITE_OK,std::string("queueing FTN attachment: ")+sqlite3_errstr(rc));
        }
        db.query("DELETE FROM net_sent WHERE id=?",{row[0]});
        db.exec("COMMIT");
    }
}
void initialize(Database &db,const std::string &local,const std::string &hub,const std::string &channel,const std::string &board)
{
    require(!reserved_local_database(sqlite3_db_filename(db.connection(),"main")),
            "default database is reserved for local play");
    require(address(local) && address(hub),"invalid FTN address");
    std::string league=channel;
    for(char &c:league) if(c>='a' && c<='z') c=char(c-'a'+'A');
    require((league.size()==2 || league.size()==3) && league.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")==league.npos,
            "League ID must be two or three ASCII letters or digits");
    int number=board_number(board);
    require((local==hub)==(number==0),"board 0 is the hub; member numbers are 1 through 1295");
    db.exec(schema);
    auto site=db.query("SELECT local,hub FROM net_site");
    if(!site.empty()) require(text(site[0][0])==local && text(site[0][1])==hub,"database already belongs to another league");
    else {
        require(!integer(db.scalar("SELECT count(*) FROM coaches_v1")),"use a fresh database for the network league");
        db.query("INSERT INTO net_site VALUES(?,?)",{local,hub});
        db.query("INSERT INTO net_channel VALUES(?)",{league});
        db.query("INSERT INTO net_nodes VALUES(0,?)",{hub});
        if(local!=hub) {
            db.query("INSERT INTO net_nodes VALUES(?,?)",{number,local});
            enqueue(db,{local,hub},hub,"enroll",std::string("{}"));
        }
    }
    require(db.scalar("SELECT id FROM net_channel")==Value(league),"database belongs to a different League ID");
    require(integer(db.scalar("SELECT count(*) FROM net_nodes WHERE address=? AND number=?",{local,number}))==1,
            "database belongs to a different board number");
    if(local==hub) {
        auto path=nodes_path(sqlite3_db_filename(db.connection(),"main"));
        if(!std::filesystem::exists(path)) {
            auto list=node_list(db);
            publish(path,Bytes(list.begin(),list.end()));
        }
        read_hub_nodes(db,{local,hub});
    } else write_member_nodes(db);
}
static void usage()
{
    std::cout<<"scrap-net --league NAME COMMAND [arguments]\n"
        "scrap-net COMMAND DATABASE [arguments]\n\n"
        "  run [INBOUND OUTBOUND NETMAIL|NONE]  Process inbound mail, due games and outbound mail\n"
        "  resync MEMBER-ADDRESS                Hub: queue that board's full archive on the next run\n"
        "  resubmit                             Member: re-enroll and resend local teams' last submissions\n"
        "  receive SENDER ATTACHMENT            Import one attachment into the selected league\n"
        "  init LOCAL HUB LEAGUE-ID BOARD-NUMBER  Set up a network league database\n\n"
        "scrap-net deliver SENDER ATTACHMENT    Import one attachment using its registered league\n"
        "scrap-net --help | -h                  Show this command list\n";
}
// Use the envelope to select a configured database, then run the normal
// receiver, which independently validates the league, destination and sender.
static std::string destination(Database &directory,const std::string &from,const char *file)
{
    auto json=unpack(read_file(file)).header;
    auto header=fields(directory,json,{"source","dest","league"});
    require(header[0]==Value(from),"sender mismatch");
    auto matches=directory.query("SELECT local_path(path) FROM routes JOIN leagues USING(path) WHERE local=?1"
        " AND (local=hub OR hub=?2) AND channel IS ?3",{header[1],from,header[2]});
    require(!matches.empty(),"no configured league matches the attachment");
    require(matches.size()==1,"ambiguous destination; select the league explicitly");
    return text(matches[0][0]);
}
static std::string configured_path(const char *name)
{
    sqlite3 *raw=nullptr;
    int rc=open_directory(&raw);
    Database directory(raw);
    require(rc==SQLITE_OK,sqlite3_errstr(rc));
    auto path=directory.query("SELECT local_path(path) FROM leagues WHERE name=?",{std::string(name)});
    require(path.size()==1,"unknown league");
    return text(path[0][0]);
}
int worker(int argc,char **argv)
{
    if(argc==2 && (std::string(argv[1])=="--help" || std::string(argv[1])=="-h")) { usage(); return 0; }
    std::vector<char*> arguments;
    std::string selected;
    if(argc>=3 && std::string(argv[1])=="--league") {
        selected=configured_path(argv[2]);
        if(argc<4) { usage(); return 2; }
        arguments={argv[0],argv[3],selected.data()};
        arguments.insert(arguments.end(),argv+4,argv+argc);
        argc=int(arguments.size()); argv=arguments.data();
    } else if(argc==4 && std::string(argv[1])=="deliver") {
        sqlite3 *raw=nullptr;
        int rc=open_directory(&raw);
        Database directory(raw);
        require(rc==SQLITE_OK,sqlite3_errstr(rc));
        selected=destination(directory,argv[2],argv[3]);
        static char receive_cmd[]="receive";
        arguments={argv[0],receive_cmd,selected.data(),argv[2],argv[3]};
        argc=int(arguments.size()); argv=arguments.data();
    }
    std::string cmd=argc>=2 ? argv[1] : "";
    if(!((argc==7 && cmd=="init") || (cmd=="run" && (argc==3 || argc==6)) || (cmd=="receive" && argc==5) ||
         (argc==4 && cmd=="resync") || (argc==3 && cmd=="resubmit"))) { usage(); return 2; }
    MailSettings settings;
    if(cmd=="run") {
        if(argc==6) {
            if(sqlite3_stricmp(argv[5],"NONE")==0) settings={argv[3],argv[4],"",true,"NONE"};
            else settings={argv[3],argv[4],argv[5],false,"FRONTDOOR"};
        } else {
            sqlite3 *raw=nullptr;
            int rc=open_directory(&raw);
            Database directory(raw);
            require(rc==SQLITE_OK,sqlite3_errstr(rc));
            settings=mail_settings(directory);
            require(!settings.inbound.empty(),"set FTN mail directories in scrap-sysop under [M]");
        }
    }
    if(cmd=="init")
        require(!reserved_local_database(argv[2]),"default database is reserved for local play");
    Database db(argv[2],cmd=="init");
    db.exec("BEGIN IMMEDIATE");
    if(cmd=="init") { initialize(db,argv[3],argv[4],argv[5],argv[6]); db.exec("COMMIT"); return 0; }
    auto config=db.query("SELECT local,hub FROM net_site");
    require(config.size()==1,"initialize the league database first");
    Site site{text(config[0][0]),text(config[0][1])};
    if(site.central()) read_hub_nodes(db,site);
    bool errors=false;
    std::vector<InboundMail> imported;
    if(cmd=="run") imported=import_mail(db,site,settings,errors);
    if(cmd=="resync") {
        require(site.central(),"resync runs at the league hub");
        db.query("UPDATE net_peer SET cursor=0,catalog=NULL WHERE address=?",{argv[3]});
        require(db.changes()!=0,"unknown member");
    } else if(cmd=="resubmit") {
        require(!site.central(),"resubmit runs on a member BBS");
        enqueue(db,site,site.hub,"enroll",std::string("{}"));
        for(const auto &r:db.query("SELECT team,rev,last_team,last_retired FROM net_login WHERE rev>0 AND last_names IS NOT NULL AND team NOT IN (SELECT team FROM removed_teams) AND EXISTS(SELECT 1 FROM team_claims WHERE account=team)"))
            enqueue(db,site,site.hub,"join",published(db,r[0],r[1],r[2],r[3],learned_for(db,r[0])));
    } else {
        if(cmd=="receive") receive(db,site,argv[3],unpack(read_file(argv[4])),std::time(nullptr));
        else if(site.central()) db.scalar("SELECT sl_tick(?)",{Integer(std::time(nullptr))});
        else club_jobs(db,site);
        if(site.central()) {
            playoffs(db,site);
            if(cmd=="run") distribute(db,site);
        }
    }
    db.exec("COMMIT");
    if(!site.central() || !imported.empty()) {
        db.exec("BEGIN IMMEDIATE");
        if(!site.central()) write_member_nodes(db);
        for(const auto &mail:imported) {
            try { retire_mail(mail); }
            catch(const std::exception &e) { std::cerr<<mail.input_path()<<": "<<e.what()<<"\n"; errors=true; }
        }
        db.exec("COMMIT");
    }
    if(cmd=="run") dispatch(db,site,settings);
    return errors ? 1 : 0;
}
}

int run_game_maintenance(const char *league)
{
    try {
        std::string path=league ? net::configured_path(league) : default_league_path();
        net::Database db(path.c_str(),league==nullptr);
        net::maintenance(db);
        return 0;
    } catch(const std::exception &error) {
        std::cerr<<"scrap-league: "<<error.what()<<"\n";
        return 1;
    }
}
