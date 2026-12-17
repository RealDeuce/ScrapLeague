"""Compare proportional keeper tracking across different goal widths on 25x13."""
import argparse
import ctypes
from concurrent.futures import ThreadPoolExecutor
import itertools
from pathlib import Path
from statistics import mean
import tempfile

from outfield import report
from run import DEFAULT_MISS_IN, build, League, win


def roles(team):
    if team < 100:
        return divmod(team, 3)
    attack, extra_lane = divmod(team-200, 4)
    return attack, extra_lane+3


def compare_field(lib, pool, teams):
    league = League(lib, pool, "tracking_matches")
    report(league, teams, roles,
           {"blind": (), "striker": (0,), "defender": (1,), "full": (0, 1)})
    pace = League(lib, pool, "tracking_pace")
    seeds = 128 if len(teams) <= 18 else 32
    sample = pace.play(itertools.product(teams, repeat=2), 133000000, seeds)
    goals, scoreless, shots = map(sum, zip(*sample.values()))
    games = len(sample)*seeds
    print(f"Goals {goals/games:.3f}, scoreless {100*scoreless/games:.2f}%, shots {shots/games:.3f}")


def all_lanes(width):
    attacks = [0, 1, 2, 3, 4, 9]
    if width >= 5:
        attacks.extend((5, 6))
    if width == 7:
        attacks.extend((7, 8))
    regular = [3*a+d for a in attacks for d in range(3)]
    wider_guards = [200+4*a+d for a in attacks for d in range(width-3)]
    return regular + wider_guards


def trial(width, directory, pool):
    lib = build(directory, 144, True, three_players=True, tracking_goal=width, source="tracking.c")
    lib.check_tracking.argtypes = []
    lib.check_tracking.restype = None
    lib.check_tracking()
    shots = (ctypes.c_int * 3)()
    lib.open_corner_shots.argtypes = [ctypes.POINTER(ctypes.c_int)]
    lib.open_corner_shots.restype = None
    lib.open_corner_shots(shots)
    expected = sum(shots)/(2*DEFAULT_MISS_IN)
    if not shots[0] or any(abs(n-expected) > expected*0.1 for n in shots[1:]):
        raise RuntimeError("expected hits, inside misses and wide misses at the open corner")
    league = League(lib, pool, "tracking_matches")
    teams = range(15)
    print(f"Goal width {width}")
    compare_field(lib, pool, teams)
    print("Allow all carry lanes and matching outfield guards")
    compare_field(lib, pool, all_lanes(width))

    # Keep a striker or pack the mouth with two teammates plus the keeper.
    middle = width//2
    groups = {"two keepers and striker": [100+a*width+middle for a in range(width) if a != middle],
              "parked three": [100+a*width+b for a, b in itertools.permutations(range(width), 2)
                               if a != middle and b != middle]}
    for name, candidates in groups.items():
        screen = league.play(itertools.product(candidates, teams), 134000000, 24)
        def points(i):
            return mean((3*w+d)/(w+d+l) for w,d,l in (screen[i,j] for j in teams))
        chosen = max(candidates, key=points)
        field = league.play(((chosen,j) for j in teams), 135000000, 512)
        wins, draws, losses = map(sum, zip(*field.values()))
        replies = league.play(((j,chosen) for j in all_lanes(width)), 136000000, 128)
        best = max(replies, key=lambda key: win(replies[key]))
        counter = league.series((*best, 137000000, 2048))
        print(f"{name}: team {chosen}, W/D/L {wins}/{draws}/{losses}, counter {best[0]} "
              f"wins {100*win(counter):.2f}%")
    mirrors = [league.series((i,i,138000000+i*1024,1024)) for i in teams]
    w,d,l = map(sum, zip(*mirrors))
    print(f"Mirrors W/D/L {w}/{d}/{l}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--width", choices=(3,5,7), type=int, nargs="+", default=(3,5,7))
    args = parser.parse_args()
    with ThreadPoolExecutor(5) as pool:
        for width in args.width:
            with tempfile.TemporaryDirectory(prefix="scrap-tracking-") as path:
                trial(width, Path(path), pool)
