# Working on Scrap League

Read [README.md](README.md) for the game design and prototype scope. The prototype uses C11, OpenDoors, and SQLite. InterBBS playoffs use sysop-managed FTN netmail file attachments.

## Gameplay and implementation

- Target the current prototype format. Add backward compatibility only when the maintainer requests it after a release.
- Design every player-facing screen and interaction for an 80-column, 24-row ANSI terminal using CP437. Check pitch symbols, menus, and playbook editing at that size.
- Keep matches playable with one human coach. Once a coach publishes a team, opponents should be able to play it while the coach is offline. A newcomer joining mid-season gets the full parts budget.
- Let coaches trace a robot's action to the playbook instruction it followed. When changing match resolution, verify that the same starting state, playbooks, rules version, and seed produce the same replay.
- Focus the first prototype on the coaching loop in the README. The first playtest should tell us whether coaches enjoy scouting opponents and revising playbooks.

## Workspace rules

- Obtain explicit user direction before downloading or installing third-party software. This includes binaries, dependencies fetched by build tools or package managers, and temporary downloads.
- Use a task-specific directory for work under `/tmp` when practical. Before ending the task, remove all artifacts you created under `/tmp`, including after failures or cancellations. You may remove your own task directory recursively inside the sandbox.
