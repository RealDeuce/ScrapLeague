#include "computer.h"

/* Fixtures, statistics and InterBBS packets identify computer clubs by these accounts. */
const char *const computer_accounts[] = {"Riveters", "Switchbacks", "Relay Crew", "Gatekeepers", "Barbarians"};
const char *const computer_names[] = {
    "Washington Generals", "Flying Fathers", "The King and His Court", "Lashings World XI", "Barbarian F.C."
};
const char *const computer_styles[] = {
    "Press the carrier and shoot early.",
    "Carry down the lower wing. The defender stays home.",
    "Pass under pressure. Send a second runner upfield.",
    "Hold the upper channel and cut off passes.",
    "Carry in support and offload when tackled."
};

Team computer_team(int index)
{
    Team team = starter(true);
    Robot *striker = &team.bot[1], *support = &team.bot[2];
    switch (index) {
        case 1:
            striker->home = (Point){9,7};
            striker->rule[0].action = RUN_AHEAD;
            support->rule[1].radius = 3;
            break;
        case 2:
            striker->home.y = 6;
            striker->rule[0] = (Rule){READ_TACKLED,PASS};
            striker->rule[1] = (Rule){CARRY,ATTACK};
            striker->rule[2] = (Rule){FRIEND,RUN_AHEAD};
            striker->rule[3] = (Rule){ALWAYS,CHASE};
            support->rule[0].action = ATTACK;
            support->rule[3] = (Rule){FRIEND,RUN_AHEAD};
            break;
        case 4:
            striker->home = (Point){10,8};
            striker->rule[0] = (Rule){READ_TACKLED,PASS};
            striker->rule[1] = (Rule){CARRY,ATTACK};
            striker->rule[2] = (Rule){FRIEND,RUN_AHEAD};
            striker->rule[3] = (Rule){ALWAYS,CHASE};
            support->home = (Point){8,4};
            support->rule[0] = (Rule){READ_TACKLED,PASS};
            support->rule[1] = (Rule){CARRY,ATTACK};
            support->rule[2] = (Rule){FRIEND,RUN_AHEAD};
            support->rule[3] = (Rule){ALWAYS,HOME};
            break;
        case 3:
            support->home = (Point){5,4};
            support->rule[1] = (Rule){READ_PASS,CUT_PASS};
            support->rule[2] = (Rule){FOE,CHASE,2};
            striker->home.y = 7;
            striker->rule[0].action = ATTACK;
            break;
    }
    return team;
}
