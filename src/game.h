#ifndef SCRAP_GAME_H
#define SCRAP_GAME_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { WIDTH = 25, HEIGHT = 13, SQUAD = 3, BOTS = 6, BASE_SLOTS = 4, SLOTS = 6, TURNS = 144,
       RULESET = 8, WEIGHT_LIMIT = 17, POWER_LIMIT = 15 };
enum { GOAL_RADIUS = 2 };
enum Condition { UNUSED, CARRY, LOOSE, FRIEND, FOE, ALWAYS, READ_BLOCKED, READ_TACKLED, READ_EITHER,
                 READ_PASS, READ_MOVE, READ_PASS_OR_MOVE };
enum Action { CHASE, ATTACK, PASS, DROP, HOME, WAYPOINT, RUN_AHEAD, CUT_PASS };
/* Route choice shares the stored action byte. */
enum { AVOID_SCRAP = 0x80 };
enum Drive { WHEELS, TRACKS, SKIDS };
/* Each equipment byte keeps its part in the low nibble and training in the
   high nibble. Ledger keys combine the drive and magnet bytes. */
enum TrainingSkill { FIFTH_SLOT = 0x10, SIXTH_SLOT = 0x20, LONG_PASS = 0x40, SCRAP_TRACTION = 0x80,
                     OFF_READ_2 = 0x1000, OFF_READ_3 = 0x2000, DEF_READ_2 = 0x4000, DEF_READ_3 = 0x8000 };
enum { READ_SKILLS = OFF_READ_2 | OFF_READ_3 | DEF_READ_2 | DEF_READ_3,
       TRAINING_MASK = READ_SKILLS | FIFTH_SLOT | SIXTH_SLOT | LONG_PASS | SCRAP_TRACTION };
enum Magnet { COIL, CLAMP, FILTER, STOCK_MAGNET };
enum Outcome { HELD, MOVED, BLOCKED, DRAGGED, SHOT, PASSED, RELEASED, WON_TACKLE,
               LOST_BALL, COLLECTED, INTERCEPTED, RECEIVED, NO_CLEAR_ROUTE };
extern const char *const outcomes[];
/* The lineup record consists entirely of unsigned bytes. Coordinates are
   coach-relative: both teams edit a pitch with their goal on the left. */
typedef struct { uint8_t x, y; } Point;
typedef struct { uint8_t when, action, radius; Point target; } Rule;
typedef struct { uint8_t drive_and_training, magnet_and_training; Point home; Rule rule[SLOTS]; } Robot;
static inline int drive_type(const Robot *r) { return r->drive_and_training & 15; }
static inline int magnet_type(const Robot *r) { return r->magnet_and_training & 15; }
static inline int skills(const Robot *r)
{
    return (r->drive_and_training & 0xf0) | ((r->magnet_and_training & 0xf0) << 8);
}
static inline int recognition_range(const Robot *r,bool attacking)
{
    int trained = skills(r);
    if (attacking) return 1 + !!(trained & OFF_READ_2) + !!(trained & OFF_READ_3);
    return 1 + !!(trained & DEF_READ_2) + !!(trained & DEF_READ_3);
}
static inline void teach(Robot *r,enum TrainingSkill skill)
{
    r->drive_and_training |= skill & 0xf0;
    r->magnet_and_training |= skill >> 8;
}
static inline int playbook_slots(const Robot *r)
{
    return BASE_SLOTS + !!(skills(r) & FIFTH_SLOT) + !!(skills(r) & SIXTH_SLOT);
}
static inline void refit_drive(Robot *r, int drive) { r->drive_and_training = (r->drive_and_training & 0xf0) | drive; }
static inline void refit_magnet(Robot *r,int part) { r->magnet_and_training = (r->magnet_and_training & 0xf0) | part; }
typedef struct { Robot bot[SQUAD]; } Team;
typedef struct { const char *name, *effect; int weight, power; } Part;
extern const Part drives[3], magnets[4];
extern const char *const conditions[], *const actions[];
extern const char marks[BOTS+1];
/* What the robot can distinguish at decision time on this turn. */
enum ReadCue { BLOCK_CUE = 1, TACKLE_CUE = 2, PASS_CUE = 4, MOVE_CUE = 8,
               PRESSURE = BLOCK_CUE | TACKLE_CUE, ATTACK_PLAY = PASS_CUE | MOVE_CUE };
typedef struct {
    uint8_t read[BOTS];
    Point pos[BOTS], ball;
    int owner, score[2], scored; /* -1 for loose / no goal */
    uint8_t scrap[HEIGHT][WIDTH], load[BOTS], on[BOTS], outcome[BOTS];
    int slot[BOTS]; /* -1 is the built-in hold instruction */
} Frame;
typedef struct { Frame turn[TURNS+1]; } Replay;
Team starter(bool computer);
bool decode_lineup(Team *team, const void *data, size_t size, int rules);
void budget(const Team *t, int *weight, int *power);
bool can_avoid_scrap(int action);
bool valid_team(const Team *t);
int select_rule(const Frame *f,const Robot *r,int id,uint8_t read);
/* Resolve one turn from a kickoff or the previous live frame. */
void simulate_turn(const Team team[2],const Frame *start,Frame *next,int turn,uint32_t *seed);
void simulate(const Team team[2], uint32_t seed, Replay *out);
#endif
