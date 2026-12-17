#ifndef SCRAP_COMPUTER_H
#define SCRAP_COMPUTER_H
#include "game.h"

enum { COMPUTER_TEAMS = 5 };
extern const char *const computer_accounts[COMPUTER_TEAMS];
extern const char *const computer_names[COMPUTER_TEAMS];
extern const char *const computer_styles[COMPUTER_TEAMS];
Team computer_team(int index);
#endif
