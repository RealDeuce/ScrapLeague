#include "stats.h"
#include "computer.h"
#include "calendar.h"
#include "names.h"
#include "network.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define CHECK(x)                                                                                        \
    do {                                                                                                \
        if (!(x)) {                                                                                     \
            fprintf(stderr, "line %d: %s\n", __LINE__, #x);                                             \
            exit(1);                                                                                    \
        }                                                                                               \
    } while (0)

static sqlite3_int64 number(sqlite3 *db, const char *sql)
{
    sqlite3_stmt *q;
    CHECK(sqlite3_prepare_v2(db, sql, -1, &q, NULL) == SQLITE_OK);
    CHECK(sqlite3_step(q) == SQLITE_ROW);
    sqlite3_int64 n = sqlite3_column_int64(q, 0);
    CHECK(sqlite3_finalize(q) == SQLITE_OK);
    return n;
}
static void sql(sqlite3 *db, const char *sql)
{
    CHECK(sqlite3_exec(db, sql, NULL, NULL, NULL) == SQLITE_OK);
}
static void unique_team_names(void)
{
    sqlite3 *db;
    CHECK(open_league(":memory:",&db)==SQLITE_OK);
    const char first[NAME_SIZE]="Forge";
    CHECK(set_name_once(db,"","first",TEAM_NAME,first)==SQLITE_OK);
    const char clash[NAME_SIZE]="forge", fresh[NAME_SIZE]="Copper";
    CHECK(set_name_once(db,"","second",TEAM_NAME,clash)==SQLITE_CONSTRAINT);
    CHECK(set_name_once(db,"","second",TEAM_NAME,fresh)==SQLITE_OK);
    CHECK(set_name_once(db,"","second",COACH_NAME,clash)==SQLITE_OK);
    CHECK(set_name_once(db,"","first",COACH_NAME,clash)==SQLITE_OK);
    CHECK(team_name_schema(db)==SQLITE_OK);
    CHECK(number(db,"SELECT count(*) FROM team_claims WHERE account IS NOT NULL")==2);
    const char fifth[NAME_SIZE]="barbarian f.c.";
    CHECK(set_name_once(db,"","former",TEAM_NAME,fifth)==SQLITE_CONSTRAINT);
    CHECK(sqlite3_close(db)==SQLITE_OK);
}

static void training_season(void)
{
    sqlite3 *db;
    CHECK(open_league(":memory:", &db) == SQLITE_OK);
    Team initial, draft, published;
    CHECK(load_coach(db, "Coach", &initial) == SQLITE_OK);
    CHECK(save_coach(db, "Coach", &initial, &initial, true) == SQLITE_OK);
    draft = initial;
    draft.bot[0].rule[0].action = DROP;
    CHECK(save_coach(db, "Coach", &initial, &draft, false) == SQLITE_OK);
    Training p;
    Season s;
    sqlite3_int64 fourth = number(db, "SELECT kickoff FROM season_games WHERE home=1 OR away=1 ORDER BY kickoff LIMIT 1 OFFSET 3");
    sqlite3_int64 seventh = number(db, "SELECT kickoff FROM season_games WHERE home=1 OR away=1 ORDER BY kickoff LIMIT 1 OFFSET 6");
    CHECK(season_tick(db, fourth-1, &s) == SQLITE_OK);
    CHECK(training_progress(db, "Coach", &p) == SQLITE_OK && p.available == 0 && p.played == 3);
    CHECK(p.first == 4 && p.second == 7 && p.scheduled == 10);
    CHECK(train_player(db,"Coach",1,LONG_PASS,fourth-1,&draft) == SQLITE_CONSTRAINT);
    CHECK(season_tick(db,fourth,&s) == SQLITE_OK);
    CHECK(train_player(db,"Coach",1,SIXTH_SLOT,fourth,&draft) == SQLITE_CONSTRAINT);
    CHECK(training_progress(db,"Coach",&p) == SQLITE_OK && p.available == 1);
    CHECK(train_player(db,"Coach",1,LONG_PASS,fourth,&draft) == SQLITE_OK);
    CHECK(skills(&draft.bot[0]) == LONG_PASS && draft.bot[0].rule[0].action == DROP);
    sqlite3_stmt *lineup;
    CHECK(sqlite3_prepare_v2(db,"SELECT published FROM coaches_v1 WHERE name='Coach'",-1,&lineup,NULL)==SQLITE_OK);
    CHECK(sqlite3_step(lineup)==SQLITE_ROW && read_team(lineup,0,&published,RULESET)==SQLITE_OK);
    CHECK(sqlite3_finalize(lineup)==SQLITE_OK);
    CHECK(skills(&published.bot[0]) == 0 && published.bot[0].rule[0].action == PASS);
    CHECK(train_player(db,"Coach",2,SCRAP_TRACTION,fourth,&draft) == SQLITE_CONSTRAINT);
    CHECK(season_tick(db, seventh-1, &s) == SQLITE_OK);
    CHECK(training_progress(db,"Coach",&p) == SQLITE_OK && p.played == 6 && p.available == 0);
    CHECK(season_tick(db, seventh, &s) == SQLITE_OK);
    CHECK(training_progress(db,"Coach",&p) == SQLITE_OK && p.available == 1);
    CHECK(train_player(db,"Coach",1,LONG_PASS,seventh,&draft) == SQLITE_CONSTRAINT);
    CHECK(train_player(db,"Coach",2,SCRAP_TRACTION,seventh,&draft) == SQLITE_OK);
    CHECK(training_progress(db,"Coach",&p) == SQLITE_OK && p.available == 0);
    Team forged = draft;
    forged.bot[0].drive_and_training |= SCRAP_TRACTION;
    CHECK(save_coach(db,"Coach",&draft,&forged,false) == SQLITE_CONSTRAINT);
    CHECK(season_tick(db,s.start + SEASON_SECONDS,&s) == SQLITE_OK);
    CHECK(load_coach(db,"Coach",&draft) == SQLITE_OK);
    CHECK(!skills(&draft.bot[0]) && skills(&draft.bot[1]) == SCRAP_TRACTION);
    CHECK(training_progress(db,"Coach",&p) == SQLITE_OK && p.played == 0 && p.available == 0);
    sqlite3_int64 close = s.start + SEASON_SECONDS;
    CHECK(season_tick(db,close,&s) == SQLITE_OK);
    CHECK(training_progress(db,"Coach",&p) == SQLITE_OK && p.available == 2);
    CHECK(train_player(db,"Coach",1,LONG_PASS,close,&draft) == SQLITE_BUSY);
    CHECK(train_player(db,"Coach",4,LONG_PASS,close,&draft) == SQLITE_OK);
    CHECK(training_progress(db,"Coach",&p) == SQLITE_OK && p.available == 1);
    CHECK(train_player(db,"Coach",4,FIFTH_SLOT,close,&draft) == SQLITE_OK);
    CHECK(playbook_slots(&draft.bot[0]) == 5 && (skills(&draft.bot[0]) & LONG_PASS));
    CHECK(season_tick(db,close+SEASON_SECONDS,&s) == SQLITE_OK);
    CHECK(train_player(db,"Coach",4,FIFTH_SLOT,close+SEASON_SECONDS,&draft) == SQLITE_CONSTRAINT);
    CHECK(train_player(db,"Coach",4,SIXTH_SLOT,close+SEASON_SECONDS,&draft) == SQLITE_OK);
    CHECK(playbook_slots(&draft.bot[0]) == 6);
    CHECK(train_player(db,"Coach",4,SIXTH_SLOT,close+SEASON_SECONDS,&draft) == SQLITE_CONSTRAINT);
    CHECK(training_progress(db,"Coach",&p) == SQLITE_OK && p.available == 1);
    CHECK(train_player(db,"Coach",4,DEF_READ_3,close+SEASON_SECONDS,&draft) == SQLITE_CONSTRAINT);
    CHECK(train_player(db,"Coach",4,DEF_READ_2,close+SEASON_SECONDS,&draft) == SQLITE_OK);
    CHECK(recognition_range(&draft.bot[0],false) == 2 && recognition_range(&draft.bot[0],true) == 1);
    CHECK(season_tick(db,close+2*SEASON_SECONDS,&s) == SQLITE_OK);
    CHECK(load_coach(db,"Coach",&draft) == SQLITE_OK);
    CHECK(recognition_range(&draft.bot[0],false) == 1);
    CHECK(sqlite3_close(db) == SQLITE_OK);
}

static void team_playbooks(void)
{
    sqlite3 *db;
    Team starter_team,current,pressure;
    BookList books;
    CHECK(open_league(":memory:",&db)==SQLITE_OK);
    CHECK(load_coach(db,"Coach",&starter_team)==SQLITE_OK);
    CHECK(list_books(db,"coach",&books)==SQLITE_OK && books.active==1);
    CHECK(rename_book(db,"Coach",1,"Baseline")==SQLITE_OK);
    const char *labels[]={"Baseline","Press","Hold","Wing","Counter","Trial"};
    for(int i=2;i<=TEAM_BOOKS;++i)
        CHECK(select_book(db,"Coach",i-1,i,labels[i-1])==SQLITE_OK);
    CHECK(list_books(db,"coach",&books)==SQLITE_OK && books.active==6);
    for(int i=0;i<TEAM_BOOKS;++i) CHECK(!strcmp(books.label[i],labels[i]));
    CHECK(select_book(db,"Coach",6,7,"Extra")==SQLITE_CONSTRAINT);
    CHECK(save_book_edit(db,"Coach",1,&starter_team,&starter_team)==SQLITE_BUSY);

    pressure=starter_team;
    pressure.bot[0].home.y--;
    pressure.bot[0].rule[0].action=DROP;
    refit_drive(&pressure.bot[0],SKIDS);
    CHECK(save_book_edit(db,"Coach",6,&starter_team,&pressure)==SQLITE_OK);
    sqlite3_int64 start=number(db,"SELECT start FROM seasons");
    OrderGame game;
    CHECK(next_league_game(db,"Coach",start,&game)==SQLITE_OK);
    CHECK(submit_lineup(db,"Coach",SEND_LINEUP,start)==SQLITE_OK);
    CHECK(select_book(db,"Coach",6,1,NULL)==SQLITE_OK);
    CHECK(load_coach(db,"Coach",&current)==SQLITE_OK);
    Team baseline=starter_team;
    refit_drive(&baseline.bot[0],SKIDS);
    CHECK(!memcmp(&current,&baseline,sizeof current));
    CHECK(number(db,"SELECT published<>draft FROM coaches_v1")==1);
    CHECK(select_book(db,"Coach",1,6,NULL)==SQLITE_OK);
    CHECK(load_coach(db,"Coach",&current)==SQLITE_OK && !memcmp(&current,&pressure,sizeof current));

    sqlite3_int64 fourth=number(db,"SELECT kickoff FROM season_games WHERE 1 IN (home,away) ORDER BY kickoff LIMIT 1 OFFSET 3");
    CHECK(train_player(db,"Coach",1,FIFTH_SLOT,fourth,&current)==SQLITE_OK);
    pressure=current;
    pressure.bot[0].rule[4]=(Rule){ALWAYS,CHASE};
    CHECK(save_book_edit(db,"Coach",6,&current,&pressure)==SQLITE_OK);
    CHECK(select_book(db,"Coach",6,1,NULL)==SQLITE_OK);
    CHECK(load_coach(db,"Coach",&current)==SQLITE_OK && (skills(&current.bot[0]) & FIFTH_SLOT));
    CHECK(current.bot[0].rule[4].when==UNUSED);
    Fixture film;
    CHECK(fixture_film(db,number(db,"SELECT g.film FROM season_games g JOIN game_orders o ON o.game=g.id"),&film)==SQLITE_OK);
    CHECK(film.team[film.home_cpu ? 1 : 0].bot[0].rule[0].action==DROP);
    Season s;
    CHECK(season_tick(db,start+SEASON_SECONDS,&s)==SQLITE_OK);
    CHECK(select_book(db,"Coach",1,6,NULL)==SQLITE_OK);
    CHECK(load_coach(db,"Coach",&current)==SQLITE_OK);
    CHECK(playbook_slots(&current.bot[0])==BASE_SLOTS && current.bot[0].rule[4].when==ALWAYS);
    CHECK(magnet_type(&current.bot[0])==STOCK_MAGNET);
    CHECK(clear_book(db,"Coach",6,"Trial")==SQLITE_BUSY);
    CHECK(clear_book(db,"Coach",1,"Baseline")==SQLITE_OK);
    CHECK(load_coach(db,"Coach",&current)==SQLITE_OK);
    CHECK(list_books(db,"Coach",&books)==SQLITE_OK && !books.label[0][0]);
    CHECK(select_book(db,"Coach",6,1,"Restart")==SQLITE_OK);
    CHECK(sqlite3_close(db)==SQLITE_OK);
}

static void full_league(void)
{
    sqlite3 *db;
    CHECK(open_league(":memory:",&db)==SQLITE_OK);
    Team team;
    const char *names[] = {"Riveters","Switchbacks","Relay Crew","Gatekeepers","Coach Five","Coach Six"};
    for (int i=0;i<6;++i) {
        CHECK(load_coach(db,names[i],&team)==SQLITE_OK);
        CHECK(number(db,"SELECT count(*) FROM entries WHERE season=1 AND club<=0")==5);
        CHECK(number(db,"SELECT count(*) FROM entries WHERE season=1 AND club>0")==i+1);
    }
    int retired;
    bool playing;
    CHECK(roster_info(db,names[5],&retired,&playing)==SQLITE_OK && playing && !retired);
    /* No club can have two fixtures on the same day, including returning CPUs. */
    CHECK(!number(db,"SELECT count(*) FROM (SELECT kickoff,club,count(*) n FROM (SELECT kickoff,home club"
        " FROM season_games UNION ALL SELECT kickoff,away FROM season_games) GROUP BY kickoff,club HAVING n>1)"));
    for (int i=0;i<COMPUTER_TEAMS;++i) {
        team = computer_team(i);
        CHECK(valid_team(&team));
        for (int j=0;j<SQUAD;++j) CHECK(!skills(&team.bot[j]));
    }
    Season s;
    sqlite3_int64 close=number(db,"SELECT start+days*86400 FROM seasons");
    CHECK(season_tick(db,close,&s)==SQLITE_OK && s.id==2);
    CHECK(number(db,"SELECT count(*) FROM entries WHERE season=2 AND club>0")==6);
    CHECK(number(db,"SELECT count(*) FROM season_games WHERE season=2")==30);
    CHECK(number(db,"SELECT count(*) FROM (SELECT home,away FROM season_games WHERE season=2 GROUP BY home,away)")==30);
    CHECK(roster_info(db,names[5],&retired,&playing)==SQLITE_OK && playing && retired==1);
    CHECK(!number(db,"SELECT count(*) FROM entries WHERE season=2 AND club<=0"));
    sql(db,"SAVEPOINT rank_opponents");
    sqlite3_int64 first_kickoff=s.start+DAY_SECONDS/2;
    CHECK(season_update_locked(db,first_kickoff,&s)==SQLITE_OK);
    sql(db,"INSERT INTO game_orders(game,club) SELECT g.id,c.id FROM clubs c"
        " JOIN coaches_v1 p ON p.name=c.coach JOIN season_games g ON c.id IN (g.home,g.away)"
        " WHERE g.season=2 AND g.kickoff=(SELECT min(kickoff) FROM season_games WHERE season=2 AND film IS NULL)");
    int lowest=(int)number(db,"SELECT id FROM league_table WHERE season=2 AND id>0 ORDER BY 3*w+d,gf-ga,gf,id LIMIT 1");
    CHECK(admit_coach_locked(db,"Active opponent test",first_kickoff)==SQLITE_OK);
    CHECK(number(db,"SELECT count(*) FROM season_games WHERE season=2 AND kind=1 AND min(home,away)>0")==1);
    CHECK(number(db,"SELECT min(home,away) FROM season_games WHERE season=2 AND kind=1 AND min(home,away)>0")==lowest);
    sql(db,"ROLLBACK TO rank_opponents");
    sql(db,"RELEASE rank_opponents");
    CHECK(load_coach(db,"Coach Seven",&team)==SQLITE_OK);
    CHECK(number(db,"SELECT count(*) FROM season_games WHERE season=2 AND kind=0 AND home>0 AND away>0")==30);
    CHECK(number(db,"SELECT count(*) FROM season_games WHERE season=2 AND kind=1 AND min(home,away)<=0")==9);
    CHECK(load_coach(db,"Coach Eight",&team)==SQLITE_OK);
    close=number(db,"SELECT start+days*86400 FROM seasons WHERE id=2");
    CHECK(season_tick(db,close,&s)==SQLITE_OK && s.id==3 && s.days>14);
    CHECK(number(db,"SELECT count(*) FROM season_games WHERE season=3")==56);
    CHECK(!number(db,"SELECT count(*) FROM entries WHERE season=3 AND club<=0"));
    CHECK(sqlite3_close(db)==SQLITE_OK);
}

static void odd_leagues(void)
{
    for(int size=7;size<=31;size+=2) {
        sqlite3 *db;
        Season s;
        CHECK(open_league(":memory:",&db)==SQLITE_OK);
        char query[256];
        snprintf(query,sizeof query,"WITH RECURSIVE field(i) AS (VALUES(1) UNION ALL SELECT i+1 FROM field WHERE i<%d)"
            " INSERT INTO clubs(id,coach) SELECT i,'Coach '||i FROM field",size);
        sql(db,query);
        CHECK(season_tick(db,time(NULL),&s)==SQLITE_OK && s.id==1);
        CHECK(number(db,"SELECT count(*) FROM entries WHERE club<=0")==0);
        CHECK(number(db,"SELECT count(*) FROM season_games")==size*(size-1));
        CHECK(number(db,"SELECT count(*) FROM (SELECT DISTINCT home,away FROM season_games WHERE home<>away)")==size*(size-1));
        sql(db,"CREATE TEMP VIEW appearances AS SELECT home club,(kickoff-start)/86400 day FROM season_games"
            " JOIN seasons ON season=seasons.id UNION ALL SELECT away,(kickoff-start)/86400 FROM season_games JOIN seasons ON season=seasons.id");
        CHECK(!number(db,"SELECT count(*) FROM (SELECT club,day FROM appearances GROUP BY club,day HAVING count(*)>1)"));
        CHECK(!number(db,"SELECT count(*) FROM appearances JOIN club_byes b ON b.club=appearances.club AND b.week=day/7"
            " WHERE mask & (1<<(day%7))"));
        int weeks=s.days/7, extra=0;
        for(int w=0;w<weeks;++w) {
            int n=0;
            for(int club=1;club<=size;++club) {
                char name[NAME_SIZE];
                snprintf(name,sizeof name,"Coach %d",club);
                int mask;
                CHECK(coach_byes(db,1,name,w,&mask)==SQLITE_OK);
                unsigned games=0;
                for(int d=0;d<7;++d) games+=!bye_on(mask,d);
                snprintf(query,sizeof query,"SELECT count(*) FROM appearances WHERE club=%d AND day/7=%d",club,w);
                CHECK(number(db,query)==games);
                CHECK(games==4 || games==5);
                if(games==4) {
                    ++n;
                    CHECK(!(extra & (1u<<(club-1))));
                    extra|=1u<<(club-1);
                }
            }
            CHECK(n==1);
        }
        CHECK(weeks==size*(size-1)/((5*size-1)/2));
        if(size==7) {
            CHECK(s.days==17);
            sql(db,"CREATE TEMP TABLE announced AS SELECT * FROM club_byes");
            sql(db,"CREATE TEMP TABLE original AS SELECT * FROM season_games");
            sql(db,"INSERT INTO game_orders(game,club) SELECT g.id,c.id FROM clubs c JOIN season_games g"
                " ON c.id IN (g.home,g.away) WHERE g.kickoff=(SELECT min(kickoff) FROM season_games)");
            Team team;
            CHECK(load_coach(db,"Coach 8",&team)==SQLITE_OK);
            CHECK(number(db,"SELECT count(*) FROM season_games WHERE kind=2")>0);
            CHECK(!number(db,"SELECT count(*) FROM (SELECT * FROM announced EXCEPT SELECT * FROM club_byes)"));
            CHECK(!number(db,"SELECT count(*) FROM original o LEFT JOIN season_games g USING(id)"
                " WHERE g.id IS NULL OR (g.home,g.away,g.seed)<>(o.home,o.away,o.seed)"
                " OR (o.kickoff<=(SELECT start+86400 FROM seasons) AND g.kickoff<>o.kickoff)"));
            CHECK(!number(db,"SELECT count(*) FROM appearances JOIN announced b ON b.club=appearances.club AND b.week=day/7"
                " WHERE mask & (1<<(day%7))"));
        }
        CHECK(sqlite3_close(db)==SQLITE_OK);
    }
}

int main(void)
{
    unique_team_names();
    training_season();
    team_playbooks();
    full_league();
    odd_leagues();
    sqlite3 *db;
    CHECK(open_league(":memory:", &db) == SQLITE_OK);
    Season current;
    sqlite3_int64 now = time(NULL);
    CHECK(season_tick(db, now, &current) == SQLITE_OK && current.id == 0);
    Team original, draft, team;
    CHECK(load_coach(db, "Alice", &original) == SQLITE_OK);
    sqlite3_int64 start=number(db,"SELECT start FROM seasons");
    CHECK(number(db,"SELECT days FROM seasons")==14);
    CHECK(number(db,"SELECT count(*) FROM season_games")==30);
    CHECK(number(db,"SELECT count(DISTINCT home||':'||away) FROM season_games")==30);
    CHECK(number(db,"SELECT count(DISTINCT kickoff) FROM season_games")==10);
    CHECK(number(db,"SELECT count(*) FROM entries WHERE club<=0")==5);
    CHECK(number(db,"SELECT count(*) FROM season_games WHERE (((kickoff-(SELECT start FROM seasons))/86400)%7) IN (2,5)")==0);
    OrderGame game;
    CHECK(next_league_game(db,"Alice",start,&game)==SQLITE_OK);
    draft=original;
    draft.bot[0].rule[0].action=DROP;
    CHECK(save_coach(db,"Alice",&original,&draft,false)==SQLITE_OK);
    CHECK(submit_lineup(db,"Alice",SEND_LINEUP,start)==SQLITE_OK);
    CHECK(save_coach(db,"Alice",&draft,&original,false)==SQLITE_OK);
    sql(db,"CREATE TEMP TABLE before_join AS SELECT * FROM season_games");
    sql(db,"CREATE TRIGGER reject_entry BEFORE INSERT ON entries BEGIN SELECT raise(ABORT,'test'); END");
    CHECK(load_coach(db,"Bob",&team)!=SQLITE_OK);
    CHECK(number(db,"SELECT count(*) FROM coaches_v1")==1);
    CHECK(!number(db,"SELECT count(*) FROM late_entries"));
    sql(db,"DROP TRIGGER reject_entry");
    CHECK(load_coach(db,"Bob",&team)==SQLITE_OK);
    CHECK(load_coach(db,"Bob",&team)==SQLITE_OK);
    CHECK(number(db,"SELECT count(*) FROM late_entries")==1);
    CHECK(!number(db,"SELECT count(*) FROM before_join b JOIN season_games g USING(id) WHERE b.home<>g.home OR b.away<>g.away OR b.seed<>g.seed"));
    CHECK(!number(db,"SELECT count(*) FROM before_join b JOIN season_games g USING(id) WHERE b.kickoff=(SELECT min(kickoff) FROM before_join) AND b.kickoff<>g.kickoff"));
    CHECK(number(db,"SELECT count(*) FROM season_games WHERE home IN(1,2) AND away IN(1,2)")>=1);
    CHECK(!number(db,"SELECT count(*) FROM season_games WHERE ((kickoff-(SELECT start FROM seasons))/86400)%7 IN(2,5)"));
    sql(db,"SAVEPOINT human_opening");
    CHECK(choose_opening(db,"Bob",1,start)==SQLITE_OK);
    CHECK(season_update_locked(db,game.kickoff,&current)==SQLITE_OK);
    CHECK(number(db,"SELECT count(*) FROM late_entries l JOIN fixtures f ON f.id=l.film"
        " JOIN exhibition_scores e ON e.film=f.id WHERE f.home='Bob' AND f.away='Alice' AND f.cpu=0")==1);
    sql(db,"ROLLBACK TO human_opening; RELEASE human_opening");
    CHECK(choose_opening(db,"Bob",-4,start)==SQLITE_OK);
    CHECK(choose_opening(db,"Bob",0,start)==SQLITE_NOTFOUND);
    CHECK(season_tick(db,game.kickoff,&current)==SQLITE_OK);
    CHECK(number(db,"SELECT count(*) FROM exhibition_scores")==1);
    CHECK(number(db,"SELECT count(*) FROM season_games WHERE film IS NOT NULL")==3);
    CHECK(number(db,"SELECT sum(w+d+l) FROM league_table WHERE id=2")==0);
    Fixture m;
    CHECK(fixture_film(db,number(db,"SELECT film FROM late_entries"),&m)==SQLITE_OK);
    CHECK(!strcmp(m.name[1],computer_accounts[4]));
    CHECK(fixture_film(db,number(db,"SELECT g.film FROM game_orders o JOIN season_games g ON g.id=o.game"),&m)==SQLITE_OK);
    CHECK(!memcmp(&m.team[m.home_cpu ? 1 : 0],&draft,sizeof draft));
    CHECK(submit_lineup(db,"Alice",SEND_CHANGES,game.kickoff)==SQLITE_OK);
    CHECK(fixture_film(db,number(db,"SELECT film FROM season_games WHERE film IS NOT NULL AND 1 IN (home,away)"),&m)==SQLITE_OK);
    CHECK(!memcmp(&m.team[m.home_cpu ? 1 : 0],&draft,sizeof draft));
    sqlite3_int64 end=start+(sqlite3_int64)current.days*DAY_SECONDS;
    CHECK(current.days>14);
    sql(db,"CREATE TRIGGER fail_roll BEFORE INSERT ON seasons BEGIN SELECT raise(ABORT,'test'); END");
    CHECK(season_tick(db,end,&current)!=SQLITE_OK);
    CHECK(number(db,"SELECT sum(retired) FROM clubs")==0);
    sql(db,"DROP TRIGGER fail_roll");
    CHECK(season_tick(db,end,&current)==SQLITE_OK && current.id==2 && current.start==end);
    CHECK(number(db,"SELECT count(*) FROM season_games WHERE season=1 AND film IS NULL")==0);
    CHECK(number(db,"SELECT count(*) FROM entries WHERE season=2")==6);
    CHECK(number(db,"SELECT count(DISTINCT home||':'||away) FROM season_games WHERE season=2")==30);
    int retired,count; bool playing;
    CHECK(roster_info(db,"Bob",&retired,&playing)==SQLITE_OK && playing && retired==1);
    CHECK(latest_fixture(db,"Alice",&m)==SQLITE_OK);
    CHECK(season_tick(db,end+2*SEASON_SECONDS,&current)==SQLITE_OK && current.id==4);
    CHECK(fixture_film(db,1,&m)==SQLITE_NOTFOUND);
    GameListing games[PAGE_ROWS+1];
    CHECK(season_games(db,1,0,'F',games,&count)==SQLITE_OK && count==0);
    CHECK(season_games(db,2,0,'F',games,&count)==SQLITE_OK && count==PAGE_ROWS+1);
    PlayerLine players[PAGE_ROWS+1];
    CHECK(player_lines(db,1,0,players,&count)==SQLITE_OK && count==0);
    CHECK(player_lines(db,2,0,players,&count)==SQLITE_OK && count>0);
    TeamLine history[PAGE_ROWS + 1];
    CHECK(team_history(db, 0, history, &count) == SQLITE_OK && count >= 3);
    bool alice_found = false;
    for (int i = 0; i < count; ++i) {
        if (strcmp(history[i].coach, "Alice") || history[i].exhibition)
            continue;
        /* All three seasons count even after season one ages out of scouting. */
        CHECK(history[i].won + history[i].drawn + history[i].lost >= 30);
        alice_found = true;
    }
    CHECK(alice_found);
    CHECK(sqlite3_close(db) == SQLITE_OK);
    return 0;
}
