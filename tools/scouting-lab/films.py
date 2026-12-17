"""Can a scout identify useful counters from eight public films?"""
import ctypes
import argparse
import itertools
from pathlib import Path
import random
from statistics import mean
import tempfile
from concurrent.futures import ThreadPoolExecutor

from run import League, add_accuracy_option, build, calls, win


def inferred(votes, plans):
    # Shuffle candidate order outside the function to break ties without
    # systematically favouring one post or consulting the true playbook.
    return max(plans, key=lambda i: sum(votes[3*k+choice] for k, choice in enumerate(calls(i))))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    add_accuracy_option(parser)
    args = parser.parse_args()
    ids = list(range(25))
    with tempfile.TemporaryDirectory(prefix="scrap-scout-films-") as tmp, ThreadPoolExecutor(6) as pool:
        lib = build(Path(tmp), 96, True, miss_in=args.miss_in)
        league = League(lib, pool)
        train = league.round_robin(ids, 81000000, 192)
        counter = {j: max((i for i in ids if i != j), key=lambda i: win(train[i,j])) for j in ids}
        blind = max(ids, key=lambda i: mean(win(train[i,j]) for j in ids))
        confirm = league.play(itertools.product(sorted(set(counter.values()) | {blind}), ids),
                              82000000, 1024)
        film = lib.film_votes
        film.argtypes = [ctypes.c_int, ctypes.c_int, ctypes.c_uint, ctypes.POINTER(ctypes.c_int)]
        film.restype = None
        def observation(args):
            v = (ctypes.c_int * 12)()
            film(*args, v)
            return list(v)
        rng = random.Random(44039)
        scores = {k: [] for k in (1, 3, 8)}
        correct = {k: 0 for k in scores}
        for j in ids:
            for trial in range(100):
                opponents = [rng.choice(ids) for _ in range(8)]
                start = 83000000 + (j * 100 + trial) * 8
                obs = pool.map(observation, [(j, other, start+k) for k, other in enumerate(opponents)])
                votes = [0] * 12
                plans = ids.copy()
                rng.shuffle(plans)
                for k, fresh in enumerate(obs, 1):
                    votes = [a+b for a,b in zip(votes, fresh)]
                    if k in scores:
                        guess = inferred(votes, plans)
                        correct[k] += guess == j
                        scores[k].append(win(confirm[counter[guess],j]))
        print(f"Blind best {100*mean(win(confirm[blind,j]) for j in ids):.2f}% outright wins")
        for k in scores:
            unit = "film" if k == 1 else "films"
            print(f"{k} {unit}: {100*correct[k]/len(scores[k]):.2f}% exact identification, "
                  f"{100*mean(scores[k]):.2f}% outright wins")
        print(f"Known plan {100*mean(win(confirm[counter[j],j]) for j in ids):.2f}% outright wins")


if __name__ == "__main__":
    main()
