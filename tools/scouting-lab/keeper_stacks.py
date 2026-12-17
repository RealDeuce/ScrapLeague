"""Test whether packing the goal can win a league or reliably force draws."""
import argparse
import ctypes
import itertools
from pathlib import Path
from statistics import mean
import tempfile
from concurrent.futures import ThreadPoolExecutor

from run import add_clock_option, add_pitch_options, build


def league_points(record):
    wins, draws, losses, _ = record
    return (3*wins + draws) / (wins + draws + losses)


def experiment(small, multiple, three_players, wide_goal, inside_carries, turns=None):
    squad = 3 if small or three_players else 4
    with tempfile.TemporaryDirectory(prefix="scrap-keepers-") as directory, ThreadPoolExecutor(8) as pool:
        lib = build(Path(directory), turns or (80 if small else 96), True, small,
                    multiple_keepers=multiple, source="keeper_stacks.c",
                    three_players=three_players, wide_goal=wide_goal)
        match = lib.stack_matches
        match.argtypes = [ctypes.c_int, ctypes.c_int, ctypes.c_uint, ctypes.c_int,
                          ctypes.POINTER(ctypes.c_int)]
        match.restype = None

        def play(job):
            result = (ctypes.c_int * 4)()
            match(*job, result)
            return tuple(result)

        def table(pairs, first, count):
            pairs = list(pairs)
            jobs = ((i, j, first, count) for i, j in pairs)
            return dict(zip(pairs, pool.map(play, jobs)))

        normal = list(range(25 if squad == 3 else 75))
        panel = [i for i in normal if i % 25 in (0, 3, 6, 12, 14, 19, 24)]
        groups = {
            "two keepers": list(range(1000, 1025)),
            "all guard": list(range(1050, 1075, 5)),
            "all break for loose balls": list(range(1075, 1080)),
            "all attack": list(range(1100, 1105)),
        }
        if squad == 4:
            groups["three keepers and striker"] = list(range(1025, 1050))
        if squad == 3:
            placements = 60 if wide_goal or not small else 6
            groups["park on any three squares"] = list(range(1200, 1200 + placements))
        if inside_carries:
            groups["inside carry"] = [base + 5*cover for base in (600, 675) for cover in range(5)]
        teams = normal + [i for group in groups.values() for i in group]
        screen = table(itertools.product(teams, panel), 104000000, 64)
        def points(i):
            return mean(league_points(screen[i, j]) for j in panel)

        def blank(i):
            return sum(screen[i, j][3] for j in panel)

        leaders = {"ordinary": max(normal, key=points)}
        for key, group in groups.items():
            leaders[key] = max(group, key=points)
            leaders[key+" / most scoreless"] = max(group, key=blank)
        finalists = sorted(set(leaders.values()))
        # Also find the hardest shooting or carry-over reply to every finalist, with new seeds.
        carriers = [base + shape*25 + cover*5 for base in (150, 225)
                    for shape in range(1 if squad == 3 else 3) for cover in range(5)]
        replies = normal + carriers + groups["all attack"]
        if inside_carries:
            replies += groups["inside carry"]
            replies += [base + shot for base in (750, 775) for shot in range(5)]
        response = table(itertools.product(finalists,replies), 105000000, 128)
        counters = {i: max(replies, key=lambda j: response[i, j][2]) for i in finalists}
        hold = table(itertools.product(finalists,panel), 106000000, 512)
        harder = table(counters.items(), 107000000, 2048)
        print("team, ID, points/game, wins%, draws%, 0-0%, losses%, counter, counter W/D/L%")
        for name, i in leaders.items():
            record = tuple(map(sum, zip(*(hold[i, j] for j in panel))))
            wins, draws, losses, scoreless = record
            pct = 100 / (wins + draws + losses)
            j = counters[i]
            lost, tied, won, _ = harder[i, j]  # counter's perspective
            counter_pct = 100 / (won + tied + lost)
            print(f"{name:36} {i:4} {league_points(record):.3f} {wins*pct:.1f} {draws*pct:.1f}"
                  f" {scoreless*pct:.1f} {losses*pct:.1f} {j}"
                  f" {won*counter_pct:.1f}/{tied*counter_pct:.1f}/{lost*counter_pct:.1f}")
        lib.long_passing_runs.argtypes = [ctypes.c_int]
        lib.long_passing_runs.restype = ctypes.c_int
        print("Goal-line pass streak of at least half the match vs team 2:",
              lib.long_passing_runs(512), "of 512")
        print("Parked mirror W/D/L and 0-0 count:", play((1055,1055,108000000,512)))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    add_pitch_options(parser)
    add_clock_option(parser)
    parser.add_argument("--multiple-keepers", action="store_true",
                        help="give every stationary goal-line guard the automatic set save")
    parser.add_argument("--inside-carries", action="store_true",
                        help="try carrying and guarding one square inside the posts of a five-square goal")
    args = parser.parse_args()
    if args.inside_carries and args.small_pitch and not args.wide_goal:
        parser.error("--inside-carries requires a five-square goal")
    experiment(args.small_pitch, args.multiple_keepers, args.three_players, args.wide_goal, args.inside_carries, args.turns)
