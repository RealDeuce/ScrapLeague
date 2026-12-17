extern "C" {
#include "calendar.h"
#include "computer.h"
}
#include <algorithm>
#include <array>
#include <bitset>
#include <set>
#include <initializer_list>
#include <iterator>
#include <map>
#include <memory>
#include <new>
#include <tuple>
#include <utility>
#include <vector>

namespace {
using Number=sqlite3_int64;
using Row=std::vector<Number>;
using Rows=std::vector<Row>;
Rows sql(sqlite3 *db,const char *query,std::initializer_list<Number> args={})
{
    sqlite3_stmt *raw=nullptr;
    int rc=sqlite3_prepare_v2(db,query,-1,&raw,nullptr);
    std::unique_ptr<sqlite3_stmt,decltype(&sqlite3_finalize)> stmt(raw,sqlite3_finalize);
    if(rc!=SQLITE_OK) throw rc;
    int k=0;
    for(auto value:args) {
        rc=sqlite3_bind_int64(raw,++k,value);
        if(rc!=SQLITE_OK) throw rc;
    }
    Rows result;
    while((rc=sqlite3_step(raw))==SQLITE_ROW) {
        Row row;
        for(int i=0;i<sqlite3_column_count(raw);++i) row.push_back(sqlite3_column_int64(raw,i));
        result.emplace_back(std::move(row));
    }
    if(rc!=SQLITE_DONE) throw rc;
    return result;
}
using Pair=std::pair<int,int>;
using Cycle=std::vector<Pair>;
using Week=std::array<std::vector<Pair>,7>;

// Walecki's construction partitions the complete odd-sized field into
// Hamilton cycles. Reversing every cycle gives every pair its return match.
std::vector<Cycle> home_and_away(const std::vector<int> &clubs)
{
    int ring=int(clubs.size())-1;
    std::vector<Cycle> cycles;
    for(int leg=0;leg<2;++leg) for(int r=0;r<ring/2;++r) {
        std::vector<int> order{clubs.back()};
        for(int i=0;i<ring;++i) {
            int offset=i%2 ? -(i+1)/2 : i/2;
            order.push_back(clubs[(ring+r+offset)%ring]);
        }
        Cycle cycle;
        for(size_t i=0;i<order.size();++i) {
            Pair match{order[i],order[(i+1)%order.size()]};
            if(leg) std::swap(match.first,match.second);
            cycle.push_back(match);
        }
        cycles.push_back(std::move(cycle));
    }
    return cycles;
}
void put_cycle(Week &week,int day,const Cycle &cycle)
{
    for(size_t i=0;i<cycle.size();++i)
        week[day+(i+1==cycle.size() ? 2 : i%2)].push_back(cycle[i]);
}

void odd_draw(sqlite3 *db, Season &season)
{
    std::vector<int> field;
    for(const auto &row:sql(db,"SELECT club FROM entries WHERE season=? ORDER BY random()",{season.id}))
        field.push_back(int(row[0]));
    auto cycles=home_and_away(field);
    int n=int(field.size());
    int weeks=int(Number(n)*(n-1)/((5LL*n-1)/2));
    std::vector<Week> draw(weeks+1);
    std::set<int> rested;
    auto available_edge=[&](Cycle &cycle) {
        // Fewer than half the field have rested, so some adjacent pair in
        // this cycle must still be available.
        auto edge=std::find_if(cycle.begin(),cycle.end(),[&](const Pair &g) {
            return !rested.count(g.first) && !rested.count(g.second);
        });
        if(edge==cycle.end()) throw int(SQLITE_CONSTRAINT);
        return edge;
    };
    // Two cycles give everyone four games. Split another cycle around a
    // single edge to supply a fifth game to all but one club in each of
    // two weeks. Its endpoints take the extra byes and meet at season end.
    size_t spare=2*weeks;
    Cycle deferred,unused_matching;
    for(int w=0;w<weeks;w+=2) {
        Cycle cycle=cycles.at(spare++);
        std::rotate(cycle.begin(),available_edge(cycle),cycle.end());
        deferred.push_back(cycle.front());
        rested.insert(cycle.front().first);
        rested.insert(cycle.front().second);
        for(size_t i=1;i<cycle.size();++i) {
            if(i%2) draw[w][6].push_back(cycle[i]);
            else if(w+1<weeks) draw[w+1][6].push_back(cycle[i]);
            else unused_matching.push_back(cycle[i]);
        }
    }
    for(int w=0;w<weeks;++w) {
        put_cycle(draw[w],0,cycles[2*w]);
        put_cycle(draw[w],3,cycles[2*w+1]);
    }
    int day=0;
    for(;spare<cycles.size();++spare,day+=3) {
        auto &cycle=cycles[spare];
        if(day==0) {
            // Shorten the closing week. The first cycle's lone
            // third-day edge can share its date with the deferred matching.
            std::rotate(cycle.begin(),std::next(available_edge(cycle)),cycle.end());
            draw.back()[2].swap(deferred);
        }
        put_cycle(draw.back(),day,cycle);
    }
    if(!deferred.empty()) draw.back().at(day++)=std::move(deferred);
    if(!unused_matching.empty()) draw.back().at(day)=std::move(unused_matching);

    season.days=SEASON_DAYS;
    for(int w=0;w<=weeks;++w) {
        std::map<int,int> played;
        for(int d=0;d<7;++d) for(auto g:draw[w][d]) {
            uint32_t seed;
            sqlite3_randomness(sizeof seed,&seed);
            Number due=season.start+Number(w*7+d)*DAY_SECONDS+DAY_SECONDS/2;
            sql(db,"INSERT INTO season_games(season,kickoff,home,away,seed) VALUES(?,?,?,?,?)",
                {season.id,due,g.first,g.second,seed});
            played[g.first]|=1<<d;
            played[g.second]|=1<<d;
            season.days=std::max(season.days,w*7+d+1);
        }
        for(int club:field) {
            int mask=127^played[club];
            sql(db,"INSERT INTO club_byes VALUES(?,?,?,?)",{season.id,club,w,mask});
            // An extension beyond the published weeks uses the club's most
            // recent two-bye pattern, including for a club idle at the finish.
            if(w<weeks && std::bitset<7>(mask).count()==2)
                sql(db,"INSERT OR REPLACE INTO club_byes VALUES(?,?,-1,?)",{season.id,club,mask});
        }
    }
    sql(db,"UPDATE seasons SET days=? WHERE id=?",{season.days,season.id});
}
enum Kind { Original,Supplement,Makeup };
struct Game {Number id; int home,away,kind;bool locked;};
struct Club {int first=-1,points=0,difference=0,goals=0,extras=0; bool active=false;};
struct Draw {
    sqlite3 *db;
    Season season;
    std::map<int,Club> clubs;
    std::map<int,std::vector<Game>> rounds;
    Number kickoff(int day) const { return season.start+Number(day)*DAY_SECONDS+DAY_SECONDS/2; }
    std::map<int,std::map<int,int>> byes;
    bool resting(int club,int day) const {
        auto found=byes.find(club);
        if(found==byes.end()) return bye_on(ORIGINAL_BYES,day);
        const auto &weeks=found->second;
        auto week=weeks.find(day/7);
        if(week==weeks.end()) week=weeks.find(-1);
        int mask=week==weeks.end() ? ORIGINAL_BYES : week->second;
        return bye_on(mask,day);
    }
    int next_day(int day,int club) const {
        do { ++day; } while(resting(club,day));
        return day;
    }
    const Game *booked(int day,int club) const {
        auto round=rounds.find(day);
        if(round!=rounds.end()) for(auto &g:round->second)
            if(g.home==club || g.away==club) return &g;
        return nullptr;
    }
    void postpone(int day,Game game) {
        // Move the original home/away pair together. Leave a CPU
        // available on the destination date for any mandatory late-entry game.
        int dest=day;
        for(;;) {
            dest=next_day(dest,game.home);
            if(resting(game.away,dest)) continue;
            if(booked(dest,game.home) || booked(dest,game.away)) continue;
            int free=0;
            for(int cpu=0;cpu>-COMPUTER_TEAMS;--cpu)
                if(cpu!=game.home && cpu!=game.away && !resting(cpu,dest) && !booked(dest,cpu)) ++free;
            if(free) break;
        }
        season.days=std::max(season.days,dest+1);
        sql(db,"UPDATE season_games SET kickoff=?,kind=? WHERE id=?",{kickoff(dest),Makeup,game.id});
        auto &games=rounds[day];
        games.erase(std::find_if(games.begin(),games.end(),[&](const Game &g){return g.id==game.id;}));
        game.kind=Makeup;
        rounds[dest].push_back(game);
    }
    void match(int day,int newcomer) {
        // Lower classes avoid adding work to an established coach. Prefer
        // recent explicit orders, then spread extras and break ties by rank.
        using Rank=std::tuple<int,int,int,int,int,int,int>;
        Rank best;
        int rival=0,policy=-1;
        std::map<int,int> meetings;
        bool has_human=false;
        for(const auto &round:rounds) for(const auto &g:round.second) {
            int other;
            if(g.home==newcomer) other=g.away;
            else if(g.away==newcomer) other=g.home;
            else continue;
            ++meetings[other];
            if(other>0 && clubs.count(other) && clubs.at(other).active) has_human=true;
        }
        for(auto &item:clubs) {
            int id=item.first;
            auto &c=item.second;
            if(id==newcomer || resting(id,day) || (c.first>=day && id>0)) continue;
            const Game *g=booked(day,id);
            if(g && g->locked) continue;
            int type=-1;
            if(id>0) {
                if(!g && c.first>=0) type=0; // both owe a game
                else if(g && g->kind==Supplement && (g->home<=0 || g->away<=0))
                    type=c.active ? 1 : 2; // replace a filler, keep the human's date
                else if(c.active && !has_human && !g) type=3;
                else if(c.active && g && g->kind==Original && !has_human) type=4;
            } else if(!g) type=5;
            else if(g->kind==Original) type=6;
            else if(g->kind==Makeup) type=7;
            if(type<0) continue;
            Rank rank{type,c.extras,c.points,c.difference,c.goals,meetings[id],id};
            if(policy<0 || rank<best) {policy=type;best=rank;rival=id;}
        }
        if(policy<0) throw int(SQLITE_CONSTRAINT);
        const Game *previous=booked(day,rival);
        if(previous && previous->kind==Supplement) {
            for(auto &g:rounds[day]) if(g.id==previous->id) {
                if(g.home<=0) g.home=newcomer; else g.away=newcomer;
                sql(db,"UPDATE season_games SET home=?,away=? WHERE id=?",{g.home,g.away,g.id});
                return;
            }
        }
        if(previous) postpone(day,*previous);
        int home=newcomer,away=rival;
        if((day+newcomer)%2) std::swap(home,away);
        uint32_t seed;
        sqlite3_randomness(sizeof seed,&seed);
        sql(db,"INSERT OR IGNORE INTO entries VALUES(?,?)",{season.id,rival});
        sql(db,"INSERT INTO season_games(season,kickoff,home,away,seed,kind) VALUES(?,?,?,?,?,?)",
            {season.id,kickoff(day),home,away,seed,Supplement});
        rounds[day].push_back({sqlite3_last_insert_rowid(db),home,away,Supplement,false});
        if(rival>0 && clubs[rival].first<0) ++clubs[rival].extras;
    }
    void admit(int newcomer,Number now) {
        for(const auto &r:sql(db,"SELECT club,week,mask FROM club_byes WHERE season=?",{season.id}))
            byes[int(r[0])][int(r[1])]=int(r[2]);
        int opening=0;
        while(kickoff(opening)<=now || resting(newcomer,opening)) ++opening;
        sql(db,"INSERT INTO late_entries(season,club,opening) VALUES(?,?,?)",{season.id,newcomer,opening});
        // Joining after the last league window still permits an exhibition.
        if(next_day(opening,newcomer)>=season.days) return;
        sql(db,R"SQL(INSERT INTO training_floor
            SELECT season,id,(played*3>=games)+(played*3>=games*2) FROM (
              SELECT t.season,t.id,t.w+t.d+t.l played,count(*) games FROM league_table t
              JOIN live_games g ON g.season=t.season AND t.id IN (g.home,g.away)
              WHERE t.season=? AND t.id>0 GROUP BY t.season,t.id) WHERE played>0
            ON CONFLICT(season,club) DO UPDATE SET earned=max(earned,excluded.earned))SQL",{season.id});
        sql(db,"INSERT INTO entries VALUES(?,?)",{season.id,newcomer});
        auto entrants=sql(db,R"SQL(SELECT c.id,coalesce(l.opening,-1),coalesce(w*3+d,0),coalesce(gf-ga,0),coalesce(gf,0),
            EXISTS(SELECT 1 FROM game_orders o JOIN live_games g ON g.id=o.game
              WHERE o.club=c.id AND g.kickoff>=?2 AND g.kickoff<=?3)
            FROM active_clubs c LEFT JOIN league_table t ON t.id=c.id AND t.season=?1
            LEFT JOIN late_entries l ON l.season=?1 AND l.club=c.id WHERE c.id<=0 OR t.id IS NOT NULL)SQL",
            {season.id,now-7*DAY_SECONDS,now+DAY_SECONDS});
        for(auto &r:entrants)
            clubs[int(r[0])]={int(r[1]),int(r[2]),int(r[3]),int(r[4]),0,r[5]!=0};
        for(auto &r:sql(db,"SELECT id,kickoff,home,away,kind,film IS NOT NULL OR kickoff<=?2 OR EXISTS(SELECT 1 FROM game_orders WHERE game=live_games.id) FROM live_games WHERE season=?1 ORDER BY id",{season.id,now+DAY_SECONDS})) {
            int day=int((r[1]-season.start)/DAY_SECONDS);
            Game g{r[0],int(r[2]),int(r[3]),int(r[4]),r[5]!=0};
            rounds[day].push_back(g);
            if(g.kind==Supplement) for(int id:{g.home,g.away})
                if(id>0 && clubs.count(id) && clubs[id].first<0) ++clubs[id].extras;
        }
        const int initial_days=season.days;
        for(int day=opening+1;day<season.days;++day) {
            // A previously published local or remote window is immutable even
            // when neither coach has actually sent orders.
            if(kickoff(day)-DAY_SECONDS<=now) continue;
            for(auto &entry:clubs) {
                int id=entry.first;
                if(id>0 && entry.second.first>=0 && day>entry.second.first && !resting(id,day) && !booked(day,id))
                    match(day,id);
            }
        }
        if(season.days!=initial_days)
            sql(db,"UPDATE seasons SET days=? WHERE id=?",{season.days,season.id});
    }
};
}
extern "C" int expand_draw(sqlite3 *db,Season season,int club,sqlite3_int64 now)
{
    try { Draw draw{db,season,{},{},{}}; draw.admit(club,now); return SQLITE_OK; }
    catch(int rc) { return rc; }
    catch(const std::bad_alloc &) {return SQLITE_NOMEM;}
}

extern "C" int start_odd_draw(sqlite3 *db,Season *season)
{
    try { odd_draw(db,*season); return SQLITE_OK; }
    catch(int rc) { return rc; }
    catch(const std::bad_alloc &) { return SQLITE_NOMEM; }
}
