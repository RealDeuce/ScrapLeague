/* Independent choices of keeper cover, finishing target, buildup and defence. */
#include "matches.c"

static Team outfield_team(int id)
{
    const int posts[] = {2,1,4}; /* near, far, centre */
    int defence = id % 2, attack = id / 2 % 3;
    int aim = posts[id / 6 % 3], cover = posts[id / 18];
    Team t = lineup(5*cover + aim);
    Robot *striker = &t.bot[1], *support = &t.bot[2];
    memset(striker->rule, 0, sizeof striker->rule);
    int slot = 0;
    if (attack == 1)
        striker->rule[slot++] = order(READ_TACKLED, PASS, 0);
    striker->rule[slot++] = order(CARRY, attack == 2 ? PASS : ATTACK | AVOID_SCRAP, 0);
    striker->rule[slot++] = order(FRIEND, RUN_AHEAD, 0);
    striker->rule[slot] = order(ALWAYS, CHASE, 0);

    support->rule[0] = order(CARRY, attack == 0 ? PASS : ATTACK | AVOID_SCRAP, 0);
    support->rule[1] = order(FOE, defence == 0 ? CHASE : CUT_PASS, 0);
    support->rule[2] = order(LOOSE, CHASE, 4);
    support->rule[3] = attack == 0 ? order(ALWAYS, HOME, 0) : order(FRIEND, RUN_AHEAD, 0);
    if (!valid_team(&t)) abort();
    return t;
}

void outfield_matches(int a, int b, unsigned first, int count, int result[3])
{
    Team home = outfield_team(a), away = outfield_team(b);
    play_matches(&home, &away, a == b, first, count, result);
}

/* Three shot preferences and two carry routes compete in the same field.
   The outfield defender either presses or guards a channel six squares out. */
static Team channel_team(int id)
{
    const int posts[] = {2,1,4};
    int cover = id / 15, attack = id / 3 % 5, defence = id % 3;
    Team t = lineup(5*(cover < 3 ? posts[cover] : 4) + (attack < 3 ? posts[attack] : 4));
    if (cover >= 3) {
        t.bot[0].home.y = HEIGHT/2 + (cover == 3 ? -1 : 1);
        t.cover[0] = 5; /* Hold own assigned square. */
    }
    if (attack >= 3) {
        t.bot[1].home.y = HEIGHT/2 + (attack == 3 ? -1 : 1);
        t.bot[1].rule[0] = order(CARRY, RUN_AHEAD | AVOID_SCRAP, 0);
    }
    Robot *defender = &t.bot[2];
    if (defence > 0)
        defender->home = (Point){WIDTH/4, HEIGHT/2 + (defence == 1 ? -1 : 1)};
    defender->rule[1] = order(FOE, CHASE, defence == 0 ? 0 : 2);
    defender->rule[2] = order(LOOSE, CHASE, 2);
    if (!valid_team(&t)) abort();
    return t;
}

void channel_matches(int a, int b, unsigned first, int count, int result[3])
{
    Team home = channel_team(a), away = channel_team(b);
    play_matches(&home, &away, a == b, first, count, result);
}

/* Count times the shooting team's outfield defender strips the opposing
   striker, using the same seeds and both ends as the fixed-keeper series. */
int channel_tackles(int shooter, int runner, unsigned first, int count)
{
    Team a = channel_team(shooter), b = channel_team(runner);
    Team teams[2][2] = {{a,b},{b,a}};
    int tackles = 0;
    for (int n = 0; n < count; ++n) {
        uint32_t seed = (first + (uint32_t)n) * UINT32_C(2654435761);
        for (int end = 0; end < 2; ++end) {
            Replay film;
            simulate(teams[end], seed, &film);
            int defender = end*SQUAD+2, carrier = (1-end)*SQUAD+1;
            for (int turn = 1; turn <= TURNS; ++turn) {
                const Frame *before = &film.turn[turn-1];
                if (before->scored < 0 && before->owner == carrier &&
                    film.turn[turn].outcome[defender] == WON_TACKLE)
                    ++tackles;
            }
        }
    }
    return tackles;
}
