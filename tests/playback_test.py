"""Local door playback, workshop, and season rollover."""
import fcntl
import os
import re
import select
import sqlite3
import struct
import subprocess
import sys
import tempfile
import termios
import time
from contextlib import closing
from pathlib import Path
from functools import partial
from door_test_support import session as door_session

door = str(Path(sys.argv[1]).resolve())
period = 14 * 86400

session = partial(door_session, door)


def check_local_input(root):
    path = root / "local"
    path.mkdir()
    env = dict(os.environ, SCRAP_LEAGUE_DB="board.db", SCRAP_LEAGUE_CONFIG="sysop.db")
    args = [door, "-LOCAL", "-USERNAME", "Wrench"]
    # EOF must drain completed lines without committing the half-typed team.
    result = subprocess.run(args, cwd=path, env=env, input=b"\r\nCoach\r\nUnfinished",
                            stdout=subprocess.DEVNULL, timeout=5)
    assert result.returncode == 1
    with closing(sqlite3.connect(path / "board.db")) as db:
        assert db.execute("SELECT label FROM names").fetchall() == [(b"Coach",)]

    # A fixed size from the launcher can be acknowledged once for the session.
    drop = path / "DOORDROP.INI"
    drop.write_text("FILE_TIME=2026-12-30T12:00:00-05:00\nSYS_SOFTWARE=Fixture\n"
                    "SYS_NODE_NUM=1\nSYS_NAME=Test\nSYS_OP=Operator\nCOMM_TYPE=local\n"
                    "TERM_TYPE=ansi\nTERM_COLS=80\nTERM_ROWS=23\n")
    fixed = subprocess.run([door, "-D", str(drop.resolve())], cwd=path, env=env,
                           input=b" \rCoach\rRovers\rOne\rTwo\rThree\rq",
                           stdout=subprocess.PIPE, check=True, timeout=5)
    assert fixed.stdout.count(b"Reported size is 80x23.") == 1
    assert b"Return to BBS" in fixed.stdout

    # The local renderer measures stdout independently of the input stream.
    master, slave = os.openpty()
    with os.fdopen(master, "rb", buffering=0) as output, os.fdopen(slave, "wb") as tty:
        def resize(columns, rows):
            fcntl.ioctl(tty, termios.TIOCSWINSZ, struct.pack("HHHH", rows, columns, 0, 0))

        resize(80, 23)
        with subprocess.Popen(args, cwd=path, env=env, stdin=subprocess.PIPE, stdout=tty) as proc:
            def screen(keys, marker):
                proc.stdin.write(keys)
                proc.stdin.flush()
                data = b""
                deadline = time.monotonic() + 5
                while marker not in data:
                    left = deadline - time.monotonic()
                    assert left > 0 and select.select([output], [], [], left)[0], (marker, data[-300:])
                    data += output.read(8192)
                return data

            try:
                assert b"80x24" in screen(b"", b"Retry")
                resize(80, 24)
                screen(b" ", b"Play")
                assert b"team name" in screen(b"\r", b"Name: ")
                screen(b"Forge\r\nOne\r\nTwo\r\nThree\r\n", b"Return to BBS")
                screen(b"s1", b"Back")
                assert b"Pause" in screen(b" ", b"Back")
                # Resize between frames. Even with enough room the old pitch is stale.
                time.sleep(0.05)
                resize(90, 28)
                assert b"MATCH FILM" in screen(b"", b"Back")
                resize(79, 24)
                screen(b"", b"Retry")
                resize(80, 24)
                paused = screen(b" ", b"Back")
                assert b"MATCH FILM" in paused and b"Play " in paused
                screen(b"q", b"Return to BBS")
                proc.stdin.write(b"q")
                proc.stdin.flush()
                assert proc.wait(timeout=5) == 0
            finally:
                if proc.poll() is None:
                    proc.kill()


def advance(path, seasons):
    with closing(sqlite3.connect(path / "board.db")) as db, db:
        seconds=db.execute("SELECT days*86400 FROM seasons ORDER BY id DESC LIMIT 1").fetchone()[0]+(seasons-1)*period
        db.execute("UPDATE seasons SET start=start-?", (seconds,))
        db.execute("UPDATE season_games SET kickoff=kickoff-?", (seconds,))


def make_board(path, second):
    path.mkdir()
    for name in (["Riveters", "Tin"] if second else ["Riveters"]):
        with session(path, name, signup=True, blank=True) as screen:
            screen("o", "[Q] Clubhouse")
            screen("s", "Press space.")
            screen(" ", "Return to BBS")
    with session(path, "Riveters") as screen:
        kickoff = screen("s1", "[Q] Back")
        assert "Bölt 1" in kickoff and "Turn 00/144" in kickoff
        assert "13" in kickoff and kickoff.count("░") == 10
        assert "Rule " in screen("n", "[Q] Back")
        other = screen("a", "[Q] Back")
        assert "Scouting view" in other and "Rule " not in other
        screen("q", "Return to BBS")
        assert "InterBBS cup" not in screen("l", "Page 1")
        assert "Exhibition" in screen("h", "Page 1")
        screen("q", "Return to BBS")

    if second:
        advance(path, 2)
    else:
        advance(path, 1)
        with session(path, "Riveters", rookies=(4,)) as screen:
            notes = screen("?", "Press space.", cursor_end="Press space.")
            assert "for a tackle attempt" in notes and "tracks the ball across goal" in notes
            screen(" ", "Return to BBS", cursor_end="[Q] Return to BBS")
            workshop = screen("w", "[Q] Clubhouse", cursor_end="[Q] Clubhouse", samples=[
                [("[", 36), ("1-4", 93), ("]", 36), (" Rewrite slot", 97)],
                [("Home ", 96), ("A7", 97)],
            ])
            assert "╠═Θ══Θ══Θ══╣" in workshop
            assert "Bölt 4" in workshop and "Chase ball / tackle" in workshop
            assert "Bölt 2" in screen("n", "Next robot")
            screen("h", "[Z] cancel.")
            screen("l", "press Enter alone")
            assert "Home L13" in screen("13\r", "Next robot")
            for invalid in ("", "14", "130", "1x3"):
                screen("h", "[Z] cancel.")
                screen("i", "press Enter alone")
                assert "Home L13" in screen(invalid + "\r", "Next robot")
            screen("h", "[Z] cancel.")
            screen("i", "press Enter alone")
            assert "Home I6" in screen("6\r", "Next robot")
            screen("4", "[5] Always")
            screen("5", "Maximum squares  [Q] Cancel")
            screen("0", "Go to square")
            screen("6", "[Z] cancel.")
            screen("q", "press Enter alone")
            assert "Go to square Q13" in screen("13\r", "Next robot")
            assert "Training credits: 2" in screen("t", "[Q] Cancel")
            assert "5 rule slots" in screen("e", "Next robot")
            assert "Unlock instruction 6" in screen("t", "[Q] Cancel")
            assert "6 rule slots" in screen("e", "Next robot")
            for slot in "1234":
                screen(slot, "[5] Always")
                screen("0", "Next robot")
            for slot, condition in [("5", "1"), ("6", "5")]:
                screen(slot, "[5] Always")
                screen(condition, "Maximum squares  [Q] Cancel")
                menu = screen("0", "Run ahead of ball")
                assert "beside the carrier" in menu and "intercept kicks" in menu
                screen("4", "Next robot")
            screen("q", "Return to BBS")
            screen("o", "[Q] Clubhouse")
            screen("s", "Press space.")
            screen(" ", "Return to BBS")
            screen("s1", "[Q] Back")
            screen("n", "[Q] Back")
            assert "Rule 6" in screen("2", "[Q] Back")
            screen("q", "Return to BBS")
            screen("l", "Page 1")
            screen("b", "Page 1")
            films = screen("f", "Page 1")
            assert "╞═■═■" in films
            fixture = re.search(r"^\[(\d)\].*beta Forge", films, re.M)
            home = screen(fixture[1], "[Q] Back")
            away = screen("a", "[Q] Back")
            assert "Bölt 1" in home + away and "Bölt 4" not in home + away
            screen("q", "Page 1")
            screen("q", "Return to BBS")
        advance(path, 1)


def check_playback(root):
    path = root / "playback"
    path.mkdir()
    for coach in ("One", "Two", "Three", "Four"):
        with session(path, coach, signup=True):
            pass
    with session(path, "Film[Q]", signup=True) as screen:
        teams = ("Washington Generals", "Flying Fathers", "The King and His Court", "Lashings World XI", "Barbarian F.C.")
        shelf = screen("b", "[Q] Back")
        assert "[6]" in shelf and "Default" in shelf
        screen("6", "Name: ")
        assert "35 printable" in screen("A"*36 + "\r", "Press space.")
        assert "A"*35 not in screen(" ", "[Q] Back")
        screen("6", "Name: ")
        assert "Flänk" in screen("Flänk\r", "Return to BBS")
        assert "Flänk" in screen("w", "Next robot")
        bench = screen("p", "[Q] Cancel", cursor_end="[Q] Cancel")
        rows = bench.splitlines()
        instructions = rows.index("Choose a replacement for this robot. * marks its current parts.")
        assert rows[instructions+1] == "" and "╔" in rows[instructions+2]
        assert rows[rows.index("Drives")-1] == ""
        assert "Drives" in bench and "Magnets" in bench and "Each robot fits one drive and one magnet." in bench
        assert re.search(r"Stock\s+W1 P1\s+Basic ball handling", bench)
        assert "Tracks + Stock" in screen("7", "Next robot")
        screen("p", "[Q] Cancel")
        assert "Tracks + Clamp" in screen("5", "Next robot")
        screen("q", "Return to BBS")
        screen("b", "[Q] Back")
        screen("r", "Name: ")
        assert "Deep wing" in screen("Deep wing\r", "[Q] Back")
        assert "Default" in screen("1", "Return to BBS")
        for key in "52341":
            team = teams[int(key)-1]
            opponents = screen("s", "[Q] Clubhouse")
            assert all(name in opponents for name in teams)
            assert team in screen(key, "[Q] Back")
            screen("q", "Return to BBS")
    # Use a reproducible exhibition with a goal before the final turn.
    with closing(sqlite3.connect(path / "board.db")) as db, db:
        assert db.execute("SELECT count(*) FROM entries WHERE season=1 AND club<=0").fetchone()[0] == 5
        assert db.execute("SELECT count(*) FROM season_games WHERE film IS NOT NULL").fetchone()[0] == 0
        db.execute("UPDATE fixtures SET seed=42")
    with session(path, "Film[Q]") as screen:
        screen("r", "[Q] Back")
        start = time.monotonic()
        controls = screen(" ", "[Q] Back").splitlines()
        assert len(controls) == 24 and controls[-3] == ""
        assert "[Space] Pause" in controls[-2] and controls[-1].endswith("[Q] Back")
        cursor = f"\x1b[{len(controls)};{len(controls[-1])+1}H"
        screen("", "Turn 03/144", updates=True, cursor_end=cursor)
        assert 0.50 <= time.monotonic() - start < 2.5
        paused = screen(" ", "[Q] Back", cursor_end="[Q] Back")
        turn = int(re.search(r"Turn (\d+)/144", paused)[1])
        assert "[Space] Play" in paused
        time.sleep(0.35)
        assert f"Turn {turn+1:02}/144" in screen("n", "[Q] Back")

        screen("2", "[Q] Back")
        goal = screen("g", "[Q] Back")
        assert "GOAL!" in goal
        turn = int(re.search(r"Turn (\d+)/144", goal)[1])
        screen(" ", "[Q] Back")
        reset = screen("", "Returning to kickoff", updates=True)
        assert f"Turn {turn:02}/144" in reset
        paused = screen(" ", "[Q] Back", cursor_end="[Q] Back")
        assert "Returning to kickoff" in paused and "Rule " not in paused
        screen(" ", "[Q] Back")
        reset = screen("", f"Turn {turn+1:02}/144", updates=True)
        assert "at M7   Returning to kickoff" in reset and "Square I6" in reset
        # A seek cancels playback, even immediately after the animated reset.
        assert "Turn 00/144" in screen("k", "[Q] Back")
        for _ in range(144):
            if "Full time" in screen("g", "[Q] Back"):
                break
        else:
            raise AssertionError("Goal seeking never reached full time")
        assert "Turn 143/144" in screen("p", "[Q] Back")
        screen(" ", "[Q] Back")
        assert "[Space] Play again" in screen("", "[Q] Back")
        assert "Turn 00/144" in screen(" ", "[Q] Back")
        screen("q", "Return to BBS")


with tempfile.TemporaryDirectory(prefix="sl-door-") as tmp:
    root = Path(tmp)
    check_local_input(root)
    check_playback(root)
    a, b = root / "alpha", root / "beta"
    make_board(a, True)
    make_board(b, False)
    with session(b, "Riveters", rookies=(5,)) as screen:
        screen("w", "Next robot")
        rookie = screen("n", "Next robot")
        assert "4 rule slots" in rookie and "6  Inactive: Always" in rookie
        screen("t", "[Q] Cancel")
        assert "5 rule slots" in screen("e", "Next robot")
        screen("t", "[Q] Cancel")
        restored = screen("e", "Next robot")
        assert "6 rule slots" in restored and "[6] Always" in restored
        screen("q", "Return to BBS")

    with session(a, "Riveters", rookies=(4,5)) as screen:
        assert "Reads O1 D1" in screen("w", "Next robot")
        for key, expected in [("o", "O2 D1"), ("o", "O3 D1"), ("d", "O3 D2"), ("d", "O3 D3")]:
            screen("t", "[Q] Cancel")
            assert expected in screen(key, "Next robot")
        screen("1", "P/M/D:")
        assert "Read range from this robot: 3" in screen("p", "Maximum squares  [Q] Cancel")
        menu = screen("0", "Cut off pass   [Q] Cancel")
        assert "Tackle carrier" in menu and "Cut off pass" in menu and "Go to square" not in menu
        screen("8", "Avoid keeps")
        assert "Opponent will pass -> Cut off pass" in screen("d", "Next robot")
        screen("q", "Return to BBS")
