#include "game.h"
#include <stdlib.h>
#include <string.h>

const Part drives[] = {
    {"Wheels", "Resist the first piece of scrap drag", 2, 2},
    {"Tracks", "Extra grip in tackles", 4, 1},
    {"Skids", "Light frame for a tight budget", 1, 1}
};
const Part magnets[] = {
    {"Coil", "Longer shots and passes", 2, 4},
    {"Clamp", "Better tackles and interceptions", 3, 2},
    {"Filter", "Screens out scrap", 2, 3},
    {"Stock", "Basic ball handling at the lowest weight and power", 1, 1}
};
const char *const conditions[] = {"Empty", "I carry", "Loose ball", "Ally carries", "Enemy carries", "Always",
                                  "Blocked", "Being tackled", "Blocked or being tackled",
                                  "Opponent will pass", "Opponent will move", "Opponent pass or move"};
const char *const actions[] = {"Chase ball / tackle", "Drive / shoot", "Pass forward", "Drop ball", "Guard home", "Go to square", "Run ahead of ball", "Cut off pass"};
const char *const outcomes[] = {"Held position", "Moved", "Move blocked", "Slowed by scrap",
    "Shot", "Passed", "Released ball", "Won tackle", "Lost tackle", "Collected ball",
    "Intercepted kick", "Received kick", "No clear route"};
const char marks[] = "123ABC";
_Static_assert(sizeof(Robot) == 34 && sizeof(Team) == 102, "lineup layout");

bool decode_lineup(Team *team, const void *data, size_t size, int rules)
{
    if (rules != RULESET || !data || size != sizeof *team) return false;
    memcpy(team, data, sizeof *team);
    return valid_team(team);
}

static bool equal(Point a, Point b) { return a.x == b.x && a.y == b.y; }
static int distance(Point a, Point b) { return abs(a.x-b.x) + abs(a.y-b.y); }
static bool inside(Point p) { return p.x < WIDTH && p.y < HEIGHT; }
static Point oriented(Point p, int side)
{
    if (side) p.x = WIDTH-1-p.x;
    return p;
}
static const Robot *robot(const Team t[2], int id) { return &t[id/SQUAD].bot[id%SQUAD]; }
static Point goal(int side)
{
    return (Point){side ? 0 : WIDTH-1, HEIGHT/2};
}
static Point shot_target(int side, Point ball)
{
    Point net = goal(side);
    int top = net.y - GOAL_RADIUS, bottom = net.y + GOAL_RADIUS;
    net.y = ball.y < top ? top : ball.y > bottom ? bottom : ball.y;
    return net;
}
static bool in_goal(Point ball, int side)
{
    return equal(ball,shot_target(side,ball));
}
static Point tracking_target(int side, Point ball)
{
    Point net = goal(1-side);
    int middle = net.y, offset = (int)ball.y-middle;
    int shift = (abs(offset)*GOAL_RADIUS + middle/2) / middle;
    net.y += offset < 0 ? -shift : shift;
    return net;
}

Team starter(bool computer)
{
    Team team = {.bot = {
        {TRACKS, CLAMP, {0,6}, {{CARRY,PASS}, {FOE,HOME}, {LOOSE,CHASE,2}, {ALWAYS,HOME}}},
        {WHEELS, COIL, {8,5}, {{CARRY,RUN_AHEAD | AVOID_SCRAP}, {FRIEND,RUN_AHEAD}, {ALWAYS,CHASE}}},
        {SKIDS, FILTER, {4,8}, {{CARRY,PASS}, {FOE,CHASE}, {LOOSE,CHASE,2}, {ALWAYS,HOME}}}
    }};
    if (computer) {
        team.bot[1].home.y = 4;
        team.bot[1].rule[0].action = ATTACK | AVOID_SCRAP;
    }
    return team;
}
void budget(const Team *t, int *weight, int *power)
{
    *weight = *power = 0;
    for (int i = 0; i < SQUAD; ++i) {
        const Robot *r = &t->bot[i];
        *weight += drives[drive_type(r)].weight + magnets[magnet_type(r)].weight;
        *power += drives[drive_type(r)].power + magnets[magnet_type(r)].power;
    }
}
bool can_avoid_scrap(int action)
{
    return action == CHASE || action == ATTACK || action == HOME || action == RUN_AHEAD || action == CUT_PASS;
}
bool valid_team(const Team *t)
{
    for (int i = 0; i < SQUAD; ++i) {
        const Robot *r = &t->bot[i];
        if ((skills(r) & SIXTH_SLOT) && !(skills(r) & FIFTH_SLOT)) return false;
        if ((skills(r) & OFF_READ_3) && !(skills(r) & OFF_READ_2)) return false;
        if ((skills(r) & DEF_READ_3) && !(skills(r) & DEF_READ_2)) return false;
        if (drive_type(r) > SKIDS || magnet_type(r) > STOCK_MAGNET || !inside(r->home) || r->home.x >= WIDTH/2)
            return false;
        for (int j = 0; j < i; ++j)
            if (equal(r->home, t->bot[j].home)) return false;
        for (int j = 0; j < SLOTS; ++j) {
            Rule s = r->rule[j];
            int action = s.action & ~AVOID_SCRAP;
            if ((s.action & AVOID_SCRAP) && !can_avoid_scrap(action)) return false;
            if (s.when >= READ_PASS && action != CHASE && action != CUT_PASS) return false;
            if (s.when > READ_PASS_OR_MOVE || action > CUT_PASS || s.radius > WIDTH+HEIGHT-2 || !inside(s.target))
                return false;
        }
    }
    int w, p;
    budget(t, &w, &p);
    return w <= WEIGHT_LIMIT && p <= POWER_LIMIT;
}

/* Explicit unsigned arithmetic keeps the replay stream portable. */
static unsigned draw(uint32_t *s, unsigned n)
{
    *s = *s * UINT32_C(1664525) + UINT32_C(1013904223);
    return (*s >> 8) % n;
}
static Frame kickoff(const Team t[2], uint32_t *s)
{
    Frame f = {0};
    f.owner = f.scored = -1;
    f.ball = (Point){WIDTH/2, HEIGHT/2};
    for (int i = 0; i < BOTS; ++i) {
        f.pos[i] = oriented(robot(t,i)->home, i/SQUAD);
        f.slot[i] = -1;
    }
    for (int i = 0; i < 8; ++i) {
        unsigned x = 2 + draw(s,WIDTH-4);
        unsigned y = draw(s,HEIGHT);
        f.scrap[y][x]++;
    }
    return f;
}
static bool condition_matches(int when,int owner,int id,uint8_t read)
{
    switch (when) {
        case CARRY: return owner == id;
        case LOOSE: return owner < 0;
        case FRIEND: return owner >= 0 && owner != id && owner/SQUAD == id/SQUAD;
        case FOE: return owner >= 0 && owner/SQUAD != id/SQUAD;
        case ALWAYS: return true;
        case READ_BLOCKED: return read & BLOCK_CUE;
        case READ_TACKLED: return read & TACKLE_CUE;
        case READ_EITHER: return read & PRESSURE;
        case READ_PASS: return read & PASS_CUE;
        case READ_MOVE: return read & MOVE_CUE;
        case READ_PASS_OR_MOVE: return read & ATTACK_PLAY;
        default: return false;
    }
}

int select_rule(const Frame *f,const Robot *r,int id,uint8_t read)
{
    int opening = -1;
    for (int i = 0; i < playbook_slots(r); ++i) {
        Rule s = r->rule[i];
        if (s.radius && distance(f->pos[id],f->ball) > s.radius) continue;
        if (!condition_matches(s.when,f->owner,id,read)) continue;
        /* The defender already chose its opening play. Only a defensive
           reaction can replace it, even if the opening slot comes first. */
        if (!(read & ATTACK_PLAY) || s.when >= READ_PASS) return i;
        if (opening < 0) opening = i;
    }
    return opening;
}
static int occupant(const Frame *f, Point p)
{
    for (int i = 0; i < BOTS; ++i) if (equal(f->pos[i],p)) return i;
    return -1;
}
/* Each robot proposes a step using kickoff/previous-turn occupancy. Choose
   freely among equally short routes, or detour around an occupied square. */
static Point step(const Frame *f, Point from, Point to, uint32_t *s)
{
    if (equal(from,to)) return from;
    const int dx[] = {-1,1,0,0}, dy[] = {0,0,-1,1};
    Point best = from;
    int nearest = WIDTH+HEIGHT, start = draw(s,4);
    for (int k = 0; k < 4; ++k) {
        int d = (start+k)%4;
        Point p = {from.x+dx[d], from.y+dy[d]};
        if (!inside(p) || occupant(f,p) >= 0) continue;
        if (distance(p,to) < nearest) {
            best = p;
            nearest = distance(p,to);
        }
    }
    if (distance(from,to) == 1 && nearest > 1) return from;
    return best;
}
/* Find the shortest clear route in this turn's snapshot. A robot can
   challenge an occupied target from an adjacent square. The same approach
   lets it wait beside a loose ball stranded on scrap. */
static Point clear_step(const Frame *f, Point from, Point to, uint32_t *seed)
{
    if (equal(from,to)) return from;
    bool blocked[HEIGHT][WIDTH];
    for (int y = 0; y < HEIGHT; ++y)
        for (int x = 0; x < WIDTH; ++x) blocked[y][x] = f->scrap[y][x] != 0;
    for (int i = 0; i < BOTS; ++i) blocked[f->pos[i].y][f->pos[i].x] = true;

    int stop_distance = blocked[to.y][to.x] ? 1 : 0;
    Point queue[WIDTH*HEIGHT], first[HEIGHT][WIDTH];
    queue[0] = from;
    first[from.y][from.x] = from;
    int start = draw(seed,4);
    const int dx[] = {-1,1,0,0}, dy[] = {0,0,-1,1};
    for (int head = 0, tail = 1; head < tail; ++head) {
        Point p = queue[head];
        if (distance(p,to) == stop_distance) return first[p.y][p.x];
        for (int k = 0; k < 4; ++k) {
            int d = (start+k)%4;
            Point next = {p.x+dx[d],p.y+dy[d]};
            if (!inside(next) || blocked[next.y][next.x]) continue;
            blocked[next.y][next.x] = true;
            first[next.y][next.x] = head == 0 ? next : first[p.y][p.x];
            queue[tail++] = next;
        }
    }
    return from;
}
static int forward_mate(const Frame *f, int id)
{
    int best = -1;
    for (int i = (id/SQUAD)*SQUAD; i < (id/SQUAD+1)*SQUAD; ++i) {
        if (i == id) continue;
        if (best < 0 || (id < SQUAD ? f->pos[i].x > f->pos[best].x : f->pos[i].x < f->pos[best].x))
            best = i;
    }
    return best;
}
/* Kicks traverse the longer axis first, breaking ties horizontally. Use the
   same squares for an attacker's lane read and for the kick itself. */
static Point kick_step(Point ball, Point aim)
{
    int dx = aim.x-ball.x, dy = aim.y-ball.y;
    if (abs(dx) >= abs(dy)) ball.x += dx > 0 ? 1 : -1;
    else ball.y += dy > 0 ? 1 : -1;
    return ball;
}
static bool in_lane(Point ball, Point aim, Point square)
{
    while (!equal(ball,aim)) {
        ball = kick_step(ball,aim);
        if (equal(ball,square)) return true;
    }
    return false;
}

static int kick_range(const Frame *start,const Robot *r,int id)
{
    return 2 + 2*(magnet_type(r) == COIL) - !!start->load[id];
}

static Point cut_pass_target(const Frame *start,const Team t[2],int id)
{
    Point from = start->pos[id], best = from, ball = start->ball;
    int passer = start->owner;
    if (passer < 0 || passer/SQUAD == id/SQUAD) return from;
    const Robot *r = robot(t,passer);
    Point aim = start->pos[forward_mate(start,passer)];
    int reach = kick_range(start,r,passer) + 3 + !!(skills(r) & LONG_PASS);
    int nearest = WIDTH+HEIGHT;
    for (int step = 0; step < reach && !equal(ball,aim); ++step) {
        ball = kick_step(ball,aim);
        int d = distance(from,ball);
        if (d < nearest) { nearest = d; best = ball; }
    }
    return best;
}

typedef struct { int action, reach; Point target, aim; } Intent;

static Intent intent(const Team t[2],const Frame *start,int id,int slot)
{
    const Robot *r = robot(t,id);
    Point from = start->pos[id], net = goal(id/SQUAD);
    Intent p = {.action = slot < 0 ? -1 : r->rule[slot].action & ~AVOID_SCRAP,
                .target = from, .aim = start->ball};
    switch (p.action) {
        case CHASE: p.target = start->ball; break;
        case HOME: p.target = id%SQUAD == 0 ? tracking_target(id/SQUAD,start->ball) : oriented(r->home,id/SQUAD); break;
        case WAYPOINT: p.target = oriented(r->rule[slot].target,id/SQUAD); break;
        case ATTACK:
            if (start->owner == id) net = shot_target(id/SQUAD,start->ball);
            p.target = net;
            break;
        case CUT_PASS: p.target = cut_pass_target(start,t,id); break;
        case RUN_AHEAD: {
            Point ball = oriented(start->ball,id/SQUAD);
            Point lane = {ball.x + 2 < WIDTH ? ball.x + 2 : WIDTH-1,r->home.y};
            p.target = oriented(lane,id/SQUAD);
            break;
        }
    }
    int range = kick_range(start,r,id);
    if (start->owner == id && (p.action == PASS || (p.action == ATTACK && distance(from,net) <= range))) {
        p.reach = range + (p.action == PASS ? 3 + !!(skills(r) & LONG_PASS) : 0);
        p.aim = p.action == PASS ? start->pos[forward_mate(start,id)] : net;
        p.target = from;
    }
    return p;
}

static void observe(const Team t[2],const Frame *start,int subject,int cue,uint8_t read[BOTS])
{
    int first = (1-subject/SQUAD)*SQUAD;
    for (int i = first; i < first+SQUAD; ++i) {
        int d = distance(start->pos[i],start->pos[subject]);
        if (d <= recognition_range(robot(t,i),cue & PRESSURE)) read[i] |= cue;
    }
}

static void choose_turn_rules(const Team t[2],const Frame *start,int slot[BOTS],uint8_t read[BOTS])
{
    for (int i = 0; i < BOTS; ++i) {
        read[i] = 0;
        slot[i] = select_rule(start,robot(t,i),i,0);
    }
    if (start->owner < 0) return;
    int side = start->owner / SQUAD, attack = side*SQUAD, defense = (1-side)*SQUAD;
    Point ball = start->ball, net = shot_target(side,ball);
    Point receiver = start->pos[forward_mate(start,start->owner)];
    int ahead = ball.x + (side ? -1 : 1);

    /* Read the defenders' opening decisions before committing the attack. */
    for (int id = defense; id < defense+SQUAD; ++id) {
        Intent p = intent(t,start,id,slot[id]);
        Point pos = start->pos[id];
        if (p.action == CHASE) observe(t,start,id,TACKLE_CUE,read);
        else {
            bool holding = equal(pos,p.target);
            bool body_block = holding && pos.x == ahead && pos.y == ball.y;
            bool on = p.action != DROP && p.action != WAYPOINT;
            bool covering = holding || (p.action == HOME && distance(pos,p.target) == 1);
            bool lane = covering && on && (in_lane(ball,net,p.target) || in_lane(ball,receiver,p.target));
            if (p.action == CUT_PASS || body_block || lane)
                observe(t,start,id,BLOCK_CUE,read);
        }
    }
    for (int id = attack; id < attack+SQUAD; ++id) {
        slot[id] = select_rule(start,robot(t,id),id,read[id]);
        Intent p = intent(t,start,id,slot[id]);
        if (p.action == PASS && p.reach) observe(t,start,id,PASS_CUE,read);
        else if (!equal(p.target,start->pos[id])) observe(t,start,id,MOVE_CUE,read);
    }
    /* Only tackle or interception rules can match a final defensive read. */
    for (int id = defense; id < defense+SQUAD; ++id)
        slot[id] = select_rule(start,robot(t,id),id,read[id]);
}

static int grip(const Robot *r) { return (drive_type(r) == TRACKS) + (magnet_type(r) == CLAMP); }

void simulate_turn(const Team t[2], const Frame *before, Frame *f, int turn, uint32_t *s)
{
    *f = *before;
    choose_turn_rules(t,before,f->slot,f->read);
    int act[BOTS], kicker = -1, reach = 0;
    Point aim = before->ball, proposal[BOTS];
    for (int i = 0; i < BOTS; ++i) {
        const Robot *r = robot(t,i);
        int slot = f->slot[i];
        bool avoid = slot >= 0 && (r->rule[slot].action & AVOID_SCRAP);
        Intent p = intent(t,before,i,slot);
        act[i] = p.action;
        Point from = before->pos[i], to = p.target;
        f->on[i] = act[i] != DROP && act[i] != WAYPOINT && !p.reach;
        if (p.reach) { kicker = i; reach = p.reach; aim = p.aim; }
        int tolerance = (drive_type(r) == WHEELS) + !!(skills(r) & SCRAP_TRACTION);
        bool drag = before->load[i] > tolerance && turn%2 == 0 && f->on[i];
        proposal[i] = from;
        f->outcome[i] = HELD;
        if (!equal(from,to)) {
            if (drag) f->outcome[i] = DRAGGED;
            else {
                proposal[i] = avoid ? clear_step(before,from,to,s) : step(before,from,to,s);
                f->outcome[i] = avoid && equal(proposal[i],from) ? NO_CLEAR_ROUTE : BLOCKED;
            }
        }
    }
    /* Random initiative only breaks ties. No instruction reads a partially
       updated frame, and no two robots can finish on the same square. */
    int start = draw(s,BOTS);
    for (int k = 0; k < BOTS; ++k) {
        int i = (start+k)%BOTS;
        if (occupant(f,proposal[i]) < 0) {
            f->pos[i] = proposal[i];
            f->outcome[i] = MOVED;
        }
        Point p = f->pos[i];
        if (!f->on[i]) {
            f->scrap[p.y][p.x] += f->load[i];
            f->load[i] = 0;
        } else if (magnet_type(robot(t,i)) != FILTER && f->scrap[p.y][p.x]) {
            --f->scrap[p.y][p.x];
            ++f->load[i];
        }
    }
    if (before->owner >= 0 && !f->on[before->owner]) {
        f->outcome[before->owner] = RELEASED;
        f->owner = -1;
    }
    if (kicker >= 0) {
        f->outcome[kicker] = act[kicker] == PASS ? PASSED : SHOT;
        bool drift = false;
        if (act[kicker] == ATTACK) {
            unsigned roll = draw(s,24);
            drift = roll < 2;
            if (drift) aim.y += roll ? 1 : -1;
        }
        /* Trace every square so a player in the passing lane can intercept. */
        for (int j = 0; j < reach && !equal(f->ball,aim); ++j) {
            Point next = kick_step(f->ball,aim);
            if (drift && next.x == aim.x && next.y != aim.y && f->ball.x != aim.x)
                f->ball.y += aim.y > f->ball.y ? 1 : -1;
            else f->ball = next;
            int hit = occupant(f,f->ball);
            if (hit < 0 || !f->on[hit]) continue;
            bool ally = hit/SQUAD == kicker/SQUAD;
            unsigned faces = 3u + (magnet_type(robot(t,hit)) == CLAMP);
            if (hit%SQUAD == 0 && act[hit] == HOME && act[kicker] == ATTACK &&
                equal(before->pos[hit],f->pos[hit]) && in_goal(f->pos[hit],kicker/SQUAD))
                faces = 6;
            if (ally || draw(s,6) < faces) {
                f->owner = hit;
                f->outcome[hit] = ally ? RECEIVED : INTERCEPTED;
                break;
            }
        }
    } else if (f->owner >= 0) {
        int carrier = f->owner;
        f->ball = f->pos[carrier];
        for (int k = 0; k < BOTS; ++k) {
            int i = (start+k)%BOTS;
            if (i/SQUAD == carrier/SQUAD || act[i] != CHASE || distance(f->pos[i],f->ball) != 1) continue;
            int winning_faces = 2 + grip(robot(t,i)) - grip(robot(t,carrier));
            if (winning_faces < 1) winning_faces = 1;
            if ((int)draw(s,6) < winning_faces) {
                f->owner = i;
                f->outcome[i] = WON_TACKLE;
                f->outcome[carrier] = LOST_BALL;
                break;
            }
        }
    }
    if (f->owner < 0 && kicker < 0) {
        int hit = occupant(f,f->ball);
        if (hit >= 0 && f->on[hit]) {
            f->owner = hit;
            f->outcome[hit] = COLLECTED;
        }
    }
    if (f->owner >= 0) f->ball = f->pos[f->owner];
    for (int side = 0; side < 2; ++side) {
        if (in_goal(f->ball,side) && (f->owner < 0 || f->owner/SQUAD == side)) {
            f->scored = side;
            ++f->score[side];
        }
    }
}
void simulate(const Team t[2], uint32_t seed, Replay *out)
{
    out->turn[0] = kickoff(t,&seed);
    for (int n = 1; n <= TURNS; ++n) {
        Frame base = out->turn[n-1];
        if (base.scored >= 0) {
            Frame fresh = kickoff(t,&seed);
            memcpy(fresh.score,base.score,sizeof base.score);
            base = fresh;
        }
        simulate_turn(t,&base,&out->turn[n],n,&seed);
    }
}
