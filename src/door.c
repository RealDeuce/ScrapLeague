#include "network.h"
#include "profiles.h"
#include "maintenance.h"
#include "calendar.h"
#include "computer.h"
#include "names.h"
#include "stats.h"
#include <time.h>
#include <OpenDoor.h>
#include "menu_art.h"
#include <inttypes.h>
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { BODY_INK = 7, BRACKET_INK = 3, KEY_INK = 14, ACTION_INK = 15,
       LABEL_INK = 11, VALUE_INK = 15 };

enum { SCREEN_COLS = 80, SCREEN_ROWS = 24 };
typedef struct { char glyph; unsigned char color; } Ink;
static Ink pending[SCREEN_COLS-1];
static size_t line_columns;

/* A row fits before the wrap column. Empty pitch cells inherit the
   previous ink so runs of grass need only one color change. */
static void print_cells(const Ink *cells,int count)
{
    char text[SCREEN_COLS-1];
    tODLiteralRun runs[SCREEN_COLS-1];
    int n = 0, ink = BODY_INK;
    for (int i = 0; i < count; ++i) {
        if (cells[i].glyph) ink = cells[i].color;
        text[i] = cells[i].glyph ? cells[i].glyph : ' ';
        if (!n || runs[n-1].attribute != ink)
            runs[n++] = (tODLiteralRun){text+i,0,(BYTE)ink};
        ++runs[n-1].size;
    }
    if (n) od_print_batch(runs,n);
}

static void flush_line(void)
{
    print_cells(pending,(int)line_columns);
    line_columns = 0;
}

static void run(int ink,const char *text,size_t length)
{
    size_t room = SCREEN_COLS - 1 - line_columns;
    if (length > room) length = room;
    for (size_t i = 0; i < length; ++i) {
        unsigned char c = text[i];
        pending[line_columns++] = (Ink){c < 32 || c == 127 ? '?' : (char)c,(BYTE)ink};
    }
}

static void end_line(void)
{
    flush_line();
    od_disp_str("\r\n");
}

static void column_headings(const char *text)
{
    run(LABEL_INK,text,strlen(text));
    end_line();
}

static void formatted_run(int ink,const char *format,va_list ap)
{
    char buf[80];
    vsnprintf(buf,sizeof buf,format,ap);
    run(ink,buf,strlen(buf));
}

static void line(const char *format, ...)
{
    va_list ap;
    va_start(ap,format);
    formatted_run(BODY_INK,format,ap);
    va_end(ap);
    end_line();
}

/* Compose several fields on the same row before calling end_line(). */
static void field(const char *label,const char *format,...)
{
    run(LABEL_INK,label,strlen(label));
    va_list ap;
    va_start(ap,format);
    formatted_run(VALUE_INK,format,ap);
    va_end(ap);
}

/* Parse only door-authored menu legends. Names and other caller-supplied
   values go through field() or line(), where brackets are ordinary text. */
static void menu_text(const char *legend)
{
    const char *open, *close;
    while ((open = strchr(legend,'[')) && (close = strchr(open+1,']'))) {
        run(ACTION_INK,legend,open-legend);
        run(BRACKET_INK,"[",1);
        run(KEY_INK,open+1,close-open-1);
        run(BRACKET_INK,"]",1);
        legend = close+1;
    }
    run(ACTION_INK,legend,strlen(legend));
}

static void menu(const char *format,...)
{
    va_list ap;
    char buf[80];
    va_start(ap,format);
    vsnprintf(buf,sizeof buf,format,ap);
    va_end(ap);
    menu_text(buf);
    end_line();
}

/* Leave the cursor beside the last item until the caller chooses a key. */
static int read_choice(const char *keys)
{
    flush_line();
    int key = od_get_answer(keys);
    od_disp_str("\r\n");
    return key;
}

static int menu_choice(const char *keys,const char *legend)
{
    menu_text(legend);
    return read_choice(keys);
}

static void numbered_key(int n)
{
    char key[16];
    snprintf(key,sizeof key,"[%d] ",n);
    menu_text(key);
}

/* Return true if a resize interrupted the current screen. */
static bool wait_for_screen(void)
{
    static bool accepted_report = false;
    tODGeometry size;
    bool interrupted = false;
    while (od_get_geometry(&size)) {
        bool narrow = size.columns < SCREEN_COLS;
        bool short_screen = size.rows < SCREEN_ROWS;
        if (!narrow && !short_screen) break;
        /* A drop-file value cannot change during the session. Let a caller
           with a larger actual display acknowledge that report once. */
        bool live = (narrow && size.column_source == OD_SIZE_DETECTED)
                 || (short_screen && size.row_source == OD_SIZE_DETECTED);
        if (!live && accepted_report) break;
        interrupted = true;
        od_clr_scr();
        line("Scrap League needs 80x24.");
        if (!live) line("Reported size is %dx%d.",size.columns,size.rows);
        const char *legend = live ? "[Space] Retry   [Q] Quit" : "[Space] Continue   [Q] Quit";
        if (menu_choice(" Q",legend) != ' ') od_exit(0,FALSE);
        if (!live) accepted_report = true;
    }
    return interrupted;
}

static void draw_art(const unsigned char *picture)
{
    if (od_supports_cursor()) {
        od_disp_emu((const char *)picture,TRUE);
        od_set_color(7,0);
        line("");
    }
}

static bool title_screen(void)
{
    wait_for_screen();
    od_set_color(7,0);
    od_clr_scr();
    line("");
    if (od_supports_cursor()) draw_art(art_title);
    else {
        line("SCRAP LEAGUE");
        line("");
    }
    menu_text("                         [Enter] Play     [Q] Quit");
    flush_line();
    char key[2];
    tODReadOptions options = {0};
    options.flags = OD_READ_DEFAULT | OD_READ_NEWLINE;
    options.default_value = ' ';
    return od_read_prompt(key,sizeof key," Q",&options) == OD_READ_OK && *key == ' ';
}

static void heading(const char *title)
{
    wait_for_screen();
    od_set_color(7,0);
    od_clr_scr();
    run(0x10 | KEY_INK,"  SCRAP LEAGUE  ",16);
    char panel[64];
    snprintf(panel,sizeof panel,"  %-58.58s",title);
    run(0x10 | VALUE_INK,panel,strlen(panel));
    run(KEY_INK,"\xb2\xb1\xb0",3);
    end_line();
    line("");
}
static void notice(const char *message)
{
    INT row = 0;
    od_get_cursor(&row,NULL);
    if (row > 22) heading("Club notice");
    line("%s",message);
    line("");
    menu_choice(" ","Press space.");
}
static void db_error(int rc)
{
    heading("League database");
    line("League database: %s",sqlite3_errstr(rc));
    notice("Return to the clubhouse and try again.");
}
static bool input_label(char input[NAME_SIZE])
{
    od_write_literal("Name: ",6,LABEL_INK);
    od_set_color(VALUE_INK,0);
    tODReadOptions options = {0};
    options.flags = OD_READ_ECHO | OD_READ_NEWLINE;
    int status = od_read_prompt(input,NAME_SIZE,NULL,&options);
    if (status != OD_READ_OK) {
        if (status == OD_READ_ERROR) od_exit(1,FALSE);
        notice("Use at most 35 printable CP437 characters.");
        return false;
    }
    char *start=input;
    while(*start==' ') ++start;
    size_t length=strlen(start);
    while(length && start[length-1]==' ') --length;
    memmove(input,start,length);
    input[length]=0;
    return true;
}

static int register_roster(sqlite3 *db, const char *account, RosterNames *names)
{
    for (;;) {
        int retired;
        bool playing;
        int rc = roster_info(db,account,&retired,&playing);
        if (rc == SQLITE_OK) rc = read_names(db,"",account,retired,names);
        if (rc != SQLITE_OK) return rc;
        int key;
        if (!*names->coach) key = COACH_NAME;
        else if (!*names->team) key = TEAM_NAME;
        else {
            int slot = 0;
            while (slot < SQUAD && *names->player[slot]) ++slot;
            if (slot == SQUAD) return SQLITE_OK;
            key = unit_number(retired,slot);
        }
        char input[NAME_SIZE] = "";
        heading(key > SQUAD ? "Welcome a new player" : "Team registration");
        if (key == COACH_NAME) line("Choose your public coach name.");
        else if (key == TEAM_NAME) {
            if (*names->player[0]) line("Your previous team name is taken. Choose another team name.");
            else line("Choose your team name, Coach %s.",names->coach);
        }
        else line("Name robot %c (unit #%d) for %s.",marks[(key-1)%SQUAD],key,names->team);
        if(key==TEAM_NAME && network_mode(db)==MEMBER)
            line("The hub confirms unique team names. Use 1 to %d characters.",NAME_SIZE-1);
        else line("Enter saves this name permanently. Use 1 to %d characters.",NAME_SIZE-1);
        line("");
        draw_art(art_bench);
        if (!input_label(input)) continue;
        if (!valid_label(input)) {
            notice("Please enter a printable name with at least one visible character.");
            continue;
        }
        rc = set_name_once(db,"",account,key,input);
        if(key==TEAM_NAME && rc==SQLITE_CONSTRAINT) {
            notice("That team name is already taken. Please choose another.");
            continue;
        }
        if (rc != SQLITE_OK) return rc;
    }
}

static int display_names(sqlite3 *db,const char *board,const char *account,bool cpu,
                         int retired,RosterNames *names)
{
    *names = (RosterNames){0};
    if (cpu) {
        for (int i = 0; i < COMPUTER_TEAMS; ++i) {
            if (strcmp(account,computer_accounts[i]) == 0) {
                account = computer_names[i];
                break;
            }
        }
    } else {
        int rc = read_names(db,network_mode(db)>STANDALONE ? "" : board,account,retired,names);
        if (rc != SQLITE_OK) return rc;
    }
    if (!*names->team) sqlite3_snprintf(NAME_SIZE,names->team,"%s",account);
    if (!*names->coach) sqlite3_snprintf(NAME_SIZE,names->coach,"%s",account);
    for (int i = 0; i < SQUAD; ++i)
        if (!*names->player[i] && retired >= 0)
            sqlite3_snprintf(NAME_SIZE,names->player[i],"Unit #%d",unit_number(retired,i));
    return SQLITE_OK;
}
static void describe(const Rule *r, char *text, size_t size)
{
    if (!r->when) { snprintf(text,size,"(empty)"); return; }
    char limit[20] = "", square[8] = "";
    if (r->radius) snprintf(limit,sizeof limit," within %u",r->radius);
    int action = r->action & ~AVOID_SCRAP;
    if (action == WAYPOINT) snprintf(square,sizeof square," %c%u",'A'+r->target.x,1+r->target.y);
    snprintf(text,size,"%s%s -> %s%s%s",conditions[r->when],limit,actions[action],square,
             r->action & AVOID_SCRAP ? ", avoid scrap" : "");
}
/* Two columns for rank labels, two touchlines, three columns per square. */
enum { TILE = 3, LEFT = 2, RIGHT = LEFT + WIDTH*TILE + 1, PITCH_COLS = RIGHT + 1 };
enum { GRASS = 2, PAINT = 7, HOME_KIT = 14, AWAY_KIT = 11, STEEL = 15 };
enum { TL = 0xda, TR = 0xbf, BL = 0xc0, BR = 0xd9, HBAR = 0xc4, VBAR = 0xb3,
       T_DOWN = 0xc2, T_UP = 0xc1,
       SPOT = 0xfa, SCRAP = 0xb1, BALL = 0xe9, NETTING = 0xb0,
       LEFT_TRACK = 0xde, RIGHT_TRACK = 0xdd };
_Static_assert(PITCH_COLS < SCREEN_COLS, "keep the terminal's wrap column clear");
typedef struct { Ink cell[PITCH_COLS]; } PitchRow;

static void put(PitchRow *row, int x, int glyph, int color)
{
    row->cell[x] = (Ink){(char)glyph, (unsigned char)color};
}
static void bar(PitchRow *row, int x, int end, int color)
{
    for (; x <= end; ++x) put(row,x,HBAR,color);
}
static void print_row(const PitchRow *row)
{
    print_cells(row->cell,PITCH_COLS);
    od_disp_str("\r\n");
}
static void field_lines(PitchRow *row, int scan)
{
    int mid = (LEFT + RIGHT)/2;
    if (scan < 0 || scan == HEIGHT) {
        bar(row,LEFT+1,RIGHT-1,PAINT);
        put(row,LEFT,scan < 0 ? TL : BL,PAINT);
        put(row,mid,scan < 0 ? T_DOWN : T_UP,PAINT);
        put(row,RIGHT,scan < 0 ? TR : BR,PAINT);
        return;
    }
    bool mouth = abs(scan - HEIGHT/2) <= GOAL_RADIUS;
    put(row,LEFT,mouth ? NETTING : VBAR,mouth ? HOME_KIT : PAINT);
    put(row,RIGHT,mouth ? NETTING : VBAR,mouth ? AWAY_KIT : PAINT);
}
static int tile_center(int x) { return LEFT + 1 + TILE*x + TILE/2; }

static void draw_square(PitchRow *row, const Frame *f, int x, int y, int selected)
{
    int col = tile_center(x);
    bool scrap = f->scrap[y][x] != 0;
    bool ball = f->ball.x == x && f->ball.y == y;
    for (int i = 0; i < BOTS; ++i) {
        if (f->pos[i].x != x || f->pos[i].y != y) continue;
        int kit = i < SQUAD ? HOME_KIT : AWAY_KIT;
        put(row,col-1,i == selected ? '[' : LEFT_TRACK,kit);
        put(row,col,marks[i],kit);
        put(row,col+1,i == selected ? ']' : RIGHT_TRACK,kit);
        if (scrap) put(row,col-1,SCRAP,PAINT);
        if (ball) put(row,col+1,BALL,STEEL);
        return;
    }
    if (ball) {
        put(row,col,BALL,STEEL);
        if (scrap) put(row,col-1,SCRAP,PAINT);
    } else if (scrap) put(row,col,SCRAP,PAINT);
    else put(row,col,x == WIDTH/2 ? VBAR : SPOT,GRASS);
}

static void pitch(const Frame *f, int selected)
{
    PitchRow axis = {0};
    for (int x = 0; x < WIDTH; ++x) put(&axis,tile_center(x),'A'+x,PAINT);
    print_row(&axis);
    for (int scan = -1; scan <= HEIGHT; ++scan) {
        PitchRow row = {0};
        field_lines(&row,scan);
        if (scan >= 0 && scan < HEIGHT) {
            int y = scan;
            if (y+1 >= 10) put(&row,0,'1',PAINT);
            put(&row,1,'0'+(1+y)%10,PAINT);
            for (int x = 0; x < WIDTH; ++x) draw_square(&row,f,x,y,selected);
        }
        print_row(&row);
    }
    od_set_color(PAINT,0);
}
static Point pick_square(const Team *t, int bot, bool home)
{
    Frame f = {0};
    for (int i = 0; i < BOTS; ++i) f.pos[i] = (Point){WIDTH,HEIGHT};
    for (int i = 0; i < SQUAD; ++i) f.pos[i] = t->bot[i].home;
    f.ball = (Point){WIDTH,HEIGHT};
    heading(home ? "Starting position" : "Playbook destination");
    line("Your goal spans A5-A9. Attack Y5-Y9.");
    line("");
    pitch(&f,bot);
    line("");
    menu_text(home ? "Choose column A-L" : "Choose column A-Y");
    int col = menu_choice(home ? "ABCDEFGHIJKLZ" : "ABCDEFGHIJKLMNOPQRSTUVWXYZ"," or [Z] cancel.");
    if (col != 'Z') {
        field("Column ","%c",col);
        line(". Enter row 1-13, or press Enter alone to cancel.");
        INT32 rank;
        tODReadOptions options = {0};
        options.flags = OD_READ_ECHO | OD_READ_NEWLINE;
        od_disp_str("Row: ");
        /* Blank or invalid input cancels without accepting a numeric prefix. */
        if (od_read_integer(&rank,1,HEIGHT,NULL,&options,-1) == OD_READ_OK)
            return (Point){col-'A',rank-1};
    }
    return (Point){WIDTH,HEIGHT};
}
static bool edit_rule(Team *t, int bot, int slot)
{
    heading("Write instruction");
    field("Robot ","%c",marks[bot]);
    field("   Instruction ","%d",slot+1);
    line("   /   First matching instruction wins.");
    line("");
    menu("[0] Empty  [1] I carry  [2] Loose ball  [3] Ally carries");
    menu("[4] Enemy carries  [5] Always  [6] Blocked  [7] Being tackled");
    menu("[8] Blocked or being tackled   (6-8: your team has possession)");
    menu("[P] Opponent will pass  [M] Opponent will move  [D] Opponent pass or move");
    int c = menu_choice("012345678PMDQ","P/M/D: defensive reaction after the attack chooses.   [Q] Cancel");
    if (c == 'Q') return false;
    Rule r = {0};
    r.when = c == 'P' ? READ_PASS : c == 'M' ? READ_MOVE : c == 'D' ? READ_PASS_OR_MOVE : c-'0';
    if (r.when != UNUSED) {
        if (r.when >= READ_BLOCKED) {
            line("");
            field("Read range from this robot: ","%d",recognition_range(&t->bot[bot],r.when < READ_PASS));
            line(" (horizontal + vertical distance).");
            line("");
        }
        c = menu_choice("0123456789Q","Ball distance from robot? [0] Any  [1-9] Maximum squares  [Q] Cancel");
        if (c == 'Q') return false;
        r.radius = c-'0';
        if (r.when >= READ_PASS) {
            c = menu_choice("18Q","[1] Tackle carrier   [8] Cut off pass   [Q] Cancel");
            if (c == 'Q') return false;
            r.action = c == '1' ? CHASE : CUT_PASS;
        } else {
            line("");
            line("Chase ends beside the carrier (N/S/E/W)? At least 1 in 6 to win the ball.");
            line("Guard home keeps the magnet on to intercept kicks that cross your square.");
            line("");
            menu("[1] %s  [2] Drive / shoot  [3] Pass forward",actions[CHASE]);
            menu("[4] Drop ball   [5] Guard home     [6] Go to square");
            c = menu_choice("12345678Q","[7] Run ahead of ball   [8] Cut off pass   [Q] Cancel");
            if (c == 'Q') return false;
            r.action = c-'1';
        }
        if (can_avoid_scrap(r.action)) {
            line("");
            line("Avoid keeps the magnet on and waits if no clear route opens.");
            line("");
            c = menu_choice("DAQ","Route: [D] Direct   [A] Avoid scrap   [Q] Cancel");
            if (c == 'Q') return false;
            if (c == 'A') r.action |= AVOID_SCRAP;
        }
        if (r.action == WAYPOINT) {
            r.target = pick_square(t,bot,false);
            if (r.target.x == WIDTH) return false;
        }
    }
    t->bot[bot].rule[slot] = r;
    return true;
}
static bool fit(Team *t, int bot)
{
    int w, p;
    budget(t,&w,&p);
    heading("Parts bench");
    field("Robot ","%c",marks[bot]);
    field("   Team weight ","%d/%d",w,WEIGHT_LIMIT);
    field("   Power ","%d/%d",p,POWER_LIMIT);
    end_line();
    line("Each robot fits one drive and one magnet.");
    line("Choose a replacement for this robot. * marks its current parts.");
    line("");
    draw_art(art_bench);
    for (int k = 0; k < 7; ++k) {
        if(k==0) column_headings("Drives");
        if(k==3) column_headings("Magnets");
        Part part = k < 3 ? drives[k] : magnets[k-3];
        int fitted = k < 3 ? drive_type(&t->bot[bot]) : 3+magnet_type(&t->bot[bot]);
        numbered_key(k+1);
        field("","%-7s %c",part.name,fitted==k ? '*' : ' ');
        field("  W","%d",part.weight);
        field(" P","%d",part.power);
        line("   %s",part.effect);
    }
    int c = menu_choice("1234567Q","[Q] Cancel");
    if (c == 'Q') return false;
    if (c <= '3') refit_drive(&t->bot[bot],c-'1');
    else refit_magnet(&t->bot[bot],c-'4');
    return true;
}
static void training_status(const Training *p)
{
    field("Training credits: ","%d",p->available);
    end_line();
    if (p->scheduled) {
        field("League games played: ","%d/%d",p->played,p->scheduled);
        line(". Earn one credit at games %d and %d.",p->first,p->second);
    } else line("Your league games start next season.");
}
static int training_bench(sqlite3 *db,const char *coach,const char *player,int unit,int learned,Team *team)
{
    Season current;
    Training p;
    int rc = season_tick(db,time(NULL),&current);
    if (rc == SQLITE_OK) rc = training_progress(db,coach,&p);
    if (rc != SQLITE_OK) return rc;
    heading("Player training");
    field("","%s",player);
    field("   Unit #","%d",unit);
    end_line();
    training_status(&p);
    line("Each credit adds one skill, one rule slot or one square of read range.");
    line("New skills go to the league with your next lineup submission.");
    line("");
    draw_art(art_bench);
    menu_text("[P] Long pass       ");
    line("Pass one square farther.%s",learned & LONG_PASS ? "  Learned" : "");
    menu_text("[T] Scrap traction  ");
    line("Carry one extra scrap before drag.%s",learned & SCRAP_TRACTION ? "  Learned" : "");
    enum TrainingSkill expansion = learned & FIFTH_SLOT ? SIXTH_SLOT : FIFTH_SLOT;
    if (learned & SIXTH_SLOT) line("    Rule slots      All six instructions unlocked.");
    else {
        menu_text("[E] Add rule slot   ");
        field("Unlock instruction ","%d",expansion == FIFTH_SLOT ? 5 : 6);
        line(".");
    }
    const Robot *r = &team->bot[(unit-1)%SQUAD];
    menu_text("[O] Offensive read  ");
    field("Block or tackle. Range ","%d/3",recognition_range(r,true));
    line(" squares.");
    menu_text("[D] Defensive read  ");
    field("Pass or move.    Range ","%d/3",recognition_range(r,false));
    line(" squares.");
    if (!p.available || learned == TRAINING_MASK) {
        notice(learned == TRAINING_MASK ? "This player has every upgrade." : "No credits available yet.");
        return SQLITE_OK;
    }
    char choices[7] = "Q";
    if (!(learned & OFF_READ_3)) strcat(choices,"O");
    if (!(learned & DEF_READ_3)) strcat(choices,"D");
    if (!(learned & LONG_PASS)) strcat(choices,"P");
    if (!(learned & SCRAP_TRACTION)) strcat(choices,"T");
    if (!(learned & SIXTH_SLOT)) strcat(choices,"E");
    int key = menu_choice(choices,"Choose an unlearned skill to spend one credit. [Q] Cancel");
    if (key == 'Q') return SQLITE_OK;
    enum TrainingSkill skill = expansion;
    if (key == 'O') skill = learned & OFF_READ_2 ? OFF_READ_3 : OFF_READ_2;
    if (key == 'D') skill = learned & DEF_READ_2 ? DEF_READ_3 : DEF_READ_2;
    if (key == 'P') skill = LONG_PASS;
    if (key == 'T') skill = SCRAP_TRACTION;
    rc = train_player(db,coach,unit,skill,time(NULL),team);
    if (rc == SQLITE_CONSTRAINT || rc == SQLITE_BUSY) {
        notice("Your balance or roster changed. Reopen training for the current player.");
    }
    return rc;
}
static void team_books(sqlite3 *db,const char *coach)
{
    for(;;) {
        BookList books;
        int rc=list_books(db,coach,&books);
        if(rc!=SQLITE_OK) { db_error(rc); return; }
        heading("Team playbooks");
        line("Choose a playbook for the workshop. An empty slot copies your active book.");
        line("");
        for(int i=0;i<TEAM_BOOKS;++i) {
            numbered_key(i+1);
            field("", "%-35s",*books.label[i] ? books.label[i] : "(empty)");
            if(books.active==i+1) field("  Active","");
            end_line();
        }
        line("");
        int key=menu_choice("123456RXQ","[1-6] Use playbook   [R] Rename active   [X] Clear saved slot   [Q] Back");
        if(key=='Q') return;
        if(key=='X') {
            key=menu_choice("123456Q","[1-6] Choose saved slot to clear   [Q] Cancel");
            if(key=='Q') continue;
            int slot=key-'0';
            if(slot==books.active || !*books.label[slot-1]) continue;
            field("Clear playbook ", "%s?",books.label[slot-1]); end_line();
            line("");
            if(menu_choice("YN","[Y] Clear   [N] Keep")!='Y') continue;
            rc=clear_book(db,coach,slot,books.label[slot-1]);
        } else {
            bool rename=key=='R';
            int slot=rename ? books.active : key-'0';
            char label[NAME_SIZE]="";
            if(rename || !*books.label[slot-1]) {
                line(rename ? "New name for the active playbook. Enter alone cancels." :
                              "Name the copy of your active playbook. Enter alone cancels.");
                line("");
                if(!input_label(label) || !*label) continue;
                if(!valid_label(label)) { notice("Use a printable playbook name."); continue; }
            }
            rc=rename ? rename_book(db,coach,slot,label) :
                        select_book(db,coach,books.active,slot,*label ? label : NULL);
            if(rc==SQLITE_OK && !rename) return;
        }
        if(rc==SQLITE_BUSY) { notice("The playbooks changed in another session. Please choose again."); continue; }
        if(rc!=SQLITE_OK) { db_error(rc); return; }
    }
}

static void workshop(sqlite3 *db, const char *name, Team *team,const BookList *books)
{
    int bot = 0, retired;
    bool playing;
    RosterNames names;
    int info = roster_info(db,name,&retired,&playing);
    if (info == SQLITE_OK) info = display_names(db,"",name,false,retired,&names);
    if (info != SQLITE_OK) { db_error(info); return; }
    for (;;) {
        const Robot *r = &team->bot[bot];
        heading("Workshop");
        field("Robot ","%c   %s",marks[bot],names.player[bot]);
        field("   Home ","%c%d",'A'+r->home.x,r->home.y+1);
        field("   ","%s + %s",drives[drive_type(r)].name,magnets[magnet_type(r)].name);
        end_line();
        int unit = unit_number(retired,bot);
        field("Unit #","%d",unit);
        line("   %s",unit == retired+1
             ? "Oldest on squad. Retires at the end of its league season." : "Active roster");
        int learned = skills(r);
        int slots = playbook_slots(r);
        field("Training: ","%s%s%d rule slots",learned & LONG_PASS ? "Long pass  " : "",
              learned & SCRAP_TRACTION ? "Scrap traction  " : "",slots);
        field("   Reads ","O%d D%d",recognition_range(r,true),recognition_range(r,false));
        end_line();
        line("Playbook runs from top to bottom. If nothing matches, hold with magnet on.");
        field("Playbook ", "%s",books->label[books->active-1]); end_line();
        line("");
        for (int i = 0; i < SLOTS; ++i) {
            char label[64];
            if (i >= slots && !r->rule[i].when) continue;
            describe(&r->rule[i],label,sizeof label);
            if (i < slots) {
                menu_text("  ");
                numbered_key(i+1);
                field("","%s",label);
                end_line();
            }
            else line("   %d  Inactive: %s",i+1,label);
        }
        line("");
        draw_art(art_bench);
        menu("[1-%d] Rewrite slot   [P] Fit part   [H] Set home square   [T] Train player",slots);
        char choices[16];
        snprintf(choices,sizeof choices,"PHNTQ%.*s",slots,"123456");
        int c = menu_choice(choices,"[N] Next robot       [Q] Clubhouse");
        if (c == 'Q') return;
        if (c == 'N') { bot = (bot+1)%SQUAD; continue; }
        if (c == 'T') {
            int rc = training_bench(db,name,names.player[bot],unit,learned,team);
            if (rc == SQLITE_BUSY || rc == SQLITE_CONSTRAINT) return;
            int current_retired;
            if (rc == SQLITE_OK) rc = roster_info(db,name,&current_retired,&playing);
            if (rc != SQLITE_OK) { db_error(rc); return; }
            if (current_retired != retired) return;
            continue;
        }
        Team next = *team;
        if (c == 'H') {
            Point home = pick_square(team,bot,true);
            if (home.x == WIDTH) continue;
            next.bot[bot].home = home;
        } else if (c == 'P') {
            if (!fit(&next,bot)) continue;
        } else if (!edit_rule(&next,bot,c-'1')) continue;
        if (!valid_team(&next)) {
            notice(c == 'H' ? "A teammate already starts there." : "That part exceeds the squad budget.");
            continue;
        }
        int rc = save_book_edit(db,name,books->active,team,&next);
        if (rc != SQLITE_OK) { db_error(rc); return; }
        *team = next;
    }
}
static const char *read_label(uint8_t cue)
{
    switch (cue) {
        case BLOCK_CUE: return "Read: block";
        case TACKLE_CUE: return "Read: tackle";
        case PRESSURE: return "Read: block + tackle";
        case PASS_CUE: return "Read: pass";
        case MOVE_CUE: return "Read: move";
        case ATTACK_PLAY: return "Read: pass + move";
        default: return "";
    }
}
enum { TURN_MS = 250, GOAL_HOLD_MS = 750, RETURN_MS = 125, RETURN_STEPS = 8,
       FIRST_PITCH_ROW = 4, SCORE_ROW = FIRST_PITCH_ROW + HEIGHT + 1 };

/* During playback send only changed squares. The home/away markings and
   coordinate labels stay on screen for the entire match. */
static bool update_pitch(const Frame *before,const Frame *after,int selected)
{
    for (int y = 0; y < HEIGHT; ++y) {
        PitchRow old = {0}, next = {0};
        int first = -1;
        for (int x = 0; x <= WIDTH; ++x) {
            int left = LEFT + 1 + x*TILE;
            if (x < WIDTH) {
                draw_square(&old,before,x,y,selected);
                draw_square(&next,after,x,y,selected);
                if (memcmp(&old.cell[left],&next.cell[left],TILE*sizeof(Ink))) {
                    if (first < 0) first = left;
                    continue;
                }
            }
            if (first >= 0) {
                if (!od_try_set_cursor(FIRST_PITCH_ROW+y,first+1)) return false;
                print_cells(next.cell+first,left-first);
                first = -1;
            }
        }
    }
    return true;
}

static Point return_position(Point from,Point home,int step)
{
    return (Point){(from.x*(RETURN_STEPS-step) + home.x*step + RETURN_STEPS/2)/RETURN_STEPS,
                   (from.y*(RETURN_STEPS-step) + home.y*step + RETURN_STEPS/2)/RETURN_STEPS};
}

static void film_status(const Fixture *m,const Frame *f,int n,int id,bool returning,
                        Point home,bool own,bool updating)
{
    const char *status = "";
    if (returning) status = "Returning to kickoff";
    else if (n == TURNS) status = f->scored >= 0 ? "GOAL!  Full time" : "Full time";
    else if (f->scored >= 0) status = "GOAL!";
    if (updating) od_clr_line();
    field("Turn ","%02d/%d",n,TURNS);
    field("   Score ","%d - %d",f->score[0],f->score[1]);
    field("   Ball ","%c",f->owner < 0 ? BALL : marks[f->owner]);
    field(" at ","%c%d",'A'+f->ball.x,1+f->ball.y);
    line("   %s",status);

    if (updating) od_clr_line();
    field("Robot ","%c",marks[id]);
    if (returning) {
        field("   Returning to ","%c%d",'A'+home.x,1+home.y);
        end_line();
    } else if (!own) line("   Scouting view");
    else if (f->slot[id] >= 0) {
        char label[66];
        describe(&m->team[id/SQUAD].bot[id%SQUAD].rule[f->slot[id]],label,sizeof label);
        field("   Rule ","%d",f->slot[id]+1);
        line("   %s",label);
    } else line("   %s",n ? "No rule matched -> hold" : "Kickoff");

    if (updating) od_clr_line();
    field("Square ","%c%d",'A'+f->pos[id].x,1+f->pos[id].y);
    if (returning) end_line();
    else {
        field("   Magnet ","%-3s",f->on[id] ? "on" : "off");
        field("   Scrap ","%d",f->load[id]);
        line("   %s  %s",own && n ? outcomes[f->outcome[id]] : "",
             own ? read_label(f->read[id]) : "");
    }
}

static int film_key(bool playing,DWORD seconds,WORD ms)
{
    const char *keys = " NPGK123ABCQ";
    if (!playing) return od_get_answer(keys);
    tODInputEvent event;
    /* A slow terminal can spend the whole frame drawing. Still accept a key. */
    BOOL queued = od_poll_input(&event,GETIN_NORMAL,NULL,NULL);
    while (queued || od_get_input_until(&event,seconds,ms,GETIN_NORMAL)) {
        queued = FALSE;
        int c = toupper((unsigned char)event.chKeyPress);
        if (event.EventType == EVENT_CHARACTER && c && strchr(keys,c)) return c;
    }
    return 0;
}
static void watch(sqlite3 *db,const Fixture *m, const Replay *replay, const bool mine[2])
{
    RosterNames names[2];
    for (int i = 0; i < 2; ++i) {
        int rc = display_names(db,"",m->name[i],i ? m->computer : m->home_cpu,
                               m->retired[i],&names[i]);
        if (rc != SQLITE_OK) { db_error(rc); return; }
    }
    int n = 0, id = mine[1] ? SQUAD : 0;
    bool playing = false, redraw = true;
    int return_step = 0;
    INT controls_row = 0, controls_col = 0;
    BOOL local = FALSE;
    od_get_launch_info(&local,NULL,NULL,NULL);
    DWORD generation = 0;
    Frame previous;
    for (;;) {
        if (wait_for_screen()) {
            playing = false;
            redraw = true;
        }
        const Frame *record = &replay->turn[n];
        DWORD seconds = 0;
        WORD ms = 0;
        if (playing) {
            od_get_time(&seconds,&ms);
            ms += return_step ? RETURN_MS : record->scored >= 0 ? GOAL_HOLD_MS : TURN_MS;
            seconds += ms/1000;
            ms %= 1000;
        }

        Frame display = *record;
        if (return_step) {
            /* Film from any board includes the public starting positions. */
            const Frame *kickoff = &replay->turn[0];
            for (int i = 0; i < BOTS; ++i)
                display.pos[i] = return_position(record->pos[i],kickoff->pos[i],return_step);
            display.ball = return_position(record->ball,kickoff->ball,return_step);
            display.owner = -1;
        }
        const Frame *f = &display;
        /* Chat, time warnings and resizes can invalidate the previous frame. */
        if (!od_supports_cursor() || generation != od_screen_generation(!local))
            redraw = true;
        if (!redraw && (!update_pitch(&previous,f,id) || !od_try_set_cursor(SCORE_ROW,1))) {
            redraw = true;
            continue; /* Recheck the window before drawing the whole pitch. */
        }
        if (redraw) {
            od_clr_scr();
            field("MATCH FILM   123  ","%.25s",names[0].team);
            field("   vs   ","%.25s",names[1].team);
            line("  ABC");
            pitch(f,id);
        }
        previous = display;
        film_status(m,f,n,id,return_step != 0,replay->turn[0].pos[id],mine[id/SQUAD],!redraw);
        if (redraw) {
            field("Rules v","%d",m->rules);
            field("  Seed ","%" PRIu32,m->seed);
            line("  %c scrap  %c ball  [%.35s]",SCRAP,BALL,
                 *names[id/SQUAD].player[id%SQUAD] ? names[id/SQUAD].player[id%SQUAD] : "inspecting");
            line("");
            menu("[Space] %-10s [N] Next   [P] Previous   [G] Next goal/end   [K] Kickoff",
                 playing ? "Pause" : n == TURNS ? "Play again" : "Play");
            menu_text("[1-3/A-C] Inspect robot   [Q] Back");
            flush_line();
            od_get_cursor(&controls_row,&controls_col);
        } else if (!od_try_set_cursor(controls_row,controls_col)) {
            redraw = true;
            continue;
        }
        generation = od_screen_generation(!local);
        int c = film_key(playing,seconds,ms);
        if (!c) {
            if (!playing) return;
            if (record->scored >= 0 && return_step < RETURN_STEPS) ++return_step;
            else {
                return_step = 0;
                ++n;
            }
            playing = n < TURNS;
            redraw = !playing;
            continue;
        }
        redraw = true;
        if (c == ' ') {
            playing = !playing;
            if (playing && n == TURNS) n = 0;
            continue;
        }
        playing = false;
        return_step = 0;
        if (c == 'Q') return;
        if (c == 'N' && n < TURNS) ++n;
        if (c == 'P' && n > 0) --n;
        if (c == 'K') n = 0;
        if (c == 'G' && n < TURNS) {
            do { ++n; } while (n < TURNS && replay->turn[n].scored < 0);
        }
        if (c >= '1' && c <= '3') id = c-'1';
        if (c >= 'A' && c <= 'C') id = SQUAD+c-'A';
    }
}
static void review(sqlite3 *db,const Fixture *m,const char *viewer)
{
    Replay replay;
    simulate(m->team,m->seed,&replay);
    bool mine[] = {!m->home_cpu && sqlite3_stricmp(m->name[0],viewer)==0,
                   !m->computer && sqlite3_stricmp(m->name[1],viewer)==0};
    watch(db,m,&replay,mine);
}
static int watch_network(sqlite3 *db,sqlite3_int64 id,const char *viewer,Fixture *m)
{
    Replay replay;
    bool mine[2];
    int rc=network_replay(db,id,viewer,m,&replay,mine);
    if(rc==SQLITE_OK) watch(db,m,&replay,mine);
    return rc;
}
static void practice(sqlite3 *db,const char *coach,int opponent)
{
    if(network_mode(db)==MEMBER) {
        int rc=network_practice(db,coach,opponent);
        if(rc==SQLITE_OK) notice("Scrimmage requested. Watch the film after the hub replies.");
        else db_error(rc);
        return;
    }
    Fixture game={.rules=RULESET,.computer=true};
    sqlite3_randomness(sizeof game.seed,&game.seed);
    sqlite3_snprintf(NAME_SIZE,game.name[0],"%s",coach);
    sqlite3_snprintf(NAME_SIZE,game.name[1],"%s",computer_accounts[opponent]);
    game.team[1]=computer_team(opponent);
    int rc=sqlite3_exec(db,"BEGIN IMMEDIATE",NULL,NULL,NULL);
    if(rc!=SQLITE_OK) { db_error(rc); return; }
    rc=load_coach(db,coach,&game.team[0]);
    bool playing;
    if(rc==SQLITE_OK) rc=roster_info(db,coach,&game.retired[0],&playing);
    if(rc==SQLITE_OK) rc=record_exhibition(db,&game);
    if(rc==SQLITE_OK) rc=sqlite3_exec(db,"COMMIT",NULL,NULL,NULL);
    if(rc!=SQLITE_OK) {
        sqlite3_exec(db,"ROLLBACK",NULL,NULL,NULL);
        db_error(rc);
    } else review(db,&game,coach);
}
static void utc_date(sqlite3_int64 stamp,char buf[24])
{
    time_t t = (time_t)stamp;
    struct tm *utc = gmtime(&t);
    if (!utc || !strftime(buf,24,"%Y-%m-%d %H:%M",utc)) strcpy(buf,"?");
}
static void opening_opponent(sqlite3 *db,const char *coach)
{
    for(int offset=0;;) {
        heading("Choose your opening exhibition");
        line("Pick the opponent for your first kickoff. This game is an exhibition.");
        line("");
        sqlite3_stmt *q;
        int rc=sqlite3_prepare_v2(db,"SELECT id,coalesce(coach,cpu_name) FROM active_clubs"
            " WHERE coach IS NOT ? ORDER BY id<=0 DESC,id DESC LIMIT 9 OFFSET ?",-1,&q,NULL);
        if(rc!=SQLITE_OK) { db_error(rc); return; }
        sqlite3_bind_text(q,1,coach,-1,SQLITE_STATIC);
        sqlite3_bind_int(q,2,offset);
        int ids[PAGE_ROWS],count=0;
        while((rc=sqlite3_step(q))==SQLITE_ROW) {
            if(count==PAGE_ROWS) { ++count; break; }
            ids[count]=sqlite3_column_int(q,0);
            RosterNames names;
            rc=display_names(db,"",(const char*)sqlite3_column_text(q,1),ids[count]<=0,-1,&names);
            if(rc!=SQLITE_OK) break;
            numbered_key(++count);
            line("%s%s",names.team,ids[count-1]<=0 ? "  (computer)" : "");
        }
        sqlite3_finalize(q);
        if(rc!=SQLITE_DONE && rc!=SQLITE_ROW) { db_error(rc); return; }
        int c=menu_choice("12345678PNQ","[1-8] Choose team   [P/N] Page   [Q] Clubhouse");
        if(c=='Q') return;
        if(c=='N' && count>PAGE_ROWS) offset+=PAGE_ROWS;
        if(c=='P' && offset) offset-=PAGE_ROWS;
        if(c>='1' && c<='8' && c-'1'<count) {
            rc=choose_opening(db,coach,ids[c-'1'],time(NULL));
            if(rc==SQLITE_OK) notice(network_mode(db)==MEMBER ? "Exhibition choice queued for the hub." : "Opening exhibition booked.");
            else if(rc==SQLITE_NOTFOUND) notice("This opening exhibition is no longer available.");
            else db_error(rc);
            return;
        }
    }
}
static void lineup_orders(sqlite3 *db,const char *coach,const char *book)
{
    OrderGame game;
    int rc=next_league_game(db,coach,time(NULL),&game);
    heading("Submit league lineup");
    field("Playbook      ", "%s",book); end_line();
    if(rc==SQLITE_OK) {
        RosterNames rival;
        rc=display_names(db,"",game.name,game.cpu,-1,&rival);
        if(rc!=SQLITE_OK) { db_error(rc); return; }
        char date[24];
        utc_date(game.kickoff,date);
        field("Next opponent ", "%s",rival.team); end_line();
        field("Kickoff       ", "%s UTC",date); end_line();
        if(game.kickoff>time(NULL)+DAY_SECONDS) line("The schedule is confirmed 24 hours before kickoff.");
    } else if(rc==SQLITE_NOTFOUND) line("No upcoming league game on the schedule yet.");
    else { db_error(rc); return; }
    line("Your team uses the latest submitted lineup at every kickoff.");
    if(network_mode(db)==MEMBER) line("Allow time for your lineup to reach the hub.");
    line("");
    if(menu_choice("SQ","[S] Submit workshop lineup   [Q] Clubhouse")=='S') {
        rc=submit_lineup(db,coach,SEND_LINEUP,time(NULL));
        if(rc==SQLITE_NOTFOUND) notice("Waiting for team registration before sending the lineup.");
        else if(rc!=SQLITE_OK) db_error(rc);
        else notice(network_mode(db)==MEMBER ? "League lineup queued for the hub." : "League lineup submitted.");
    }
}
static void league_board(sqlite3 *db,const char *coach)
{
    int season = 0, offset = 0;
    char tab = 'T';
    int mode=network_mode(db);
    bool interbbs=mode==HUB || mode==MEMBER;
    for (;;) {
        Season current;
        int rc = season_tick(db,time(NULL),&current);
        if (rc != SQLITE_OK) { db_error(rc); return; }
        int newest = current.id ? current.id : 1;
        int oldest = newest > 2 ? newest-2 : 1;
        if (!season || season < oldest) { season = newest; offset = 0; }
        const char *title = "League schedule";
        switch (tab) {
            case 'T': title="League table"; break;
            case 'F': title="Scouting films"; break;
            case 'C': title="InterBBS cup"; break;
            case 'U': title="Player statistics"; break;
            case 'H': title="All-time team records"; break;
        }
        heading(title);
        sqlite3_int64 start=0,close=0;
        if (tab == 'H') line(interbbs ? "All seasons   League, exhibitions and InterBBS playoffs" : "All seasons   League and exhibitions");
        else if (current.id) {
            char end[24];
            sqlite3_stmt *dates;
            rc=sqlite3_prepare_v2(db,"SELECT start,coalesce((SELECT stamp FROM early_close WHERE season=id),start+days*86400) FROM seasons WHERE id=?",-1,&dates,NULL);
            if(rc!=SQLITE_OK) { db_error(rc); return; }
            sqlite3_bind_int(dates,1,season);
            rc=sqlite3_step(dates);
            if(rc==SQLITE_ROW) {
                start=sqlite3_column_int64(dates,0);
                close=sqlite3_column_int64(dates,1);
                utc_date(close,end);
            }
            sqlite3_finalize(dates);
            if(rc!=SQLITE_ROW) { db_error(rc); return; }
            rc=SQLITE_OK;
            field("Season ","%d   %s",season,season == newest ? "Current" : "Final");
            field("   Close: ","%s UTC",end);
            end_line();
        } else line("Preseason   The first coach starts the season.");
        int count = 0;
        GameListing games[PAGE_ROWS+1];
        if (tab == 'T') {
            Standing rows[PAGE_ROWS+1];
            rc = season_standings(db,season,offset,rows,&count);
            column_headings("     Team                             W    D    L    GF    GA    Pts");
            for (int i = 0; rc == SQLITE_OK && i < PAGE_ROWS && i < count; ++i) {
                Standing *r = &rows[i];
                RosterNames names;
                rc = display_names(db,"",r->name,r->cpu,-1,&names);
                if (rc != SQLITE_OK) break;
                field("","%3d  %-26.26s",offset+i+1,names.team);
                line(" %-3s %4d %4d %4d %5d %5d %6d",r->cpu ? "CPU" : "",
                     r->won,r->drawn,r->lost,r->gf,r->ga,r->pts);
            }
            line("Win 3   Draw 1   Loss 0   Ties: goal difference, then goals scored.");
            if (season == newest && current.id) {
                int retired; bool playing;
                if (rc == SQLITE_OK) rc = roster_info(db,coach,&retired,&playing);
                if (rc == SQLITE_OK && playing) line("Your oldest is robot %c (unit #%d). It retires at season close.",
                                                       marks[retired%SQUAD],retired+1);
                else if (rc == SQLITE_OK) line("Your team enters the next season. Practice matches are available now.");
            }
        } else if (tab == 'U') {
            PlayerLine rows[PAGE_ROWS+1];
            rc = player_lines(db,season,offset,rows,&count);
            column_headings("League / BBS  Team           Player           Unit   GP Poss  Sh Pass Tkl   G");
            for(int i=0;rc==SQLITE_OK && i<count && i<PAGE_ROWS;++i) {
                const PlayerLine *p=&rows[i];
                RosterNames names;
                rc = display_names(db,p->board,p->coach,p->cpu,p->unit-1,&names);
                if (rc != SQLITE_OK) break;
                line("%-12.12s %-14.14s %-16.16s %4d %4d %4d %3d %4d %3d %3d",
                     *p->board ? p->board : p->cpu ? "League CPU" : "League",names.team,names.player[(p->unit-1)%SQUAD],p->unit,
                     p->games,p->poss,p->shots,p->passes,p->tackles,p->goals);
            }
            if(rc==SQLITE_OK && !count) line("Individual records begin with a completed game.");
            line("Poss = turns with ball. Sh = shots. Tkl = tackles won. G = goals.");
        } else if (tab == 'H') {
            TeamLine rows[PAGE_ROWS+1];
            rc = team_history(db,offset,rows,&count);
            column_headings("Competition / BBS    Team                      W      D      L     GF     GA");
            for(int i=0;rc==SQLITE_OK && i<count && i<PAGE_ROWS;++i) {
                const TeamLine *p=&rows[i];
                RosterNames names;
                rc = display_names(db,p->board,p->coach,p->cpu,-1,&names);
                if (rc != SQLITE_OK) break;
                line("%-20.20s %-20.20s %6d %6d %6d %6d %6d",
                     *p->board ? p->board : p->exhibition ? (p->cpu ? "Exhibition CPU" : "Exhibition") :
                     p->cpu ? "League CPU" : "League",names.team,
                     p->won,p->drawn,p->lost,p->gf,p->ga);
            }
        } else {
            rc = season_games(db,season,offset,tab,games,&count);
            if (rc==SQLITE_OK && tab=='C') {
                char event[NAME_SIZE],winner[NAME_SIZE],board[NAME_SIZE];
                int result=cup_champion(db,season,event,winner,board);
                if(result==SQLITE_OK) {
                    RosterNames names;
                    rc=display_names(db,board,winner,false,-1,&names);
                    if(rc==SQLITE_OK) line("%.25s champion: %.22s  %s",event,names.team,board);
                }
                else if(result!=SQLITE_NOTFOUND) rc=result;
            }
            column_headings("    Kickoff (UTC)       Home                 Away                 Score");
            for (int i = 0; rc == SQLITE_OK && i < PAGE_ROWS && i < count; ++i) {
                GameListing *g = &games[i];
                RosterNames home, away;
                rc = display_names(db,g->round ? g->hboard : "",g->home,g->home_cpu,-1,&home);
                if (rc == SQLITE_OK)
                    rc = display_names(db,g->round ? g->aboard : "",g->away,g->away_cpu,-1,&away);
                if (rc != SQLITE_OK) break;
                char date[24] = "Exhibition", score[24] = "Scheduled";
                if (g->film) snprintf(score,sizeof score,"%d-%d",g->hg,g->ag);
                if (g->round) {
                    if (g->hp || g->ap) snprintf(score,sizeof score,"%d-%d p%d-%d",g->hg,g->ag,g->hp,g->ap);
                    numbered_key(i+1);
                    line("Cup R%d  %.12s %.15s / %.12s %.15s  %s",g->round,home.team,
                         g->hboard,away.team,g->aboard,score);
                    continue;
                }
                if (g->kickoff) utc_date(g->kickoff,date);
                numbered_key(i+1);
                line("%-18s  %-15.15s %-3s  %-15.15s %-3s  %s",date,home.team,g->home_cpu?"CPU":"",
                     away.team,g->away_cpu?"CPU":"",score);
            }
            if (!count) line("No games on this page yet.");
            menu_text("[1-8] Watch a completed game");
            if(tab=='S' && rc==SQLITE_OK && count && games[0].kickoff>=start) {
                int week=(int)((games[0].kickoff-start)/(7*DAY_SECONDS)),mask;
                int status=coach_byes(db,season,coach,week,&mask);
                if(status==SQLITE_OK) {
                    field("   Your byes (UTC) ","");
                    for(int day=0;day<7;++day) {
                        sqlite3_int64 stamp=start+(sqlite3_int64)(week*7+day)*DAY_SECONDS+DAY_SECONDS/2;
                        if(stamp>=close || !bye_on(mask,day)) continue;
                        char date[24];
                        utc_date(stamp,date);
                        field("","%.5s ",date+5);
                    }
                } else if(status!=SQLITE_NOTFOUND) rc=status;
            }
            end_line();
        }
        if (rc != SQLITE_OK) { db_error(rc); return; }
        line("");
        draw_art(tab == 'F' ? art_film : art_cup);
        menu(interbbs ? "[T] Table   [S] Schedule   [F] Films   [C] InterBBS cup" : "[T] Table   [S] Schedule   [F] Films");
        menu("[U] Player stats   [H] All-time team records   [Q] Clubhouse");
        menu_text("[P/N] Page   [B/L] Earlier/later season");
        field("   Page ","%d",1+offset/PAGE_ROWS);
        int c = read_choice(interbbs ? "TSFCUHQPNBL12345678" : "TSFUHQPNBL12345678");
        if (c == 'Q') return;
        if (strchr("TSFCUH",c)) { tab = c; offset = 0; }
        if (c == 'P' && offset) offset -= PAGE_ROWS;
        if (c == 'N' && count > PAGE_ROWS) offset += PAGE_ROWS;
        if (c == 'B' && season > oldest) { --season; offset = 0; }
        if (c == 'L' && season < newest) { ++season; offset = 0; }
        if (strchr("SCF",tab) && c >= '1' && c <= '8' && c-'1' < count && games[c-'1'].film) {
            Fixture m;
            GameListing *game = &games[c-'1'];
            if(mode==MEMBER || game->round) {
                rc=watch_network(db,game->film,coach,&m);
            } else {
                rc = fixture_film(db,game->film,&m);
                if (rc == SQLITE_OK) review(db,&m,coach);
            }
            if(rc!=SQLITE_OK) db_error(rc);
        }
    }
}
static sqlite3 *session_db;
static char session_team[NAME_SIZE];
static void submit_on_disconnect(void)
{
    if(session_db) submit_lineup(session_db,session_team,SEND_CHANGES,time(NULL));
}
static void clubhouse_row(const char *left,const char *right)
{
    char row[80];
    snprintf(row,sizeof row,"%-31s%s",left,right);
    menu_text(row);
}

static int clubhouse(sqlite3 *db, const char *name)
{
    /* Completing registration claims the name before a local coach can take
       a schedule slot. Existing teams still settle rollover before naming rookies. */
    RosterNames names;
    int rc=read_names(db,"",name,-1,&names);
    if(rc==SQLITE_OK && !*names.team) rc=register_roster(db,name,&names);
    if(rc!=SQLITE_OK) return rc;
    for (;;) {
        Team team;
        rc = load_coach(db,name,&team);
        if (rc == SQLITE_OK) rc = register_roster(db,name,&names);
        int mode=network_mode(db);
        if(rc==SQLITE_OK && mode>STANDALONE) rc=submit_lineup(db,name,REGISTER_TEAM,time(NULL));
        if(rc!=SQLITE_OK) return rc;
        session_db=db;
        sqlite3_snprintf(NAME_SIZE,session_team,"%s",name);
        od_control.od_before_exit=submit_on_disconnect;
        Training progress;
        rc = training_progress(db,name,&progress);
        if (rc != SQLITE_OK) return rc;
        BookList books;
        rc=list_books(db,name,&books);
        if(rc!=SQLITE_OK) return rc;
        heading("Clubhouse");
        field("Coach ","%s",names.coach);
        end_line();
        field("Team  ","%s",names.team);
        end_line();
        bool opening=false;
        rc=opening_available(db,name,time(NULL),&opening);
        if(rc!=SQLITE_OK) return rc;
        if (progress.scheduled) {
            field("League ","%d/%d games played",progress.played,progress.scheduled);
            end_line();
        } else if(mode==MEMBER) line("Waiting for a schedule from the league hub.");
        else line("League entry queued for next season. Practice opponents are available now.");
        if (progress.available)
            menu("%d training credit%s ready. Open [W] Workshop, then [T] Train player.",
                 progress.available,progress.available == 1 ? "" : "s");
        field("Playbook ", "%s",books.label[books.active-1]); end_line();
        line("Leaving the door submits your workshop changes for league play.");
        line("");
        draw_art(art_pitch);
        if(opening) menu("[E] Choose opening exhibition");
        clubhouse_row("[S] Practice scrimmage","[W] Workshop");
        end_line();
        clubhouse_row("[R] Review latest game","[B] Team playbooks");
        end_line();
        clubhouse_row("[L] League table and scouting","[O] Submit league lineup");
        end_line();
        clubhouse_row("[?] How to play","[Q] Return to BBS");
        int c = read_choice("SWRL?QOEB");
        if (c == 'Q') return submit_lineup(db,name,SEND_CHANGES,time(NULL));
        if (c == 'E') { if(opening) opening_opponent(db,name); continue; }
        if (c == 'O') { lineup_orders(db,name,books.label[books.active-1]); continue; }
        if (c == 'L') { league_board(db,name); continue; }
        if (c == 'B') { team_books(db,name); continue; }
        if (c == 'W') { workshop(db,name,&team,&books); continue; }
        if (c == '?') {
            heading("Coach's notes");
            line("Get the steel ball into the opponent's goal within 144 turns.");
            line("Defense opens, attack reads and commits, then defense can tackle or intercept.");
            line("Cut off pass moves into the expected passing lane with the magnet on.");
            line("For a takeaway, use Enemy carries -> Chase ball / tackle.");
            line("Finish one square N/S/E/W of the carrier for a tackle attempt.");
            line("Tracks and Clamp give grip for winning tackles and keeping possession.");
            line("Avoid scrap routes around metal each turn. Direct can cross a pile.");
            line("Run ahead of ball uses your home row and keeps the magnet on for a pass.");
            line("Drive / shoot aims for the nearest goal row. One shot in 12 drifts a row.");
            line("Pass aims at the teammate furthest upfield.");
            line("Guard home: robot 1 tracks the ball across goal. Others guard their home.");
            line("A pass or shot crossing your square can be intercepted. Clamp helps.");
            line("Drop and Go to square switch the magnet off, releasing ball and scrap.");
            line("Scrap shortens kicks and can slow movement to every other turn.");
            line("Study the game film, then try revised orders in a practice scrimmage.");
            notice("Press O to submit your lineup now. Exiting also submits changes.");
            continue;
        }
        if (c == 'R') {
            Fixture m = {0};
            if(mode==MEMBER) {
                sqlite3_stmt *q;
                rc=sqlite3_prepare_v2(db,"SELECT max(id) FROM fixtures WHERE ((home_cpu=0 AND home=?1) OR (cpu=0 AND away=?1))"
                    " AND season>=(SELECT max(id)-2 FROM seasons)",-1,&q,NULL);
                if(rc==SQLITE_OK) {
                    sqlite3_bind_text(q,1,name,-1,SQLITE_STATIC);
                    rc=sqlite3_step(q);
                    sqlite3_int64 id=rc==SQLITE_ROW ? sqlite3_column_int64(q,0) : 0;
                    sqlite3_finalize(q);
                    if(rc==SQLITE_ROW) rc=id ? watch_network(db,id,name,&m) : SQLITE_NOTFOUND;
                }
                if(rc==SQLITE_NOTFOUND) notice("No film received yet.");
                else if(rc!=SQLITE_OK) db_error(rc);
                continue;
            }
            rc = latest_fixture(db,name,&m);
            if (rc == SQLITE_NOTFOUND) { notice("Your first scrimmage is waiting. Press S in the clubhouse."); continue; }
            if (rc != SQLITE_OK) { db_error(rc); continue; }
            review(db,&m,name);
        } else if(c=='S') {
            heading("Practice opponents");
            draw_art(art_pitch);
            for(int i=0;i<COMPUTER_TEAMS;++i) {
                numbered_key(i+1);
                field("","%-22s",computer_names[i]);
                line("  %s",computer_styles[i]);
            }
            int choice=menu_choice("12345Q","[Q] Clubhouse");
            if(choice!='Q') practice(db,name,choice-'1');
        }
    }
}
int main(int argc, char **argv)
{
    const char *league=NULL;
    bool maintain=false;
    int count=1;
    for(int i=1;i<argc;++i) {
        if(!strcmp(argv[i],"--league")) {
            if(league || ++i==argc || !*argv[i] || !strcmp(argv[i],"--maint")) {
                fprintf(stderr,"Usage: scrap-league [--league NAME] [--maint | OpenDoors options]\n");
                return 2;
            }
            league=argv[i];
        } else if(!strcmp(argv[i],"--maint")) maintain=true;
        else argv[count++]=argv[i];
    }
    if(maintain) {
        if(count!=1) {
            fprintf(stderr,"Usage: scrap-league [--league NAME] --maint\n");
            return 2;
        }
        return run_game_maintenance(league);
    }
    argv[count]=NULL;
    argc=count;
    strcpy(od_control.od_prog_name,"Scrap League");
    strcpy(od_control.od_prog_version,"0.1");
    od_parse_cmd_line(argc,argv);
    if (od_control.od_force_local && od_control.user_name[0])
        od_control.od_disable |= DIS_NAME_PROMPT;
    od_control.od_disable |= OD_EOF_DISCONNECT;
    od_init();
    od_control.od_no_ra_codes = TRUE;
    const char *name = od_control.user_handle[0] ? od_control.user_handle : od_control.user_name;
    if (!*name) {
        line("OpenDoors requires a caller name. For local play add -USERNAME Coach.");
        od_exit(1,FALSE);
    }
    if (!title_screen()) { od_exit(0,FALSE); return 0; }
    sqlite3 *db = NULL;
    char key[NAME_SIZE];
    int rc=open_door_league(league,name,key,&db);
    Season season;
    if(rc==SQLITE_OK) rc=season_tick(db,time(NULL),&season);
    if(rc==SQLITE_OK) rc=clubhouse(db,key);
    if(rc==SQLITE_AUTH) notice("The sysop has disabled your access.");
    else if(rc==SQLITE_NOTFOUND && !db) notice("Unknown league. Check the door launcher.");
    else if(rc!=SQLITE_OK) db_error(rc);
    session_db=NULL;
    sqlite3_close(db);
    od_exit(rc == SQLITE_OK ? 0 : 1,FALSE);
    return 0;
}
