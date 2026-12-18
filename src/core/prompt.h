/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#ifndef NTZSH_PROMPT_H
#define NTZSH_PROMPT_H

#include "shell.h"

void shell_render_prompt_impl(Shell *self);
int shell_format_prompt_str(Shell *self, const char *override_fmt, char *dest, size_t dest_size);
bool shell_detect_light_background(void);
void shell_apply_adaptive_palette(Shell *self, bool force_defaults);

#endif /* NTZSH_PROMPT_H */
