"""Exercise league selection, season operations and withdrawals across real door sessions."""
from contextlib import closing
import fcntl
import json
import os
from pathlib import Path
import select
import sqlite3
import struct
import subprocess
import sys
import tempfile
import termios
import time
from unittest.mock import patch

from door_test_support import session

door, admin, worker = (str(Path(p).resolve()) for p in sys.argv[1:])

def call(exe, *args, keys="", ok=True, cwd=None):
    p = subprocess.run([exe, *map(str,args)], input=keys, cwd=cwd, text=True, capture_output=True,
                       timeout=20, errors="replace")
    assert (p.returncode == 0) == ok, (p.args, p.stdout, p.stderr)
    return p.stdout

def sql(path, statement, *values):
    with closing(sqlite3.connect(path)) as db, db:
        return db.execute(statement,values).fetchall()

def menu(name, keys):
    return call(admin, "--league", name, keys=keys)

def board(path):
    os.environ["SCRAP_LEAGUE_CONFIG"] = str(path/"sysop.db")

def league_db(path,name):
    return path / sql(path/"sysop.db","SELECT path FROM leagues WHERE name=?",name)[0][0]

def create(path, name, kind, code=""):
    commands = [kind, name]
    if kind=="H": commands += ["1:2/1",code]
    if kind=="J": commands += ["1:2/2","1:2/1",code,"1"]
    output=call(admin,keys="\n".join(commands+["q","q",""]))
    database=league_db(path,name)
    assert database.parent==path and str(database) in output and "atabase path" not in output, output
    if kind=="H":
        assert str(database.with_suffix(".nodes")) in output
        with database.with_suffix(".nodes").open("a") as f: f.write("1 1:2/2\n")
    return database

def mail(path,name):
    call(worker,"--league",name,"run")
    result=[]
    for msg in (path/"m").glob("*.msg"):
        f=Path(os.fsdecode(msg.read_bytes()[72:144].split(b"\0")[0]))
        raw=f.read_bytes()
        data=json.loads(raw[12:12+int.from_bytes(raw[8:12],"little")])
        result.append((data["kind"],f))
        msg.unlink()
    return result

def edit_outbound(path):
    # OpenDoors opens the controlling terminal for local editing.
    def acquire_tty():
        os.setsid()
        fcntl.ioctl(0, termios.TIOCSCTTY, 0)

    master, slave = os.openpty()
    with os.fdopen(master, "r+b", buffering=0) as screen, os.fdopen(slave, "r+b", buffering=0) as tty:
        fcntl.ioctl(tty, termios.TIOCSWINSZ, struct.pack("HHHH",24,80,0,0))
        with subprocess.Popen([admin], stdin=tty, stdout=tty, stderr=tty, cwd=path,
                              preexec_fn=acquire_tty) as proc:
            def step(keys, marker):
                screen.write(keys)
                output = b""
                deadline = time.monotonic()+5
                while marker not in output:
                    left = deadline-time.monotonic()
                    assert left > 0 and select.select([screen],[],[],left)[0], (marker,output[-400:])
                    output += screen.read(4096)
                return output
            try:
                step(b"m\n",b"Edit one setting")
                step(b"o\n",b"Esc Cancel")
                # Insert before the last letter, then correct a typo in the same draft.
                assert b"Choose an existing directory" in step(b"\x1b[Dnew-x\r",b"Esc Cancel")
                assert b"new-o" in step(b"\x1b[D\b\r",b"Edit one setting")
                step(b"o\n",b"Esc Cancel")
                step(b"\x15discard\x1b",b"Edit one setting")
                screen.write(b"q\nq\n")
                assert proc.wait(timeout=5)==0
            finally:
                if proc.poll() is None:
                    proc.kill()

with tempfile.TemporaryDirectory(prefix="slop-") as tmp:
    root=Path(tmp)
    h,m=(root/c for c in ("h","m"))
    for path in (h,m):
        path.mkdir()
        (path/"i").mkdir()
        (path/"o").mkdir()
        (path/"m").mkdir()
    home=root/"home"
    home.mkdir()
    with patch.dict(os.environ):
        os.environ.pop("SCRAP_LEAGUE_DB",None)
        board(home)
        default=home/"scrap-league.db"
        call(worker,"init",default,"1:2/1","1:2/1","WI","0",cwd=home,ok=False)
        assert not default.exists()
        call(admin,keys="d\nHouse\nq\nq\n",cwd=home)
        assert league_db(home,"House")==default
        with session(door,home,"Wrench",signup=True,database=None): pass
        with session(door,home,"Wrench",league="House"): pass
        call(admin,keys="d\nHome Ice\nq\nq\n",cwd=home)
        assert sql(home/"sysop.db","SELECT name,path FROM leagues")==[("Home Ice",default.name)]
        assert sql(default,"SELECT count(*) FROM clubs WHERE id>0")==[(1,)]

        # A default path override can coincide with the generated hub filename.
        custom=home/"league-winter.db"
        os.environ["SCRAP_LEAGUE_DB"]=str(custom)
        hosted=create(home,"winter","H","wi")
        assert hosted!=custom and not custom.exists()
        call(admin,keys="d\nWorkshop\nq\nq\n",cwd=home)
        assert league_db(home,"Workshop")==custom
        alias=home/"alias.db"
        alias.symlink_to(custom)
        call(worker,"init",alias,"1:2/2","1:2/1","WI","1",cwd=home,ok=False)
        assert not sql(custom,"SELECT * FROM net_site")

        # A restored InterBBS database at the reserved filename stays intact.
        restore=home/"restore"
        restore.mkdir()
        copied=restore/"scrap-league.db"
        copied.write_bytes(hosted.read_bytes())
        os.environ.pop("SCRAP_LEAGUE_DB")
        for keys in ("d\nRestored","e\nRestored\n"+str(copied)):
            call(admin,keys=keys+"\n\nq\n",cwd=restore)
        assert not sql(home/"sysop.db","SELECT path FROM leagues WHERE name='Restored'")
        call(door,"--maint",cwd=restore,ok=False)
        assert sql(copied,"SELECT id FROM net_channel")==[("WI",)]

    board(m)
    occupied=m/"league-local.db"
    occupied.write_bytes(b"existing file")
    local=create(m,"local","L")
    assert local!=occupied and occupied.read_bytes()==b"existing file"
    extra=create(m,"Extra / Test","L")
    output=call(admin,keys=f"e\nImported\n{extra}\nq\nq\n")
    assert "Existing database path" in output and league_db(m,"Imported")==extra
    with session(door,m,"Alice",league="local",signup=True): pass
    assert not sql(local,"SELECT * FROM net_site")
    sql(local,"UPDATE season_games SET kickoff=0 WHERE id=1")
    assert "Run scheduled games" not in menu("local","m\nq\nq\n")
    assert not sql(local,"SELECT id FROM fixtures")
    call(door,"--league","local","--maint")
    assert sql(local,"SELECT count(*) FROM fixtures")==[(1,)]
    call(admin,"--league","local","--maint")
    assert sql(local,"SELECT count(*) FROM fixtures")==[(1,)]
    with tempfile.TemporaryDirectory(dir=root) as default_dir:
        default_env=os.environ.copy()
        default_env.pop("SCRAP_LEAGUE_DB",None)
        subprocess.run([door,"--maint"],cwd=default_dir,env=default_env,stdin=subprocess.DEVNULL,check=True,timeout=10)
        assert not sql(Path(default_dir)/"scrap-league.db","SELECT * FROM net_login")
    call(door,"--maint","--league","missing",ok=False)
    sql(local,"UPDATE season_games SET kickoff=0 WHERE id=2")
    with session(door,m,"Alice",league="local"): pass
    assert sql(local,"SELECT count(*) FROM fixtures")==[(2,)]
    sql(local,"UPDATE seasons SET start=start-14*86400")
    sql(local,"UPDATE season_games SET kickoff=kickoff-14*86400")
    call(admin,"--league","local","--maint")
    assert not sql(local,"SELECT season FROM finalists")
    menu("local","f\nSTART\n\nq\nq\n")
    assert sql(local,"SELECT max(id) FROM seasons")==[(3,)]
    assert not sql(local,"SELECT season FROM finalists")
    assert not sql(local,"SELECT id FROM live_games WHERE film IS NULL AND season=2")
    menu("local","f\nSTART\n\nq\nq\n")
    assert sql(local,"SELECT max(id) FROM seasons")==[(4,)]
    assert not sql(local,"SELECT season FROM finalists")
    menu("local","r\n1\nn\nREMOVE\n\nq\nq\n")
    assert sql(local,"SELECT login,banned FROM removed_teams JOIN net_login USING(team)")==[("Alice",0)]
    with session(door,m,"Alice",league="local",signup=True,team_name="Alice United"): pass
    assert len(sql(local,"SELECT DISTINCT coach FROM clubs WHERE id>0"))==2

    # Both boards share the same addresses in two independent leagues.
    for path,kind in ((h,"H"),(m,"J")):
        board(path)
        for name in ("north","south"): create(path,name,kind,name[:2])
        call(worker,"--league","north","run",ok=False)
        screen=call(admin,keys="m\ni\nmissing\no\nm\n\n\nq\n",cwd=path)
        assert "Choose an existing directory" in screen
        assert "FrontDoor/Attach" in screen and "FLAGS KFS" in screen
        assert "Outbound mailer [Binkley]" in screen and "outbound Binkley)" in screen
        screen=call(admin,keys="m\nm\nf\nq\nq\n",cwd=path)
        assert "Outbound mailer [FrontDoor/Attach]" in screen
        assert "outbound FrontDoor/Attach)" in screen
        assert sql(path/"sysop.db","SELECT inbound,outbound,netmail,direct,mailer FROM ftn_settings")==[("i","o","m",0,"FRONTDOOR")]

    (m/"new-o").mkdir()
    edit_outbound(m)
    def saved_mail():
        return sql(m/"sysop.db","SELECT inbound,outbound,netmail,direct,mailer FROM ftn_settings")
    assert saved_mail()==[("i","new-o","m",0,"FRONTDOOR")]
    call(admin,keys="m\ni\nmissing\n\nq\n",cwd=m)
    assert saved_mail()==[("i","new-o","m",0,"FRONTDOOR")]
    call(admin,keys="m\no\no\nn\nNONE\nq\nq\n",cwd=m)
    assert saved_mail()==[("i","o",None,1,"NONE")]
    call(admin,keys="m\nn\nm\nd\nn\nm\nf\nq\nq\n",cwd=m)
    assert saved_mail()==[("i","o","m",0,"FRONTDOOR")]

    # A second host can mount this BBS directory under another path.
    # Its launcher, mail directories and pending withdrawals all use that mount.
    mounted=root/"mounted"
    m.rename(mounted)
    m=mounted
    board(m)
    local=m/local.name
    call(door,"--league","local","--maint",cwd=root)
    assert str(local) in menu("local","q\nq\n")

    joins={}
    for name in ("north","south"):
        with session(door,m,"Alice",league=name,signup=True): pass
        joins[name]=mail(m,name)
    board(h)
    call(worker,"--league","south","receive","1:2/2",joins["north"][0][1],ok=False)
    for _,file in joins["north"]: call(worker,"deliver","1:2/2",file)
    assert sql(league_db(h,"north"),"SELECT count(*) FROM clubs WHERE id>0")==[(1,)]
    assert sql(league_db(h,"south"),"SELECT count(*) FROM clubs WHERE id>0")==[(0,)]
    # An early close at the hub keeps played games, voids later ones and
    # publishes the new draw. A delayed old catalog cannot restore the games.
    sql(league_db(h,"north"),"UPDATE season_games SET kickoff=0 WHERE id=1")
    menu("north","f\nn\nSTART\n\nq\nq\n")
    packets=mail(h,"north")
    board(m)
    for _,file in reversed(packets): call(worker,"deliver","1:2/1",file)
    assert sql(league_db(m,"north"),"SELECT season FROM early_close")==[(1,)]
    assert sql(league_db(m,"north"),"SELECT count(*) FROM live_games WHERE season=1 AND film IS NOT NULL")==[(1,)]
    assert not sql(league_db(m,"north"),"SELECT id FROM live_games WHERE season=1 AND film IS NULL")
    assert sql(league_db(m,"north"),"SELECT max(id) FROM seasons")==[(2,)]
    call(door,"--league","north","--maint",ok=False)
    # An unavailable second database must not undo the ban or prevent the
    # other withdrawals. Retry it after restoring the file.
    league_db(m,"south").rename(m/"unavailable")
    out=menu("north","r\n1\nb\nREMOVE\n\nq\nq\n")
    assert sql(m/"sysop.db","SELECT login FROM removals")==[("Alice",)]
    assert sql(m/"sysop.db","SELECT login FROM bans")==[("Alice",)]
    (m/"unavailable").rename(league_db(m,"south"))
    call(admin,keys="t\nq\n")
    assert not sql(m/"sysop.db","SELECT * FROM removals")
    for name in ("north","south","local"):
        with session(door,m,"Alice",league=name,denied=True): pass
        if name=="local": continue
        board(m)
        withdrawals=[file for kind,file in mail(m,name) if kind=="remove"]
        assert len(withdrawals)==1
        board(h)
        call(worker,"--league",name,"receive","1:2/9",withdrawals[0],ok=False)
        for file in withdrawals*2+[p for _,p in joins[name]]:
            call(worker,"deliver","1:2/2",file)
        assert not sql(league_db(h,name),"SELECT id FROM active_clubs WHERE id>0")
        assert sql(league_db(h,name),"SELECT banned FROM removed_teams")==[(1,)]
        board(m)
    with session(door,m,"Other",league="local",signup=True): pass
    menu("local","r\n1\nl\nREMOVE\n\nq\nq\n")
    with session(door,m,"Other",league="local",denied=True): pass
    with session(door,m,"Other",league="north",signup=True): pass

    # The cancellation signal is independent of the league writer. A cup
    # worker must defer a bracket while the sysop holds that signal, and the
    # real console must be able to acquire it while a writer is still active.
    board(h)
    cup=create(h,"cupcheck","H","CU")
    for coach in ("Home","Visitor"):
        with session(door,h,coach,league="cupcheck",signup=True): pass
    days=sql(cup,"SELECT days FROM seasons WHERE id=1")[0][0]
    sql(cup,"UPDATE seasons SET start=start-?",days*86400)
    sql(cup,"UPDATE season_games SET kickoff=kickoff-?",days*86400)
    with session(door,h,"Home",league="cupcheck",rookies=(4,)): pass
    assert sql(cup,"SELECT count(*) FROM finalists WHERE season=1")==[(2,)]
    lock=str(cup)+".cup-lock"
    with closing(sqlite3.connect(lock)) as gate:
        gate.execute("BEGIN EXCLUSIVE")
        call(door,"--maint","--league","cupcheck")
        assert not sql(cup,"SELECT season FROM net_final")
    with closing(sqlite3.connect(cup)) as writer:
        writer.execute("BEGIN IMMEDIATE")
        with subprocess.Popen([admin,"--league","cupcheck"],stdin=subprocess.PIPE,stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE,text=True) as process:
            process.stdin.write("f\ny\nSTART\n\nq\nq\n")
            process.stdin.flush()
            try:
                deadline=time.monotonic()+3
                while time.monotonic()<deadline:
                    try:
                        with closing(sqlite3.connect(lock,timeout=0)) as probe:
                            probe.execute("SELECT count(*) FROM sqlite_master").fetchone()
                    except sqlite3.OperationalError as e:
                        assert "locked" in str(e), e
                        break
                    time.sleep(0.02)
                else: raise AssertionError("sysop did not signal the active cup writer")
            finally:
                writer.rollback()
            output,errors=process.communicate(timeout=10)
            assert process.returncode==0 and "Season closed." in output,(output,errors)
    call(admin,"--league","cupcheck","--maint")
    assert not sql(cup,"SELECT season FROM finalists")
    assert not sql(cup,"SELECT id FROM cup_games")
