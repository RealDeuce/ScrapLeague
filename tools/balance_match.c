/* Small FFI adapter for balance.py. Both sides use the actual rookie engine. */
#include "game.h"
#include <string.h>

_Static_assert(sizeof(Rule) == 5 && SQUAD == 3 && BASE_SLOTS == 4,
               "Update the Python playbook encoding for this lineup format");

typedef struct {
    int wins, draws, losses, goals, against;
    int paired_margin_sq; /* Sum of squared two-leg (wins minus losses). */
} Results;

int balance_ruleset(void)
{
    return RULESET;
}

static bool starting_orders(Team *team, const uint8_t *orders)
{
    *team = starter(false);
    for (int i = 0; i < SQUAD; ++i) {
        memcpy(team->bot[i].rule, orders, BASE_SLOTS * sizeof(Rule));
        orders += BASE_SLOTS * sizeof(Rule);
    }
    return valid_team(team);
}

int compare_orders(const uint8_t *left, const uint8_t *right, uint32_t first, int pairs, Results *out)
{
    Team a, b;
    if (!starting_orders(&a,left) || !starting_orders(&b,right)) return 0;
    Team sides[2][2] = {{a,b},{b,a}};
    *out = (Results){0};
    for (int i = 0; i < pairs; ++i) {
        /* An odd multiplier gives each 32-bit seed index a distinct seed. */
        uint32_t seed = (first + (uint32_t)i) * UINT32_C(2654435761);
        int margin = 0;
        for (int leg = 0; leg < 2; ++leg) {
            Replay replay;
            simulate(sides[leg],seed,&replay);
            const int *score = replay.turn[TURNS].score;
            int gf = score[leg], ga = score[1-leg];
            out->wins += gf > ga;
            out->draws += gf == ga;
            out->losses += gf < ga;
            out->goals += gf;
            out->against += ga;
            margin += (gf > ga) - (gf < ga);
        }
        out->paired_margin_sq += margin * margin;
    }
    return 1;
}
