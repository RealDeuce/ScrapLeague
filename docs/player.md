# Player guide

You coach three robots on a 25×13 pitch. The team that puts the steel ball in the opposing goal more often over 144 turns wins. You make the decisions in the workshop. Your robots can play a scheduled match while you’re logged off.

## Your first visit

Use an 80-column, 24-row ANSI terminal with CP437 graphics. Press **Enter** or **Space** at the title screen to play. The clubhouse **?** opens the coach’s notes. Enter your public coach and team names, then name all three robots. Names can use up to 35 printable CP437 characters. Choose a unique team name. Capitalization counts as the same name, including accented CP437 letters. The five computer team names are reserved. Coach and robot names can repeat. Use the same BBS login on later visits. Name each replacement robot on your next visit. Films and statistics keep the veteran’s name and unit number.

On an InterBBS member board, finishing registration sends your entry to the league hub. The hub confirms team names in arrival order. If another team has already claimed yours, the door asks for a replacement when the reply arrives. Your coach, robots, and workshop edits stay with you. An accepted team name is permanent. You can work on your team while the schedule and scouting archive travel back from the hub. One coach on your BBS is enough to compete against the whole league.

## Try an order and see what it did

1. Press **S** in the clubhouse and choose a practice opponent. All five are available throughout the season, even when the league is full of human teams.
2. Open the film with **R** for your latest game or **L → F** for the archive. A member BBS requests practice games from the hub. The film becomes available after the return mail arrives.
3. Select your keeper with **1** if you are the home team or **A** if you are away. **Space** plays or pauses at four turns per second. **N/P** step forward and back, **G** finds the next goal or full time, and **K** returns to kickoff. Inspect a turn to see the rule your robot followed and its outcome. The opposing robots show their position, magnet, and scrap load.
4. Press **W** in the clubhouse. Choose the keeper’s third rule, **Loose ball → Chase**, and change its radius. Choose **0 — Empty** to clear a rule slot. Rules run from the top down, so put a specific situation above **Always**. **H** sets the robot’s starting square, **P** fits a part, and **N** moves to the next robot.
5. Try your changes against a practice team with **S**. When you're ready, exit the door to submit your workshop lineup, or use **O** to submit it while you're still in the clubhouse.

## Practice opponents

| Team | What to watch on film |
| --- | --- |
| Washington Generals | A pressing defender and an early shot from the striker. |
| Flying Fathers | A striker carrying down the lower wing while the defender stays close to home. |
| The King and His Court | A pass under pressure and a second runner moving into space. |
| Lashings World XI | A defender holding the upper channel and reacting to passes. |
| Barbarian F.C. | Two staggered runners carry forward and offload when they read a tackle. |

The fifth team takes its name from the invitational rugby union club founded in 1890. [Barbarian F.C. club history](https://www.barbarianfc.co.uk/our-club/)

## Reading the film

The home team attacks right toward Y5–Y9. The brackets mark the robot under inspection. Select **1–3** for the home team or **A–C** for the visitors. The ball is Θ and scrap is ▒. The scoreboard shows possession and the game seed.

Seeking or inspecting pauses playback. After a goal the score holds while the robots return to their starting squares and the ball returns to centre. At full time, press **Space** to watch again.

If your local terminal shrinks below 80×24 during playback, enlarge it and press **Space** to redraw the paused film. Press **Space** again to resume. If the BBS reports a smaller screen than you have, press **Space** at the size warning to continue.

## Fit parts

Open **W → P** to fit a drive or magnet to the selected robot. Several robots can use the same part. Their combined equipment must fit within 17 weight and 15 power. Refitting is free and preserves the robot’s learned skills.

**Stock** is the basic magnet. It handles the ball and picks up scrap while switched on. Swapping a striker’s Coil for Stock gives up the extra kick range and frees 1 weight and 3 power for the rest of the team.

## Switch team playbooks

Press **B** in the clubhouse. You have six private slots from signup. Slot 1, **Default**, starts with your current workshop orders. Select an empty slot and name it to copy your active book, then edit the copy in **W**. Selecting a saved slot switches all three robots’ rules and starting squares together. Fitted parts and training follow the robots across books.

**R** renames the active book. **X** clears a saved slot so you can use it for another copy. Scrimmages use the active book immediately. Leave the book you want for league play active when you exit.

## What to watch on the pitch

A robot with its magnet on can carry the ball and collect scrap. Scrap weighs it down and shortens its kicks. An **Avoid scrap** route can keep the magnet on while going around a pile. **Direct** lets the robot cross it. A pass aims for the teammate furthest upfield. A keeper guarding home shifts across the goal mouth with the ball.

### Your starting orders

The workshop saves each completed edit. Both teams write positions from their own goal at A5–A9.

- The **keeper at A7** passes forward, guards against enemy possession, chases a loose ball within two squares, and otherwise guards. While guarding, the keeper tracks the ball across the goal mouth in proportion to its row. A stationary guarding keeper catches a shot that crosses its square.
- The **striker at I6** carries up its home row while avoiding scrap, runs ahead when a teammate carries, and otherwise chases.
- The **defender at E9** passes forward, tackles an opposing carrier anywhere, chases a loose ball within two squares, and otherwise guards E9.

The Washington Generals start their striker at I5 and use Drive / shoot. Shots aim at the closest goal row and have a 1-in-12 chance to drift one row.

### Movement and takeaways

Give a keeper **Loose ball within 4 → Chase ball, avoid scrap**. Each turn it finds a short path through clear squares with its magnet on. If the ball is on a pile, it waits alongside it. A direct chase can take the ball and the scrap together. For a winger, **Ally carries → Run ahead of ball** tracks a point two columns ahead of the ball in the winger's starting row, ready to receive.

For a takeaway, give a defender **Enemy carries within 3 → Chase ball / tackle**. The radius decides when the rule can match. If the opponent still holds the ball after movement, a chaser one square north, south, east, or west gets a tackle attempt. With equal grip, the chance is 2 in 6. Tracks and Clamp each add one point of grip, helping both the tackler and the carrier. Every eligible tackle has at least a 1-in-6 chance, even a rookie wing against a Tracks/Clamp carrier.

To block a shooting or passing lane, set the outfield defender's home square in the lane and give it **Enemy carries → Guard home**. An occupied square blocks movement. When a kick crosses that square, a defender there with its magnet on has a 3-in-6 chance to intercept, rising to 4 in 6 with Clamp. **Go to square** switches the magnet off. In your match film, inspect the defender for **Won tackle** or **Intercepted kick** to see which kind of takeaway it made.

### Reading the opponent

Possession sets the order each turn. The defense chooses its opening plays. The attacking robots read those defenders and commit to their actions. Each defender then gets one reaction to the committed attack before movement and kicks resolve. On a loose ball, both sides use their ordinary rules.

- **On attack**, **Being tackled** reads a defender chasing the carrier. **Blocked** reads a defender cutting off the pass, occupying the square directly upfield of the carrier, or covering the shot or forward-pass lane with its magnet on. **Blocked or being tackled** accepts either.
- **On defense**, **Opponent will pass** reads the carrier preparing a pass. **Opponent will move** reads an attacker trying to change squares. **Opponent pass or move** accepts either. The first matching defensive reaction can switch the defender to **Tackle carrier** or **Cut off pass**. Without a matching reaction it follows its opening instruction.

For example, a defender opens with **Enemy carries → Chase ball / tackle**. The carrier's **Being tackled → Pass forward** rule beats its usual drive. The defender's **Opponent will pass → Cut off pass** reaction then moves it toward the nearest square on the expected pass path, magnet on. A defender already on that path holds position. The usual interception odds apply.

Each robot starts with **offensive read 1** and **defensive read 1**. It can read opponents one square north, south, east or west. In **W → T**, train **O** for offense or **D** for defense. Each credit extends that skill by one square, first to two, then to three. Count distance from the reader to the opponent at the start of the turn. The editor's optional ball-distance limit is a separate condition. Both skills retire with their player.

## Seasons, upgrades, and scouting

A six-team season lasts fourteen days. Everyone in the opening draw plays each opponent once at home and once away. The league draws practice teams at random to fill a six-team field. With six or more coaches, everyone in the opening draw is human. In an odd field, one coach gets a third bye each full week and everyone else gets two. The extra bye rotates. In **L → S**, your bye dates are shown in UTC for the week of the first game on the page. Larger draws and rescheduled games can extend the season.

A win earns three points and a draw earns one. Goal difference breaks ties, followed by goals scored. Only league games count toward the standings.

Joining mid-season? You start with the full parts budget. Press **E** to pick your first exhibition opponent. After that kickoff, you get one league game each remaining game day. Opponents can include lower-ranked coaches who have recently sent game orders and returning computer teams. Check **L → S** for dates in UTC. Bye days stay fixed. The opponent and kickoff are locked in 24 hours before the game.

At kickoff your team plays the latest lineup the league has received. It keeps playing that lineup until you send another. **O** shows the next scheduled opponent and kickoff. Submit from there to confirm your orders, even if you want the same lineup again. Exiting automatically submits any changes. On InterBBS, allow time for your orders to reach the hub.

### Training and retirement

Each team earns one training credit after completing one-third of its own scheduled league games and another after two-thirds, rounding up. In a six-team opening draw a full schedule has ten games, with credits after games 4 and 7. Any league result counts, including games played offline. Unspent credits carry into future seasons.

In **W** Workshop, select a robot with **N** and press **T** to see your balance and milestones. One credit teaches **Long pass** (one extra square of pass range) or **Scrap traction** (carry one extra piece before movement slows). A player can learn each of those skills once. **E** expands the selected player’s playbook from four to five slots for one credit, then from five to six for one more. Use the slot number in the workshop to write an instruction. Put situational instructions above an unconditional **Always** rule so they get a chance to run. Training applies immediately in the workshop, goes to the league with your next lineup submission, and survives equipment changes.

At season close each participating squad retires its oldest robot. Initial unit numbers break the seniority tie. The rookie gets a new unit number, skids and a stock magnet. Fitted hardware and learned skills leave with the veteran. Starting positions and playbooks belong to the coach. A rookie starts with four slots. Saved instructions in slots five and six appear as inactive until the rookie unlocks each slot. The workshop shows who retires next, and the same team weight and power budgets apply to refits.

### Scouting and records

Use **L → T** for standings, **S** for kickoffs, **F** for films, **C** for the InterBBS cup on networked boards, **U** for individual records, and **H** for lifetime team records. **B/L** changes season and **P/N** changes page. You can scout the current season and the two preceding seasons. Try following the opposing striker for a possession, then rewind and watch the defender who made the pass possible.

Select a numbered game in the schedule, film archive, or cup to watch it. The archive includes other coaches’ exhibitions. Only a robot’s coach can see its rule numbers, conditions, and action traces.

On the league board, **U** shows individual records for the selected scouting season. League rows and InterBBS rows (identified by FTN address) show games, turns in possession, shots, passes, tackles won and goals. Unit numbers follow individual robots across seasons and into the playoffs. Robot slots 1, 2 and 3 start with units 1, 2 and 3, then receive units 4, 5 and 6 in turn.

**H** shows lifetime team wins, draws, losses, goals for and goals against. League, exhibition and playoff records have separate rows. Historical team totals continue after the corresponding films leave the scouting window.

**C** on the league board opens the InterBBS cup for that season. Each board qualifies its top two human finishers, or its sole coach in a solo league. The tournament uses their final published squads, with all parts and training locked before retirement. The hub sends full films to member boards for local scoring. See the [hub playoff procedure](coordinator.md#season-close-and-cup).
