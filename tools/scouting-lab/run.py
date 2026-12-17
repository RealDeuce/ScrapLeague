"""Compare shot and keeper orders on experimental three- and four-player pitches."""
import argparse
import ctypes
import itertools
import os
from pathlib import Path
import shlex
import shutil
from statistics import mean
import subprocess
import tempfile
from concurrent.futures import ThreadPoolExecutor

HERE = Path(__file__).resolve().parent
SRC = HERE.parents[1] / "src"


DEFAULT_MISS_IN = 12


def build(directory, turns, set_save, small_pitch=False, miss_in=DEFAULT_MISS_IN,
          multiple_keepers=False, source="matches.c", *, wide_goal=False, three_players=False, tracking_goal=None):
    for filename in ("game.h", "game.c"):
        shutil.copy(SRC / filename, directory / filename)
    subprocess.run(["patch", "-s", "-p0", "-i", str(HERE / "engine.patch")],
                   cwd=directory, check=True)
    post = 1 if small_pitch and not wide_goal else 2
    if tracking_goal is not None:
        height = 7 if small_pitch else 13
        if not (1 <= tracking_goal <= height-2 and tracking_goal % 2 == 1):
            raise ValueError("use an odd goal width with room for a shot to miss wide")
        post = tracking_goal // 2
        subprocess.run(["patch", "-s", "-p0", "-i", str(HERE / "tracking.patch")],
                       cwd=directory, check=True)
    library = directory / "matches.so"
    subprocess.run([*shlex.split(os.environ.get("CC", "cc")), "-std=c11", "-O3",
                    "-shared", "-fPIC", f"-DLAB_TURNS={turns}", f"-DLAB_POST={post}",
                    f"-DLAB_SQUAD={3 if small_pitch or three_players else 4}", f"-DLAB_WIDTH={13 if small_pitch else 25}",
                    f"-DLAB_HEIGHT={7 if small_pitch else 13}",
                    f"-DLAB_MULTIPLE_KEEPERS={int(multiple_keepers)}",
                    f"-DLAB_SET_SAVE={int(set_save)}", f"-DLAB_MISS_IN={miss_in}", "-I", str(directory),
                    str(directory / "game.c"), str(HERE / source), "-o", str(library)],
                   check=True)
    return ctypes.CDLL(str(library))


class League:
    def __init__(self, library, workers, fixture="matches"):
        self.matches = getattr(library, fixture)
        self.matches.argtypes = [ctypes.c_int, ctypes.c_int, ctypes.c_uint, ctypes.c_int,
                                 ctypes.POINTER(ctypes.c_int)]
        self.matches.restype = None
        self.workers = workers

    def series(self, args):
        result = (ctypes.c_int * 3)()
        self.matches(*args, result)
        return tuple(result)

    def play(self, pairs, seed, count):
        pairs = list(pairs)
        jobs = ((i, j, seed, count) for i, j in pairs)
        return dict(zip(pairs, self.workers.map(self.series, jobs)))

    def round_robin(self, teams, seed, count):
        table = self.play(itertools.combinations_with_replacement(teams, 2), seed, count)
        for (i, j), (w, d, l) in list(table.items()):
            if i != j:
                table[j, i] = l, d, w
        return table


def win(record):
    return record[0] / sum(record)


def calls(team):
    def by_lane(plan):
        return (2, 2) if plan == 4 else (plan % 2, plan // 2)
    return by_lane(team % 5) + by_lane(team // 5 % 5)


def distance(i, j):
    return sum(a != b for a, b in zip(calls(i), calls(j)))


def experiment(league, count):
    # Mixed shooters are new attacking books only in formations where both
    # attackers shoot. A passing second defender would duplicate an old book.
    teams = list(range(count))
    screen = league.round_robin(teams, 57000000, 40)
    field_rank = sorted(teams, key=lambda i: -mean(win(screen[i, j]) for j in teams))
    finalists = {j: sorted((i for i in teams if i != j),
                           key=lambda i: -win(screen[i, j]))[:6] for j in teams}
    refine = league.play(((i, j) for j in teams for i in finalists[j]), 58000000, 192)
    answer = {j: max(finalists[j], key=lambda i: win(refine[i, j])) for j in teams}
    counters = set(answer.values())
    blind = field_rank[0]
    print(f"Frozen {len(counters)} responses for {len(teams)} targets.", flush=True)
    results = league.play(itertools.product(sorted(counters | {blind}), teams), 59000000, 256)
    exact = league.play(((answer[j], j) for j in teams), 60000000, 2048)
    results.update(exact)
    exact_rates = [win(exact[answer[j], j]) for j in teams]
    print(f"Correct prediction: {100 * mean(exact_rates):.2f}% outright wins; "
          f"{sum(r >= .85 for r in exact_rates)}/{len(teams)} targets reached 85%.")
    print(f"Lowest correct-read win rate: {100 * min(exact_rates):.2f}%. "
          f"Blind field leader: {100 * mean(win(results[blind,j]) for j in teams):.2f}%.")
    quarter = field_rank[:(len(teams) + 3) // 4]
    print(f"Correct prediction against the strongest quarter by screening win rate: "
          f"{100 * mean(exact_rates[j] for j in quarter):.2f}%.")
    for group in range((len(teams) + 24) // 25):
        targets = teams[group * 25:(group + 1) * 25]
        print(f"Target IDs {targets[0]}..{targets[-1]}: "
              f"{100 * mean(exact_rates[j] for j in targets):.2f}%.")
    # Keep formation and single/mixed shooter assignments fixed across errors.
    # Centre/centre cannot have a one-call miss. Use the same eligible targets
    # in every band, and weight each actual opponent equally.
    groups = []
    for j in teams:
        bands = [[i for i in teams if i // 25 == j // 25 and distance(i, j) == k]
                 for k in range(5)]
        if all(bands):
            groups.append((j, bands))
    for k in range(5):
        rate = mean(mean(win(results[answer[i], j]) for i in bands[k]) for j, bands in groups)
        print(f"{k} wrong calls: {100 * rate:.2f}% outright wins ({len(groups)} targets).")
    # Separate single fixtures for mirrors. Each team gets a disjoint seed range.
    jobs = [(j, j, 71000000 + 2048*j, 2048) for j in teams]
    w, d, l = map(sum, zip(*league.workers.map(league.series, jobs)))
    print(f"Identical teams, nominal home W/D/L {w}/{d}/{l}: {100*w/(w+l):.2f}% of decisions.")
    return answer


def add_clock_option(parser):
    parser.add_argument("--turns", choices=(48, 64, 80, 96, 112, 128, 144, 160), type=int)


def add_pitch_options(parser):
    parser.add_argument("--small-pitch", action="store_true", help="13x7 pitch with three robots")
    parser.add_argument("--wide-goal", action="store_true", help="use the five-square goal on either pitch")
    parser.add_argument("--three-players", action="store_true", help="use three robots on either pitch")


def add_accuracy_option(parser):
    parser.add_argument("--miss-in", choices=(0, 4, 6, 12, 24), type=int, default=DEFAULT_MISS_IN,
                        help="one shot in N drifts one row (0 gives the original perfect aim)")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    add_clock_option(parser)
    add_accuracy_option(parser)
    parser.add_argument("--ordinary-saves", action="store_true")
    add_pitch_options(parser)
    field = parser.add_mutually_exclusive_group()
    field.add_argument("--mixed-shooters", action="store_const", const=125, dest="count")
    field.add_argument("--two-way-only", action="store_const", const=25, dest="count")
    parser.set_defaults(count=75)
    parser.add_argument("--workers", type=int, default=6)
    args = parser.parse_args()
    if args.workers < 1:
        parser.error("--workers must be positive")
    with tempfile.TemporaryDirectory(prefix="scrap-scouting-lab-") as tmp:
        if (args.small_pitch or args.three_players) and args.count == 125:
            parser.error("--mixed-shooters requires four robots")
        turns = args.turns or (48 if args.small_pitch else 96)
        library = build(Path(tmp), turns, not args.ordinary_saves, args.small_pitch, args.miss_in,
                        wide_goal=args.wide_goal, three_players=args.three_players)
        probe = library.open_corner_shots
        probe.argtypes = [ctypes.POINTER(ctypes.c_int)]
        probe.restype = None
        shots = (ctypes.c_int * 3)()
        probe(shots)
        expected_each_way = sum(shots) / (2 * args.miss_in) if args.miss_in else 0
        if any(abs(actual - expected_each_way) > expected_each_way * 0.1 for actual in shots[1:]):
            raise RuntimeError("corner-shot accuracy check failed")
        print(f"Open corners: {shots[0]} on target, {shots[1]} one row inside, {shots[2]} wide.")
        with ThreadPoolExecutor(args.workers) as pool:
            experiment(League(library, pool), 25 if args.small_pitch or args.three_players else args.count)


if __name__ == "__main__":
    main()
