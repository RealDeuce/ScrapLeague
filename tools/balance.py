"""Search rookie playbooks or replay the published balance benchmark.

Run with Python 3 and a local C compiler. No database or BBS session is used.
"""
import argparse
import ctypes
import itertools
import json
import os
import shlex
import random
import statistics
import subprocess
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
SRC = HERE.parent / "src"
CONDS = "Empty Carry Loose Ally Enemy Always Block Tackle Pressure PassRead MoveRead PlayRead".split()
ACTS = "Chase Drive Pass Drop Guard Go Run Cut".split()
RULE_BYTES = 5
ROBOT_BYTES = 4 * RULE_BYTES


def rule(condition, action, radius=0, avoid=False, target=(0, 0)):
    return bytes([CONDS.index(condition), ACTS.index(action) | (128 if avoid else 0), radius, *target])


def role(*rules):
    return b"".join(rules).ljust(ROBOT_BYTES, b"\0")


def line(carry="Drive", loose="Chase", enemy="Chase", support="Run",
         loose_radius=0, enemy_radius=0, avoid=False):
    return role(rule("Carry", carry), rule("Loose", loose, loose_radius, avoid),
                rule("Enemy", enemy, enemy_radius), rule("Ally", support))


def seeds():
    keeper = role(rule("Carry", "Pass"), rule("Loose", "Chase", 4),
                  rule("Enemy", "Chase", 3), rule("Always", "Guard"))
    press = line()
    runner = line(support="Drive")
    screen = line(enemy="Cut", support="Drive")
    outlet = line(carry="Pass", support="Run")
    sweeper = line(enemy="Chase", enemy_radius=4, support="Guard")
    reader = role(rule("PassRead", "Cut"), rule("Carry", "Drive"),
                  rule("Loose", "Chase"), rule("Always", "Chase"))
    give_go = role(rule("Tackle", "Pass"), rule("Carry", "Drive"),
                   rule("Loose", "Chase"), rule("Always", "Run"))
    crash = role(rule("Loose", "Chase"), rule("Enemy", "Chase"), rule("Always", "Drive"))
    poacher = role(rule("Carry", "Drive"), rule("Loose", "Chase", 3), rule("Always", "Drive"))
    chase = role(rule("Carry", "Drive"), rule("Always", "Chase"))
    return [keeper + press + press, chase * 3, crash * 3, sweeper + runner + screen,
            press + screen + poacher, outlet + runner + runner, keeper + give_go + reader,
            reader + press + screen, sweeper + outlet + poacher, crash + poacher + chase,
            line(avoid=True) * 3, line(enemy="Guard") * 3, role(rule("Always", "Drive")) * 3]


def random_rule(rng):
    c = rng.choice(CONDS)
    if c == "Empty":
        return bytes(RULE_BYTES)
    action = rng.choice(["Chase", "Cut"] if c in CONDS[9:] else ACTS)
    target = (rng.randrange(13), rng.randrange(7)) if action == "Go" else (0, 0)
    return rule(c, action, rng.choice([0, 0, 0, 1, 2, 3, 4, 6, 9]),
                action in ("Chase", "Drive", "Guard", "Run", "Cut") and rng.randrange(5) == 0, target)


def mutate(team, donors, rng):
    slots = [team[i:i + RULE_BYTES] for i in range(0, len(team), RULE_BYTES)]
    for _ in range(rng.choice([1, 1, 2, 2, 3, 4])):
        i = rng.randrange(12)
        j = rng.randrange(4) + (i // 4) * 4
        k = rng.randrange(8)
        if k < 2:
            slots[i] = random_rule(rng)
        elif k == 2:
            slots[i], slots[j] = slots[j], slots[i]
        elif k == 3:
            start = rng.randrange(3) * ROBOT_BYTES
            block = rng.choice(donors)[start:start + ROBOT_BYTES]
            slots[i//4 * 4:i//4 * 4 + 4] = [block[n:n + 5] for n in range(0, 20, 5)]
        elif k == 4:
            c, act, rad, x, y = slots[i]
            if (act & 127) in (0, 1, 4, 6, 7) and c:
                slots[i] = bytes([c, act ^ 128, rad, x, y])
        elif k == 5:
            if slots[i][0]:
                slots[i] = slots[i][:2] + bytes([rng.choice([0, 1, 2, 3, 4, 5, 7, 9])]) + slots[i][3:]
        else:
            n = rng.randrange(12) * RULE_BYTES
            slots[i] = rng.choice(donors)[n:n + RULE_BYTES]
    return b"".join(slots)


class Results(ctypes.Structure):
    _fields_ = [(name, ctypes.c_int) for name in ("win", "draw", "loss", "gf", "ga", "sq")]


class Arena:
    def __init__(self, tmp, workers):
        lib = Path(tmp) / "balance.so"
        subprocess.run([*shlex.split(os.environ.get("CC", "cc")), "-std=c11", "-O3", "-shared", "-fPIC",
                        "-I", str(SRC), str(HERE / "balance_match.c"), str(SRC / "game.c"),
                        "-o", str(lib)], check=True)
        engine = ctypes.CDLL(str(lib))
        self.ruleset = engine.balance_ruleset()
        self.match = engine.compare_orders
        self.match.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_int,
                               ctypes.POINTER(Results)]
        self.workers = ThreadPoolExecutor(workers)

    def compare(self, args):
        a, b, seed, n = args
        if len(a) != 3 * ROBOT_BYTES or len(b) != 3 * ROBOT_BYTES:
            raise ValueError("Expected four orders for each of three robots")
        r = Results()
        if not self.match(a, b, seed, n, ctypes.byref(r)):
            raise ValueError("Illegal rookie lineup")
        return [r.win, r.draw, r.loss, r.gf, r.ga, r.sq]

    def field(self, teams, panel, seed, n):
        games = itertools.product(teams, panel, [seed], [n])
        rows = iter(self.workers.map(self.compare, games))
        return [[next(rows) for _ in panel] for _ in teams]

    def league(self, teams, seed, n):
        pairs = list(itertools.combinations(range(len(teams)), 2))
        games = ((teams[i], teams[j], seed, n) for i, j in pairs)
        matrix = [[None] * len(teams) for _ in teams]
        for (i, j), r in zip(pairs, self.workers.map(self.compare, games)):
            matrix[i][j] = r
            w, d, l, g, a, sq = r
            matrix[j][i] = [l, d, w, a, g, sq]
        return matrix


def ppg(r):
    w, d, l = r[:3]
    return (3 * w + d) / (w + d + l)


def search(arena):
    rng = random.Random(41726)
    anchors = seeds()
    elite = anchors.copy()
    archive = list(anchors)
    tested = set(anchors)
    for generation in range(7):
        panel = list(dict.fromkeys([anchors[0], anchors[1], anchors[2],
                                    *rng.sample(elite, min(8, len(elite))),
                                    *rng.sample(archive, min(3, len(archive)))]))
        fresh = []
        while len(fresh) < 144:
            child = mutate(rng.choice(elite), elite + anchors, rng)
            if child not in tested:
                fresh.append(child)
                tested.add(child)
        teams = elite + fresh
        table = arena.field(teams, panel, 10000 * generation, 6)
        scores = [[ppg(r) for r in row] for row in table]
        avg = [statistics.mean(row) for row in scores]
        top = sorted(range(len(teams)), key=avg.__getitem__, reverse=True)
        picked = top[:9]
        # Retain best responses as well as all-rounders; otherwise the population
        # can converge before a counter to the current leader gets a chance.
        for j in range(len(panel)):
            picked.append(max(top, key=lambda i: scores[i][j] + 0.25 * avg[i]))
        elite = list(dict.fromkeys(teams[i] for i in picked))
        archive.extend(elite)
        print("generation", generation + 1, "leaders", len(elite), "best PPG", round(avg[top[0]], 2), flush=True)
    return list(dict.fromkeys(archive))


FIELD = Path(__file__).with_name("rookie_field.json")
CONDITION_NAMES = ("Empty", "I carry", "Loose ball", "Ally carries", "Enemy carries",
                   "Always", "Blocked", "Being tackled", "Blocked or being tackled",
                   "Opponent will pass", "Opponent will move", "Opponent pass or move")
ACTION_NAMES = ("Chase ball / tackle", "Drive / shoot", "Pass forward", "Drop ball",
                "Guard home", "Go to square", "Run ahead of ball", "Cut off pass")


def show_orders(team):
    for robot in range(3):
        print(f"Robot {robot + 1}")
        start = robot * ROBOT_BYTES
        for slot in range(4):
            offset = start + slot * RULE_BYTES
            condition, act, radius, x, y = team[offset:offset + RULE_BYTES]
            if condition == 0:
                print(f"  {slot + 1}. Empty")
                continue
            trigger = CONDITION_NAMES[condition]
            if radius:
                trigger += f" within {radius}"
            action = ACTION_NAMES[act & 127]
            if action == "Go to square":
                action += f" {chr(ord('A') + x)}{y + 1}"
            if act & 128:
                action += ", avoid scrap"
            print(f"  {slot + 1}. {trigger} -> {action}")


def verify(arena, fixture, teams, pairs):
    first = fixture["first_seed_index"]
    opponents = fixture["opponents"]
    ids = list(teams)
    rows = arena.field(list(teams.values()), [teams[i] for i in opponents], first, pairs)
    print(f"Ruleset {arena.ruleset}, {len(ids)} playbooks, {pairs} home/away pairs per matchup")
    print("Opponents        Top orders   Points/game   Wins  Draws  Losses")
    sole_winners = set()
    for schedule in fixture["schedules"]:
        indexes = [opponents.index(opponent) for opponent in schedule]
        totals = [[sum(row[j][k] for j in indexes) for k in range(3)] for row in rows]
        high = max(3 * w + d for w, d, _ in totals)
        winners = []
        for i, (w, d, l) in zip(ids, totals):
            if 3 * w + d == high:
                winners.append(i)
                print(f"{','.join(schedule):16} {i:10}   {ppg((w,d,l)):11.3f}"
                      f" {w:6} {d:6} {l:6}")

        if len(winners) == 1:
            sole_winners.update(winners)
    print(f"{len(sole_winners)} distinct outright schedule winners.")

    counters = fixture["counters"]
    counter_seed = fixture["counter_seed_index"]
    close = set(fixture["extended_counter_tests"])
    games = ((team, teams[counters[i]], counter_seed, pairs * (8 if i in close else 1))
             for i, team in teams.items())
    beaten = 0
    for i, result in zip(ids, arena.workers.map(arena.compare, games)):
        if result[0] < result[2]:
            beaten += 1
        else:
            print(f"{i} vs nominated counter {counters[i]}: W/D/L {result[:3]}")
    print(f"{beaten} of {len(ids)} lost more than they won against their nominated counter.")
    return beaten == len(ids) and len(sole_winners) >= 5


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    show = commands.add_parser("show", help="print workshop orders for a numbered team")
    show.add_argument("team")
    replay = commands.add_parser("verify", help="score the fixed field and its counters")
    replay.add_argument("--pairs", type=int, default=2048)
    explore = commands.add_parser("search", help="evolve playbooks from thirteen starting tactics")
    explore.add_argument("output", type=Path)
    for command in (explore, replay):
        command.add_argument("--workers", type=int, default=6)
    args = parser.parse_args()
    if args.command != "search":
        fixture = json.loads(FIELD.read_text())
        teams = {i: bytes.fromhex(hex_orders) for i, hex_orders in fixture["teams"].items()}
        if args.command == "show":
            if args.team not in teams:
                parser.error("Unknown team. Available IDs: " + ", ".join(teams))
            show_orders(teams[args.team])
            return
        if not 1 <= args.pairs <= 100000:
            parser.error("--pairs must be in 1..100000")
    if args.workers < 1:
        parser.error("--workers must be positive")
    with tempfile.TemporaryDirectory(prefix="scrap-orders-") as tmp:
        arena = Arena(tmp, args.workers)
        try:
            if args.command == "verify":
                if not verify(arena, fixture, teams, args.pairs):
                    raise SystemExit(1)
            else:
                teams = search(arena)
                matrix = arena.league(teams, 200000, 24)
                args.output.write_text(json.dumps({"teams": [t.hex() for t in teams], "matrix": matrix}))
        finally:
            arena.workers.shutdown()


if __name__ == "__main__":
    main()
