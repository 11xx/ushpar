#ifndef GW_OPEN_DESIGN_H
#define GW_OPEN_DESIGN_H

#include "gw_program.h"

/* The caller frees the returned program. Diagnostic messages go to stderr. */
gw_program *gw_open_design(const char *path);
void gw_reload_design(gw_view *view, const gw_frame *frame, const char *path);
bool gw_output_conflict(const char *shot, const char *input);

#endif
