#ifndef SCRAP_FTN_H
#define SCRAP_FTN_H
#define SCRAP_PACKET_MAGIC "SLNET002"
#include <stdbool.h>
#include <stdint.h>
typedef struct {
    uint16_t zone, net, node, point;
} Address;
bool ftn_packet_name(const char *path);
bool ftn_address(const char *text, Address *address);
int publish_new_file(const char *temporary, const char *destination);
int ftn_attach(const char *from, const char *to, const char *dir, const char *attachment, bool kfs);
#endif
