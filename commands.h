#pragma once

#include "terminal.h"

void cmd_scrollback_up(struct terminal *term, int rows);
void cmd_scrollback_down(struct terminal *term, int rows);

void cmd_scrollback_smooth_add(struct terminal *term, double delta_px);
void cmd_scrollback_smooth_by(struct terminal *term, double delta_px);
void cmd_scrollback_smooth_snap(struct terminal *term);
void cmd_scrollback_smooth_step(struct terminal *term);
void cmd_scrollback_smooth_reset(struct terminal *term);
