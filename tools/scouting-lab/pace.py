"""Compare match clocks for three-player teams with a five-square goal."""
from concurrent.futures import ThreadPoolExecutor
import ctypes
import itertools
from pathlib import Path
import tempfile

from run import build


def measure(small, turns, pool):
    with tempfile.TemporaryDirectory(prefix="scrap-pace-") as directory:
        lib = build(Path(directory), turns, True, small, wide_goal=True,
                    three_players=True, source="pace.c")
        sample = lib.pace_sample
        sample.argtypes = [ctypes.c_int, ctypes.c_int, ctypes.c_uint, ctypes.c_int,
                           ctypes.POINTER(ctypes.c_int)]
        sample.restype = None
        clocks = range(80, turns+1, 16)
        seeds = 64
        teams = range(25)

        def play(pair):
            a, b = pair
            first = 110000000 + seeds * (a * len(teams) + b)
            result = (ctypes.c_int * (len(clocks) * 5))()
            sample(a, b, first, seeds, result)
            return tuple(result)

        records = pool.map(play, itertools.product(teams, repeat=2))
        totals = list(map(sum, zip(*records)))
        fixtures = seeds * len(teams)**2
        for i, clock in enumerate(clocks):
            shots, goals, scoreless, first, with_shot = totals[5*i:5*i+5]
            print(f"{'13x7' if small else '25x13'} {clock:3} {shots/fixtures:.3f} "
                  f"{goals/fixtures:.3f} {100*scoreless/fixtures:.2f}% "
                  f"{first/with_shot:.1f} {100*with_shot/fixtures:.2f}%")


if __name__ == "__main__":
    print("pitch turns shots/game goals/game scoreless first-shot-turn games-with-shot")
    with ThreadPoolExecutor(4) as pool:
        measure(True, 80, pool)
        measure(False, 160, pool)
