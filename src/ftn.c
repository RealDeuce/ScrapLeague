#include "ftn.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sqlite3.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

static bool component(const char **s, uint16_t *out)
{
    const char *p = *s;
    if (*p < '0' || *p > '9' || (*p == '0' && p[1] >= '0' && p[1] <= '9'))
        return false;
    unsigned v = 0;
    do {
        v = v * 10 + (*p++ - '0');
        if (v > 65535)
            return false;
    } while (*p >= '0' && *p <= '9');
    *s = p;
    *out = (uint16_t)v;
    return true;
}
bool ftn_address(const char *s, Address *a)
{
    a->point = 0;
    if (!component(&s, &a->zone) || !a->zone || *s++ != ':' || !component(&s, &a->net) || *s++ != '/' ||
        !component(&s, &a->node))
        return false;
    if (*s == '.') {
        ++s;
        if (!component(&s, &a->point) || !a->point)
            return false;
    }
    return *s == 0;
}
/* Make complete files visible to the mailer without replacing another
   worker's output. The caller removes its staging name on either result. */
int publish_new_file(const char *temporary, const char *destination)
{
#ifdef _WIN32
    if (MoveFileA(temporary, destination))
        return SQLITE_OK;
    DWORD error = GetLastError();
    return error == ERROR_ALREADY_EXISTS || error == ERROR_FILE_EXISTS ? SQLITE_CONSTRAINT
                                                                       : SQLITE_IOERR;
#else
    if (link(temporary, destination) == 0)
        return SQLITE_OK;
    return errno == EEXIST ? SQLITE_CONSTRAINT : SQLITE_IOERR;
#endif
}
static void word(unsigned char *p, unsigned n)
{
    p[0] = (unsigned char)n;
    p[1] = (unsigned char)(n >> 8);
}
static char ascii_upper(char c)
{
    return c >= 'a' && c <= 'z' ? (char)(c - 'a' + 'A') : c;
}

bool ftn_packet_name(const char *path)
{
    const char *name = path;
    for (const char *p = path; *p; ++p)
        if (*p == '/' || *p == '\\') name = p + 1;
    size_t length = strlen(name);
    if ((length != 11 && length != 12) || ascii_upper(name[0]) != 'S' || ascii_upper(name[1]) != 'W' || name[8] != '.')
        return false;
    for (size_t i = 2; i < length; ++i) {
        if (i == 8) continue;
        char c = ascii_upper(name[i]);
        if (!(c >= '0' && c <= '9') && !(c >= 'A' && c <= 'Z')) return false;
    }
    return true;
}

int ftn_attach(const char *from, const char *to, const char *dir, const char *attachment, bool binkley)
{
    Address a, b;
    if (!ftn_address(from, &a) || !ftn_address(to, &b) || strlen(attachment) > ftn_path_limit(binkley) || !*attachment ||
        strpbrk(attachment, "\r\n") || strchr("^#!", *attachment))
        return SQLITE_MISMATCH;
    FILE *packet = fopen(attachment, "rb");
    if (!packet)
        return SQLITE_CANTOPEN;
    char magic[8];
    bool known = fread(magic, 1, sizeof magic, packet) == sizeof magic &&
                 !memcmp(magic, SCRAP_PACKET_MAGIC, sizeof magic) && ftn_packet_name(attachment);
    fclose(packet);
    if (!known)
        return SQLITE_FORMAT;
    unsigned char h[190] = {0};
    memcpy(h, "Scrap League", 12);
    memcpy(h + 36, "Scrap League", 12);
    if (binkley)
        h[72] = '^';
    memcpy(h + 72 + (binkley ? 1 : 0), attachment, strlen(attachment));
    const char *months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                            "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    time_t now = time(NULL);
    struct tm *t = localtime(&now);
    if (!t)
        return SQLITE_ERROR;
    snprintf((char *)h + 144, 20, "%02d %s %02d  %02d:%02d:%02d", t->tm_mday, months[t->tm_mon],
             t->tm_year % 100, t->tm_hour, t->tm_min, t->tm_sec);
    word(h + 166, b.node);
    word(h + 168, a.node);
    word(h + 172, a.net);
    word(h + 174, b.net);
    word(h + 176, b.zone);
    word(h + 178, a.zone);
    word(h + 180, b.point);
    word(h + 182, a.point);
    word(h + 186, 0x0111); /* Private, file attach, locally originated. */
    unsigned tag;
    sqlite3_randomness(sizeof tag, &tag);
    char *tmp = sqlite3_mprintf("%s/.scrap-%08x.tmp", dir, tag);
    if (!tmp)
        return SQLITE_NOMEM;
    FILE *msg = fopen(tmp, "wbx");
    if (!msg) {
        sqlite3_free(tmp);
        return SQLITE_CANTOPEN;
    }
    int rc = SQLITE_IOERR;
    bool wrote =
        fwrite(h, 1, sizeof h, msg) == sizeof h &&
        fprintf(msg, "\001INTL %u:%u/%u %u:%u/%u\r", b.zone, b.net, b.node, a.zone, a.net, a.node) > 0 &&
        (!a.point || fprintf(msg, "\001FMPT %u\r", a.point) > 0) &&
        (!b.point || fprintf(msg, "\001TOPT %u\r", b.point) > 0) &&
        (binkley || fprintf(msg, "\001FLAGS KFS\r") > 0) &&
        fprintf(msg, "\001MSGID: %s %08x\r", from, tag) > 0 && fputc(0, msg) != EOF;
    if (fclose(msg) == 0 && wrote) {
        for (int i = 1; i < 2147483647; ++i) {
            char *path = sqlite3_mprintf("%s/%d.msg", dir, i);
            if (!path) {
                rc = SQLITE_NOMEM;
                break;
            }
            rc = publish_new_file(tmp, path);
            if (rc == SQLITE_OK)
                printf("Queued %s\n", path);
            sqlite3_free(path);
            if (rc != SQLITE_CONSTRAINT)
                break;
        }
    }
    remove(tmp);
    sqlite3_free(tmp);
    return rc;
}
