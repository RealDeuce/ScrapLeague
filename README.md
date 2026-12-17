# Scrap League

Scrap League is an asynchronous BBS door game about coaching three junkyard robots. Two teams, two goals, one steel ball. Every robot has a magnet. Switch it on to grab the ball and you can pick up half the scrap on the pitch with it. Switch it off at the right moment and what looked like a fumble becomes a pass.

## Guides

- [Player guide](docs/player.md) — join a team, test orders, scout games, and train robots.
- [BBS sysop guide](docs/sysop.md) — install the door, join a hub, and route FTN attachments. [Command reference](docs/sysop.md#command-reference)
- [League coordinator guide](docs/coordinator.md) — admit boards, run the shared season and playoffs, and recover missing mail.

In a hub league, all boards share one schedule. Joining sends a registration to the hub. The hub runs every game and distributes playback to every participating BBS, where scores and player stats are derived from the film. Leaving the door submits changed orders. On a standalone board, submissions and scrimmages take effect locally.

## A day in the league

Yesterday your goalkeeper twice abandoned the goalmouth to chase a loose ball. Rewind the second goal and step through the play. The opposing striker dropped the ball on purpose. Your keeper followed its “pursue loose ball” instruction into the corner, and their winger scored. Today you give that instruction a four-square limit and run a scrimmage. If the keeper holds position, you might try the striker's trick in your own playbook.

A daily session should fit a scrimmage and about three games into 15–30 minutes. Before kickoff, fit the robots within a weight and power budget, assign positions, and edit short rules for each player. During the match, both teams act simultaneously from their playbooks. Afterward, pause, rewind, or advance a turn to see which instruction each robot followed.

The central balance goal is to reward accurate scouting. Many tactically distinct playbooks should each be the best answer to a recognizable opponent. A coach who correctly predicts that opponent’s orders and prepares the counter should win almost every game. A near miss should retain part of that advantage, with the expected win rate falling as the predicted and actual plays diverge. Judge similarity by what the robots do in the same game situations. With identical equipment, positions and orders, either side should be equally likely to win. Count draws separately when judging how often a counter delivers an outright win. Scouting should reward watching how the striker advances the ball and where the outfield defender challenges it. Two opponents with identical keeper orders should still call for different counters.

The interface fits a standard 80×24 ANSI terminal in CP437. The match view puts the pitch above a four-line scoreboard. A coach can select a destination on the pitch when writing a rule, then watch what the robot does when the ball, another robot, or a pile of loose metal gets in the way.

The playable pitch has a five-square goal. A keeper guarding home tracks the ball proportionally across the goal mouth. The striker shoots from its approach lane and can miss by one row. [Scouting benchmark](docs/balance.md#scouting-benchmark)

## A season worth playing

The design target is at least six months of daily play. Coaches start with the full parts budget. The long-term challenge is building a squad that can answer several styles of play within that budget. A heavy carrier can force a path through a crowded midfield, then lose its chance to pass as scrap builds up. A light winger can slip into space with its magnet off, provided a teammate can release the ball in time.

A solo coach can scout five computer teams with recognizable styles and test revised orders against them. League games use each coach’s latest submitted lineup, even while the coach is offline. A new coach can join a season in progress, field a full-strength team on day one, and learn a veteran's favorite trick from the replay.

The top human teams on each board qualify for a single-elimination InterBBS cup. Each side plays from its final published lineup and playbook, including the veteran who retires locally. Boards receive the bracket, public films and player statistics through FTN file attachments.

## First playable prototype

Start with one pitch, six robot parts, editable playbooks, a computer opponent, and repeatable exhibition matches with a replay you can step through. Playtest that small game for two weeks. On day fourteen, does a coach still spot something in a loss and want to change a rule before the next game? That is the first test of the six-month ambition.

## Try the Windows build

Sign in to GitHub and open the newest **main** run under [Build and test](https://github.com/RealDeuce/ScrapLeague/actions/workflows/ci.yml?query=branch%3Amain). Under **Artifacts**, download **ScrapLeague-Windows-x64**. Each new main run removes the previous download and publishes the next one after the Windows tests pass.

Extract the ZIP into a writable directory. Run the following command in PowerShell from that directory.

```powershell
.\scrap-league.exe -LOCAL -USERNAME Wrench
```

The ZIP includes the door, sysop console, FTN worker, and their guides. The first local game creates its databases in the working directory.

## Build and play

The prototype is a C11 door. It builds OpenDoors 6.3 from the existing
`~/src/OpenDoors` checkout and links against the system SQLite library.
The native FTN worker builds with C++17 and SQLite’s JSON functions.
With CMake, the compilers, and the development libraries available, run:

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
./build/scrap-league -LOCAL -USERNAME Wrench
```

For another checkout, pass `-DOPENDOORS_SOURCE_DIR=/path/to/OpenDoors`
when configuring. The build uses local sources throughout. Title and menu art
live in `art/` as editable CP437 ANSI files and are embedded when the door builds.

The local `scrap-sysop` console manages league selection, team removal and season changes. Use `scrap-league --league NAME` to launch a configured league, or `scrap-league --league NAME --maint` for unattended local or hub maintenance. [Sysop setup](docs/sysop.md#choose-leagues-for-this-bbs)

Press **Enter** at the title screen to enter the league. On your first visit, choose a public coach name, a team name, and names for
all three starting robots. Each name can use up to 35 printable CP437 characters.
Team names are unique across the league, including the five computer teams. The hub confirms InterBBS claims in arrival order. A coach whose first choice is taken picks another name on the same roster. Accepted names are permanent. Your BBS login brings you back to
the same team. When a season ends, name each new rookie on your next visit.
Films and statistics keep the veteran’s name with its original unit number.

Press **S** to choose a practice opponent for a 144-turn exhibition. All five
are available throughout the year, including when the league is full of human teams.

| Team | What to watch on film |
| --- | --- |
| Washington Generals | A pressing defender and an early shot from the striker. |
| Flying Fathers | A striker carrying down the lower wing while the defender stays close to home. |
| The King and His Court | A pass under pressure and a second runner moving into space. |
| Lashings World XI | A defender holding the upper channel and reacting to passes. |
| Barbarian F.C. | Two staggered runners carry forward and offload when they read a tackle. |

The fifth team takes its name from the invitational rugby union club founded in 1890. [Barbarian F.C. club history](https://www.barbarianfc.co.uk/our-club/)

In the film room,
**Space** plays or pauses at four turns per second. After a goal the score holds
while the robots return to their starting squares and the ball returns to
centre. Playback stops at full time. Press **Space** there to watch again.
**N** and **P** step through recorded turns, **G** jumps to the next goal or full time, and
**1–3** or **A–C** selects a robot on either team. Seeking or inspecting pauses playback. The scoreboard shows possession and the seed. For your own robots it
also shows the matching instruction and outcome. Scouting another team's
robot shows its position, magnet and scrap load. The CP437 pitch uses shaded nets, box-drawn markings, Θ for
the ball, and ▒ for scrap. Brackets identify the robot under inspection.

Press **B** in the clubhouse to switch between six named team playbooks, all
available from signup. An empty slot copies your active orders. Each book saves
the three starting squares and all three sets of rules. Equipment and training
stay with the robots. Book names and saved alternatives are private to the coach.

For a first coaching experiment, press **W**, choose the keeper's third
instruction, and change its loose-ball radius. In the clubhouse, use **S** for a fresh scrimmage against a practice team
and **R** to review the game afterward. The workshop saves each completed edit. Both teams
write positions from their own goal at A5–A9, and the film shows the home
team attacking right toward Y5–Y9 on the 25×13 pitch.

New coaches start with Team 3's rookie orders. The keeper at A7 passes forward,
guards against enemy possession, chases a loose ball within two squares, and
otherwise guards. While guarding, the keeper tracks the ball across the goal
mouth in proportion to its row. A stationary guarding keeper catches a shot
that crosses its square. The striker at I6 carries up its home row while
avoiding scrap, runs ahead when a teammate carries, and otherwise chases.
The defender at E9 passes forward, tackles an opposing carrier anywhere,
chases a loose ball within two squares, and otherwise guards E9. The Washington Generals
start their striker at I5 and use Drive / shoot. Shots aim at the closest
goal row and have a 1-in-12 chance to drift one row.

Movement rules can use **Direct** or **Avoid scrap**. For example, give a
keeper **Loose ball within 4 → Chase ball, avoid scrap**. Each turn it finds
a short path through clear squares with its magnet on. If the ball is on a
pile, it waits alongside it. A direct chase can take the ball and the scrap
together. For a winger, **Ally carries → Run ahead of ball** tracks a point
two columns ahead of the ball in the winger's starting row, ready to receive.

For a takeaway, give a defender **Enemy carries within 3 → Chase ball / tackle**.
The radius decides when the rule can match. If the opponent still holds the
ball after movement, a chaser one square north, south, east, or west gets a
tackle attempt. With equal grip, the chance is 2 in 6. Tracks and Clamp each
add one point of grip, helping both the tackler and the carrier. Every eligible
tackle has at least a 1-in-6 chance, even a rookie wing against a Tracks/Clamp carrier.

To block a shooting or passing lane, set the outfield defender's home square in the lane
and give it **Enemy carries → Guard home**. An occupied square blocks movement.
When a kick crosses that square, a defender there with its magnet on has a
3-in-6 chance to intercept, rising to 4 in 6 with Clamp. **Go to square**
switches the magnet off. In your match film, inspect the defender for
**Won tackle** or **Intercepted kick** to see which kind of takeaway it made.

For examples of how rookie orders fare against a packed goal or a strong opponent,
see the [matchup benchmarks](docs/balance.md#matchups-worth-checking).

### Reading the opponent

Possession sets the order each turn. The defense chooses its opening plays.
The attacking robots read those defenders and commit to their actions. Each
defender then gets one reaction to the committed attack before movement and
kicks resolve. On a loose ball, both sides use their ordinary rules.

- **On attack**, **Being tackled** reads a defender chasing the carrier.
  **Blocked** reads a defender cutting off the pass, occupying the square
  directly upfield of the carrier, or covering the shot or forward-pass lane
  with its magnet on. **Blocked or being tackled** accepts either.
- **On defense**, **Opponent will pass** reads the carrier preparing a pass.
  **Opponent will move** reads an attacker trying to change squares.
  **Opponent pass or move** accepts either. The first matching defensive
  reaction can switch the defender to **Tackle carrier** or **Cut off pass**.
  Without a matching reaction it follows its opening instruction.

For example, a defender opens with **Enemy carries → Chase ball / tackle**.
The carrier's **Being tackled → Pass forward** rule beats its usual drive.
The defender's **Opponent will pass → Cut off pass** reaction then moves it
toward the nearest square on the expected pass path, magnet on. A defender
already on that path holds position. The usual interception odds apply.

Each robot starts with **offensive read 1** and **defensive read 1**. It can
read opponents one square north, south, east or west. In **W → T**, train
**O** for offense or **D** for defense. Each credit extends that skill by one
square, first to two, then to three. Count distance from the reader to the
opponent at the start of the turn. The editor's optional ball-distance limit
is a separate condition. Both skills retire with their player.

Press **O** in the clubhouse to submit your workshop lineup for league play.
**R** opens the latest
game your team played, home or away. Each game record stores
both lineups, the seed and the rules version.

### League seasons and scouting

Press **L** in the clubhouse for the table, kickoff schedule and film archive.
The first coach starts the season. Every team in the opening draw plays every
other team at home and away. The draw randomly selects enough practice teams
to reach six entrants. Six teams play ten games apiece in fourteen days.
With six or more coaches, the opening draw is entirely human. In an odd
field, byes are staggered. In each full week of an odd draw one team takes a third bye and plays four
games, while the others play five. A different team takes the third bye each
week. The last week contains the remaining games. **L → S** shows your
bye dates in UTC for the week of the first game on each page.

A late entrant starts with the full parts budget. Choose **E** in the clubhouse
to book an exhibition for the first available kickoff, then play once on every
remaining game day. The scheduler favors lower-ranked coaches who have submitted
recent game orders, uses practice teams to fill gaps, and can extend the season
to preserve the original home-and-away games. Bye days stay fixed. Once the
24-hour orders window opens, the opponent and kickoff are fixed too.

Leaving the door submits workshop changes. **O** submits the same lineup immediately,
including when you want to confirm it for the next opponent. At each kickoff,
the league uses the latest submission it has received. InterBBS coaches must
allow time for delivery to the hub. The opening exhibition counts toward exhibition records.

A win earns three points and a draw earns one. Teams level on points are
ordered by goal difference and then goals scored. Only scheduled games
count. When the door opens or a coach updates a lineup, it resolves due
games from the previously published teams before accepting changes. A quiet
board catches up in calendar order, including missed season boundaries.

Each team earns one training credit after completing one-third of its own
scheduled league games and another after two-thirds, rounding up. In a
six-team opening draw a full schedule has ten games, with credits after games 4 and 7. Any league result
counts, including games played offline. Unspent credits carry into future
seasons.

In **W** Workshop, select a robot with **N** and press **T** to see your balance
and milestones. One credit teaches **Long pass** (one extra square of pass
range) or **Scrap traction** (carry one extra piece before movement slows).
A player can learn each of those skills once. **E** expands the selected
player’s playbook from four to five slots for one credit, then from five to
six for one more. Use the slot number in the workshop to write an instruction.
Put situational instructions above an unconditional **Always** rule so they
get a chance to run. Training applies immediately in the workshop, goes to the league with your next
lineup submission, and survives equipment changes.

At season close each participating squad retires its oldest robot. Initial
unit numbers break the seniority tie. The rookie gets a new unit number,
skids and a stock magnet. Fitted hardware and learned skills leave with the veteran. Starting
positions and playbooks belong to the coach. A rookie starts with four slots.
Saved instructions in slots five and six appear as inactive until the rookie
unlocks each slot. The workshop shows who retires
next, and the same team weight and power budgets apply to refits.

On the league board, **F** lists every completed game, including other
coaches' exhibitions. **B/L** selects an earlier or later season and **P/N**
pages through its films. Pick a numbered game to watch. The current season
and the previous two are available. A scout can see the ball and every
robot's movement, magnet and scrap; rule numbers, conditions and action
traces are visible only to that robot's coach. The film room plays ruleset 8 games.

### Player and team records

On the league board, **U** shows individual records for the selected scouting
season. League rows and InterBBS rows (identified by FTN address) show games,
turns in possession, shots, passes, tackles won and goals. Unit numbers follow
individual robots across seasons and into the playoffs. Robot slots 1, 2
and 3 start with units 1, 2 and 3, then receive units 4, 5 and 6 in turn.

**H** shows lifetime team wins, draws, losses, goals for and goals against.
League, exhibition and playoff records have separate rows. Historical team
totals continue after the corresponding films leave the scouting window.

**C** on the league board opens the InterBBS cup for that season. Each board
qualifies its top two human finishers, or its sole coach in a solo league.
The tournament uses their final published squads, with all parts and training locked
before retirement. The hub sends full films to member boards for local scoring. See the [hub playoff procedure](docs/coordinator.md#season-close-and-cup).

### BBS launch

Select the league registered in the local sysop console and pass the node's OpenDoors drop file.

```sh
cd /bbs/sl
/path/to/scrap-league --league winter -D /bbs/node1/door32.sys
```

To create and name the default local league, choose **D** in `scrap-sysop`. A launcher without `--league` uses `SCRAP_LEAGUE_DB` or the default `scrap-league.db` in its working directory.

OpenDoors handles the caller connection and return to the board. The game
identifies a coach by the caller's handle, falling back to the caller name.
