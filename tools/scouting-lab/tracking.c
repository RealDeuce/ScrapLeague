/* Goal-width trial. Keep the same rookie parts and outfield orders at each width. */
#include "outfield.c"

_Static_assert(WIDTH == 25 && HEIGHT == 13 && SQUAD == 3 && LAB_POST >= 1 && LAB_POST <= 3,
               "tracking trial geometry");

static Team tracking_team(int id)
{
    if (id >= 200) {
        int attack = (id-200)/4, lane = (id-200)%4;
        Team t = tracking_team(3*attack + 1 + lane%2);
        int offset = 2 + lane/2;
        t.bot[2].home.y = HEIGHT/2 + (lane%2 ? offset : -offset);
        if (!valid_team(&t)) abort();
        return t;
    }
    if (id >= 100) {
        /* Extra goal-line guards pass after recovering the ball. The keeper
           keeps tracking; all other guards return to their assigned squares. */
        int width = 2*LAB_POST+1;
        int index = id-100, first = index / width, second = index % width;
        Team t = tracking_team(0);
        Rule *keeper = t.bot[0].rule;
        keeper[2] = order(ALWAYS, HOME, 0);
        for (int n = 0; n < 2; ++n) {
            int row = n == 0 ? first : second;
            if (row == LAB_POST) continue; /* occupied at kickoff by keeper */
            Robot *r = &t.bot[n == 0 ? 2 : 1];
            r->home = (Point){0, HEIGHT/2-LAB_POST+row};
            memset(r->rule, 0, sizeof r->rule);
            r->rule[0] = order(CARRY, PASS, 0);
            r->rule[1] = order(ALWAYS, HOME, 0);
        }
        if (!valid_team(&t)) abort();
        return t;
    }
    int attack = id/3, defence = id%3;
    int route = attack == 1 ? 3 : attack == 2 ? 4 : 0;
    Team t = channel_team(route*3 + defence);
    if (attack == 3 || attack == 4) {
        Team passing = outfield_team(2*(attack-2));
        t.bot[1] = passing.bot[1];
        t.bot[2].rule[0] = passing.bot[2].rule[0];
        t.bot[2].rule[3] = passing.bot[2].rule[3];
    }
    if (attack >= 5) {
        /* Additional carries through the posts, two rows out, or the middle. */
        const int offset[] = {-LAB_POST, LAB_POST, -2, 2, 0};
        t.bot[1].home.y = HEIGHT/2 + offset[attack-5];
        t.bot[1].rule[0] = order(CARRY, RUN_AHEAD | AVOID_SCRAP, 0);
    }
    if (!valid_team(&t)) abort();
    return t;
}

void tracking_matches(int a, int b, unsigned first, int count, int result[3])
{
    Team left = tracking_team(a), right = tracking_team(b);
    play_matches(&left, &right, a == b, first, count, result);
}

void tracking_pace(int a, int b, unsigned first, int count, int result[3])
{
    Team teams[2] = {tracking_team(a), tracking_team(b)};
    memset(result, 0, 3*sizeof(*result));
    for (int k = 0; k < count; ++k) {
        Replay film;
        simulate(teams, (first+(uint32_t)k)*UINT32_C(2654435761), &film);
        const int *score = film.turn[TURNS].score;
        result[0] += score[0]+score[1];
        result[1] += score[0]+score[1] == 0;
        for (int n = 1; n <= TURNS; ++n)
            for (int i = 0; i < BOTS; ++i)
                result[2] += film.turn[n].outcome[i] == SHOT;
    }
}

/* Exercise the actual guard order at both ends of an empty goal mouth. */
void check_tracking(void)
{
    static const int shifts[][7] = {
        {0,0,0,1,1,1,1}, {0,0,1,1,1,2,2}, {0,1,1,2,2,3,3}
    };
    Team teams[2] = {tracking_team(0),tracking_team(0)};
    for (int side = 0; side < 2; ++side) {
        for (int i = 0; i < SQUAD; ++i)
            memset(teams[side].bot[i].rule, 0, sizeof teams[side].bot[i].rule);
        teams[side].bot[0].rule[0] = order(ALWAYS, HOME, 0);
    }
    for (int y = 0; y < HEIGHT; ++y) {
        Frame before = {.owner = 1, .scored = -1};
        for (int i = 0; i < BOTS; ++i)
            before.pos[i] = (Point){3+i,HEIGHT/2};
        before.ball = before.pos[1] = (Point){WIDTH/2,y};
        before.pos[0] = (Point){0,HEIGHT/2};
        before.pos[SQUAD] = (Point){WIDTH-1,HEIGHT/2};
        int offset = y - HEIGHT/2;
        int shift = shifts[LAB_POST-1][abs(offset)];
        uint32_t seed = 17;
        for (int n = 1; n <= LAB_POST+1; ++n) {
            Frame next;
            simulate_turn(teams, &before, &next, n, &seed);
            int steps = n < shift ? n : shift;
            int expected = HEIGHT/2 + (offset < 0 ? -steps : steps);
            if (next.pos[0].x != 0 || next.pos[SQUAD].x != WIDTH-1 ||
                next.pos[0].y != expected || next.pos[SQUAD].y != expected) abort();
            before = next;
        }
    }
}
