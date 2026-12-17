import os
import re
import select
import socket
import subprocess
from contextlib import contextmanager

def check_inks(wire, samples):
    """Read the foreground and intensity actually sent to the caller."""
    fg, bright = 37, False
    text = bytearray()
    inks = []
    for chunk in re.split(rb"(\x1b\[[;0-9]*m)", wire):
        if re.fullmatch(rb"\x1b\[[;0-9]*m",chunk):
            for code in (int(v or 0) for v in chunk[2:-1].split(b";")):
                if code == 0:
                    fg, bright = 37, False
                elif code in (1, 22):
                    bright = code == 1
                elif 30 <= code <= 37:
                    fg = code
        else:
            text.extend(chunk)
            inks.extend([fg + (60 if bright else 0)] * len(chunk))
    for parts in samples:
        phrase = "".join(word for word, _ in parts).encode("cp437")
        pos = text.index(phrase)
        for word, ink in parts:
            assert inks[pos:pos+len(word)] == [ink] * len(word), (phrase, word, ink)
            pos += len(word)


@contextmanager
def session(door, directory, coach, *, signup=False, rookies=(), blank=False, team_name=None, replacement=False, taken=(), league=None, denied=False, database="board.db"):
    client, inherited = socket.socketpair()
    with client, inherited:
        drop = directory / "door32.sys"
        drop.write_text(f"2\n{inherited.fileno()}\n38400\nTest\n1\nReal Name\n{coach}\n20\n60\n1\n1\n")
        selector = ["--league", league] if league else []
        env = dict(os.environ)
        if database is None:
            env.pop("SCRAP_LEAGUE_DB", None)
        else:
            env["SCRAP_LEAGUE_DB"] = str(directory / database)
        proc = subprocess.Popen([door, *selector, "-D", str(drop), "-SILENT"], cwd=directory,
                                pass_fds=(inherited.fileno(),), stdin=subprocess.DEVNULL,
                                env=env)
        inherited.close()
        client.settimeout(5)

        sgr = re.compile(rb"\x1b\[[;0-9]*m")

        def screen(keys, marker, *, updates=False, samples=(), cursor_end=None):
            if keys:
                client.sendall(keys.encode("cp437").replace(b"\r", b"\r\0"))
            buf = b""
            while marker.encode() not in sgr.sub(b"", buf):
                try:
                    data = client.recv(8192)
                except TimeoutError as error:
                    raise AssertionError((keys, marker, buf[-400:])) from error
                assert data, (keys, marker, buf[-300:])
                buf += data
            if cursor_end is not None:
                # OpenDoors can send the legend and a trailing CRLF in separate writes.
                while select.select([client], [], [], 0.05)[0]:
                    data = client.recv(8192)
                    assert data
                    buf += data
                assert sgr.sub(b"", buf).endswith(cursor_end.encode("cp437")), buf[-180:]
            page = buf.rsplit(b"\x1b[2J", 1)[-1].replace(b"\r\0", b"\r")
            if samples:
                check_inks(page, samples)
            if updates:
                for row, col in re.findall(rb"\x1b\[(\d+);(\d+)H", page):
                    assert 1 <= int(row) <= 24 and 1 <= int(col) <= 79
                return sgr.sub(b"",page).decode("cp437")
            page = re.sub(rb"\x1b\[[;0-9]*[Hm]", b"", page).decode("cp437")
            assert len(page.splitlines()) <= 24 and all(len(line) < 80 for line in page.splitlines()), page
            return page

        try:
            team = team_name or (f"{directory.name} Forge" if coach == "Riveters" else f"{coach} Works")
            fields = []
            if signup:
                fields = [("public coach name", f"Coach {coach}"), ("team name", team)]
            elif replacement:
                fields = [("previous team name is taken", team)]
            units = range(1, 4) if signup else rookies
            fields += [(f"(unit #{unit})", f"Bölt {unit}") for unit in units]
            title = screen("", "[Q] Quit")
            assert "▄████" in title and "Θ══Θ" in title
            if denied:
                assert "disabled your access" in screen("\r", "Press space.")
                client.sendall(b" ")
                assert proc.wait(timeout=5) in (0, 1)
                yield screen
                return
            keys = "\r"
            for prompt, value in fields:
                assert prompt in screen(keys, "Name: ")
                if "team name" in prompt:
                    for unavailable in taken:
                        assert "already taken" in screen(unavailable+"\r", "Press space.")
                        assert prompt in screen(" ", "Name: ")
                if blank:
                    assert "printable name" in screen("   \r", "Press space.")
                    assert prompt in screen(" ", "Name: ")
                    blank = False
                keys = "  " + value + "  \r"
            lobby = screen(keys, "Return to BBS", samples=[
                [("[", 36), ("S", 93), ("]", 36), (" Practice scrimmage", 97)],
                [("Coach ", 96), (f"Coach {coach}", 97)],
                [("Team  ", 96), (team, 97)],
            ])
            assert team in lobby and f"Coach {coach}" in lobby and "▐2▌" in lobby
            assert "[U]" not in lobby and "Leaving the door submits your workshop changes" in lobby
            assert "[M] Rematch" not in lobby and "[C] Challenge" not in lobby
            right_column = ["[W] Workshop", "[B] Team playbooks",
                            "[O] Submit league lineup",
                            "[Q] Return to BBS"]
            for label in right_column:
                assert any(row[31:].startswith(label) for row in lobby.splitlines()), (label, lobby)
            yield screen
            client.sendall(b"q")
            assert proc.wait(timeout=5) == 0
        finally:
            if proc.poll() is None:
                proc.kill()
            proc.wait()
