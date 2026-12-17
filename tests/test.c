#include "cup.h"
#include "film.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr,"Line %d: %s\n",__LINE__,#c); exit(1); } } while (0)

static bool same_frame(const Frame *a, const Frame *b)
{
    return memcmp(a->pos,b->pos,sizeof a->pos) == 0 &&
           memcmp(&a->ball,&b->ball,sizeof a->ball) == 0 &&
           a->owner == b->owner && a->scored == b->scored &&
           memcmp(a->score,b->score,sizeof a->score) == 0 &&
           memcmp(a->load,b->load,sizeof a->load) == 0 &&
           memcmp(a->scrap,b->scrap,sizeof a->scrap) == 0 &&
           memcmp(a->on,b->on,sizeof a->on) == 0 &&
           memcmp(a->outcome,b->outcome,sizeof a->outcome) == 0 &&
           memcmp(a->read,b->read,sizeof a->read) == 0 &&
           memcmp(a->slot,b->slot,sizeof a->slot) == 0;
}
/* Hash logical fields in fixed order, independent of host byte order or
   compiler padding. This locks the rules used to reconstruct saved games. */
static uint32_t mix(uint32_t hash, unsigned value)
{
    return (hash ^ (uint8_t)value) * UINT32_C(16777619);
}
static uint32_t film_signature(const Replay *replay)
{
    uint32_t h = UINT32_C(2166136261);
    for (int turn = 0; turn <= TURNS; ++turn) {
        const Frame *f = &replay->turn[turn];
        h = mix(h,f->ball.x);
        h = mix(h,f->ball.y);
        h = mix(h,f->owner);
        h = mix(h,f->score[0]);
        h = mix(h,f->score[1]);
        h = mix(h,f->scored);
        for (int i = 0; i < BOTS; ++i) {
            h = mix(h,f->pos[i].x);
            h = mix(h,f->pos[i].y);
            h = mix(h,f->on[i]);
            h = mix(h,f->load[i]);
            h = mix(h,f->slot[i]);
            h = mix(h,f->outcome[i]);
        }
        for (int y = 0; y < HEIGHT; ++y)
            for (int x = 0; x < WIDTH; ++x) h = mix(h,f->scrap[y][x]);
    }
    return h;
}
static void test_matches(void)
{
    Team teams[] = {starter(false), starter(true)};
    CHECK(valid_team(&teams[0]) && valid_team(&teams[1]));
    Replay r, repeat, playback;
    uint8_t film[FILM_MAX];
    int total_goals = 0, wins[2] = {0}, ties = 0;
    for (uint32_t seed = 0; seed < 128; ++seed) {
        simulate(teams,seed,&r);
        simulate(teams,seed,&repeat);
        size_t size=film_encode(&r,film);
        CHECK(size && film_decode(film,size,&playback));
        for (int n = 0; n <= TURNS; ++n) {
            const Frame *f = &r.turn[n];
            CHECK(same_frame(f,&repeat.turn[n]));
            Frame observable=*f;
            for(int i=0;i<BOTS;++i) observable.slot[i]=-1;
            CHECK(same_frame(&observable,&playback.turn[n]));
            CHECK(f->owner >= -1 && f->owner < BOTS);
            CHECK(f->ball.x < WIDTH && f->ball.y < HEIGHT);
            if (f->owner >= 0) {
                CHECK(f->on[f->owner]);
                CHECK(f->ball.x == f->pos[f->owner].x && f->ball.y == f->pos[f->owner].y);
            }
            unsigned scrap = 0;
            for (int y = 0; y < HEIGHT; ++y)
                for (int x = 0; x < WIDTH; ++x) scrap += f->scrap[y][x];
            for (int i = 0; i < BOTS; ++i) {
                CHECK(f->pos[i].x < WIDTH && f->pos[i].y < HEIGHT);
                CHECK(f->slot[i] >= -1 && f->slot[i] < SLOTS);
                for (int j = 0; j < i; ++j)
                    CHECK(f->pos[i].x != f->pos[j].x || f->pos[i].y != f->pos[j].y);
                scrap += f->load[i];
            }
            CHECK(scrap == 8);
        }
        const int *score = r.turn[TURNS].score;
        total_goals += score[0]+score[1];
        if (score[0] == score[1]) ++ties;
        else ++wins[score[1] > score[0]];
    }
    CHECK(wins[0] && wins[1]);
    printf("128 exhibitions: %d home wins, %d away wins, %d draws, %d goals\n",wins[0],wins[1],ties,total_goals);
    /* Independent tracking-lab replay for rookie teams 3 and 0. */
    simulate(teams,42,&r);
    CHECK(film_signature(&r) == UINT32_C(4047966048));
    teams[0].bot[0].rule[0] = (Rule){ALWAYS,WAYPOINT,0,{0,0}};
    simulate(teams,42,&r);
    CHECK(r.turn[1].slot[0] == 0 && !r.turn[1].on[0]);
    teams[0].bot[0].home = teams[0].bot[1].home;
    CHECK(!valid_team(&teams[0]));
}
static void test_tackle_floor(void)
{
    Team teams[] = {starter(false),starter(true)};
    /* Only the visiting Wheels/Coil wing chases the stationary Tracks/Clamp
       carrier. These starting seeds exercise each tackle die face in order. */
    for (int i = 0; i < BOTS; ++i)
        memset(teams[i/SQUAD].bot[i%SQUAD].rule,0,sizeof teams[0].bot[0].rule);
    int wing = SQUAD+1;
    teams[1].bot[1].rule[0] = (Rule){FOE,CHASE,0,{0,0}};
    Frame start = {.pos={{4,3},{0,0},{0,6},{12,0},{5,3},{12,6}},
                   .ball={4,3},.owner=0,.scored=-1};
    const uint32_t seeds[] = {17,5,0,12,7,1};
    for (int face = 0; face < 6; ++face) {
        Frame next;
        uint32_t seed = seeds[face];
        simulate_turn(teams,&start,&next,1,&seed);
        CHECK(next.owner == (face == 0 ? wing : 0));
        CHECK((next.outcome[wing] == WON_TACKLE) == (face == 0));
        CHECK((next.outcome[0] == LOST_BALL) == (face == 0));
    }
}
static void test_routes(void)
{
    Team teams[] = {starter(false),starter(true)};
    for (int side = 0; side < 2; ++side)
        for (int i = 0; i < SQUAD; ++i)
            memset(teams[side].bot[i].rule,0,sizeof teams[side].bot[i].rule);

    Robot *runner = &teams[0].bot[0];
    runner->home = (Point){9,6};
    runner->rule[0] = (Rule){ALWAYS,CHASE,0,{0,0}};
    Replay direct, clear, repeat;
    simulate(teams,58,&direct);
    CHECK(direct.turn[0].scrap[6][10] && direct.turn[1].load[0] == 1);
    runner->rule[0].action |= AVOID_SCRAP;
    simulate(teams,58,&clear);
    simulate(teams,58,&repeat);
    CHECK(clear.turn[1].outcome[0] == MOVED);
    CHECK(clear.turn[1].pos[0].x != 10); /* The direct step would enter scrap. */
    for (int n = 1; n <= TURNS; ++n) {
        Point p = clear.turn[n].pos[0];
        CHECK(clear.turn[n].on[0] && clear.turn[n].slot[0] == 0);
        CHECK(!clear.turn[n-1].scrap[p.y][p.x] && clear.turn[n].load[0] == 0);
        CHECK(same_frame(&clear.turn[n],&repeat.turn[n]));
    }
    CHECK(clear.turn[TURNS].owner == 0);

    simulate(teams,13,&clear); /* The loose ball itself is on scrap. */
    Frame *last = &clear.turn[TURNS];
    CHECK(last->scrap[last->ball.y][last->ball.x] && last->owner == -1);
    CHECK(last->outcome[0] == NO_CLEAR_ROUTE && last->on[0]);

    /* Both wings track the same moving ball from opposite directions. */
    runner->rule[0].action = CHASE;
    runner->rule[0].when = LOOSE;
    runner->rule[1] = (Rule){CARRY,ATTACK,0,{0,0}};
    for (int side = 0; side < 2; ++side)
        teams[side].bot[2].rule[0] = (Rule){ALWAYS,RUN_AHEAD,0,{0,0}};
    simulate(teams,58,&clear);
    CHECK(clear.turn[1].pos[2].x == clear.turn[0].pos[2].x+1);
    CHECK(clear.turn[1].pos[5].x == clear.turn[0].pos[5].x-1);
    bool followed = false;
    for (int n = 1; n <= TURNS; ++n) {
        const Frame *f = &clear.turn[n];
        if (f->pos[2].y == teams[0].bot[2].home.y && f->pos[2].x > WIDTH/2+2 && f->on[2])
            followed = true;
    }
    CHECK(followed);
}
static void test_training_effects(void)
{
    Team teams[] = {starter(false),starter(true)};
    for (int side = 0; side < 2; ++side)
        for (int i = 0; i < SQUAD; ++i)
            memset(teams[side].bot[i].rule,0,sizeof teams[side].bot[i].rule);
    Robot *runner = &teams[0].bot[0];
    runner->home = (Point){9,6};
    runner->rule[0] = (Rule){ALWAYS,CHASE,0,{0,0}};
    Replay base, trained, repeat;
    simulate(teams,58,&base);
    CHECK(base.turn[1].load[0] == 1 && base.turn[2].outcome[0] == DRAGGED);
    runner->drive_and_training |= SCRAP_TRACTION;
    CHECK(valid_team(&teams[0]));
    simulate(teams,58,&trained);
    CHECK(trained.turn[2].outcome[0] == MOVED);
    runner->home = (Point){11,6};
    teams[0].bot[1].home = (Point){0,0};
    teams[0].bot[2].home = (Point){0,6};
    runner->rule[0] = (Rule){CARRY,PASS,0,{0,0}};
    runner->rule[1] = (Rule){LOOSE,CHASE,0,{0,0}};
    simulate(teams,58,&base);
    runner->drive_and_training |= LONG_PASS;
    simulate(teams,58,&trained);
    simulate(teams,58,&repeat);
    CHECK(base.turn[2].outcome[0] == PASSED && trained.turn[2].outcome[0] == PASSED);
    CHECK(base.turn[2].ball.x + base.turn[2].ball.y == trained.turn[2].ball.x + trained.turn[2].ball.y + 1);
    for (int i = 0; i <= TURNS; ++i) CHECK(same_frame(&trained.turn[i],&repeat.turn[i]));
    refit_drive(runner,SKIDS);
    CHECK(skills(runner) == (SCRAP_TRACTION | LONG_PASS) && drive_type(runner) == SKIDS);
}
static void test_expanded_playbook(void)
{
    Team teams[] = {starter(false), starter(true)};
    Robot *r = &teams[0].bot[0];
    memset(r->rule,0,sizeof r->rule);
    r->rule[4] = (Rule){CARRY,PASS,0,{0,0}};
    r->rule[5] = (Rule){ALWAYS,CHASE,0,{0,0}};
    Frame loose = {.owner = -1}, carrying = {.owner = 0};
    CHECK(select_rule(&carrying,r,0,0) == -1 && select_rule(&loose,r,0,0) == -1);
    r->drive_and_training |= SIXTH_SLOT;
    CHECK(!valid_team(&teams[0]));
    r->drive_and_training = TRACKS | FIFTH_SLOT;
    CHECK(select_rule(&carrying,r,0,0) == 4 && select_rule(&loose,r,0,0) == -1);
    r->drive_and_training |= SIXTH_SLOT;
    CHECK(valid_team(&teams[0]));
    CHECK(select_rule(&carrying,r,0,0) == 4 && select_rule(&loose,r,0,0) == 5);
    Replay first, restored;
    simulate(teams,37,&first);
    uint8_t data[sizeof(Team)];
    memcpy(data,&teams[0],sizeof data);
    CHECK(!decode_lineup(&teams[0],data,sizeof data-1,RULESET));
    CHECK(!decode_lineup(&teams[0],data,sizeof data,RULESET-1));
    CHECK(decode_lineup(&teams[0],data,sizeof data,RULESET));
    simulate(teams,37,&restored);
    CHECK(restored.turn[1].slot[0] == 5);
    for (int i = 0; i <= TURNS; ++i) CHECK(same_frame(&first.turn[i],&restored.turn[i]));
}
/* The defender opens with a tackle, the carrier passes, and that same
   defender gets a final chance to step into the path of the pass. */
static void test_reads(void)
{
    Team t[] = {starter(false),starter(true)};
    for (int i = 0; i < BOTS; ++i)
        memset(t[i/SQUAD].bot[i%SQUAD].rule,0,sizeof t[0].bot[0].rule);
    Robot *carrier = &t[0].bot[0], *defender = &t[1].bot[0];
    carrier->rule[0] = (Rule){READ_TACKLED,PASS,0,{0,0}};
    carrier->rule[1] = (Rule){READ_BLOCKED,ATTACK,0,{0,0}};
    carrier->rule[2] = (Rule){CARRY,ATTACK,0,{0,0}};
    defender->rule[0] = (Rule){FOE,CHASE,0,{0,0}};
    defender->rule[1] = (Rule){READ_PASS,CUT_PASS,0,{0,0}};
    defender->rule[2] = (Rule){READ_MOVE,CHASE,0,{0,0}};
    Frame start = {.pos={{4,3},{10,3},{0,0},{5,3},{12,0},{12,6}},
                   .ball={4,3},.owner=0,.scored=-1};
    Frame next,repeat;
    bool intercepted = false;
    for (uint32_t seed = 0; seed < 16; ++seed) {
        uint32_t a = seed, b = seed;
        simulate_turn(t,&start,&next,1,&a);
        simulate_turn(t,&start,&repeat,1,&b);
        CHECK(same_frame(&next,&repeat) && a == b);
        CHECK(next.slot[0] == 0 && next.slot[SQUAD] == 1 && next.outcome[0] == PASSED);
        CHECK(next.read[0] == TACKLE_CUE && next.read[SQUAD] == PASS_CUE);
        if (next.owner == SQUAD && next.outcome[SQUAD] == INTERCEPTED) intercepted = true;
    }
    CHECK(intercepted);
    uint32_t seed = 17;
    defender->rule[0].action = CUT_PASS;
    simulate_turn(t,&start,&next,1,&seed);
    CHECK(next.read[0] == BLOCK_CUE && next.read[SQUAD] == MOVE_CUE);
    CHECK(next.slot[0] == 1 && next.slot[SQUAD] == 2);
    defender->rule[0].action = CHASE;
    start.pos[SQUAD].x = 6;
    simulate_turn(t,&start,&next,1,&seed);
    CHECK(!next.read[0] && !next.read[SQUAD] && next.slot[0] == 2 && next.slot[SQUAD] == 0);
    for (int d = 2; d <= 3; ++d) {
        start.pos[SQUAD].x = start.ball.x + d;
        teach(carrier,d == 2 ? OFF_READ_2 : OFF_READ_3);
        simulate_turn(t,&start,&next,1,&seed);
        CHECK(next.slot[0] == 0 && next.slot[SQUAD] == 0);
        teach(defender,d == 2 ? DEF_READ_2 : DEF_READ_3);
        simulate_turn(t,&start,&next,1,&seed);
        CHECK(next.slot[0] == 0 && next.slot[SQUAD] == 1);
        CHECK(recognition_range(carrier,false) == 1 && recognition_range(defender,true) == 1);
    }
    carrier->rule[0].when = READ_EITHER;
    defender->rule[1].when = READ_PASS_OR_MOVE;
    simulate_turn(t,&start,&next,1,&seed);
    CHECK(next.slot[0] == 0 && next.slot[SQUAD] == 1);
    start.pos[SQUAD].x++;
    simulate_turn(t,&start,&next,1,&seed);
    CHECK(!next.read[0] && !next.read[SQUAD]);
    start.owner = -1;
    start.read[SQUAD] = PASS_CUE;
    simulate_turn(t,&start,&next,1,&seed);
    for (int i = 0; i < BOTS; ++i) CHECK(next.read[i] == 0);
    CHECK(valid_team(&t[1]));
    defender->rule[1].action = RUN_AHEAD;
    CHECK(!valid_team(&t[1]));
    refit_magnet(defender,FILTER);
    CHECK(magnet_type(defender) == FILTER && recognition_range(defender,false) == 3);
}

static void test_read_film(void)
{
    Team teams[] = {starter(false),starter(true)};
    teams[0].bot[1].rule[0] = (Rule){READ_TACKLED,PASS,0,{0,0}};
    teams[1].bot[0].rule[0] = (Rule){READ_PASS,CUT_PASS,0,{0,0}};
    Replay match,public;
    uint8_t film[FILM_MAX];
    simulate(teams,13,&match);
    size_t size=film_encode(&match,film);
    CHECK(size && film_decode(film,size,&public));
    int cues = 0;
    for (int n = 1; n <= TURNS; ++n) {
        Frame before = public.turn[n-1];
        if (before.scored >= 0) continue;
        for (int id = 0; id < BOTS; ++id) {
            uint8_t read = public.turn[n].read[id];
            CHECK(read == match.turn[n].read[id]);
            CHECK(select_rule(&before,&teams[id/SQUAD].bot[id%SQUAD],id,read) == match.turn[n].slot[id]);
            cues += read != 0;
        }
    }
    CHECK(cues > 0);
    CHECK(!film_decode(film,size-1,&public));
    CHECK(!film_decode(film,size+1,&public));
    film[0]=WIDTH;
    CHECK(!film_decode(film,size,&public));
}
static void test_league(void)
{
    sqlite3 *db;
    CHECK(open_league(":memory:",&db) == SQLITE_OK);
    Team alice,bob,snapshot;
    CHECK(load_coach(db,"Alice",&alice) == SQLITE_OK);
    sqlite3_stmt *q;
    CHECK(save_coach(db,"Alice",&alice,&alice,true) == SQLITE_OK);
    Team revised = alice;
    revised.bot[2].rule[0].action = DROP;
    CHECK(save_coach(db,"Alice",&alice,&revised,false) == SQLITE_OK);
    CHECK(save_coach(db,"Alice",&alice,&alice,false) == SQLITE_BUSY);
    CHECK(load_coach(db,"Bob",&bob) == SQLITE_OK);
    CHECK(memcmp(&alice,&bob,sizeof bob) == 0);
    CHECK(sqlite3_prepare_v2(db,"SELECT published FROM coaches_v1 WHERE name='Alice'",-1,&q,NULL)==SQLITE_OK);
    CHECK(sqlite3_step(q)==SQLITE_ROW && read_team(q,0,&snapshot,RULESET)==SQLITE_OK);
    CHECK(sqlite3_finalize(q)==SQLITE_OK && !memcmp(&snapshot,&alice,sizeof alice));
    Fixture fixture = {.name={"Bob","Alice"}, .team={bob,snapshot}, .seed=UINT32_MAX, .rules=RULESET};
    CHECK(record_fixture(db,&fixture) == SQLITE_OK);
    CHECK(save_coach(db,"Alice",&revised,&revised,true) == SQLITE_OK);
    Fixture old;
    CHECK(latest_fixture(db,"ALICE",&old) == SQLITE_OK);
    CHECK(old.seed == fixture.seed && memcmp(old.team,fixture.team,sizeof old.team) == 0);
    CHECK(latest_fixture(db,"bob",&old) == SQLITE_OK);
    CHECK(latest_fixture(db,"stranger",&old) == SQLITE_NOTFOUND);
    fixture.rules = RULESET-1;
    fixture.team[0].bot[0].rule[0].action = CHASE | AVOID_SCRAP;
    CHECK(record_fixture(db,&fixture) == SQLITE_CONSTRAINT);
    fixture.rules = RULESET;
    CHECK(record_fixture(db,&fixture) == SQLITE_OK);
    CHECK(latest_fixture(db,"Alice",&old) == SQLITE_OK);
    CHECK(old.rules == RULESET && old.team[0].bot[0].rule[0].action == (CHASE | AVOID_SCRAP));
    CHECK(sqlite3_close(db) == SQLITE_OK);
}
int main(void)
{
    test_reads();
    test_read_film();
    test_expanded_playbook();
    test_training_effects();
    test_matches();
    test_tackle_floor();
    test_routes();
    test_league();
    return 0;
}
