# Rookie playbook balance

## Coaching and playtest goals

A daily session should fit one scrimmage and about three film reviews into 15–30 minutes. Over two weeks, watch whether a coach can spot a mistake in a loss, trace it to a particular order, and test a correction in a scrimmage. On day fourteen, does the coach still want to try a different playbook?

The longer-term goal is at least six months of daily play. New coaches start with the full parts budget. Track whether scouting, countering several styles of play, training and replacing veterans keep established coaches interested while a newcomer can still compete.

The central balance goal is to reward accurate scouting. Many tactically distinct playbooks should each be the best answer to a recognizable opponent. A coach who correctly predicts that opponent’s orders and prepares the counter should win almost every game. A near miss should retain part of that advantage, with the expected win rate falling as the predicted and actual plays diverge. Judge similarity by what the robots do in the same game situations. With identical equipment, positions and orders, either side should be equally likely to win. Count draws separately when judging how often a counter delivers an outright win. Scouting should reward watching how the striker advances the ball and where the outfield defender challenges it. Two opponents with identical keeper orders should still call for different counters.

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
