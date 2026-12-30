// FW: PC content converter report (origin: tools/xna_convert/report.h)
// CONVERT_REPORT.txt: every input that produced no usable output, grouped by category and reason.
#ifndef REPORT_H
#define REPORT_H
#include <stdio.h>

typedef enum {
    REP_FAILED,    /* conversion error (counted in the exit status as before) */
    REP_NOOUTPUT,  /* skipped or empty output although the exit status calls it success (--strict fails on these) */
    REP_DAMAGED,   /* audio written but damaged input data was dropped (--strict fails on these) */
    REP_KEPT,      /* XNB with a type no converter knows, copied unchanged */
    REP_COPIED,    /* other file, copied unchanged */
    REP_LEFTOUT,   /* left out on purpose */
    REP_LOSS,      /* converted, but parts of the asset were not */
    REP_CATS
} RepCat;

/* path is shown relative to root; wave >= 0 appends " wave NNN". reason is a printf format. */
void rep_reset(void);                          /* drops every entry (a second conversion in the same process) */
void rep_root(const char *root);
void rep_add(RepCat cat, const char *path, int wave, const char *reason, ...) __attribute__((format(printf, 4, 5)));
int rep_has(const char *path);                 /* any entry for this input file */
int rep_count(RepCat cat);
/* entries in the order added (until rep_write sorts them); path as listed, relative to the root */
size_t rep_size(void);
void rep_get(size_t i, RepCat *cat, int *wave, const char **path, const char **reason);
/* per_group 0 = list every file */
void rep_write(FILE *f, int per_group);

#endif
