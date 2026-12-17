#include "film.h"
#include <string.h>

enum { PICKUPS=32, READS=64, LOOSE_MOVED=128 };
static const int dx[] = {0,-1,1,0,0}, dy[] = {0,0,0,-1,1};
_Static_assert(BOTS==6 && NO_CLEAR_ROUTE<16,"robot event layout");

static bool same(Point a,Point b) { return a.x==b.x && a.y==b.y; }

static void put_point(uint8_t **out,Point p)
{
    *(*out)++=p.x;
    *(*out)++=p.y;
}

/* The frame following a goal already includes the first turn's pickups.
   Put those pieces back at the collecting robots' feet for the new scatter. */
static bool put_scatter(uint8_t **out,const Frame *f)
{
    uint8_t floor[HEIGHT][WIDTH];
    memcpy(floor,f->scrap,sizeof floor);
    for(int i=0;i<BOTS;++i) {
        Point p=f->pos[i];
        if(p.x>=WIDTH || p.y>=HEIGHT || f->load[i]>8) return false;
        floor[p.y][p.x]+=f->load[i];
    }
    int count=0;
    for(int y=0;y<HEIGHT;++y) for(int x=0;x<WIDTH;++x) {
        count+=floor[y][x];
        if(count>8) return false;
        for(int k=0;k<floor[y][x];++k) put_point(out,(Point){x,y});
    }
    return count==8;
}

size_t film_encode(const Replay *r,uint8_t out[FILM_MAX])
{
    uint8_t *p=out;
    const Frame *kick=&r->turn[0];
    for(int i=0;i<BOTS;++i) put_point(&p,kick->pos[i]);
    if(!put_scatter(&p,kick)) return 0;
    for(int n=1;n<=TURNS;++n) {
        const Frame *before=&r->turn[n-1], *f=&r->turn[n];
        if(before->scored>=0) {
            if(!put_scatter(&p,f)) return 0;
            before=kick;
        }
        uint8_t *header=p++;
        int pickups=0, first=0, second=0;
        for(int i=0;i<BOTS;++i) {
            int dir=0;
            while(dir<5 && (before->pos[i].x+dx[dir]!=f->pos[i].x ||
                            before->pos[i].y+dy[dir]!=f->pos[i].y)) ++dir;
            if(dir==5 || f->outcome[i]>NO_CLEAR_ROUTE) return 0;
            *p++=f->outcome[i] | (dir<<4) | (f->on[i]<<7);
            if(f->load[i]>before->load[i]) pickups|=1<<i;
            if(f->read[i] & (BLOCK_CUE|PASS_CUE)) first|=1<<i;
            if(f->read[i] & (TACKLE_CUE|MOVE_CUE)) second|=1<<i;
        }
        *header=(f->owner+1) | ((f->scored+1)<<3);
        if(pickups) { *header|=PICKUPS; *p++=pickups; }
        if(first || second) { *header|=READS; *p++=first; *p++=second; }
        if(f->owner<0 && !same(f->ball,before->ball)) {
            *header|=LOOSE_MOVED;
            put_point(&p,f->ball);
        }
    }
    return (size_t)(p-out);
}

typedef struct { const uint8_t *p,*end; } Reader;

static bool get_point(Reader *in,Point *point)
{
    if(in->end-in->p<2) return false;
    *point=(Point){in->p[0],in->p[1]};
    in->p+=2;
    return point->x<WIDTH && point->y<HEIGHT;
}
static bool get_scatter(Reader *in,Frame *f)
{
    memset(f->scrap,0,sizeof f->scrap);
    for(int i=0;i<8;++i) {
        Point square;
        if(!get_point(in,&square)) return false;
        ++f->scrap[square.y][square.x];
    }
    return true;
}
static bool distinct(const Frame *f,int i)
{
    for(int j=0;j<i;++j) if(same(f->pos[i],f->pos[j])) return false;
    return true;
}

static bool get_turn(Reader *in,Frame *f)
{
    if(in->end-in->p<1+BOTS) return false;
    unsigned header=*in->p++;
    const uint8_t *events=in->p;
    in->p+=BOTS;
    unsigned pickups=0, first=0, second=0;
    if(header & PICKUPS) {
        if(in->p==in->end) return false;
        pickups=*in->p++;
    }
    if(header & READS) {
        if(in->end-in->p<2 || f->owner<0) return false;
        first=*in->p++;
        second=*in->p++;
    }
    if((pickups|first|second)>>BOTS) return false;
    int attacker=f->owner>=0 ? f->owner/SQUAD : -1;
    for(int i=0;i<BOTS;++i) {
        int dir=(events[i]>>4)&7;
        if(dir>=5) return false;
        Point square={f->pos[i].x+dx[dir],f->pos[i].y+dy[dir]};
        if(square.x>=WIDTH || square.y>=HEIGHT) return false;
        f->pos[i]=square;
        if(!distinct(f,i)) return false;
        f->outcome[i]=events[i]&15;
        if(f->outcome[i]>NO_CLEAR_ROUTE) return false;
        f->on[i]=events[i]>>7;
        f->read[i]=0;
        if(first & (1<<i)) f->read[i]|=i/SQUAD==attacker ? BLOCK_CUE : PASS_CUE;
        if(second & (1<<i)) f->read[i]|=i/SQUAD==attacker ? TACKLE_CUE : MOVE_CUE;
        uint8_t *scrap=&f->scrap[square.y][square.x];
        if(pickups & (1<<i)) {
            if(!f->on[i] || !*scrap) return false;
            --*scrap;
            ++f->load[i];
        } else if(!f->on[i]) {
            *scrap+=f->load[i];
            f->load[i]=0;
        }
    }
    f->owner=(int)(header&7)-1;
    f->scored=(int)((header>>3)&3)-1;
    if(f->owner>=BOTS || f->scored>1) return false;
    if(header & LOOSE_MOVED) {
        if(f->owner>=0 || !get_point(in,&f->ball)) return false;
    } else if(f->owner>=0) {
        if(!f->on[f->owner]) return false;
        f->ball=f->pos[f->owner];
    }
    if(f->scored>=0) ++f->score[f->scored];
    return true;
}

bool film_decode(const void *data,size_t size,Replay *r)
{
    if(!data || size>FILM_MAX) return false;
    Reader in={data,(const uint8_t *)data+size};
    Frame *kick=&r->turn[0];
    *kick=(Frame){.owner=-1,.scored=-1,.ball={WIDTH/2,HEIGHT/2}};
    for(int i=0;i<BOTS;++i) {
        kick->slot[i]=-1;
        if(!get_point(&in,&kick->pos[i]) || !distinct(kick,i)) return false;
    }
    if(!get_scatter(&in,kick)) return false;
    for(int n=1;n<=TURNS;++n) {
        Frame *f=&r->turn[n], *prev=f-1;
        if(prev->scored>=0) {
            *f=*kick;
            memcpy(f->score,prev->score,sizeof f->score);
            if(!get_scatter(&in,f)) return false;
        } else *f=*prev;
        if(!get_turn(&in,f)) return false;
    }
    return in.p==in.end;
}
