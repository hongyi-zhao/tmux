/* $OpenBSD: window-copy.c,v 1.431 2026/09/21 10:43:37 nicm Exp $ */

/*
 * Copyright (c) 2007 Nicholas Marriott <nicholas.marriott@gmail.com>
 *
 * Permission to use, copy, modify, and distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF MIND, USE, DATA OR PROFITS, WHETHER
 * IN AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING
 * OUT OF OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */

#include <sys/types.h>

#include <ctype.h>
#include <regex.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "tmux.h"

#ifndef HAVE_UTF8PROC
#error "Unicode copy-mode selection patch requires utf8proc"
#endif

struct window_copy_mode_data;
struct window_copy_cmd_state;

static const char *window_copy_key_table(struct window_mode_entry *);
static void	window_copy_command(struct window_mode_entry *, struct client *,
		    struct session *, struct winlink *, struct args *,
		    struct mouse_event *);
static struct screen *window_copy_init(struct window_mode_entry *,
		    struct cmdq_item *, struct cmd_find_state *, struct args *);
static struct screen *window_copy_view_init(struct window_mode_entry *,
		    struct cmdq_item *, struct cmd_find_state *, struct args *);
static void	window_copy_free(struct window_mode_entry *);
static void	window_copy_resize(struct window_mode_entry *, u_int, u_int);
static void	window_copy_formats(struct window_mode_entry *,
		    struct format_tree *);
static struct screen *window_copy_get_screen(struct window_mode_entry *);
static void	window_copy_scroll1(struct window_mode_entry *,
		    struct window_pane *, int, u_int, u_int, int);
static void	window_copy_pageup1(struct window_mode_entry *, int);
static int	window_copy_pagedown1(struct window_mode_entry *, int, int);
static void	window_copy_next_paragraph(struct window_mode_entry *);
static void	window_copy_previous_paragraph(struct window_mode_entry *);
static void	window_copy_redraw_selection(struct window_mode_entry *, u_int);
static void	window_copy_redraw_lines(struct window_mode_entry *, u_int,
		    u_int);
static void	window_copy_redraw_screen(struct window_mode_entry *);
static void	window_copy_do_refresh(struct window_mode_entry *, int);
static void	window_copy_refresh_timer(int, short, void *);
static void	window_copy_refresh_arm(struct window_mode_entry *);
static int	window_copy_refresh_allowed(struct window_mode_entry *);
static void	window_copy_refresh_start(struct window_mode_entry *);
static void	window_copy_refresh_stop(struct window_mode_entry *);
static void	window_copy_style_changed(struct window_mode_entry *);
static void	window_copy_set_line_numbers1(struct window_mode_entry *, int,
		    int);
static int	window_copy_line_number_mode(struct window_mode_entry *);
static int	window_copy_line_number_is_absolute(struct window_mode_entry *);
static int	window_copy_line_numbers_active(struct window_mode_entry *);
static int	window_copy_cursor_line_active(struct window_mode_entry *);
static u_int	window_copy_line_number_width(struct window_mode_entry *);
static u_int	window_copy_cursor_offset(struct window_mode_entry *, u_int,
		    u_int);
static u_int	window_copy_cursor_unoffset(struct window_mode_entry *, u_int,
		    u_int);
static void	window_copy_write_line(struct window_mode_entry *,
		    struct screen_write_ctx *, u_int);
static void	window_copy_write_lines(struct window_mode_entry *,
		    struct screen_write_ctx *, u_int, u_int);
static char    *window_copy_match_at_cursor(struct window_copy_mode_data *);
static void	window_copy_scroll_to(struct window_mode_entry *, u_int, u_int,
		    int);
static int	window_copy_search_compare(struct grid *, u_int, u_int,
		    struct grid *, u_int, int);
static int	window_copy_search_lr(struct grid *, struct grid *, u_int *,
		    u_int, u_int, u_int, int);
static int	window_copy_search_rl(struct grid *, struct grid *, u_int *,
		    u_int, u_int, u_int, int);
static int	window_copy_last_regex(struct grid *, u_int, u_int, u_int,
		    u_int, u_int *, u_int *, const char *, const regex_t *,
		    int);
static int	window_copy_search_mark_at(struct window_copy_mode_data *,
		    u_int, u_int, u_int *);
static char    *window_copy_stringify(struct grid *, u_int, u_int, u_int,
		    char *, u_int *);
static void	window_copy_cstrtocellpos(struct grid *, u_int, u_int *,
		    u_int *, const char *);
static int	window_copy_search_marks(struct window_mode_entry *,
		    struct screen *, int, int);
static void	window_copy_clear_marks(struct window_mode_entry *);
static int	window_copy_is_lowercase(const char *);
static void	window_copy_search_back_overlap(struct grid *, regex_t *,
		    u_int *, u_int *, u_int *, u_int);
static int	window_copy_search_jump(struct window_mode_entry *,
		    struct grid *, struct grid *, u_int, u_int, u_int, int, int,
		    int, int);
static int	window_copy_search(struct window_mode_entry *, int, int);
static int	window_copy_search_up(struct window_mode_entry *, int);
static int	window_copy_search_down(struct window_mode_entry *, int);
static void	window_copy_goto_line(struct window_mode_entry *, const char *);
static void	window_copy_update_cursor(struct window_mode_entry *, u_int,
		    u_int);
static void	window_copy_start_selection(struct window_mode_entry *);
static int	window_copy_mouse_in_selection(struct window_mode_entry *,
		    u_int, u_int, int *, int *);
static int	window_copy_adjust_selection(struct window_mode_entry *,
		    u_int *, u_int *);
static int	window_copy_update_selection_view(struct window_mode_entry *,
		    int, int);
static int	window_copy_set_selection(struct window_mode_entry *, int, int);
static int	window_copy_update_selection(struct window_mode_entry *, int,
		    int);
static void	window_copy_synchronize_cursor(struct window_mode_entry *, int);
static void    *window_copy_get_selection(struct window_mode_entry *, size_t *);
static void	window_copy_copy_buffer(struct window_mode_entry *,
		    const char *, void *, size_t, int, int);
static void	window_copy_pipe(struct window_mode_entry *,
		    struct session *, const char *);
static void	window_copy_copy_pipe(struct window_mode_entry *,
		    struct session *, const char *, const char *,
		    int, int);
static void	window_copy_copy_selection(struct window_mode_entry *,
		    const char *, int, int);
static void	window_copy_append_selection(struct window_mode_entry *);
static void	window_copy_clear_selection(struct window_mode_entry *);
static void	window_copy_copy_line(struct window_mode_entry *, char **,
		    size_t *, u_int, u_int, u_int, int);
static int	window_copy_in_set(struct window_mode_entry *, u_int, u_int,
		    const char *);
enum window_copy_unicode_class {
	WINDOW_COPY_UNICODE_SPACE,
	WINDOW_COPY_UNICODE_WORD,
	WINDOW_COPY_UNICODE_OTHER
};
static int	window_copy_unicode_is_wrapped(struct grid *, u_int);
static u_int	window_copy_unicode_line_length(struct grid *, u_int);
static void	window_copy_unicode_normalize(struct grid *, u_int *, u_int);
static enum window_copy_unicode_class window_copy_unicode_classify(
		    struct window_mode_entry *, u_int, u_int);
static int	window_copy_unicode_previous(struct grid *, u_int *, u_int *);
static int	window_copy_unicode_next(struct grid *, u_int *, u_int *);
static int	window_copy_unicode_uri_token(struct window_mode_entry *, u_int,
		    u_int, u_int *, u_int *, int *);
static int	window_copy_unicode_uri_cell(struct window_mode_entry *, u_int,
		    u_int);
static u_int	window_copy_unicode_render_width(struct window_mode_entry *,
		    u_int);
static int	window_copy_unicode_uri_link(struct window_mode_entry *, u_int,
		    int *);
static int	window_copy_unicode_prose_link(struct window_mode_entry *,
		    u_int, u_int *, int *);
static u_int	window_copy_unicode_indent(struct window_mode_entry *, u_int);
static u_int	window_copy_unicode_word_width(struct window_mode_entry *, u_int,
		    u_int, int, u_int);
static int	window_copy_unicode_heredoc(struct grid *, u_int, u_int);
static int	window_copy_unicode_stdout(struct window_mode_entry *, u_int);
static int	window_copy_unicode_uri_char(struct grid *, u_int, u_int,
		    int *);
static void	window_copy_unicode_join_uri(char *, size_t *);
static int	window_copy_unicode_diff_sign(struct window_mode_entry *, u_int,
		    u_int);
static int	window_copy_unicode_diff_gutter(struct window_mode_entry *,
		    u_int, u_int *);
static enum window_copy_cmd_action window_copy_cmd_select_uri_unicode(
		    struct window_copy_cmd_state *, int);
static u_int	window_copy_find_length(struct window_mode_entry *, u_int);
static u_int	window_copy_cursor_limit(struct window_mode_entry *, u_int,
		    int);
static void	window_copy_cursor_start_of_line(struct window_mode_entry *);
static void	window_copy_cursor_back_to_indentation(
		    struct window_mode_entry *);
static void	window_copy_cursor_end_of_line(struct window_mode_entry *);
static void	window_copy_other_end(struct window_mode_entry *);
static void	window_copy_cursor_left(struct window_mode_entry *);
static void	window_copy_cursor_right(struct window_mode_entry *, int);
static void	window_copy_cursor_up(struct window_mode_entry *, int);
static void	window_copy_cursor_down(struct window_mode_entry *, int);
static void	window_copy_cursor_jump(struct window_mode_entry *);
static void	window_copy_cursor_jump_back(struct window_mode_entry *);
static void	window_copy_cursor_jump_to(struct window_mode_entry *);
static void	window_copy_cursor_jump_to_back(struct window_mode_entry *);
static void	window_copy_cursor_next_word(struct window_mode_entry *,
		    const char *);
static void	window_copy_cursor_next_word_end_pos(struct window_mode_entry *,
		    const char *, u_int *, u_int *);
static void	window_copy_cursor_next_word_end(struct window_mode_entry *,
		    const char *, int);
static void	window_copy_cursor_previous_word_pos(struct window_mode_entry *,
		    const char *, u_int *, u_int *);
static void	window_copy_cursor_previous_word(struct window_mode_entry *,
		    const char *, int);
static void	window_copy_cursor_prompt(struct window_mode_entry *, int,
		    int);
static void	window_copy_scroll_up(struct window_mode_entry *, u_int);
static void	window_copy_scroll_down(struct window_mode_entry *, u_int);
static void	window_copy_rectangle_set(struct window_mode_entry *, int);
static void	window_copy_move_mouse(struct mouse_event *);
static void	window_copy_drag_update(struct client *, struct mouse_event *);
static void	window_copy_drag_release(struct client *, struct mouse_event *);
static void	window_copy_jump_to_mark(struct window_mode_entry *);
static void	window_copy_acquire_cursor_up(struct window_mode_entry *,
		    u_int, u_int, u_int, u_int, u_int);
static void	window_copy_acquire_cursor_down(struct window_mode_entry *,
		    u_int, u_int, u_int, u_int, u_int, u_int, int);
static u_int	window_copy_clip_width(u_int, u_int, u_int, u_int);
static u_int	window_copy_search_mark_match(struct window_copy_mode_data *,
		    u_int , u_int, u_int, int);

const struct window_mode window_copy_mode = {
	.name = "copy-mode",

	.init = window_copy_init,
	.free = window_copy_free,
	.resize = window_copy_resize,
	.style_changed = window_copy_style_changed,
	.key_table = window_copy_key_table,
	.command = window_copy_command,
	.formats = window_copy_formats,
	.get_screen = window_copy_get_screen
};

const struct window_mode window_view_mode = {
	.name = "view-mode",

	.init = window_copy_view_init,
	.free = window_copy_free,
	.resize = window_copy_resize,
	.style_changed = window_copy_style_changed,
	.key_table = window_copy_key_table,
	.command = window_copy_command,
	.formats = window_copy_formats,
	.get_screen = window_copy_get_screen
};

enum {
	WINDOW_COPY_OFF,
	WINDOW_COPY_SEARCHUP,
	WINDOW_COPY_SEARCHDOWN,
	WINDOW_COPY_JUMPFORWARD,
	WINDOW_COPY_JUMPBACKWARD,
	WINDOW_COPY_JUMPTOFORWARD,
	WINDOW_COPY_JUMPTOBACKWARD,
};

enum {
	WINDOW_COPY_REL_POS_ABOVE,
	WINDOW_COPY_REL_POS_ON_SCREEN,
	WINDOW_COPY_REL_POS_BELOW,
};

enum window_copy_cmd_action {
	WINDOW_COPY_CMD_NOTHING,
	WINDOW_COPY_CMD_MOVE,
	WINDOW_COPY_CMD_REDRAW,
	WINDOW_COPY_CMD_CANCEL,
};

enum window_copy_cmd_clear {
	WINDOW_COPY_CMD_CLEAR_ALWAYS,
	WINDOW_COPY_CMD_CLEAR_NEVER,
	WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
};

enum window_copy_line_numbers {
	WINDOW_COPY_LINE_NUMBERS_OFF,
	WINDOW_COPY_LINE_NUMBERS_DEFAULT,
	WINDOW_COPY_LINE_NUMBERS_ABSOLUTE,
	WINDOW_COPY_LINE_NUMBERS_RELATIVE,
	WINDOW_COPY_LINE_NUMBERS_HYBRID,
};

struct window_copy_cmd_state {
	struct window_mode_entry	*wme;
	struct args			*args;
	struct args			*wargs;
	struct mouse_event		*m;

	struct client			*c;
	struct session			*s;
	struct winlink			*wl;
};

/*
 * Copy mode's visible screen (the "screen" field) is filled from one of two
 * sources: the original contents of the pane (used when we actually enter via
 * the "copy-mode" command, to copy the contents of the current pane), or else
 * a series of lines containing the output from an output-writing tmux command
 * (such as any of the "show-*" or "list-*" commands).
 *
 * In either case, the full content of the copy-mode grid is pointed at by the
 * "backing" field, and is copied into "screen" as needed (that is, when
 * scrolling occurs). When copy-mode is backed by a pane, backing points
 * directly at that pane's screen structure (&wp->base); when backed by a list
 * of output-lines from a command, it points at a newly-allocated screen
 * structure (which is deallocated when the mode ends).
 */
struct window_copy_mode_data {
	struct screen	 screen;

	struct screen	*backing;
	int		 backing_written; /* backing display started */
	struct input_ctx *ictx;

	u_int		 sync_added;	/* snapshot of backing grid counters */
	u_int		 sync_collected;
	u_int		 sync_generation;

	int		 viewmode;	/* view mode entered */

	u_int		 oy;		/* number of lines scrolled up */

	u_int		 selx;		/* beginning of selection */
	u_int		 sely;

	u_int		 endselx;	/* end of selection */
	u_int		 endsely;

	enum {
		CURSORDRAG_NONE,	/* selection is independent of cursor */
		CURSORDRAG_ENDSEL,	/* end is synchronized with cursor */
		CURSORDRAG_SEL,		/* start is synchronized with cursor */
	} cursordrag;

	int		 modekeys;
	enum {
		LINE_SEL_NONE,
		LINE_SEL_LEFT_RIGHT,
		LINE_SEL_RIGHT_LEFT,
	} lineflag;			/* line selection mode */
	int		 rectflag;	/* in rectangle copy mode? */
	int		 selection_uses_cellused;
	int		 selection_uses_uri;
	int		 scroll_exit;	/* exit on scroll to end? */
	int		 hide_position;	/* hide position marker */
	int		 line_numbers;	/* 0 off, 1 from option, 2 default */

	enum {
		SEL_CHAR,		/* select one char at a time */
		SEL_WORD,		/* select one word at a time */
		SEL_LINE,		/* select one line at a time */
	} selflag;

	enum {
		RECENTRE_TOP,
		RECENTRE_MIDDLE,
		RECENTRE_BOTTOM,
	} recentre_state;
	u_int		 recentre_line;

	const char	*separators;	/* word separators */

	u_int		 dx;		/* drag start position */
	u_int		 dy;

	u_int		 selrx;		/* selection reset positions */
	u_int		 selry;
	u_int		 endselrx;
	u_int		 endselry;

	u_int		 cx;
	u_int		 cy;

	u_int		 lastcx; 	/* position in last line w/ content */
	u_int		 lastsx;	/* size of last line w/ content */

	u_int		 mx;		/* mark position */
	u_int		 my;
	int		 showmark;

	int		 searchtype;
	int		 searchdirection;
	int		 searchregex;
	char		*searchstr;
	u_char		*searchmark;
	int		 searchcount;
	int		 searchmore;
	int		 searchall;
	int		 searchx;
	int		 searchy;
	int		 searcho;
	u_char		 searchgen;

	int		 timeout;	/* search has timed out */
#define WINDOW_COPY_SEARCH_TIMEOUT 10000
#define WINDOW_COPY_SEARCH_ALL_TIMEOUT 200
#define WINDOW_COPY_SEARCH_MAX_LINE 2000

	int			 jumptype;
	struct utf8_data	*jumpchar;

	struct event	 dragtimer;
#define WINDOW_COPY_DRAG_REPEAT_TIME 50000

	struct event	 refresh_timer;
#define WINDOW_COPY_REFRESH_INTERVAL 50000
	int		 refresh_active;
};

static void
window_copy_scroll_timer(__unused int fd, __unused short events, void *arg)
{
	struct window_mode_entry	*wme = arg;
	struct window_pane		*wp = wme->wp;
	struct window_copy_mode_data	*data = wme->data;
	struct timeval			 tv = {
		.tv_usec = WINDOW_COPY_DRAG_REPEAT_TIME
	};

	evtimer_del(&data->dragtimer);

	if (TAILQ_FIRST(&wp->modes) != wme)
		return;

	if (data->cy == 0) {
		evtimer_add(&data->dragtimer, &tv);
		window_copy_cursor_up(wme, 1);
	} else if (data->cy == screen_size_y(&data->screen) - 1) {
		evtimer_add(&data->dragtimer, &tv);
		window_copy_cursor_down(wme, 1);
	}
}

static struct screen *
window_copy_clone_screen(struct screen *src, struct screen *hint, u_int *cx,
    u_int *cy, int trim)
{
	struct screen		*dst;
	const struct grid_line	*gl;
	u_int			 sy, wx, wy;
	int			 reflow;

	dst = xcalloc(1, sizeof *dst);

	sy = screen_hsize(src) + screen_size_y(src);
	if (trim) {
		while (sy > screen_hsize(src) + 1) {
			gl = grid_peek_line(src->grid, sy - 1);
			if (gl == NULL || gl->cellused != 0)
				break;
			sy--;
		}
	}
	log_debug("%s: target screen is %ux%u, source %ux%u", __func__,
	    screen_size_x(src), sy, screen_size_x(hint),
	    screen_hsize(src) + screen_size_y(src));
	screen_init(dst, screen_size_x(src), sy, screen_hlimit(src));

	/*
	 * Ensure history is on for the backing grid so lines are not deleted
	 * during resizing.
	 */
	dst->grid->flags |= GRID_HISTORY;
	grid_duplicate_lines(dst->grid, 0, src->grid, 0, sy);

	dst->grid->sy = sy - screen_hsize(src);
	dst->grid->hsize = screen_hsize(src);
	dst->grid->hscrolled = src->grid->hscrolled;
	if (src->cy > dst->grid->sy - 1) {
		dst->cx = 0;
		dst->cy = dst->grid->sy - 1;
	} else {
		dst->cx = src->cx;
		dst->cy = src->cy;
	}

	if (cx != NULL && cy != NULL) {
		*cx = dst->cx;
		*cy = screen_hsize(dst) + dst->cy;
		reflow = (screen_size_x(hint) != screen_size_x(dst));
	}
	else
		reflow = 0;
	if (reflow)
		grid_wrap_position(dst->grid, *cx, *cy, &wx, &wy);
	screen_resize_cursor(dst, screen_size_x(hint), screen_size_y(hint), 1,
	    0, 0);
	if (reflow)
		grid_unwrap_position(dst->grid, cx, cy, wx, wy);

	return (dst);
}

/*
 * Snapshot the source grid's monotonic scroll counters so the next incremental
 * sync can tell how much history was added or collected since this point.
 */
static void
window_copy_sync_snapshot(struct window_copy_mode_data *data, struct grid *src)
{
	data->sync_added = src->scroll_added;
	data->sync_collected = src->scroll_collected;
	data->sync_generation = src->scroll_generation;
}

/*
 * Reconcile the backing screen with the live pane grid in place, copying only
 * the history that scrolled in or was collected since the last snapshot rather
 * than cloning the whole scrollback. The result is identical to a fresh
 * window_copy_clone_screen, so the caller repositions and redraws the same way
 * for both paths. Returns 1 on success, or 0 if the caller must fall back to a
 * full clone (different source pane, geometry or generation change, or counter
 * deltas that do not add up).
 */
static int
window_copy_sync_backing(struct window_mode_entry *wme)
{
	struct window_copy_mode_data	*data = wme->data;
	struct window_pane		*wp = wme->swp;
	struct screen			*src = &wp->base;
	struct screen			*dst = data->backing;
	struct grid			*sg = src->grid;
	struct grid			*dg = dst->grid;
	u_int				 sy = sg->sy;
	u_int				 old_hsize = dg->hsize;
	u_int				 new_hsize = sg->hsize;
	u_int				 added, collected, kept;

	/*
	 * Only a pane's own live grid is tracked incrementally. A different
	 * source pane (copy-mode -s) goes through clone_screen, which also
	 * trims trailing blank lines that this path does not.
	 */
	if (data->viewmode || wme->swp != wme->wp)
		return (0);

	/* Indices only line up at the same size and generation. */
	if (sg->sx != dg->sx || sg->sy != dg->sy ||
	    sg->scroll_generation != data->sync_generation)
		return (0);

	added = sg->scroll_added - data->sync_added;
	collected = sg->scroll_collected - data->sync_collected;

	/*
	 * Reject anything that does not balance: counter wrap, a history-limit
	 * change that collected past the snapshot, or arithmetic that does not
	 * reproduce the new history size.
	 */
	if (added > (u_int)INT_MAX || collected > (u_int)INT_MAX ||
	    collected > old_hsize || old_hsize + added < collected ||
	    old_hsize + added - collected != new_hsize)
		return (0);

	kept = old_hsize - collected;

	if (added == 0 && collected == 0) {
		/* History is unchanged; only the viewport can have mutated. */
		grid_duplicate_lines(dg, dg->hsize, sg, sg->hsize, sy);
	} else {
		/* Drop the oldest lines and shift the rest down. */
		if (collected > 0) {
			grid_free_lines(dg, 0, collected);
			memmove(&dg->linedata[0], &dg->linedata[collected],
			    (old_hsize + sy - collected) * sizeof *dg->linedata);
			memset(&dg->linedata[old_hsize + sy - collected], 0,
			    collected * sizeof *dg->linedata);
		}

		/* Resize linedata to the new history plus viewport. */
		if (new_hsize + sy != old_hsize + sy - collected) {
			dg->linedata = xreallocarray(dg->linedata,
			    new_hsize + sy, sizeof *dg->linedata);
			memset(&dg->linedata[old_hsize + sy - collected], 0,
			    (new_hsize - kept) * sizeof *dg->linedata);
		}

		/*
		 * Set hsize before copying so grid_duplicate_lines does not
		 * clamp the count to the old, smaller grid size.
		 */
		dg->hsize = new_hsize;

		/* Copy the newly scrolled history, then refresh the viewport. */
		if (added > 0)
			grid_duplicate_lines(dg, kept, sg, kept, added);
		grid_duplicate_lines(dg, new_hsize, sg, new_hsize, sy);
	}

	dg->hscrolled = sg->hscrolled;

	/* Match clone_screen's backing cursor placement. */
	if (src->cy > dg->sy - 1) {
		dst->cx = 0;
		dst->cy = dg->sy - 1;
	} else {
		dst->cx = src->cx;
		dst->cy = src->cy;
	}

	return (1);
}

static struct window_copy_mode_data *
window_copy_common_init(struct window_mode_entry *wme)
{
	struct window_pane		*wp = wme->wp;
	struct window_copy_mode_data	*data;
	struct screen			*base = &wp->base;

	wme->data = data = xcalloc(1, sizeof *data);

	data->cursordrag = CURSORDRAG_NONE;
	data->lineflag = LINE_SEL_NONE;
	data->selflag = SEL_CHAR;

	if (wp->searchstr != NULL) {
		data->searchtype = WINDOW_COPY_SEARCHUP;
		data->searchregex = wp->searchregex;
		data->searchstr = xstrdup(wp->searchstr);
	} else {
		data->searchtype = WINDOW_COPY_OFF;
		data->searchregex = 0;
		data->searchstr = NULL;
	}
	data->searchx = data->searchy = data->searcho = -1;
	data->searchall = 1;

	data->jumptype = WINDOW_COPY_OFF;
	data->jumpchar = NULL;
	data->line_numbers = 1;

	screen_init(&data->screen, screen_size_x(base), screen_size_y(base), 0);
	screen_set_default_cursor(&data->screen, global_w_options);
	data->modekeys = options_get_number(wp->window->options, "mode-keys");

	evtimer_set(&data->dragtimer, window_copy_scroll_timer, wme);
	evtimer_set(&data->refresh_timer, window_copy_refresh_timer, wme);

	return (data);
}

static struct screen *
window_copy_init(struct window_mode_entry *wme,
    __unused struct cmdq_item *item, __unused struct cmd_find_state *fs,
    struct args *args)
{
	struct window_pane		*wp = wme->swp;
	struct window_copy_mode_data	*data;
	struct screen			*base = &wp->base;
	struct screen_write_ctx		 ctx;
	u_int				 i, cx, cy;

	data = window_copy_common_init(wme);
	data->backing = window_copy_clone_screen(base, &data->screen, &cx, &cy,
	    wme->swp != wme->wp);
	window_copy_sync_snapshot(data, base->grid);

	data->cx = cx;
	if (cy < screen_hsize(data->backing)) {
		data->cy = 0;
		data->oy = screen_hsize(data->backing) - cy;
	} else {
		data->cy = cy - screen_hsize(data->backing);
		data->oy = 0;
	}

	data->scroll_exit = args_has(args, 'e');
	data->hide_position = args_has(args, 'H');

	if (base->hyperlinks != NULL) {
		hyperlinks_free(data->screen.hyperlinks);
		data->screen.hyperlinks = hyperlinks_copy(base->hyperlinks);
	}
	data->screen.cx = window_copy_cursor_offset(wme, data->cx,
	    screen_size_x(&data->screen));
	data->screen.cy = data->cy;
	data->mx = data->cx;
	data->my = screen_hsize(data->backing) + data->cy - data->oy;
	data->showmark = 0;

	screen_write_start(&ctx, &data->screen);
	for (i = 0; i < screen_size_y(&data->screen); i++)
		window_copy_write_line(wme, &ctx, i);
	screen_write_cursormove(&ctx, window_copy_cursor_offset(wme, data->cx,
	    screen_size_x(&data->screen)), data->cy, 0);
	screen_write_stop(&ctx);

	data->recentre_state = RECENTRE_MIDDLE;
	data->recentre_line = 0;

	return (&data->screen);
}

static struct screen *
window_copy_view_init(struct window_mode_entry *wme,
    __unused struct cmdq_item *item, __unused struct cmd_find_state *fs,
    __unused struct args *args)
{
	struct window_pane		*wp = wme->wp;
	struct window_copy_mode_data	*data;
	struct screen			*base = &wp->base;
	u_int				 sx = screen_size_x(base);

	data = window_copy_common_init(wme);
	data->viewmode = 1;
	data->line_numbers = 0;

	data->backing = xmalloc(sizeof *data->backing);
	screen_init(data->backing, sx, screen_size_y(base), UINT_MAX);
	data->ictx = input_init(NULL, NULL, NULL, NULL);
	data->mx = data->cx;
	data->my = screen_hsize(data->backing) + data->cy - data->oy;
	data->showmark = 0;

	return (&data->screen);
}

static void
window_copy_free(struct window_mode_entry *wme)
{
	struct window_copy_mode_data	*data = wme->data;

	evtimer_del(&data->dragtimer);
	evtimer_del(&data->refresh_timer);

	free(data->searchmark);
	free(data->searchstr);
	free(data->jumpchar);

	if (data->ictx != NULL)
		input_free(data->ictx);
	screen_free(data->backing);
	free(data->backing);

	screen_free(&data->screen);
	free(data);
}

void
window_copy_add(struct window_pane *wp, int parse, const char *fmt, ...)
{
	va_list	ap;

	va_start(ap, fmt);
	window_copy_vadd(wp, parse, fmt, ap);
	va_end(ap);
}

static void
window_copy_init_ctx_cb(__unused struct screen_write_ctx *ctx,
    __unused struct tty_ctx *ttyctx)
{
}

void
window_copy_vadd(struct window_pane *wp, int parse, const char *fmt, va_list ap)
{
	struct window_mode_entry	*wme = TAILQ_FIRST(&wp->modes);
	struct window_copy_mode_data	*data = wme->data;
	struct screen			*backing = data->backing;
	struct screen_write_ctx	 	 backing_ctx, ctx;
	struct grid_cell		 gc;
	u_int				 old_hsize, old_cy;
	char				*text;

	old_hsize = screen_hsize(data->backing);
	screen_write_start(&backing_ctx, backing);
	if (data->backing_written) {
		/*
		 * On the second or later line, do a CRLF before writing
		 * (so it's on a new line).
		 */
		screen_write_carriagereturn(&backing_ctx);
		screen_write_linefeed(&backing_ctx, 0, 8);
	} else
		data->backing_written = 1;
	old_cy = backing->cy;
	if (parse) {
		vasprintf(&text, fmt, ap);
		input_parse_screen(data->ictx, backing, window_copy_init_ctx_cb,
		    data, text, strlen(text));
		free(text);
	} else {
		memcpy(&gc, &grid_default_cell, sizeof gc);
		screen_write_vnputs(&backing_ctx, 0, &gc, fmt, ap);
	}
	screen_write_stop(&backing_ctx);

	data->oy += screen_hsize(data->backing) - old_hsize;

	screen_write_start_pane(&ctx, wp, &data->screen);

	/*
	 * If the history has changed, draw the top line.
	 * (If there's any history at all, it has changed.)
	 */
	if (screen_hsize(data->backing))
		window_copy_redraw_lines(wme, 0, 1);

	/* Write the new lines. */
	window_copy_redraw_lines(wme, old_cy, backing->cy - old_cy + 1);

	screen_write_stop(&ctx);
}

void
window_copy_scroll(struct window_pane *wp, int sl_mpos, u_int my,
    u_int tty_oy, int scroll_exit)
{
	struct window_mode_entry	*wme = TAILQ_FIRST(&wp->modes);

	if (wme != NULL) {
		window_set_active_pane(wp->window, wp, 0);
		window_copy_scroll1(wme, wp, sl_mpos, my, tty_oy, scroll_exit);
	}
}

static void
window_copy_scroll1(struct window_mode_entry *wme, struct window_pane *wp,
    int sl_mpos, u_int my, u_int tty_oy, int scroll_exit)
{
	struct window_copy_mode_data	*data = wme->data;
	u_int				 ox, oy, px, py, n, offset, size;
	u_int				 new_offset;
	u_int				 slider_height = wp->sb_slider_h;
	u_int				 sb_height = wp->sy, sb_top = wp->yoff;
	u_int				 sy = screen_size_y(data->backing);
	u_int				 my_w;
	int				 new_slider_y, delta;

	/*
	 * sl_mpos is where in the slider the user is dragging, mouse is
	 * dragging this y point relative to top of slider.
	 *
	 * my is a raw tty y coordinate; sb_top (= wp->yoff) is a window
	 * coordinate. Convert my to window coordinates by adding tty_oy (the
	 * window pan offset). sl_mpos already has the status lines adjustment
	 * baked in (see server_client_check_mouse), so no further status lines
	 * correction is needed here.
	 */
	my_w = my + tty_oy;
	if (my_w <= sb_top + (u_int)sl_mpos) {
		/* Slider banged into top. */
		new_slider_y = sb_top - wp->yoff;
	} else if (my_w - sl_mpos > sb_top + sb_height - slider_height) {
		/* Slider banged into bottom. */
		new_slider_y = sb_top - wp->yoff + (sb_height - slider_height);
	} else {
		/* Slider is somewhere in the middle. */
		new_slider_y = my_w - wp->yoff - sl_mpos;
	}

	if (TAILQ_FIRST(&wp->modes) == NULL ||
	    window_copy_get_current_offset(wp, &offset, &size) == 0)
		return;

	/*
	 * See redraw_draw_pane_scrollbar - this is the inverse of the
	 * formula used there.
	 */
	new_offset = new_slider_y * ((float)(size + sb_height) / sb_height);
	delta = (int)offset - new_offset;

	/*
	 * Move pane view around based on delta relative to the cursor,
	 * maintaining the selection.
	 */
	oy = screen_hsize(data->backing) + data->cy - data->oy;
	ox = window_copy_find_length(wme, oy);

	if (data->cx != ox) {
		data->lastcx = data->cx;
		data->lastsx = ox;
	}
	data->cx = data->lastcx;

	if (delta >= 0) {
		n = (u_int)delta;
		if (data->oy + n > screen_hsize(data->backing)) {
			data->oy = screen_hsize(data->backing);
			if (data->cy < n)
				data->cy = 0;
			else
				data->cy -= n;
		} else
			data->oy += n;
	} else {
		n = (u_int)-delta;
		if (data->oy < n) {
			data->oy = 0;
			if (data->cy + (n - data->oy) >= sy)
				data->cy = sy - 1;
			else
				data->cy += n - data->oy;
		} else
			data->oy -= n;
	}

	/* Don't also drag tail when dragging a scrollbar, it looks weird. */
	data->cursordrag = CURSORDRAG_NONE;

	if (data->screen.sel == NULL || !data->rectflag) {
		py = screen_hsize(data->backing) + data->cy - data->oy;
		px = window_copy_find_length(wme, py);
		if ((data->cx >= data->lastsx && data->cx != px) ||
		    data->cx > px)
			window_copy_cursor_end_of_line(wme);
	}

	if (scroll_exit && data->oy == 0 && data->screen.sel == NULL) {
		window_pane_reset_mode(wp);
		return;
	}

	if (data->searchmark != NULL && !data->timeout)
		window_copy_search_marks(wme, NULL, data->searchregex, 1);
	window_copy_update_selection_view(wme, 1, 0);
	window_pane_scrollbar_show(wp, 1);
	window_copy_redraw_screen(wme);
}

void
window_copy_pageup(struct window_pane *wp, int half_page)
{
	window_copy_pageup1(TAILQ_FIRST(&wp->modes), half_page);
}

static void
window_copy_pageup1(struct window_mode_entry *wme, int half_page)
{
	struct window_copy_mode_data	*data = wme->data;
	struct screen			*s = &data->screen;
	u_int				 n, ox, oy, px, py;

	oy = screen_hsize(data->backing) + data->cy - data->oy;
	ox = window_copy_find_length(wme, oy);

	if (data->cx != ox) {
		data->lastcx = data->cx;
		data->lastsx = ox;
	}
	data->cx = data->lastcx;

	n = 1;
	if (screen_size_y(s) > 2) {
		if (half_page)
			n = screen_size_y(s) / 2;
		else
			n = screen_size_y(s) - 2;
	}

	if (data->oy + n > screen_hsize(data->backing)) {
		data->oy = screen_hsize(data->backing);
		if (data->cy < n)
			data->cy = 0;
		else
			data->cy -= n;
	} else
		data->oy += n;

	if (data->screen.sel == NULL || !data->rectflag) {
		py = screen_hsize(data->backing) + data->cy - data->oy;
		px = window_copy_find_length(wme, py);
		if ((data->cx >= data->lastsx && data->cx != px) ||
		    data->cx > px)
			window_copy_cursor_end_of_line(wme);
	}

	if (data->searchmark != NULL && !data->timeout)
		window_copy_search_marks(wme, NULL, data->searchregex, 1);
	window_copy_update_selection(wme, 1, 0);
	window_pane_scrollbar_show(wme->wp, 1);
	window_copy_redraw_screen(wme);
}

void
window_copy_pagedown(struct window_pane *wp, int half_page, int scroll_exit)
{
	if (window_copy_pagedown1(TAILQ_FIRST(&wp->modes), half_page,
	    scroll_exit)) {
		window_pane_reset_mode(wp);
		return;
	}
}

static int
window_copy_pagedown1(struct window_mode_entry *wme, int half_page,
    int scroll_exit)
{
	struct window_copy_mode_data	*data = wme->data;
	struct screen			*s = &data->screen;
	u_int				 n, ox, oy, px, py;

	oy = screen_hsize(data->backing) + data->cy - data->oy;
	ox = window_copy_find_length(wme, oy);

	if (data->cx != ox) {
		data->lastcx = data->cx;
		data->lastsx = ox;
	}
	data->cx = data->lastcx;

	n = 1;
	if (screen_size_y(s) > 2) {
		if (half_page)
			n = screen_size_y(s) / 2;
		else
			n = screen_size_y(s) - 2;
	}

	if (data->oy < n) {
		data->oy = 0;
		if (data->cy + (n - data->oy) >= screen_size_y(data->backing))
			data->cy = screen_size_y(data->backing) - 1;
		else
			data->cy += n - data->oy;
	} else
		data->oy -= n;

	if (data->screen.sel == NULL || !data->rectflag) {
		py = screen_hsize(data->backing) + data->cy - data->oy;
		px = window_copy_find_length(wme, py);
		if ((data->cx >= data->lastsx && data->cx != px) ||
		    data->cx > px)
			window_copy_cursor_end_of_line(wme);
	}

	if (scroll_exit && data->oy == 0 && data->screen.sel == NULL)
		return (1);
	if (data->searchmark != NULL && !data->timeout)
		window_copy_search_marks(wme, NULL, data->searchregex, 1);
	window_copy_update_selection(wme, 1, 0);
	window_pane_scrollbar_show(wme->wp, 1);
	window_copy_redraw_screen(wme);
	return (0);
}

static void
window_copy_previous_paragraph(struct window_mode_entry *wme)
{
	struct window_copy_mode_data	*data = wme->data;
	u_int				 oy;

	oy = screen_hsize(data->backing) + data->cy - data->oy;

	while (oy > 0 && window_copy_find_length(wme, oy) == 0)
		oy--;

	while (oy > 0 && window_copy_find_length(wme, oy) > 0)
		oy--;

	window_copy_scroll_to(wme, 0, oy, 0);
}

static void
window_copy_next_paragraph(struct window_mode_entry *wme)
{
	struct window_copy_mode_data	*data = wme->data;
	struct screen			*s = &data->screen;
	u_int				 maxy, ox, oy;

	oy = screen_hsize(data->backing) + data->cy - data->oy;
	maxy = screen_hsize(data->backing) + screen_size_y(s) - 1;

	while (oy < maxy && window_copy_find_length(wme, oy) == 0)
		oy++;

	while (oy < maxy && window_copy_find_length(wme, oy) > 0)
		oy++;

	ox = window_copy_find_length(wme, oy);
	window_copy_scroll_to(wme, ox, oy, 0);
}

char *
window_copy_get_word(struct window_pane *wp, u_int x, u_int y)
{
	struct window_mode_entry	*wme = TAILQ_FIRST(&wp->modes);
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;

	return (format_grid_word(gd, x, gd->hsize + y - data->oy));
}

char *
window_copy_get_line(struct window_pane *wp, u_int y)
{
	struct window_mode_entry	*wme = TAILQ_FIRST(&wp->modes);
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;

	return (format_grid_line(gd, gd->hsize + y - data->oy));
}

char *
window_copy_get_hyperlink(struct window_pane *wp, u_int x, u_int y)
{
	struct window_mode_entry	*wme = TAILQ_FIRST(&wp->modes);
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->screen.grid;

	return (format_grid_hyperlink(gd, x, gd->hsize + y, wp->screen));
}

static void *
window_copy_cursor_hyperlink_cb(struct format_tree *ft)
{
	struct window_pane		*wp = format_get_pane(ft);
	struct window_mode_entry	*wme = TAILQ_FIRST(&wp->modes);
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->screen.grid;

	return (format_grid_hyperlink(gd, data->cx, gd->hsize + data->cy,
	    &data->screen));
}

static void *
window_copy_cursor_word_cb(struct format_tree *ft)
{
	struct window_pane		*wp = format_get_pane(ft);
	struct window_mode_entry	*wme = TAILQ_FIRST(&wp->modes);
	struct window_copy_mode_data	*data = wme->data;

	return (window_copy_get_word(wp, data->cx, data->cy));
}

static void *
window_copy_cursor_line_cb(struct format_tree *ft)
{
	struct window_pane		*wp = format_get_pane(ft);
	struct window_mode_entry	*wme = TAILQ_FIRST(&wp->modes);
	struct window_copy_mode_data	*data = wme->data;

	return (window_copy_get_line(wp, data->cy));
}

static void *
window_copy_search_match_cb(struct format_tree *ft)
{
	struct window_pane		*wp = format_get_pane(ft);
	struct window_mode_entry	*wme = TAILQ_FIRST(&wp->modes);
	struct window_copy_mode_data	*data = wme->data;

	return (window_copy_match_at_cursor(data));
}

static void
window_copy_formats(struct window_mode_entry *wme, struct format_tree *ft)
{
	struct window_copy_mode_data	*data = wme->data;
	u_int				 hsize = screen_hsize(data->backing);
	u_int				 position, limit;
	struct grid_line		*gl;
	time_t				 t;

	gl = grid_get_line(data->backing->grid, hsize - data->oy);
	t = grid_line_time(gl);
	format_add(ft, "top_line_time", "%llu", (unsigned long long)t);

	format_add(ft, "scroll_position", "%d", data->oy);
	if (window_copy_line_number_is_absolute(wme)) {
		position = hsize - data->oy + 1;
		limit = hsize + screen_size_y(data->backing);
	} else {
		position = data->oy;
		limit = hsize;
	}
	format_add(ft, "copy_position", "%u", position);
	format_add(ft, "copy_position_limit", "%u", limit);
	format_add(ft, "copy_line_numbers", "%d",
	    window_copy_line_numbers_active(wme));
	format_add(ft, "refresh_active", "%d", data->refresh_active);
	format_add(ft, "rectangle_toggle", "%d", data->rectflag);

	format_add(ft, "copy_cursor_x", "%d", data->cx);
	format_add(ft, "copy_cursor_y", "%d", data->cy);

	if (data->screen.sel != NULL) {
		format_add(ft, "selection_start_x", "%d", data->selx);
		format_add(ft, "selection_start_y", "%d", data->sely);
		format_add(ft, "selection_end_x", "%d", data->endselx);
		format_add(ft, "selection_end_y", "%d", data->endsely);

		if (data->cursordrag != CURSORDRAG_NONE)
			format_add(ft, "selection_active", "1");
		else
			format_add(ft, "selection_active", "0");
		if (data->endselx != data->selx || data->endsely != data->sely)
			format_add(ft, "selection_present", "1");
		else
			format_add(ft, "selection_present", "0");
	} else {
		format_add(ft, "selection_active", "0");
		format_add(ft, "selection_present", "0");
	}

	switch (data->selflag) {
	case SEL_CHAR:
		format_add(ft, "selection_mode", "char");
		break;
	case SEL_WORD:
		format_add(ft, "selection_mode", "word");
		break;
	case SEL_LINE:
		format_add(ft, "selection_mode", "line");
		break;
	}

	format_add(ft, "search_present", "%d", data->searchmark != NULL);
	format_add(ft, "search_timed_out", "%d", data->timeout);
	if (data->searchcount != -1) {
		format_add(ft, "search_count", "%d", data->searchcount);
		format_add(ft, "search_count_partial", "%d", data->searchmore);
	}
	format_add_cb(ft, "search_match", window_copy_search_match_cb);

	format_add_cb(ft, "copy_cursor_word", window_copy_cursor_word_cb);
	format_add_cb(ft, "copy_cursor_line", window_copy_cursor_line_cb);
	format_add_cb(ft, "copy_cursor_hyperlink",
	    window_copy_cursor_hyperlink_cb);
}

static struct screen *
window_copy_get_screen(struct window_mode_entry *wme)
{
	struct window_copy_mode_data	*data = wme->data;

	return (data->backing);
}

static void
window_copy_size_changed(struct window_mode_entry *wme)
{
	struct window_copy_mode_data	*data = wme->data;
	struct screen			*s = &data->screen;
	struct screen_write_ctx		 ctx;
	int				 search = (data->searchmark != NULL);

	window_copy_clear_selection(wme);
	window_copy_clear_marks(wme);

	screen_write_start(&ctx, s);
	window_copy_write_lines(wme, &ctx, 0, screen_size_y(s));
	screen_write_stop(&ctx);

	if (search && !data->timeout)
		window_copy_search_marks(wme, NULL, data->searchregex, 0);
	data->searchx = data->cx;
	data->searchy = data->cy;
	data->searcho = data->oy;
}

static void
window_copy_resize(struct window_mode_entry *wme, u_int sx, u_int sy)
{
	struct window_copy_mode_data	*data = wme->data;
	struct screen			*s = &data->screen;
	struct grid			*gd = data->backing->grid;
	u_int				 cx, cy, wx, wy;
	int				 reflow;

	if (screen_size_x(s) == sx && screen_size_y(s) == sy)
		return;

	screen_resize(s, sx, sy, 0);
	cx = data->cx;
	if (data->oy > gd->hsize + data->cy)
		data->oy = gd->hsize + data->cy;
	cy = gd->hsize + data->cy - data->oy;
	reflow = (gd->sx != sx);
	if (reflow)
		grid_wrap_position(gd, cx, cy, &wx, &wy);
	screen_resize_cursor(data->backing, sx, sy, 1, 0, 0);
	if (reflow)
		grid_unwrap_position(gd, &cx, &cy, wx, wy);

	data->cx = cx;
	if (cy < gd->hsize) {
		data->cy = 0;
		data->oy = gd->hsize - cy;
	} else {
		data->cy = cy - gd->hsize;
		data->oy = 0;
	}

	window_copy_size_changed(wme);
	window_copy_redraw_screen(wme);
}

static const char *
window_copy_key_table(struct window_mode_entry *wme)
{
	struct window_pane	*wp = wme->wp;

	if (options_get_number(wp->window->options, "mode-keys") == MODEKEY_VI)
		return ("copy-mode-vi");
	return ("copy-mode");
}

static int
window_copy_expand_search_string(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;
	const char			*ss = args_string(cs->wargs, 0);
	char				*expanded;

	if (ss == NULL || *ss == '\0')
		return (0);

	if (args_has(cs->args, 'F')) {
		expanded = format_single(NULL, ss, NULL, NULL, NULL, wme->wp);
		if (*expanded == '\0') {
			free(expanded);
			return (0);
		}
		free(data->searchstr);
		data->searchstr = expanded;
	} else {
		free(data->searchstr);
		data->searchstr = xstrdup(ss);
	}
	return (1);
}

static enum window_copy_cmd_action
window_copy_cmd_append_selection(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct session			*s = cs->s;

	if (s != NULL)
		window_copy_append_selection(wme);
	window_copy_clear_selection(wme);
	return (WINDOW_COPY_CMD_REDRAW);
}

static enum window_copy_cmd_action
window_copy_cmd_append_selection_and_cancel(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct session			*s = cs->s;

	if (s != NULL)
		window_copy_append_selection(wme);
	window_copy_clear_selection(wme);
	return (WINDOW_COPY_CMD_CANCEL);
}

static enum window_copy_cmd_action
window_copy_cmd_back_to_indentation(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;

	window_copy_cursor_back_to_indentation(wme);
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_begin_selection(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct client			*c = cs->c;
	struct mouse_event		*m = cs->m;
	struct window_copy_mode_data	*data = wme->data;

	if (m != NULL) {
		window_copy_start_drag(c, m);
		return (WINDOW_COPY_CMD_MOVE);
	}

	data->lineflag = LINE_SEL_NONE;
	data->selflag = SEL_CHAR;
	window_copy_start_selection(wme);
	return (WINDOW_COPY_CMD_REDRAW);
}

static enum window_copy_cmd_action
window_copy_cmd_stop_selection(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;

	data->cursordrag = CURSORDRAG_NONE;
	data->lineflag = LINE_SEL_NONE;
	data->selflag = SEL_CHAR;
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_bottom_line(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;

	data->cx = 0;
	data->cy = screen_size_y(&data->screen) - 1;

	window_copy_update_selection(wme, 1, 0);
	return (WINDOW_COPY_CMD_REDRAW);
}

static enum window_copy_cmd_action
window_copy_cmd_cancel(__unused struct window_copy_cmd_state *cs)
{
	return (WINDOW_COPY_CMD_CANCEL);
}

static enum window_copy_cmd_action
window_copy_cmd_clear_selection(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;

	window_copy_clear_selection(wme);
	return (WINDOW_COPY_CMD_REDRAW);
}

static enum window_copy_cmd_action
window_copy_do_copy_end_of_line(struct window_copy_cmd_state *cs, int pipe,
    int cancel)
{
	struct window_mode_entry	 *wme = cs->wme;
	struct client			 *c = cs->c;
	struct session			 *s = cs->s;
	struct winlink			 *wl = cs->wl;
	struct window_pane		 *wp = wme->wp;
	u_int				  count = args_count(cs->wargs);
	u_int				  np = wme->prefix, ocx, ocy, ooy;
	struct window_copy_mode_data	 *data = wme->data;
	char				 *prefix = NULL, *command = NULL;
	const char			 *arg0 = args_string(cs->wargs, 0);
	const char			 *arg1 = args_string(cs->wargs, 1);
	int				  set_paste = !args_has(cs->wargs, 'P');
	int				  set_clip = !args_has(cs->wargs, 'C');

	if (pipe) {
		if (count == 2)
			prefix = format_single(NULL, arg1, c, s, wl, wp);
		if (s != NULL && count > 0 && *arg0 != '\0')
			command = format_single(NULL, arg0, c, s, wl, wp);
	} else {
		if (count == 1)
			prefix = format_single(NULL, arg0, c, s, wl, wp);
	}

	ocx = data->cx;
	ocy = data->cy;
	ooy = data->oy;

	window_copy_start_selection(wme);
	for (; np > 1; np--)
		window_copy_cursor_down(wme, 0);
	window_copy_cursor_end_of_line(wme);

	if (s != NULL) {
		if (pipe)
			window_copy_copy_pipe(wme, s, prefix, command,
			    set_paste, set_clip);
		else
			window_copy_copy_selection(wme, prefix,
			    set_paste, set_clip);

		if (cancel) {
			free(prefix);
			free(command);
			return (WINDOW_COPY_CMD_CANCEL);
		}
	}
	window_copy_clear_selection(wme);

	data->cx = ocx;
	data->cy = ocy;
	data->oy = ooy;

	free(prefix);
	free(command);
	return (WINDOW_COPY_CMD_REDRAW);
}

static enum window_copy_cmd_action
window_copy_cmd_copy_end_of_line(struct window_copy_cmd_state *cs)
{
	return (window_copy_do_copy_end_of_line(cs, 0, 0));
}

static enum window_copy_cmd_action
window_copy_cmd_copy_end_of_line_and_cancel(struct window_copy_cmd_state *cs)
{
	return (window_copy_do_copy_end_of_line(cs, 0, 1));
}

static enum window_copy_cmd_action
window_copy_cmd_copy_pipe_end_of_line(struct window_copy_cmd_state *cs)
{
	return (window_copy_do_copy_end_of_line(cs, 1, 0));
}

static enum window_copy_cmd_action
window_copy_cmd_copy_pipe_end_of_line_and_cancel(
    struct window_copy_cmd_state *cs)
{
	return (window_copy_do_copy_end_of_line(cs, 1, 1));
}

static enum window_copy_cmd_action
window_copy_do_copy_line(struct window_copy_cmd_state *cs, int pipe, int cancel)
{
	struct window_mode_entry	 *wme = cs->wme;
	struct client			 *c = cs->c;
	struct session			 *s = cs->s;
	struct winlink			 *wl = cs->wl;
	struct window_pane		 *wp = wme->wp;
	struct window_copy_mode_data	 *data = wme->data;
	u_int				  count = args_count(cs->wargs);
	u_int				  np = wme->prefix, ocx, ocy, ooy;
	char				 *prefix = NULL, *command = NULL;
	const char			 *arg0 = args_string(cs->wargs, 0);
	const char			 *arg1 = args_string(cs->wargs, 1);
	int				  set_paste = !args_has(cs->wargs, 'P');
	int				  set_clip = !args_has(cs->wargs, 'C');

	if (pipe) {
		if (count == 2)
			prefix = format_single(NULL, arg1, c, s, wl, wp);
		if (s != NULL && count > 0 && *arg0 != '\0')
			command = format_single(NULL, arg0, c, s, wl, wp);
	} else {
		if (count == 1)
			prefix = format_single(NULL, arg0, c, s, wl, wp);
	}

	ocx = data->cx;
	ocy = data->cy;
	ooy = data->oy;

	data->selflag = SEL_CHAR;
	window_copy_cursor_start_of_line(wme);
	window_copy_start_selection(wme);
	for (; np > 1; np--)
		window_copy_cursor_down(wme, 0);
	window_copy_cursor_end_of_line(wme);

	if (s != NULL) {
		if (pipe)
			window_copy_copy_pipe(wme, s, prefix, command,
			    set_paste, set_clip);
		else
			window_copy_copy_selection(wme, prefix,
			    set_paste, set_clip);

		if (cancel) {
			free(prefix);
			free(command);
			return (WINDOW_COPY_CMD_CANCEL);
		}
	}
	window_copy_clear_selection(wme);

	data->cx = ocx;
	data->cy = ocy;
	data->oy = ooy;

	free(prefix);
	free(command);
	return (WINDOW_COPY_CMD_REDRAW);
}

static enum window_copy_cmd_action
window_copy_cmd_copy_line(struct window_copy_cmd_state *cs)
{
	return (window_copy_do_copy_line(cs, 0, 0));
}

static enum window_copy_cmd_action
window_copy_cmd_copy_line_and_cancel(struct window_copy_cmd_state *cs)
{
	return (window_copy_do_copy_line(cs, 0, 1));
}

static enum window_copy_cmd_action
window_copy_cmd_copy_pipe_line(struct window_copy_cmd_state *cs)
{
	return (window_copy_do_copy_line(cs, 1, 0));
}

static enum window_copy_cmd_action
window_copy_cmd_copy_pipe_line_and_cancel(struct window_copy_cmd_state *cs)
{
	return (window_copy_do_copy_line(cs, 1, 1));
}

static enum window_copy_cmd_action
window_copy_cmd_copy_selection_no_clear(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct client			*c = cs->c;
	struct session			*s = cs->s;
	struct winlink			*wl = cs->wl;
	struct window_pane		*wp = wme->wp;
	char				*prefix = NULL;
	const char			*arg0 = args_string(cs->wargs, 0);
	int				 set_paste = !args_has(cs->wargs, 'P');
	int				 set_clip = !args_has(cs->wargs, 'C');

	if (arg0 != NULL)
		prefix = format_single(NULL, arg0, c, s, wl, wp);

	if (s != NULL)
		window_copy_copy_selection(wme, prefix, set_paste, set_clip);

	free(prefix);
	return (WINDOW_COPY_CMD_NOTHING);
}

static enum window_copy_cmd_action
window_copy_cmd_copy_selection(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;

	window_copy_cmd_copy_selection_no_clear(cs);
	window_copy_clear_selection(wme);
	return (WINDOW_COPY_CMD_REDRAW);
}

static enum window_copy_cmd_action
window_copy_cmd_copy_selection_and_cancel(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;

	window_copy_cmd_copy_selection_no_clear(cs);
	window_copy_clear_selection(wme);
	return (WINDOW_COPY_CMD_CANCEL);
}

static enum window_copy_cmd_action
window_copy_cmd_cursor_down(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	u_int				 np = wme->prefix;

	for (; np != 0; np--)
		window_copy_cursor_down(wme, 0);
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_cursor_down_and_cancel(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;
	u_int				 np = wme->prefix, cy;

	cy = data->cy;
	for (; np != 0; np--)
		window_copy_cursor_down(wme, 0);
	if (cy == data->cy && data->oy == 0)
		return (WINDOW_COPY_CMD_CANCEL);
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_cursor_left(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	u_int				 np = wme->prefix;

	for (; np != 0; np--)
		window_copy_cursor_left(wme);
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_cursor_right(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;
	u_int				 np = wme->prefix;

	for (; np != 0; np--) {
		window_copy_cursor_right(wme, data->screen.sel != NULL &&
		    data->rectflag);
	}
	return (WINDOW_COPY_CMD_MOVE);
}

/* Scroll line containing the cursor to the given position. */
static enum window_copy_cmd_action
window_copy_cmd_scroll_to(struct window_copy_cmd_state *cs, u_int to)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;
	u_int				 oy, delta;
	int				 scroll_up; /* >0 up, <0 down */

	scroll_up = data->cy - to;
	delta = abs(scroll_up);
	oy = screen_hsize(data->backing) - data->oy;

	/*
	 * oy is the maximum scroll down amount, while data->oy is the maximum
	 * scroll up amount.
	 */
	if (scroll_up > 0 && data->oy >= delta) {
		window_copy_scroll_up(wme, delta);
		data->cy -= delta;
	} else if (scroll_up < 0 && oy >= delta) {
		window_copy_scroll_down(wme, delta);
		data->cy += delta;
	}

	window_copy_update_selection_view(wme, 0, 0);
	return (WINDOW_COPY_CMD_REDRAW);
}

/* Scroll line containing the cursor to the bottom. */
static enum window_copy_cmd_action
window_copy_cmd_scroll_bottom(struct window_copy_cmd_state *cs)
{
	struct window_copy_mode_data	*data = cs->wme->data;
	u_int				 bottom;

	bottom = screen_size_y(&data->screen) - 1;
	return (window_copy_cmd_scroll_to(cs, bottom));
}

/* Scroll line containing the cursor to the middle. */
static enum window_copy_cmd_action
window_copy_cmd_scroll_middle(struct window_copy_cmd_state *cs)
{
	struct window_copy_mode_data	*data = cs->wme->data;
	u_int				 mid_value;

	mid_value = (screen_size_y(&data->screen) - 1) / 2;
	return (window_copy_cmd_scroll_to(cs, mid_value));
}

/* Scroll the pane to the mouse in the scrollbar. */
static enum window_copy_cmd_action
window_copy_cmd_scroll_to_mouse(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_pane		*wp = wme->wp;
	struct client			*c = cs->c;
	struct mouse_event		*m = cs->m;
	int				 scroll_exit = args_has(cs->wargs, 'e');
	u_int				 tty_ox, tty_oy, tty_sx, tty_sy;

	tty_window_offset(&c->tty, &tty_ox, &tty_oy, &tty_sx, &tty_sy);
	window_copy_scroll(wp, c->tty.mouse_slider_mpos, m->y, tty_oy,
	    scroll_exit);
	return (WINDOW_COPY_CMD_MOVE);
}

/* Scroll line containing the cursor to the top. */
static enum window_copy_cmd_action
window_copy_cmd_scroll_top(struct window_copy_cmd_state *cs)
{
	return (window_copy_cmd_scroll_to(cs, 0));
}

static enum window_copy_cmd_action
window_copy_cmd_cursor_up(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	u_int				 np = wme->prefix;

	for (; np != 0; np--)
		window_copy_cursor_up(wme, 0);
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_centre_vertical(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;

	window_copy_update_cursor(wme, data->cx,  wme->wp->sy / 2);
	window_copy_update_selection(wme, 1, 0);
	return (WINDOW_COPY_CMD_REDRAW);
}

static enum window_copy_cmd_action
window_copy_cmd_centre_horizontal(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;

	window_copy_update_cursor(wme, wme->wp->sx / 2, data->cy);
	window_copy_update_selection(wme, 1, 0);
	return (WINDOW_COPY_CMD_REDRAW);
}

static enum window_copy_cmd_action
window_copy_cmd_end_of_line(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;

	window_copy_cursor_end_of_line(wme);
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_halfpage_down(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;
	u_int				 np = wme->prefix;

	for (; np != 0; np--) {
		if (window_copy_pagedown1(wme, 1, data->scroll_exit))
			return (WINDOW_COPY_CMD_CANCEL);
	}
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_halfpage_down_and_cancel(struct window_copy_cmd_state *cs)
{

	struct window_mode_entry	*wme = cs->wme;
	u_int				 np = wme->prefix;

	for (; np != 0; np--) {
		if (window_copy_pagedown1(wme, 1, 1))
			return (WINDOW_COPY_CMD_CANCEL);
	}
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_halfpage_up(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	u_int				 np = wme->prefix;

	for (; np != 0; np--)
		window_copy_pageup1(wme, 1);
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_toggle_position(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;

	data->hide_position = !data->hide_position;
	return (WINDOW_COPY_CMD_REDRAW);
}

static enum window_copy_cmd_action
window_copy_cmd_history_bottom(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;
	struct screen			*s = data->backing;
	u_int				 oy, old_oy = data->oy;

	oy = screen_hsize(s) + data->cy - data->oy;
	if (data->lineflag == LINE_SEL_RIGHT_LEFT && oy == data->endsely)
		window_copy_other_end(wme);

	data->cy = screen_size_y(&data->screen) - 1;
	data->cx = window_copy_cursor_limit(wme, screen_hsize(s) + data->cy, 0);
	data->oy = 0;

	if (data->searchmark != NULL && !data->timeout)
		window_copy_search_marks(wme, NULL, data->searchregex, 1);
	window_copy_update_selection(wme, 1, 0);
	if (data->oy != old_oy)
		window_pane_scrollbar_show(wme->wp, 1);
	return (WINDOW_COPY_CMD_REDRAW);
}

static enum window_copy_cmd_action
window_copy_cmd_history_top(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;
	u_int				 oy, old_oy = data->oy;

	oy = screen_hsize(data->backing) + data->cy - data->oy;
	if (data->lineflag == LINE_SEL_LEFT_RIGHT && oy == data->sely)
		window_copy_other_end(wme);

	data->cy = 0;
	data->cx = 0;
	data->oy = screen_hsize(data->backing);

	if (data->searchmark != NULL && !data->timeout)
		window_copy_search_marks(wme, NULL, data->searchregex, 1);
	window_copy_update_selection(wme, 1, 0);
	if (data->oy != old_oy)
		window_pane_scrollbar_show(wme->wp, 1);
	return (WINDOW_COPY_CMD_REDRAW);
}

static enum window_copy_cmd_action
window_copy_cmd_jump_again(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;
	u_int				 np = wme->prefix;

	switch (data->jumptype) {
	case WINDOW_COPY_JUMPFORWARD:
		for (; np != 0; np--)
			window_copy_cursor_jump(wme);
		break;
	case WINDOW_COPY_JUMPBACKWARD:
		for (; np != 0; np--)
			window_copy_cursor_jump_back(wme);
		break;
	case WINDOW_COPY_JUMPTOFORWARD:
		for (; np != 0; np--)
			window_copy_cursor_jump_to(wme);
		break;
	case WINDOW_COPY_JUMPTOBACKWARD:
		for (; np != 0; np--)
			window_copy_cursor_jump_to_back(wme);
		break;
	}
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_jump_reverse(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;
	u_int				 np = wme->prefix;

	switch (data->jumptype) {
	case WINDOW_COPY_JUMPFORWARD:
		for (; np != 0; np--)
			window_copy_cursor_jump_back(wme);
		break;
	case WINDOW_COPY_JUMPBACKWARD:
		for (; np != 0; np--)
			window_copy_cursor_jump(wme);
		break;
	case WINDOW_COPY_JUMPTOFORWARD:
		for (; np != 0; np--)
			window_copy_cursor_jump_to_back(wme);
		break;
	case WINDOW_COPY_JUMPTOBACKWARD:
		for (; np != 0; np--)
			window_copy_cursor_jump_to(wme);
		break;
	}
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_middle_line(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;

	data->cx = 0;
	data->cy = (screen_size_y(&data->screen) - 1) / 2;

	window_copy_update_selection(wme, 1, 0);
	return (WINDOW_COPY_CMD_REDRAW);
}

static enum window_copy_cmd_action
window_copy_cmd_previous_matching_bracket(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	u_int				 np = wme->prefix;
	struct window_copy_mode_data	*data = wme->data;
	struct screen			*s = data->backing;
	char				 open[] = "{[(", close[] = "}])";
	char				 tried, found, start, *cp;
	u_int				 px, py, xx, n;
	struct grid_cell		 gc;
	int				 failed;

	for (; np != 0; np--) {
		/* Get cursor position and line length. */
		px = data->cx;
		py = screen_hsize(s) + data->cy - data->oy;
		xx = window_copy_find_length(wme, py);
		if (xx == 0)
			break;

		/*
		 * Get the current character. If not on a bracket, try the
		 * previous. If still not, then behave like previous-word.
		 */
		tried = 0;
	retry:
		grid_get_cell(s->grid, px, py, &gc);
		if (gc.data.size != 1 || (gc.flags & GRID_FLAG_PADDING))
			cp = NULL;
		else {
			found = *gc.data.data;
			cp = strchr(close, found);
		}
		if (cp == NULL) {
			if (data->modekeys == MODEKEY_EMACS) {
				if (!tried && px > 0) {
					px--;
					tried = 1;
					goto retry;
				}
				window_copy_cursor_previous_word(wme, close, 1);
			}
			continue;
		}
		start = open[cp - close];

		/* Walk backward until the matching bracket is reached. */
		n = 1;
		failed = 0;
		do {
			if (px == 0) {
				if (py == 0) {
					failed = 1;
					break;
				}
				do {
					py--;
					xx = window_copy_find_length(wme, py);
				} while (xx == 0 && py > 0);
				if (xx == 0 && py == 0) {
					failed = 1;
					break;
				}
				px = xx - 1;
			} else
				px--;

			grid_get_cell(s->grid, px, py, &gc);
			if (gc.data.size == 1 &&
			    (~gc.flags & GRID_FLAG_PADDING)) {
				if (*gc.data.data == found)
					n++;
				else if (*gc.data.data == start)
					n--;
			}
		} while (n != 0);

		/* Move the cursor to the found location if any. */
		if (!failed)
			window_copy_scroll_to(wme, px, py, 0);
	}

	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_next_matching_bracket(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	u_int				 np = wme->prefix;
	struct window_copy_mode_data	*data = wme->data;
	struct screen			*s = data->backing;
	char				 open[] = "{[(", close[] = "}])";
	char				 tried, found, end, *cp;
	u_int				 px, py, xx, yy, sx, sy, n;
	struct grid_cell		 gc;
	int				 failed;
	struct grid_line		*gl;

	for (; np != 0; np--) {
		/* Get cursor position and line length. */
		px = data->cx;
		py = screen_hsize(s) + data->cy - data->oy;
		xx = window_copy_find_length(wme, py);
		yy = screen_hsize(s) + screen_size_y(s) - 1;
		if (xx == 0)
			break;

		/*
		 * Get the current character. If not on a bracket, try the
		 * next. If still not, then behave like next-word.
		 */
		tried = 0;
	retry:
		grid_get_cell(s->grid, px, py, &gc);
		if (gc.data.size != 1 || (gc.flags & GRID_FLAG_PADDING))
			cp = NULL;
		else {
			found = *gc.data.data;

			/*
			 * In vi mode, attempt to move to previous bracket if a
			 * closing bracket is found first. If this fails,
			 * return to the original cursor position.
			 */
			cp = strchr(close, found);
			if (cp != NULL && data->modekeys == MODEKEY_VI) {
				sx = data->cx;
				sy = screen_hsize(s) + data->cy - data->oy;

				window_copy_scroll_to(wme, px, py, 0);
				window_copy_cmd_previous_matching_bracket(cs);

				px = data->cx;
				py = screen_hsize(s) + data->cy - data->oy;
				grid_get_cell(s->grid, px, py, &gc);
				if (gc.data.size == 1 &&
				    (~gc.flags & GRID_FLAG_PADDING) &&
				    strchr(close, *gc.data.data) != NULL)
					window_copy_scroll_to(wme, sx, sy, 0);
				break;
			}

			cp = strchr(open, found);
		}
		if (cp == NULL) {
			if (data->modekeys == MODEKEY_EMACS) {
				if (!tried && px <= xx) {
					px++;
					tried = 1;
					goto retry;
				}
				window_copy_cursor_next_word_end(wme, open, 0);
				continue;
			}
			/* For vi, continue searching for bracket until EOL. */
			if (px > xx) {
				if (py == yy)
					continue;
				gl = grid_get_line(s->grid, py);
				if (~gl->flags & GRID_LINE_WRAPPED)
					continue;
				if (gl->cellsize > s->grid->sx)
					continue;
				px = 0;
				py++;
				xx = window_copy_find_length(wme, py);
			} else
				px++;
			goto retry;
		}
		end = close[cp - open];

		/* Walk forward until the matching bracket is reached. */
		n = 1;
		failed = 0;
		do {
			if (px > xx) {
				if (py == yy) {
					failed = 1;
					break;
				}
				px = 0;
				py++;
				xx = window_copy_find_length(wme, py);
			} else
				px++;

			grid_get_cell(s->grid, px, py, &gc);
			if (gc.data.size == 1 &&
			    (~gc.flags & GRID_FLAG_PADDING)) {
				if (*gc.data.data == found)
					n++;
				else if (*gc.data.data == end)
					n--;
			}
		} while (n != 0);

		/* Move the cursor to the found location if any. */
		if (!failed)
			window_copy_scroll_to(wme, px, py, 0);
	}

	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_next_paragraph(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	u_int				 np = wme->prefix;

	for (; np != 0; np--)
		window_copy_next_paragraph(wme);
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_next_space(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	u_int				 np = wme->prefix;

	for (; np != 0; np--)
		window_copy_cursor_next_word(wme, "");
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_next_space_end(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	u_int				 np = wme->prefix;

	for (; np != 0; np--)
		window_copy_cursor_next_word_end(wme, "", 0);
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_next_word(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	u_int				 np = wme->prefix;
	const char			*separators;

	separators = options_get_string(cs->s->options, "word-separators");

	for (; np != 0; np--)
		window_copy_cursor_next_word(wme, separators);
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_next_word_end(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	u_int				 np = wme->prefix;
	const char			*separators;

	separators = options_get_string(cs->s->options, "word-separators");

	for (; np != 0; np--)
		window_copy_cursor_next_word_end(wme, separators, 0);
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_other_end(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	u_int				 np = wme->prefix;
	struct window_copy_mode_data	*data = wme->data;

	data->selflag = SEL_CHAR;
	if ((np % 2) != 0)
		window_copy_other_end(wme);
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_selection_mode(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct options			*so = cs->s->options;
	struct window_copy_mode_data	*data = wme->data;
	struct grid_reader		 gr;
	const char			*s = args_string(cs->wargs, 0);
	u_int				 sx, sy, ex, ey, fx, fy, x, y;

	if (s == NULL || strcasecmp(s, "char") == 0 || strcasecmp(s, "c") == 0)
		data->selflag = SEL_CHAR;
	else if (strcasecmp(s, "word") == 0 || strcasecmp(s, "w") == 0) {
		data->separators = options_get_string(so, "word-separators");
		data->selflag = SEL_WORD;
	} else if (strcasecmp(s, "line") == 0 || strcasecmp(s, "l") == 0) {
		data->selflag = SEL_LINE;
		if (data->screen.sel == NULL)
			return (WINDOW_COPY_CMD_MOVE);

		/*
		 * Line selection normally starts with select-line, which sets
		 * up the reset positions used when the cursor changes
		 * direction. Do the same when changing an existing selection
		 * to line mode.
		 */
		if (data->cursordrag == CURSORDRAG_SEL) {
			fx = data->endselx;
			fy = data->endsely;
		} else {
			fx = data->selx;
			fy = data->sely;
		}

		sx = data->selx;
		sy = data->sely;
		ex = data->endselx;
		ey = data->endsely;
		if (ey < sy || (ey == sy && ex < sx)) {
			x = sx; sx = ex; ex = x;
			y = sy; sy = ey; ey = y;
		}
		grid_reader_start(&gr, data->backing->grid, sx, sy);
		grid_reader_cursor_start_of_line(&gr, 1);
		grid_reader_get_cursor(&gr, &sx, &sy);
		grid_reader_start(&gr, data->backing->grid, ex, ey);
		grid_reader_cursor_end_of_line(&gr, 1, 0);
		grid_reader_get_cursor(&gr, &ex, &ey);

		data->rectflag = 0;
		data->selrx = data->selx = sx;
		data->selry = data->sely = sy;
		data->endselrx = data->endselx = ex;
		data->endselry = data->endsely = ey;

		x = data->cx;
		y = screen_hsize(data->backing) + data->cy - data->oy;
		data->dx = fx;
		data->dy = fy;
		if (data->cursordrag != CURSORDRAG_NONE &&
		    (y < fy || (y == fy && x < fx))) {
			data->lineflag = LINE_SEL_RIGHT_LEFT;
			data->cursordrag = CURSORDRAG_SEL;
			window_copy_scroll_to(wme, sx, sy, 1);
		} else {
			data->lineflag = LINE_SEL_LEFT_RIGHT;
			if (data->cursordrag != CURSORDRAG_NONE) {
				data->cursordrag = CURSORDRAG_ENDSEL;
				x = window_copy_cursor_limit(wme, ey, 0);
				window_copy_scroll_to(wme, x, ey, 1);
			}
		}
		if (data->cursordrag == CURSORDRAG_NONE)
			window_copy_set_selection(wme, 0, 0);
		return (WINDOW_COPY_CMD_REDRAW);
	}
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_page_down(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;
	u_int				 np = wme->prefix;

	for (; np != 0; np--) {
		if (window_copy_pagedown1(wme, 0, data->scroll_exit))
			return (WINDOW_COPY_CMD_CANCEL);
	}
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_page_down_and_cancel(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	u_int				 np = wme->prefix;

	for (; np != 0; np--) {
		if (window_copy_pagedown1(wme, 0, 1))
			return (WINDOW_COPY_CMD_CANCEL);
	}
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_page_up(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	u_int				 np = wme->prefix;

	for (; np != 0; np--)
		window_copy_pageup1(wme, 0);
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_previous_paragraph(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	u_int				 np = wme->prefix;

	for (; np != 0; np--)
		window_copy_previous_paragraph(wme);
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_previous_space(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	u_int				 np = wme->prefix;

	for (; np != 0; np--)
		window_copy_cursor_previous_word(wme, "", 1);
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_previous_word(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	u_int				 np = wme->prefix;
	const char			*separators;

	separators = options_get_string(cs->s->options, "word-separators");

	for (; np != 0; np--)
		window_copy_cursor_previous_word(wme, separators, 1);
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_rectangle_on(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;

	data->lineflag = LINE_SEL_NONE;
	window_copy_rectangle_set(wme, 1);

	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_rectangle_off(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;

	data->lineflag = LINE_SEL_NONE;
	window_copy_rectangle_set(wme, 0);

	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_rectangle_toggle(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;

	data->lineflag = LINE_SEL_NONE;
	window_copy_rectangle_set(wme, !data->rectflag);

	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_scroll_exit_on(struct window_copy_cmd_state *cs)
{
	struct window_copy_mode_data	*data = cs->wme->data;

	data->scroll_exit = 1;

	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_scroll_exit_off(struct window_copy_cmd_state *cs)
{
	struct window_copy_mode_data	*data = cs->wme->data;

	data->scroll_exit = 0;

	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_scroll_exit_toggle(struct window_copy_cmd_state *cs)
{
	struct window_copy_mode_data	*data = cs->wme->data;

	data->scroll_exit = !data->scroll_exit;

	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_scroll_down(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;
	u_int				 np = wme->prefix;
	int				 dragging;

	/*
	 * If at the bottom and scroll_exit is active with no selection,
	 * cancel/exit copy-mode. Otherwise nothing can change, so return
	 * WINDOW_COPY_CMD_NOTHING.
	 */
	if (data->oy == 0) {
		if (data->scroll_exit && data->screen.sel == NULL)
			return (WINDOW_COPY_CMD_CANCEL);
		return (WINDOW_COPY_CMD_NOTHING);
	}

	/* With a selection but no active drag, only scroll the view. */
	dragging = (cs->c != NULL && cs->c->tty.mouse_drag_flag != 0);
	if (data->screen.sel != NULL && !dragging) {
		data->cursordrag = CURSORDRAG_NONE;
		data->lineflag = LINE_SEL_NONE;
		/* Move down in the history. */
		window_copy_scroll_up(wme, np);
		return (WINDOW_COPY_CMD_NOTHING);
	}

	for (; np != 0; np--)
		window_copy_cursor_down(wme, 1);
	if (data->scroll_exit && data->oy == 0 && data->screen.sel == NULL)
		return (WINDOW_COPY_CMD_CANCEL);
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_scroll_down_and_cancel(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;
	u_int				 np = wme->prefix;
	int				 dragging;

	/* With a selection but no active drag, only scroll the view. */
	dragging = (cs->c != NULL && cs->c->tty.mouse_drag_flag != 0);
	if (data->screen.sel != NULL && !dragging) {
		data->cursordrag = CURSORDRAG_NONE;
		data->lineflag = LINE_SEL_NONE;
		/* Move down in the history. */
		window_copy_scroll_up(wme, np);
		return (WINDOW_COPY_CMD_NOTHING);
	}

	for (; np != 0; np--)
		window_copy_cursor_down(wme, 1);
	if (data->oy == 0)
		return (WINDOW_COPY_CMD_CANCEL);
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_scroll_up(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;
	u_int				 np = wme->prefix;
	int				 dragging;

	/*
	 * If at the top, nothing can change, so return WINDOW_COPY_CMD_NOTHING
	 * and do not repaint anything.
	 */
	if (data->oy == screen_hsize(data->backing))
		return (WINDOW_COPY_CMD_NOTHING);

	/* With a selection but no active drag, only scroll the view. */
	dragging = (cs->c != NULL && cs->c->tty.mouse_drag_flag != 0);
	if (data->screen.sel != NULL && !dragging) {
		data->cursordrag = CURSORDRAG_NONE;
		data->lineflag = LINE_SEL_NONE;
		/* Move up in the history. */
		window_copy_scroll_down(wme, np);
		return (WINDOW_COPY_CMD_NOTHING);
	}

	for (; np != 0; np--)
		window_copy_cursor_up(wme, 1);
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_search_again(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;
	u_int				 np = wme->prefix;

	if (data->searchtype == WINDOW_COPY_SEARCHUP) {
		for (; np != 0; np--)
			window_copy_search_up(wme, data->searchregex);
	} else if (data->searchtype == WINDOW_COPY_SEARCHDOWN) {
		for (; np != 0; np--)
			window_copy_search_down(wme, data->searchregex);
	}
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_search_reverse(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;
	u_int				 np = wme->prefix;

	if (data->searchtype == WINDOW_COPY_SEARCHUP) {
		for (; np != 0; np--)
			window_copy_search_down(wme, data->searchregex);
	} else if (data->searchtype == WINDOW_COPY_SEARCHDOWN) {
		for (; np != 0; np--)
			window_copy_search_up(wme, data->searchregex);
	}
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_select_line(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;
	u_int				 np = wme->prefix;

	data->lineflag = LINE_SEL_LEFT_RIGHT;
	data->rectflag = 0;
	data->selflag = SEL_LINE;
	data->dx = data->cx;
	data->dy = screen_hsize(data->backing) + data->cy - data->oy;

	window_copy_cursor_start_of_line(wme);
	data->selrx = data->cx;
	data->selry = screen_hsize(data->backing) + data->cy - data->oy;
	data->endselry = data->selry;
	window_copy_start_selection(wme);
	window_copy_cursor_end_of_line(wme);
	data->endselry = screen_hsize(data->backing) + data->cy - data->oy;
	data->endselrx = window_copy_find_length(wme, data->endselry);
	for (; np > 1; np--) {
		window_copy_cursor_down(wme, 0);
		window_copy_cursor_end_of_line(wme);
	}

	return (WINDOW_COPY_CMD_REDRAW);
}

/*
 * Select the line at the cursor like select-line, extended over rows that
 * continue a paragraph a program wrapped at the render width, so the whole
 * paragraph is selected and a copy joins it back into one line.
 */
static enum window_copy_cmd_action
window_copy_cmd_select_line_unicode(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;
	u_int				 y, ci, n, dx, dy;
	int				 space;

	/*
	 * Go up to the paragraph's first row before selecting: moving the
	 * cursor would otherwise drag a selection left by an earlier click.
	 */
	dx = data->cx;
	dy = screen_hsize(data->backing) + data->cy - data->oy;
	window_copy_clear_selection(wme);
	window_copy_cursor_start_of_line(wme);
	for (n = 0; n < 256; n++) {
		y = screen_hsize(data->backing) + data->cy - data->oy;
		if (y == 0 ||
		    !window_copy_unicode_prose_link(wme, y - 1, &ci, &space))
			break;
		window_copy_cursor_up(wme, 0);
		window_copy_cursor_start_of_line(wme);
	}

	data->lineflag = LINE_SEL_LEFT_RIGHT;
	data->rectflag = 0;
	data->selflag = SEL_LINE;
	data->dx = dx;
	data->dy = dy;
	data->selrx = data->cx;
	data->selry = screen_hsize(data->backing) + data->cy - data->oy;
	data->endselry = data->selry;
	window_copy_start_selection(wme);
	window_copy_cursor_end_of_line(wme);
	for (n = 0; n < 256; n++) {
		y = screen_hsize(data->backing) + data->cy - data->oy;
		if (!window_copy_unicode_prose_link(wme, y, &ci, &space))
			break;
		window_copy_cursor_down(wme, 0);
		window_copy_cursor_end_of_line(wme);
	}
	data->endselry = screen_hsize(data->backing) + data->cy - data->oy;
	data->endselrx = window_copy_find_length(wme, data->endselry);

	return (WINDOW_COPY_CMD_REDRAW);
}

static enum window_copy_cmd_action
window_copy_cmd_select_word(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct options			*so = cs->s->options;
	struct window_copy_mode_data	*data = wme->data;
	u_int				 px, py, nextx, nexty;

	data->lineflag = LINE_SEL_LEFT_RIGHT;
	data->rectflag = 0;
	data->selflag = SEL_WORD;
	data->dx = data->cx;
	data->dy = screen_hsize(data->backing) + data->cy - data->oy;

	data->separators = options_get_string(so, "word-separators");
	window_copy_cursor_previous_word(wme, data->separators, 0);
	px = data->cx;
	py = screen_hsize(data->backing) + data->cy - data->oy;
	data->selrx = px;
	data->selry = py;
	window_copy_start_selection(wme);

	/* Handle single character words. */
	nextx = px + 1;
	nexty = py;
	if (grid_get_line(data->backing->grid, nexty)->flags &
	    GRID_LINE_WRAPPED && nextx > screen_size_x(data->backing) - 1) {
		nextx = 0;
		nexty++;
	}
	if (px >= window_copy_find_length(wme, py) ||
	    !window_copy_in_set(wme, nextx, nexty, WHITESPACE))
		window_copy_cursor_next_word_end(wme, data->separators, 1);
	else {
		window_copy_update_cursor(wme, px, data->cy);
		if (window_copy_update_selection(wme, 1, 1))
			window_copy_redraw_lines(wme, data->cy, 1);
	}
	data->endselrx = data->cx;
	data->endselry = screen_hsize(data->backing) + data->cy - data->oy;
	if (data->dy > data->endselry) {
		data->dy = data->endselry;
		data->dx = data->endselrx;
	} else if (data->dx > data->endselrx)
		data->dx = data->endselrx;

	return (WINDOW_COPY_CMD_REDRAW);
}

/*
 * Select a word or non-whitespace token by Unicode general category rather
 * than by looking for a character in the literal word-separators option.
 *
 * The literal-set model cannot describe the complement of all Unicode word
 * characters and cannot match a grid cell containing more than one codepoint
 * (for example an emoji plus a variation selector).  This command classifies
 * the complete grid cell instead:
 *
 *   SPACE = any codepoint is Unicode whitespace;
 *   WORD  = every codepoint is Letter, Mark, Number or Connector_Punctuation;
 *   OTHER = the remaining punctuation, symbols, controls or invalid cells.
 *
 * WORD and OTHER each form a contiguous run, like the two runs used by the
 * existing select-word command.  SPACE deliberately clears the selection and
 * does not search for a neighbouring run.  This makes a mouse click on blank
 * screen space a true no-op and lets the caller distinguish the absence of a
 * selection before copying.  Scanning crosses only GRID_LINE_WRAPPED soft
 * wraps, never a hard logical-line boundary.
 */
static enum window_copy_cmd_action
window_copy_cmd_select_unicode(struct window_copy_cmd_state *cs, int token)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;
	struct screen			*back_s = data->backing;
	struct grid			*gd = back_s->grid;
	enum window_copy_unicode_class	 class, nextclass;
	u_int				 px, py, sx, sy, ex, ey;
	u_int				 nx, ny, hsize, oldy, oy, mx, my;

	hsize = screen_hsize(back_s);
	px = data->cx;
	py = hsize + data->cy - data->oy;
	/*
	 * window_copy_move_mouse() clamps the cursor to the last text cell in
	 * vi mode.  Recover the un-clamped mouse column so clicking beyond the
	 * line length is still classified as SPACE rather than as adjacent text.
	 */
	if (cs->m != NULL && cs->m->valid &&
	    cmd_mouse_at(wme->wp, cs->m, &mx, &my, 0) == 0) {
		px = window_copy_cursor_unoffset(wme, mx,
		    screen_size_x(&data->screen));
		py = hsize + my - data->oy;
	}
	window_copy_unicode_normalize(gd, &px, py);

	data->rectflag = 0;
	window_copy_clear_selection(wme);
	data->lineflag = LINE_SEL_NONE;
	data->selflag = SEL_CHAR;
	class = window_copy_unicode_classify(wme, px, py);
	if (class == WINDOW_COPY_UNICODE_SPACE)
		return (WINDOW_COPY_CMD_REDRAW);
	if (px != data->cx)
		window_copy_update_cursor(wme, px, data->cy);

	/* Find the first cell in the same-class run. */
	sx = px;
	sy = py;
	for (;;) {
		nx = sx;
		ny = sy;
		if (!window_copy_unicode_previous(gd, &nx, &ny))
			break;
		nextclass = window_copy_unicode_classify(wme, nx, ny);
		if (token ? nextclass == WINDOW_COPY_UNICODE_SPACE :
		    nextclass != class)
			break;
		sx = nx;
		sy = ny;
	}

	/*
	 * Find the exclusive position after the same-class run.  On a hard line
	 * end window_copy_unicode_next leaves ex at the scan length; on a soft
	 * wrap the exclusive endpoint may be column zero of the following row.
	 */
	ex = px;
	ey = py;
	for (;;) {
		nx = ex;
		ny = ey;
		if (!window_copy_unicode_next(gd, &nx, &ny)) {
			ex = nx;
			ey = ny;
			break;
		}
		nextclass = window_copy_unicode_classify(wme, nx, ny);
		if (token ? nextclass == WINDOW_COPY_UNICODE_SPACE :
		    nextclass != class) {
			ex = nx;
			ey = ny;
			break;
		}
		ex = nx;
		ey = ny;
	}

	/* Emacs drops the bottom-right endpoint; vi keeps it. */
	if (data->modekeys == MODEKEY_VI) {
		nx = ex;
		ny = ey;
		if (window_copy_unicode_previous(gd, &nx, &ny)) {
			ex = nx;
			ey = ny;
		}
	}

	/* Move to the beginning, start a character selection, then move to the
	 * exclusive end.  The acquire helpers preserve wrapped off-screen runs. */
	oldy = data->cy;
	window_copy_acquire_cursor_up(wme, hsize, data->oy, oldy, sx, sy);
	data->selrx = data->cx;
	data->selry = screen_hsize(data->backing) + data->cy - data->oy;
	data->endselry = data->selry;
	window_copy_start_selection(wme);

	hsize = screen_hsize(back_s);
	oy = data->oy;
	oldy = data->cy;
	window_copy_acquire_cursor_down(wme, hsize, screen_size_y(back_s), oy,
	    oldy, ex, ey, 1);
	data->endselrx = data->cx;
	data->endselry = screen_hsize(data->backing) + data->cy - data->oy;
	data->cursordrag = CURSORDRAG_NONE;
	data->selection_uses_cellused = 1;

	return (WINDOW_COPY_CMD_REDRAW);
}

static enum window_copy_cmd_action
window_copy_cmd_select_word_unicode(struct window_copy_cmd_state *cs)
{
	return (window_copy_cmd_select_unicode(cs, 0));
}

static enum window_copy_cmd_action
window_copy_cmd_select_token_unicode(struct window_copy_cmd_state *cs)
{
	return (window_copy_cmd_select_uri_unicode(cs, 1));
}

static enum window_copy_cmd_action
window_copy_cmd_select_uri(struct window_copy_cmd_state *cs)
{
	return (window_copy_cmd_select_uri_unicode(cs, 0));
}

/*
 * Select a URI or path which is split over indented hard lines.  A candidate
 * is the contiguous URI-safe run around the cursor, so a citation wrapper
 * such as path="/home/.../file" does not make the whole surrounding token
 * invalid.  The candidate must contain a slash (or URI scheme marker), and
 * every continuation row must still be an indented URI-safe run.  If these
 * conditions are not met, retain the ordinary Unicode word behaviour.
 */
static enum window_copy_cmd_action
window_copy_cmd_select_uri_unicode(struct window_copy_cmd_state *cs, int token)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;
	struct screen			*back_s = data->backing;
	struct grid			*gd = back_s->grid;
	u_int				 px, py, sx, sy, ex, ey;
	u_int				 csx, cex, fsx, fex, lsx, lex;
	u_int				 hsize, oldy, oy, mx, my, last, ty, tx, tn, x;
	u_int				 nx, ny;
	int				 indent, marker = 0, c, tail;
	int				 first, lastchar;

	hsize = screen_hsize(back_s);
	px = data->cx;
	py = hsize + data->cy - data->oy;
	if (cs->m != NULL && cs->m->valid &&
	    cmd_mouse_at(wme->wp, cs->m, &mx, &my, 0) == 0) {
		px = window_copy_cursor_unoffset(wme, mx,
		    screen_size_x(&data->screen));
		py = hsize + my - data->oy;
	}
	window_copy_unicode_normalize(gd, &px, py);

	/* A click on whitespace is not a URI candidate. */
	if (window_copy_unicode_classify(wme, px, py) ==
	    WINDOW_COPY_UNICODE_SPACE ||
	    !window_copy_unicode_uri_token(wme, py, px, &csx, &cex, &indent))
		return (window_copy_cmd_select_unicode(cs, token));
	/* A leading ordinary word is a prose prefix, even if a later URI on the
	 * same hard row can itself join to continuation rows. */
	marker = 0;
	for (x = csx; x < cex; x++) {
		if (window_copy_unicode_uri_char(gd, x, py, &c) &&
		    (c == '/' || c == ':')) {
			marker = 1;
			break;
		}
	}
	if (!marker && csx == 0 &&
	    (py == 0 || !window_copy_unicode_is_wrapped(gd, py - 1)))
		return (window_copy_cmd_select_unicode(cs, token));

	/*
	 * Expand over row boundaries in either direction.  The clicked run must
	 * open its row to continue upward and close it to continue downward.  A
	 * row passed through must hold that run only: going up, a row with text
	 * before its last run is the head; going down, a row with text after its
	 * first run is the tail.
	 */
	sy = py;
	ey = py;
	last = gd->hsize + gd->sy;
	if (window_copy_unicode_uri_token(wme, py, 0, &tx, &tn, NULL) &&
	    tx == csx && tn == cex) {
		while (sy > 0 && window_copy_unicode_uri_link(wme, sy - 1, NULL)) {
			sy--;
			if (!window_copy_unicode_uri_token(wme, sy, 0, &tx, &tn,
			    NULL) || !window_copy_unicode_uri_token(wme, sy, gd->sx,
			    &nx, &ny, NULL) || tx != nx || tn != ny)
				break;
		}
	}
	if (window_copy_unicode_uri_token(wme, py, gd->sx, &tx, &tn, NULL) &&
	    tx == csx && tn == cex) {
		while (ey + 1 < last &&
		    window_copy_unicode_uri_link(wme, ey, &tail)) {
			ey++;
			if (tail)
				break;
		}
	}

	/* Identify the candidate token on the first and last rows. */
	if (sy == py) {
		fsx = csx;
		fex = cex;
	} else if (!window_copy_unicode_uri_token(wme, sy, gd->sx,
		&fsx, &fex, &indent))
		return (window_copy_cmd_select_unicode(cs, token));
	if (ey == py) {
		lsx = csx;
		lex = cex;
	} else if (!window_copy_unicode_uri_token(wme, ey, 0,
		&lsx, &lex, &indent))
		return (window_copy_cmd_select_unicode(cs, token));

	sx = fsx;
	ex = lex;

	/* Require a path separator or URI-scheme marker. */
	for (ty = sy; ty <= ey; ty++) {
		u_int start, end;

		if (ty == sy) {
			start = fsx;
			end = fex;
		} else if (ty == ey) {
			start = lsx;
			end = lex;
		} else {
			if (!window_copy_unicode_uri_token(wme, ty, 0, &start,
			    &end, &indent))
				return (window_copy_cmd_select_unicode(cs, token));
			/* A continuation row must contain one token only. */
			for (x = end; x < window_copy_unicode_line_length(gd, ty);
			    x++) {
				if (window_copy_unicode_classify(wme, x, ty) !=
				    WINDOW_COPY_UNICODE_SPACE)
					return (window_copy_cmd_select_unicode(cs, token));
			}
		}
		for (x = start; x < end; x++) {
			if (window_copy_unicode_uri_char(gd, x, ty, &c) &&
			    (c == '/' || c == ':'))
				marker = 1;
		}
	}
	if (!marker)
		return (window_copy_cmd_select_unicode(cs, token));

	/* Exclude balanced punctuation which surrounds a URI in prose. */
	first = 0;
	lastchar = 0;
	if (window_copy_unicode_uri_char(gd, fsx, sy, &first) &&
	    window_copy_unicode_uri_char(gd, lex - 1, ey, &lastchar) &&
	    ((first == '(' && lastchar == ')') ||
	     (first == '<' && lastchar == '>') ||
	     (first == '[' && lastchar == ']'))) {
		sx = fsx + 1;
		ex = lex - 1;
	} else {
		sx = fsx;
		ex = lex;
	}
	if (sx == ex && sy == ey)
		return (window_copy_cmd_select_unicode(cs, token));

	/* Match the endpoint convention used by select-word-unicode in vi mode. */
	if (data->modekeys == MODEKEY_VI) {
		nx = ex;
		ny = ey;
		if (window_copy_unicode_previous(gd, &nx, &ny)) {
			ex = nx;
			ey = ny;
		}
	}

	data->rectflag = 0;
	window_copy_clear_selection(wme);
	data->lineflag = LINE_SEL_NONE;
	data->selflag = SEL_CHAR;
	oldy = data->cy;
	window_copy_acquire_cursor_up(wme, hsize, data->oy, oldy, sx, sy);
	data->selrx = data->cx;
	data->selry = screen_hsize(data->backing) + data->cy - data->oy;
	data->endselry = data->selry;
	window_copy_start_selection(wme);

	hsize = screen_hsize(back_s);
	oy = data->oy;
	oldy = data->cy;
	window_copy_acquire_cursor_down(wme, hsize, screen_size_y(back_s), oy,
	    oldy, ex, ey, 1);
	data->endselrx = data->cx;
	data->endselry = screen_hsize(data->backing) + data->cy - data->oy;
	data->cursordrag = CURSORDRAG_NONE;
	data->selection_uses_cellused = 1;
	data->selection_uses_uri = 1;
	return (WINDOW_COPY_CMD_REDRAW);
}

static enum window_copy_cmd_action
window_copy_cmd_set_mark(struct window_copy_cmd_state *cs)
{
	struct window_copy_mode_data	*data = cs->wme->data;

	data->mx = data->cx;
	data->my = screen_hsize(data->backing) + data->cy - data->oy;
	data->showmark = 1;
	return (WINDOW_COPY_CMD_REDRAW);
}

static enum window_copy_cmd_action
window_copy_cmd_start_of_line(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;

	window_copy_cursor_start_of_line(wme);
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_top_line(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;

	data->cx = 0;
	data->cy = 0;

	window_copy_update_selection(wme, 1, 0);
	return (WINDOW_COPY_CMD_REDRAW);
}

static enum window_copy_cmd_action
window_copy_cmd_copy_pipe_no_clear(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct client			*c = cs->c;
	struct session			*s = cs->s;
	struct winlink			*wl = cs->wl;
	struct window_pane		*wp = wme->wp;
	char				*command = NULL, *prefix = NULL;
	const char			*arg0 = args_string(cs->wargs, 0);
	const char			*arg1 = args_string(cs->wargs, 1);
	int				 set_paste = !args_has(cs->wargs, 'P');
	int				 set_clip = !args_has(cs->wargs, 'C');

	if (arg1 != NULL)
		prefix = format_single(NULL, arg1, c, s, wl, wp);

	if (s != NULL && arg0 != NULL && *arg0 != '\0')
		command = format_single(NULL, arg0, c, s, wl, wp);
	window_copy_copy_pipe(wme, s, prefix, command,
	    set_paste, set_clip);
	free(command);

	free(prefix);
	return (WINDOW_COPY_CMD_NOTHING);
}

static enum window_copy_cmd_action
window_copy_cmd_copy_pipe(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;

	window_copy_cmd_copy_pipe_no_clear(cs);
	window_copy_clear_selection(wme);
	return (WINDOW_COPY_CMD_REDRAW);
}

static enum window_copy_cmd_action
window_copy_cmd_copy_pipe_and_cancel(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;

	window_copy_cmd_copy_pipe_no_clear(cs);
	window_copy_clear_selection(wme);
	return (WINDOW_COPY_CMD_CANCEL);
}

static enum window_copy_cmd_action
window_copy_cmd_pipe_no_clear(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct client			*c = cs->c;
	struct session			*s = cs->s;
	struct winlink			*wl = cs->wl;
	struct window_pane		*wp = wme->wp;
	char				*command = NULL;
	const char			*arg0 = args_string(cs->wargs, 0);

	if (s != NULL && arg0 != NULL && *arg0 != '\0')
		command = format_single(NULL, arg0, c, s, wl, wp);
	window_copy_pipe(wme, s, command);
	free(command);

	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_pipe(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;

	window_copy_cmd_pipe_no_clear(cs);
	window_copy_clear_selection(wme);
	return (WINDOW_COPY_CMD_REDRAW);
}

static enum window_copy_cmd_action
window_copy_cmd_pipe_and_cancel(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;

	window_copy_cmd_pipe_no_clear(cs);
	window_copy_clear_selection(wme);
	return (WINDOW_COPY_CMD_CANCEL);
}

static enum window_copy_cmd_action
window_copy_cmd_goto_line(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	const char			*arg0 = args_string(cs->wargs, 0);

	if (*arg0 != '\0')
		window_copy_goto_line(wme, arg0);
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_jump_backward(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;
	u_int				 np = wme->prefix;
	const char			*arg0 = args_string(cs->wargs, 0);

	if (*arg0 != '\0') {
		data->jumptype = WINDOW_COPY_JUMPBACKWARD;
		free(data->jumpchar);
		data->jumpchar = utf8_fromcstr(arg0);
		for (; np != 0; np--)
			window_copy_cursor_jump_back(wme);
	}
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_jump_forward(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;
	u_int				 np = wme->prefix;
	const char			*arg0 = args_string(cs->wargs, 0);

	if (*arg0 != '\0') {
		data->jumptype = WINDOW_COPY_JUMPFORWARD;
		free(data->jumpchar);
		data->jumpchar = utf8_fromcstr(arg0);
		for (; np != 0; np--)
			window_copy_cursor_jump(wme);
	}
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_jump_to_backward(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;
	u_int				 np = wme->prefix;
	const char			*arg0 = args_string(cs->wargs, 0);

	if (*arg0 != '\0') {
		data->jumptype = WINDOW_COPY_JUMPTOBACKWARD;
		free(data->jumpchar);
		data->jumpchar = utf8_fromcstr(arg0);
		for (; np != 0; np--)
			window_copy_cursor_jump_to_back(wme);
	}
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_jump_to_forward(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;
	u_int				 np = wme->prefix;
	const char			*arg0 = args_string(cs->wargs, 0);

	if (*arg0 != '\0') {
		data->jumptype = WINDOW_COPY_JUMPTOFORWARD;
		free(data->jumpchar);
		data->jumpchar = utf8_fromcstr(arg0);
		for (; np != 0; np--)
			window_copy_cursor_jump_to(wme);
	}
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_jump_to_mark(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;

	window_copy_jump_to_mark(wme);
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_next_prompt(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;

	window_copy_cursor_prompt(wme, 1, args_has(cs->wargs, 'o'));
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_previous_prompt(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;

	window_copy_cursor_prompt(wme, 0, args_has(cs->wargs, 'o'));
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_search_backward(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;
	u_int				 np = wme->prefix;

	if (!window_copy_expand_search_string(cs))
		return (WINDOW_COPY_CMD_MOVE);

	if (data->searchstr != NULL) {
		data->searchtype = WINDOW_COPY_SEARCHUP;
		data->searchregex = 1;
		data->timeout = 0;
		for (; np != 0; np--)
			window_copy_search_up(wme, 1);
	}
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_search_backward_text(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;
	u_int				 np = wme->prefix;

	if (!window_copy_expand_search_string(cs))
		return (WINDOW_COPY_CMD_MOVE);

	if (data->searchstr != NULL) {
		data->searchtype = WINDOW_COPY_SEARCHUP;
		data->searchregex = 0;
		data->timeout = 0;
		for (; np != 0; np--)
			window_copy_search_up(wme, 0);
	}
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_search_forward(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;
	u_int				 np = wme->prefix;

	if (!window_copy_expand_search_string(cs))
		return (WINDOW_COPY_CMD_MOVE);

	if (data->searchstr != NULL) {
		data->searchtype = WINDOW_COPY_SEARCHDOWN;
		data->searchregex = 1;
		data->timeout = 0;
		for (; np != 0; np--)
			window_copy_search_down(wme, 1);
	}
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_search_forward_text(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;
	u_int				 np = wme->prefix;

	if (!window_copy_expand_search_string(cs))
		return (WINDOW_COPY_CMD_MOVE);

	if (data->searchstr != NULL) {
		data->searchtype = WINDOW_COPY_SEARCHDOWN;
		data->searchregex = 0;
		data->timeout = 0;
		for (; np != 0; np--)
			window_copy_search_down(wme, 0);
	}
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_search_backward_incremental(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;
	const char			*arg0 = args_string(cs->wargs, 0);
	const char			*ss = data->searchstr;
	char				 prefix;
	enum window_copy_cmd_action	 action = WINDOW_COPY_CMD_MOVE;

	data->timeout = 0;

	log_debug("%s: %s", __func__, arg0);

	prefix = *arg0++;
	if (data->searchx == -1 || data->searchy == -1) {
		data->searchx = data->cx;
		data->searchy = data->cy;
		data->searcho = data->oy;
	} else if (ss != NULL && strcmp(arg0, ss) != 0) {
		data->cx = data->searchx;
		data->cy = data->searchy;
		data->oy = data->searcho;
		data->cx = window_copy_cursor_limit(wme,
		    screen_hsize(data->backing) + data->cy - data->oy, 0);
		action = WINDOW_COPY_CMD_REDRAW;
	}
	if (*arg0 == '\0') {
		window_copy_clear_marks(wme);
		return (WINDOW_COPY_CMD_REDRAW);
	}
	switch (prefix) {
	case '=':
	case '-':
		data->searchtype = WINDOW_COPY_SEARCHUP;
		data->searchregex = 0;
		free(data->searchstr);
		data->searchstr = xstrdup(arg0);
		if (!window_copy_search_up(wme, 0)) {
			window_copy_clear_marks(wme);
			return (WINDOW_COPY_CMD_REDRAW);
		}
		break;
	case '+':
		data->searchtype = WINDOW_COPY_SEARCHDOWN;
		data->searchregex = 0;
		free(data->searchstr);
		data->searchstr = xstrdup(arg0);
		if (!window_copy_search_down(wme, 0)) {
			window_copy_clear_marks(wme);
			return (WINDOW_COPY_CMD_REDRAW);
		}
		break;
	}
	return (action);
}

static enum window_copy_cmd_action
window_copy_cmd_search_forward_incremental(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;
	const char			*arg0 = args_string(cs->wargs, 0);
	const char			*ss = data->searchstr;
	char				 prefix;
	enum window_copy_cmd_action	 action = WINDOW_COPY_CMD_MOVE;

	data->timeout = 0;

	log_debug("%s: %s", __func__, arg0);

	prefix = *arg0++;
	if (data->searchx == -1 || data->searchy == -1) {
		data->searchx = data->cx;
		data->searchy = data->cy;
		data->searcho = data->oy;
	} else if (ss != NULL && strcmp(arg0, ss) != 0) {
		data->cx = data->searchx;
		data->cy = data->searchy;
		data->oy = data->searcho;
		data->cx = window_copy_cursor_limit(wme,
		    screen_hsize(data->backing) + data->cy - data->oy, 0);
		action = WINDOW_COPY_CMD_REDRAW;
	}
	if (*arg0 == '\0') {
		window_copy_clear_marks(wme);
		return (WINDOW_COPY_CMD_REDRAW);
	}
	switch (prefix) {
	case '=':
	case '+':
		data->searchtype = WINDOW_COPY_SEARCHDOWN;
		data->searchregex = 0;
		free(data->searchstr);
		data->searchstr = xstrdup(arg0);
		if (!window_copy_search_down(wme, 0)) {
			window_copy_clear_marks(wme);
			return (WINDOW_COPY_CMD_REDRAW);
		}
		break;
	case '-':
		data->searchtype = WINDOW_COPY_SEARCHUP;
		data->searchregex = 0;
		free(data->searchstr);
		data->searchstr = xstrdup(arg0);
		if (!window_copy_search_up(wme, 0)) {
			window_copy_clear_marks(wme);
			return (WINDOW_COPY_CMD_REDRAW);
		}
	}
	return (action);
}

/*
 * Reconcile the backing screen with the live pane, incrementally if possible
 * and otherwise by recloning, then reposition the view. When following, jump
 * to the bottom so new output stays visible; otherwise keep the same lines on
 * screen. Driven by the automatic refresh timer.
 */
static void
window_copy_do_refresh(struct window_mode_entry *wme, int follow)
{
	struct window_pane		*wp = wme->swp;
	struct window_copy_mode_data	*data = wme->data;
	u_int				 oy_from_top;

	if (data->oy > screen_hsize(data->backing))
		data->oy = screen_hsize(data->backing);
	oy_from_top = screen_hsize(data->backing) - data->oy;

	if (!window_copy_sync_backing(wme)) {
		screen_free(data->backing);
		free(data->backing);
		data->backing = window_copy_clone_screen(&wp->base,
		    &data->screen, NULL, NULL, wme->swp != wme->wp);
	}

	if (follow) {
		data->cy = screen_size_y(&data->screen) - 1;
		data->cx = window_copy_cursor_limit(wme,
		    screen_hsize(data->backing) + data->cy, 0);
		data->oy = 0;
	} else if (oy_from_top <= screen_hsize(data->backing))
		data->oy = screen_hsize(data->backing) - oy_from_top;
	else {
		data->cy = 0;
		data->oy = screen_hsize(data->backing);
	}

	window_copy_sync_snapshot(data, wp->base.grid);
	window_copy_size_changed(wme);
}

static void
window_copy_refresh_arm(struct window_mode_entry *wme)
{
	struct window_copy_mode_data	*data = wme->data;
	struct timeval			 tv = {
		.tv_sec = WINDOW_COPY_REFRESH_INTERVAL / 1000000,
		.tv_usec = WINDOW_COPY_REFRESH_INTERVAL % 1000000
	};

	if (data->refresh_active)
		evtimer_add(&data->refresh_timer, &tv);
}

static int
window_copy_refresh_allowed(struct window_mode_entry *wme)
{
	struct window_copy_mode_data	*data = wme->data;

	/*
	 * Do not refresh a view of another pane (copy-mode -s): the source may
	 * disappear and changes are not tracked on this pane.
	 */
	if (data->viewmode || wme->swp != wme->wp)
		return (0);
	return (1);
}

static void
window_copy_refresh_timer(__unused int fd, __unused short events, void *arg)
{
	struct window_mode_entry	*wme = arg;
	struct window_pane		*wp = wme->wp;
	struct window_copy_mode_data	*data = wme->data;
	int				 follow;

	if (TAILQ_FIRST(&wp->modes) != wme || !data->refresh_active)
		return;

	/*
	 * Skip the refresh while a selection is being made, otherwise it would
	 * move; only follow new output if the cursor is still at the bottom.
	 */
	if ((wp->flags & PANE_UNSEENCHANGES) && data->screen.sel == NULL &&
	    data->cursordrag == CURSORDRAG_NONE) {
		follow = (data->oy == 0 &&
		    data->cy == screen_size_y(&data->screen) - 1);
		window_copy_do_refresh(wme, follow);
		window_copy_redraw_screen(wme);
		/* The timer runs outside key handling, so force a repaint. */
		wp->flags |= PANE_REDRAW;
		wp->flags &= ~PANE_UNSEENCHANGES;
	}

	window_copy_refresh_arm(wme);
}

static void
window_copy_refresh_start(struct window_mode_entry *wme)
{
	struct window_copy_mode_data	*data = wme->data;

	if (!window_copy_refresh_allowed(wme) || data->refresh_active)
		return;
	data->refresh_active = 1;
	window_copy_refresh_arm(wme);
}

static void
window_copy_refresh_stop(struct window_mode_entry *wme)
{
	struct window_copy_mode_data	*data = wme->data;

	data->refresh_active = 0;
	evtimer_del(&data->refresh_timer);
}

static enum window_copy_cmd_action
window_copy_cmd_refresh_now(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry		*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;
	struct window_pane		*wp = wme->wp;
	int				 follow;

	if (!window_copy_refresh_allowed(wme))
		return (WINDOW_COPY_CMD_NOTHING);

	follow = (data->oy == 0 &&
	    data->cy == screen_size_y(&data->screen) - 1);
	window_copy_do_refresh(wme, follow);
	wp->flags &= ~PANE_UNSEENCHANGES;

	return (WINDOW_COPY_CMD_REDRAW);
}

static enum window_copy_cmd_action
window_copy_cmd_refresh_on(struct window_copy_cmd_state *cs)
{
	window_copy_refresh_start(cs->wme);
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_refresh_off(struct window_copy_cmd_state *cs)
{
	window_copy_refresh_stop(cs->wme);
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_refresh_toggle(struct window_copy_cmd_state *cs)
{
	struct window_copy_mode_data	*data = cs->wme->data;

	if (data->refresh_active)
		window_copy_refresh_stop(cs->wme);
	else
		window_copy_refresh_start(cs->wme);
	return (WINDOW_COPY_CMD_MOVE);
}

static enum window_copy_cmd_action
window_copy_cmd_recentre_top_bottom(struct window_copy_cmd_state *cs)
{
	struct window_mode_entry	*wme = cs->wme;
	struct window_copy_mode_data	*data = wme->data;
	u_int 				 cy = data->cy, oy = data->oy;
	u_int				 sy = screen_size_y(&data->screen) - 1;
	u_int				 sm = sy / 2, backing_row;
	enum { MIDDLE, TOP, BOTTOM }	 target;

	backing_row = screen_hsize(data->backing) + cy - data->oy;
	if (data->recentre_line != backing_row) {
		data->recentre_state = RECENTRE_MIDDLE;
		data->recentre_line = backing_row;
	}

	switch (data->recentre_state) {
	case RECENTRE_MIDDLE:
		data->recentre_state = RECENTRE_TOP;
		target = MIDDLE;
		break;
	case RECENTRE_TOP:
		data->recentre_state = RECENTRE_BOTTOM;
		target = TOP;
		break;
	case RECENTRE_BOTTOM:
	default:
		data->recentre_state = RECENTRE_MIDDLE;
		target = BOTTOM;
		break;
	}

	oy = data->oy;
	switch (target) {
	case MIDDLE:
		if (cy < sm)
			window_copy_scroll_down(wme, sm - cy);
		else if (cy > sm)
			window_copy_scroll_up(wme, cy - sm);
		if (data->oy != oy)
			data->cy = cy + (data->oy - oy);
		break;
	case TOP:
		window_copy_scroll_up(wme, cy);
		data->cy = cy - (oy - data->oy);
		break;
	case BOTTOM:
		window_copy_scroll_down(wme, sy - cy);
		data->cy = cy + (data->oy - oy);
		break;
	}
	window_copy_update_selection_view(wme, 0, 0);

	return (WINDOW_COPY_CMD_REDRAW);
}

static enum window_copy_cmd_action
window_copy_cmd_line_numbers_on(struct window_copy_cmd_state *cs)
{
	window_copy_set_line_numbers1(cs->wme, 1, 1);
	return (WINDOW_COPY_CMD_NOTHING);
}

static enum window_copy_cmd_action
window_copy_cmd_line_numbers_off(struct window_copy_cmd_state *cs)
{
	window_copy_set_line_numbers1(cs->wme, 0, 0);
	return (WINDOW_COPY_CMD_NOTHING);
}

static enum window_copy_cmd_action
window_copy_cmd_line_numbers_toggle(struct window_copy_cmd_state *cs)
{
	window_copy_set_line_numbers1(cs->wme,
	    !window_copy_line_numbers_active(cs->wme), 1);
	return (WINDOW_COPY_CMD_NOTHING);
}

static const struct {
	const char			 *command;
	u_int				  minargs;
	u_int				  maxargs;
	struct args_parse		  args;

#define WINDOW_COPY_CMD_FLAG_READONLY 0x1
	int				  flags;

	enum window_copy_cmd_clear	  clear;
	enum window_copy_cmd_action	(*f)(struct window_copy_cmd_state *);
} window_copy_cmd_table[] = {
	{ .command = "append-selection",
	  .args = { "", 0, 0, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_append_selection
	},
	{ .command = "append-selection-and-cancel",
	  .args = { "", 0, 0, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_append_selection_and_cancel
	},
	{ .command = "back-to-indentation",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_back_to_indentation
	},
	{ .command = "begin-selection",
	  .args = { "", 0, 0, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_begin_selection
	},
	{ .command = "bottom-line",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
	  .f = window_copy_cmd_bottom_line
	},
	{ .command = "cancel",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_cancel
	},
	{ .command = "clear-selection",
	  .args = { "", 0, 0, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_clear_selection
	},
	{ .command = "copy-end-of-line",
	  .args = { "CP", 0, 1, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_copy_end_of_line
	},
	{ .command = "copy-end-of-line-and-cancel",
	  .args = { "CP", 0, 1, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_copy_end_of_line_and_cancel
	},
	{ .command = "copy-pipe-end-of-line",
	  .args = { "CP", 0, 2, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_copy_pipe_end_of_line
	},
	{ .command = "copy-pipe-end-of-line-and-cancel",
	  .args = { "CP", 0, 2, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_copy_pipe_end_of_line_and_cancel
	},
	{ .command = "copy-line",
	  .args = { "CP", 0, 1, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_copy_line
	},
	{ .command = "copy-line-and-cancel",
	  .args = { "CP", 0, 1, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_copy_line_and_cancel
	},
	{ .command = "copy-pipe-line",
	  .args = { "CP", 0, 2, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_copy_pipe_line
	},
	{ .command = "copy-pipe-line-and-cancel",
	  .args = { "CP", 0, 2, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_copy_pipe_line_and_cancel
	},
	{ .command = "copy-pipe-no-clear",
	  .args = { "CP", 0, 2, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_NEVER,
	  .f = window_copy_cmd_copy_pipe_no_clear
	},
	{ .command = "copy-pipe",
	  .args = { "CP", 0, 2, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_copy_pipe
	},
	{ .command = "copy-pipe-and-cancel",
	  .args = { "CP", 0, 2, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_copy_pipe_and_cancel
	},
	{ .command = "copy-selection-no-clear",
	  .args = { "CP", 0, 1, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_NEVER,
	  .f = window_copy_cmd_copy_selection_no_clear
	},
	{ .command = "copy-selection",
	  .args = { "CP", 0, 1, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_copy_selection
	},
	{ .command = "copy-selection-and-cancel",
	  .args = { "CP", 0, 1, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_copy_selection_and_cancel
	},
	{ .command = "cursor-down",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
	  .f = window_copy_cmd_cursor_down
	},
	{ .command = "cursor-down-and-cancel",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_cursor_down_and_cancel
	},
	{ .command = "cursor-left",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
	  .f = window_copy_cmd_cursor_left
	},
	{ .command = "cursor-right",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
	  .f = window_copy_cmd_cursor_right
	},
	{ .command = "cursor-up",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
	  .f = window_copy_cmd_cursor_up
	},
	{ .command = "cursor-centre-vertical",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
	  .f = window_copy_cmd_centre_vertical,
	},
	{ .command = "cursor-centre-horizontal",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
	  .f = window_copy_cmd_centre_horizontal,
	},
	{ .command = "end-of-line",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
	  .f = window_copy_cmd_end_of_line
	},
	{ .command = "goto-line",
	  .args = { "", 1, 1, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
	  .f = window_copy_cmd_goto_line
	},
	{ .command = "halfpage-down",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
	  .f = window_copy_cmd_halfpage_down
	},
	{ .command = "halfpage-down-and-cancel",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_halfpage_down_and_cancel
	},
	{ .command = "halfpage-up",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
	  .f = window_copy_cmd_halfpage_up
	},
	{ .command = "history-bottom",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
	  .f = window_copy_cmd_history_bottom
	},
	{ .command = "history-top",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
	  .f = window_copy_cmd_history_top
	},
	{ .command = "jump-again",
	  .args = { "", 0, 0, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
	  .f = window_copy_cmd_jump_again
	},
	{ .command = "jump-backward",
	  .args = { "", 1, 1, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
	  .f = window_copy_cmd_jump_backward
	},
	{ .command = "jump-forward",
	  .args = { "", 1, 1, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
	  .f = window_copy_cmd_jump_forward
	},
	{ .command = "jump-reverse",
	  .args = { "", 0, 0, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
	  .f = window_copy_cmd_jump_reverse
	},
	{ .command = "jump-to-backward",
	  .args = { "", 1, 1, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
	  .f = window_copy_cmd_jump_to_backward
	},
	{ .command = "jump-to-forward",
	  .args = { "", 1, 1, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
	  .f = window_copy_cmd_jump_to_forward
	},
	{ .command = "jump-to-mark",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_jump_to_mark
	},
	{ .command = "line-numbers-on",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_NEVER,
	  .f = window_copy_cmd_line_numbers_on
	},
	{ .command = "line-numbers-off",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_NEVER,
	  .f = window_copy_cmd_line_numbers_off
	},
	{ .command = "line-numbers-toggle",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_NEVER,
	  .f = window_copy_cmd_line_numbers_toggle
	},
	{ .command = "next-prompt",
	  .args = { "o", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_next_prompt
	},
	{ .command = "previous-prompt",
	  .args = { "o", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_previous_prompt
	},
	{ .command = "middle-line",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
	  .f = window_copy_cmd_middle_line
	},
	{ .command = "next-matching-bracket",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_next_matching_bracket
	},
	{ .command = "next-paragraph",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
	  .f = window_copy_cmd_next_paragraph
	},
	{ .command = "next-space",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
	  .f = window_copy_cmd_next_space
	},
	{ .command = "next-space-end",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
	  .f = window_copy_cmd_next_space_end
	},
	{ .command = "next-word",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
	  .f = window_copy_cmd_next_word
	},
	{ .command = "next-word-end",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
	  .f = window_copy_cmd_next_word_end
	},
	{ .command = "other-end",
	  .args = { "", 0, 0, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
	  .f = window_copy_cmd_other_end
	},
	{ .command = "page-down",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
	  .f = window_copy_cmd_page_down
	},
	{ .command = "page-down-and-cancel",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_page_down_and_cancel
	},
	{ .command = "page-up",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
	  .f = window_copy_cmd_page_up
	},
	{ .command = "pipe-no-clear",
	  .args = { "", 0, 1, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_NEVER,
	  .f = window_copy_cmd_pipe_no_clear
	},
	{ .command = "pipe",
	  .args = { "", 0, 1, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_pipe
	},
	{ .command = "pipe-and-cancel",
	  .args = { "", 0, 1, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_pipe_and_cancel
	},
	{ .command = "previous-matching-bracket",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_previous_matching_bracket
	},
	{ .command = "previous-paragraph",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
	  .f = window_copy_cmd_previous_paragraph
	},
	{ .command = "previous-space",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
	  .f = window_copy_cmd_previous_space
	},
	{ .command = "previous-word",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
	  .f = window_copy_cmd_previous_word
	},
	{ .command = "recentre-top-bottom",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_recentre_top_bottom
	},
	{ .command = "rectangle-on",
	  .args = { "", 0, 0, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_rectangle_on
	},
	{ .command = "rectangle-off",
	  .args = { "", 0, 0, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_rectangle_off
	},
	{ .command = "rectangle-toggle",
	  .args = { "", 0, 0, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_rectangle_toggle
	},
	{ .command = "refresh-on",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_NEVER,
	  .f = window_copy_cmd_refresh_on
	},
	{ .command = "refresh-off",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_NEVER,
	  .f = window_copy_cmd_refresh_off
	},
	{ .command = "refresh-now",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_NEVER,
	  .f = window_copy_cmd_refresh_now
	},
	{ .command = "refresh-toggle",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_NEVER,
	  .f = window_copy_cmd_refresh_toggle
	},
	{ .command = "scroll-bottom",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_scroll_bottom
	},
	{ .command = "scroll-down",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
	  .f = window_copy_cmd_scroll_down
	},
	{ .command = "scroll-down-and-cancel",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_scroll_down_and_cancel
	},
	{ .command = "scroll-exit-on",
	  .args = { "", 0, 0, NULL },
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_scroll_exit_on
	},
	{ .command = "scroll-exit-off",
	  .args = { "", 0, 0, NULL },
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_scroll_exit_off
	},
	{ .command = "scroll-exit-toggle",
	  .args = { "", 0, 0, NULL },
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_scroll_exit_toggle
	},
	{ .command = "scroll-middle",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_scroll_middle
	},
	{ .command = "scroll-to-mouse",
	  .args = { "e", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
	  .f = window_copy_cmd_scroll_to_mouse
	},
	{ .command = "scroll-top",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_scroll_top
	},
	{ .command = "scroll-up",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
	  .f = window_copy_cmd_scroll_up
	},
	{ .command = "search-again",
	  .args = { "", 0, 0, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_search_again
	},
	{ .command = "search-backward",
	  .args = { "", 0, 1, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_search_backward
	},
	{ .command = "search-backward-text",
	  .args = { "", 0, 1, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_search_backward_text
	},
	{ .command = "search-backward-incremental",
	  .args = { "", 1, 1, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_search_backward_incremental
	},
	{ .command = "search-forward",
	  .args = { "", 0, 1, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_search_forward
	},
	{ .command = "search-forward-text",
	  .args = { "", 0, 1, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_search_forward_text
	},
	{ .command = "search-forward-incremental",
	  .args = { "", 1, 1, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_search_forward_incremental
	},
	{ .command = "search-reverse",
	  .args = { "", 0, 0, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_search_reverse
	},
	{ .command = "select-line",
	  .args = { "", 0, 0, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_select_line
	},
	{ .command = "select-line-unicode",
	  .args = { "", 0, 0, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_select_line_unicode
	},
	{ .command = "select-word",
	  .args = { "", 0, 0, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_select_word
	},
	{ .command = "select-word-unicode",
	  .args = { "", 0, 0, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_select_word_unicode
	},
	{ .command = "select-token-unicode",
	  .args = { "", 0, 0, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_select_token_unicode
	},
	{ .command = "select-uri-unicode",
	  .args = { "", 0, 0, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_select_uri
	},
	{ .command = "selection-mode",
	  .args = { "", 0, 1, NULL },
	  .flags = 0,
	  .clear = 0,
	  .f = window_copy_cmd_selection_mode
	},
	{ .command = "set-mark",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_set_mark
	},
	{ .command = "start-of-line",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
	  .f = window_copy_cmd_start_of_line
	},
	{ .command = "stop-selection",
	  .args = { "", 0, 0, NULL },
	  .flags = 0,
	  .clear = WINDOW_COPY_CMD_CLEAR_ALWAYS,
	  .f = window_copy_cmd_stop_selection
	},
	{ .command = "toggle-position",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_NEVER,
	  .f = window_copy_cmd_toggle_position
	},
	{ .command = "top-line",
	  .args = { "", 0, 0, NULL },
	  .flags = WINDOW_COPY_CMD_FLAG_READONLY,
	  .clear = WINDOW_COPY_CMD_CLEAR_EMACS_ONLY,
	  .f = window_copy_cmd_top_line
	}
};

static void
window_copy_command(struct window_mode_entry *wme, struct client *c,
    struct session *s, struct winlink *wl, struct args *args,
    struct mouse_event *m)
{
	struct window_copy_mode_data	*data = wme->data;
	struct window_pane		*wp = wme->wp;
	struct window_copy_cmd_state	 cs;
	enum window_copy_cmd_action	 action;
	enum window_copy_cmd_clear	 clear = WINDOW_COPY_CMD_CLEAR_NEVER;
	const char			*command;
	u_int				 i, count = args_count(args);
	int				 keys, flags;
	char				*error = NULL;

	if (count == 0)
		return;
	command = args_string(args, 0);

	if (m != NULL && m->valid && !MOUSE_WHEEL(m->b))
		window_copy_move_mouse(m);

	cs.wme = wme;
	cs.args = args;
	cs.wargs = NULL;
	cs.m = m;

	cs.c = c;
	cs.s = s;
	cs.wl = wl;

	action = WINDOW_COPY_CMD_MOVE;
	for (i = 0; i < nitems(window_copy_cmd_table); i++) {
		if (strcmp(window_copy_cmd_table[i].command, command) == 0) {
			flags = window_copy_cmd_table[i].flags;
			if (c != NULL &&
			    c->flags & CLIENT_READONLY &&
			    (~flags & WINDOW_COPY_CMD_FLAG_READONLY)) {
				status_message_set(c, -1, 1, 0, 0,
				    "client is read-only");
				return;
			}

			cs.wargs = args_parse(&window_copy_cmd_table[i].args,
			    args_values(args), count, &error);

			if (error != NULL) {
				free(error);
				error = NULL;
			}
			if (cs.wargs == NULL)
				break;

			clear = window_copy_cmd_table[i].clear;
			action = window_copy_cmd_table[i].f(&cs);
			args_free(cs.wargs);
			cs.wargs = NULL;
			break;
		}
	}

	if (strncmp(command, "search-", 7) != 0 && data->searchmark != NULL) {
		keys = options_get_number(wp->window->options, "mode-keys");
		if (clear == WINDOW_COPY_CMD_CLEAR_EMACS_ONLY &&
		    keys == MODEKEY_VI)
			clear = WINDOW_COPY_CMD_CLEAR_NEVER;
		if (clear != WINDOW_COPY_CMD_CLEAR_NEVER) {
			window_copy_clear_marks(wme);
			data->searchx = data->searchy = -1;
		}
		if (action == WINDOW_COPY_CMD_MOVE)
			action = WINDOW_COPY_CMD_REDRAW;
	}
	wme->prefix = 1;

	if (action == WINDOW_COPY_CMD_CANCEL)
		window_pane_reset_mode(wp);
	else if (action == WINDOW_COPY_CMD_REDRAW)
		window_copy_redraw_screen(wme);
	else if (action == WINDOW_COPY_CMD_MOVE) {
		/*
		 * If the cursor moves or a similar trivial change is made,
		 * only redraw the first line to update the indicator.
		 */
		window_copy_redraw_lines(wme, 0, 1);
	}
}

static void
window_copy_scroll_to(struct window_mode_entry *wme, u_int px, u_int py,
    int no_redraw)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	u_int				 offset, gap, old_oy = data->oy;

	data->cx = px;

	if (py >= gd->hsize - data->oy && py < gd->hsize - data->oy + gd->sy)
		data->cy = py - (gd->hsize - data->oy);
	else {
		gap = gd->sy / 4;
		if (py < gd->sy) {
			offset = 0;
			data->cy = py;
		} else if (py > gd->hsize + gd->sy - gap) {
			offset = gd->hsize;
			data->cy = py - gd->hsize;
		} else {
			offset = py + gap - gd->sy;
			data->cy = py - offset;
		}
		data->oy = gd->hsize - offset;
	}

	if (!no_redraw && data->searchmark != NULL && !data->timeout)
		window_copy_search_marks(wme, NULL, data->searchregex, 1);
	window_copy_update_selection(wme, 1, 0);
	if (data->oy != old_oy)
		window_pane_scrollbar_show(wme->wp, 1);
	if (!no_redraw)
		window_copy_redraw_screen(wme);
}

static int
window_copy_search_compare(struct grid *gd, u_int px, u_int py,
    struct grid *sgd, u_int spx, int cis)
{
	struct grid_cell	 gc, sgc;
	const struct utf8_data	*ud, *sud;

	grid_get_cell(gd, px, py, &gc);
	ud = &gc.data;
	grid_get_cell(sgd, spx, 0, &sgc);
	sud = &sgc.data;

	if (*sud->data == '\t' && sud->size == 1 && gc.flags & GRID_FLAG_TAB)
		return (1);

	if (ud->size != sud->size || ud->width != sud->width)
		return (0);

	if (cis && ud->size == 1)
		return (tolower(ud->data[0]) == sud->data[0]);

	return (memcmp(ud->data, sud->data, ud->size) == 0);
}

static int
window_copy_search_lr(struct grid *gd, struct grid *sgd, u_int *ppx, u_int py,
    u_int first, u_int last, int cis)
{
	u_int			 ax, bx, px, pywrap, endline, padding;
	int			 matched;
	struct grid_line	*gl;
	struct grid_cell	 gc;

	endline = gd->hsize + gd->sy - 1;
	for (ax = first; ax < last; ax++) {
		padding = 0;
		for (bx = 0; bx < sgd->sx; bx++) {
			px = ax + bx + padding;
			pywrap = py;
			/* Wrap line. */
			while (px >= gd->sx && pywrap < endline) {
				gl = grid_get_line(gd, pywrap);
				if (~gl->flags & GRID_LINE_WRAPPED)
					break;
				px -= gd->sx;
				pywrap++;
			}
			/* We have run off the end of the grid. */
			if (px - padding >= gd->sx)
				break;

			grid_get_cell(gd, px, pywrap, &gc);
			if (gc.flags & GRID_FLAG_TAB)
				padding += gc.data.width - 1;

			matched = window_copy_search_compare(gd, px, pywrap,
			    sgd, bx, cis);
			if (!matched)
				break;
		}
		if (bx == sgd->sx) {
			*ppx = ax;
			return (1);
		}
	}
	return (0);
}

static int
window_copy_search_rl(struct grid *gd,
    struct grid *sgd, u_int *ppx, u_int py, u_int first, u_int last, int cis)
{
	u_int			 ax, bx, px, pywrap, endline, padding;
	int			 matched;
	struct grid_line	*gl;
	struct grid_cell	 gc;

	endline = gd->hsize + gd->sy - 1;
	for (ax = last; ax > first; ax--) {
		padding = 0;
		for (bx = 0; bx < sgd->sx; bx++) {
			px = ax - 1 + bx + padding;
			pywrap = py;
			/* Wrap line. */
			while (px >= gd->sx && pywrap < endline) {
				gl = grid_get_line(gd, pywrap);
				if (~gl->flags & GRID_LINE_WRAPPED)
					break;
				px -= gd->sx;
				pywrap++;
			}
			/* We have run off the end of the grid. */
			if (px - padding >= gd->sx)
				break;

			grid_get_cell(gd, px, pywrap, &gc);
			if (gc.flags & GRID_FLAG_TAB)
				padding += gc.data.width - 1;

			matched = window_copy_search_compare(gd, px, pywrap,
			    sgd, bx, cis);
			if (!matched)
				break;
		}
		if (bx == sgd->sx) {
			*ppx = ax - 1;
			return (1);
		}
	}
	return (0);
}

static int
window_copy_search_lr_regex(struct grid *gd, u_int *ppx, u_int *psx, u_int py,
    u_int first, u_int last, regex_t *reg)
{
	int			eflags = 0;
	u_int			endline, foundx, foundy, len, pywrap, size = 1;
	char		       *buf;
	regmatch_t		regmatch;
	struct grid_line       *gl;

	/*
	 * This can happen during search if the last match was the last
	 * character on a line.
	 */
	if (first >= last)
		return (0);

	/* Set flags for regex search. */
	if (first != 0)
		eflags |= REG_NOTBOL;

	/* Need to look at the entire string. */
	buf = xmalloc(size);
	buf[0] = '\0';
	buf = window_copy_stringify(gd, py, first, gd->sx, buf, &size);
	len = gd->sx - first;
	endline = gd->hsize + gd->sy - 1;
	pywrap = py;
	while (buf != NULL &&
	    pywrap < endline &&
	    len < WINDOW_COPY_SEARCH_MAX_LINE) {
		gl = grid_get_line(gd, pywrap);
		if (~gl->flags & GRID_LINE_WRAPPED)
			break;
		pywrap++;
		buf = window_copy_stringify(gd, pywrap, 0, gd->sx, buf, &size);
		len += gd->sx;
	}

	if (regexec(reg, buf, 1, &regmatch, eflags) == 0 &&
	    regmatch.rm_so != regmatch.rm_eo) {
		foundx = first;
		foundy = py;
		window_copy_cstrtocellpos(gd, len, &foundx, &foundy,
		    buf + regmatch.rm_so);
		if (foundy == py && foundx < last) {
			*ppx = foundx;
			len -= foundx - first;
			window_copy_cstrtocellpos(gd, len, &foundx, &foundy,
			    buf + regmatch.rm_eo);
			*psx = foundx;
			while (foundy > py) {
				*psx += gd->sx;
				foundy--;
			}
			*psx -= *ppx;
			free(buf);
			return (1);
		}
	}

	free(buf);
	*ppx = 0;
	*psx = 0;
	return (0);
}

static int
window_copy_search_rl_regex(struct grid *gd, u_int *ppx, u_int *psx, u_int py,
    u_int first, u_int last, regex_t *reg)
{
	int			eflags = 0;
	u_int			endline, len, pywrap, size = 1;
	char		       *buf;
	struct grid_line       *gl;

	/* Set flags for regex search. */
	if (first != 0)
		eflags |= REG_NOTBOL;

	/* Need to look at the entire string. */
	buf = xmalloc(size);
	buf[0] = '\0';
	buf = window_copy_stringify(gd, py, first, gd->sx, buf, &size);
	len = gd->sx - first;
	endline = gd->hsize + gd->sy - 1;
	pywrap = py;
	while (buf != NULL &&
	    pywrap < endline &&
	    len < WINDOW_COPY_SEARCH_MAX_LINE) {
		gl = grid_get_line(gd, pywrap);
		if (~gl->flags & GRID_LINE_WRAPPED)
			break;
		pywrap++;
		buf = window_copy_stringify(gd, pywrap, 0, gd->sx, buf, &size);
		len += gd->sx;
	}

	if (window_copy_last_regex(gd, py, first, last, len, ppx, psx, buf,
	    reg, eflags))
	{
		free(buf);
		return (1);
	}

	free(buf);
	*ppx = 0;
	*psx = 0;
	return (0);
}

static const char *
window_copy_cellstring(const struct grid_line *gl, u_int px, size_t *size,
    int *allocated)
{
	static struct utf8_data	 ud;
	struct grid_cell_entry	*gce;
	char			*copy;

	if (px >= gl->cellsize) {
		*size = 1;
		*allocated = 0;
		return (" ");
	}

	gce = &gl->celldata[px];
	if (gce->flags & GRID_FLAG_PADDING) {
		*size = 0;
		*allocated = 0;
		return (NULL);
	}
	if (~gce->flags & GRID_FLAG_EXTENDED) {
		*size = 1;
		*allocated = 0;
		return (&gce->data.data);
	}
	if (gce->flags & GRID_FLAG_TAB) {
		*size = 1;
		*allocated = 0;
		return ("\t");
	}

	utf8_to_data(gl->extddata[gce->offset].data, &ud);
	if (ud.size == 0) {
		*size = 0;
		*allocated = 0;
		return (NULL);
	}
	*size = ud.size;
	*allocated = 1;

	copy = xmalloc(ud.size);
	memcpy(copy, ud.data, ud.size);
	return (copy);
}

/* Find last match in given range. */
static int
window_copy_last_regex(struct grid *gd, u_int py, u_int first, u_int last,
    u_int len, u_int *ppx, u_int *psx, const char *buf, const regex_t *preg,
    int eflags)
{
	u_int		foundx, foundy, oldx, px = 0, savepx, savesx = 0;
	regmatch_t	regmatch;

	foundx = first;
	foundy = py;
	oldx = first;
	while (regexec(preg, buf + px, 1, &regmatch, eflags) == 0) {
		if (regmatch.rm_so == regmatch.rm_eo)
			break;
		window_copy_cstrtocellpos(gd, len, &foundx, &foundy,
		    buf + px + regmatch.rm_so);
		if (foundy > py || foundx >= last)
			break;
		len -= foundx - oldx;
		savepx = foundx;
		window_copy_cstrtocellpos(gd, len, &foundx, &foundy,
		    buf + px + regmatch.rm_eo);
		if (foundy > py || foundx >= last) {
			*ppx = savepx;
			*psx = foundx;
			while (foundy > py) {
				*psx += gd->sx;
				foundy--;
			}
			*psx -= *ppx;
			return (1);
		} else {
			savesx = foundx - savepx;
			len -= savesx;
			oldx = foundx;
		}
		px += regmatch.rm_eo;
	}

	if (savesx > 0) {
		*ppx = savepx;
		*psx = savesx;
		return (1);
	} else {
		*ppx = 0;
		*psx = 0;
		return (0);
	}
}

/* Stringify line and append to input buffer. Caller frees. */
static char *
window_copy_stringify(struct grid *gd, u_int py, u_int first, u_int last,
    char *buf, u_int *size)
{
	u_int			 ax, bx, newsize = *size;
	const struct grid_line	*gl;
	const char		*d;
	size_t			 bufsize = 1024, dlen;
	int			 allocated;

	while (bufsize < newsize)
		bufsize *= 2;
	buf = xrealloc(buf, bufsize);

	gl = grid_peek_line(gd, py);
	if (gl == NULL) {
		buf[*size - 1] = '\0';
		return (buf);
	}
	bx = *size - 1;
	for (ax = first; ax < last; ax++) {
		d = window_copy_cellstring(gl, ax, &dlen, &allocated);
		newsize += dlen;
		while (bufsize < newsize) {
			bufsize *= 2;
			buf = xrealloc(buf, bufsize);
		}
		if (dlen == 1)
			buf[bx++] = *d;
		else if (dlen != 0) {
			memcpy(buf + bx, d, dlen);
			bx += dlen;
		}
		if (allocated)
			free((void *)d);
	}
	buf[newsize - 1] = '\0';

	*size = newsize;
	return (buf);
}

/* Map start of C string containing UTF-8 data to grid cell position. */
static void
window_copy_cstrtocellpos(struct grid *gd, u_int ncells, u_int *ppx, u_int *ppy,
    const char *str)
{
	u_int			 cell, ccell, px, pywrap, pos, len;
	int			 match;
	const struct grid_line	*gl;
	const char		*d;
	size_t			 dlen;
	struct {
		const char	*d;
		size_t		 dlen;
		int		 allocated;
	} *cells;

	/* Populate the array of cell data. */
	cells = xreallocarray(NULL, ncells, sizeof cells[0]);
	cell = 0;
	px = *ppx;
	pywrap = *ppy;
	gl = grid_peek_line(gd, pywrap);
	if (gl == NULL) {
		free(cells);
		return;
	}
	while (cell < ncells) {
		cells[cell].d = window_copy_cellstring(gl, px,
		    &cells[cell].dlen, &cells[cell].allocated);
		cell++;
		px++;
		if (px == gd->sx) {
			px = 0;
			pywrap++;
			gl = grid_peek_line(gd, pywrap);
			if (gl == NULL)
				break;
		}
	}
	ncells = cell;

	/* Locate starting cell. */
	cell = 0;
	len = strlen(str);
	while (cell < ncells) {
		ccell = cell;
		pos = 0;
		match = 1;
		while (ccell < ncells) {
			if (str[pos] == '\0') {
				match = 0;
				break;
			}
			d = cells[ccell].d;
			dlen = cells[ccell].dlen;
			if (dlen == 1) {
				if (str[pos] != *d) {
					match = 0;
					break;
				}
				pos++;
			} else {
				if (dlen > len - pos)
					dlen = len - pos;
				if (memcmp(str + pos, d, dlen) != 0) {
					match = 0;
					break;
				}
				pos += dlen;
			}
			ccell++;
		}
		if (match)
			break;
		cell++;
	}

	/* If not found this will be one past the end. */
	px = *ppx + cell;
	pywrap = *ppy;
	while (px >= gd->sx) {
		px -= gd->sx;
		pywrap++;
	}

	*ppx = px;
	*ppy = pywrap;

	/* Free cell data. */
	for (cell = 0; cell < ncells; cell++) {
		if (cells[cell].allocated)
			free((void *)cells[cell].d);
	}
	free(cells);
}

static void
window_copy_move_left(struct screen *s, u_int *fx, u_int *fy, int wrapflag)
{
	if (*fx == 0) {	/* left */
		if (*fy == 0) { /* top */
			if (wrapflag) {
				*fx = screen_size_x(s) - 1;
				*fy = screen_hsize(s) + screen_size_y(s) - 1;
			}
			return;
		}
		*fx = screen_size_x(s) - 1;
		*fy = *fy - 1;
	} else
		*fx = *fx - 1;
}

static void
window_copy_move_right(struct screen *s, u_int *fx, u_int *fy, int wrapflag)
{
	if (*fx == screen_size_x(s) - 1) { /* right */
		if (*fy == screen_hsize(s) + screen_size_y(s) - 1) { /* bottom */
			if (wrapflag) {
				*fx = 0;
				*fy = 0;
			}
			return;
		}
		*fx = 0;
		*fy = *fy + 1;
	} else
		*fx = *fx + 1;
}

static int
window_copy_is_lowercase(const char *ptr)
{
	while (*ptr != '\0') {
		if (*ptr != tolower((u_char)*ptr))
			return (0);
		++ptr;
	}
	return (1);
}

/*
 * Handle backward wrapped regex searches with overlapping matches. In this case
 * find the longest overlapping match from previous wrapped lines.
 */
static void
window_copy_search_back_overlap(struct grid *gd, regex_t *preg, u_int *ppx,
    u_int *psx, u_int *ppy, u_int endline)
{
	u_int	endx, endy, oldendx, oldendy, px, py, sx;
	int	found = 1;

	oldendx = *ppx + *psx;
	oldendy = *ppy - 1;
	while (oldendx > gd->sx - 1) {
		oldendx -= gd->sx;
		oldendy++;
	}
	endx = oldendx;
	endy = oldendy;
	px = *ppx;
	py = *ppy;
	while (found && px == 0 && py - 1 > endline &&
	       grid_get_line(gd, py - 2)->flags & GRID_LINE_WRAPPED &&
	       endx == oldendx && endy == oldendy) {
		py--;
		found = window_copy_search_rl_regex(gd, &px, &sx, py - 1, 0,
		    gd->sx, preg);
		if (found) {
			endx = px + sx;
			endy = py - 1;
			while (endx > gd->sx - 1) {
				endx -= gd->sx;
				endy++;
			}
			if (endx == oldendx && endy == oldendy) {
				*ppx = px;
				*ppy = py;
			}
		}
	}
}

/*
 * Search for text stored in sgd starting from position fx,fy up to endline. If
 * found, jump to it. If cis then ignore case. The direction is 0 for searching
 * up, down otherwise. If wrap then go to begin/end of grid and try again if
 * not found.
 */
static int
window_copy_search_jump(struct window_mode_entry *wme, struct grid *gd,
    struct grid *sgd, u_int fx, u_int fy, u_int endline, int cis, int wrap,
    int direction, int regex)
{
	u_int	 i, px, sx, ssize = 1;
	int	 found = 0, cflags = REG_EXTENDED;
	char	*sbuf;
	regex_t	 reg;

	if (regex) {
		sbuf = xmalloc(ssize);
		sbuf[0] = '\0';
		sbuf = window_copy_stringify(sgd, 0, 0, sgd->sx, sbuf, &ssize);
		if (cis)
			cflags |= REG_ICASE;
		if (regcomp(&reg, sbuf, cflags) != 0) {
			free(sbuf);
			return (0);
		}
		free(sbuf);
	}

	if (direction) {
		for (i = fy; i <= endline; i++) {
			if (regex) {
				found = window_copy_search_lr_regex(gd,
				    &px, &sx, i, fx, gd->sx, &reg);
			} else {
				found = window_copy_search_lr(gd, sgd,
				    &px, i, fx, gd->sx, cis);
			}
			if (found)
				break;
			fx = 0;
		}
	} else {
		for (i = fy + 1; endline < i; i--) {
			if (regex) {
				found = window_copy_search_rl_regex(gd,
				    &px, &sx, i - 1, 0, fx + 1, &reg);
				if (found) {
					window_copy_search_back_overlap(gd,
					    &reg, &px, &sx, &i, endline);
				}
			} else {
				found = window_copy_search_rl(gd, sgd,
				    &px, i - 1, 0, fx + 1, cis);
			}
			if (found) {
				i--;
				break;
			}
			fx = gd->sx - 1;
		}
	}
	if (regex)
		regfree(&reg);

	if (found) {
		window_copy_scroll_to(wme, px, i, 1);
		return (1);
	}
	if (wrap) {
		return (window_copy_search_jump(wme, gd, sgd,
		    direction ? 0 : gd->sx - 1,
		    direction ? 0 : gd->hsize + gd->sy - 1, fy, cis, 0,
		    direction, regex));
	}
	return (0);
}

static void
window_copy_move_after_search_mark(struct window_copy_mode_data *data,
    u_int *fx, u_int *fy, int wrapflag)
{
	struct screen  *s = data->backing;
	u_int		at, start;

	if (window_copy_search_mark_at(data, *fx, *fy, &start) == 0 &&
	    data->searchmark[start] != 0) {
		while (window_copy_search_mark_at(data, *fx, *fy, &at) == 0) {
			if (data->searchmark[at] != data->searchmark[start])
				break;
			/* Stop if not wrapping and at the end of the grid. */
			if (!wrapflag &&
			    *fx == screen_size_x(s) - 1 &&
			    *fy == screen_hsize(s) + screen_size_y(s) - 1)
				break;

			window_copy_move_right(s, fx, fy, wrapflag);
		}
	}
}

/*
 * Search in for text searchstr. If direction is 0 then search up, otherwise
 * down.
 */
static int
window_copy_search(struct window_mode_entry *wme, int direction, int regex)
{
	struct window_pane		*wp = wme->wp;
	struct window_copy_mode_data	*data = wme->data;
	struct screen			*s = data->backing, ss;
	struct screen_write_ctx		 ctx;
	struct grid			*gd = s->grid;
	const char			*str = data->searchstr;
	u_int				 at, endline, fx, fy, start, ssx;
	int				 cis, found, keys, visible_only;
	int				 wrapflag;

	if (regex && str[strcspn(str, "^$*+()?[].\\")] == '\0')
		regex = 0;

	data->searchdirection = direction;

	if (data->timeout)
		return (0);

	if (data->searchall || wp->searchstr == NULL ||
	    wp->searchregex != regex) {
		visible_only = 0;
		data->searchall = 0;
	} else
		visible_only = (strcmp(wp->searchstr, str) == 0);
	if (visible_only == 0 && data->searchmark != NULL)
		window_copy_clear_marks(wme);
	free(wp->searchstr);
	wp->searchstr = xstrdup(str);
	wp->searchregex = regex;

	fx = data->cx;
	fy = screen_hsize(data->backing) - data->oy + data->cy;

	if ((ssx = screen_write_strlen("%s", str)) == 0)
		return (0);
	screen_init(&ss, ssx, 1, 0);
	screen_write_start(&ctx, &ss);
	screen_write_nputs(&ctx, -1, &grid_default_cell, "%s", str);
	screen_write_stop(&ctx);

	wrapflag = options_get_number(wp->window->options, "wrap-search");
	cis = window_copy_is_lowercase(str);

	keys = options_get_number(wp->window->options, "mode-keys");

	if (direction) {
		/*
		 * Behave according to mode-keys. If it is emacs, search forward
		 * leaves the cursor after the match. If it is vi, the cursor
		 * remains at the beginning of the match, regardless of
		 * direction, which means that we need to start the next search
		 * after the term the cursor is currently on when searching
		 * forward.
		 */
		if (keys == MODEKEY_VI) {
			if (data->searchmark != NULL)
				window_copy_move_after_search_mark(data, &fx,
				    &fy, wrapflag);
			else {
				/*
				 * When there are no search marks, start the
				 * search after the current cursor position.
				 */
				window_copy_move_right(s, &fx, &fy, wrapflag);
			}
		}
		endline = gd->hsize + gd->sy - 1;
	} else {
		window_copy_move_left(s, &fx, &fy, wrapflag);
		endline = 0;
	}

	found = window_copy_search_jump(wme, gd, ss.grid, fx, fy, endline, cis,
	    wrapflag, direction, regex);
	if (found) {
		window_copy_search_marks(wme, &ss, regex, visible_only);
		fx = data->cx;
		fy = screen_hsize(data->backing) - data->oy + data->cy;

		/*
		 * When searching forward, if the cursor is not at the beginning
		 * of the mark, search again.
		 */
		if (direction &&
		    window_copy_search_mark_at(data, fx, fy, &at) == 0 &&
		    at > 0 &&
		    data->searchmark != NULL &&
		    data->searchmark[at] == data->searchmark[at - 1]) {
			window_copy_move_after_search_mark(data, &fx, &fy,
			    wrapflag);
			window_copy_search_jump(wme, gd, ss.grid, fx,
			    fy, endline, cis, wrapflag, direction,
			    regex);
			fx = data->cx;
			fy = screen_hsize(data->backing) - data->oy + data->cy;
		}

		if (direction) {
			/*
			 * When in Emacs mode, position the cursor just after
			 * the mark.
			 */
			if (keys == MODEKEY_EMACS) {
				window_copy_move_after_search_mark(data, &fx,
				    &fy, wrapflag);
				data->cx = fx;
				data->cy = fy - screen_hsize(data->backing) +
				    data-> oy;
			}
		} else {
			/*
			 * When searching backward, position the cursor at the
			 * beginning of the mark.
			 */
			if (window_copy_search_mark_at(data, fx, fy,
			        &start) == 0) {
				while (window_copy_search_mark_at(data, fx, fy,
				           &at) == 0 &&
				       data->searchmark != NULL &&
				       data->searchmark[at] ==
				           data->searchmark[start]) {
					data->cx = fx;
					data->cy = fy -
					    screen_hsize(data->backing) +
					    data-> oy;
					if (at == 0)
						break;

					window_copy_move_left(s, &fx, &fy, 0);
				}
			}
		}
	}
	window_copy_redraw_screen(wme);

	screen_free(&ss);
	return (found);
}

static void
window_copy_visible_lines(struct window_copy_mode_data *data, u_int *start,
    u_int *end)
{
	struct grid		*gd = data->backing->grid;
	const struct grid_line	*gl;

	for (*start = gd->hsize - data->oy; *start > 0; (*start)--) {
		gl = grid_peek_line(gd, (*start) - 1);
		if (gl == NULL || ~gl->flags & GRID_LINE_WRAPPED)
			break;
	}
	*end = gd->hsize - data->oy + gd->sy;
}

static int
window_copy_search_mark_at(struct window_copy_mode_data *data, u_int px,
    u_int py, u_int *at)
{
	struct screen	*s = data->backing;
	struct grid	*gd = s->grid;

	if (py < gd->hsize - data->oy)
		return (-1);
	if (py > gd->hsize - data->oy + gd->sy - 1)
		return (-1);
	*at = ((py - (gd->hsize - data->oy)) * gd->sx) + px;
	return (0);
}

static u_int
window_copy_clip_width(u_int width, u_int b, u_int sx, u_int sy)
{
	return ((b + width > sx * sy) ? (sx * sy) - b : width);
}

static u_int
window_copy_search_mark_match(struct window_copy_mode_data *data, u_int px,
    u_int py, u_int width, int regex)
{
	struct grid		*gd = data->backing->grid;
	struct grid_cell	 gc;
	u_int			 i, b, w = width, sx = gd->sx, sy = gd->sy;

	if (window_copy_search_mark_at(data, px, py, &b) == 0) {
		width = window_copy_clip_width(width, b, sx, sy);
		w = width;
		for (i = b; i < b + w; i++) {
			if (!regex) {
				grid_get_cell(gd, px + (i - b), py, &gc);
				if (gc.flags & GRID_FLAG_TAB)
					w += gc.data.width - 1;
				w = window_copy_clip_width(w, b, sx, sy);
			}
			if (data->searchmark[i] != 0)
				continue;
			data->searchmark[i] = data->searchgen;
		}
		if (data->searchgen == UCHAR_MAX)
			data->searchgen = 1;
		else
			data->searchgen++;
	}

	return (w);
}

static int
window_copy_search_marks(struct window_mode_entry *wme, struct screen *ssp,
    int regex, int visible_only)
{
	struct window_copy_mode_data	*data = wme->data;
	struct screen			*s = data->backing, ss;
	struct screen_write_ctx		 ctx;
	struct grid			*gd = s->grid;
	struct grid_cell		 gc;
	int				 found, cis, stopped = 0;
	int				 cflags = REG_EXTENDED;
	u_int				 px, py, nfound = 0, width;
	u_int				 ssize = 1, start, end, sx = gd->sx;
	u_int				 sy = gd->sy;
	char				*sbuf;
	regex_t				 reg;
	uint64_t			 stop = 0, tstart, t;

	if (ssp == NULL) {
		width = screen_write_strlen("%s", data->searchstr);
		screen_init(&ss, width, 1, 0);
		screen_write_start(&ctx, &ss);
		screen_write_nputs(&ctx, -1, &grid_default_cell, "%s",
		    data->searchstr);
		screen_write_stop(&ctx);
		ssp = &ss;
	} else
		width = screen_size_x(ssp);

	cis = window_copy_is_lowercase(data->searchstr);

	if (regex) {
		sbuf = xmalloc(ssize);
		sbuf[0] = '\0';
		sbuf = window_copy_stringify(ssp->grid, 0, 0, ssp->grid->sx,
		    sbuf, &ssize);
		if (cis)
			cflags |= REG_ICASE;
		if (regcomp(&reg, sbuf, cflags) != 0) {
			free(sbuf);
			free(data->searchmark);
			data->searchmark = NULL;
			return (0);
		}
		free(sbuf);
	}
	tstart = get_timer();

	if (visible_only)
		window_copy_visible_lines(data, &start, &end);
	else {
		start = 0;
		end = gd->hsize + sy;
		stop = get_timer() + WINDOW_COPY_SEARCH_ALL_TIMEOUT;
	}

again:
	free(data->searchmark);
	data->searchmark = xcalloc(sx, sy);
	data->searchgen = 1;

	for (py = start; py < end; py++) {
		px = 0;
		for (;;) {
			if (regex) {
				found = window_copy_search_lr_regex(gd,
				    &px, &width, py, px, sx, &reg);
				grid_get_cell(gd, px + width - 1, py, &gc);
				if (gc.data.width > 2)
					width += gc.data.width - 1;
				if (!found)
					break;
			} else {
				found = window_copy_search_lr(gd, ssp->grid,
				    &px, py, px, sx, cis);
				if (!found)
					break;
			}
			nfound++;
			px += window_copy_search_mark_match(data, px, py, width,
			    regex);
		}

		t = get_timer();
		if (t - tstart > WINDOW_COPY_SEARCH_TIMEOUT) {
			data->timeout = 1;
			break;
		}
		if (stop != 0 && t > stop) {
			stopped = 1;
			break;
		}
	}
	if (data->timeout) {
		window_copy_clear_marks(wme);
		goto out;
	}

	if (stopped && stop != 0) {
		/* Try again but just the visible context. */
		window_copy_visible_lines(data, &start, &end);
		stop = 0;
		goto again;
	}

	if (!visible_only) {
		if (stopped) {
			if (nfound > 1000)
				data->searchcount = 1000;
			else if (nfound > 100)
				data->searchcount = 100;
			else if (nfound > 10)
				data->searchcount = 10;
			else
				data->searchcount = -1;
			data->searchmore = 1;
		} else {
			data->searchcount = nfound;
			data->searchmore = 0;
		}
	}

out:
	if (ssp == &ss)
		screen_free(&ss);
	if (regex)
		regfree(&reg);
	return (1);
}

static void
window_copy_clear_marks(struct window_mode_entry *wme)
{
	struct window_copy_mode_data	*data = wme->data;

	data->searchcount = -1;
	data->searchmore = 0;

	free(data->searchmark);
	data->searchmark = NULL;
}

static int
window_copy_search_up(struct window_mode_entry *wme, int regex)
{
	return (window_copy_search(wme, 0, regex));
}

static int
window_copy_search_down(struct window_mode_entry *wme, int regex)
{
	return (window_copy_search(wme, 1, regex));
}

static void
window_copy_goto_line(struct window_mode_entry *wme, const char *linestr)
{
	struct window_copy_mode_data	*data = wme->data;
	const char			*errstr;
	u_int				 hsize = screen_hsize(data->backing);
	u_int				 line;
	int				 lineno;

	lineno = strtonum(linestr, -1, INT_MAX, &errstr);
	if (errstr != NULL)
		return;

	if (window_copy_line_number_is_absolute(wme)) {
		if (lineno <= 0)
			line = 1;
		else if ((u_int)lineno > hsize + 1)
			line = hsize + 1;
		else
			line = lineno;
		data->oy = hsize - (line - 1);
	} else {
		if (lineno < 0 || (u_int)lineno > hsize)
			lineno = hsize;
		data->oy = lineno;
	}

	window_copy_update_selection(wme, 1, 0);
	window_copy_redraw_screen(wme);
}

static void
window_copy_match_start_end(struct window_copy_mode_data *data, u_int at,
    u_int *start, u_int *end)
{
	struct grid	*gd = data->backing->grid;
	u_int		 last = (gd->sy * gd->sx) - 1;
	u_char		 mark = data->searchmark[at];

	*start = *end = at;
	while (*start != 0 && data->searchmark[*start] == mark)
		(*start)--;
	if (data->searchmark[*start] != mark)
		(*start)++;
	while (*end != last && data->searchmark[*end] == mark)
		(*end)++;
	if (data->searchmark[*end] != mark)
		(*end)--;
}

static char *
window_copy_match_at_cursor(struct window_copy_mode_data *data)
{
	struct grid	*gd = data->backing->grid;
	struct grid_cell gc;
	u_int		 at, start, end, cy, px, py;
	u_int		 sx = screen_size_x(data->backing);
	char		*buf = NULL;
	size_t		 len = 0;

	if (data->searchmark == NULL)
		return (NULL);

	cy = screen_hsize(data->backing) - data->oy + data->cy;
	if (window_copy_search_mark_at(data, data->cx, cy, &at) != 0)
		return (NULL);
	if (data->searchmark[at] == 0) {
		/* Allow one position after the match. */
		if (at == 0 || data->searchmark[--at] == 0)
			return (NULL);
	}
	window_copy_match_start_end(data, at, &start, &end);

	/*
	 * Cells will not be set in the marked array unless they are valid text
	 * and wrapping will be taken care of, so we can just copy.
 	 */
	for (at = start; at <= end; at++) {
		py = at / sx;
		px = at - (py * sx);

		grid_get_cell(gd, px, gd->hsize + py - data->oy, &gc);
		if (gc.flags & GRID_FLAG_TAB) {
			buf = xrealloc(buf, len + 2);
			buf[len] = '\t';
			len++;
		} else if (gc.flags & GRID_FLAG_PADDING) {
			/* nothing to do */
		} else {
			buf = xrealloc(buf, len + gc.data.size + 1);
			memcpy(buf + len, gc.data.data, gc.data.size);
			len += gc.data.size;
		}
	}
	if (len != 0)
		buf[len] = '\0';
	return (buf);
}

static void
window_copy_update_style(struct window_mode_entry *wme, u_int fx, u_int fy,
    struct grid_cell *gc, const struct grid_cell *mgc,
    const struct grid_cell *cgc, const struct grid_cell *mkgc,
    const struct grid_cell *clgc)
{
	struct window_pane		*wp = wme->wp;
	struct window_copy_mode_data	*data = wme->data;
	u_int				 mark, start, end, cy, cursor, current;
	int				 inv = 0, found = 0;
	int				 keys;

	cy = screen_hsize(data->backing) - data->oy + data->cy;
	if (fy == cy) {
		if (clgc->fg != 8)
			gc->fg = clgc->fg;
		if (clgc->bg != 8)
			gc->bg = clgc->bg;
		gc->attr |= clgc->attr;
	}

	if (data->showmark && fy == data->my) {
		gc->attr = mkgc->attr;
		if (fx == data->mx)
			inv = 1;
		if (inv) {
			gc->fg = mkgc->bg;
			gc->bg = mkgc->fg;
		}
		else {
			gc->fg = mkgc->fg;
			gc->bg = mkgc->bg;
		}
	}

	if (data->searchmark == NULL)
		return;

	if (window_copy_search_mark_at(data, fx, fy, &current) != 0)
		return;
	mark = data->searchmark[current];
	if (mark == 0)
		return;

	if (window_copy_search_mark_at(data, data->cx, cy, &cursor) == 0) {
		keys = options_get_number(wp->window->options, "mode-keys");
		if (cursor != 0 &&
		    keys == MODEKEY_EMACS &&
		    data->searchdirection) {
			if (data->searchmark[cursor - 1] == mark) {
				cursor--;
				found = 1;
			}
		} else if (data->searchmark[cursor] == mark)
			found = 1;
		if (found) {
			window_copy_match_start_end(data, cursor, &start, &end);
			if (current >= start && current <= end) {
				gc->attr = cgc->attr;
				if (inv) {
					gc->fg = cgc->bg;
					gc->bg = cgc->fg;
				}
				else {
					gc->fg = cgc->fg;
					gc->bg = cgc->bg;
				}
				return;
			}
		}
	}

	gc->attr = mgc->attr;
	if (inv) {
		gc->fg = mgc->bg;
		gc->bg = mgc->fg;
	}
	else {
		gc->fg = mgc->fg;
		gc->bg = mgc->bg;
	}
}

static void
window_copy_write_one(struct window_mode_entry *wme,
    struct screen_write_ctx *ctx, u_int px, u_int py, u_int fy, u_int nx,
    const struct grid_cell *mgc, const struct grid_cell *cgc,
    const struct grid_cell *mkgc, const struct grid_cell *clgc)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	struct grid_cell		 gc;
	u_int		 		 fx, i, width;

	screen_write_cursormove(ctx, px, py, 0);
	for (fx = 0; fx < nx; fx++) {
		grid_get_cell(gd, fx, fy, &gc);
		if (fx + gc.data.width <= nx) {
			window_copy_update_style(wme, fx, fy, &gc, mgc, cgc,
			    mkgc, clgc);
			if (gc.flags & GRID_FLAG_PADDING) {
				if (ctx->s->cy == py && ctx->s->cx <= px + fx) {
					gc.flags &= ~GRID_FLAG_PADDING;
					screen_write_cursormove(ctx, px + fx, py,
					    0);
					screen_write_putc(ctx, &gc, ' ');
				}
			} else if (gc.flags & GRID_FLAG_TAB) {
				width = gc.data.width;
				gc.flags &= ~GRID_FLAG_TAB;
				for (i = 0; i < width; i++)
					screen_write_putc(ctx, &gc, ' ');
			} else
				screen_write_cell(ctx, &gc);
		} else
			screen_write_putc(ctx, &grid_default_cell, ' ');
	}
}

static int
window_copy_line_number_mode(struct window_mode_entry *wme)
{
	struct window_pane		*wp = wme->wp;
	struct window_copy_mode_data	*data = wme->data;
	struct options			*oo = wp->window->options;
	int				 mode;

	if (!data->line_numbers)
		return (WINDOW_COPY_LINE_NUMBERS_OFF);
	mode = options_get_number(oo, "copy-mode-line-numbers");
	if (data->line_numbers == 2 && mode == WINDOW_COPY_LINE_NUMBERS_OFF)
		return (WINDOW_COPY_LINE_NUMBERS_DEFAULT);
	return (mode);
}

static int
window_copy_line_number_is_absolute(struct window_mode_entry *wme)
{
	switch (window_copy_line_number_mode(wme)) {
	case WINDOW_COPY_LINE_NUMBERS_ABSOLUTE:
	case WINDOW_COPY_LINE_NUMBERS_RELATIVE:
	case WINDOW_COPY_LINE_NUMBERS_HYBRID:
		return (1);
	case WINDOW_COPY_LINE_NUMBERS_OFF:
	case WINDOW_COPY_LINE_NUMBERS_DEFAULT:
		return (0);
	}
	fatalx("bad line number mode");
}

static int
window_copy_line_numbers_active(struct window_mode_entry *wme)
{
	return (window_copy_line_number_mode(wme) !=
	    WINDOW_COPY_LINE_NUMBERS_OFF);
}

static int
window_copy_cursor_line_active(struct window_mode_entry *wme)
{
	struct options	*oo = wme->wp->window->options;
	const char	*s;

	s = options_get_string(oo, "copy-mode-current-line-style");
	return (strcmp(s, "default") != 0);
}

static u_int
window_copy_line_number_width(struct window_mode_entry *wme)
{
	struct window_copy_mode_data	*data = wme->data;
	u_int				 lines, digits;

	if (!window_copy_line_numbers_active(wme))
		return (0);

	lines = screen_hsize(data->backing) + screen_size_y(data->backing) + 1;
	digits = 1;
	while (lines >= 10) {
		lines /= 10;
		digits++;
	}
	if (digits < 3)
		digits = 3;
	return (digits + 1);
}

static u_int
window_copy_cursor_offset(struct window_mode_entry *wme, u_int cx, u_int sx)
{
	u_int	width = window_copy_line_number_width(wme);
	u_int	content;

	if (width == 0)
		return (cx);
	if (width >= sx)
		content = 1;
	else
		content = sx - width;
	if (cx >= content)
		return (sx - 1);
	return (width + cx);
}

static u_int
window_copy_cursor_unoffset(struct window_mode_entry *wme, u_int vx, u_int sx)
{
	u_int	width = window_copy_line_number_width(wme);
	u_int	content;

	if (width == 0)
		return (vx);
	if (width >= sx)
		content = 1;
	else
		content = sx - width;
	if (vx < width)
		return (0);
	vx -= width;
	if (vx >= content)
		return (content - 1);
	return (vx);
}

void
window_copy_set_line_numbers(struct window_pane *wp, int enabled)
{
	struct window_mode_entry	*wme = TAILQ_FIRST(&wp->modes);

	if (wme == NULL || wme->mode != &window_copy_mode)
		return;
	window_copy_set_line_numbers1(wme, enabled, 0);
}

static void
window_copy_set_line_numbers1(struct window_mode_entry *wme, int enabled,
    int force)
{
	struct window_copy_mode_data	*data = wme->data;
	struct options			*oo = wme->wp->window->options;
	int				 active, line_numbers;

	if (data == NULL)
		return;
	active = window_copy_line_numbers_active(wme);
	if (!enabled)
		line_numbers = 0;
	else if (force && options_get_number(oo, "copy-mode-line-numbers") ==
	    WINDOW_COPY_LINE_NUMBERS_OFF)
		line_numbers = 2;
	else
		line_numbers = 1;
	if (data->line_numbers == line_numbers && active == enabled)
		return;
	data->line_numbers = line_numbers;
	window_copy_redraw_screen(wme);
}

int
window_copy_get_current_offset(struct window_pane *wp, u_int *offset,
    u_int *size)
{
	struct window_mode_entry	*wme = TAILQ_FIRST(&wp->modes);
	struct window_copy_mode_data	*data = wme->data;
	u_int				 hsize;

	if (data == NULL)
		return (0);
	hsize = screen_hsize(data->backing);

	*offset = hsize - data->oy;
	*size = hsize;
	return (1);
}

static void
window_copy_write_line(struct window_mode_entry *wme,
    struct screen_write_ctx *ctx, u_int py)
{
	struct window_pane		*wp = wme->wp;
	struct window_copy_mode_data	*data = wme->data;
	struct screen			*s = &data->screen;
	struct options			*oo = wp->window->options;
	struct grid_cell		 gc, mgc, cgc, mkgc, clgc, ln_gc;
	struct grid_cell		 cur_ln_gc;
	u_int				 sx = screen_size_x(s);
	u_int				 hsize = screen_hsize(data->backing);
	u_int				 width;
	u_int				 absolute, line_number, content_sx;
	const char			*value;
	char				*expanded;
	struct format_tree		*ft;
	int				 current, mode;

	width  = window_copy_line_number_width(wme);
	if (width >= sx)
		content_sx = 1;
	else if (width != 0)
		content_sx = sx - width;
	else
		content_sx = sx;

	screen_write_cursormove(ctx, 0, py, 0);

	ft = format_create_defaults(NULL, NULL, NULL, NULL, wp);

	style_apply(&gc, oo, "copy-mode-position-style", ft);
	gc.flags |= GRID_FLAG_NOPALETTE;
	style_apply(&mgc, oo, "copy-mode-match-style", ft);
	mgc.flags |= GRID_FLAG_NOPALETTE;
	style_apply(&cgc, oo, "copy-mode-current-match-style", ft);
	cgc.flags |= GRID_FLAG_NOPALETTE;
	style_apply(&mkgc, oo, "copy-mode-mark-style", ft);
	mkgc.flags |= GRID_FLAG_NOPALETTE;
	style_apply(&clgc, oo, "copy-mode-current-line-style", ft);
	clgc.flags |= GRID_FLAG_NOPALETTE;
	if (width != 0) {
		style_apply(&ln_gc, oo, "copy-mode-line-number-style", ft);
		ln_gc.flags |= GRID_FLAG_NOPALETTE;
		style_apply(&cur_ln_gc, oo,
		    "copy-mode-current-line-number-style", ft);
		cur_ln_gc.flags |= GRID_FLAG_NOPALETTE;
		current = (py == data->cy);
		absolute = hsize - data->oy + py + 1;
		mode = window_copy_line_number_mode(wme);
		if (mode == WINDOW_COPY_LINE_NUMBERS_DEFAULT) {
			if (py < data->oy)
				line_number = data->oy - py;
			else
				line_number = py - data->oy;
		} else if (mode == WINDOW_COPY_LINE_NUMBERS_ABSOLUTE)
			line_number = absolute;
		else if (mode == WINDOW_COPY_LINE_NUMBERS_HYBRID && current)
			line_number = absolute;
		else if (py > data->cy)
			line_number = py - data->cy;
		else
			line_number = data->cy - py;
		screen_write_cursormove(ctx, 0, py, 0);
		screen_write_nputs(ctx, width, current ? &cur_ln_gc : &ln_gc,
		    "%*u ", (int)width - 1, line_number);
	}

	window_copy_write_one(wme, ctx, width, py, hsize - data->oy + py,
	    content_sx, &mgc, &cgc, &mkgc, &clgc);

	if (py == 0 && s->rupper < s->rlower && !data->hide_position) {
		value = options_get_string(oo, "copy-mode-position-format");
		if (*value != '\0') {
			expanded = format_expand(ft, value);
			if (*expanded != '\0') {
				screen_write_cursormove(ctx, width, 0, 0);
				format_draw(ctx, &gc, content_sx, expanded,
				    NULL, 0);
			}
			free(expanded);
		}
	}

	if (py == data->cy && data->cx >= content_sx) {
		screen_write_cursormove(ctx, window_copy_cursor_offset(wme,
		    data->cx, screen_size_x(s)), py, 0);
		screen_write_putc(ctx, &grid_default_cell, '$');
	}

	format_free(ft);
}

static void
window_copy_write_lines(struct window_mode_entry *wme,
    struct screen_write_ctx *ctx, u_int py, u_int ny)
{
	u_int	yy;

	for (yy = py; yy < py + ny; yy++)
		window_copy_write_line(wme, ctx, yy);
}

static void
window_copy_redraw_selection(struct window_mode_entry *wme, u_int old_y)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	u_int				 new_y, start, end;

	new_y = data->cy;
	if (old_y <= new_y) {
		start = old_y;
		end = new_y;
	} else {
		start = new_y;
		end = old_y;
	}

	/*
	 * In word selection mode the first word on the line below the cursor
	 * might be selected, so add this line to the redraw area.
	 */
	if (data->selflag == SEL_WORD) {
		/* Last grid line in data coordinates. */
		if (end < gd->sy + data->oy - 1)
			end++;
	}
	window_copy_redraw_lines(wme, start, end - start + 1);
}

static void
window_copy_redraw_lines(struct window_mode_entry *wme, u_int py, u_int ny)
{
	struct window_pane		*wp = wme->wp;
	struct window_copy_mode_data	*data = wme->data;
	struct screen			*s = &data->screen;
	struct screen_write_ctx 	 ctx;
	u_int				 i;

	if (window_copy_line_number_width(wme) != 0) {
		screen_write_start(&ctx, &data->screen);
		for (i = py; i < py + ny; i++)
			window_copy_write_line(wme, &ctx, i);
		screen_write_cursormove(&ctx,
		    window_copy_cursor_offset(wme, data->cx, screen_size_x(s)),
		    data->cy, 0);
		screen_write_stop(&ctx);
		wp->flags |= (PANE_REDRAW|PANE_REDRAWSCROLLBAR);
		return;
	}

	if (window_pane_scrollbar_overlay_visible(wp))
		screen_write_start(&ctx, &data->screen);
	else
		screen_write_start_pane(&ctx, wp, NULL);
	for (i = py; i < py + ny; i++)
		window_copy_write_line(wme, &ctx, i);
	screen_write_cursormove(&ctx,
	    window_copy_cursor_offset(wme, data->cx, screen_size_x(s)), data->cy,
	    0);
	screen_write_stop(&ctx);

	window_pane_scrollbar_redraw(wp);
}

static void
window_copy_redraw_screen(struct window_mode_entry *wme)
{
	struct window_copy_mode_data	*data = wme->data;

	window_copy_redraw_lines(wme, 0, screen_size_y(&data->screen));
}

static void
window_copy_style_changed(struct window_mode_entry *wme)
{
	struct window_copy_mode_data	*data = wme->data;

	if (data->screen.sel != NULL)
		window_copy_set_selection(wme, 0, 1);
	window_copy_redraw_screen(wme);
}

static void
window_copy_synchronize_cursor_end(struct window_mode_entry *wme, int begin,
    int no_reset)
{
	struct window_copy_mode_data	*data = wme->data;
	u_int				 xx, yy;

	data->selection_uses_cellused = 0;
	data->selection_uses_uri = 0;
	xx = data->cx;
	yy = screen_hsize(data->backing) + data->cy - data->oy;
	switch (data->selflag) {
	case SEL_WORD:
		if (no_reset)
			break;
		begin = 0;
		if (data->dy > yy || (data->dy == yy && data->dx > xx)) {
			/* Right to left selection. */
			window_copy_cursor_previous_word_pos(wme,
			    data->separators, &xx, &yy);
			begin = 1;

			/* Reset the end. */
			data->endselx = data->endselrx;
			data->endsely = data->endselry;
		} else {
			/* Left to right selection. */
			if (xx >= window_copy_find_length(wme, yy) ||
			    !window_copy_in_set(wme, xx + 1, yy, WHITESPACE)) {
				window_copy_cursor_next_word_end_pos(wme,
				    data->separators, &xx, &yy);
			}

			/* Reset the start. */
			data->selx = data->selrx;
			data->sely = data->selry;
		}
		break;
	case SEL_LINE:
		if (no_reset)
			break;
		begin = 0;
		if (data->dy > yy) {
			/* Right to left selection. */
			xx = 0;
			begin = 1;

			/* Reset the end. */
			data->endselx = data->endselrx;
			data->endsely = data->endselry;
		} else {
			/* Left to right selection. */
			if (yy < data->endselry)
				yy = data->endselry;
			xx = window_copy_find_length(wme, yy);

			/* Reset the start. */
			data->selx = data->selrx;
			data->sely = data->selry;
		}
		break;
	case SEL_CHAR:
		break;
	}
	if (begin) {
		data->selx = xx;
		data->sely = yy;
	} else {
		data->endselx = xx;
		data->endsely = yy;
	}
}

static void
window_copy_synchronize_cursor(struct window_mode_entry *wme, int no_reset)
{
	struct window_copy_mode_data	*data = wme->data;

	switch (data->cursordrag) {
	case CURSORDRAG_ENDSEL:
		window_copy_synchronize_cursor_end(wme, 0, no_reset);
		break;
	case CURSORDRAG_SEL:
		window_copy_synchronize_cursor_end(wme, 1, no_reset);
		break;
	case CURSORDRAG_NONE:
		break;
	}
}

static void
window_copy_update_cursor(struct window_mode_entry *wme, u_int cx, u_int cy)
{
	struct window_pane		*wp = wme->wp;
	struct window_copy_mode_data	*data = wme->data;
	struct screen			*s = &data->screen;
	struct screen_write_ctx		 ctx;
	u_int				 old_cx, old_cy, py, width, content_sx;
	u_int				 maxx;
	int				 allow_onemore;

	/*
	 * Allow rectangle selection to extend past end of current line to
	 * behave the same as vi with virtualedit=block set.
	 */
	if (!data->rectflag && cy < screen_size_y(s)) {
		allow_onemore = (data->screen.sel != NULL && data->rectflag);
		py = screen_hsize(data->backing) + cy - data->oy;
		maxx = window_copy_cursor_limit(wme, py, allow_onemore);
		if (cx > maxx)
			cx = maxx;
	}

	old_cx = data->cx; old_cy = data->cy;
	data->cx = cx; data->cy = cy;
	if (window_copy_line_numbers_active(wme)) {
		width = window_copy_line_number_width(wme);

		if (s->sel != NULL ||
		    data->lineflag != LINE_SEL_NONE ||
		    old_cy != data->cy) {
			window_copy_redraw_screen(wme);
			return;
		}
		if (width >= screen_size_x(s))
			content_sx = 1;
		else
			content_sx = screen_size_x(s) - width;
		if (old_cx >= content_sx || data->cx >= content_sx) {
			window_copy_redraw_screen(wme);
			return;
		}
		screen_write_start_pane(&ctx, wp, NULL);
		screen_write_cursormove(&ctx,
		    window_copy_cursor_offset(wme, data->cx, screen_size_x(s)),
		    data->cy, 0);
		screen_write_stop(&ctx);
		return;
	}
	if (old_cy != data->cy && window_copy_cursor_line_active(wme)) {
		window_copy_redraw_lines(wme, old_cy, 1);
		window_copy_redraw_lines(wme, data->cy, 1);
		return;
	}
	if (old_cx == screen_size_x(s))
		window_copy_redraw_lines(wme, old_cy, 1);
	if (data->cx == screen_size_x(s))
		window_copy_redraw_lines(wme, data->cy, 1);
	else {
		screen_write_start_pane(&ctx, wp, NULL);
		screen_write_cursormove(&ctx,
		    window_copy_cursor_offset(wme, data->cx, screen_size_x(s)),
		    data->cy, 0);
		screen_write_stop(&ctx);
	}
}

static void
window_copy_start_selection(struct window_mode_entry *wme)
{
	struct window_copy_mode_data	*data = wme->data;

	data->selection_uses_cellused = 0;
	data->selection_uses_uri = 0;
	data->selx = data->cx;
	data->sely = screen_hsize(data->backing) + data->cy - data->oy;

	data->endselx = data->selx;
	data->endsely = data->sely;

	data->cursordrag = CURSORDRAG_ENDSEL;

	window_copy_set_selection(wme, 1, 0);
}

/*
 * Return whether x,y is inside the selection and optionally identify the
 * endpoint.
 */
static int
window_copy_mouse_in_selection(struct window_mode_entry *wme, u_int x, u_int y,
    int *on_start, int *on_end)
{
	struct window_copy_mode_data	*data = wme->data;
	u_int				 sx = screen_size_x(&data->screen);
	u_int				 sy = screen_size_y(&data->screen);
	u_int				 hsize, screeny;
	u_int				 mx, my, selx, sely, endselx, endsely;
	u_int				 cursorx, cursory;
	long long			 mpos, spos, epos, dstart, dend;

	if (on_start != NULL)
		*on_start = 0;
	if (on_end != NULL)
		*on_end = 0;
	if (data->screen.sel == NULL)
		return (0);

	hsize = screen_hsize(data->backing);
	screeny = hsize - data->oy;

	selx = window_copy_cursor_offset(wme, data->selx, sx);
	sely = data->sely - screeny;
	if (data->sely >= screeny && sely < sy && x == selx && y == sely) {
		if (on_start != NULL)
			*on_start = 1;
		return (1);
	}

	endselx = window_copy_cursor_offset(wme, data->endselx, sx);
	endsely = data->endsely - screeny;
	if (data->endsely >= screeny &&
	    endsely < sy &&
	    x == endselx && y == endsely) {
		if (on_end != NULL)
			*on_end = 1;
		return (1);
	}

	cursorx = window_copy_cursor_offset(wme, data->cx, sx);
	cursory = data->cy;
	if (x != cursorx || y != cursory) {
		if (!screen_check_selection(&data->screen, x, y))
			return (0);
	}

	if (on_start != NULL || on_end != NULL) {
		mx = window_copy_cursor_unoffset(wme, x, sx);
		my = screeny + y;
		mpos = (long long)my * (sx + 1) + mx;
		spos = (long long)data->sely * (sx + 1) + data->selx;
		epos = (long long)data->endsely * (sx + 1) + data->endselx;
		dstart = llabs(mpos - spos);
		dend = llabs(mpos - epos);
		if (dstart <= dend) {
			if (on_start != NULL)
				*on_start = 1;
		} else {
			if (on_end != NULL)
				*on_end = 1;
		}
	}
	return (1);
}

static int
window_copy_adjust_selection(struct window_mode_entry *wme, u_int *selx,
    u_int *sely)
{
	struct window_copy_mode_data	*data = wme->data;
	struct screen			*s = &data->screen;
	u_int 				 sx, sy, ty;
	int				 relpos;

	sx = *selx;
	sy = *sely;

	ty = screen_hsize(data->backing) - data->oy;
	if (sy < ty) {
		relpos = WINDOW_COPY_REL_POS_ABOVE;
		if (!data->rectflag)
			sx = 0;
		sy = 0;
	} else if (sy > ty + screen_size_y(s) - 1) {
		relpos = WINDOW_COPY_REL_POS_BELOW;
		if (!data->rectflag)
			sx = screen_size_x(s) - 1;
		sy = screen_size_y(s) - 1;
	} else {
		relpos = WINDOW_COPY_REL_POS_ON_SCREEN;
		sy -= ty;
	}

	*selx = sx;
	*sely = sy;
	return (relpos);
}

static int
window_copy_update_selection(struct window_mode_entry *wme, int may_redraw,
    int no_reset)
{
	struct window_copy_mode_data	*data = wme->data;
	struct screen			*s = &data->screen;

	if (s->sel == NULL && data->lineflag == LINE_SEL_NONE)
		return (0);
	return (window_copy_set_selection(wme, may_redraw, no_reset));
}

/*
 * Update the visible selection after the view has changed. If the mouse is
 * not dragging, keep the selection endpoints anchored to the same text.
 */
static int
window_copy_update_selection_view(struct window_mode_entry *wme, int may_redraw,
    int no_reset)
{
	struct window_copy_mode_data	*data = wme->data;
	u_int				 selx, sely, endselx, endsely;
	int				 changed;

	if (data->cursordrag != CURSORDRAG_NONE)
		return (window_copy_update_selection(wme, may_redraw, no_reset));

	selx = data->selx;
	sely = data->sely;
	endselx = data->endselx;
	endsely = data->endsely;

	changed = window_copy_update_selection(wme, may_redraw, 1);

	data->selx = selx;
	data->sely = sely;
	data->endselx = endselx;
	data->endsely = endsely;
	return (changed);
}

static int
window_copy_set_selection(struct window_mode_entry *wme, int may_redraw,
    int no_reset)
{
	struct window_pane		*wp = wme->wp;
	struct window_copy_mode_data	*data = wme->data;
	struct screen			*s = &data->screen;
	struct options			*oo = wp->window->options;
	struct grid_cell		 gc;
	u_int				 sx, sy, cy, endsx, endsy, clipx;
	int				 startrelpos, endrelpos;
	struct format_tree		*ft;

	window_copy_synchronize_cursor(wme, no_reset);

	/* Adjust the selection. */
	sx = data->selx;
	sy = data->sely;
	startrelpos = window_copy_adjust_selection(wme, &sx, &sy);

	/* Adjust the end of selection. */
	endsx = data->endselx;
	endsy = data->endsely;
	endrelpos = window_copy_adjust_selection(wme, &endsx, &endsy);

	/* Selection is outside of the current screen */
	if (startrelpos == endrelpos &&
	    startrelpos != WINDOW_COPY_REL_POS_ON_SCREEN) {
		screen_hide_selection(s);
		return (0);
	}

	/* Set colours and selection. */
	ft = format_create_defaults(NULL, NULL, NULL, NULL, wp);
	style_apply(&gc, oo, "copy-mode-selection-style", ft);
	gc.flags |= GRID_FLAG_NOPALETTE;
	format_free(ft);
	clipx = window_copy_line_number_width(wme);
	if (clipx >= screen_size_x(s))
		clipx = screen_size_x(s) - 1;
	if (window_copy_line_numbers_active(wme)) {
		sx = window_copy_cursor_offset(wme, sx, screen_size_x(s));
		endsx = window_copy_cursor_offset(wme, endsx, screen_size_x(s));
	}
	screen_set_selection(s, sx, sy, endsx, endsy, data->rectflag,
	    clipx, data->modekeys, &gc);

	if (data->rectflag && may_redraw) {
		/*
		 * Can't rely on the caller to redraw the right lines for
		 * rectangle selection - find the highest line and the number
		 * of lines, and redraw just past that in both directions
		 */
		cy = data->cy;
		if (data->cursordrag == CURSORDRAG_ENDSEL) {
			if (sy < cy)
				window_copy_redraw_lines(wme, sy, cy - sy + 1);
			else
				window_copy_redraw_lines(wme, cy, sy - cy + 1);
		} else {
			if (endsy < cy) {
				window_copy_redraw_lines(wme, endsy, cy - endsy + 1);
			} else {
				window_copy_redraw_lines(wme, cy, endsy - cy + 1);
			}
		}
	}

	return (1);
}

static void *
window_copy_get_selection(struct window_mode_entry *wme, size_t *len)
{
	struct window_pane		*wp = wme->wp;
	struct window_copy_mode_data	*data = wme->data;
	struct screen			*s = &data->screen;
	char				*buf;
	size_t				 off, start = 0;
	u_int				 i, xx, yy, sx, sy, ex, ey, ey_last;
	u_int				 firstsx, lastex, restex, restsx, selx;
	u_int				 linesx, gutter, skip = 0;
	int				 keys, space;

	if (data->screen.sel == NULL && data->lineflag == LINE_SEL_NONE) {
		buf = window_copy_match_at_cursor(data);
		if (buf != NULL)
			*len = strlen(buf);
		else
			*len = 0;
		return (buf);
	}

	buf = xmalloc(1);
	off = 0;

	*buf = '\0';

	/*
	 * The selection extends from selx,sely to (adjusted) cx,cy on
	 * the base screen.
	 */

	/* Find start and end. */
	xx = data->endselx;
	yy = data->endsely;
	if (yy < data->sely || (yy == data->sely && xx < data->selx)) {
		sx = xx; sy = yy;
		ex = data->selx; ey = data->sely;
	} else {
		sx = data->selx; sy = data->sely;
		ex = xx; ey = yy;
	}

	/* Trim ex to the line extent used for this kind of selection. */
	if (data->selection_uses_cellused)
		ey_last = window_copy_unicode_line_length(data->backing->grid, ey);
	else
		ey_last = window_copy_find_length(wme, ey);
	if (ex > ey_last)
		ex = ey_last;

	/*
	 * Deal with rectangle-copy if necessary; four situations: start of
	 * first line (firstsx), end of last line (lastex), start (restsx) and
	 * end (restex) of all other lines.
	 */
	xx = screen_size_x(s);

	/*
	 * Behave according to mode-keys. If it is emacs, copy like emacs,
	 * keeping the top-left-most character, and dropping the
	 * bottom-right-most, regardless of copy direction. If it is vi, also
	 * keep bottom-right-most character.
	 */
	keys = options_get_number(wp->window->options, "mode-keys");
	if (data->rectflag) {
		/*
		 * Need to ignore the column with the cursor in it, which for
		 * rectangular copy means knowing which side the cursor is on.
		 */
		if (data->cursordrag == CURSORDRAG_ENDSEL)
			selx = data->selx;
		else
			selx = data->endselx;
		if (selx < data->cx) {
			/* Selection start is on the left. */
			if (keys == MODEKEY_EMACS) {
				lastex = data->cx;
				restex = data->cx;
			}
			else {
				lastex = data->cx + 1;
				restex = data->cx + 1;
			}
			firstsx = selx;
			restsx = selx;
		} else {
			/* Cursor is on the left. */
			lastex = selx + 1;
			restex = selx + 1;
			firstsx = data->cx;
			restsx = data->cx;
		}
	} else {
		if (keys == MODEKEY_EMACS)
			lastex = ex;
		else
			lastex = ex + 1;
		restex = xx;
		firstsx = sx;
		restsx = 0;
	}

	/* Copy the lines. */
	for (i = sy; i <= ey; i++) {
		linesx = (i == sy ? firstsx : restsx);
		/* A URI continued on a diff row leaves out the repeated sign. */
		if (data->selection_uses_uri && i != sy &&
		    window_copy_unicode_diff_gutter(wme, i, &gutter) &&
		    linesx <= gutter)
			linesx = gutter + 1;
		/* A wrapped paragraph's continuation leaves out its indent. */
		if (i != sy && linesx < skip)
			linesx = skip;
		if (i == sy || !window_copy_unicode_is_wrapped(
		    data->backing->grid, i - 1))
			start = off;
		window_copy_copy_line(wme, &buf, &off, i, linesx,
		    (i == ey ? lastex : restex),
		    data->selection_uses_cellused || !data->rectflag);

		/*
		 * Join a paragraph that a program wrapped at the render width:
		 * drop the newline and put back a space the wrap took, leaving
		 * out spaces the line was padded with past the pane width.
		 */
		skip = 0;
		if (!data->rectflag && !data->selection_uses_uri && i < ey &&
		    window_copy_unicode_prose_link(wme, i, &skip, &space) &&
		    off > 0 && buf[off - 1] == '\n') {
			off--;
			while (off > start && buf[off - 1] == ' ')
				off--;
			if (space) {
				buf = xrealloc(buf, off + 1);
				buf[off++] = ' ';
			}
		}
	}

	/* Don't bother if no data. */
	if (off == 0) {
		free(buf);
		*len = 0;
		return (NULL);
	}
	 /* Remove final \n (unless at end in vi mode). */
	if (keys == MODEKEY_EMACS || lastex <= ey_last) {
		if (~grid_get_line(data->backing->grid, ey)->flags &
		    GRID_LINE_WRAPPED || lastex != ey_last)
			off -= 1;
	}
	if (data->selection_uses_uri)
		window_copy_unicode_join_uri(buf, &off);
	*len = off;
	return (buf);
}

static void
window_copy_copy_buffer(struct window_mode_entry *wme, const char *prefix,
    void *buf, size_t len, int set_paste, int set_clip)
{
	struct window_pane	*wp = wme->wp;
	struct screen_write_ctx	 ctx;
	int			 redraw = 0;

	if (set_clip &&
	    options_get_number(global_options, "set-clipboard") != 0) {
		if (window_copy_line_numbers_active(wme) &&
		    (wp->flags & PANE_REDRAW)) {
			/* Clear PANE_REDRAW so clipboard write not skipped. */
			redraw = PANE_REDRAW;
			wp->flags &= ~PANE_REDRAW;
		}
		screen_write_start_pane(&ctx, wp, NULL);
		screen_write_setselection(&ctx, "", buf, len);
		screen_write_stop(&ctx);
		wp->flags |= redraw;
		events_fire_pane("pane-set-clipboard", wp);
	}

	if (set_paste)
		paste_add(prefix, buf, len);
	else
		free(buf);
}

static void *
window_copy_pipe_run(struct window_mode_entry *wme, struct session *s,
    const char *cmd, size_t *len)
{
	void		*buf;
	struct job	*job;

	buf = window_copy_get_selection(wme, len);
	if (cmd == NULL || *cmd == '\0')
		cmd = options_get_string(global_options, "copy-command");
	if (cmd != NULL && *cmd != '\0') {
		job = job_run(cmd, 0, NULL, NULL, s, NULL, NULL, NULL, NULL,
		    NULL, JOB_NOWAIT, -1, -1);
		if (job != NULL)
			bufferevent_write(job_get_event(job), buf, *len);
	}
	return (buf);
}

static void
window_copy_pipe(struct window_mode_entry *wme, struct session *s,
    const char *cmd)
{
	void	*buf;
	size_t	len;

	buf = window_copy_pipe_run(wme, s, cmd, &len);
	free (buf);
}

static void
window_copy_copy_pipe(struct window_mode_entry *wme, struct session *s,
    const char *prefix, const char *cmd, int set_paste, int set_clip)
{
	void	*buf;
	size_t	 len;

	buf = window_copy_pipe_run(wme, s, cmd, &len);
	if (buf != NULL) {
		window_copy_copy_buffer(wme, prefix, buf, len, set_paste,
		    set_clip);
	}
}

static void
window_copy_copy_selection(struct window_mode_entry *wme, const char *prefix,
    int set_paste, int set_clip)
{
	char	*buf;
	size_t	 len;

	buf = window_copy_get_selection(wme, &len);
	if (buf != NULL) {
		window_copy_copy_buffer(wme, prefix, buf, len, set_paste,
		    set_clip);
	}
}

static void
window_copy_append_selection(struct window_mode_entry *wme)
{
	struct window_pane		*wp = wme->wp;
	char				*buf, *bufname = NULL;
	struct paste_buffer		*pb;
	const char			*bufdata;
	size_t				 len, bufsize;
	struct screen_write_ctx		 ctx;

	buf = window_copy_get_selection(wme, &len);
	if (buf == NULL)
		return;

	if (options_get_number(global_options, "set-clipboard") != 0) {
		screen_write_start_pane(&ctx, wp, NULL);
		screen_write_setselection(&ctx, "", buf, len);
		screen_write_stop(&ctx);
		events_fire_pane("pane-set-clipboard", wp);
	}

	pb = paste_get_top(&bufname);
	if (pb != NULL) {
		bufdata = paste_buffer_data(pb, &bufsize);
		buf = xrealloc(buf, len + bufsize);
		memmove(buf + bufsize, buf, len);
		memcpy(buf, bufdata, bufsize);
		len += bufsize;
	}
	if (paste_set(buf, len, bufname, NULL) != 0)
		free(buf);
	free(bufname);
}

static void
window_copy_copy_line(struct window_mode_entry *wme, char **buf, size_t *off,
    u_int sy, u_int sx, u_int ex, int used_only)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	struct grid_cell		 gc;
	struct grid_line		*gl;
	struct utf8_data		 ud;
	u_int				 i, xx, wrapped = 0;
	const char			*s;

	if (sx > ex)
		return;

	/*
	 * Work out if the line was wrapped at the screen edge and all of it is
	 * on screen.
	 */
	gl = grid_get_line(gd, sy);
	if (gl->flags & GRID_LINE_WRAPPED && gl->cellsize <= gd->sx)
		wrapped = 1;

	/*
	 * Selections other than rectangles leave out the unstored gap a wide
	 * character which did not fit at the end of a wrapped row left behind.
	 */
	if (wrapped)
		xx = used_only ? gl->cellused : gl->cellsize;
	else
		xx = window_copy_find_length(wme, sy);
	if (ex > xx)
		ex = xx;
	if (sx > xx)
		sx = xx;

	if (sx < ex) {
		for (i = sx; i < ex; i++) {
			grid_get_cell(gd, i, sy, &gc);
			if (gc.flags & GRID_FLAG_PADDING)
				continue;
			if (gc.flags & GRID_FLAG_TAB)
				utf8_set(&ud, '\t');
			else
				utf8_copy(&ud, &gc.data);
			if (ud.size == 1 && (gc.attr & GRID_ATTR_CHARSET)) {
				s = tty_acs_get(NULL, ud.data[0]);
				if (s != NULL && strlen(s) <= sizeof ud.data) {
					ud.size = strlen(s);
					memcpy(ud.data, s, ud.size);
				}
			}

			*buf = xrealloc(*buf, (*off) + ud.size);
			memcpy(*buf + *off, ud.data, ud.size);
			*off += ud.size;
		}
	}

	/* Only add a newline if the line wasn't wrapped. */
	if (!wrapped || ex != xx) {
		*buf = xrealloc(*buf, (*off) + 1);
		(*buf)[(*off)++] = '\n';
	}
}

static void
window_copy_clear_selection(struct window_mode_entry *wme)
{
	struct window_copy_mode_data   *data = wme->data;
	u_int				px, py;

	screen_clear_selection(&data->screen);

	data->cursordrag = CURSORDRAG_NONE;
	data->lineflag = LINE_SEL_NONE;
	data->selflag = SEL_CHAR;
	data->selection_uses_cellused = 0;
	data->selection_uses_uri = 0;

	py = screen_hsize(data->backing) + data->cy - data->oy;
	px = window_copy_cursor_limit(wme, py, data->rectflag);
	if (data->cx > px)
		window_copy_update_cursor(wme, px, data->cy);
}

static int
window_copy_in_set(struct window_mode_entry *wme, u_int px, u_int py,
    const char *set)
{
	struct window_copy_mode_data	*data = wme->data;

	return (grid_in_set(data->backing->grid, px, py, set));
}

/*
 * A wrapped row is safe to cross only if all of it is visible at the current
 * grid width, matching window_copy_copy_line().
 */
static int
window_copy_unicode_is_wrapped(struct grid *gd, u_int py)
{
	struct grid_line	*gl;

	if (py >= gd->hsize + gd->sy)
		return (0);
	gl = grid_get_line(gd, py);
	return ((gl->flags & GRID_LINE_WRAPPED) && gl->cellsize <= gd->sx);
}

/*
 * Preserve explicitly stored trailing spaces on a wrapped row.  cellused is
 * the stored extent, unlike cellsize (allocation) or gd->sx (which can include
 * unstored one-column gap before a wide character wraps).  Hard rows retain
 * tmux's normal trimmed logical length.
 */
static u_int
window_copy_unicode_line_length(struct grid *gd, u_int py)
{
	struct grid_line	*gl;

	if (py >= gd->hsize + gd->sy)
		return (0);
	gl = grid_get_line(gd, py);
	if (window_copy_unicode_is_wrapped(gd, py))
		return (gl->cellused);
	return (grid_line_length(gd, py));
}

/* Move a coordinate on the padding half of a wide cell to its leading cell. */
static void
window_copy_unicode_normalize(struct grid *gd, u_int *px, u_int py)
{
	struct grid_cell	gc;
	u_int		len;

	if (py >= gd->hsize + gd->sy)
		return;
	len = window_copy_unicode_line_length(gd, py);
	if (*px >= len)
		return;

	grid_get_cell(gd, *px, py, &gc);
	while ((gc.flags & GRID_FLAG_PADDING) && *px > 0) {
		(*px)--;
		grid_get_cell(gd, *px, py, &gc);
	}
}

/* Classify every codepoint stored in one tmux grid cell. */
static enum window_copy_unicode_class
window_copy_unicode_classify(struct window_mode_entry *wme, u_int px,
    u_int py)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	struct grid_cell		 gc;
	size_t				 offset = 0;
	int				 has_space = 0, all_word = 1;

	if (py >= gd->hsize + gd->sy ||
	    px >= window_copy_unicode_line_length(gd, py))
		return (WINDOW_COPY_UNICODE_SPACE);
	window_copy_unicode_normalize(gd, &px, py);
	grid_get_cell(gd, px, py, &gc);
	if (gc.flags & GRID_FLAG_TAB)
		return (WINDOW_COPY_UNICODE_SPACE);
	if (gc.attr & GRID_ATTR_CHARSET)
		return (WINDOW_COPY_UNICODE_OTHER);
	if (gc.data.size == 1 && (*gc.data.data == '+' || *gc.data.data == '-') &&
	    window_copy_unicode_diff_sign(wme, px, py))
		return (WINDOW_COPY_UNICODE_SPACE);

	while (offset < gc.data.size) {
		utf8proc_int32_t	 cp;
		utf8proc_ssize_t	 used;
		utf8proc_category_t	 category;

		used = utf8proc_iterate(
		    (const utf8proc_uint8_t *)gc.data.data + offset,
		    gc.data.size - offset, &cp);
		if (used <= 0)
			return (WINDOW_COPY_UNICODE_OTHER);
		offset += used;
		category = utf8proc_category(cp);

		if ((cp >= 0x0009 && cp <= 0x000d) || cp == 0x0085 ||
		    category == UTF8PROC_CATEGORY_ZS ||
		    category == UTF8PROC_CATEGORY_ZL ||
		    category == UTF8PROC_CATEGORY_ZP) {
			has_space = 1;
			continue;
		}

		switch (category) {
		case UTF8PROC_CATEGORY_LU:
		case UTF8PROC_CATEGORY_LL:
		case UTF8PROC_CATEGORY_LT:
		case UTF8PROC_CATEGORY_LM:
		case UTF8PROC_CATEGORY_LO:
		case UTF8PROC_CATEGORY_MN:
		case UTF8PROC_CATEGORY_MC:
		case UTF8PROC_CATEGORY_ME:
		case UTF8PROC_CATEGORY_ND:
		case UTF8PROC_CATEGORY_NL:
		case UTF8PROC_CATEGORY_NO:
		case UTF8PROC_CATEGORY_PC:
			break;
		default:
			all_word = 0;
			break;
		}
	}
	/* Whitespace wins for a mixed cell, so token selection cannot cross it. */
	if (has_space)
		return (WINDOW_COPY_UNICODE_SPACE);
	if (offset != 0 && all_word)
		return (WINDOW_COPY_UNICODE_WORD);
	return (WINDOW_COPY_UNICODE_OTHER);
}

/* Return one ASCII codepoint from a cell, if it contains exactly one. */
static int
window_copy_unicode_uri_char(struct grid *gd, u_int px, u_int py, int *cpout)
{
	struct grid_cell	gc;
	utf8proc_int32_t	cp;
	utf8proc_ssize_t	used;

	if (py >= gd->hsize + gd->sy ||
	    px >= window_copy_unicode_line_length(gd, py))
		return (0);
	window_copy_unicode_normalize(gd, &px, py);
	grid_get_cell(gd, px, py, &gc);
	if (gc.flags & (GRID_FLAG_PADDING|GRID_FLAG_TAB) ||
	    gc.attr & GRID_ATTR_CHARSET)
		return (0);
	used = utf8proc_iterate((const utf8proc_uint8_t *)gc.data.data,
	    gc.data.size, &cp);
	if (used <= 0 || (size_t)used != gc.data.size || cp > 0x7f)
		return (0);
	*cpout = (int)cp;
	return (1);
}

/* URI-safe cell predicate. Non-ASCII letters and numbers are accepted. */
static int
window_copy_unicode_uri_cell(struct window_mode_entry *wme, u_int px,
	u_int py)
{
	struct window_copy_mode_data *data = wme->data;
	struct grid *gd = data->backing->grid;
	struct grid_cell gc;
	size_t offset = 0;
	int count = 0;

	if (window_copy_unicode_classify(wme, px, py) ==
	    WINDOW_COPY_UNICODE_SPACE)
		return (0);
	window_copy_unicode_normalize(gd, &px, py);
	grid_get_cell(gd, px, py, &gc);
	if (gc.flags & (GRID_FLAG_PADDING|GRID_FLAG_TAB) ||
	    gc.attr & GRID_ATTR_CHARSET)
		return (0);
	while (offset < gc.data.size) {
		utf8proc_int32_t cp;
		utf8proc_ssize_t used;
		utf8proc_category_t category;

		used = utf8proc_iterate(
		    (const utf8proc_uint8_t *)gc.data.data + offset,
		    gc.data.size - offset, &cp);
		if (used <= 0)
			return (0);
		offset += used;
		category = utf8proc_category(cp);
		if (cp < 0x80) {
			if (!(('a' <= cp && cp <= 'z') ||
			    ('A' <= cp && cp <= 'Z') ||
			    ('0' <= cp && cp <= '9') ||
			    strchr("<>:/?#[]@!$&'()*+,;=%._~-\\", cp) != NULL))
				return (0);
		} else if (category != UTF8PROC_CATEGORY_LU &&
		    category != UTF8PROC_CATEGORY_LL &&
		    category != UTF8PROC_CATEGORY_LT &&
		    category != UTF8PROC_CATEGORY_LM &&
		    category != UTF8PROC_CATEGORY_LO &&
		    category != UTF8PROC_CATEGORY_MN &&
		    category != UTF8PROC_CATEGORY_MC &&
		    category != UTF8PROC_CATEGORY_ME &&
		    category != UTF8PROC_CATEGORY_ND &&
		    category != UTF8PROC_CATEGORY_NL &&
		    category != UTF8PROC_CATEGORY_NO &&
		    category != UTF8PROC_CATEGORY_PC)
			return (0);
		count++;
	}
	return (count != 0);
}

/* Find the contiguous URI-safe run around hint.  The run may be embedded
 * inside punctuation or a citation wrapper; only the run itself is copied. */
static int
window_copy_unicode_uri_token(struct window_mode_entry *wme, u_int py,
	u_int hint, u_int *sx, u_int *ex, int *indent)
{
	struct window_copy_mode_data *data = wme->data;
	struct grid *gd = data->backing->grid;
	u_int len, x;

	len = window_copy_unicode_line_length(gd, py);
	if (len == 0)
		return (0);
	if (hint >= gd->sx) {
		x = len;
		while (x > 0 && window_copy_unicode_classify(wme, x - 1, py) ==
		    WINDOW_COPY_UNICODE_SPACE)
			x--;
		if (x == 0)
			return (0);
		hint = x - 1;
	} else {
		if (hint >= len)
			hint = len - 1;
		window_copy_unicode_normalize(gd, &hint, py);
		if (window_copy_unicode_classify(wme, hint, py) ==
		    WINDOW_COPY_UNICODE_SPACE) {
			if (hint != 0)
				return (0);
			while (hint < len &&
			    window_copy_unicode_classify(wme, hint, py) ==
			    WINDOW_COPY_UNICODE_SPACE)
				hint++;
			if (hint == len)
				return (0);
		}
	}
	/* A wrapper delimiter is allowed around a URI.  Search back to the
	 * nearest URI-safe cell when the supplied edge hint is punctuation. */
	if (!window_copy_unicode_uri_cell(wme, hint, py)) {
		x = hint;
		while (x > 0 && !window_copy_unicode_uri_cell(wme, x, py))
			x--;
		if (!window_copy_unicode_uri_cell(wme, x, py))
			return (0);
		hint = x;
	}
	x = hint;
	while (x > 0 && window_copy_unicode_uri_cell(wme, x - 1, py))
		x--;
	*sx = x;
	x = hint + 1;
	while (x < len && window_copy_unicode_uri_cell(wme, x, py))
		x++;
	*ex = x;
	if (indent != NULL)
		*indent = (int)*sx;
	return (1);
}

/* Return the single codepoint and display width of a cell, if it holds one. */
static int
window_copy_unicode_cell_cp(struct grid *gd, u_int px, u_int py, int *cpout,
	u_int *width)
{
	struct grid_cell	gc;
	utf8proc_int32_t	cp;
	utf8proc_ssize_t	used;

	if (py >= gd->hsize + gd->sy ||
	    px >= window_copy_unicode_line_length(gd, py))
		return (0);
	window_copy_unicode_normalize(gd, &px, py);
	grid_get_cell(gd, px, py, &gc);
	if (gc.flags & (GRID_FLAG_PADDING|GRID_FLAG_TAB))
		return (0);
	used = utf8proc_iterate((const utf8proc_uint8_t *)gc.data.data,
	    gc.data.size, &cp);
	if (used <= 0 || (size_t)used != gc.data.size)
		return (0);
	*cpout = (int)cp;
	if (width != NULL)
		*width = gc.data.width;
	return (1);
}

/*
 * A frame row starts with a box-drawing character: table rules and tool-output
 * frames are drawn to the full pane width, wider than the wrapped text.
 */
static int
window_copy_unicode_frame_row(struct window_mode_entry *wme, u_int py)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	struct grid_cell		 gc;
	u_int				 x, len;
	int				 cp;

	len = window_copy_unicode_line_length(gd, py);
	for (x = 0; x < len; x++) {
		if (window_copy_unicode_classify(wme, x, py) ==
		    WINDOW_COPY_UNICODE_SPACE)
			continue;
		grid_get_cell(gd, x, py, &gc);
		if (gc.attr & GRID_ATTR_CHARSET)
			return (1);
		return (window_copy_unicode_cell_cp(gd, x, py, &cp, NULL) &&
		    cp >= 0x2500 && cp <= 0x257f);
	}
	return (0);
}

/* Characters before which a line must not be broken (UAX #14 CL CP EX IS SY HY NS). */
static int
window_copy_unicode_no_break_before(int cp)
{
	if (cp < 0x80)
		return (cp != 0 && strchr("/.,:;!?)]}-%", cp) != NULL);
	switch (cp) {
	case 0x3001: case 0x3002: case 0xff0c: case 0xff0e: case 0xff1a:
	case 0xff1b: case 0xff01: case 0xff1f: case 0xff09: case 0x300d:
	case 0x300f: case 0x3011: case 0x3009: case 0x300b: case 0x3015:
	case 0xff5d: case 0x30fc: case 0x30fb:
		return (1);
	}
	return (0);
}

/* ASCII characters that do not end a word (UAX #14 AL and NU). */
static int
window_copy_unicode_word_char(int cp)
{
	return (cp < 0x80 && cp > ' ' && (isalnum(cp) ||
	    strchr("_=&#@+~*^|\\`$", cp) != NULL));
}

/*
 * Approximate the first unbreakable segment of the run from px on row py: the
 * first character, the rest of an ASCII word, and following characters that
 * must not start a line.  Shorter rather than longer when unsure.
 */
static u_int
window_copy_unicode_uri_segment(struct grid *gd, u_int px, u_int ex, u_int py)
{
	u_int	w, width;
	int	cp, word, sep = 0;

	if (!window_copy_unicode_cell_cp(gd, px, py, &cp, &w))
		return (1);
	word = window_copy_unicode_word_char(cp);
	width = w;
	for (px += w; px < ex; px += w) {
		if (!window_copy_unicode_cell_cp(gd, px, py, &cp, &w))
			break;
		if (window_copy_unicode_no_break_before(cp)) {
			/* Letters may follow . , : ; inside a word (file.txt). */
			sep = !(word && cp < 0x80 && strchr(".,:;", cp) != NULL);
			width += w;
			continue;
		}
		if (!word || sep || !window_copy_unicode_word_char(cp))
			break;
		width += w;
	}
	return (width);
}

/* A line may be broken after this cell without a space: '-', '/', or a wide cell. */
static int
window_copy_unicode_breaks_after(struct grid *gd, u_int px, u_int py)
{
	u_int	w;
	int	cp;

	if (!window_copy_unicode_cell_cp(gd, px, py, &cp, &w))
		return (0);
	return (w == 2 || cp == '-' || cp == '/');
}

/* The run on row py has a path or URI marker: '/', ':', or '.' before alnum. */
static int
window_copy_unicode_uri_path(struct grid *gd, u_int sx, u_int ex, u_int py)
{
	u_int	x;
	int	c, n;

	for (x = sx; x < ex; x++) {
		if (!window_copy_unicode_uri_char(gd, x, py, &c))
			continue;
		if (c == '/' || c == ':')
			return (1);
		if (c == '.' && window_copy_unicode_uri_char(gd, x + 1, py, &n) &&
		    isalnum(n))
			return (1);
	}
	return (0);
}

/* The run on row py has a letter or a number: a bar of punctuation is not a word. */
static int
window_copy_unicode_uri_word(struct grid *gd, u_int sx, u_int ex, u_int py)
{
	u_int	x;
	int	cp;

	for (x = sx; x < ex; x++) {
		if (window_copy_unicode_cell_cp(gd, x, py, &cp, NULL) &&
		    (cp >= 0x80 || isalnum(cp)))
			return (1);
	}
	return (0);
}

/* A run that ends in this cell is unfinished: '#', '=', '&', '-', '_', '%', '@'. */
static int
window_copy_unicode_uri_open(struct grid *gd, u_int px, u_int py)
{
	int	c;

	return (window_copy_unicode_cell_cp(gd, px, py, &c, NULL) &&
	    c > 0 && c < 0x80 && strchr("#=&-_%@", c) != NULL);
}

/*
 * The continuation run on row py shows that it goes on with a path or URI
 * rather than starting ordinary text: a separator or URI character, a file
 * extension, or digits mixed with letters.
 */
static int
window_copy_unicode_uri_evidence(struct grid *gd, u_int sx, u_int ex, u_int py)
{
	u_int	x;
	int	c, n, digit = 0, letter = 0;

	for (x = sx; x < ex; x++) {
		if (!window_copy_unicode_cell_cp(gd, x, py, &c, NULL))
			continue;
		if (c >= 0x80) {
			letter = 1;
			continue;
		}
		if (c != 0 && strchr("/\\_:=&?#%@", c) != NULL)
			return (1);
		if (c == '.' && window_copy_unicode_uri_char(gd, x + 1, py, &n) &&
		    isalnum(n))
			return (1);
		if (isdigit(c))
			digit = 1;
		else if (isalpha(c))
			letter = 1;
	}
	return (digit && letter);
}

/* The ASCII character in a cell, or -1 if it holds anything else. */
static int
window_copy_unicode_ascii(struct grid *gd, u_int px, u_int py)
{
	int	c;

	if (!window_copy_unicode_uri_char(gd, px, py, &c))
		return (-1);
	return (c);
}

/*
 * Row py starts a line of a diff whose sign column is s: a line number, a
 * space and a '+', '-' or ' ' sign, or a blank gutter and a '+' or '-' sign.
 * *numbered is set for the former.
 */
static int
window_copy_unicode_diff_row(struct grid *gd, u_int s, u_int py, int *sign,
    int *numbered)
{
	u_int	x;
	int	c;

	if (s < 2)
		return (0);
	*sign = window_copy_unicode_ascii(gd, s, py);
	if ((*sign != '+' && *sign != '-' && *sign != ' ') ||
	    window_copy_unicode_ascii(gd, s - 1, py) != ' ')
		return (0);
	for (x = s - 1; x > 0; x--) {
		c = window_copy_unicode_ascii(gd, x - 1, py);
		if (c < '0' || c > '9')
			break;
	}
	*numbered = (x != s - 1);
	if (!*numbered && *sign == ' ')
		return (0);
	while (x > 0 && window_copy_unicode_ascii(gd, x - 1, py) == ' ')
		x--;
	return (x == 0);
}

/*
 * A diff line drawn as "<number> <sign><text>" (Claude Code) repeats its '+'
 * or '-' sign in the same column on each row it wraps onto, below a blank
 * gutter.  Return whether the cell at px on row py is such a repeated sign:
 * going up through the rows of the same diff line must reach its numbered
 * row.
 */
static int
window_copy_unicode_diff_sign(struct window_mode_entry *wme, u_int px,
    u_int py)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	u_int				 x, y, n;
	int				 sign, upper, numbered;

	sign = window_copy_unicode_ascii(gd, px, py);
	if ((sign != '+' && sign != '-') || px < 2 ||
	    (py > 0 && window_copy_unicode_is_wrapped(gd, py - 1)))
		return (0);
	for (x = 0; x < px; x++) {
		if (window_copy_unicode_ascii(gd, x, py) != ' ')
			return (0);
	}
	y = py;
	for (n = 0; n < 64 && y > 0; n++) {
		y--;
		while (y > 0 && window_copy_unicode_is_wrapped(gd, y - 1))
			y--;
		if (!window_copy_unicode_diff_row(gd, px, y, &upper,
		    &numbered) || upper != sign)
			return (0);
		if (numbered)
			return (1);
	}
	return (0);
}

/* Return the column of the repeated diff sign that starts row py, if any. */
static int
window_copy_unicode_diff_gutter(struct window_mode_entry *wme, u_int py,
    u_int *s)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	u_int				 x = 0;

	while (window_copy_unicode_ascii(gd, x, py) == ' ')
		x++;
	if (!window_copy_unicode_diff_sign(wme, x, py))
		return (0);
	*s = x;
	return (1);
}

/*
 * The last row of the logical line ending on row py which is not blank: a
 * renderer may pad a line past the pane width, which leaves only spaces on the
 * rows tmux wraps it onto.
 */
static u_int
window_copy_unicode_content_row(struct grid *gd, u_int py)
{
	while (py > 0 && window_copy_unicode_is_wrapped(gd, py - 1) &&
	    grid_line_length(gd, py) == 0)
		py--;
	return (py);
}

/*
 * The width of the logical line which ends on row py, up to its last cell
 * which is not a space.
 */
static u_int
window_copy_unicode_logical_width(struct grid *gd, u_int py)
{
	u_int	w;

	py = window_copy_unicode_content_row(gd, py);
	w = grid_line_length(gd, py);
	while (py > 0 && window_copy_unicode_is_wrapped(gd, py - 1)) {
		py--;
		w += window_copy_unicode_line_length(gd, py);
	}
	return (w);
}

/* The width a diff was wrapped at: its widest line near row py. */
static u_int
window_copy_unicode_diff_width(struct window_mode_entry *wme, u_int s,
    u_int py)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	u_int	y, z, last, first, end, w, width = 0;
	u_int	total = gd->hsize + gd->sy;
	int	sign, numbered;

	first = (py > 16) ? py - 16 : 0;
	end = (py + 17 < total) ? py + 17 : total;
	for (y = first; y < end; y++) {
		if (y > 0 && window_copy_unicode_is_wrapped(gd, y - 1))
			continue;
		/* Rows a context line was cut onto start below its text. */
		if (!window_copy_unicode_diff_row(gd, s, y, &sign, &numbered) &&
		    (z = window_copy_unicode_indent(wme, y)) != s + 1 &&
		    z != s + 2)
			continue;
		last = y;
		while (last + 1 < total &&
		    window_copy_unicode_is_wrapped(gd, last))
			last++;
		w = window_copy_unicode_logical_width(gd, last);
		if (w > width)
			width = w;
	}
	return (width);
}

/*
 * Compare the hyperlinks (OSC 8) of two cells: 1 if both carry the same link
 * (the same URI, and the same id if both have one), -1 if only one carries a
 * link or the links differ, 0 if neither carries one.
 */
static int
window_copy_unicode_link_cmp(struct window_mode_entry *wme, u_int x1,
    u_int y1, u_int x2, u_int y2)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	struct hyperlinks		*hl = data->screen.hyperlinks;
	struct grid_cell		 gc1, gc2;
	const char			*u1, *u2, *i1, *i2, *e1, *e2;

	window_copy_unicode_normalize(gd, &x1, y1);
	window_copy_unicode_normalize(gd, &x2, y2);
	grid_get_cell(gd, x1, y1, &gc1);
	grid_get_cell(gd, x2, y2, &gc2);
	if (gc1.link == gc2.link)
		return (gc1.link != 0);
	if (gc1.link == 0 || gc2.link == 0 || hl == NULL ||
	    !hyperlinks_get(hl, gc1.link, &u1, &i1, &e1) ||
	    !hyperlinks_get(hl, gc2.link, &u2, &i2, &e2) ||
	    strcmp(u1, u2) != 0 ||
	    (*i1 != '\0' && *i2 != '\0' && strcmp(i1, i2) != 0))
		return (-1);
	return (1);
}

/*
 * The linked text on both sides of the boundary between [sx,ex) on row py and
 * [nsx,nex) on row ny, up to 16 cells each, appears in the URI of the link:
 * the link shows its URI, which cannot have a space there.
 */
static int
window_copy_unicode_link_text(struct window_mode_entry *wme, u_int sx,
    u_int ex, u_int py, u_int nsx, u_int nex, u_int ny)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	struct hyperlinks		*hl = data->screen.hyperlinks;
	struct grid_cell		 gc;
	const char			*uri, *iid, *eid;
	char				 buf[1024];
	size_t				 off = 0;
	u_int				 x, y, first, end, link, n;
	int				 side;

	grid_get_cell(gd, nsx, ny, &gc);
	if (hl == NULL || gc.link == 0 ||
	    !hyperlinks_get(hl, gc.link, &uri, &iid, &eid))
		return (0);
	for (side = 0; side < 2; side++) {
		if (side == 0) {
			y = py;
			x = ex - 1;
			window_copy_unicode_normalize(gd, &x, y);
			grid_get_cell(gd, x, y, &gc);
			link = gc.link;
			for (first = ex, n = 0; first > sx && n < 16; first--) {
				grid_get_cell(gd, first - 1, y, &gc);
				if (gc.flags & GRID_FLAG_PADDING)
					continue;
				if (gc.link != link)
					break;
				n++;
			}
			end = ex;
		} else {
			y = ny;
			link = gc.link;
			first = nsx;
			for (end = nsx, n = 0; end < nex && n < 16; end++) {
				grid_get_cell(gd, end, y, &gc);
				if (gc.flags & GRID_FLAG_PADDING)
					continue;
				if (gc.link != link)
					break;
				n++;
			}
		}
		for (x = first; x < end; x++) {
			grid_get_cell(gd, x, y, &gc);
			if (gc.flags & GRID_FLAG_PADDING)
				continue;
			if (off + gc.data.size >= sizeof buf)
				return (0);
			memcpy(buf + off, gc.data.data, gc.data.size);
			off += gc.data.size;
		}
		if (side == 0)
			grid_get_cell(gd, nsx, ny, &gc);
	}
	buf[off] = '\0';
	return (off != 0 && strstr(uri, buf) != NULL);
}

/*
 * Compare the styles of two cells: 1 if they are the same and not the
 * default, 0 if both are the default, -1 if they differ.
 */
static int
window_copy_unicode_style_cmp(struct grid *gd, u_int x1, u_int y1, u_int x2,
    u_int y2)
{
	struct grid_cell	gc1, gc2;
	int			a1, a2;

	window_copy_unicode_normalize(gd, &x1, y1);
	window_copy_unicode_normalize(gd, &x2, y2);
	grid_get_cell(gd, x1, y1, &gc1);
	grid_get_cell(gd, x2, y2, &gc2);
	a1 = gc1.attr & ~GRID_ATTR_CHARSET;
	a2 = gc2.attr & ~GRID_ATTR_CHARSET;
	if (gc1.fg != gc2.fg || gc1.bg != gc2.bg || gc1.us != gc2.us || a1 != a2)
		return (-1);
	return (gc1.fg != 8 || gc1.bg != 8 || a1 != 0);
}

/* All cells of the run [sx,ex) on row py are drawn in one style. */
static int
window_copy_unicode_uniform(struct grid *gd, u_int sx, u_int ex, u_int py)
{
	u_int	x;

	for (x = sx + 1; x < ex; x++) {
		if (window_copy_unicode_style_cmp(gd, sx, py, x, py) < 0)
			return (0);
	}
	return (1);
}

/*
 * The runs at a boundary are set off from the text next to them on their own
 * rows by their style: the cell before [sx,ex) on row py, or the cell after
 * [nsx,nex) on row ny, is drawn differently (inline code within prose).
 */
static int
window_copy_unicode_span(struct grid *gd, u_int sx, u_int ex, u_int py,
    u_int nsx, u_int nex, u_int ny)
{
	if (sx > 0 &&
	    window_copy_unicode_style_cmp(gd, sx - 1, py, ex - 1, py) < 0)
		return (1);
	return (nex < window_copy_unicode_line_length(gd, ny) &&
	    window_copy_unicode_style_cmp(gd, nex, ny, nsx, ny) < 0);
}

/*
 * Estimate the width at which the text around row py was rendered: the longest
 * hard row nearby.  Programs that wrap their own output (Claude Code, Codex)
 * fill a row completely only when they split an over-long word, and tmux keeps
 * such hard rows at the width of the moment even after the pane is resized.
 * Soft-wrapped rows and the rows that end them reflect tmux's own width and are
 * ignored, as are frame rows (Codex draws table rules and tool-output frames one
 * column wider than its wrapped text).
 */
static u_int
window_copy_unicode_render_width(struct window_mode_entry *wme, u_int py)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	u_int	y, first, end, len, width = 0, total = gd->hsize + gd->sy;

	first = (py > 16) ? py - 16 : 0;
	end = (py + 17 < total) ? py + 17 : total;
	for (y = first; y < end; y++) {
		if (window_copy_unicode_is_wrapped(gd, y) ||
		    (y > 0 && window_copy_unicode_is_wrapped(gd, y - 1)) ||
		    window_copy_unicode_frame_row(wme, y))
			continue;
		len = window_copy_unicode_line_length(gd, y);
		if (len > width)
			width = len;
	}
	return (width);
}

/*
 * Programs such as Codex and Claude Code wrap paragraphs at the render width
 * themselves and continue them on hard rows indented to the paragraph's text.
 * The helpers below recognise such a continuation, so a copy can join it.
 */
enum window_copy_unicode_lead {
	WINDOW_COPY_UNICODE_LEAD_BLANK,
	WINDOW_COPY_UNICODE_LEAD_PLAIN,
	WINDOW_COPY_UNICODE_LEAD_PROSE,
	WINDOW_COPY_UNICODE_LEAD_HEADER,
	WINDOW_COPY_UNICODE_LEAD_TOOL,
	WINDOW_COPY_UNICODE_LEAD_FRAME
};

/* First non-space column of row py; the row length when it is blank. */
static u_int
window_copy_unicode_indent(struct window_mode_entry *wme, u_int py)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	u_int				 x, len;

	len = window_copy_unicode_line_length(gd, py);
	for (x = 0; x < len; x++) {
		if (window_copy_unicode_classify(wme, x, py) !=
		    WINDOW_COPY_UNICODE_SPACE)
			break;
	}
	return (x);
}

/* First row of the logical line containing row py. */
static u_int
window_copy_unicode_line_start(struct grid *gd, u_int py)
{
	while (py > 0 && window_copy_unicode_is_wrapped(gd, py - 1))
		py--;
	return (py);
}

/* Tool-output markers: Codex draws └ ├ │, Claude Code ⎿. */
static int
window_copy_unicode_tool_mark(int cp)
{
	return (cp == 0x2514 || cp == 0x251c || cp == 0x2502 || cp == 0x23bf);
}

/*
 * A marker at px on row py: one to three non-space cells, at most three
 * columns wide and without letters ("•", "1.", "└"), then one to three
 * spaces and text.  *ts is set to the column of the text, *first to the
 * marker's first character.
 */
static int
window_copy_unicode_marker(struct window_mode_entry *wme, u_int px, u_int py,
    u_int *ts, int *first)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	utf8proc_category_t		 category;
	u_int				 x = px, w, end, len;
	int				 cp;

	len = window_copy_unicode_line_length(gd, py);
	while (x < len && window_copy_unicode_classify(wme, x, py) !=
	    WINDOW_COPY_UNICODE_SPACE) {
		if (!window_copy_unicode_cell_cp(gd, x, py, &cp, &w))
			return (0);
		category = utf8proc_category(cp);
		if (category >= UTF8PROC_CATEGORY_LU &&
		    category <= UTF8PROC_CATEGORY_LO)
			return (0);
		if (x == px)
			*first = cp;
		x += w;
		if (x - px > 3)
			return (0);
	}
	end = x;
	while (x < len && window_copy_unicode_classify(wme, x, py) ==
	    WINDOW_COPY_UNICODE_SPACE)
		x++;
	if (end == px || x == end || x - end > 3 || x >= len)
		return (0);
	*ts = x;
	return (1);
}

/* A new list item starts at px on row py: "- ", "•", "1. ", "2) " and so on. */
static int
window_copy_unicode_list_item(struct window_mode_entry *wme, u_int px,
    u_int py)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	u_int				 x = px, w;
	int				 cp;

	if (!window_copy_unicode_cell_cp(gd, x, py, &cp, &w))
		return (0);
	if (cp >= '0' && cp <= '9') {
		while (x - px < 3 &&
		    isdigit(window_copy_unicode_ascii(gd, x, py)))
			x++;
		cp = window_copy_unicode_ascii(gd, x, py);
		if (cp != '.' && cp != ')')
			return (0);
		w = 1;
	} else if (cp != '-' && cp != '*' && cp != '+' && cp != '>' &&
	    cp != 0x2022 && cp != 0x25cf && cp != 0x23fa && cp != 0x25e6 &&
	    cp != 0x25aa && cp != 0x203a)
		return (0);
	return (window_copy_unicode_classify(wme, x + w, py) ==
	    WINDOW_COPY_UNICODE_SPACE && x + w <
	    window_copy_unicode_line_length(gd, py));
}

/* Row py has a number at px: digits, then neither a letter nor a digit. */
static int
window_copy_unicode_numbered(struct grid *gd, u_int px, u_int py)
{
	u_int	 x = px;

	while (isdigit(window_copy_unicode_ascii(gd, x, py)))
		x++;
	return (x != px && x < window_copy_unicode_line_length(gd, py) &&
	    !isalnum(window_copy_unicode_ascii(gd, x, py)));
}

/*
 * Whether row py2 holds from column px2 a numbered line (as from grep -n) with
 * a number no smaller than the one row py1 holds from column px1.
 */
static int
window_copy_unicode_numbered_after(struct grid *gd, u_int px1, u_int py1,
    u_int px2, u_int py2)
{
	u_int	n1 = 0, n2 = 0, x;

	if (!window_copy_unicode_numbered(gd, px1, py1) ||
	    !window_copy_unicode_numbered(gd, px2, py2))
		return (0);
	for (x = px1; x < px1 + 9 &&
	    isdigit(window_copy_unicode_ascii(gd, x, py1)); x++)
		n1 = n1 * 10 + window_copy_unicode_ascii(gd, x, py1) - '0';
	for (x = px2; x < px2 + 9 &&
	    isdigit(window_copy_unicode_ascii(gd, x, py2)); x++)
		n2 = n2 * 10 + window_copy_unicode_ascii(gd, x, py2) - '0';
	return (n2 >= n1);
}

/*
 * Whether row py holds from column px a line which grep -n printed for one of
 * several files: a file name with a dot or slash, then a colon or hyphen, the
 * line number and another ("input.c:1358:").
 */
static int
window_copy_unicode_grep_named(struct grid *gd, u_int px, u_int py)
{
	u_int	x;
	int	c, file = 0;

	for (x = px; x < px + 128; x++) {
		c = window_copy_unicode_ascii(gd, x, py);
		if ((c == ':' || c == '-') && x != px &&
		    isdigit(window_copy_unicode_ascii(gd, x + 1, py)))
			break;
		if (c == '.' || c == '/')
			file = 1;
		else if (c < 0 || (!isalnum(c) && c != '_' && c != '-' &&
		    c != '+'))
			return (0);
	}
	if (!file || x == px + 128)
		return (0);
	for (x++; isdigit(window_copy_unicode_ascii(gd, x, py)); x++)
		/* nothing */;
	c = window_copy_unicode_ascii(gd, x, py);
	return (c == ':' || c == '-');
}

/*
 * Classify the logical line starting at row py by how it begins.  *ind is set
 * to its indent and *ts to the column its text starts at, which continuation
 * rows are indented to.
 */
static enum window_copy_unicode_lead
window_copy_unicode_lead(struct window_mode_entry *wme, u_int py, u_int *ind,
    u_int *ts)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	struct grid_cell		 gc;
	u_int				 x, w, hx, len;
	int				 cp, c, first = 0;

	len = window_copy_unicode_line_length(gd, py);
	*ind = *ts = x = window_copy_unicode_indent(wme, py);
	if (x >= len)
		return (WINDOW_COPY_UNICODE_LEAD_BLANK);
	grid_get_cell(gd, x, py, &gc);
	if (gc.attr & GRID_ATTR_CHARSET)
		return (WINDOW_COPY_UNICODE_LEAD_FRAME);
	if (!window_copy_unicode_cell_cp(gd, x, py, &cp, &w))
		return (WINDOW_COPY_UNICODE_LEAD_PLAIN);
	if (cp >= 0x2500 && cp <= 0x257f && !window_copy_unicode_tool_mark(cp))
		return (WINDOW_COPY_UNICODE_LEAD_FRAME);

	/* Tool output, however much its own text is indented after the mark. */
	if (window_copy_unicode_tool_mark(cp) && (x + w >= len ||
	    window_copy_unicode_classify(wme, x + w, py) ==
	    WINDOW_COPY_UNICODE_SPACE)) {
		for (*ts = x + w; *ts < len; (*ts)++) {
			if (window_copy_unicode_classify(wme, *ts, py) !=
			    WINDOW_COPY_UNICODE_SPACE)
				break;
		}
		return (WINDOW_COPY_UNICODE_LEAD_TOOL);
	}

	/* A Claude Code tool call "● Name(command"; its bullet may be blank. */
	hx = 0;
	if (x == 0 && (cp == 0x25cf || cp == 0x23fa) &&
	    window_copy_unicode_ascii(gd, w, py) == ' ')
		hx = w + 1;
	else if (x == 2)
		hx = 2;
	if (hx != 0 && isupper(window_copy_unicode_ascii(gd, hx, py))) {
		while (isalpha(c = window_copy_unicode_ascii(gd, ++hx, py)))
			/* nothing */;
		if (c == '(') {
			*ts = hx;
			return (WINDOW_COPY_UNICODE_LEAD_HEADER);
		}
	}

	if (window_copy_unicode_marker(wme, *ind, py, ts, &first)) {
		if (window_copy_unicode_tool_mark(first))
			return (WINDOW_COPY_UNICODE_LEAD_TOOL);
		return (WINDOW_COPY_UNICODE_LEAD_PROSE);
	}
	*ts = *ind;
	return (WINDOW_COPY_UNICODE_LEAD_PLAIN);
}

/*
 * The mark (└ ├ │ ⎿) of the tool output which the line starting on row py is
 * part of, or 0: it and the lines above it up to a line which starts with such
 * a mark are blank or indented at least four columns.
 */
static int
window_copy_unicode_in_tool(struct window_mode_entry *wme, u_int py)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	enum window_copy_unicode_lead	 lead;
	u_int				 y = py, k, ind, ts;
	int				 cp;

	for (k = 0; k < 64; k++) {
		lead = window_copy_unicode_lead(wme, y, &ind, &ts);
		if (lead == WINDOW_COPY_UNICODE_LEAD_TOOL &&
		    window_copy_unicode_cell_cp(gd, ind, y, &cp, NULL))
			return (cp);
		if (lead != WINDOW_COPY_UNICODE_LEAD_BLANK && ind < 4)
			return (0);
		if (y == 0)
			return (0);
		y = window_copy_unicode_line_start(gd, y - 1);
	}
	return (0);
}

/*
 * The marker which opens a message of Claude Code or Codex on row py, or 0: a
 * narrow symbol other than ASCII in the first column, then a space ("●", "•",
 * "›", "✻"; Claude Code's messages start with "●" or "⏺", Codex's with "•" or
 * "›").
 */
static int
window_copy_unicode_message(struct grid *gd, u_int py)
{
	u_int	w;
	int	cp, c;

	if (!window_copy_unicode_cell_cp(gd, 0, py, &cp, &w) || cp < 0x80 ||
	    w != 1 || window_copy_unicode_ascii(gd, 1, py) != ' ')
		return (0);
	c = utf8proc_category(cp);
	if (c >= UTF8PROC_CATEGORY_LU && c <= UTF8PROC_CATEGORY_NO)
		return (0);
	return (cp);
}

/*
 * Whether row py opens a message, or a tool call whose bullet was blank (it
 * blinks while the tool runs), or is a rule from the first column: the border
 * of a prompt box, which separates what was drawn at different times.
 */
static int
window_copy_unicode_opens(struct window_mode_entry *wme, u_int py)
{
	struct window_copy_mode_data	*data = wme->data;
	u_int				 ind, ts;
	int				 cp;

	if (window_copy_unicode_message(data->backing->grid, py) != 0)
		return (1);
	if (window_copy_unicode_cell_cp(data->backing->grid, 0, py, &cp, NULL) &&
	    cp == 0x2500)
		return (1);
	return (window_copy_unicode_lead(wme, py, &ind, &ts) ==
	    WINDOW_COPY_UNICODE_LEAD_HEADER);
}

/*
 * The marker of the message row py belongs to: the nearest row above it with
 * text in the first column, if that opens a message.
 */
static int
window_copy_unicode_renderer(struct window_mode_entry *wme, u_int py)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	u_int				 k;

	for (k = 0; k < 512; k++) {
		py = window_copy_unicode_line_start(gd, py);
		if (window_copy_unicode_classify(wme, 0, py) !=
		    WINDOW_COPY_UNICODE_SPACE)
			return (window_copy_unicode_message(gd, py));
		if (py == 0)
			break;
		py--;
	}
	return (0);
}

/*
 * Where the logical line ending on row py has a run of narrow characters other
 * than spaces longer than limit columns, such as a URI which did not fit in a
 * row and was not broken: one more than the width of the line before the run,
 * or 0 if there is none.
 */
static u_int
window_copy_unicode_overflow(struct window_mode_entry *wme, u_int py,
    u_int limit)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	u_int				 y, px, len, w, col = 0, start = 0, run = 0;
	int				 cp;

	for (y = window_copy_unicode_line_start(gd, py); y <= py; y++) {
		len = window_copy_unicode_line_length(gd, y);
		for (px = 0; px < len; px += w) {
			if (!window_copy_unicode_cell_cp(gd, px, y, &cp, &w) ||
			    w != 1 || window_copy_unicode_classify(wme, px, y) ==
			    WINDOW_COPY_UNICODE_SPACE) {
				if (w == 0 || w > 2)
					w = 1;
				run = 0;
			} else if (run++ == 0)
				start = col;
			if (run > limit)
				return (start + 1);
			col += w;
		}
	}
	return (0);
}

/*
 * The width of the logical line ending on row py without its last word, if a
 * long run of spaces sets that short word apart past the width of the pane: a
 * renderer padded the line for a wider pane and drew the word after the
 * padding.  0 if there is no such word.
 */
static u_int
window_copy_unicode_stray(struct window_mode_entry *wme, u_int py)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	u_int				 px, w, tail = 0, run = 0, lw;
	int				 cp;

	lw = window_copy_unicode_logical_width(gd, py);
	py = window_copy_unicode_content_row(gd, py);
	if ((px = grid_line_length(gd, py)) == 0)
		return (0);
	px--;
	while (window_copy_unicode_classify(wme, px, py) !=
	    WINDOW_COPY_UNICODE_SPACE) {
		if (!window_copy_unicode_cell_cp(gd, px, py, &cp, &w))
			w = 1;
		tail += w;
		if (tail > 16 || !window_copy_unicode_previous(gd, &px, &py))
			return (0);
	}
	while (window_copy_unicode_classify(wme, px, py) ==
	    WINDOW_COPY_UNICODE_SPACE) {
		run++;
		if (!window_copy_unicode_previous(gd, &px, &py))
			return (0);
	}
	if (run < 16 || lw < tail + gd->sx)
		return (0);
	return (lw - tail - run);
}

/*
 * Whether hard row py is part of a command Claude Code shows below ⎿ ("$ ls")
 * in a group of tool calls.
 */
static int
window_copy_unicode_command_row(struct window_mode_entry *wme, u_int py)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	enum window_copy_unicode_lead	 lead;
	u_int				 k, y, ind, ts;
	int				 cp;

	y = window_copy_unicode_line_start(gd, py);
	for (k = 0; k < 8; k++) {
		lead = window_copy_unicode_lead(wme, y, &ind, &ts);
		if (lead == WINDOW_COPY_UNICODE_LEAD_TOOL)
			return (window_copy_unicode_cell_cp(gd, ind, y, &cp,
			    NULL) && cp == 0x23bf &&
			    window_copy_unicode_cell_cp(gd, ts, y, &cp, NULL) &&
			    cp == '$' && window_copy_unicode_classify(wme, ts + 1,
			    y) == WINDOW_COPY_UNICODE_SPACE);
		if (lead == WINDOW_COPY_UNICODE_LEAD_BLANK || ind < 5 || y == 0)
			return (0);
		y = window_copy_unicode_line_start(gd, y - 1);
	}
	return (0);
}

/*
 * The width text near row py was wrapped at: the widest hard logical line
 * within 16 rows and inside the same message, leaving out frames.  Logical
 * lines matter because tmux soft-wraps rows rendered for a wider pane.  A line
 * with a word longer than a row, such as a URI that was not broken, counts
 * only up to that word, except in a tool header ("● Bash(") and in
 * Claude Code's tool output, where it cuts such words.  A word drawn after
 * padding past the pane width counts not at all.  It cuts tool output (below
 * ⎿) five columns short of its width: those lines are left out and *tool is
 * set to the widest of them.  *tight, if not NULL, is set to 2 when a line is
 * wider than the pane, else to 1 when a row is likely to reach the width: a
 * truncation note, a row of output holding one long word which goes on, or a
 * tool header of two rows.
 */
static u_int
window_copy_unicode_prose_width(struct window_mode_entry *wme, u_int py,
    u_int *tool, int *tight)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	enum window_copy_unicode_lead	 lead = WINDOW_COPY_UNICODE_LEAD_BLANK;
	u_int				 y, lo, hi, ind = 0, ts, w, run;
	u_int				 width = 0, total = gd->hsize + gd->sy;
	u_int				 hrows = 0, x;
	int				 mark, cp, header = 0, cut = 0;
	int				 note = 0, wide = 0, command = 0;
	int				 skip;

	/* Commands shown below ⎿ count only for themselves. */
	skip = !window_copy_unicode_command_row(wme, py);

	lo = window_copy_unicode_line_start(gd, py);
	while (!window_copy_unicode_opens(wme, lo) && lo > 0 && py - lo < 16)
		lo = window_copy_unicode_line_start(gd, lo - 1);
	for (hi = py + 1; hi < total && hi - py <= 16; hi++) {
		if (!window_copy_unicode_is_wrapped(gd, hi - 1) &&
		    window_copy_unicode_opens(wme, hi))
			break;
	}

	*tool = 0;
	mark = window_copy_unicode_in_tool(wme, lo);
	for (y = lo; y < hi; y++) {
		if (y == lo || !window_copy_unicode_is_wrapped(gd, y - 1)) {
			lead = window_copy_unicode_lead(wme, y, &ind, &ts);
			if (y == lo)
				header = (lead == WINDOW_COPY_UNICODE_LEAD_HEADER);
			if (lead == WINDOW_COPY_UNICODE_LEAD_TOOL &&
			    window_copy_unicode_cell_cp(gd, ind, y, &cp, NULL)) {
				mark = cp;
				header = 0;
				/* A command shown below ⎿ ("$ ls") is wrapped. */
				command = (cp == 0x23bf &&
				    window_copy_unicode_cell_cp(gd, ts, y, &cp,
				    NULL) && cp == '$' &&
				    window_copy_unicode_classify(wme, ts + 1, y) ==
				    WINDOW_COPY_UNICODE_SPACE);
			} else if (lead != WINDOW_COPY_UNICODE_LEAD_BLANK &&
			    ind < 4) {
				mark = 0;
				command = 0;
				if (y != lo)
					header = 0;
			}
		}
		if (window_copy_unicode_is_wrapped(gd, y) ||
		    lead == WINDOW_COPY_UNICODE_LEAD_FRAME ||
		    lead == WINDOW_COPY_UNICODE_LEAD_BLANK || (command && skip))
			continue;
		w = window_copy_unicode_logical_width(gd, y);
		if (w > gd->sx && (run = window_copy_unicode_stray(wme, y)) != 0)
			w = run;
		if (header)
			hrows++;
		if (ind == 5 && window_copy_unicode_cell_cp(gd, 5, y, &cp,
		    NULL) && cp == 0x2026 &&
		    window_copy_unicode_ascii(gd, 7, y) == '+')
			note = 1;
		else if (w > gd->sx)
			wide = 1;
		else if (mark == 0x23bf && y + 1 < total && (x = (lead ==
		    WINDOW_COPY_UNICODE_LEAD_TOOL) ? ts : ind) + 20 <= w &&
		    window_copy_unicode_word_width(wme, x, y, 1, w) == w - x &&
		    window_copy_unicode_indent(wme, y + 1) == 5 &&
		    window_copy_unicode_cell_cp(gd, 5, y + 1, &cp, NULL) &&
		    cp != 0x2026)
			cut = 1;
		if (!header && mark != 0x23bf && ind < gd->sx &&
		    (run = window_copy_unicode_overflow(wme, y,
		    gd->sx - ind)) != 0 && run - 1 < w)
			w = run - 1;
		if (mark == 0x23bf) {
			if (w > *tool)
				*tool = w;
		} else if (w > width)
			width = w;
	}
	if (tight != NULL)
		*tight = wide ? 2 : (cut || note || hrows > 1);
	return (width);
}

/*
 * Width of the space-delimited word starting (forward) or ending (backward)
 * at px on row py, across soft wraps, counting at most limit columns.
 */
static u_int
window_copy_unicode_word_width(struct window_mode_entry *wme, u_int px,
    u_int py, int forward, u_int limit)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	u_int				 width = 0, w;
	int				 cp;

	window_copy_unicode_normalize(gd, &px, py);
	while (width <= limit) {
		if (window_copy_unicode_classify(wme, px, py) ==
		    WINDOW_COPY_UNICODE_SPACE)
			break;
		if (!window_copy_unicode_cell_cp(gd, px, py, &cp, &w))
			w = 1;
		width += w;
		if (forward ? !window_copy_unicode_next(gd, &px, &py) :
		    !window_copy_unicode_previous(gd, &px, &py))
			break;
	}
	return (width);
}

/*
 * Row py + 1, indented to column x, continues a diff line that Claude Code
 * wrapped at the diff's width: after a repeated '+' or '-' sign, or below the
 * blank sign of a context line ("  12  text": a number, a space and a blank
 * sign), each continuation indented past it.  *s is set to the sign column.
 */
static int
window_copy_unicode_diff_continued(struct window_mode_entry *wme, u_int py,
    u_int x, u_int *s)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	u_int				 y = py, k, z, least = x;

	if (window_copy_unicode_diff_gutter(wme, py + 1, s))
		return (1);
	for (k = 0; k < 256; k++) {
		y = window_copy_unicode_line_start(gd, y);
		z = window_copy_unicode_indent(wme, y);
		if (z + 3 <= least &&
		    isdigit(window_copy_unicode_ascii(gd, z, y))) {
			while (isdigit(window_copy_unicode_ascii(gd, z, y)))
				z++;
			if (window_copy_unicode_ascii(gd, z, y) != ' ' ||
			    window_copy_unicode_ascii(gd, z + 1, y) != ' ' ||
			    least <= z + 1)
				return (0);
			*s = z + 1;
			return (1);
		}
		if (z < 3 || y == 0)
			return (0);
		if (z < least)
			least = z;
		y--;
	}
	return (0);
}

/*
 * Row py starts a line of a numbered listing whose text starts at column t
 * (Claude Code's file previews): spaces, a line number which ends at column
 * t - 2, and a space or the end of the row.
 */
static int
window_copy_unicode_listing_row(struct grid *gd, u_int t, u_int py)
{
	u_int	 x;

	if (t < 2 || !isdigit(window_copy_unicode_ascii(gd, t - 2, py)) ||
	    window_copy_unicode_ascii(gd, t - 1, py) != ' ')
		return (0);
	for (x = t - 2; x > 0; x--) {
		if (!isdigit(window_copy_unicode_ascii(gd, x - 1, py)))
			break;
	}
	while (x > 0 && window_copy_unicode_ascii(gd, x - 1, py) == ' ')
		x--;
	return (x == 0);
}

/*
 * Row py continues a line of a numbered listing whose text starts at column
 * t: it is indented to the text, or one column more where the cut fell
 * before a space, and so is each row up to the line's numbered row.
 */
static int
window_copy_unicode_listing_more(struct window_mode_entry *wme, u_int t,
    u_int py)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	u_int				 y = py, x, k;

	for (k = 0; k < 64 && y > 0; k++) {
		x = window_copy_unicode_indent(wme, y);
		if (x != t && x != t + 1)
			return (0);
		y = window_copy_unicode_line_start(gd, y - 1);
		if (window_copy_unicode_listing_row(gd, t, y))
			return (1);
	}
	return (0);
}

/*
 * The width a numbered listing was cut at: its widest line near row py, or 0
 * unless there are at least two numbered lines.
 */
static u_int
window_copy_unicode_listing_width(struct window_mode_entry *wme, u_int t,
    u_int py)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	u_int				 y, last, first, end, w, total;
	u_int				 width = 0, n = 0;

	total = gd->hsize + gd->sy;
	first = (py > 16) ? py - 16 : 0;
	end = (py + 17 < total) ? py + 17 : total;
	for (y = first; y < end; y++) {
		if (y > 0 && window_copy_unicode_is_wrapped(gd, y - 1))
			continue;
		if (window_copy_unicode_listing_row(gd, t, y))
			n++;
		else if (!window_copy_unicode_listing_more(wme, t, y))
			continue;
		last = y;
		while (last + 1 < total &&
		    window_copy_unicode_is_wrapped(gd, last))
			last++;
		w = window_copy_unicode_logical_width(gd, last);
		if (w > width)
			width = w;
	}
	return (n < 2 ? 0 : width);
}

/* Characters after which a line must not be broken (UAX #14 OP, wide forms). */
static int
window_copy_unicode_no_break_after(int cp)
{
	switch (cp) {
	case 0xff08: case 0x300c: case 0x300e: case 0x3010: case 0x3008:
	case 0x300a: case 0x3014: case 0xff3b: case 0xff5b:
		return (1);
	}
	return (0);
}

/*
 * The wide character at column x on row py may have been moved there with the
 * next one because a line must not break between them (kinsoku): it opens a
 * bracket, or the next character must not start a line.
 */
static int
window_copy_unicode_kinsoku(struct grid *gd, u_int x, u_int py)
{
	u_int	w;
	int	a, b;

	if (!window_copy_unicode_cell_cp(gd, x, py, &a, &w))
		return (0);
	return (window_copy_unicode_no_break_after(a) ||
	    (window_copy_unicode_cell_cp(gd, x + w, py, &b, NULL) &&
	    window_copy_unicode_no_break_before(b)));
}

/*
 * Two lines of a program's output start alike: the same three characters at
 * column x1 on row y1 and at x2 on row y2 (versions, times, paths), the third
 * of which may be a space, where any digit matches any other unless all three
 * are digits ("%0 " and "%5 ").
 */
static int
window_copy_unicode_same_start(struct grid *gd, u_int x1, u_int y1, u_int x2,
    u_int y2)
{
	u_int	k, w1, w2, digits = 0;
	int	c1, c2;

	for (k = 0; k < 3; k++) {
		if (!window_copy_unicode_cell_cp(gd, x1, y1, &c1, &w1) ||
		    !window_copy_unicode_cell_cp(gd, x2, y2, &c2, &w2) ||
		    (c1 == ' ' && k < 2))
			return (0);
		if (c1 >= '0' && c1 <= '9' && c2 >= '0' && c2 <= '9')
			digits++;
		else if (c1 != c2)
			return (0);
		x1 += w1;
		x2 += w2;
	}
	return (digits < 3);
}

/*
 * The first row of the line of tool output which Claude Code cut at width
 * columns and drew down to hard row py: the rows above which fill the width.
 */
static u_int
window_copy_unicode_cut_start(struct window_mode_entry *wme, u_int py,
    u_int width)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	u_int				 k, ind, ts;

	for (k = 0; k < 16 && py > 0; k++) {
		if (window_copy_unicode_lead(wme, py, &ind, &ts) ==
		    WINDOW_COPY_UNICODE_LEAD_TOOL ||
		    window_copy_unicode_logical_width(gd, py - 1) != width)
			break;
		py = window_copy_unicode_line_start(gd, py - 1);
	}
	return (py);
}

/*
 * Walk up from hard row py to the row whose text a continuation indented to
 * column x is aligned with: a lead whose text starts at x, text from x after
 * two spaces (a table cell, a term and its text), or the first of the rows
 * above indented to x.  A row starting at x with what looks like a marker
 * ("&& make", "| head") ends the walk only if the rows above it do not lead to
 * such a row.  *top, *lead, *ind and *ts describe that row.
 */
static int
window_copy_unicode_align(struct window_mode_entry *wme, u_int py, u_int x,
    u_int *top, enum window_copy_unicode_lead *lead, u_int *ind, u_int *ts)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	u_int				 y = py, k, mtop = 0, mts = 0;
	int				 marked = 0;

	for (k = 0; k < 32; k++) {
		*top = window_copy_unicode_line_start(gd, y);
		*lead = window_copy_unicode_lead(wme, *top, ind, ts);
		if (*lead == WINDOW_COPY_UNICODE_LEAD_FRAME ||
		    *lead == WINDOW_COPY_UNICODE_LEAD_BLANK)
			break;
		if (*lead != WINDOW_COPY_UNICODE_LEAD_PLAIN && *ts == x)
			return (1);
		if (*ind != x) {
			/*
			 * A table cell or a term and its text: the row has
			 * text from x after two spaces.
			 */
			if (*ind + 3 <= x && x < grid_line_length(gd, *top) &&
			    window_copy_unicode_classify(wme, x - 2, *top) ==
			    WINDOW_COPY_UNICODE_SPACE &&
			    window_copy_unicode_classify(wme, x - 1, *top) ==
			    WINDOW_COPY_UNICODE_SPACE &&
			    window_copy_unicode_classify(wme, x, *top) !=
			    WINDOW_COPY_UNICODE_SPACE) {
				*lead = WINDOW_COPY_UNICODE_LEAD_PLAIN;
				*ind = *ts = x;
				return (1);
			}
			break;
		}
		*lead = WINDOW_COPY_UNICODE_LEAD_PLAIN;
		if (*ts != *ind && !marked) {
			marked = 1;
			mtop = *top;
			mts = *ts;
		}
		if (*top == 0 || grid_line_length(gd, *top - 1) == 0)
			return (1);
		y = *top - 1;
	}
	if (k == 32)
		return (1);
	if (!marked)
		return (0);
	*top = mtop;
	*lead = WINDOW_COPY_UNICODE_LEAD_PLAIN;
	*ind = x;
	*ts = mts;
	return (1);
}

/*
 * Whether a word longer than a row, filling the logical line starting on row
 * py in the tool header starting on row top and ending tail columns into the
 * next row, could have been moved to that line: Claude Code starts such a word
 * after the text of the row above unless a new row saves a break, that is
 * unless its tail would not fit in the rest of the row above (which must not
 * end a line of the command).
 */
static int
window_copy_unicode_moved(struct window_mode_entry *wme, u_int py, u_int top,
    u_int width, u_int tail)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	u_int				 u;

	if (py <= top || window_copy_unicode_line_start(gd, py - 1) < top ||
	    window_copy_unicode_heredoc(gd, py - 1, grid_line_length(gd, py - 1)))
		return (1);
	u = window_copy_unicode_logical_width(gd, py - 1);
	return (u + 1 >= width || tail > width - u - 1);
}

/*
 * Whether the logical line ending on hard row py, whose last row is len cells
 * long, ends in a shell here-document operator ("<<'EOF'"): the document
 * starts on the next line.
 */
static int
window_copy_unicode_heredoc(struct grid *gd, u_int py, u_int len)
{
	char	buf[40];
	u_int	n = 0, i = 0, k, px;
	int	c, q = 0;

	if (len == 0)
		return (0);
	px = len - 1;
	while (n < sizeof buf &&
	    (c = window_copy_unicode_ascii(gd, px, py)) != -1) {
		buf[n++] = c;
		if (!window_copy_unicode_previous(gd, &px, &py))
			break;
	}
	if (i < n && (buf[i] == '\'' || buf[i] == '"'))
		q = buf[i++];
	k = i;
	while (i < n && (buf[i] == '_' || isalnum((u_char)buf[i])))
		i++;
	if (i == k)
		return (0);
	if (q != 0) {
		if (i == n || buf[i] != q)
			return (0);
		i++;
	}
	if (i < n && buf[i] == ' ')
		i++;
	if (i < n && buf[i] == '-')
		i++;
	return (i + 2 <= n && buf[i] == '<' && buf[i + 1] == '<' &&
	    (i + 2 == n || buf[i + 2] != '<'));
}

/* Curly quotes, which East Asian text sets as wide punctuation. */
static int
window_copy_unicode_curly(int cp)
{
	return (cp == 0x2018 || cp == 0x2019 || cp == 0x201c || cp == 0x201d);
}

/*
 * Whether the logical line starting on row py, in text Claude Code wrapped from
 * row top on (a tool header "● Bash(" or a message), began with the space after
 * a word which ended the full row above: Claude Code carries that space over
 * and leaves it out, so the row holds a column less.
 */
static int
window_copy_unicode_carried(struct window_mode_entry *wme, u_int py, u_int top,
    u_int width)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	u_int				 len, x, y;

	if (py <= top || window_copy_unicode_line_start(gd, py - 1) < top ||
	    window_copy_unicode_logical_width(gd, py - 1) < width)
		return (0);
	y = window_copy_unicode_content_row(gd, py - 1);
	len = grid_line_length(gd, y);
	x = window_copy_unicode_indent(wme, py);
	if (len == 0 || x >= width)
		return (0);
	return (window_copy_unicode_word_width(wme, len - 1, y, 0, width) +
	    window_copy_unicode_word_width(wme, x, py, 1, width) <= width - x);
}

/*
 * Whether row py of Claude Code's tool output shows a tab: it expands a tab to
 * the next multiple of eight columns of the text, which starts in column 5,
 * leaving two or more spaces which end there.
 */
static int
window_copy_unicode_tabbed(struct window_mode_entry *wme, u_int py)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	u_int				 px, len, run = 0;

	len = grid_line_length(gd, py);
	for (px = 5; px < len; px++) {
		if (window_copy_unicode_classify(wme, px, py) ==
		    WINDOW_COPY_UNICODE_SPACE)
			run++;
		else if (run >= 2 && (px - 5) % 8 == 0)
			return (1);
		else
			run = 0;
	}
	return (0);
}

/*
 * Whether a row of a command's output u columns wide, which ends hard row py
 * and which the output cut tool columns wide, stopped in the spaces of a tab:
 * the next row goes on in column x at the tab stop, and the row shows tabs.
 */
static int
window_copy_unicode_tab_gap(struct window_mode_entry *wme, u_int py, u_int u,
    u_int x, u_int tool)
{
	if (u < 5 || x < 5 || u >= tool ||
	    5 + ((u - 5) / 8 + 1) * 8 != tool + (x - 5))
		return (0);
	return (window_copy_unicode_tabbed(wme, py));
}

/*
 * Whether what a command printed below a Claude Code Bash call within 40 rows
 * of hard row py was cut as if tool were a column wider: a logical line of it
 * is that wide, cut inside a word (the next row goes on with a letter or digit
 * in column 5), and none is wider.
 */
static int
window_copy_unicode_tool_wider(struct window_mode_entry *wme, u_int py,
    u_int tool)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	u_int				 y, w, hi, total = gd->hsize + gd->sy;
	int				 found = 0;

	hi = (py + 40 < total) ? py + 40 : total - 1;
	for (y = (py > 40) ? py - 40 : 0; y < hi; y++) {
		if (window_copy_unicode_is_wrapped(gd, y) ||
		    (w = window_copy_unicode_logical_width(gd, y)) <= tool ||
		    window_copy_unicode_in_tool(wme, y) != 0x23bf ||
		    !window_copy_unicode_stdout(wme, y))
			continue;
		if (w > tool + 1)
			return (0);
		if (isalnum(window_copy_unicode_ascii(gd,
		    grid_line_length(gd, y) - 1, y)) &&
		    window_copy_unicode_indent(wme, y + 1) == 5 &&
		    isalnum(window_copy_unicode_ascii(gd, 5, y + 1)))
			found = 1;
	}
	return (found);
}

/*
 * Whether a row of a preview of a command's output u columns wide, which ends
 * hard row py, was wrapped at a word because its line has tabs: Claude Code
 * cuts such a line counting a tab as nothing, then expands the tabs of each
 * part to every eighth column and wraps a part which became wider than width
 * at words.  The first word of the next row would not have fitted after the
 * row, and the row, or a row above which it continues the same way, shows a
 * tab.
 */
static int
window_copy_unicode_tab_wrap(struct window_mode_entry *wme, u_int py, u_int u,
    u_int width)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	u_int				 k, ind, ts;

	if (u + 1 + window_copy_unicode_word_width(wme, 5, py + 1, 1,
	    width) <= width)
		return (0);
	for (k = 0; k < 4; k++) {
		if (window_copy_unicode_tabbed(wme, py))
			return (1);
		if (window_copy_unicode_lead(wme, py, &ind, &ts) ==
		    WINDOW_COPY_UNICODE_LEAD_TOOL || py == 0 ||
		    window_copy_unicode_indent(wme, py) != 5 ||
		    window_copy_unicode_is_wrapped(gd, py - 1))
			return (0);
		u = window_copy_unicode_logical_width(gd, py - 1);
		if (u >= width || u + 1 + window_copy_unicode_word_width(wme, 5,
		    py, 1, width) <= width)
			return (0);
		py--;
	}
	return (0);
}

/*
 * Whether a row of the text Claude Code writes below ⎿ itself, u columns wide,
 * joins the next, which starts with a word word columns wide in column x, if
 * it was drawn tool columns wide (edge is the widest row nearby, head the
 * width of the last word of the row): a full row joins as it is when a word
 * longer than a row was cut, or the space before the next word was carried
 * over; otherwise the text was wrapped at words, so a row which the next word
 * would not have fitted on joins with a space.
 */
static int
window_copy_unicode_tool_link(u_int u, u_int x, u_int tool, u_int edge,
    u_int head, u_int word, u_int bw, int *space)
{
	if (u >= tool || (u + 1 == tool && bw == 2) ||
	    (u >= edge && head + word > tool - 5)) {
		*space = !(x == 6 || head + word > tool - 5);
		return (1);
	}
	if (x != 5 || u + 1 + word <= tool)
		return (0);
	*space = 1;
	return (1);
}

/*
 * Whether hard row py, of what a command printed below a Claude Code Bash call
 * cut at column tool, ends a part of a line which took a wide character over
 * the edge.  Claude Code cuts a part off once it is tool less five columns wide
 * or wider, so a wide character which starts in the last column stays in its
 * part, which is then a column wider than a row and is wrapped like text: at
 * its last space (1: the row above, a space and this row, which ends with the
 * wide character, are that wide), or before the wide character when the part
 * has no space (2: the character fills this row alone, below a row a column
 * short).
 */
static int
window_copy_unicode_straddle(struct window_mode_entry *wme, u_int py,
    u_int tool)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	u_int				 u, up, ind, ts, aw;
	int				 cp;

	if (py == 0 || py >= gd->hsize + gd->sy ||
	    window_copy_unicode_is_wrapped(gd, py - 1) ||
	    window_copy_unicode_is_wrapped(gd, py) ||
	    window_copy_unicode_indent(wme, py) != 5 ||
	    !window_copy_unicode_cell_cp(gd, grid_line_length(gd, py) - 1, py,
	    &cp, &aw) || aw != 2)
		return (0);
	if (window_copy_unicode_lead(wme, py - 1, &ind, &ts) ==
	    WINDOW_COPY_UNICODE_LEAD_TOOL) {
		if (ts < 5 || !window_copy_unicode_cell_cp(gd, ind, py - 1, &cp,
		    NULL) || cp != 0x23bf)
			return (0);
	} else if (ind < 5)
		return (0);
	u = window_copy_unicode_logical_width(gd, py);
	up = window_copy_unicode_logical_width(gd, py - 1);
	if (up + u == tool + 5)
		return (1);
	if (u == 7 && up + 1 == tool)
		return (2);
	return (0);
}

/*
 * Whether the line of tool output starting on hard row y and row ny, indented
 * to column x, are numbered lines (grep -n, also over several files) which stay
 * apart: unless the number goes down.
 */
static int
window_copy_unicode_kept_apart(struct window_mode_entry *wme, u_int y, u_int x,
    u_int ny)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	u_int				 ind, ts, tx;

	if (x != 5 && x != 6)
		return (0);
	tx = (window_copy_unicode_lead(wme, y, &ind, &ts) ==
	    WINDOW_COPY_UNICODE_LEAD_TOOL) ? ts : ind;
	return (window_copy_unicode_numbered_after(gd, tx, y, x, ny) ||
	    (window_copy_unicode_grep_named(gd, tx, y) &&
	    window_copy_unicode_grep_named(gd, x, ny)));
}

/*
 * Whether text Claude Code wrote itself within 40 rows of hard row py was
 * wrapped narrower than the pane: the first row of a message ("● ") goes on
 * two columns in on the next row, not as a list item, with a word which would
 * have fitted after it.  That text, and output near it, was drawn before the
 * pane was widened.
 */
static int
window_copy_unicode_narrower(struct window_mode_entry *wme, u_int py)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	u_int				 y, hi, ind, ts, w;
	u_int				 total = gd->hsize + gd->sy;
	int				 cp;

	hi = (py + 40 < total) ? py + 40 : total - 1;
	for (y = (py > 40) ? py - 40 : 0; y < hi; y++) {
		cp = window_copy_unicode_message(gd, y);
		if ((cp != 0x25cf && cp != 0x23fa) ||
		    window_copy_unicode_is_wrapped(gd, y) ||
		    window_copy_unicode_lead(wme, y, &ind, &ts) !=
		    WINDOW_COPY_UNICODE_LEAD_PROSE ||
		    window_copy_unicode_indent(wme, y + 1) != 2 ||
		    !window_copy_unicode_cell_cp(gd, 2, y + 1, &cp, &w) ||
		    (w != 2 && !isalpha(cp)) ||
		    window_copy_unicode_list_item(wme, 2, y + 1))
			continue;
		if (window_copy_unicode_logical_width(gd, y) + 1 +
		    window_copy_unicode_word_width(wme, 2, y + 1, 1, gd->sx) <=
		    gd->sx)
			return (1);
	}
	return (0);
}

/*
 * The column Claude Code cut what a command printed below ⎿ near hard row py
 * at, five columns short of the width it drew it: the pane width, unless a
 * line nearby is wider than the pane or text nearby was drawn narrower (then
 * the widest row of output nearby, or of text less five columns), and a column
 * more when output nearby was cut that wide (output drawn at the same time is
 * cut at the same width, so the widest row here ended in a space the cut left
 * out).  How wide rows of output are does not show it: a part of a line which
 * took a wide character over the edge is wrapped short.
 */
static u_int
window_copy_unicode_cut_width(struct window_mode_entry *wme, u_int py)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	u_int				 width, tool;
	int				 tight;

	width = window_copy_unicode_prose_width(wme, py, &tool, &tight);
	if (width > tool + 5)
		tool = width - 5;
	if (window_copy_unicode_tool_wider(wme, py, tool))
		return (tool + 1);
	if (tight != 2 && tool + 5 < gd->sx &&
	    !window_copy_unicode_narrower(wme, py))
		return (gd->sx - 5);
	return (tool);
}

/*
 * Whether a row of what a command printed below a Claude Code Bash call, u
 * columns wide and ending hard row py, joins the next, which starts with a
 * word word columns wide in column x, if the output was cut at column tool.
 * Claude Code cuts a line inside words, so a part ends at the edge (a space
 * there is not drawn: a row a column short goes on with a space, unless the
 * next starts with one) or, when it took a wide character over the edge, is
 * wrapped (see window_copy_unicode_straddle); any other row ends its line.
 */
static int
window_copy_unicode_cut_link(struct window_mode_entry *wme, u_int py, u_int u,
    u_int x, u_int tool, u_int word, int *space)
{
	int	n = window_copy_unicode_straddle(wme, py + 1, tool);

	if (u >= tool || n == 2 || window_copy_unicode_straddle(wme, py, tool))
		*space = 0;
	else if ((u + 1 == tool && x == 5) || (n == 1 && u + 1 + word > tool))
		*space = 1;
	else
		return (0);
	return (1);
}

/*
 * Whether hard row py is part of tool output (below ⎿) which Claude Code
 * reports as an error ("⎿  Error: Exit code 1"), and wraps as its own text.
 */
static int
window_copy_unicode_tool_error(struct window_mode_entry *wme, u_int py)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	enum window_copy_unicode_lead	 lead;
	static const char		 error[] = "Error";
	u_int				 k, i, y, ind, ts;
	int				 cp;

	y = window_copy_unicode_line_start(gd, py);
	for (k = 0; k < 48; k++) {
		lead = window_copy_unicode_lead(wme, y, &ind, &ts);
		if (lead == WINDOW_COPY_UNICODE_LEAD_TOOL) {
			if (!window_copy_unicode_cell_cp(gd, ind, y, &cp,
			    NULL) || cp != 0x23bf)
				return (0);
			for (i = 0; error[i] != '\0'; i++) {
				if (window_copy_unicode_ascii(gd, ts + i, y) !=
				    error[i])
					return (0);
			}
			return (1);
		}
		if (lead != WINDOW_COPY_UNICODE_LEAD_BLANK &&
		    (lead == WINDOW_COPY_UNICODE_LEAD_FRAME || ind < 5))
			return (0);
		if (y == 0)
			return (0);
		y = window_copy_unicode_line_start(gd, y - 1);
	}
	return (0);
}

/*
 * Whether hard row py is part of what a command printed below a Claude Code
 * Bash call ("● Bash(" above, then ⎿), which it cuts at its width inside
 * words, rather than text of its own such as an error, which it wraps.
 */
static int
window_copy_unicode_stdout(struct window_mode_entry *wme, u_int py)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	enum window_copy_unicode_lead	 lead;
	static const char		 bash[] = "Bash(";
	u_int				 k, i, y, ind, ts;
	int				 cp;

	if (window_copy_unicode_tool_error(wme, py))
		return (0);
	y = window_copy_unicode_line_start(gd, py);
	for (k = 0; k < 48; k++) {
		lead = window_copy_unicode_lead(wme, y, &ind, &ts);
		if (lead == WINDOW_COPY_UNICODE_LEAD_HEADER) {
			for (i = 0; bash[i] != '\0'; i++) {
				if (window_copy_unicode_ascii(gd, 2 + i, y) !=
				    bash[i])
					return (0);
			}
			return (1);
		}
		if (lead == WINDOW_COPY_UNICODE_LEAD_TOOL) {
			if (!window_copy_unicode_cell_cp(gd, ind, y, &cp, NULL) ||
			    cp != 0x23bf)
				return (0);
		} else if (lead != WINDOW_COPY_UNICODE_LEAD_BLANK &&
		    (lead == WINDOW_COPY_UNICODE_LEAD_FRAME || ind < 5))
			return (0);
		if (y == 0)
			return (0);
		y = window_copy_unicode_line_start(gd, y - 1);
	}
	return (0);
}

/*
 * If hard row py is part of Claude Code's notice "Shell cwd was reset to /dir"
 * (its first row below ⎿, the rest in column 5), the row below its first; 0
 * otherwise.
 */
static u_int
window_copy_unicode_cwd_notice(struct window_mode_entry *wme, u_int py)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	static const char		 text[] = "Shell cwd was reset to";
	u_int				 k, i, y, ind, ts;
	int				 cp;

	y = window_copy_unicode_line_start(gd, py);
	for (k = 0; k < 4; k++) {
		if (window_copy_unicode_lead(wme, y, &ind, &ts) ==
		    WINDOW_COPY_UNICODE_LEAD_TOOL) {
			if (!window_copy_unicode_cell_cp(gd, ind, y, &cp, NULL) ||
			    cp != 0x23bf || ts != 5)
				return (0);
			for (i = 0; text[i] != '\0'; i++) {
				if (window_copy_unicode_ascii(gd, ts + i, y) !=
				    text[i])
					return (0);
			}
			return (y + 1);
		}
		if (y == 0 || window_copy_unicode_indent(wme, y) != 5)
			return (0);
		y = window_copy_unicode_line_start(gd, y - 1);
	}
	return (0);
}

/*
 * Whether hard row py is part of a preview of tool output which Claude Code
 * cut short: "… +12 lines (ctrl+o to expand)" follows in column 5 within a few
 * lines, and the rows up to it are blank or indented that far.
 */
static int
window_copy_unicode_preview(struct window_mode_entry *wme, u_int py)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	u_int				 k, total = gd->hsize + gd->sy;
	int				 cp;

	for (k = 0; k < 8 && py < total; k++) {
		if (window_copy_unicode_line_length(gd, py) != 0 &&
		    window_copy_unicode_indent(wme, py) < 5)
			return (0);
		if (window_copy_unicode_cell_cp(gd, 5, py, &cp, NULL) &&
		    cp == 0x2026 && window_copy_unicode_ascii(gd, 6, py) == ' ' &&
		    window_copy_unicode_ascii(gd, 7, py) == '+')
			return (1);
		while (py < total && window_copy_unicode_is_wrapped(gd, py))
			py++;
		py++;
	}
	return (0);
}

/*
 * Determine whether row py + 1 continues the line that ends on hard row py,
 * because a program wrapped it there.
 *
 * A diff or numbered listing is cut inside words at its own width.  Claude
 * Code cuts what a command printed (below ⎿, text from column 5) at its width
 * less five columns inside any word, and wraps a part which took a wide
 * character over the edge at words; text it writes there itself (an error)
 * it wraps at words, cutting only words longer than a row.  Other text must
 * be indented to the paragraph's text (after a
 * "•", "1." or "● Bash(" lead, or as deep as the rows above it), must not
 * start a list item, and its first word must not have fitted on row py: the
 * logical width of row py, a space and that word exceed the width nearby text
 * was wrapped at.  Codex breaks lines at UAX #14 opportunities, so for its
 * messages the word is only the first unbreakable segment, except that it
 * moves a run of wide characters after a space to the next row as a whole; it
 * wraps its tool output (below └) like its text.  Lines of tool output which
 * are numbered (grep -n) or start alike stay apart, and so do tables (│) and
 * trees (├).
 *
 * *ci is set to the column the continuation is copied from, *space to whether
 * the wrap took a space: between wide characters if the next one would have
 * fitted (unless the two that follow must not be split), one between a wide
 * and a narrow one (a curly quote touching a wide character counts as wide),
 * one between narrow ones unless the row ends in a hyphen or slash after a
 * letter or digit, or a word longer than a row was split at the full width
 * (in text Claude Code wrapped also a column short of it, on a row after one
 * which a word filled exactly).
 */
static int
window_copy_unicode_prose_link(struct window_mode_entry *wme, u_int py,
    u_int *ci, int *space)
{
	struct window_copy_mode_data	*data = wme->data;
	struct grid			*gd = data->backing->grid;
	enum window_copy_unicode_lead	 lead;
	u_int				 ny = py + 1, x, ys, tx, top, len, ind, ts;
	u_int				 s, u, width, tool, word, head, aw, bw;
	int				 a, b, mark, codex, carry, tight;
	int				 sp, claude = 0, preview = 0;

	if (ny >= gd->hsize + gd->sy || window_copy_unicode_is_wrapped(gd, py))
		return (0);
	py = window_copy_unicode_content_row(gd, py);
	len = grid_line_length(gd, py);
	x = window_copy_unicode_indent(wme, ny);
	if (len == 0 || x == 0 || x >= window_copy_unicode_line_length(gd, ny) ||
	    window_copy_unicode_heredoc(gd, py, len))
		return (0);
	if (!window_copy_unicode_cell_cp(gd, x, ny, &b, &bw) ||
	    window_copy_unicode_tool_mark(b))
		return (0);
	/* Claude Code and Codex mark truncated output with "… +14 lines". */
	if (b == 0x2026 && window_copy_unicode_ascii(gd, x + bw + 1, ny) == '+')
		return (0);

	/*
	 * A diff, a numbered listing and a preview of tool output cut short
	 * are cut at their width, inside words: join a full row as it is (also
	 * when the continuation starts with the space the cut fell before),
	 * and one a column short with the space the cut fell after, unless a
	 * wide character did not fit or the preview's two lines start alike.
	 * A preview is cut like other command output (unless it is an error,
	 * which is wrapped like text); a line of it with tabs may also have
	 * been wrapped at words.  Codex draws a sign column between the number
	 * and the text of a diff line, where Claude Code's previews (below ⎿)
	 * indent a continuation one column deeper when it starts with the
	 * space the cut fell before.
	 */
	width = 0;
	ys = window_copy_unicode_line_start(gd, py);
	mark = window_copy_unicode_in_tool(wme, ys);
	if (mark == 0x23bf) {
		lead = window_copy_unicode_lead(wme, ys, &ind, &ts);
		tx = (lead == WINDOW_COPY_UNICODE_LEAD_TOOL) ? ts : ind;
		if (window_copy_unicode_kept_apart(wme, ys, x, ny))
			return (0);
	}
	if (window_copy_unicode_diff_continued(wme, py, x, &s)) {
		width = window_copy_unicode_diff_width(wme, s, ny);
		if (width == 0)
			return (0);
		/*
		 * Claude Code cuts a diff below ⎿ seven columns short of the
		 * width it drew it, as wide as the pane unless text nearby was
		 * drawn narrower.
		 */
		if (mark == 0x23bf && width + 7 < gd->sx &&
		    !window_copy_unicode_narrower(wme, py))
			width = gd->sx - 7;
	} else if (window_copy_unicode_listing_more(wme, x, ny)) {
		s = x - 1;
		width = window_copy_unicode_listing_width(wme, x, ny);
	} else if (x > 2 && window_copy_unicode_listing_more(wme, x - 1, ny)) {
		s = (window_copy_unicode_in_tool(wme, ys) == 0x23bf) ? x - 2 :
		    x - 1;
		width = window_copy_unicode_listing_width(wme, x - 1, ny);
	} else if (mark == 0x23bf && (x == 5 || x == 6) &&
	    window_copy_unicode_preview(wme, ny) &&
	    !window_copy_unicode_tool_error(wme, ys)) {
		preview = 1;
		s = 4;
		width = window_copy_unicode_cut_width(wme, py);
	}
	if (width != 0) {
		u = window_copy_unicode_logical_width(gd, py);
		if (!window_copy_unicode_cell_cp(gd, s + 1, ny, &b, &bw))
			return (0);
		if (preview) {
			/*
			 * A full row goes on unless the next starts like the
			 * line it ends (which filled the rows exactly), a
			 * shorter one at a tab or as output is cut, unless the
			 * lines start alike or are numbered.
			 */
			top = window_copy_unicode_cut_start(wme, ys, width);
			if (u >= width) {
				if (window_copy_unicode_same_start(gd, 5, top,
				    x, ny))
					return (0);
			} else if (b == ' ' ||
			    window_copy_unicode_same_start(gd, tx, ys, x, ny))
				return (0);
			else if (window_copy_unicode_tab_gap(wme, py, u, x,
			    width)) {
				*space = 1;
				*ci = x;
				return (1);
			} else if (x == 5 &&
			    window_copy_unicode_tab_wrap(wme, py, u, width)) {
				*space = 1;
				*ci = 5;
				return (1);
			} else if (window_copy_unicode_kept_apart(wme, top, x,
			    ny))
				return (0);
			word = window_copy_unicode_word_width(wme, x, ny, 1,
			    width);
			if (!window_copy_unicode_cut_link(wme, py, u, x, width,
			    word, space))
				return (0);
			*ci = 5;
			return (1);
		}
		if (u == width)
			*space = 0;
		else if (b == ' ')
			return (0);
		else if (u + 1 == width)
			*space = (bw != 2);
		else if (u + 2 == width && bw == 2)
			*space = 1;
		else
			return (0);
		*ci = s + 1;
		return (1);
	}
	/*
	 * Below ⎿ Claude Code cuts command output at its width less five
	 * columns, inside words (see window_copy_unicode_cut_width and
	 * window_copy_unicode_cut_link), but wraps the text it writes itself
	 * (notes, errors, answers) at words, cutting only words longer than a
	 * row.  The width of such text is that of the widest row nearby (a
	 * column more when output a little further away was cut that wide), or
	 * of the text nearby less five; commands it shows below ⎿ ("$ ls") do
	 * not count.  It cuts a line counting a tab as nothing, then expands
	 * tabs to every eighth column and wraps a part which became too wide
	 * at words: a tab at the cut leaves its space.
	 */
	if (mark == 0x23bf && x >= 5 && x < 5 + 8) {
		u = window_copy_unicode_logical_width(gd, py);
		if (x == 5 && (top = window_copy_unicode_cwd_notice(wme,
		    py)) != 0) {
			/* Its directory is cut wherever the row ends. */
			*space = (top - 1 == ys && u == 5 + 22);
			*ci = 5;
			return (1);
		}
		if (window_copy_unicode_list_item(wme, x, ny) ||
		    window_copy_unicode_same_start(gd, tx, ys, x, ny))
			return (0);
		if (window_copy_unicode_stdout(wme, ys)) {
			tool = window_copy_unicode_cut_width(wme, py);
			if (window_copy_unicode_tab_gap(wme, py, u, x, tool)) {
				*space = 1;
				*ci = x;
				return (1);
			}
			top = window_copy_unicode_cut_start(wme, ys, tool);
			if (x > 6 || (u < tool &&
			    window_copy_unicode_kept_apart(wme, top, x, ny)))
				return (0);
			s = (tool > gd->sx) ? tool : gd->sx;
			word = window_copy_unicode_word_width(wme, x, ny, 1, s);
			if (!window_copy_unicode_cut_link(wme, py, u, x, tool,
			    word, space))
				return (0);
			*ci = 5;
			return (1);
		}
		width = window_copy_unicode_prose_width(wme, py, &tool, &tight);
		if (width > tool + 5)
			tool = width - 5;
		if (window_copy_unicode_tool_wider(wme, py, tool)) {
			tool++;
			tight = 1;
		}
		s = (tool > gd->sx) ? tool : gd->sx;
		word = window_copy_unicode_word_width(wme, x, ny, 1, s);
		head = window_copy_unicode_word_width(wme, len - 1, py, 0, s);
		if (x > 6 || !window_copy_unicode_tool_link(u, x, tool, tool,
		    head, word, bw, space))
			return (0);
		/*
		 * Without a row known to reach the width, the text may also
		 * have been drawn as wide as the pane: both must join alike.
		 */
		if (!tight && tool + 5 < gd->sx && (!window_copy_unicode_tool_link(
		    u, x, gd->sx - 5, tool, head, word, bw, &sp) ||
		    sp != *space))
			return (0);
		*ci = 5;
		return (1);
	} else {
		/* Walk up to the row whose text the continuation is aligned with. */
		if (!window_copy_unicode_align(wme, py, x, &top, &lead, &ind, &ts))
			return (0);
		mark = 0;
		if (lead == WINDOW_COPY_UNICODE_LEAD_TOOL)
			window_copy_unicode_cell_cp(gd, ind, top, &mark, NULL);
		else
			mark = window_copy_unicode_in_tool(wme, top);
		if (mark != 0 && mark != 0x2514)
			return (0);
		if (lead != WINDOW_COPY_UNICODE_LEAD_HEADER &&
		    window_copy_unicode_list_item(wme, x, ny))
			return (0);
		if (mark != 0) {
			lead = window_copy_unicode_lead(wme, ys, &ind, &ts);
			tx = (lead == WINDOW_COPY_UNICODE_LEAD_TOOL) ? ts : ind;
			if ((window_copy_unicode_numbered(gd, tx, ys) &&
			    window_copy_unicode_numbered(gd, x, ny)) ||
			    window_copy_unicode_same_start(gd, tx, ys, x, ny))
				return (0);
		} else if (lead == WINDOW_COPY_UNICODE_LEAD_PLAIN &&
		    window_copy_unicode_numbered(gd, ind, top) &&
		    window_copy_unicode_numbered(gd, x, ny))
			return (0);
		u = window_copy_unicode_logical_width(gd, py);
		width = window_copy_unicode_prose_width(wme, py, &tool, NULL);
		if (tool > width)
			width = tool;
		codex = window_copy_unicode_renderer(wme, top);
		claude = (codex == 0x25cf || codex == 0x23fa ||
		    codex == 0x276f);
		codex = (codex == 0x2022 || codex == 0x203a);
	}

	if (!window_copy_unicode_cell_cp(gd, len - 1, py, &a, &aw))
		return (0);
	word = window_copy_unicode_word_width(wme, x, ny, 1, width);
	carry = ((lead == WINDOW_COPY_UNICODE_LEAD_HEADER || claude) &&
	    window_copy_unicode_carried(wme, ys, top, width));
	/*
	 * Codex moves a run of wide characters after a space to the next row
	 * as a whole when it does not fit.
	 */
	if (u + 1 + carry + ((codex && (aw == 2 || bw != 2)) ?
	    window_copy_unicode_uri_segment(gd, x,
	    window_copy_unicode_line_length(gd, ny), ny) : word) <= width)
		return (0);

	/*
	 * Curly quotes are drawn a column wide but are part of a run of wide
	 * characters they touch.
	 */
	if (aw == 1 && bw == 2 && window_copy_unicode_curly(a))
		aw = 2;
	else if (aw == 2 && bw == 1 && window_copy_unicode_curly(b))
		bw = 2;
	if (aw == 2 && bw == 2) {
		*space = (u + 2 <= width &&
		    !window_copy_unicode_kinsoku(gd, x, ny));
	} else if (aw == 2 || bw == 2)
		*space = 1;
	else if ((a == '-' || a == '/') && len > 1 &&
	    isalnum(window_copy_unicode_ascii(gd, len - 2, py)))
		*space = 0;
	else if ((u >= width || (u + 1 == width && carry)) &&
	    (head = window_copy_unicode_word_width(wme, len - 1, py, 0,
	    width)) + word > width - x &&
	    (lead != WINDOW_COPY_UNICODE_LEAD_HEADER || word >= width - x ||
	    head + window_copy_unicode_indent(wme, ys) != u ||
	    window_copy_unicode_moved(wme, ys, top, width, word)))
		*space = 0;
	else
		*space = 1;
	*ci = x;
	return (1);
}

/*
 * Determine whether the last URI-safe run on row py continues as the first run
 * on row py + 1.  *tail is set when row py + 1 holds more than that run, so a
 * candidate must end there.
 *
 * A soft wrap continues the logical line: the run only has to touch both sides
 * of it.  A hard boundary needs an indented continuation row and one of:
 *  - a forced break: renderers such as Claude Code split a word longer than
 *    the row at the full render width, ignoring separators, and continue the
 *    text after the final fragment.  The upper row must be the longest row
 *    nearby, end in the run, and the two fragments must together be longer
 *    than a continuation row, as only such words are split;
 *  - the conservative form: the upper run already contains '/' or ':' and the
 *    continuation row carries only the run and a closing delimiter.
 */
static int
window_copy_unicode_uri_link(struct window_mode_entry *wme, u_int py,
	int *tail)
{
	struct window_copy_mode_data *data = wme->data;
	struct grid *gd = data->backing->grid;
	u_int sx, ex, nsx, nex, fsx, fex, x, len, nlen, width, gutter, cw;
	u_int ny = py + 1;
	int indent, marker, c, trailer = 0, wrapper = 0, more = 0, split;
	int link, style;

	if (tail != NULL)
		*tail = 0;
	if (ny >= gd->hsize + gd->sy)
		return (0);
	if (!window_copy_unicode_uri_token(wme, py, gd->sx, &sx, &ex, NULL) ||
	    !window_copy_unicode_uri_token(wme, ny, 0, &nsx, &nex, &indent) ||
	    ex <= sx || nex <= nsx)
		return (0);
	len = window_copy_unicode_line_length(gd, py);
	nlen = window_copy_unicode_line_length(gd, ny);
	for (x = nex; x < nlen; x++) {
		if (window_copy_unicode_classify(wme, x, ny) !=
		    WINDOW_COPY_UNICODE_SPACE) {
			more = 1;
			break;
		}
	}

	if (window_copy_unicode_is_wrapped(gd, py)) {
		if (ex != len || nsx != 0)
			return (0);
		if (tail != NULL)
			*tail = more;
		return (1);
	}
	/*
	 * A diff line is cut at the width of the diff, wherever that falls, and
	 * continues on a row which repeats its sign.  The cut fell inside the run
	 * if the line above is as wide as the widest line of the diff around it,
	 * or one column narrower because the next character is wide and did not
	 * fit; narrower than that, the cut fell on a space between two runs.
	 */
	if (window_copy_unicode_diff_gutter(wme, ny, &gutter)) {
		if (ex != len || nsx != gutter + 1)
			return (0);
		width = window_copy_unicode_logical_width(gd, py);
		x = window_copy_unicode_diff_width(wme, gutter, ny);
		if (width != x && (width + 1 != x ||
		    !window_copy_unicode_cell_cp(gd, nsx, ny, &c, &cw) ||
		    cw != 2))
			return (0);
		if (tail != NULL)
			*tail = more;
		return (1);
	}
	/*
	 * Cells which carry different hyperlinks are parts of different words,
	 * and so are runs each drawn in one style but not the same one when one
	 * of them is set off from the text beside it (inline code and the prose
	 * after it; a renderer may restyle a whole continuation row).  Runs which
	 * carry the same link and continue its URI across the boundary are one
	 * word, whatever the row widths.
	 */
	link = window_copy_unicode_link_cmp(wme, ex - 1, py, nsx, ny);
	if (link < 0)
		return (0);
	if (link > 0 && ex == len &&
	    window_copy_unicode_link_text(wme, sx, ex, py, nsx, nex, ny)) {
		if (tail != NULL)
			*tail = more;
		return (1);
	}
	style = window_copy_unicode_style_cmp(gd, ex - 1, py, nsx, ny);
	if (style < 0 && window_copy_unicode_uniform(gd, sx, ex, py) &&
	    window_copy_unicode_uniform(gd, nsx, nex, ny) &&
	    window_copy_unicode_span(gd, sx, ex, py, nsx, nex, ny))
		return (0);
	if (indent == 0)
		return (0);

	/*
	 * A full or nearly full row may end in a word that the renderer split or
	 * in a complete path followed by ordinary text on the next row; the row
	 * widths alone cannot tell them apart.  A split word has a letter or a
	 * number (a bar of punctuation has neither).  If the run fills its row
	 * from the indent it is a middle fragment, and the continuation row
	 * shares its indent; otherwise the run starts after other text, and it
	 * must end in a character that no complete token ends in, or the
	 * continuation must show that it goes on with a path, or both sides
	 * must be drawn in the same style as a span set off from the text
	 * around it (inline code).
	 */
	if (window_copy_unicode_uri_token(wme, py, 0, &fsx, &fex, NULL) &&
	    fsx == sx && fex == ex)
		split = (nsx == sx);
	else
		split = window_copy_unicode_uri_evidence(gd, nsx, nex, ny) ||
		    window_copy_unicode_uri_open(gd, ex - 1, py) ||
		    (style > 0 &&
		    window_copy_unicode_span(gd, sx, ex, py, nsx, nex, ny));
	split = split && window_copy_unicode_uri_word(gd, sx, ex, py);

	width = window_copy_unicode_render_width(wme, py);
	if (split && ex == len && len >= width && nsx < width &&
	    (ex - sx) + (nex - nsx) > width - nsx) {
		if (tail != NULL)
			*tail = more;
		return (1);
	}

	/*
	 * A break at a line-break opportunity inside the token: renderers such
	 * as Codex break after '-' or '/' or between wide (CJK) characters
	 * without consuming a space, so the row is short by less than the next
	 * unbreakable segment.  If that segment would have fitted, this is a
	 * natural line end.  Text after the continuation needs a path marker in
	 * the continuation, so prose following a path at a row end stays apart.
	 */
	if (split && ex == len && nsx < width &&
	    window_copy_unicode_breaks_after(gd, ex - 1, py) &&
	    len + window_copy_unicode_uri_segment(gd, nsx, nex, ny) > width &&
	    (!more || window_copy_unicode_uri_path(gd, nsx, nex, ny))) {
		if (tail != NULL)
			*tail = more;
		return (1);
	}

	/* A bare prefix must not be joined to an indented "/path" row. */
	marker = 0;
	for (x = sx; x < ex; x++) {
		if (window_copy_unicode_uri_char(gd, x, py, &c) &&
		    (c == '/' || c == ':')) {
			marker = 1;
			break;
		}
	}
	if (!marker)
		return (0);
	for (x = nex; x < nlen; x++) {
		if (window_copy_unicode_classify(wme, x, ny) ==
		    WINDOW_COPY_UNICODE_SPACE)
			continue;
		if (!window_copy_unicode_uri_char(gd, x, ny, &c))
			return (0);
		if (!trailer) {
			if (c == '"' || c == '\'' || c == ')' || c == ']' ||
			    c == '}' || c == '>') {
				trailer = 1;
				wrapper = (c == '"' || c == '\'');
				continue;
			}
			return (0);
		}
		/* A quoted citation suffix may carry key=value metadata; a bare
		 * closing delimiter may not be followed by arbitrary text. */
		if (!wrapper || !((c >= 'a' && c <= 'z') ||
		    (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
		    c == '_' || c == '-' || c == '=' || c == ':' ||
		    c == ',' || c == '"' || c == '\'' || c == '{' || c == '}'))
			return (0);
	}
	if (tail != NULL)
		*tail = trailer;
	return (1);
}

/* Step to the previous leading cell, crossing only a soft-wrapped boundary. */
static int
window_copy_unicode_previous(struct grid *gd, u_int *px, u_int *py)
{
	struct grid_cell	gc;
	u_int		len;

	for (;;) {
		if (*px > 0)
			(*px)--;
		else {
			if (*py == 0 ||
			    !window_copy_unicode_is_wrapped(gd, *py - 1))
				return (0);
			(*py)--;
			len = window_copy_unicode_line_length(gd, *py);
			if (len == 0)
				continue;
			*px = len - 1;
		}

		grid_get_cell(gd, *px, *py, &gc);
		if (~gc.flags & GRID_FLAG_PADDING)
			return (1);
	}
}

/*
 * Step to the next leading cell.  If there is no next cell, leave the
 * coordinate at the current hard line's exclusive scan length.
 */
static int
window_copy_unicode_next(struct grid *gd, u_int *px, u_int *py)
{
	struct grid_cell	gc;
	u_int		len, last = gd->hsize + gd->sy - 1;

	len = window_copy_unicode_line_length(gd, *py);
	if (*px < len)
		(*px)++;
	for (;;) {
		len = window_copy_unicode_line_length(gd, *py);
		while (*px < len) {
			grid_get_cell(gd, *px, *py, &gc);
			if (~gc.flags & GRID_FLAG_PADDING)
				return (1);
			(*px)++;
		}

		if (*py >= last ||
		    !window_copy_unicode_is_wrapped(gd, *py)) {
			*px = len;
			return (0);
		}
		(*py)++;
		*px = 0;
	}
}

/* Remove hard-line separators and continuation indentation from a URI. */
static void
window_copy_unicode_join_uri(char *buf, size_t *off)
{
	size_t			i, j;
	utf8proc_int32_t	cp;
	utf8proc_ssize_t	used;
	utf8proc_category_t	category;

	for (i = 0, j = 0; i < *off; ) {
		if (buf[i] == '\n') {
			i++;
			for (;;) {
				if (i < *off && (buf[i] == ' ' || buf[i] == '\t')) {
					i++;
					continue;
				}
				/* Remove all Unicode separator characters used as
				 * visual continuation indentation. */
				if (i >= *off)
					break;
				used = utf8proc_iterate(
				    (const utf8proc_uint8_t *)buf + i,
				    *off - i, &cp);
				if (used <= 0)
					break;
				category = utf8proc_category(cp);
				if (category != UTF8PROC_CATEGORY_ZS &&
				    category != UTF8PROC_CATEGORY_ZL &&
				    category != UTF8PROC_CATEGORY_ZP)
					break;
				i += used;
				continue;
			}
			continue;
		}
		buf[j++] = buf[i++];
	}
	*off = j;
}

static u_int
window_copy_find_length(struct window_mode_entry *wme, u_int py)
{
	struct window_copy_mode_data	*data = wme->data;

	return (grid_line_length(data->backing->grid, py));
}

static u_int
window_copy_cursor_limit(struct window_mode_entry *wme, u_int py,
    int allow_onemore)
{
	struct window_copy_mode_data	*data = wme->data;
	struct options			*oo = wme->wp->window->options;

	if (allow_onemore ||
	    options_get_number(oo, "mode-keys") != MODEKEY_VI)
		return (window_copy_find_length(wme, py));
	return (grid_line_limit(data->backing->grid, py));
}

static void
window_copy_cursor_start_of_line(struct window_mode_entry *wme)
{
	struct window_copy_mode_data	*data = wme->data;
	struct screen			*back_s = data->backing;
	struct grid_reader		 gr;
	u_int				 px, py, oldy, hsize;

	px = data->cx;
	hsize = screen_hsize(back_s);
	py = hsize + data->cy - data->oy;
	oldy = data->cy;

	grid_reader_start(&gr, back_s->grid, px, py);
	grid_reader_cursor_start_of_line(&gr, 1);
	grid_reader_get_cursor(&gr, &px, &py);
	window_copy_acquire_cursor_up(wme, hsize, data->oy, oldy, px, py);
}

static void
window_copy_cursor_back_to_indentation(struct window_mode_entry *wme)
{
	struct window_copy_mode_data	*data = wme->data;
	struct screen			*back_s = data->backing;
	struct grid_reader		 gr;
	u_int				 px, py, oldy, hsize;

	px = data->cx;
	hsize = screen_hsize(back_s);
	py = hsize + data->cy - data->oy;
	oldy = data->cy;

	grid_reader_start(&gr, back_s->grid, px, py);
	grid_reader_cursor_back_to_indentation(&gr);
	grid_reader_get_cursor(&gr, &px, &py);
	window_copy_acquire_cursor_up(wme, hsize, data->oy, oldy, px, py);
}

static void
window_copy_cursor_end_of_line(struct window_mode_entry *wme)
{
	struct window_copy_mode_data	*data = wme->data;
	struct screen			*back_s = data->backing;
	struct grid_reader		 gr;
	u_int				 px, py, oldy, hsize;

	px = data->cx;
	hsize = screen_hsize(back_s);
	py =  hsize + data->cy - data->oy;
	oldy = data->cy;

	grid_reader_start(&gr, back_s->grid, px, py);
	if (data->screen.sel != NULL && data->rectflag)
		grid_reader_cursor_end_of_line(&gr, 1, 1);
	else
		grid_reader_cursor_end_of_line(&gr, 1, 0);
	grid_reader_get_cursor(&gr, &px, &py);
	if (data->screen.sel == NULL || !data->rectflag)
		px = window_copy_cursor_limit(wme, py, 0);
	window_copy_acquire_cursor_down(wme, hsize, screen_size_y(back_s),
	    data->oy, oldy, px, py, 0);
}

static void
window_copy_other_end(struct window_mode_entry *wme)
{
	struct window_copy_mode_data	*data = wme->data;
	struct screen			*s = &data->screen;
	u_int				 selx, sely, cy, yy, hsize;

	if (s->sel == NULL && data->lineflag == LINE_SEL_NONE)
		return;

	if (data->lineflag == LINE_SEL_LEFT_RIGHT)
		data->lineflag = LINE_SEL_RIGHT_LEFT;
	else if (data->lineflag == LINE_SEL_RIGHT_LEFT)
		data->lineflag = LINE_SEL_LEFT_RIGHT;

	switch (data->cursordrag) {
		case CURSORDRAG_NONE:
		case CURSORDRAG_SEL:
			data->cursordrag = CURSORDRAG_ENDSEL;
			break;
		case CURSORDRAG_ENDSEL:
			data->cursordrag = CURSORDRAG_SEL;
			break;
	}

	selx = data->endselx;
	sely = data->endsely;
	if (data->cursordrag == CURSORDRAG_SEL) {
		selx = data->selx;
		sely = data->sely;
	}

	cy = data->cy;
	yy = screen_hsize(data->backing) + data->cy - data->oy;

	data->cx = selx;

	hsize = screen_hsize(data->backing);
	if (sely < hsize - data->oy) { /* above */
		data->oy = hsize - sely;
		data->cy = 0;
	} else if (sely > hsize - data->oy + screen_size_y(s)) { /* below */
		data->oy = hsize - sely + screen_size_y(s) - 1;
		data->cy = screen_size_y(s) - 1;
	} else
		data->cy = cy + sely - yy;
	yy = screen_hsize(data->backing) + data->cy - data->oy;
	hsize = window_copy_cursor_limit(wme, yy, data->rectflag);
	if (data->cx > hsize)
		data->cx = hsize;

	window_copy_update_selection(wme, 1, 1);
	window_copy_redraw_screen(wme);
}

static void
window_copy_cursor_left(struct window_mode_entry *wme)
{
	struct window_copy_mode_data	*data = wme->data;
	struct screen			*back_s = data->backing;
	struct grid_reader		 gr;
	u_int				 px, py, oldy, hsize;

	px = data->cx;
	hsize = screen_hsize(back_s);
	py = hsize + data->cy - data->oy;
	oldy = data->cy;

	grid_reader_start(&gr, back_s->grid, px, py);
	grid_reader_cursor_left(&gr, 1);
	grid_reader_get_cursor(&gr, &px, &py);
	window_copy_acquire_cursor_up(wme, hsize, data->oy, oldy, px, py);
}

static void
window_copy_cursor_right(struct window_mode_entry *wme, int all)
{
	struct window_pane		*wp = wme->wp;
	struct window_copy_mode_data	*data = wme->data;
	struct options			*oo = wp->window->options;
	struct screen			*back_s = data->backing;
	struct grid_reader		 gr;
	u_int				 px, py, oldy, hsize;
	int				 onemore;

	px = data->cx;
	hsize = screen_hsize(back_s);
	py = hsize + data->cy - data->oy;
	oldy = data->cy;
	onemore = (options_get_number(oo, "mode-keys") != MODEKEY_VI);

	grid_reader_start(&gr, back_s->grid, px, py);
	grid_reader_cursor_right(&gr, 1, all, onemore);
	grid_reader_get_cursor(&gr, &px, &py);
	window_copy_acquire_cursor_down(wme, hsize, screen_size_y(back_s),
	    data->oy, oldy, px, py, 0);
}

static void
window_copy_cursor_up(struct window_mode_entry *wme, int scroll_only)
{
	struct window_copy_mode_data	*data = wme->data;
	struct options			*oo = wme->wp->window->options;
	struct screen			*s = &data->screen;
	u_int				 ox, oy, px, py;
	int				 norectsel;

	norectsel = data->screen.sel == NULL || !data->rectflag;
	oy = screen_hsize(data->backing) + data->cy - data->oy;
	ox = window_copy_find_length(wme, oy);
	if (norectsel && data->cx != ox) {
		data->lastcx = data->cx;
		data->lastsx = ox;
	}

	if (data->lineflag == LINE_SEL_LEFT_RIGHT && oy == data->sely)
		window_copy_other_end(wme);

	if (scroll_only && options_get_number(oo, "mode-keys") == MODEKEY_VI) {
		if (data->cy < screen_size_y(s) - 1)
			window_copy_update_cursor(wme, data->cx, data->cy + 1);
	}

	if (scroll_only || data->cy == 0) {
		if (norectsel)
			data->cx = data->lastcx;
		window_copy_scroll_down(wme, 1);
		if (scroll_only) {
			if (data->cy == screen_size_y(s) - 1)
				window_copy_redraw_lines(wme, data->cy, 1);
			else
				window_copy_redraw_lines(wme, data->cy, 2);
		}
	} else {
		if (norectsel) {
			window_copy_update_cursor(wme, data->lastcx,
			    data->cy - 1);
		} else
			window_copy_update_cursor(wme, data->cx, data->cy - 1);
		if (window_copy_update_selection(wme, 1, 0)) {
			if (data->cy == screen_size_y(s) - 1)
				window_copy_redraw_lines(wme, data->cy, 1);
			else
				window_copy_redraw_lines(wme, data->cy, 2);
		}
	}

	if (norectsel) {
		py = screen_hsize(data->backing) + data->cy - data->oy;
		px = window_copy_find_length(wme, py);
		if ((data->cx >= data->lastsx && data->cx != px) ||
		    data->cx > px)
		{
			window_copy_update_cursor(wme, px, data->cy);
			if (window_copy_update_selection(wme, 1, 0))
				window_copy_redraw_lines(wme, data->cy, 1);
		}
	}

	if (data->lineflag == LINE_SEL_LEFT_RIGHT)
	{
		py = screen_hsize(data->backing) + data->cy - data->oy;
		if (data->rectflag)
			px = screen_size_x(data->backing);
		else
			px = window_copy_find_length(wme, py);
		window_copy_update_cursor(wme, px, data->cy);
		if (window_copy_update_selection(wme, 1, 0))
			window_copy_redraw_lines(wme, data->cy, 1);
	}
	else if (data->lineflag == LINE_SEL_RIGHT_LEFT)
	{
		window_copy_update_cursor(wme, 0, data->cy);
		if (window_copy_update_selection(wme, 1, 0))
			window_copy_redraw_lines(wme, data->cy, 1);
	}
}

static void
window_copy_cursor_down(struct window_mode_entry *wme, int scroll_only)
{
	struct window_copy_mode_data	*data = wme->data;
	struct options			*oo = wme->wp->window->options;
	struct screen			*s = &data->screen;
	u_int				 ox, oy, px, py;
	int				 norectsel;

	norectsel = data->screen.sel == NULL || !data->rectflag;
	oy = screen_hsize(data->backing) + data->cy - data->oy;
	ox = window_copy_find_length(wme, oy);
	if (norectsel && data->cx != ox) {
		data->lastcx = data->cx;
		data->lastsx = ox;
	}

	if (data->lineflag == LINE_SEL_RIGHT_LEFT && oy == data->endsely)
		window_copy_other_end(wme);

	if (scroll_only && options_get_number(oo, "mode-keys") == MODEKEY_VI) {
		if (data->cy > 0)
			window_copy_update_cursor(wme, data->cx, data->cy - 1);
	}

	if (scroll_only || data->cy == screen_size_y(s) - 1) {
		if (norectsel)
			data->cx = data->lastcx;
		window_copy_scroll_up(wme, 1);
		if (scroll_only && data->cy > 0)
			window_copy_redraw_lines(wme, data->cy - 1, 2);
	} else {
		if (norectsel) {
			window_copy_update_cursor(wme, data->lastcx,
			    data->cy + 1);
		} else
			window_copy_update_cursor(wme, data->cx, data->cy + 1);
		if (window_copy_update_selection(wme, 1, 0))
			window_copy_redraw_lines(wme, data->cy - 1, 2);
	}

	if (norectsel) {
		py = screen_hsize(data->backing) + data->cy - data->oy;
		px = window_copy_find_length(wme, py);
		if ((data->cx >= data->lastsx && data->cx != px) ||
		    data->cx > px)
		{
			window_copy_update_cursor(wme, px, data->cy);
			if (window_copy_update_selection(wme, 1, 0))
				window_copy_redraw_lines(wme, data->cy, 1);
		}
	}

	if (data->lineflag == LINE_SEL_LEFT_RIGHT)
	{
		py = screen_hsize(data->backing) + data->cy - data->oy;
		if (data->rectflag)
			px = screen_size_x(data->backing);
		else
			px = window_copy_find_length(wme, py);
		window_copy_update_cursor(wme, px, data->cy);
		if (window_copy_update_selection(wme, 1, 0))
			window_copy_redraw_lines(wme, data->cy, 1);
	}
	else if (data->lineflag == LINE_SEL_RIGHT_LEFT)
	{
		window_copy_update_cursor(wme, 0, data->cy);
		if (window_copy_update_selection(wme, 1, 0))
			window_copy_redraw_lines(wme, data->cy, 1);
	}
}

static void
window_copy_cursor_jump(struct window_mode_entry *wme)
{
	struct window_copy_mode_data	*data = wme->data;
	struct screen			*back_s = data->backing;
	struct grid_reader		 gr;
	u_int				 px, py, oldy, hsize;

	px = data->cx + 1;
	hsize = screen_hsize(back_s);
	py = hsize + data->cy - data->oy;
	oldy = data->cy;

	grid_reader_start(&gr, back_s->grid, px, py);
	if (grid_reader_cursor_jump(&gr, data->jumpchar)) {
		grid_reader_get_cursor(&gr, &px, &py);
		window_copy_acquire_cursor_down(wme, hsize,
		    screen_size_y(back_s), data->oy, oldy, px, py, 0);
	}
}

static void
window_copy_cursor_jump_back(struct window_mode_entry *wme)
{
	struct window_copy_mode_data	*data = wme->data;
	struct screen			*back_s = data->backing;
	struct grid_reader		 gr;
	u_int				 px, py, oldy, hsize;

	px = data->cx;
	hsize = screen_hsize(back_s);
	py = hsize + data->cy - data->oy;
	oldy = data->cy;

	grid_reader_start(&gr, back_s->grid, px, py);
	grid_reader_cursor_left(&gr, 0);
	if (grid_reader_cursor_jump_back(&gr, data->jumpchar)) {
		grid_reader_get_cursor(&gr, &px, &py);
		window_copy_acquire_cursor_up(wme, hsize, data->oy, oldy, px,
		    py);
	}
}

static void
window_copy_cursor_jump_to(struct window_mode_entry *wme)
{
	struct window_copy_mode_data	*data = wme->data;
	struct screen			*back_s = data->backing;
	struct grid_reader		 gr;
	u_int				 px, py, oldy, hsize;

	px = data->cx + 2;
	hsize = screen_hsize(back_s);
	py = hsize + data->cy - data->oy;
	oldy = data->cy;

	grid_reader_start(&gr, back_s->grid, px, py);
	if (grid_reader_cursor_jump(&gr, data->jumpchar)) {
		grid_reader_cursor_left(&gr, 1);
		grid_reader_get_cursor(&gr, &px, &py);
		window_copy_acquire_cursor_down(wme, hsize,
		    screen_size_y(back_s), data->oy, oldy, px, py, 0);
	}
}

static void
window_copy_cursor_jump_to_back(struct window_mode_entry *wme)
{
	struct window_copy_mode_data	*data = wme->data;
	struct options			*oo = wme->wp->window->options;
	struct screen			*back_s = data->backing;
	struct grid_reader		 gr;
	u_int				 px, py, oldy, hsize;
	int				 onemore;

	px = data->cx;
	hsize = screen_hsize(back_s);
	py = hsize + data->cy - data->oy;
	oldy = data->cy;
	onemore = (options_get_number(oo, "mode-keys") != MODEKEY_VI);

	grid_reader_start(&gr, back_s->grid, px, py);
	grid_reader_cursor_left(&gr, 0);
	grid_reader_cursor_left(&gr, 0);
	if (grid_reader_cursor_jump_back(&gr, data->jumpchar)) {
		grid_reader_cursor_right(&gr, 1, 0, onemore);
		grid_reader_get_cursor(&gr, &px, &py);
		window_copy_acquire_cursor_up(wme, hsize, data->oy, oldy, px,
		    py);
	}
}

static void
window_copy_cursor_next_word(struct window_mode_entry *wme,
    const char *separators)
{
	struct window_copy_mode_data	*data = wme->data;
	struct screen			*back_s = data->backing;
	struct grid_reader		 gr;
	u_int				 px, py, oldy, hsize;

	px = data->cx;
	hsize = screen_hsize(back_s);
	py =  hsize + data->cy - data->oy;
	oldy = data->cy;

	grid_reader_start(&gr, back_s->grid, px, py);
	grid_reader_cursor_next_word(&gr, separators);
	grid_reader_get_cursor(&gr, &px, &py);
	window_copy_acquire_cursor_down(wme, hsize, screen_size_y(back_s),
	    data->oy, oldy, px, py, 0);
}

/* Compute the next place where a word ends. */
static void
window_copy_cursor_next_word_end_pos(struct window_mode_entry *wme,
    const char *separators, u_int *ppx, u_int *ppy)
{
	struct window_pane		*wp = wme->wp;
	struct window_copy_mode_data	*data = wme->data;
	struct options			*oo = wp->window->options;
	struct screen			*back_s = data->backing;
	struct grid_reader		 gr;
	u_int				 px, py, hsize;

	px = data->cx;
	hsize = screen_hsize(back_s);
	py =  hsize + data->cy - data->oy;

	grid_reader_start(&gr, back_s->grid, px, py);
	if (options_get_number(oo, "mode-keys") == MODEKEY_VI) {
		if (!grid_reader_in_set(&gr, WHITESPACE))
			grid_reader_cursor_right(&gr, 0, 0, 0);
		grid_reader_cursor_next_word_end(&gr, separators);
		grid_reader_cursor_left(&gr, 1);
	} else
		grid_reader_cursor_next_word_end(&gr, separators);
	grid_reader_get_cursor(&gr, &px, &py);
	*ppx = px;
	*ppy = py;
}

/* Move to the next place where a word ends. */
static void
window_copy_cursor_next_word_end(struct window_mode_entry *wme,
    const char *separators, int no_reset)
{
	struct window_pane		*wp = wme->wp;
	struct window_copy_mode_data	*data = wme->data;
	struct options			*oo = wp->window->options;
	struct screen			*back_s = data->backing;
	struct grid_reader		 gr;
	u_int				 px, py, oldy, hsize;

	px = data->cx;
	hsize = screen_hsize(back_s);
	py =  hsize + data->cy - data->oy;
	oldy = data->cy;

	grid_reader_start(&gr, back_s->grid, px, py);
	if (options_get_number(oo, "mode-keys") == MODEKEY_VI) {
		if (!grid_reader_in_set(&gr, WHITESPACE))
			grid_reader_cursor_right(&gr, 0, 0, 0);
		grid_reader_cursor_next_word_end(&gr, separators);
		grid_reader_cursor_left(&gr, 1);
	} else
		grid_reader_cursor_next_word_end(&gr, separators);
	grid_reader_get_cursor(&gr, &px, &py);
	window_copy_acquire_cursor_down(wme, hsize, screen_size_y(back_s),
	    data->oy, oldy, px, py, no_reset);
}

/* Compute the previous place where a word begins. */
static void
window_copy_cursor_previous_word_pos(struct window_mode_entry *wme,
    const char *separators, u_int *ppx, u_int *ppy)
{
	struct window_copy_mode_data	*data = wme->data;
	struct screen			*back_s = data->backing;
	struct grid_reader		 gr;
	u_int				 px, py, hsize;

	px = data->cx;
	hsize = screen_hsize(back_s);
	py = hsize + data->cy - data->oy;

	grid_reader_start(&gr, back_s->grid, px, py);
	grid_reader_cursor_previous_word(&gr, separators, 0, 1);
	grid_reader_get_cursor(&gr, &px, &py);
	*ppx = px;
	*ppy = py;
}

/* Move to the previous place where a word begins. */
static void
window_copy_cursor_previous_word(struct window_mode_entry *wme,
    const char *separators, int already)
{
	struct window_copy_mode_data	*data = wme->data;
	struct window			*w = wme->wp->window;
	struct screen			*back_s = data->backing;
	struct grid_reader		 gr;
	u_int				 px, py, oldy, hsize;
	int				 stop_at_eol;

	if (options_get_number(w->options, "mode-keys") == MODEKEY_EMACS)
		stop_at_eol = 1;
	else
		stop_at_eol = 0;

	px = data->cx;
	hsize = screen_hsize(back_s);
	py = hsize + data->cy - data->oy;
	oldy = data->cy;

	grid_reader_start(&gr, back_s->grid, px, py);
	grid_reader_cursor_previous_word(&gr, separators, already, stop_at_eol);
	grid_reader_get_cursor(&gr, &px, &py);
	window_copy_acquire_cursor_up(wme, hsize, data->oy, oldy, px, py);
}

static void
window_copy_cursor_prompt(struct window_mode_entry *wme, int direction,
    int start_output)
{
	struct window_copy_mode_data	*data = wme->data;
	struct screen			*s = data->backing;
	struct grid			*gd = s->grid;
	u_int				 end_line;
	u_int				 line = gd->hsize - data->oy + data->cy;
	int				 add, line_flag;

	if (start_output)
		line_flag = GRID_LINE_START_OUTPUT;
	else
		line_flag = GRID_LINE_START_PROMPT;

	if (direction == 0) { /* up */
		add = -1;
		end_line = 0;
	} else { /* down */
		add = 1;
		end_line = gd->hsize + gd->sy - 1;
	}

	if (line == end_line)
		return;
	for (;;) {
		if (line == end_line)
			return;
		line += add;

		if (grid_get_line(gd, line)->flags & line_flag)
			break;
	}

	data->cx = 0;
	if (line > gd->hsize) {
		data->cy = line - gd->hsize;
		data->oy = 0;
	} else {
		data->cy = 0;
		data->oy = gd->hsize - line;
	}

	window_copy_update_selection(wme, 1, 0);
	window_copy_redraw_screen(wme);
}

static void
window_copy_scroll_up(struct window_mode_entry *wme, u_int ny)
{
	struct window_pane		*wp = wme->wp;
	struct window_copy_mode_data	*data = wme->data;
	struct screen			*s = &data->screen;
	struct screen_write_ctx		 ctx;

	if (data->oy < ny)
		ny = data->oy;
	if (ny == 0)
		return;
	data->oy -= ny;
	window_pane_scrollbar_show(wp, 1);

	if (data->searchmark != NULL && !data->timeout)
		window_copy_search_marks(wme, NULL, data->searchregex, 1);
	window_copy_update_selection_view(wme, 0, 0);
	if (window_copy_cursor_line_active(wme)) {
		window_copy_redraw_screen(wme);
		return;
	}
	if (window_copy_line_numbers_active(wme)) {
		if (window_copy_line_number_mode(wme) !=
		    WINDOW_COPY_LINE_NUMBERS_ABSOLUTE) {
			window_copy_redraw_screen(wme);
			return;
		}
		screen_write_start(&ctx, &data->screen);
		screen_write_cursormove(&ctx, 0, 0, 0);
		screen_write_deleteline(&ctx, ny, 8);
		window_copy_write_lines(wme, &ctx, screen_size_y(s) - ny, ny);
		window_copy_write_line(wme, &ctx, 0);
		if (screen_size_y(s) > 1)
			window_copy_write_line(wme, &ctx, 1);
		if (screen_size_y(s) > 3)
			window_copy_write_line(wme, &ctx, screen_size_y(s) - 2);
		if (s->sel != NULL && screen_size_y(s) > ny)
			window_copy_write_line(wme, &ctx, screen_size_y(s) - ny - 1);
		screen_write_cursormove(&ctx,
		    window_copy_cursor_offset(wme, data->cx, screen_size_x(s)),
		    data->cy, 0);
		screen_write_stop(&ctx);
		wp->flags |= (PANE_REDRAW|PANE_REDRAWSCROLLBAR);
		return;
	}

	if (window_pane_scrollbar_overlay_visible(wp))
		screen_write_start(&ctx, &data->screen);
	else
		screen_write_start_pane(&ctx, wp, NULL);
	screen_write_cursormove(&ctx, 0, 0, 0);
	screen_write_deleteline(&ctx, ny, 8);
	window_copy_write_lines(wme, &ctx, screen_size_y(s) - ny, ny);
	window_copy_write_line(wme, &ctx, 0);
	if (screen_size_y(s) > 1)
		window_copy_write_line(wme, &ctx, 1);
	if (screen_size_y(s) > 3)
		window_copy_write_line(wme, &ctx, screen_size_y(s) - 2);
	if (s->sel != NULL && screen_size_y(s) > ny)
		window_copy_write_line(wme, &ctx, screen_size_y(s) - ny - 1);
	screen_write_cursormove(&ctx,
	    window_copy_cursor_offset(wme, data->cx, screen_size_x(s)), data->cy,
	    0);
	screen_write_stop(&ctx);
	window_pane_scrollbar_redraw(wp);
}

static void
window_copy_scroll_down(struct window_mode_entry *wme, u_int ny)
{
	struct window_pane		*wp = wme->wp;
	struct window_copy_mode_data	*data = wme->data;
	struct screen			*s = &data->screen;
	struct screen_write_ctx		 ctx;

	if (ny > screen_hsize(data->backing))
		return;

	if (data->oy > screen_hsize(data->backing) - ny)
		ny = screen_hsize(data->backing) - data->oy;
	if (ny == 0)
		return;
	data->oy += ny;
	window_pane_scrollbar_show(wp, 1);

	if (data->searchmark != NULL && !data->timeout)
		window_copy_search_marks(wme, NULL, data->searchregex, 1);
	window_copy_update_selection_view(wme, 0, 0);
	if (window_copy_cursor_line_active(wme)) {
		window_copy_redraw_screen(wme);
		return;
	}
	if (window_copy_line_numbers_active(wme)) {
		if (window_copy_line_number_mode(wme) !=
		    WINDOW_COPY_LINE_NUMBERS_ABSOLUTE) {
			window_copy_redraw_screen(wme);
			return;
		}
		screen_write_start(&ctx, &data->screen);
		screen_write_cursormove(&ctx, 0, 0, 0);
		screen_write_insertline(&ctx, ny, 8);
		window_copy_write_lines(wme, &ctx, 0, ny);
		if (s->sel != NULL && screen_size_y(s) > ny)
			window_copy_write_line(wme, &ctx, ny);
		else if (ny == 1)
			window_copy_write_line(wme, &ctx, 1);
		screen_write_cursormove(&ctx,
		    window_copy_cursor_offset(wme, data->cx, screen_size_x(s)),
		    data->cy, 0);
		screen_write_stop(&ctx);
		wp->flags |= (PANE_REDRAW|PANE_REDRAWSCROLLBAR);
		return;
	}

	if (window_pane_scrollbar_overlay_visible(wp))
		screen_write_start(&ctx, &data->screen);
	else
		screen_write_start_pane(&ctx, wp, NULL);
	screen_write_cursormove(&ctx, 0, 0, 0);
	screen_write_insertline(&ctx, ny, 8);
	window_copy_write_lines(wme, &ctx, 0, ny);
	if (s->sel != NULL && screen_size_y(s) > ny)
		window_copy_write_line(wme, &ctx, ny);
	else if (ny == 1) /* nuke position */
		window_copy_write_line(wme, &ctx, 1);
	screen_write_cursormove(&ctx, window_copy_cursor_offset(wme, data->cx,
	    screen_size_x(s)), data->cy, 0);
	screen_write_stop(&ctx);
	window_pane_scrollbar_redraw(wp);
}

static void
window_copy_rectangle_set(struct window_mode_entry *wme, int rectflag)
{
	struct window_copy_mode_data	*data = wme->data;
	u_int				 px, py;

	data->selection_uses_cellused = 0;
	data->selection_uses_uri = 0;
	data->rectflag = rectflag;

	py = screen_hsize(data->backing) + data->cy - data->oy;
	px = window_copy_cursor_limit(wme, py, data->rectflag);
	if (data->cx > px)
		window_copy_update_cursor(wme, px, data->cy);

	window_copy_update_selection(wme, 1, 0);
	window_copy_redraw_screen(wme);
}

static void
window_copy_move_mouse(struct mouse_event *m)
{
	struct window_pane		*wp;
	struct window_mode_entry	*wme;
	u_int				 x, y;
	struct window_copy_mode_data	*data;

	wp = cmd_mouse_pane(m, NULL, NULL);
	if (wp == NULL)
		return;
	wme = TAILQ_FIRST(&wp->modes);
	if (wme == NULL)
		return;
	if (wme->mode != &window_copy_mode && wme->mode != &window_view_mode)
		return;

	if (cmd_mouse_at(wp, m, &x, &y, 0) != 0)
		return;

	data = wme->data;
	x = window_copy_cursor_unoffset(wme, x, screen_size_x(&data->screen));
	window_copy_update_cursor(wme, x, y);
}

void
window_copy_start_drag(struct client *c, struct mouse_event *m)
{
	struct window_pane		*wp;
	struct window_mode_entry	*wme;
	struct window_copy_mode_data	*data;
	u_int				 x, y, yg;
	int				 inside_selection, on_start, on_end;

	if (c == NULL)
		return;

	wp = cmd_mouse_pane(m, NULL, NULL);
	if (wp == NULL)
		return;
	wme = TAILQ_FIRST(&wp->modes);
	if (wme == NULL)
		return;
	if (wme->mode != &window_copy_mode && wme->mode != &window_view_mode)
		return;

	if (cmd_mouse_at(wp, m, &x, &y, 1) != 0)
		return;

	c->tty.mouse_drag_update = window_copy_drag_update;
	c->tty.mouse_drag_release = window_copy_drag_release;

	data = wme->data;
	on_start = on_end = 0;
	inside_selection = window_copy_mouse_in_selection(wme, x, y,
	    &on_start, &on_end);
	x = window_copy_cursor_unoffset(wme, x, screen_size_x(&data->screen));
	yg = screen_hsize(data->backing) + y - data->oy;
	if (on_start || on_end || !inside_selection ||
	    x < data->selrx || x > data->endselrx || yg != data->selry) {
		data->lineflag = LINE_SEL_NONE;
		data->selflag = SEL_CHAR;
	}
	switch (data->selflag) {
	case SEL_WORD:
		if (data->separators != NULL) {
			window_copy_update_cursor(wme, x, y);
			window_copy_cursor_previous_word_pos(wme,
			    data->separators, &x, &y);
			y -= screen_hsize(data->backing) - data->oy;
		}
		window_copy_update_cursor(wme, x, y);
		break;
	case SEL_LINE:
		window_copy_update_cursor(wme, 0, y);
		break;
	case SEL_CHAR:
		window_copy_update_cursor(wme, x, y);
		if (!inside_selection)
			window_copy_start_selection(wme);
		else {
			if (on_start)
				data->cursordrag = CURSORDRAG_SEL;
			else if (on_end)
				data->cursordrag = CURSORDRAG_ENDSEL;
			window_copy_update_selection(wme, 1, 0);
		}
		break;
	}

	window_copy_redraw_screen(wme);
	window_copy_drag_update(c, m);
}

static void
window_copy_drag_update(struct client *c, struct mouse_event *m)
{
	struct window_pane		*wp;
	struct window_mode_entry	*wme;
	struct window_copy_mode_data	*data;
	u_int				 x, y, old_cx, old_cy;
	struct timeval			 tv = {
		.tv_usec = WINDOW_COPY_DRAG_REPEAT_TIME
	};

	if (c == NULL)
		return;

	wp = cmd_mouse_pane(m, NULL, NULL);
	if (wp == NULL)
		return;
	wme = TAILQ_FIRST(&wp->modes);
	if (wme == NULL)
		return;
	if (wme->mode != &window_copy_mode && wme->mode != &window_view_mode)
		return;

	data = wme->data;
	evtimer_del(&data->dragtimer);

	if (cmd_mouse_at(wp, m, &x, &y, 0) != 0)
		return;
	x = window_copy_cursor_unoffset(wme, x, screen_size_x(&data->screen));
	old_cx = data->cx;
	old_cy = data->cy;

	window_copy_update_cursor(wme, x, y);
	if (window_copy_update_selection(wme, 1, 0))
		window_copy_redraw_selection(wme, old_cy);
	if (old_cy != data->cy || old_cx == data->cx) {
		if (y == 0) {
			evtimer_add(&data->dragtimer, &tv);
			window_copy_cursor_up(wme, 1);
		} else if (y == screen_size_y(&data->screen) - 1) {
			evtimer_add(&data->dragtimer, &tv);
			window_copy_cursor_down(wme, 1);
		}
	}
}

static void
window_copy_drag_release(struct client *c, struct mouse_event *m)
{
	struct window_pane		*wp;
	struct window_mode_entry	*wme;
	struct window_copy_mode_data	*data;

	if (c == NULL)
		return;

	wp = cmd_mouse_pane(m, NULL, NULL);
	if (wp == NULL)
		return;
	wme = TAILQ_FIRST(&wp->modes);
	if (wme == NULL)
		return;
	if (wme->mode != &window_copy_mode && wme->mode != &window_view_mode)
		return;

	data = wme->data;
	if (window_copy_line_numbers_active(wme))
		window_copy_drag_update(c, m);
	data->cursordrag = CURSORDRAG_NONE;
	evtimer_del(&data->dragtimer);
}

static void
window_copy_jump_to_mark(struct window_mode_entry *wme)
{
	struct window_copy_mode_data	*data = wme->data;
	u_int				 tmx, tmy;

	tmx = data->cx;
	tmy = screen_hsize(data->backing) + data->cy - data->oy;
	data->cx = data->mx;
	if (data->my < screen_hsize(data->backing)) {
		data->cy = 0;
		data->oy = screen_hsize(data->backing) - data->my;
	} else {
		data->cy = data->my - screen_hsize(data->backing);
		data->oy = 0;
	}
	data->mx = tmx;
	data->my = tmy;
	data->showmark = 1;
	window_copy_update_selection(wme, 0, 0);
	window_copy_redraw_screen(wme);
}

/* Scroll up if the cursor went off the visible screen. */
static void
window_copy_acquire_cursor_up(struct window_mode_entry *wme, u_int hsize,
    u_int oy, u_int oldy, u_int px, u_int py)
{
	u_int	cy, yy, ny, nd;

	yy = hsize - oy;
	if (py < yy) {
		ny = yy - py;
		cy = 0;
		nd = 1;
	} else {
		ny = 0;
		cy = py - yy;
		nd = oldy - cy + 1;
	}
	while (ny > 0) {
		window_copy_cursor_up(wme, 1);
		ny--;
	}
	window_copy_update_cursor(wme, px, cy);
	if (window_copy_update_selection(wme, 1, 0))
		window_copy_redraw_lines(wme, cy, nd);
}

/* Scroll down if the cursor went off the visible screen. */
static void
window_copy_acquire_cursor_down(struct window_mode_entry *wme, u_int hsize,
    u_int sy, u_int oy, u_int oldy, u_int px, u_int py, int no_reset)
{
	u_int	cy, yy, ny, nd;

	cy = py - hsize + oy;
	yy = sy - 1;
	if (cy > yy) {
		ny = cy - yy;
		oldy = yy;
		nd = 1;
	} else {
		ny = 0;
		nd = cy - oldy + 1;
	}
	while (ny > 0) {
	  window_copy_cursor_down(wme, 1);
	  ny--;
	}
	if (cy > yy)
		window_copy_update_cursor(wme, px, yy);
	else
		window_copy_update_cursor(wme, px, cy);
	if (window_copy_update_selection(wme, 1, no_reset))
		window_copy_redraw_lines(wme, oldy, nd);
}
