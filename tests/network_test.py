"""Exercise actual FTN file-attach messages, OpenDoors sessions, and independent stores."""
import json
import os
import re
import sqlite3
import subprocess
import sys
import tempfile
import time
import fnmatch
from contextlib import closing
from pathlib import Path

from door_test_support import session

door, worker, sysop = (str(Path(p).resolve()) for p in sys.argv[1:])
hub, remote, scout = "1:100/1","2:20/2.3","1:100/3"

def command(*args, success=True):
    # A deployed worker must handle every command without external executables.
    result=subprocess.run([worker,*map(str,args)],capture_output=True,timeout=20,
                          env={**os.environ, "PATH": ""})
    assert (result.returncode==0)==success,(args,result.stdout,result.stderr)
    return result.stdout

def setup(board,addr):
    number=(hub,remote,scout).index(addr)
    command("init",board/"board.db",addr,hub,"win",number)
    if addr==hub:
        (board/"board.nodes").write_text(f"0 {hub}\n1 {remote}\n2 {scout}\n")

def query(board,sql):
    with closing(sqlite3.connect(board/"board.db")) as db:
        return db.execute(sql).fetchall()

def deliver(board,sender,attachment):
    command("receive",board/"board.db",sender,attachment)

def run(board):
    (board/"in").mkdir(exist_ok=True)
    command("run",board/"board.db",board/"in",board/"o",board/"m")
    batch=[]
    for msg in sorted((board/"m").glob("*.msg")):
        h=msg.read_bytes()
        assert h[72:73]==b"^" and b"\x01FLAGS KFS\r" not in h[190:]
        path=Path(h[73:144].split(b"\0")[0].decode())
        raw=path.read_bytes()
        assert raw[:8]==b"SLNET002"
        end=12+int.from_bytes(raw[8:12],"little")
        packet=json.loads(raw[12:end])
        if packet["kind"]=="films":
            assert packet["body"]
            for film in packet["body"]:
                data=query(board,"SELECT data FROM net_film WHERE id="+str(film["id"]))[0][0]
                assert len(data)==film["bytes"] and raw[end:end+len(data)]==data
                end+=len(data)
            assert end==len(raw)
        else:
            assert end==len(raw)
        assert re.fullmatch(r"SW[0-9A-Z]{6}\.WIN",path.name),path
        assert int(path.name[2:4],36)==packet["board"]==(hub,remote,scout).index(packet["source"])
        assert int.from_bytes(h[186:188],"little")==0x111 and h.endswith(b"\0")
        if packet["dest"]==remote:
            assert b"\x01INTL 2:20/2 1:100/1\r" in h[190:] and b"\x01TOPT 3\r" in h[190:]
        if packet["source"]==remote:
            assert b"\x01FMPT 3\r" in h[190:]
        batch.append((path,packet))
        msg.unlink()
    return batch

def login(board,**options):
    return session(door,board,"Riveters",**options)

# Both ends use their own durable serial even when their sequence numbers match.
# A failed file attach must leave a retry at the very same short filename.
with tempfile.TemporaryDirectory(prefix="slfn-") as tmp:
    root=Path(tmp)
    h,m=(root/name for name in ("h","m"))
    for board in (h,m):
        board.mkdir()
        (board/"o").mkdir()
        (board/"m").mkdir()
    command("init",h/"board.db",hub,hub,"WiN",0)
    command("init",m/"board.db",remote,hub,"WIN",1)
    (m/"in").mkdir()
    (m/"o"/"SW010001.WIN").write_bytes(b"conflict")
    command("run",m/"board.db",m/"in",m/"o",m/"m",success=False)
    (m/"o"/"SW010001.WIN").unlink()
    first=m/"o"/"SW010001.WIN"
    with closing(sqlite3.connect(m/"board.db")) as db:
        contents=db.execute("SELECT payload FROM net_sent").fetchone()[0]
    first.write_bytes(contents)  # published before a previous netmail write failed
    packets=run(m)
    assert [p for p,_ in packets]==[first] and first.read_bytes()==contents
    command("receive",h/"board.db",remote,first,success=False)
    roster=h/"board.nodes"
    with roster.open("a") as f: f.write(f"1 {remote}\n")
    deliver(h,remote,first)
    reply=run(h)
    assert [p.name for p,_ in reply]==["SW000001.WIN"]
    assert all(fnmatch.fnmatchcase(p.name,"SW*.WIN") for p,_ in packets+reply)
    # The third ID character distinguishes leagues even in a shared outbound.
    for league in ("WI","WIR","WWW"):
        store=m/(league+".db")
        command("init",store,remote,hub,league,1)
        command("run",store,m/"in",m/"o",m/"m")
        msg,=(m/"m").glob("*.msg")
        message=msg.read_bytes()
        assert message[72:73]==b"^"
        attached=Path(os.fsdecode(message[73:144].split(b"\0")[0]))
        assert attached.name=="SW010001."+league and attached!=first
        assert not fnmatch.fnmatchcase(attached.name,"SW*.WIN")
        msg.unlink()
    for invalid in ("W","WI-N","W.I","WINT"):
        command("init",m/"invalid.db",remote,hub,invalid,1,success=False)
    roster.write_text(f"0 {hub}\n1 {remote}\n1 {scout}\n")
    command("run",h/"board.db",h/"in",h/"o",h/"m",success=False)
    assert query(h,"SELECT number,address FROM net_nodes ORDER BY number")==[(0,hub),(1,remote)]
    roster.write_text(f"0 {hub}\n")
    assert not run(h)
    command("receive",h/"board.db",remote,first,success=False)
    roster.write_text(f"0 {hub}\n1 {scout}\n")
    command("run",h/"board.db",h/"in",h/"o",h/"m",success=False)
    roster.write_text(f"0 {hub}\n1 {remote}\n")
    assert not run(h)
    for sequence,serial in ((26*36**3,"Q000"),(27*36**3,"R000"),(36**4-1,"ZZZZ")):
        with closing(sqlite3.connect(m/"board.db")) as db,db:
            db.execute("UPDATE sqlite_sequence SET seq=? WHERE name='net_sent'",(sequence-1,))
        command("resubmit",m/"board.db")
        assert run(m)[0][0].name==f"SW01{serial}.WIN"
    command("resubmit",m/"board.db")
    command("run",m/"board.db",m/"in",m/"o",m/"m",success=False)
    assert not list((m/"m").glob("*.msg")) and first.read_bytes()==contents

with tempfile.TemporaryDirectory(prefix="sln-") as tmp:
    root=Path(tmp)
    h,m,s=(root/name for name in ("Hub","Member","Scout"))
    for board,addr in zip((h,m,s),(hub,remote,scout)):
        board.mkdir()
        for spool in ("o","m"):
            (board/spool).mkdir()
        setup(board,addr)
    enrollment=run(m)
    assert [p["kind"] for _,p in enrollment]==["enroll"]
    deliver(h,remote,enrollment[0][0])
    with login(h,signup=True):
        pass
    with login(m,signup=True) as screen:
        screen("w","Next robot")
        screen("h","[Z] cancel.")
        screen("l","press Enter alone")
        screen("13\r","Next robot")
        screen("q","Return to BBS")
    assert not query(m,"SELECT id FROM seasons")
    packets=run(m)
    assert {p["kind"] for _,p in packets}=={"join","config"}
    command("receive",h/"board.db",scout,packets[0][0],success=False)
    for path,p in sorted(packets,key=lambda pair: -pair[1]["body"]["rev"]):
        deliver(h,remote,path)
        deliver(h,remote,path)
    key,live=query(m,"SELECT name,draft FROM coaches_v1")[0]
    assert (key,live) in query(h,"SELECT name,published FROM coaches_v1")
    with login(m):
        pass
    assert not run(m)
    with closing(sqlite3.connect(h/"board.db")) as db,db:
        club=db.execute("SELECT id FROM clubs WHERE coach=?",(key,)).fetchone()[0]
        season_games=db.execute("SELECT id FROM season_games WHERE ? IN (home,away) ORDER BY kickoff,id",(club,)).fetchall()
        milestone=(len(season_games)+2)//3
        db.executemany("UPDATE season_games SET kickoff=0 WHERE id=?",season_games[:milestone])
    packets=run(h)
    assert packets and all(p["dest"]==remote for _,p in packets)
    # Delivery rolls back the packet receipt as well as game statistics on a bad film.
    ((film_path,film_packet),)=[item for item in packets if item[1]["kind"]=="films"]
    assert len(film_packet["body"])==milestone and milestone>1
    damaged=m/"truncated-film.WIN"
    damaged.write_bytes(film_path.read_bytes()[:-1])
    command("receive",m/"board.db",hub,damaged,success=False)
    assert query(m,"SELECT count(*) FROM net_film")==[(0,)]
    assert query(m,"SELECT count(*) FROM net_seen WHERE id='"+film_packet["id"]+"'")==[(0,)]
    for path,p in sorted(packets,key=lambda pair:pair[1]["kind"]=="catalog"):
        deliver(m,hub,path)
        deliver(m,hub,path)
    assert query(m,"SELECT * FROM player_totals ORDER BY 1,2,3,4,5")==query(h,"SELECT * FROM player_totals ORDER BY 1,2,3,4,5")
    assert query(m,"SELECT * FROM league_table ORDER BY 1,2")==query(h,"SELECT * FROM league_table ORDER BY 1,2")
    assert query(m,"SELECT count(*) FROM fixtures WHERE length(right_team)>0 AND away<> '"+key+"'")==[(0,)]
    with login(m) as screen:
        screen("r","[Q] Back")
        screen("n","[Q] Back")
        home=query(m,"SELECT home FROM fixtures WHERE home='"+key+"' OR away='"+key+"' ORDER BY id DESC LIMIT 1")[0][0]
        mine,theirs=("1","a") if home==key else ("a","1")
        assert "Rule " in screen(mine,"[Q] Back")
        assert "Scouting view" in screen(theirs,"[Q] Back")
        screen("q","Return to BBS")
        screen("s1","Press space.")
        screen(" ","Return to BBS")
    pending=run(m)
    assert len(pending)==1 and pending[0][1]["kind"]=="play"
    deliver(h,remote,pending[0][0])
    deliver(h,remote,pending[0][0])
    assert query(h,"SELECT count(*) FROM exhibition_scores")==[(1,)]
    # A practice request may name only one of the public computer opponents.
    packet=dict(pending[0][1],id="f"*32)
    packet["body"]={**packet["body"],"opponent":key}
    invalid=m/"invalid-play.sln"
    header=json.dumps(packet).encode()
    invalid.write_bytes(b"SLNET002"+len(header).to_bytes(4,"little")+header)
    command("receive",h/"board.db",remote,invalid,success=False)
    assert query(h,"SELECT count(*) FROM exhibition_scores")==[(1,)]
    for path,p in run(h):
        deliver(m,hub,path)
    with login(m) as screen:
        screen("w","Next robot")
        screen("n","Next robot")
        screen("t","[Q] Cancel")
        screen("p","Next robot")
        screen("q","Return to BBS")
        screen("s2","Press space.")
        screen(" ","Return to BBS")
    submissions=run(m)
    # Play can arrive before the configuration it references.
    for path,p in sorted(submissions,key=lambda pair: pair[1]["kind"]!="play"):
        deliver(h,remote,path)
    assert query(h,"SELECT unit,skill FROM training_spent")==[(2,64)]
    assert query(h,"SELECT count(DISTINCT away),count(*) FROM fixtures JOIN exhibition_scores ON film=id")==[(2,2)]
    assert query(h,"SELECT count(DISTINCT right_team) FROM fixtures JOIN exhibition_scores ON film=id")==[(2,)]
    for path,p in run(h):
        deliver(m,hub,path)
    # A new BBS gets the schedule and films even before its first coach joins.
    enrollment=run(s)
    assert [p["kind"] for _,p in enrollment]==["enroll"]
    deliver(h,scout,enrollment[0][0])
    deliver(h,scout,enrollment[0][0])
    archive=run(h)
    assert {p["dest"] for _,p in archive}=={scout}
    assert {p["kind"] for _,p in archive}=={"catalog","films"}
    for path,p in sorted(archive,key=lambda pair:pair[1]["kind"]=="catalog"):
        deliver(s,hub,path)
    assert (s/"board.nodes").read_text()==f"0 {hub}\n2 {scout}\n"
    assert query(s,"SELECT address FROM net_nodes ORDER BY number")==[(hub,),(scout,)]
    assert not query(s,"SELECT team FROM net_login")
    for table in ("player_totals","league_table"):
        assert query(s,f"SELECT * FROM {table} ORDER BY 1,2,3,4,5")==query(h,f"SELECT * FROM {table} ORDER BY 1,2,3,4,5")
    assert query(s,"SELECT count(*) FROM fixtures")==query(h,"SELECT count(*) FROM fixtures")
    assert query(s,"SELECT sum(length(left_team)+length(right_team)) FROM fixtures")==[(0,)]

    with login(s,signup=True): pass
    for path,p in run(s):
        deliver(h,scout,path)
    updates=run(h)
    assert [p["kind"] for _,p in updates if p["dest"]==scout]==["catalog"]
    for path,p in updates:
        deliver(s if p["dest"]==scout else m,hub,path)
    with closing(sqlite3.connect(h/"board.db")) as db,db:
        seconds=db.execute("SELECT days*86400 FROM seasons").fetchone()[0]
        db.execute("UPDATE seasons SET start=start-?",(seconds,))
        db.execute("UPDATE season_games SET kickoff=kickoff-?",(seconds,))
    last_id=query(m,"SELECT max(id) FROM fixtures")[0][0]
    packets=run(h)
    new_ids=[row[0] for row in query(h,f"SELECT id FROM fixtures WHERE id>{last_id} ORDER BY id")]
    assert new_ids
    for dest in (remote,scout):
        assert [[f["id"] for f in p["body"]] for _,p in packets
                if p["kind"]=="films" and p["dest"]==dest]==[new_ids]
    assert not run(h)
    for path,p in packets:
        deliver(s if p["dest"]==scout else m,hub,path)
    for table in ("player_totals","league_table","cup_games"):
        assert query(m,f"SELECT * FROM {table} ORDER BY 1,2,3,4,5")==query(h,f"SELECT * FROM {table} ORDER BY 1,2,3,4,5"),table
    assert query(h,"SELECT count(*) FROM cup_games")==[(2,)]
    with login(m,rookies=(4,)) as screen:
        screen("l","Page 1")
        screen("b","Page 1")
        bracket=screen("c","Page 1")
        assert "Season 1 cup champion:" in bracket and "Cup R2" in bracket
        assert "Turn 00/144" in screen("1","[Q] Back")
        screen("q","Page 1")
        screen("q","Return to BBS")
    command("resubmit",m/"board.db")
    for path,p in run(m):
        deliver(h,remote,path)
    ids=[row[0] for row in query(h,"SELECT id FROM fixtures ORDER BY id")]
    assert len(ids)>32
    totals=query(m,"SELECT sum(games),sum(goals) FROM player_totals")

    def check_full_archive():
        archives=run(h)
        batches=[p["body"] for _,p in archives if p["kind"]=="films" and p["dest"]==remote]
        assert len(batches)==1 and [film["id"] for film in batches[0]]==ids
        assert not any(p["kind"]=="films" and p["dest"]==scout for _,p in archives)
        for path,p in archives:
            if p["dest"]==remote:
                deliver(m,hub,path)
        assert query(m,"SELECT sum(games),sum(goals) FROM player_totals")==totals

    check_full_archive()  # The member re-enrolled through resubmit.
    command("resync",h/"board.db",remote)
    check_full_archive()  # The hub requested a fresh copy for this board alone.

# Two offline coaches submit equivalent CP437 names before either sees a catalog.
with tempfile.TemporaryDirectory(prefix="sln-names-") as tmp:
    h,m,s=(Path(tmp)/name for name in ("Hub","Member","Scout"))
    for board,addr in ((h,hub),(m,remote),(s,scout)):
        board.mkdir()
        (board/"o").mkdir()
        (board/"m").mkdir()
        setup(board,addr)
    for board,label in ((m,"Bölt Works"),(s,"BÖLT WORKS")):
        with login(board,signup=True,team_name=label):
            pass
    winner=next(path for path,p in run(m) if p["kind"]=="join")
    loser=next(path for path,p in run(s) if p["kind"]=="join")
    deliver(h,remote,winner)
    deliver(h,scout,loser)
    assert query(h,"SELECT count(*) FROM clubs WHERE coach IS NOT NULL")==[(1,)]
    for path,packet in run(h):
        deliver(s if packet["dest"]==scout else m,hub,path)
    retry_team=query(s,"SELECT team FROM net_login")[0][0]
    assert query(s,"SELECT count(*) FROM names WHERE kind=0 AND account='"+retry_team+"'")==[(0,)]
    with login(s,replacement=True,team_name="Copper Works",taken=("bölt works","WASHINGTON GENERALS")):
        pass
    retry=run(s)
    assert len(retry)==1 and retry[0][1]["kind"]=="join" and retry[0][1]["body"]["rev"]==2
    deliver(h,scout,retry[0][0])
    deliver(h,scout,loser)
    catalog=run(h)
    for path,packet in catalog:
        deliver(s if packet["dest"]==scout else m,hub,path)
    for board in (h,m,s):
        assert query(board,"SELECT label FROM names WHERE board='' AND kind=0 ORDER BY label")==[
            ("Bölt Works".encode("cp437"),),(b"Copper Works",)]
    assert query(h,"SELECT count(*) FROM clubs WHERE coach IS NOT NULL")==[(2,)]
    with login(s,team_name="Copper Works"):
        pass
    assert not run(s)

# A late member can pick its exhibition before its first catalog arrives.
# Manual submissions and exit changes share the same revision sequence.
with tempfile.TemporaryDirectory(prefix="slo-") as tmp:
    h,m=(Path(tmp)/name for name in ("Hub","Member"))
    for board,addr in ((h,hub),(m,remote)):
        board.mkdir()
        for spool in ("o","m"):
            (board/spool).mkdir()
        setup(board,addr)
    with login(h,signup=True):
        pass
    with login(m,signup=True) as screen:
        assert "Barbarian F.C." in screen("e","[Q] Clubhouse")
        assert "queued" in screen("5","Press space.")
        screen(" ","Return to BBS")
    incoming=run(m)
    assert {p["kind"] for _,p in incoming}=={"enroll","join","welcome"}
    for path,p in sorted(incoming,key=lambda msg:msg[1]["kind"]!="welcome"):
        deliver(h,remote,path)
    assert query(h,"SELECT choice FROM late_entries")==[(-4,)]
    with closing(sqlite3.connect(h/"board.db")) as db,db:
        db.execute("UPDATE seasons SET start=start-86400")
        db.execute("UPDATE season_games SET kickoff=kickoff-86400")
    for path,p in run(h):
        deliver(m,hub,path)
    assert query(m,"SELECT choice,film IS NOT NULL FROM late_entries")==[(-4,1)]
    with login(m) as screen:
        screen("b","[Q] Back")
        screen("2","Name: ")
        screen("Away press\r","Return to BBS")
        screen("o","[Q] Clubhouse")
        screen("s","Press space.")
        screen(" ","Return to BBS")
        screen("w","Next robot")
        screen("h","[Z] cancel.")
        screen("l","press Enter alone")
        screen("13\r","Next robot")
        screen("q","Return to BBS")
        screen("o","[Q] Clubhouse")
        screen("s","Press space.")
        screen(" ","Return to BBS")
        screen("b","[Q] Back")
        screen("1","Return to BBS")
        screen("w","Next robot")
        screen("h","[Z] cancel.")
        screen("k","press Enter alone")
        screen("12\r","Next robot")
        screen("q","Return to BBS")
    outgoing=run(m)
    assert all(p["kind"]=="config" and "Away press" not in json.dumps(p) for _,p in outgoing)
    configs=sorted(((path,p["body"]) for path,p in outgoing),key=lambda msg: -msg[1]["rev"])
    assert len(configs)==3
    latest=configs[0][1]
    assert len({body["lineup"] for _,body in configs})==3
    for path,_ in configs:
        deliver(h,remote,path)
    assert query(h,"SELECT hex(published) FROM coaches_v1 WHERE name='"+latest["team"]+"'")==[(latest["lineup"],)]
    assert query(h,"SELECT game FROM game_orders WHERE club=(SELECT id FROM clubs WHERE coach='"+latest["team"]+"')")==[(latest["game"],)]
    with closing(sqlite3.connect(h/"board.db")) as db,db:
        club=db.execute("SELECT id FROM clubs WHERE coach=?",(latest["team"],)).fetchone()[0]
        games=db.execute("SELECT id FROM season_games WHERE film IS NULL AND ? IN (home,away) ORDER BY kickoff LIMIT 2",(club,)).fetchall()
        assert len(games)==2 and games[0][0]==latest["game"]
        db.executemany("UPDATE season_games SET kickoff=unixepoch()-1 WHERE id=?",games)
    for path,p in run(h):
        deliver(m,hub,path)
    for game, in games:
        film=query(h,f"SELECT CASE g.home WHEN {club} THEN f.left_team ELSE f.right_team END FROM season_games g JOIN fixtures f ON f.id=g.film WHERE g.id={game}")
        assert film==[(bytes.fromhex(latest["lineup"]),)]

    # Seven human teams open the next season across these two boards.
    for i in range(5):
        with session(door,h,f"Coach{i}",signup=True):
            pass
    with closing(sqlite3.connect(h/"board.db")) as db,db:
        seconds=db.execute("SELECT days*86400 FROM seasons WHERE id=1").fetchone()[0]
        db.execute("UPDATE seasons SET start=start-?",(seconds,))
        db.execute("UPDATE season_games SET kickoff=kickoff-?",(seconds,))
    for path,p in run(h):
        deliver(m,hub,path)
    byes="SELECT club,week,mask FROM club_byes WHERE season=2 ORDER BY club,week"
    assert query(m,byes)==query(h,byes) and query(h,byes)
    assert query(m,"SELECT count(*) FROM entries WHERE season=2 AND club<=0")==[(0,)]
    with login(m,rookies=(4,)) as screen:
        screen("l","Page 1")
        page=screen("s","Page 1")
        days=query(m,"WITH d(i) AS (VALUES(0),(1),(2),(3),(4),(5),(6)) "
                     "SELECT strftime('%m-%d',s.start+i*86400+43200,'unixepoch') "
                     "FROM seasons s JOIN club_byes b ON s.id=b.season JOIN clubs c ON c.id=b.club,d "
                     "WHERE b.season=2 AND b.week=0 AND c.coach=(SELECT team FROM net_login) AND mask&(1<<i) ORDER BY i")
        assert len(days) in (2,3) and "Your byes (UTC) "+" ".join(d[0] for d in days) in page
        screen("q","Return to BBS")

# A scheduled run consumes delivered .msg files and their separate attachments,
# plays due games, and exports the reply. Model only the FTN transport here.
def cycle(board, success=True):
    os.environ["SCRAP_LEAGUE_CONFIG"]=str(board/"sysop.db")
    return command("--league","winter","run",success=success)

def transport(source,dest):
    delivered=[]
    for path in sorted((source/"m").glob("*.msg")):
        msg=bytearray(path.read_bytes())
        flags=int.from_bytes(msg[186:188],"little")
        if not flags&0x100: continue
        subject=bytes(msg[72:144]).split(b"\0")[0]
        attachment=Path(os.fsdecode(subject[1:] if subject.startswith(b"^") else subject))
        payload=attachment.read_bytes()
        packet=json.loads(payload[12:12+int.from_bytes(payload[8:12],"little")])
        prefix=b"" if packet["source"]==hub else b"^"
        assert subject==prefix+os.fsencode(source/"o"/attachment.name)
        assert msg[190:].split(b"\r").count(b"\x01FLAGS KFS")==int(packet["source"]==hub)
        if prefix:
            # An incoming subject can retain the caret but lose the sender's path.
            msg[72:144]=(prefix+os.fsencode(attachment.name)).ljust(72,b"\0")
        local=dest/"in"/attachment.name.lower()
        local.write_bytes(payload)
        # Exercise both complete stored headers and tossers that only
        # preserve zones and points in INTL, FMPT and TOPT.
        if packet["kind"] in ("join","films"):
            msg[176:184]=bytes(8)
        msg[186:188]=(flags&~0x100).to_bytes(2,"little")
        destmsg=dest/"m"/f"{1000+int(path.stem)}.msg"
        assert not destmsg.exists()
        destmsg.write_bytes(msg)
        delivered.append((packet,destmsg,local))
        path.unlink()
    return delivered

with tempfile.TemporaryDirectory(prefix="sl-cycle-") as tmp:
    h,m=(Path(tmp)/d for d in ("h","m"))
    for board,addr in ((h,hub),(m,remote)):
        board.mkdir()
        for d in ("in","m","o"): (board/d).mkdir()
        setup(board,addr)
        os.environ["SCRAP_LEAGUE_CONFIG"]=str(board/"sysop.db")
        options="y\nf\n" if board==h else "\n\n"
        subprocess.run([sysop],cwd=board,input="e\nwinter\nboard.db\nq\nm\nin\no\nm\n"+options+"q\n",
                       text=True,capture_output=True,check=True,timeout=10)
    with login(m,signup=True): pass
    cycle(m)
    incoming=transport(m,h)
    assert {packet["kind"] for packet,_,_ in incoming}=={"enroll","join"}
    _,joinmsg,joinfile=next(item for item in incoming if item[0]["kind"]=="join")
    saved=joinfile.read_bytes()
    joinfile.unlink()
    # Unrelated mail and a different league share the netmail directory.
    original=joinmsg.read_bytes()
    other=bytearray(original)
    other[36:72]=b"Sysop".ljust(36,b"\0")
    (h/"m"/"9100.msg").write_bytes(other)
    (h/"m"/"9101.msg").write_bytes(original.replace(b".WIN",b".ICE"))
    cycle(h,success=False)
    assert joinmsg.exists() and query(h,"SELECT count(*) FROM net_peer")==[(1,)]
    assert not query(h,"SELECT team FROM net_owner")
    joinfile.write_bytes(saved)
    # An envelope claiming a registered board cannot bypass the FTN origin.
    joinmsg.write_bytes(original.replace(b"2:20/2\r",b"2:20/9\r"))
    cycle(h,success=False)
    assert joinfile.exists() and not query(h,"SELECT team FROM net_owner")
    joinmsg.write_bytes(original)
    cycle(h)
    assert not joinmsg.exists() and not joinfile.exists()
    assert query(h,"SELECT board FROM net_owner")==[(remote,)]
    assert (h/"m"/"9100.msg").read_bytes()==other and (h/"m"/"9101.msg").exists()
    # A stray duplicate netmail can arrive after its file was already consumed.
    joinmsg.write_bytes(original)
    cycle(h)
    assert not joinmsg.exists()
    replies=transport(h,m)
    # The member's default settings require the envelope before accepting a file.
    _,envelope,attachment=replies[0]
    held=envelope.read_bytes()
    envelope.unlink()
    cycle(m)
    assert attachment.exists()
    envelope.write_bytes(held)
    cycle(m)
    assert not attachment.exists()
    with login(m) as screen:
        screen("w","Next robot")
        screen("h","[Z] cancel.")
        screen("l","press Enter alone")
        screen("13\r","Next robot")
        screen("q","Return to BBS")
    cycle(m)
    ((config,msg,file),)=transport(m,h)
    assert config["kind"]=="config"
    team=config["body"]["team"]
    # Mixed pickup also accepts a packet from a tosser that discards the envelope.
    msg.unlink()
    kickoff=int(file.stat().st_ctime)+1
    with closing(sqlite3.connect(h/"board.db")) as db,db:
        club,=db.execute("SELECT id FROM clubs WHERE coach=?",(team,)).fetchone()
        game,=db.execute("SELECT id FROM season_games WHERE ? IN (home,away) ORDER BY kickoff LIMIT 1",(club,)).fetchone()
        db.execute("UPDATE season_games SET kickoff=? WHERE id=?",(kickoff,game))
    time.sleep(max(0,kickoff+0.05-time.time()))
    cycle(h)
    lineup=query(h,f"SELECT CASE g.home WHEN {club} THEN hex(f.left_team) ELSE hex(f.right_team) END FROM season_games g JOIN fixtures f ON f.id=g.film WHERE g.id={game}")
    assert lineup==[(config["body"]["lineup"],)]
    results=transport(h,m)
    assert any(p["kind"]=="films" for p,_,_ in results)
    cycle(m)
    assert query(m,"SELECT id,hg,ag FROM net_film")==query(h,"SELECT id,hg,ag FROM net_film")
    assert query(m,"SELECT * FROM player_totals ORDER BY 1,2,3,4,5")==query(h,"SELECT * FROM player_totals ORDER BY 1,2,3,4,5")

# Direct pickup and distribution without any netmail directory. The FTN subject
# length limit does not apply to this board's outbound paths.
with tempfile.TemporaryDirectory(prefix="sl-direct-") as tmp:
    h,m=(Path(tmp)/d for d in ("h","m"))
    out="long outbound directory for direct game packet delivery"
    for board,addr in ((h,hub),(m,remote)):
        board.mkdir()
        for d in ("in",out): (board/d).mkdir()
        setup(board,addr)
        os.environ["SCRAP_LEAGUE_CONFIG"]=str(board/"sysop.db")
        subprocess.run([sysop],cwd=board,input=f"e\nwinter\nboard.db\nq\nm\nin\n{out}\nnone\nq\n",
                       text=True,capture_output=True,check=True,timeout=10)
    sent=m/out/"SW010001.WIN"
    assert cycle(m).decode().splitlines()==[f"{hub} {sent}"]
    assert not cycle(m) and sent.exists() and not list(m.rglob("*.msg"))
    raw=sent.read_bytes()
    packet=json.loads(raw[12:])
    incoming=h/"in"/sent.name.lower()
    other=incoming.with_suffix(".ICE")
    other.write_bytes(raw)
    incoming.write_bytes(raw[:10])
    cycle(h,success=False)
    assert incoming.exists() and not query(h,"SELECT * FROM net_peer")
    # Reject a mismatched packet header, even with a valid registered filename.
    for changes in (dict(source=scout),dict(dest=remote),dict(board=2),dict(league="ICE")):
        header=json.dumps({**packet,**changes}).encode()
        incoming.write_bytes(raw[:8]+len(header).to_bytes(4,"little")+header)
        cycle(h,success=False)
        assert incoming.exists() and not query(h,"SELECT * FROM net_seen")
    unknown=h/"in"/"SWZZ0001.WIN"
    unknown.write_bytes(raw)
    incoming.write_bytes(raw)
    result=cycle(h,success=False)
    reply,=(h/out).iterdir()
    assert result.decode().splitlines()==[f"{remote} {reply}"]
    assert unknown.exists() and other.exists() and not incoming.exists()
    assert query(h,"SELECT address FROM net_peer")==[(remote,)]
    unknown.unlink()
    incoming.write_bytes(raw)
    assert not cycle(h) and not incoming.exists() and other.exists()
    assert not list(h.rglob("*.msg"))
    delivered=m/"in"/reply.name
    delivered.write_bytes(reply.read_bytes())
    command("run",m/"board.db",m/"in",m/out,"NONE")
    assert not delivered.exists() and query(m,"SELECT source FROM net_seen")==[(hub,)]

# A 71-byte path fits a FrontDoor subject, but the Binkley caret takes a byte.
with tempfile.TemporaryDirectory(prefix="sl-len-") as tmp:
    board=Path(tmp).resolve()
    for d in ("in","m"): (board/d).mkdir()
    setup(board,remote)
    os.environ["SCRAP_LEAGUE_CONFIG"]=str(board/"sysop.db")
    def configure_outbound(length,mailer,register=False):
        name="SW010001.WIN"
        out="x"*(length-len(os.fsencode(board/name))-1)
        (board/out).mkdir(exist_ok=True)
        if register:
            keys=f"e\nwinter\nboard.db\nq\nm\nin\n{out}\nm\nn\n{mailer}\nq\n"
        else:
            keys=f"m\no\n{out}\nm\n{mailer}\nq\nq\n"
        subprocess.run([sysop],cwd=board,input=keys,
                       text=True,capture_output=True,check=True,timeout=10)
        return board/out
    for limit,mailer,prefix in [(70,"BINKLEY",b"^"),(71,"FRONTDOOR",b"")]:
        if not prefix: command("resubmit",board/"board.db")
        rejected=configure_outbound(limit+1,mailer,register=bool(prefix))
        cycle(board,success=False)
        assert not list(rejected.iterdir()) and not list((board/"m").iterdir())
        accepted=configure_outbound(limit,mailer)
        cycle(board)
        msg,=(board/"m").glob("*.msg")
        packet,=accepted.iterdir()
        assert msg.read_bytes()[72:144]==prefix+os.fsencode(packet)+b"\0"
        msg.unlink()
        packet.unlink()
