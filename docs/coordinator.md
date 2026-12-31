# League coordinator guide

The hub owns the shared competition clock, draw, accepted team orders, and results. Its local callers use the same door as member callers. One hub serving two local coaches and several single-coach boards runs one combined table. Computer teams fill the opening draw to six entrants when needed.

## Bring up a league

Open `scrap-sysop` and choose **H — Host an InterBBS league**. Give the league a local launcher name, the hub FTN address, and a League ID. Choose two or three ASCII letters or digits for the League ID. For example, `WIN` gives the mailer wildcard `SW*.WIN`. Choose a distinct ID for each competition sharing a mail feed. Give each member sysop the hub address, the ID, and their assigned board number. The example below assumes a league named `winter` at hub `1:100/1`. [Sysop setup and league selection](sysop.md#choose-leagues-for-this-bbs)

The hub console shows the board directory path, for example `league-winter.nodes` beside `league-winter.db`. Setup creates its first line. Add one line per new member before it sends its first packet. Board numbers are decimal, with 0 reserved for the hub and 1–1295 available for members. Keep each number assigned to the same BBS throughout the league. For example:

```text
0 1:100/1
1 1:100/2
2 2:200/20.3
```

Save a complete replacement of the file before the next mail run. For unattended edits, write a temporary file beside it and rename it into place. The hub rereads the file during mail processing. It accepts enrollment when the sender address and claimed number match. Removing a member line disables new mail exchange with that board. Its number stays reserved. Restore the same line and re-enroll the board to resume. A member uses only its own assigned number and the hub address. The hub sends those two directory entries with scouting updates and the member refreshes its local `.nodes` copy automatically. Each BBS maps its local logins to permanent team IDs, so two boards can both have a coach named Wrench.

## Process a mail cycle

Schedule **run** from the door directory even on days when nobody logs in. It imports league packets, settles scheduled games, and dispatches replies in one pass. Each BBS can [configure its own mail delivery](sysop.md#wire-up-the-mailer). If you accept packets without netmail, restrict inbound access to trusted feeds. The hub can match the packet’s claimed address and board number against the directory, but only a mail envelope supplies a separate sender address.

```sh
./scrap-net --league winter run
```

The first team to claim a name at the hub keeps it. If another board submits the same name, the hub returns the catalog and the coach can choose a replacement at their BBS. The replacement keeps the same team ID.

When a BBS enrolls, the next hub outbound run queues the schedule, public names, and playback archive, even if the board has no coaches yet. When a coach joins that league, the hub sends the updated draw to participating boards and continues sending films from each board’s last queued game. Each team configuration carries an increasing revision. Delayed older revisions leave the newest accepted orders in force. The hub processes deliveries in local arrival order. It settles kickoffs due at the time each complete delivery arrived before applying that edit, then plays games due through the current time. A completed game keeps its result. Training belongs to permanent unit numbers. If a packet crosses a season boundary, the hub applies the retirement before using that lineup.

On `scrap-net --league NAME run`, each member with new games gets one film attachment containing every game after its last queued game ID, in order. A board already caught up gets no film attachment. Enrollment and explicit archive recovery start that board at the first game. The attachment contains an eight-byte `SLNET002` signature, a four-byte little-endian JSON header length, and the header itself. A film packet lists each game and its playback length in the header, followed by the uncompressed binary films in that order. Each film records the starting formation and eight scrap locations, then six robot events per turn, with extra bytes for pickups, reads, loose-ball movement and fresh scrap after a goal. Each board reconstructs the score and individual statistics from possession and recorded outcomes. Packet IDs and game IDs make retries safe. A new board receives the historical games needed to rebuild lifetime records. The player-facing archive exposes the current season and the two preceding seasons.

## Season close and cup

The first admitted coach starts a draw of at least six teams. Five practice teams are available to fill a small draw. With six or more coaches, the opening draw is entirely human. Each original pair plays home and away. In an odd field, each full week assigns one team four games and the others five, rotating the extra bye. The closing week fits the outstanding games. The hub distributes each team's published byes with the schedule and protects them during late admissions. Fourteen days is the minimum. The hub extends the season to fit all original pairings and late-entry games.

A late entrant may choose an opening exhibition, followed by one league game each remaining game day. The hub favors opponents who recently submitted lineups ahead of kickoff, spreads extra games among established coaches, and uses practice teams to fill vacancies. The opponent and kickoff are fixed during the last 24 hours. At kickoff the hub plays the newest team revision it has received. Later revisions apply to upcoming games. A submission during the final 24 hours also counts as recent coaching activity for that game. At season close the hub freezes the finishing squads before replacing the oldest robot on each participating team.

The hub runs the cup automatically during mail processing. The cup takes up to two human finishers per BBS in league-table order. First-place qualifiers are seeded ahead of second-place qualifiers, with board address as the tiebreaker. Byes fill the first round. A level regulation match goes to a shootout. Each playoff game uses the frozen roster including its parts, training and orders. The next regular season can already be underway when a member receives the final. Coaches find the bracket and films under **L → C** for the season that just ended. A bracket needs at least two qualifiers.

To cut a season short, use **F** on the hub’s sysop console. The interrupted season skips qualification. Choosing to cancel pending cups also withdraws earlier qualifiers awaiting a bracket. During a hub bracket the worker checks for cancellation between matches. It rolls back the unfinished bracket and its stats. Completed brackets retain their results.

## Repair a missing archive

Requeue the catalog and full film history for one participating board, then dispatch. A member that already has some games can import the entire replay stream again without doubling any score or player total.

```sh
./scrap-net --league winter resync 1:100/2
./scrap-net --league winter run
```

For a missing configuration, the member sysop can run **resubmit**, followed by **run**. This re-enrolls the board, requests its full archive, and resends its teams’ last submissions. Inspect the worker’s exit status and mailer logs after a delivery failure. Keep private queues and attachments until the mailer confirms transfer. Back up the authoritative database, including frozen playoff rosters, revision tracking, and delivery cursors. A member’s scouting archive carries only the private lineups belonging to that board.
