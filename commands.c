#include "commands.h"

#include <math.h>
#include <time.h>

#define LOG_MODULE "commands"
#define LOG_ENABLE_DBG 0
#include "log.h"
#include "grid.h"
#include "render.h"
#include "selection.h"
#include "terminal.h"
#include "url-mode.h"
#include "util.h"

void
cmd_scrollback_up(struct terminal *term, int rows)
{
    cmd_scrollback_smooth_reset(term);

    if (term->grid == &term->alt)
        return;
    if (urls_mode_is_active(term))
        return;

    const struct grid *grid = term->grid;
    const int view = grid->view;
    const int grid_rows = grid->num_rows;

    /* The view row number in scrollback relative coordinates. This is
     * the maximum number of rows we're allowed to scroll */
    int sb_start = grid_sb_start_ignore_uninitialized(grid, term->rows);
    int view_sb_rel =
        grid_row_abs_to_sb_precalc_sb_start(grid, sb_start, view);

    rows = min(rows, view_sb_rel);
    if (rows == 0)
        return;

    int new_view = (view + grid_rows) - rows;
    new_view &= grid_rows - 1;

    xassert(new_view != view);
    xassert(grid->rows[new_view] != NULL);
#if defined(_DEBUG)
    for (int r = 0; r < term->rows; r++)
        xassert(grid->rows[(new_view + r) & (grid->num_rows - 1)] != NULL);
#endif

    LOG_DBG("scrollback UP: %d -> %d (offset = %d, rows = %d)",
            view, new_view, offset, grid_rows);

    selection_view_up(term, new_view);
    term->grid->view = new_view;

    if (rows < term->rows) {
        term_damage_scroll(
            term, DAMAGE_SCROLL_REVERSE_IN_VIEW,
            (struct scroll_region){0, term->rows}, rows);
        term_damage_rows_in_view(term, 0, rows - 1);
    } else
        term_damage_view(term);

    render_refresh_urls(term);
    term_scrollback_indicator_poke(term);
    render_refresh(term);
}

void
cmd_scrollback_down(struct terminal *term, int rows)
{
    cmd_scrollback_smooth_reset(term);

    if (term->grid == &term->alt)
        return;
    if (urls_mode_is_active(term))
        return;

    const struct grid *grid = term->grid;
    const int offset = grid->offset;
    const int view = grid->view;
    const int grid_rows = grid->num_rows;
    const int screen_rows = term->rows;

    const int scrollback_end = offset;

    /* Number of rows to scroll, without going past the scrollback end */
    int max_rows = 0;
    if (view <= scrollback_end)
        max_rows = scrollback_end - view;
    else
        max_rows = offset + (grid_rows - view);

    rows = min(rows, max_rows);
    if (rows == 0)
        return;

    int new_view = (view + rows) & (grid_rows - 1);

    xassert(new_view != view);
    xassert(grid->rows[new_view] != NULL);
#if defined(_DEBUG)
    for (int r = 0; r < term->rows; r++)
        xassert(grid->rows[(new_view + r) & (grid_rows - 1)] != NULL);
#endif

    LOG_DBG("scrollback DOWN: %d -> %d (offset = %d, rows = %d)",
            view, new_view, offset, grid_rows);

    selection_view_down(term, new_view);
    term->grid->view = new_view;

    if (rows < term->rows) {
        term_damage_scroll(
            term, DAMAGE_SCROLL_IN_VIEW,
            (struct scroll_region){0, term->rows}, rows);
        term_damage_rows_in_view(term, term->rows - rows, screen_rows - 1);
    } else
        term_damage_view(term);

    render_refresh_urls(term);
    term_scrollback_indicator_poke(term);
    render_refresh(term);
}

static int
scrollback_max_up(const struct terminal *term)
{
    const struct grid *grid = term->grid;
    int sb_start = grid_sb_start_ignore_uninitialized(grid, term->rows);
    return grid_row_abs_to_sb_precalc_sb_start(grid, sb_start, grid->view);
}

static int
scrollback_max_down(const struct terminal *term)
{
    const struct grid *grid = term->grid;
    const int offset = grid->offset;
    const int view = grid->view;

    if (view <= offset)
        return offset - view;
    return offset + (grid->num_rows - view);
}

static void
smooth_scroll_apply_px(struct terminal *term, double delta_px)
{
    const double ch = (double)term->cell_height;
    if (ch <= 0.0)
        return;

    struct grid *grid = term->grid;
    const int grid_rows = grid->num_rows;
    bool view_changed = false;

    double new_offset = term->smooth_scroll.offset_px - delta_px;

    if (new_offset >= ch) {
        int max_up = scrollback_max_up(term);
        int rows_up = (int)floor(new_offset / ch);

        if (rows_up >= max_up) {
            if (max_up > 0) {
                int new_view = (grid->view + grid_rows - max_up) & (grid_rows - 1);
                selection_view_up(term, new_view);
                grid->view = new_view;
                view_changed = true;
            }
            new_offset = 0.0;
            term->smooth_scroll.remaining_px = 0.0;
            term->smooth_scroll.velocity_px = 0.0;
            term->smooth_scroll.animating = false;
            term->smooth_scroll.snapping = false;
        } else if (rows_up > 0) {
            int new_view = (grid->view + grid_rows - rows_up) & (grid_rows - 1);
            selection_view_up(term, new_view);
            grid->view = new_view;
            view_changed = true;
            new_offset -= (double)rows_up * ch;
        }
    } else if (new_offset < 0.0) {
        int max_down = scrollback_max_down(term);
        int rows_down = (int)ceil(-new_offset / ch);

        if (rows_down > max_down) {
            if (max_down > 0) {
                int new_view = (grid->view + max_down) & (grid_rows - 1);
                selection_view_down(term, new_view);
                grid->view = new_view;
                view_changed = true;
            }
            new_offset = 0.0;
            term->smooth_scroll.remaining_px = 0.0;
            term->smooth_scroll.velocity_px = 0.0;
            term->smooth_scroll.animating = false;
            term->smooth_scroll.snapping = false;
        } else if (rows_down > 0) {
            int new_view = (grid->view + rows_down) & (grid_rows - 1);
            selection_view_down(term, new_view);
            grid->view = new_view;
            view_changed = true;
            new_offset += (double)rows_down * ch;
        }
    }

    /* Cannot peek above row 0 when already at top of scrollback */
    if (new_offset > 0.0 && scrollback_max_up(term) == 0) {
        new_offset = 0.0;
        term->smooth_scroll.remaining_px = 0.0;
        term->smooth_scroll.velocity_px = 0.0;
        term->smooth_scroll.animating = false;
        term->smooth_scroll.snapping = false;
    }

    if (view_changed || new_offset != term->smooth_scroll.offset_px)
        term->smooth_scroll.dirty = true;
    term->smooth_scroll.offset_px = new_offset;
}

void
cmd_scrollback_smooth_reset(struct terminal *term)
{
    term->smooth_scroll.offset_px = 0.0;
    term->smooth_scroll.remaining_px = 0.0;
    term->smooth_scroll.velocity_px = 0.0;
    term->smooth_scroll.animating = false;
    term->smooth_scroll.snapping = false;
    term->smooth_scroll.dirty = false;
}

void
cmd_scrollback_smooth_add(struct terminal *term, double delta_px)
{
    if (term->grid == &term->alt || urls_mode_is_active(term) || term->cell_height <= 0)
        return;

    const double ch = (double)term->cell_height;
    const double max_up_px = (double)scrollback_max_up(term) * ch - term->smooth_scroll.offset_px;
    const double max_down_px = (double)scrollback_max_down(term) * ch + term->smooth_scroll.offset_px;

    if (!term->smooth_scroll.animating) {
        clock_gettime(CLOCK_MONOTONIC, &term->smooth_scroll.last_time);
        term->smooth_scroll.animating = true;
    }

    term->smooth_scroll.snapping = false;

    double remaining = term->smooth_scroll.remaining_px + delta_px;

    /* For standard wheel steps, snap target directly to the nearest row boundary */
    if (fabs(delta_px) >= ch * 0.5) {
        const double end_offset = term->smooth_scroll.offset_px - remaining;
        const double snapped_end = round(end_offset / ch) * ch;
        remaining = term->smooth_scroll.offset_px - snapped_end;
    }

    if (remaining < -max_up_px)
        remaining = -max_up_px;
    if (remaining > max_down_px)
        remaining = max_down_px;

    if (fabs(remaining) < 0.01) {
        term->smooth_scroll.remaining_px = 0.0;
        term->smooth_scroll.velocity_px = 0.0;
        term->smooth_scroll.animating = false;
        return;
    }

    term->smooth_scroll.remaining_px = remaining;
    term_scrollback_indicator_poke(term);
    render_refresh(term);
}

void
cmd_scrollback_smooth_by(struct terminal *term, double delta_px)
{
    if (term->grid == &term->alt || urls_mode_is_active(term) || term->cell_height <= 0)
        return;

    term->smooth_scroll.remaining_px = 0.0;
    term->smooth_scroll.velocity_px = 0.0;
    term->smooth_scroll.animating = false;
    term->smooth_scroll.snapping = false;

    smooth_scroll_apply_px(term, delta_px);
    term_scrollback_indicator_poke(term);
    render_refresh_urls(term);
    render_refresh(term);
}

void
cmd_scrollback_smooth_snap(struct terminal *term)
{
    if (term->grid != &term->normal || urls_mode_is_active(term) || term->cell_height <= 0)
        return;

    if (term->smooth_scroll.animating || term->smooth_scroll.offset_px <= 0.0)
        return;

    const double ch = (double)term->cell_height;
    const double ofs = term->smooth_scroll.offset_px;
    double snap_px = ofs >= ch * 0.5 ? -(ch - ofs) : ofs;

    const double max_up_px = (double)scrollback_max_up(term) * ch - ofs;
    const double max_down_px = (double)scrollback_max_down(term) * ch + ofs;
    if (snap_px < -max_up_px)
        snap_px = -max_up_px;
    if (snap_px > max_down_px)
        snap_px = max_down_px;

    if (fabs(snap_px) < 0.5) {
        if (ofs < 0.5)
            term->smooth_scroll.offset_px = 0.0;
        else if (ofs > ch - 0.5)
            smooth_scroll_apply_px(term, -(ch - ofs));
        term->smooth_scroll.offset_px = 0.0;
        render_refresh(term);
        return;
    }

    clock_gettime(CLOCK_MONOTONIC, &term->smooth_scroll.last_time);
    term->smooth_scroll.remaining_px = snap_px;
    term->smooth_scroll.animating = true;
    term->smooth_scroll.snapping = true;
    render_refresh(term);
}

void
cmd_scrollback_smooth_step(struct terminal *term)
{
    if (!term->smooth_scroll.animating)
        return;

    if (term->grid != &term->normal || urls_mode_is_active(term) || term->cell_height <= 0) {
        cmd_scrollback_smooth_reset(term);
        return;
    }

    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);

    double dt = (double)(now.tv_sec - term->smooth_scroll.last_time.tv_sec) +
                (double)(now.tv_nsec - term->smooth_scroll.last_time.tv_nsec) * 1e-9;
    term->smooth_scroll.last_time = now;

    if (dt < 0.004)
        dt = 0.004;
    else if (dt > 0.05)
        dt = 0.05;

    /*
     * Frame-rate independent exponential lerp toward target scroll position:
     * continuous glide across rapid wheel ticks with soft deceleration onto
     * the snapped row boundary.
     */
    const double speed = 12.0;
    const double rem = term->smooth_scroll.remaining_px;
    double step;

    if (fabs(rem) < 0.25) {
        step = rem;
        term->smooth_scroll.remaining_px = 0.0;
        term->smooth_scroll.velocity_px = 0.0;
        term->smooth_scroll.animating = false;
    } else {
        step = rem * (1.0 - exp(-speed * dt));
        term->smooth_scroll.remaining_px = rem - step;
    }

    smooth_scroll_apply_px(term, step);

    /* Snap to nearest row boundary when animation finishes */
    if (!term->smooth_scroll.animating) {
        const double ch = (double)term->cell_height;
        const double ofs = term->smooth_scroll.offset_px;
        if (ofs < 0.5) {
            term->smooth_scroll.offset_px = 0.0;
            term->smooth_scroll.snapping = false;
        } else if (ofs > ch - 0.5) {
            smooth_scroll_apply_px(term, -(ch - ofs));
            term->smooth_scroll.offset_px = 0.0;
            term->smooth_scroll.snapping = false;
        } else if (!term->smooth_scroll.snapping) {
            cmd_scrollback_smooth_snap(term);
        } else {
            /* Finished snapping */
            if (ofs >= ch * 0.5)
                smooth_scroll_apply_px(term, -(ch - ofs));
            term->smooth_scroll.offset_px = 0.0;
            term->smooth_scroll.snapping = false;
        }
    }
}
