"""Probe risk from carrying over the goal line and compare the best formations."""
import argparse
import itertools
from pathlib import Path
from statistics import mean
import tempfile
from concurrent.futures import ThreadPoolExecutor

from run import League, add_accuracy_option, build, win


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    add_accuracy_option(parser)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="scrap-scout-challenges-") as tmp, ThreadPoolExecutor(6) as pool:
        league = League(build(Path(tmp), 96, True, miss_in=args.miss_in), pool)
        teams = list(range(75))
        panel = [0, 3, 6, 12, 19, 24]
        opponents = [shape*25+j for shape in range(3) for j in panel]
        table = league.play(itertools.product(teams, opponents), 86000000, 96)
        def rate(i):
            return mean(win(table[i,j]) for j in opponents)
        champions = [max(teams[25*s:25*(s+1)], key=rate) for s in range(3)]
        games = league.round_robin(champions, 87000000, 4096)
        for a,b in itertools.combinations(champions, 2):
            w,d,l = games[a,b]
            print(f"Finalists {a} vs {b}: {w}/{d}/{l} W/D/L, {100*w/(w+l):.1f}% of decisions")
        # The striker runs up the upper or lower post's row. Vary keeper cover
        # and give the team one, two, or no additional shooting forwards.
        carriers = [base + 25*shape + 5*cover for base in (150,225)
                    for shape in range(3) for cover in range(5)]
        table = league.play(itertools.product(teams, carriers), 88000000, 64)
        answers = {j:max(teams, key=lambda i: win(table[i,j])) for j in carriers}
        exact = league.play(((i,j) for j,i in answers.items()), 89000000, 1024)
        rates = [win(exact[answers[j],j]) for j in carriers]
        print(f"Against 30 carry-over orders, correct read won {100*mean(rates):.2f}% outright; "
              f"{sum(r>=.85 for r in rates)} of 30 reached 85%, lowest {100*min(rates):.2f}%.")

        # Same 25 split-shooter opponents. A second guard instruction can
        # cover the fourth player's preferred post, costing a loose-ball slot.
        targets = list(range(100, 125))
        fields = (teams, [i+300 for i in teams])
        screen = league.play(itertools.product(fields[0]+fields[1], targets), 92000000, 40)
        finalists = {j: [i for field in fields for i in
                         sorted(field, key=lambda i: -win(screen[i,j]))[:5]] for j in targets}
        refine = league.play(((i,j) for j in targets for i in finalists[j]), 93000000, 192)
        for label, field in zip(("one guard slot", "two guard slots"), fields):
            picks = {j: max((i for i in finalists[j] if i in field),
                            key=lambda i: win(refine[i,j])) for j in targets}
            held = league.play(((i,j) for j,i in picks.items()), 94000000, 2048)
            rates = [win(held[i,j]) for j,i in picks.items()]
            print(f"Against split shooters with {label}: {100*mean(rates):.2f}% outright; "
                  f"{sum(r >= .85 for r in rates)} of 25 reached 85%, lowest {100*min(rates):.2f}%.")


if __name__ == "__main__":
    main()
