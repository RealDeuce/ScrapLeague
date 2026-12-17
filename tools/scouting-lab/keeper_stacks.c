/* Offline tests with the same drives, magnets and four active slots per robot
   as the comparison teams. The extra keepers take over outfield jobs. */
#include "matches.c"

/* Each shape has 25 IDs: five shooting choices inside each of five cover plans.
   Shapes 0..4 are two guards, one striker with all others guarding, a passive
   wall, a wall that chases loose balls, and an all-out attack. */
static Team stack_team(int id)
{
    /* All ordered placements of three stationary guards across the goal mouth.
       Jersey order matters for close passes between teammates on the same line. */
    if (id >= 1200 && id < 1260) {
        int width = 2*LAB_POST + 1;
        int index = id - 1200;
        if (SQUAD != 3 || index >= width*(width-1)*(width-2)) abort();
        Team t = stack_team(1055);
        int rows[2*LAB_POST + 1];
        for (int j = 0; j < width; ++j) rows[j] = j - LAB_POST;
        for (int i = 0; i < SQUAD; ++i) {
            int remaining = width - i;
            int choice = index % remaining;
            index /= remaining;
            t.bot[i].home.y = HEIGHT/2 + rows[choice];
            t.cover[i] = 5;
            rows[choice] = rows[remaining-1];
        }
        if (!valid_team(&t)) abort();
        return t;
    }
    /* 600..749 copy the two corner-carry families one square toward centre.
       750..799 put the designated keeper on one of those inside squares. */
    if (id >= 600 && id < 800) {
        Team t;
        if (id < 750) {
            t = lineup(id - 450);
            t.bot[1].home.y = HEIGHT/2 + (id < 675 ? -1 : 1);
        } else {
            t = lineup((id - 750) % 25);
            t.bot[0].home.y = HEIGHT/2 + (id < 775 ? -1 : 1);
            t.cover[0] = 5;
        }
        if (!valid_team(&t)) abort();
        return t;
    }
    if (id < 1000) return lineup(id);
    int code = id - 1000;
    int attack = code % 5, coverage = code / 5 % 5, shape = code / 25;
    Team t = lineup(attack);
    if (shape == 4) {
        /* Even the Tracks/Clamp leaves the goal to pursue and shoot. */
        for (int i = 0; i < SQUAD; ++i) {
            Robot *r = &t.bot[i];
            r->home = (Point){WIDTH/2-1, (i+1)*HEIGHT/(SQUAD+1)};
            memset(r->rule, 0, sizeof r->rule);
            r->rule[0] = order(CARRY, ATTACK | AVOID_SCRAP, 0);
            r->rule[1] = order(FRIEND, RUN_AHEAD, 0);
            r->rule[2] = order(ALWAYS, CHASE, 0);
        }
        if (!valid_team(&t)) abort();
        return t;
    }
    /* Stationary split, centre plus a post, near/far, and reversed split. */
    static const int posts[5][3] = {
        {0,3,4}, {4,0,3}, {4,3,0}, {2,1,4}, {3,0,4}
    };
    int keeper_count = shape == 0 ? 2 : shape == 1 ? SQUAD-1 : SQUAD;
    const int priority[] = {0,2,3,1}; /* Preserve the Wheels/Coil striker last. */
    for (int k = 0; k < keeper_count; ++k) {
        int i = k == SQUAD-1 ? 1 : priority[k];
        Robot *r = &t.bot[i];
        int mid = HEIGHT/2;
        int rows[] = {mid,mid-LAB_POST,mid+LAB_POST,mid+1};
        r->home = (Point){0, rows[k]};
        t.cover[i] = k == 3 ? 5 : posts[coverage][k];
        memset(r->rule,0,sizeof r->rule);
        r->rule[0] = order(CARRY,PASS,0);
        r->rule[1] = order(FOE,HOME,0);
        r->rule[2] = order(ALWAYS,HOME,0);
    }
    if (shape == 3) {
        /* One keeper holds the middle, the rest guard their kickoff squares
           and break for loose balls close enough to collect and shoot. */
        for (int i = 0; i < SQUAD; ++i) {
            t.cover[i] = 5;
            t.bot[i].rule[0] = order(CARRY,ATTACK | AVOID_SCRAP,0);
            t.bot[i].rule[2] = order(LOOSE,CHASE,3);
            t.bot[i].rule[3] = order(ALWAYS,HOME,0);
        }
    }
    if (!valid_team(&t)) abort();
    return t;
}

void stack_matches(int a, int b, uint32_t first, int count, int out[4])
{
    Team teams[2][2] = {{stack_team(a),stack_team(b)},{stack_team(b),stack_team(a)}};
    memset(out,0,4*sizeof(int));
    for (int k = 0; k < count; ++k) {
        uint32_t seed = (first + (uint32_t)k) * UINT32_C(2654435761);
        for (int leg = 0; leg < 2; ++leg) {
            int end = starting_end(seed) ^ leg;
            Replay film;
            simulate(teams[end],seed,&film);
            int gf = film.turn[TURNS].score[end], ga = film.turn[TURNS].score[1-end];
            ++out[gf > ga ? 0 : gf == ga ? 1 : 2];
            out[3] += gf == 0 && ga == 0;
        }
    }
}

/* Diagnose clock-killing after a save against an ordinary near-post shooter.
   Count consecutive completed passes between teammates on their own goal line. */
int long_passing_runs(int count)
{
    Team teams[2] = {stack_team(1055), lineup(2)};
    int matches = 0;
    for (int i = 1; i <= count; ++i) {
        Replay film;
        simulate(teams, (uint32_t)i * UINT32_C(2654435761), &film);
        int run = 0;
        for (int turn = 1; turn <= TURNS; ++turn) {
            const Frame *before = &film.turn[turn-1], *after = &film.turn[turn];
            int from = before->owner, to = after->owner;
            if (before->scored < 0 && from >= 0 && from < SQUAD && before->pos[from].x == 0 &&
                after->outcome[from] == PASSED && to >= 0 && to < SQUAD && after->pos[to].x == 0)
                ++run;
            else
                run = 0;
            if (run >= TURNS/2) {
                ++matches;
                break;
            }
        }
    }
    return matches;
}
