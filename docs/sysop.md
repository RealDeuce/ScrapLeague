# BBS sysop guide

A member BBS provides the door, saves its coaches’ workshop edits, and exchanges FTN file attachments with one league hub. Coaches on every member board play in the same season. The hub runs scheduled games, CPU practice scrimmages, opening exhibitions, and playoffs. Your BBS receives the films and calculates its records locally.

## Install the door and worker

On Windows x64, extract the **ScrapLeague-Windows-x64** download to a writable directory. Open PowerShell there and run `.\scrap-league.exe -LOCAL -USERNAME Wrench` to try a local game. Use the same username on later visits to return to your team.

For a source build, use CMake 3.20 or newer, Git, C11 and C++17 compilers, and system SQLite with JSON support. CMake uses `FetchContent` to fetch the OpenDoors revision pinned in `CMakeLists.txt` and links it statically into the door and sysop console. The door also contains the CP437 title and menu art.

Run these commands from the source directory. Replace `/bbs/sl` with your door directory. The BBS account needs write access there. For an offline build, add `-DFETCHCONTENT_SOURCE_DIR_OPENDOORS=/path/to/OpenDoors` to the configure command and use the pinned revision.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
cmake --install build --config Release --prefix /bbs/sl
```

CMake creates the door directory if needed and places the door (`scrap-league`), local console (`scrap-sysop`), FTN worker (`scrap-net`), three guides, and OpenDoors license directly in it. You can remove the source and build directories after installation. Use the same release on participating boards.

## Choose leagues for this BBS

Set the working directory for the sysop console, door nodes, and mail jobs to the door directory. Scrap League creates `scrap-sysop.db` there on first use. It holds the list of leagues, local door bans, and pending withdrawals. The console creates additional leagues’ databases in the same directory, using its launcher name (for example, `league-winter.db`).

```sh
cd /bbs/sl
./scrap-sysop
```

To try a local game, run `./scrap-league -LOCAL -USERNAME Wrench` from the same directory.

To upgrade, stop the door and mail jobs, close the console, and back up the databases. Repeat the build and install commands with the same prefix. Installation leaves the databases alone.

If the programs start in different working directories, you can point them all to the same file by setting `SCRAP_LEAGUE_CONFIG` to its absolute path, such as `/bbs/sl/scrap-sysop.db`.

- **D — Create or name the default local league.** Enter a launcher name such as `home`. The console creates `scrap-league.db` and registers it under that name in one step. If the door has already created the default league, **D** gives that league the chosen name and keeps its teams and history. Launch with `./scrap-league` or `./scrap-league --league home` from the door’s working directory. If you set `SCRAP_LEAGUE_DB`, use the same setting in the console and the door so both use the same default file. The default filename is reserved for local play.
- **L — Create local league.** Give it a launcher name such as `local`. The first coach starts the season. Entering the door plays due games. A local league needs only the door, its databases, and the sysop console for administration.
- **J — Join an InterBBS league.** Enter a launcher name such as `winter`, this board’s FTN address, the hub address, and the League ID and board number supplied by its coordinator. Repeat for each league. The launcher name is local to this BBS. The League ID identifies the competition in transit, including when two leagues use the same hub and member addresses.
- **H — Host an InterBBS league.** Enter this hub’s FTN address and choose a distinct League ID for each league on the hub. Use two or three ASCII letters or digits, such as `WIN`. The League ID is the complete packet extension. Setup converts letters to uppercase. Board 0 is the hub. Assign each member its own number from 1 through 1295 in the hub’s text directory. Give each member the hub address, League ID and its number.
- **E — Register an existing database.** Select the existing file and give it a launcher name. Existing FTN leagues keep their original mail identity. Launchers that already use `SCRAP_LEAGUE_DB` also register their database path on entry.

Create one BBS menu entry per league, using its launcher name before the usual OpenDoors options. The same caller can coach a different team in each.

```sh
./scrap-league --league local -D /bbs/node1/door32.sys
./scrap-league --league winter -D /bbs/node1/door32.sys
```

## Share a BBS between Windows and Linux

Use the same release on both hosts. Mount the same writable CIFS directory, for example as `S:\SL` on Windows and `/srv/sl` on Linux. Start both doors there or set `SCRAP_LEAGUE_CONFIG` on each host to its own path to the shared `scrap-sysop.db`. With the default local league, start in that directory or point `SCRAP_LEAGUE_DB` at the same league file on each host.

Create the league once. The directory stores league files and mail folders within its tree as relative paths. Each host resolves those paths from the location of `scrap-sysop.db`. Paths outside that tree are absolute. Both hosts share the same BBS login identities, bans, schedule, and packet sequence. Concurrent access requires working cross-host byte-range locks and consistent file contents on the share. Keep SQLite’s default rollback journal.

Run the FTN worker on the host running the mailer. The outgoing `.msg` names the attachment with that host’s absolute path. The receiver accepts either Windows or Linux path separators when locating an incoming attachment.

## Maintain a league

Local leagues catch up when a player enters. For an optional nightly job on a local league or hub, run `./scrap-league --league NAME --maint`. For the default league, run `./scrap-league --maint` from the door’s working directory.

Use **S** in the console to select a league, or open it directly with `./scrap-sysop --league local`.

- **R — Remove a team.** Select the team, choose the ban scope, and type `REMOVE` to confirm. The host settles games already due and cancels the team’s remaining games. Completed games and records remain available. Without a ban, the coach can register a fresh team. A league ban blocks that login in the selected league. A board-wide ban blocks the local BBS login across its leagues and withdraws its teams from each one. Members can withdraw their own teams. A hub can also remove a visiting team from its league.
- **F — Force a new season.** At a local league or hub, due games count, the remaining schedule closes, and the interrupted season sends no playoff qualifiers. Participating squads retire their oldest player and the new draw starts. An empty league waits for a coach. On a hub, the console separately asks whether to cancel earlier pending cups, including an unfinished bracket running on the hub. Completed cups and their films remain in the archive. Type `START` to confirm.

Board-wide bans take effect at the door immediately. If a league database is offline, the directory keeps its withdrawal for retry. Restore access and select **T** in the league directory. Each affected member queues a **remove** packet for its hub. The next mail run dispatches it. A delayed lineup submission cannot reinstate the old team.

## Wire up the mailer

In `scrap-sysop`, choose **M — FTN mail directories and delivery**. All leagues on this BBS share these settings. Create the directories first. An IREX setup might use these paths.

| Prompt | Example | Purpose |
| --- | --- | --- |
| Inbound game packets | `D:\IREX\IN` | Completed packets. Can be shared with other games. |
| Outbound game packets | `D:\SCRAP\OUTBOUND` | Scrap League’s own directory for outgoing packets. |
| FTN netmail directory or NONE | `D:\IREX\OUT` | Numbered `.msg` files. Can be shared with other games. |

After setup, open **M** and choose **I** for inbound, **O** for outbound, or **N** for netmail. The local editor starts with the saved path. Use the arrow keys, **Home**, **End**, **Backspace**, and **Delete** to edit it, or **Ctrl-U** to clear it. **Enter** saves the change immediately. **Esc** cancels. If the directory doesn't exist, correct the path and try again.

With a netmail directory configured, **D** changes direct pickup and **M** changes the outbound mailer. Press **Q** to return to the league directory.

If your tosser delivers only the game files, answer **Y** to accept packets without a `.msg`. The default **N** requires incoming file-attach netmail addressed to `Scrap League`. When a matching envelope is present, the worker checks its sender and destination even with direct pickup enabled.

Direct pickup checks the League ID, destination, sender address, registered board number, filename and rules version. A loose packet supplies its own sender address, so the worker cannot independently confirm its origin. Only allow trusted deliveries into the inbound folder. Stage transfers under a temporary name and rename them when complete. Keep private packets outside caller-accessible areas.

Choose the outbound mailer independently of inbound pickup. Both file-attach modes write a numbered `.msg` and ask the mailer to delete the packet after successful transmission. Choose the convention your mailer or packer understands.

| Outbound mailer | What the worker writes |
| --- | --- |
| **B — Binkley** (default) | A `^` before the absolute packet path in the subject, with no `FLAGS KFS`. |
| **F — FrontDoor/Attach** | The absolute packet path in the subject and a [`FLAGS KFS` control line](http://ftsc.org/docs/fsc-0053.002) in the body. |
| **N — None** | Only the packet. Your automation handles delivery and removal. |

For a [Binkley-style outbound](http://ftsc.org/docs/fts-5005.003), your packer converts the file-attach message into a flow-file entry. Scrap League does not write `.flo` files directly.

If you never use `.msg` files, enter **NONE** at the netmail directory prompt. This selects direct pickup and **None** outbound together.

Add one command per league to your polling job, for example every 15 minutes before polling the other boards.

```sh
./scrap-net --league winter run
```

The worker imports waiting packets, plays due games and playoffs on the hub, and dispatches replies or local submissions. It runs normally before kickoff. Successful imports are removed after commit. Rejected or incomplete deliveries stay in place for retry. The worker reports errors with a nonzero exit status while continuing to process other deliveries. Ordinary netmail and other leagues’ packets stay in their queues.

With **None** outbound, standard output lists each newly dispatched packet as the destination FTN address, one space, then the absolute path. Split only at the first space. For example, a hub might print `777:777/2 D:\SCRAP\OUTBOUND\SW000001.WIN`. Save these lines for your delivery job even when another packet failed. Later runs leave previously dispatched files alone. The packet header also contains the `dest` address.

For example, `SW010001.WIN` is board 1’s first packet in league `WIN`. The two characters after `SW` encode the sender number in base 36. The next four encode its sequence. Each position can use all 36 letters and digits. A retry keeps its original name. The sender stops at sequence 1,679,615 to prevent reuse. Keep each board’s league database and its sequence together when moving it. A restored older backup needs a sequence above the last one used before resuming mail.

The 72-byte subject reserves one byte for the terminator. **FrontDoor/Attach** allows a 71-byte absolute packet path. **Binkley** allows 70 bytes because of the `^`. With a three-character League ID, that leaves 59 or 58 bytes respectively for the outbound directory including its trailing separator. **None** has no FTN subject limit.

For a one-time override, use `run INBOUND OUTBOUND NETMAIL` to require incoming netmail and send with **Binkley**, or `run INBOUND OUTBOUND NONE` for direct pickup and packet-only output. Omit all three arguments to use the saved settings.

Joining through the console queues a board enrollment. The hub’s next `./scrap-net --league NAME run` sends the scouting catalog and a separate attachment containing all available films for that BBS, even before its first coach joins. After enrollment, each run queues one film attachment per board with new games, containing only the games since its last queued film. A coach’s registration or lineup edit preserves that position. When a coach registers, the board queues a team join and the hub sends the updated schedule. Films can arrive before the schedule. Once both arrive, the league board links the film to its kickoff and shows the score. The public replay includes every turn. A team’s own board also receives the match-time lineup for its coach’s rule inspector.

## Check operation and recover

Log in, register, and exit. Run the worker and check for an outbound packet to the hub. After importing the reply, **L → S** should show the hub’s schedule. Request a practice scrimmage and check **R** after the next mail exchange.

If a join or configuration was lost, requeue each local team’s most recently submitted revision, then run the worker. This also requests a fresh scouting archive.

```sh
./scrap-net --league winter resubmit
./scrap-net --league winter run
```

Back up the board directory and every league database with SQLite’s backup facility or with all writers stopped. It holds local identities, training, revision numbers and the pending queue. Preserve unsent mail and attachment files. Coordinate a restore with the hub if the backup predates a submitted revision, since the hub retains the highest revision for each team.

## Command reference

| Command | What it does |
| --- | --- |
| `scrap-net --league NAME run [INBOUND OUTBOUND NETMAIL]` | Import packets, play due games on the hub, and dispatch outgoing packets. Use `NONE` in place of `NETMAIL` for a packet-only override. |
| `scrap-net --league NAME resync MEMBER-ADDRESS` | On the hub, reset that member’s film position. The next run sends it the catalog and full archive. |
| `scrap-net --league NAME resubmit` | On a member, re-enroll and queue each local team’s last submission. Re-enrollment also requests the catalog and full film history. |
| `scrap-net --league NAME receive SENDER ATTACHMENT` | Import one attachment into this league. Supply the sender’s FTN address from its netmail. The caller retains the input files. |
| `scrap-net deliver SENDER ATTACHMENT` | Import one attachment, looking up its league in the BBS directory from the envelope and FTN sender. The caller retains the input files. |
| `scrap-net init DATABASE LOCAL HUB LEAGUE-ID BOARD-NUMBER` | Set up an FTN league database directly. A member queues its enrollment. Use **E** in the console to register the file under a launcher name. |
| `scrap-league [--league NAME] --maint` | Play due games on a local league or hub and exit. Omitting the league selects the default local league. |
| `scrap-sysop --league NAME --maint` | Run maintenance for the named league, then retry pending board-wide withdrawals. |

For `run`, `resync`, `resubmit`, `receive`, and `init`, the worker accepts either `scrap-net --league NAME COMMAND ...` or `scrap-net COMMAND DATABASE ...`. Use `scrap-net --help` or `-h` to list its commands. [Hub archive recovery](coordinator.md#repair-a-missing-archive)
