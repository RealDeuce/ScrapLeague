# Scrap League

Scrap League is an asynchronous BBS door game about coaching three junkyard robots. Two teams, two goals, one steel ball. Every robot has a magnet. Switch it on to grab the ball and you can pick up half the scrap on the pitch with it. Switch it off at the right moment and what looked like a fumble becomes a pass.

You write the playbook and your robots play scheduled games while you’re offline. Watch a replay to see which order sent your keeper chasing a loose ball, change the rule, then try it against one of five practice teams.

## Guides

- [Player guide](docs/player.md) — join a team, test orders, scout games, and train robots.
- [BBS sysop guide](docs/sysop.md) — install the door, join a hub, and route FTN attachments. [Command reference](docs/sysop.md#command-reference)
- [League coordinator guide](docs/coordinator.md) — admit boards, run the shared season and playoffs, and recover missing mail.

## Try the Windows build

Sign in to GitHub and open the newest **main** run under [Build and test](https://github.com/RealDeuce/ScrapLeague/actions/workflows/ci.yml?query=branch%3Amain). Under **Artifacts**, download **ScrapLeague-Windows-x64**. Each new main run removes the previous download and publishes the next one after the Windows tests pass.

Extract the ZIP into a writable directory. Run the following command in PowerShell from that directory.

```powershell
.\scrap-league.exe -LOCAL -USERNAME Wrench
```

The ZIP includes the door, sysop console, FTN worker, and their guides. The first local game creates its databases in the working directory.

## Coach your first game

Use an 80×24 ANSI terminal with CP437 graphics. Press **Enter** at the title screen, choose a coach name and a unique team name, then name your three robots.

1. Press **S** to play a practice scrimmage. On an InterBBS member board, the hub returns the film on the next exchange.
2. Press **R** to review your latest game. **Space** plays or pauses. Select **1–3** for the home team or **A–C** for the visitors to inspect a robot.
3. Press **W** to edit your orders. Try changing the keeper’s third rule to limit how far it chases a loose ball. Play another scrimmage to see the effect.
4. Open **L** to check the schedule and scout opponents. **O** submits your lineup immediately. Leaving the door also submits any changes.

## Run the door on a BBS

A local league starts when the first coach joins. Computer teams fill the opening draw to six teams. The door catches up on scheduled games when a coach enters. For an optional nightly run, use `scrap-league --maint`.

For InterBBS play, use `scrap-sysop` to host or join a league and [set up packet delivery](docs/sysop.md#wire-up-the-mailer). The hub runs the games on one shared schedule. Each BBS receives the films and calculates its records locally. Schedule `scrap-net --league winter run` for a league named `winter`.

For a [source build](docs/sysop.md#install-the-door-and-worker), install the programs and guides with `cmake --install build --config Release --prefix /opt/scrap-league`. Choose your own prefix and keep the league databases in a separate writable directory, such as `/bbs/sl`.

Select the league registered in the local sysop console and pass the node's OpenDoors drop file.

```sh
cd /bbs/sl
/opt/scrap-league/bin/scrap-league --league winter -D /bbs/node1/door32.sys
```

To create and name the default local league, choose **D** in `scrap-sysop`. A launcher without `--league` uses `SCRAP_LEAGUE_DB` or the default `scrap-league.db` in its working directory.

OpenDoors handles the caller connection and return to the board. The game
identifies a coach by the caller's handle, falling back to the caller name.
