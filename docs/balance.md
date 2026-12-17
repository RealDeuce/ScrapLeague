# Rookie playbook balance

## Scouting benchmark

The ruleset 8 benchmark uses three untrained robots per side, a 25×13 pitch, a five-square goal, and 144 turns. The field contains 40 playbooks with different striker and defender orders. Every keeper tracks the ball across the goal, so the advantage from scouting comes from reading the outfield.

| Measure | Five-square goal |
| --- | ---: |
| Outright wins using one playbook against the whole field | 75.9% |
| Outright wins choosing a counter for each opponent’s known orders | 91.7% |
| Distinct counters selected across the 40 opponents | 10 |
| Goals per game | 4.05 |
| Games ending 0–0 | 3.5% |

The lab selects counters on one set of seeds and scores them on 512 fresh seeds per matchup, playing both ends. Draws stay in the denominator. The 15.8 percentage-point gain measures the value of knowing the opponent’s orders. How accurately a coach can infer them from public film is a separate playtest question.

## Matchups worth checking

- **Packed goal.** A three-robot wall held the narrower field of 15 playbooks to scoreless draws in 82% of games. A striker ordered to carry to the exposed upper post beat that wall in 99.98% of games on fresh seeds. Keep wide carries in the test field so a counter like this can surface.
- **Scoreless games.** In the 40-playbook field, matches between two top-half teams ended 0–0 in 0.14% of games. For two bottom-half teams the rate was 10.26%. Rank teams by league points per game when checking whether strong opponents can consistently shut each other out.
- **Mirror matches.** Check the nominal home team’s share of decisive games separately. Playing every seed from both ends can hide a starting-side advantage in the combined results.

## Running the checks

From the repository root, run the five-square scouting and packed-goal trials with Python 3, a local C compiler, and `patch`:

```sh
python3 tools/scouting-lab/tracking.py --width 5
```

To check variety across schedules using the live engine, run the fixed rookie field below. The verifier looks for at least five distinct outright schedule winners and checks that every candidate loses more games than it wins against its nominated counter. Use `show` to inspect a numbered playbook in workshop order.

```sh
python3 tools/balance.py verify
python3 tools/balance.py show 149
```
