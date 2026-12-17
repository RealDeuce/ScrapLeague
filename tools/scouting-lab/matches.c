/* Offline experiment. Compiled against a temporary patched copy of game.c. */
#include "game.h"
#include <stdlib.h>
#include <string.h>

static Rule order(int when, int action, int radius)
{
    return (Rule){when,action,radius,{0,0}};
}

/* IDs 0..74 are the main field. In 75..149 the fourth player aims differently.
   Starting at 150, the striker tries to carry the ball over the goal line. */
static Team lineup(int id)
{
    bool guard_by_jersey = id >= 300;
    if (guard_by_jersey) id -= 300;
    int plan = id % 5, formation = id / 25 % 3;
    Team t = starter(false);
    t.cover[0] = id / 5 % 5;
    for (int i = 0; i < SQUAD; ++i) {
        Robot *r = &t.bot[i];
        t.aim[i] = plan;
        if (i == 3) {
            refit_magnet(r,STOCK_MAGNET);
            r->home.x = formation == 0 ? 6 : formation == 1 ? 8 : 4;
            if (id >= 75 && id < 150) t.aim[i] = plan == 4 ? 0 : 3-plan;
        }
        memset(r->rule,0,sizeof r->rule);
        if (i == 0) {
            r->rule[0] = order(CARRY,PASS,0);
            r->rule[1] = order(FOE,HOME,0);
            r->rule[2] = order(LOOSE,CHASE,2);
            r->rule[3] = order(ALWAYS,HOME,0);
        } else if (i == 1 || (i == 3 && formation == 1)) {
            r->rule[0] = order(CARRY,ATTACK | AVOID_SCRAP,0);
            r->rule[1] = order(FRIEND,RUN_AHEAD,0);
            r->rule[2] = order(ALWAYS,CHASE,0);
        } else if (i == 2 || formation == 2) {
            r->rule[0] = order(CARRY,PASS,0);
            r->rule[1] = order(FOE,i == 2 ? CHASE : CUT_PASS,0);
            r->rule[2] = order(LOOSE,CHASE,4);
            r->rule[3] = order(ALWAYS,HOME,0);
        } else {
            r->rule[0] = order(CARRY,ATTACK | AVOID_SCRAP,0);
            r->rule[1] = order(FRIEND,RUN_AHEAD,0);
            r->rule[2] = order(FOE,CHASE,2);
            r->rule[3] = order(ALWAYS,HOME,0);
        }
    }
    if (id >= 150) {
        Robot *striker = &t.bot[1];
        striker->rule[0] = order(CARRY,RUN_AHEAD | AVOID_SCRAP,0);
        striker->home.y = id >= 225 ? HEIGHT/2 + LAB_POST : HEIGHT/2 - LAB_POST;
    }
    if (guard_by_jersey) {
        Robot *keeper = &t.bot[0];
        keeper->rule[1] = order(FOE,HOME,0);
        keeper->rule[1].target = (Point){4,t.cover[0] == 4 ? 0 : 3-t.cover[0]};
        keeper->rule[2] = order(FOE,HOME,0);
    }
    if (!valid_team(&t)) abort();
    return t;
}

static unsigned starting_end(uint32_t seed)
{
    uint32_t x = seed ^ UINT32_C(0x369dea0f);
    x = (x ^ (x >> 16)) * UINT32_C(0x85ebca6b);
    x = (x ^ (x >> 13)) * UINT32_C(0xc2b2ae35);
    return (x ^ (x >> 16)) & 1u;
}

/* Mirrors play one match per seed to expose single-fixture home bias.
   Other pairs play both ends on each seed. */
static void play_matches(const Team *a, const Team *b, bool mirror,
                         unsigned first, int count, int result[3])
{
    Team sides[2][2] = {{*a,*b},{*b,*a}};
    memset(result,0,3*sizeof(int));
    for (int k = 0; k < count; ++k) {
        uint32_t seed = (first + (uint32_t)k) * UINT32_C(2654435761);
        for (int leg = 0; leg < (mirror ? 1 : 2); ++leg) {
            int end = starting_end(seed) ^ leg;
            Replay film;
            simulate(sides[end],seed,&film);
            const int *score = film.turn[TURNS].score;
            ++result[score[end] > score[1-end] ? 0 : score[end] == score[1-end] ? 1 : 2];
        }
    }
}

void matches(int a, int b, unsigned first, int count, int result[3])
{
    Team home = lineup(a), away = lineup(b);
    play_matches(&home, &away, a == b, first, count, result);
}

/* Count only what a spectator sees in the film. A shot that dies before
   the goal line offers no reliable evidence about its intended corner. */
void film_votes(int club, int opponent, uint32_t index, int votes[12])
{
    uint32_t seed = index * UINT32_C(2654435761);
    int end = starting_end(seed);
    Team t[2];
    t[end] = lineup(club);
    t[1-end] = lineup(opponent);
    Replay film;
    simulate(t,seed,&film);
    memset(votes,0,12*sizeof(int));
    for (int n = 1; n <= TURNS; ++n) {
        const Frame *before = &film.turn[n-1], *after = &film.turn[n];
        int owner = before->owner;
        if (owner < 0 || before->scored >= 0) continue;
        int lower = before->ball.y > HEIGHT/2;
        bool attacking = owner/SQUAD == end;
        int actor = attacking ? owner : end*SQUAD;
        Point old = before->pos[actor], now = after->pos[actor];
        if (old.x != now.x || old.y != now.y) continue;
        if (attacking && after->on[actor]) continue;
        Point evidence = attacking ? after->ball : now;
        int side = attacking ? end : 1-end;
        if (evidence.x != (side ? 0 : WIDTH-1)) continue;
        int offset = (int)evidence.y - HEIGHT/2, target;
        if (offset == -LAB_POST) target = 0;
        else if (offset == LAB_POST) target = 1;
        else if (offset == 0) target = 2;
        else continue;
        ++votes[((attacking ? 0 : 2) + lower)*3 + target];
    }
}

/* Exercise a point-blank corner shot at an empty net from either end.
   Count hits on the selected square, goals one row inside and shots wide. */
void open_corner_shots(int result[3])
{
    Team sides[2] = {starter(false), starter(false)};
    memset(result, 0, 3 * sizeof(*result));
    for (int side = 0; side < 2; ++side) {
        for (int i = 0; i < SQUAD; ++i)
            memset(sides[side].bot[i].rule, 0, sizeof sides[side].bot[i].rule);
        sides[side].bot[1].rule[0] = order(CARRY, ATTACK, 0);
    }
    for (int side = 0; side < 2; ++side) {
        for (int lower = 0; lower < 2; ++lower) {
            int row = HEIGHT/2 + (lower ? LAB_POST : -LAB_POST);
            int line = side ? 0 : WIDTH-1;
            sides[side].aim[1] = lower ? 3 : 0;
            Frame start = {.owner = side*SQUAD+1, .scored = -1};
            for (int i = 0; i < BOTS; ++i)
                start.pos[i] = (Point){i+2, HEIGHT-1};
            start.ball = start.pos[start.owner] = (Point){side ? 1 : WIDTH-2, row};
            for (unsigned i = 0; i < 3072; ++i) {
                uint32_t seed = (i + 3072u*(2*side+lower)) * UINT32_C(2654435761);
                Frame end;
                simulate_turn(sides, &start, &end, 1, &seed);
                if (end.ball.x != line || end.owner != -1 || end.outcome[start.owner] != SHOT)
                    abort();
                int delta = ((int)end.ball.y - row) * (lower ? 1 : -1);
                if (delta < -1 || delta > 1 || end.scored != (delta == 1 ? -1 : side))
                    abort();
                ++result[delta == 0 ? 0 : delta == -1 ? 1 : 2];
            }
        }
    }
}
