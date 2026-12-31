// Local console administration. The player door never dispatches sysop actions.
#include "net_worker.hpp"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <thread>
#include <cerrno>
#include <cstdio>
#include <system_error>
#include <ctime>
#include <filesystem>
#include <iostream>
#include <iterator>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <io.h>
#else
#include <unistd.h>
#endif
#include <OpenDoor.h>

namespace {
using namespace net;
struct EndInput {};

#ifdef _WIN32
// The menu uses ANSI colours and CP437 team names. Restore the calling
// console when the sysop leaves, including on EOF and exceptions.
struct ConsoleDisplay {
    HANDLE output=GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode=0;
    UINT codepage=0;
    ConsoleDisplay()
    {
        if(GetConsoleMode(output,&mode)) {
            codepage=GetConsoleOutputCP();
            SetConsoleMode(output,mode | ENABLE_PROCESSED_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
            SetConsoleOutputCP(437);
        }
    }
    ~ConsoleDisplay()
    {
        if(codepage) {
            SetConsoleOutputCP(codepage);
            SetConsoleMode(output,mode);
        }
    }
};
#endif

std::string prompt(const std::string &label)
{
    std::cout<<"\n\033[96m"<<label<<"\033[0m "<<std::flush;
    std::string s;
    if(!std::getline(std::cin,s)) throw EndInput{};
    if(!s.empty() && s.back()=='\r') s.pop_back();
    return s;
}
std::string safe(std::string s)
{
    for(char &c:s) if(static_cast<unsigned char>(c)<32 || c==127) c='?';
    return s;
}
void heading(const std::string &name)
{
    std::cout<<"\033[2J\033[H\033[1;37;44m  SCRAP LEAGUE  |  SYSOP CONSOLE  \033[0m\n\n"
             <<"\033[1;36m"<<safe(name)<<"\033[0m\n\n";
}
void item(const std::string &key,const std::string &label)
{
    std::cout<<"\033[36m[\033[1;33m"<<key<<"\033[0;36m]\033[0m "<<safe(label)<<"\n";
}
int pick(const Rows &rows,const std::string &label)
{
    if(rows.empty()) { std::cout<<"No "<<label<<" available.\n"; return -1; }
    constexpr size_t per_page=12;
    size_t first=0;
    for(;;) {
        heading("Select from "+label);
        size_t end=std::min(first+per_page,rows.size());
        for(size_t i=first;i<end;++i) item(std::to_string(i+1),text(rows[i][0]).substr(0,65));
        if(first) item("P","Previous page");
        if(end<rows.size()) item("N","Next page");
        auto key=prompt("Number (Enter to return)");
        if(key.empty()) return -1;
        if((key=="P" || key=="p") && first) first-=per_page;
        else if((key=="N" || key=="n") && end<rows.size()) first=end;
        else for(size_t i=first;i<end;++i) if(key==std::to_string(i+1)) return int(i);
    }
}

bool claim_new_file(const std::string &path)
{
    if(auto file=std::fopen(path.c_str(),"wbx")) {
        std::fclose(file);
        return true;
    }
    if(errno==EEXIST) return false;
    throw std::system_error(errno,std::generic_category(),"creating "+path);
}

// The directory transaction protects registered paths, even if a league is
// temporarily offline. Exclusive creation also protects unregistered files.
std::string create_league_file(Database &dir,const std::string &name)
{
    auto folder=std::filesystem::path(sqlite3_db_filename(dir.connection(),"main")).parent_path();
    std::string stem="league-";
    for(char c:name) {
        bool letter=(c>='A' && c<='Z') || (c>='a' && c<='z');
        stem+=letter || (c>='0' && c<='9') || c=='_' ? c : '-';
    }
    for(unsigned n=1;;++n) {
        auto suffix=n==1 ? std::string() : "-"+std::to_string(n);
        auto path=(folder/(stem+suffix+".db")).string();
        if(!dir.query("SELECT 1 FROM leagues WHERE path=stored_path(?) COLLATE NOCASE",{path}).empty()) continue;
        if(reserved_local_database(path) || std::filesystem::exists(nodes_path(path))) continue;
        if(claim_new_file(path)) return path;
    }
}

std::string outbound_label(const std::string &mailer)
{
    if(mailer=="FRONTDOOR") return "FrontDoor/Attach";
    if(mailer=="BINKLEY") return "Binkley";
    return "None";
}

// Use the standalone editor only for a local console. Piped input must
// never cause a prompt on the process's controlling terminal.
std::string edit_path(const std::string &label,const std::string &current,bool retry)
{
#ifdef _WIN32
    bool interactive=_isatty(_fileno(stdin)) && _isatty(_fileno(stdout));
#else
    bool interactive=isatty(STDIN_FILENO) && isatty(STDOUT_FILENO);
#endif
    std::unique_ptr<tODTerminal,decltype(&od_terminal_close)> terminal(
        interactive ? od_terminal_open() : nullptr,od_terminal_close);
    if(!terminal) {
        if(retry) std::cout<<"Choose an existing directory.\n";
        return prompt(label+" (Enter cancels)");
    }

    constexpr size_t width=76;
    std::unique_ptr<tODCanvas,decltype(&od_canvas_free)> canvas(od_canvas_create(width,6),od_canvas_free);
    require(bool(canvas),"cannot create path editor");
    auto put=[&](size_t x,int y,char32_t c,BYTE ink) {
        tODGlyph glyph={DWORD(c),1,ink,0,0};
        od_canvas_put(canvas.get(),WORD(x),WORD(y),&glyph);
    };
    auto caption=[&](int y,const std::string &s) {
        for(size_t i=0;i<s.size();++i) put(i,y,s[i],11);
    };
    caption(0,label);
    if(retry) caption(3,"Choose an existing directory.");
    caption(4,"Left/Right  Home/End  Backspace/Delete  Ctrl-U Clear");
    caption(5,"Enter Save   Esc Cancel");

    auto value=std::filesystem::path(current).u32string();
    size_t cursor=value.size(),first=0;
    for(;;) {
        if(cursor<first) first=cursor;
        if(cursor>=first+width) first=cursor-width+1;
        for(size_t i=0;i<width;++i) {
            size_t pos=first+i;
            put(i,2,pos<value.size() ? value[pos] : U' ',pos==cursor ? 0x70 : 0x1f);
        }
        require(od_canvas_present(canvas.get(),terminal.get(),OD_CANVAS_UTF8,0,0),"cannot display path editor");
        DWORD key;
        BOOL extended;
        int ready;
        while(!(ready=od_terminal_poll(terminal.get(),&key,&extended)))
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        if(ready<0) throw EndInput{};
        if(extended) {
            if(key==OD_KEY_LEFT && cursor) --cursor;
            if(key==OD_KEY_RIGHT && cursor<value.size()) ++cursor;
            if(key==OD_KEY_HOME) cursor=0;
            if(key==OD_KEY_END) cursor=value.size();
            if(key==OD_KEY_DELETE && cursor<value.size()) value.erase(cursor,1);
        } else if(key==27 || key==3) return {};
        else if(key=='\r' || key=='\n') return std::filesystem::path(value).string();
        else if(key=='\b' && cursor) value.erase(--cursor,1);
        else if(key==21) { value.clear(); cursor=0; }
        else if(key>=32 && (key<127 || key>=160)) value.insert(cursor++,1,char32_t(key));
    }
}

struct MailDirectory {
    const char *key;
    const char *label;
    std::string &path;
    const char *update;
};

// Keep the draft on a typo. Only a valid directory or explicit NONE
// changes the setting. An empty response leaves it alone.
bool read_directory(MailDirectory &field,bool setup)
{
    auto draft=field.path;
    bool retry=false;
    for(;;) {
        auto input=setup && !retry ? prompt(field.label) : edit_path(field.label,draft,retry);
        if(input.empty() || input==field.path) return false;
        if(field.key[0]=='N' && sqlite3_stricmp(input.c_str(),"NONE")==0) {
            field.path.clear();
            return true;
        }
        std::error_code error;
        if(safe(input)==input && std::filesystem::is_directory(input,error)) {
            field.path=std::filesystem::canonical(input).string();
            return true;
        }
        draft=safe(input);
        retry=true;
    }
}

void choose_direct(MailSettings &settings)
{
    auto direct=prompt(std::string("Also accept inbound packets without a .msg? Y/N [")+
                       (settings.direct ? "Y]" : "N]"));
    if(!direct.empty()) {
        require(direct.size()==1 && direct.find_first_of("YyNn")!=direct.npos,"choose Y or N");
        settings.direct=direct=="Y" || direct=="y";
    }
}

void choose_mailer(MailSettings &settings)
{
    std::cout<<"\nBoth .msg options request packet deletion after successful delivery.\n\n";
    item("B","Binkley            .msg with ^ before the path in the subject");
    item("F","FrontDoor/Attach   .msg with FLAGS KFS in the message body");
    item("N","None               Leave packets for your automation");
    auto choice=prompt("Outbound mailer ["+outbound_label(settings.mailer)+"]");
    if(!choice.empty()) {
        for(char &c:choice) c=char(std::toupper(static_cast<unsigned char>(c)));
        if(choice=="F" || choice=="FRONTDOOR" || choice=="ATTACH" || choice=="FRONTDOOR/ATTACH") settings.mailer="FRONTDOOR";
        else if(choice=="B" || choice=="BINKLEY") settings.mailer="BINKLEY";
        else if(choice=="N" || choice=="NONE") settings.mailer="NONE";
        else throw std::runtime_error("choose F, B or N");
    }
}

void configure_mail(Database &dir)
{
    auto settings=mail_settings(dir);
    MailDirectory fields[]={
        {"I","Inbound game packets",settings.inbound,"UPDATE ftn_settings SET inbound=stored_path(?)"},
        {"O","Outbound game packets",settings.outbound,"UPDATE ftn_settings SET outbound=stored_path(?)"},
        {"N","FTN netmail directory or NONE",settings.netmail,"UPDATE ftn_settings SET netmail=stored_path(?)"}
    };
    if(settings.inbound.empty()) {
        heading("FTN mail for this BBS");
        std::cout<<"Enter NONE for netmail to exchange packets without any .msg files.\n";
        for(auto &field:fields) if(!read_directory(field,true)) return;
        if(!settings.netmail.empty()) {
            choose_direct(settings);
            choose_mailer(settings);
        } else {
            settings.direct=true;
            settings.mailer="NONE";
        }
        dir.query("INSERT INTO ftn_settings VALUES(1,stored_path(?),stored_path(?),"
                  "CASE WHEN ?3<>'' THEN stored_path(?3) END,?4,?5)",
                  {settings.inbound,settings.outbound,settings.netmail,int(settings.direct),settings.mailer});
        return;
    }

    for(;;) {
        heading("FTN mail for this BBS");
        for(const auto &field:fields) {
            item(field.key,field.label);
            std::cout<<"    "<<(field.path.empty() ? "NONE" : safe(field.path))<<"\n";
        }
        if(!settings.netmail.empty()) {
            item("D",settings.direct ? "Direct pickup allowed" : "Require inbound .msg");
            item("M","Outbound mailer ["+outbound_label(settings.mailer)+"]");
        } else std::cout<<"Direct pickup only. Set a netmail directory to enable .msg delivery.\n";
        item("Q","Back");
        auto choice=prompt("Edit one setting (changes save immediately)");
        if(choice.empty() || choice=="q" || choice=="Q") return;
        if(choice.size()!=1) continue;
        char key=char(std::toupper(static_cast<unsigned char>(choice[0])));
        auto field=std::find_if(std::begin(fields),std::end(fields),
                                [key](const auto &f){ return *f.key==key; });
        if(field!=std::end(fields)) {
            if(!read_directory(*field,false)) continue;
            if(field->path.empty()) dir.exec("UPDATE ftn_settings SET netmail=NULL,direct=1,mailer='NONE'");
            else dir.query(field->update,{field->path});
        } else if(!settings.netmail.empty() && key=='D') {
            choose_direct(settings);
            dir.query("UPDATE ftn_settings SET direct=?",{int(settings.direct)});
        } else if(!settings.netmail.empty() && key=='M') {
            choose_mailer(settings);
            dir.query("UPDATE ftn_settings SET mailer=?",{settings.mailer});
        }
        settings=mail_settings(dir);
    }
}
void add_league(Database &dir,std::string &selected,char mode)
{
    auto name=prompt("League name for the launcher");
    if(name.empty()) return;
    require(name.size()<=48 && safe(name)==name,"invalid league name");
    std::string path;
    bool local_only=mode=='D';
    if(mode=='D') path=std::filesystem::weakly_canonical(std::filesystem::absolute(default_league_path())).string();
    if(mode=='E') {
        auto filename=prompt("Existing database path");
        if(filename.empty()) return;
        local_only=reserved_local_database(filename);
        path=std::filesystem::canonical(filename).string();
    }
    std::string local,hub,code,board="0";
    if(mode=='J' || mode=='H') {
        local=prompt("This board's FTN address");
        hub=mode=='H' ? local : prompt("Hub FTN address");
        require(mode=='H' || local!=hub,"use Host to configure the hub itself");
        if(mode=='H')
            std::cout<<"\nUse two or three letters (A-Z) or digits (0-9), for example WIN.\n"
                     <<"The ID appears in packet filenames. Choose a distinct ID for each league.\n";
        code=prompt(mode=='H' ? "Choose a League ID" : "League ID (from coordinator)");
        require(!code.empty(),"League ID required");
        if(mode=='J') board=prompt("Board number from coordinator (1-1295)");
    }
    dir.exec("BEGIN IMMEDIATE");
    require(dir.query("SELECT 1 FROM leagues WHERE name=? AND path<>stored_path(?)",{name,path}).empty(),
            "league name already registered");
    if(mode=='H' || mode=='J')
        require(dir.query("SELECT 1 FROM routes WHERE local=? AND hub=? AND channel=? COLLATE NOCASE",{local,hub,code}).empty(),
                "this board already has a database for that league");
    bool created=false;
    if(path.empty()) {
        path=create_league_file(dir,name);
        created=true;
    } else if(mode=='D' && !std::filesystem::exists(path)) {
        require(dir.query("SELECT 1 FROM leagues WHERE path=stored_path(?)",{path}).empty(),
                "registered default database is missing; restore it before continuing");
        created=claim_new_file(path);
    }
    if(!created) {
        require(path!=sqlite3_db_filename(dir.connection(),"main"),"choose a league database");
        sqlite3 *raw=nullptr;
        int rc=sqlite3_open_v2(path.c_str(),&raw,SQLITE_OPEN_READONLY,nullptr);
        Database existing(raw);
        require(rc==SQLITE_OK,"cannot open existing league");
        require(integer(existing.scalar("SELECT count(*) FROM sqlite_master WHERE type='table' AND name='coaches_v1'")),
                "file is not a Scrap League database");
        if(local_only)
            require(network_mode(raw)==STANDALONE,"default database is reserved for local play");
    }
    try {
        Database db(path.c_str(),false);
        if(mode=='J' || mode=='H') {
            db.exec("BEGIN IMMEDIATE");
            initialize(db,local,hub,code,board);
            db.exec("COMMIT");
        }
        dir.query("INSERT INTO leagues VALUES(?,stored_path(?)) ON CONFLICT(path) DO UPDATE SET name=excluded.name",{name,path});
        require(remember_route(dir.connection(),db.connection())==SQLITE_OK,"cannot register league mail route");
        dir.query("INSERT OR IGNORE INTO removals SELECT login,stored_path(?) FROM bans",{path});
        dir.exec("COMMIT");
    } catch(...) {
        if(created) {
            if(mode=='H' || mode=='J') std::filesystem::remove(nodes_path(path));
            std::filesystem::remove(path);
        }
        throw;
    }
    selected=name;
}

std::string path_for(Database &dir,const std::string &name)
{
    auto r=dir.query("SELECT local_path(path) FROM leagues WHERE name=?",{name});
    require(r.size()==1,"unknown league: "+safe(name));
    return text(r[0][0]);
}

void drain_removals(Database &dir)
{
    // A missing/offline league must not prevent the other withdrawals.
    std::string failures;
    for(auto &r:dir.query("SELECT login,local_path(path) FROM removals ORDER BY path,login")) {
        try {
            auto login=text(r[0]);
            Database db(text(r[1]).c_str(),false);
            db.exec("BEGIN IMMEDIATE");
            auto teams=db.query("SELECT team FROM net_login WHERE login=?",{login});
            for(auto &team:teams) remove_team(db,text(team[0]),true);
            db.exec("COMMIT");
            dir.query("DELETE FROM removals WHERE login=? AND path=stored_path(?)",r);
        } catch(const std::exception &e) { failures+=safe(text(r[1]))+": "+e.what()+"\n"; }
    }
    require(failures.empty(),"Withdrawals queued for retry:\n"+failures);
}

void remove_menu(Database &dir,Database &db,int mode)
{
    auto rows=db.query(R"SQL(SELECT cast(coalesce(n.label,p.name) AS TEXT),p.name,
        coalesce(l.login,'')
        FROM coaches_v1 p LEFT JOIN net_login l ON l.team=p.name
        LEFT JOIN names n ON n.board='' AND n.account=p.name AND n.kind=0
        WHERE p.name NOT IN (SELECT team FROM removed_teams) AND (?1<>2 OR l.login IS NOT NULL)
        ORDER BY 1,2)SQL",{mode});
    int i=pick(rows,"teams");
    if(i<0) return;
    auto team=text(rows[i][1]),login=text(rows[i][2]);
    std::cout<<"\nRemove "<<safe(text(rows[i][0]))<<" and cancel its unplayed games.\n";
    item("N","Remove team only. Coach may register again");
    item("L","Also ban the coach from this league");
    if(!login.empty()) item("B","Also ban this local login from every league on this BBS");
    auto ban=prompt("Ban scope (Enter to cancel)");
    if(ban.empty()) return;
    int scope=std::toupper(static_cast<unsigned char>(ban[0]));
    require(ban.size()==1 && (scope=='N' || scope=='L' || (scope=='B' && !login.empty())),"invalid scope");
    if(prompt("Type REMOVE to confirm")!="REMOVE") return;
    if(scope=='B') {
        dir.exec("BEGIN IMMEDIATE");
        dir.query("INSERT OR IGNORE INTO bans VALUES(?)",{login});
        dir.query("INSERT OR IGNORE INTO removals SELECT ?,path FROM leagues",{login});
        dir.exec("COMMIT");
        drain_removals(dir);
    } else {
        db.exec("BEGIN IMMEDIATE");
        remove_team(db,team,scope=='L');
        db.exec("COMMIT");
    }
    std::cout<<"Team removed.\n";
}
void league_menu(Database &dir,const std::string &selected)
{
    auto path=path_for(dir,selected);
    for(;;) {
        sqlite3 *raw=nullptr;
        int opened=sqlite3_open_v2(path.c_str(),&raw,SQLITE_OPEN_READONLY,nullptr);
        Database view(raw);
        require(opened==SQLITE_OK,sqlite3_errstr(opened));
        int mode=network_mode(view.connection());
        require(mode>=0,"cannot read league configuration");
        auto current=integer(view.scalar("SELECT coalesce(max(id),0) FROM seasons WHERE id=(SELECT max(id) FROM seasons) AND id NOT IN (SELECT season FROM early_close)"));
        heading(selected);
        std::cout<<(mode==MEMBER ? "Member BBS" : mode==HUB ? "League hub" : "Local league")
                 <<"   |   "<<(current ? "Season "+std::to_string(current) : "Preseason")<<"\n"<<safe(path)<<"\n\n";
        if(mode==HUB) std::cout<<"Board directory: "<<safe(nodes_path(path))<<"\n\n";
        if(mode!=STANDALONE && dir.query("SELECT 1 FROM ftn_settings").empty())
            std::cout<<"Set FTN mail directories with [M] in the league directory.\n\n";
        item("R","Remove a team");
        if(mode!=MEMBER && current) item("F","Force a new season");
        item("Q","League directory");
        auto choice=prompt("Choice");
        if(choice=="q" || choice=="Q" || choice.empty()) return;
        if(choice=="r" || choice=="R") {
            Database db(path.c_str(),false);
            remove_menu(dir,db,mode);
        } else if((choice=="f" || choice=="F") && mode!=MEMBER && current) {
            std::cout<<"Due games count. Later games are cancelled.\n";
            bool cancel_cups=false;
            if(mode==HUB) {
                std::cout<<"Season "<<current<<" gets no playoffs.\n";
                auto cancel=prompt("Also cancel pending playoffs from earlier seasons? [Y/N]");
                if(cancel!="Y" && cancel!="y" && cancel!="n" && cancel!="N") continue;
                cancel_cups=cancel=="Y" || cancel=="y";
            }
            if(prompt("Type START to confirm")!="START") continue;
            std::unique_ptr<Database> control;
            if(cancel_cups) {
                control=cup_control(path);
                control->exec("BEGIN EXCLUSIVE");
            }
            Database db(path.c_str(),false);
            db.exec("BEGIN IMMEDIATE");
            int rc=force_season_locked(db.connection(),std::time(nullptr),int(current),cancel_cups);
            require(rc==SQLITE_OK,rc==SQLITE_NOTFOUND ? "season changed; reopen the menu" : sqlite3_errstr(rc));
            db.exec("COMMIT");
            std::cout<<"Season closed.\n";
        } else continue;
        prompt("Enter to continue");
    }
}
int console(int argc,char **argv)
{
    std::string selected;
    bool maintain=false;
    for(int i=1;i<argc;++i) {
        std::string arg=argv[i];
        if(arg=="--league" && ++i<argc && selected.empty()) selected=argv[i];
        else if(arg=="--maint" && !maintain) maintain=true;
        else {
            std::cout<<"scrap-sysop [--league NAME] [--maint]\n";
            return arg=="--help" ? 0 : 2;
        }
    }
    require(!maintain || !selected.empty(),"--maint requires --league NAME");
    sqlite3 *raw=nullptr;
    int rc=open_directory(&raw);
    Database dir(raw);
    require(rc==SQLITE_OK,sqlite3_errstr(rc));
    if(maintain) {
        Database db(path_for(dir,selected).c_str(),false);
        maintenance(db);
        drain_removals(dir);
        return 0;
    }
#ifdef _WIN32
    ConsoleDisplay display;
#endif
    for(;;) {
        try {
            if(!selected.empty()) { league_menu(dir,selected); selected.clear(); }
            heading("League directory");
            item("S","Select league");
            item("D","Create or name the default local league (used without --league)");
            item("L","Create local league");
            item("J","Join an InterBBS league"); item("H","Host an InterBBS league");
            auto mail=mail_settings(dir);
            std::string delivery="FTN mail directories and delivery";
            if(!mail.inbound.empty()) {
                delivery=mail.direct ? "FTN mail (direct pickup" : "FTN mail (.msg required";
                delivery+=", outbound "+outbound_label(mail.mailer)+")";
            }
            item("M",delivery);
            item("E","Register an existing database");
            if(integer(dir.scalar("SELECT count(*) FROM removals"))) item("T","Retry pending board-wide removals");
            item("Q","Exit");
            auto input=prompt("Choice");
            if(input.size()!=1) continue;
            char key=char(std::toupper(static_cast<unsigned char>(input[0])));
            if(key=='Q') return 0;
            if(key=='T') drain_removals(dir);
            if(key=='M') configure_mail(dir);
            if(key=='S') {
                auto rows=dir.query("SELECT name FROM leagues ORDER BY name");
                int i=pick(rows,"leagues");
                if(i>=0) selected=text(rows[i][0]);
            }
            if(key=='D' || key=='L' || key=='J' || key=='H' || key=='E') {
                add_league(dir,selected,key);
                if(!selected.empty()) drain_removals(dir);
            }
        } catch(const std::exception &e) {
            sqlite3_exec(dir.connection(),"ROLLBACK",nullptr,nullptr,nullptr);
            selected.clear(); std::cerr<<"\n"<<e.what()<<"\n"; prompt("Enter to continue");
        }
    }
}
}
int main(int argc,char **argv)
{
    try { return console(argc,argv); }
    catch(const EndInput &) { return 0; }
    catch(const std::exception &e) { std::cerr<<"scrap-sysop: "<<e.what()<<"\n"; return 1; }
}
