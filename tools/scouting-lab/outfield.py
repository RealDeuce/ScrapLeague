"""Measure how much each part of an opponent's game is worth scouting."""
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor
import ctypes
import itertools
from pathlib import Path
from statistics import mean
import tempfile

from run import League, build, win


def parts(team):
    return team // 18, team // 6 % 3, team // 2 % 3, team % 2


def report(league, teams, describe, views):
    screen = league.round_robin(teams, 120000000, 40)
    shortlists = {}
    for name, visible in views.items():
        groups = defaultdict(list)
        for team in teams:
            groups[tuple(describe(team)[i] for i in visible)].append(team)
        for group, opponents in groups.items():
            def average(response):
                return mean(win(screen[response, t]) for t in opponents)
            picks = sorted(teams, key=average, reverse=True)[:4]
            shortlists[name, group] = opponents, picks

    jobs = {(i, j) for opponents, picks in shortlists.values()
            for i in picks for j in opponents}
    refine = league.play(sorted(jobs), 121000000, 128)
    policies = defaultdict(dict)
    for (name, group), (opponents, picks) in shortlists.items():
        chosen = max(picks, key=lambda i: mean(win(refine[i, j]) for j in opponents))
        policies[name].update(dict.fromkeys(opponents, chosen))
    jobs = {(i, j) for policy in policies.values() for j, i in policy.items()}
    held = league.play(sorted(jobs), 122000000, 512)
    for name, policy in policies.items():
        records = [held[i, j] for j, i in policy.items()]
        print(f"{name:25} W {100*mean(map(win, records)):.2f}% "
              f"D {100*mean(r[1]/sum(r) for r in records):.2f}% "
              f"responses {len(set(policy.values()))}")


def channel_report(lib, pool):
    league = League(lib, pool, "channel_matches")
    def describe(team):
        return team // 15, team // 3 % 5, team % 3

    print("75 plans with independent keeper, striker and outfield defender orders")
    report(league, range(75), describe,
           {"blind": (), "keeper": (0,), "striker": (1,), "defender": (2,),
            "striker and defender": (1, 2), "keeper and striker": (0, 1),
            "full": (0, 1, 2)})

    confirm_channels(lib, league)


def confirm_channels(lib, league):
    # Every keeper holds centre. The shooting team always aims near; both
    # runners face the same keeper and have the same upper-channel defender.
    shooters = (31, 32)  # Near shot, upper or lower defensive channel
    runners = (40, 43)   # Upper or lower carry, upper defensive channel
    series = league.play(itertools.product(shooters, runners), 126000000, 2048)
    tackles = lib.channel_tackles
    tackles.argtypes = [ctypes.c_int, ctypes.c_int, ctypes.c_uint, ctypes.c_int]
    tackles.restype = ctypes.c_int
    for (i, j), record in series.items():
        per_game = tackles(i, j, 126000000, 2048) / sum(record)
        print(f"Shooter {i} vs runner {j}: {record}, {100*win(record):.2f}% shooting-team wins, "
              f"{per_game:.2f} takeaways/game by outfield defender")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="scrap-outfield-") as directory, ThreadPoolExecutor(9) as pool:
        lib = build(Path(directory), 144, True, three_players=True, source="outfield.c")
        print("Original 25 post plans")
        report(League(lib, pool), range(25), lambda t: divmod(t, 5),
               {"blind": (), "keeper": (0,), "finish": (1,), "full": (0, 1)})
        print("54 plans with independent outfield orders")
        league = League(lib, pool, "outfield_matches")
        report(league, range(54), parts,
               {"blind": (), "keeper": (0,), "buildup and defence": (2, 3),
                "outfield including finish": (1, 2, 3), "keeper and finish": (0, 1),
                "full": (0, 1, 2, 3)})
        channel_report(lib, pool)
