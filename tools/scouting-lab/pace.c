/* Count both teams' shots and goals at 16-turn intervals from turn 80.
   The match engine uses the clock only to end a fixture. */
#include "matches.c"

void pace_sample(int a, int b, uint32_t first, int count, int *totals)
{
    Team teams[2] = {lineup(a), lineup(b)};
    for (int i = 0; i < count; ++i) {
        Replay film;
        simulate(teams, (first + (uint32_t)i) * UINT32_C(2654435761), &film);
        int shots = 0, first_shot = 0;
        for (int n = 1; n <= TURNS; ++n) {
            const Frame *frame = &film.turn[n];
            for (int k = 0; k < BOTS; ++k) {
                if (frame->outcome[k] == SHOT) {
                    ++shots;
                    if (!first_shot) first_shot = n;
                }
            }
            if (n < 80 || (n-80) % 16 != 0) continue;
            int *row = totals + ((n-80)/16)*5;
            int goals = frame->score[0] + frame->score[1];
            row[0] += shots;
            row[1] += goals;
            row[2] += goals == 0;
            row[3] += first_shot;
            row[4] += first_shot > 0;
        }
    }
}
