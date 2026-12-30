/* FW: PC content converter (origin: xna-vita-framework/tools/xna_convert/xgs.h, card XACT-GLOBALS) */
/* XACT global settings (.xgs: categories, global variables, RPC curves) parser + JSON manifest. Layout as FAudio's
   FACT_INTERNAL_ParseAudioEngine reads it; Xbox 360 files are big-endian ('FSGX' on disk), Windows ones little-endian ('XGSF'). */
#ifndef XGS_H
#define XGS_H
#include <stdint.h>
#include <stdio.h>
#include <stddef.h>

enum { XGS_OK = 0, XGS_ERR_IO = -1, XGS_ERR_FORMAT = -2, XGS_ERR_NOMEM = -4 };
/* category max_instance_behavior: same values as XsbCue */
enum { XGS_LIMIT_FAIL = 0, XGS_LIMIT_QUEUE = 1, XGS_LIMIT_REPLACE_OLDEST = 2, XGS_LIMIT_REPLACE_QUIETEST = 3, XGS_LIMIT_REPLACE_LOWEST_PRIORITY = 4 };
/* RPC parameter codes */
enum { XGS_RPC_VOLUME = 0, XGS_RPC_PITCH = 1, XGS_RPC_REVERBSEND = 2, XGS_RPC_FILTERFREQ = 3, XGS_RPC_FILTERQ = 4 };

typedef struct {
    char name[64];
    uint8_t max_instances, max_instance_behavior, visibility;
    uint16_t fade_in_ms, fade_out_ms;
    int parent;                        /* category index, -1 = none (0xffff) */
    int volume_cdb;                    /* 1/100 dB, same byte curve as .xsb volumes */
} XgsCategory;

typedef struct { char name[64]; uint8_t access; float initial, min, max; } XgsVariable;

typedef struct { float x, y; uint8_t type; } XgsPoint;   /* type: 0 linear, 1 fast, 2 slow, 3 sin/cos */
typedef struct {
    uint32_t code;                     /* offset from the start of the file: the id .xsb sounds/tracks list as RPC codes */
    uint16_t variable, parameter;      /* variable index, XGS_RPC_* */
    int npoints; XgsPoint points[256];
} XgsRpc;

typedef struct {
    int big_endian, tool_version, format_version;
    int ncategories, nvariables, nrpcs;
    XgsCategory *categories; XgsVariable *variables; XgsRpc *rpcs;
} Xgs;

int xgs_open(Xgs *x, const char *path);
int xgs_open_mem(Xgs *x, const uint8_t *data, size_t len);
void xgs_close(Xgs *x);
int xgs_find_category(const Xgs *x, const char *name);   /* -1 if missing */
const XgsRpc *xgs_find_rpc(const Xgs *x, uint32_t code);  /* NULL if missing */
int xgs_dump_json(const Xgs *x, FILE *f);
#endif
