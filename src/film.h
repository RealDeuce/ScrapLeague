#ifndef SCRAP_FILM_H
#define SCRAP_FILM_H
#include "game.h"

/* Six kickoff squares and eight scrap squares. A turn can also contain a
   fresh scrap scatter, six robot events, a header, two cue masks, a pickup
   mask and a loose-ball square. Each square occupies two bytes. */
enum { FILM_MAX = 2*(BOTS+8) + TURNS*(16+BOTS+1+2+1+2) };
size_t film_encode(const Replay *r, uint8_t out[FILM_MAX]);
bool film_decode(const void *data, size_t size, Replay *r);
#endif
