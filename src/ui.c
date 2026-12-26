/* SPDX-License-Identifier: MIT */
/*
 * ui.c - Wide UTF-8 ncursesw interactive tree explorer and event loop
 *
 * Uses atomic wnoutrefresh() + doupdate() double-buffering to eliminate
 * flicker during keyboard navigation, hotplug updates, and 1s power ticks.
 */

#include "config.h"
#include "export.h"
#include "hotplug.h"
#include "priv.h"
#include "theme.h"
#include "ui.h"
#include "ui_details.h"
#include "version.h"

#include <ctype.h>
#include <errno.h>
#include <ncursesw/ncurses.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define UI_MAX_DEPTH		32
#define UI_SPLIT_MIN_COLS	72
#define UI_POLL_TIMEOUT_MS	500
#define UI_HOTPLUG_SETTLE_MS	150

struct ui_row {
	struct usbrep_node *node;
	int depth;
	bool is_last;
	uint32_t branch_mask;
};

struct ui_state {
	struct usbrep_tree *tree;
	struct ui_row *rows;
	size_t nr_rows;
	size_t cap_rows;
	size_t selected;
	size_t scroll_top;
	bool detail_focus;
	int detail_scroll;
	int detail_total;
	bool search_mode;
	bool help_mode;
	char filter[USBREP_STR_SHORT];
	char status_msg[USBREP_STR_MED];
};

static bool str_contains_ci(const char *hay, const char *needle)
{
	size_t nlen;

	if (!needle || !needle[0])
		return true;
	if (!hay || !hay[0])
		return false;

	nlen = strlen(needle);
	for (; *hay; hay++) {
		size_t i;

		for (i = 0; i < nlen; i++) {
			unsigned char a = (unsigned char)hay[i];
			unsigned char b = (unsigned char)needle[i];

			if (!a || tolower(a) != tolower(b))
				break;
		}
		if (i == nlen)
			return true;
	}

	return false;
}

static bool node_matches_filter(const struct usbrep_node *node,
				const char *flt)
{
	size_t i;

	if (!flt || !flt[0])
		return true;

	if (str_contains_ci(node->label, flt) ||
	    str_contains_ci(node->id, flt))
		return true;

	if (node->type == USBREP_NODE_USB_INTERFACE &&
	    (str_contains_ci(node->data.iface.driver, flt) ||
	     str_contains_ci(node->data.iface.dev_nodes, flt)))
		return true;

	if ((node->type == USBREP_NODE_USB_DEVICE ||
	     node->type == USBREP_NODE_USB_HUB) &&
	    (str_contains_ci(node->data.usb.driver, flt) ||
	     str_contains_ci(node->data.usb.manufacturer, flt) ||
	     str_contains_ci(node->data.usb.product, flt)))
		return true;

	for (i = 0; i < node->nr_children; i++) {
		if (node_matches_filter(node->children[i], flt))
			return true;
	}

	return false;
}

/* --------------------------------------------------------------------------
 * Tree flattening for visible rows
 * -------------------------------------------------------------------------- */

static int ui_rows_push(struct ui_state *st, struct usbrep_node *node,
			int depth, bool is_last, uint32_t branch_mask)
{
	struct ui_row *tmp;
	size_t new_cap;

	if (st->nr_rows == st->cap_rows) {
		new_cap = st->cap_rows ? st->cap_rows * 2 : 32;
		tmp = realloc(st->rows, new_cap * sizeof(*tmp));
		if (!tmp)
			return -ENOMEM;
		st->rows = tmp;
		st->cap_rows = new_cap;
	}

	st->rows[st->nr_rows].node = node;
	st->rows[st->nr_rows].depth = depth;
	st->rows[st->nr_rows].is_last = is_last;
	st->rows[st->nr_rows].branch_mask = branch_mask;
	st->nr_rows++;
	return 0;
}

static void ui_flatten_node(struct ui_state *st, struct usbrep_node *node,
			    int depth, bool is_last, uint32_t branch_mask)
{
	size_t i;
	size_t visible_children = 0;
	size_t seen = 0;
	uint32_t child_mask;
	bool filtering = (st->filter[0] != '\0');

	if (filtering && !node_matches_filter(node, st->filter))
		return;

	if (ui_rows_push(st, node, depth, is_last, branch_mask) != 0)
		return;

	if ((!node->expanded && !filtering) || node->nr_children == 0)
		return;

	for (i = 0; i < node->nr_children; i++) {
		if (!filtering ||
		    node_matches_filter(node->children[i], st->filter))
			visible_children++;
	}

	child_mask = branch_mask;
	if (depth > 0 && depth <= UI_MAX_DEPTH && !is_last)
		child_mask |= (1u << (depth - 1));

	for (i = 0; i < node->nr_children; i++) {
		bool child_last;

		if (filtering &&
		    !node_matches_filter(node->children[i], st->filter))
			continue;
		seen++;
		child_last = (seen == visible_children);
		ui_flatten_node(st, node->children[i], depth + 1,
				child_last, child_mask);
	}
}

static void ui_rebuild_rows(struct ui_state *st)
{
	size_t i;
	struct usbrep_node *root = st->tree->root;

	st->nr_rows = 0;
	if (!root)
		return;

	for (i = 0; i < root->nr_children; i++) {
		bool is_last = (i + 1 == root->nr_children);

		ui_flatten_node(st, root->children[i], 0, is_last, 0);
	}

	if (st->nr_rows == 0) {
		st->selected = 0;
		st->scroll_top = 0;
	} else if (st->selected >= st->nr_rows) {
		st->selected = st->nr_rows - 1;
	}
}

static ssize_t ui_find_row(const struct ui_state *st,
			   const struct usbrep_node *target)
{
	size_t i;

	for (i = 0; i < st->nr_rows; i++) {
		if (st->rows[i].node == target)
			return (ssize_t)i;
	}
	return -1;
}

/* --------------------------------------------------------------------------
 * Header, footer, and Topology Tree pane rendering
 * -------------------------------------------------------------------------- */

static void draw_header(const struct ui_state *st, int cols)
{
	char right[USBREP_STR_MED];
	int rlen;

	attron(COLOR_PAIR(CP_TOPBAR) | A_BOLD);
	mvhline(0, 0, ' ', cols);
	mvprintw(0, 1, "%s v%s — USB & Cable Explorer",
		 USBREP_NAME, USBREP_VERSION);

	snprintf(right, sizeof(right),
		 "Type-C: %zu | Cables: %zu | Buses: %zu | Devices: %zu",
		 st->tree->nr_typec_ports, st->tree->nr_cables,
		 st->tree->nr_usb_buses, st->tree->nr_usb_devices);
	rlen = (int)strlen(right);
	if (cols - rlen - 2 > 34)
		mvprintw(0, cols - rlen - 1, "%s", right);
	attroff(COLOR_PAIR(CP_TOPBAR) | A_BOLD);
}

static void draw_footer(const struct ui_state *st, int rows, int cols)
{
	attron(COLOR_PAIR(CP_TOPBAR));
	mvhline(rows - 1, 0, ' ', cols);
	if (st->search_mode) {
		char prompt[USBREP_STR_MED];

		snprintf(prompt, sizeof(prompt),
			 "Filter: %s_  (Enter apply, Esc clear)", st->filter);
		mvaddnstr(rows - 1, 1, prompt, cols - 2);
	} else if (st->status_msg[0]) {
		mvaddnstr(rows - 1, 1, st->status_msg, cols - 2);
	} else if (st->filter[0]) {
		char bar[USBREP_STR_LONG];

		snprintf(bar, sizeof(bar),
			 "Filter: \"%s\" (Esc clear) | Tab Focus  "
			 "? Help  r Rescan  e Export  J JSON  q Quit",
			 st->filter);
		mvaddnstr(rows - 1, 1, bar, cols - 2);
	} else {
		mvaddnstr(rows - 1, 1,
			  "↑↓←→ Tree  Tab Focus  / Search  ? Help  "
			  "e Export  J JSON  r Rescan  p Probe  q Quit",
			  cols - 2);
	}
	attroff(COLOR_PAIR(CP_TOPBAR));
}

static void build_tree_prefix(const struct ui_row *r, char *buf, size_t len)
{
	size_t pos = 0;
	int d;

	buf[0] = '\0';
	for (d = 0; d < r->depth; d++) {
		const char *seg;
		int n;

		if (d + 1 == r->depth)
			seg = r->is_last ? "└── " : "├── ";
		else if (d < UI_MAX_DEPTH && (r->branch_mask & (1u << d)))
			seg = "│   ";
		else
			seg = "    ";

		n = snprintf(buf + pos, len - pos, "%s", seg);
		if (n < 0 || (size_t)n >= len - pos)
			break;
		pos += (size_t)n;
	}
}

static void draw_tree_pane(WINDOW *win, struct ui_state *st)
{
	int max_y, max_x;
	int visible_lines;
	size_t i;

	getmaxyx(win, max_y, max_x);
	werase(win);

	wattron(win, COLOR_PAIR(st->detail_focus ?
				CP_BORDER : CP_BORDER_ACTIVE));
	box(win, 0, 0);
	wattroff(win, COLOR_PAIR(st->detail_focus ?
				 CP_BORDER : CP_BORDER_ACTIVE));

	wattron(win, COLOR_PAIR(CP_TITLE) | A_BOLD);
	mvwprintw(win, 0, 2, " Topology Tree ");
	wattroff(win, COLOR_PAIR(CP_TITLE) | A_BOLD);

	visible_lines = max_y - 2;
	if (visible_lines <= 0)
		return;

	if (st->selected < st->scroll_top)
		st->scroll_top = st->selected;
	if (st->selected >= st->scroll_top + (size_t)visible_lines)
		st->scroll_top = st->selected - (size_t)visible_lines + 1;

	for (i = 0; i < (size_t)visible_lines; i++) {
		size_t idx = st->scroll_top + i;
		const struct ui_row *r;
		const struct usbrep_node *node;
		char prefix[256];
		char line[USBREP_STR_LONG + 256 + 16];
		const char *marker;
		const char *tag = "";
		attr_t attr;

		if (idx >= st->nr_rows)
			break;

		r = &st->rows[idx];
		node = r->node;
		build_tree_prefix(r, prefix, sizeof(prefix));

		if (node->nr_children > 0)
			marker = node->expanded ? "▾ " : "▸ ";
		else
			marker = "• ";

		if (node->state == USBREP_STATE_NEW)
			tag = " [NEW]";
		else if (node->state == USBREP_STATE_DISCONNECTED)
			tag = " [unplugged]";

		snprintf(line, sizeof(line), "%s%s%.240s%s",
			 prefix, marker, node->label, tag);

		if (idx == st->selected)
			attr = COLOR_PAIR(CP_SELECTED) | A_BOLD;
		else
			attr = uei_node_attr(node);

		wattron(win, attr);
		if (idx == st->selected)
			mvwhline(win, (int)i + 1, 1, ' ', max_x - 2);
		mvwaddnstr(win, (int)i + 1, 2, line, max_x - 3);
		wattroff(win, attr);
	}

	wnoutrefresh(win);
}

/* --------------------------------------------------------------------------
 * Input handling (Up / Down / Left / Right tree traversal)
 * -------------------------------------------------------------------------- */

static void handle_right_key(struct ui_state *st)
{
	struct usbrep_node *node;

	if (st->nr_rows == 0)
		return;

	node = st->rows[st->selected].node;
	if (node->nr_children == 0)
		return;

	if (!node->expanded) {
		node->expanded = true;
		ui_rebuild_rows(st);
	} else if (st->selected + 1 < st->nr_rows) {
		st->selected++;
	}
}

static void handle_left_key(struct ui_state *st)
{
	struct usbrep_node *node;

	if (st->nr_rows == 0)
		return;

	node = st->rows[st->selected].node;
	if (node->nr_children > 0 && node->expanded) {
		node->expanded = false;
		ui_rebuild_rows(st);
		return;
	}

	if (node->parent && node->parent->type != USBREP_NODE_ROOT) {
		ssize_t pidx = ui_find_row(st, node->parent);

		if (pidx >= 0)
			st->selected = (size_t)pidx;
	}
}

static void handle_toggle_key(struct ui_state *st)
{
	struct usbrep_node *node;

	if (st->nr_rows == 0)
		return;

	node = st->rows[st->selected].node;
	if (node->nr_children == 0)
		return;

	node->expanded = !node->expanded;
	ui_rebuild_rows(st);
}

static void handle_rescan(struct ui_state *st, bool from_hotplug)
{
	struct usbrep_tree fresh;
	struct usbrep_node *sel_node = NULL;
	size_t added = 0;
	size_t removed = 0;
	time_t now;

	if (st->nr_rows > 0 && st->selected < st->nr_rows)
		sel_node = st->rows[st->selected].node;

	if (usbrep_tree_scan(&fresh) != 0) {
		snprintf(st->status_msg, sizeof(st->status_msg),
			 "Rescan failed (out of memory)");
		return;
	}

	now = usbrep_monotonic_sec();
	if (usbrep_tree_merge(st->tree, &fresh, now, &added, &removed) == 0) {
		ui_rebuild_rows(st);
		if (sel_node) {
			ssize_t idx = ui_find_row(st, sel_node);

			if (idx >= 0)
				st->selected = (size_t)idx;
		}
		if (added > 0 || removed > 0) {
			snprintf(st->status_msg, sizeof(st->status_msg),
				 "%s: +%zu connected, %zu unplugged",
				 from_hotplug ? "Hotplug" : "Rescanned",
				 added, removed);
		} else if (!from_hotplug) {
			snprintf(st->status_msg, sizeof(st->status_msg),
				 "Rescanned: %zu Type-C ports, %zu cables, "
				 "%zu USB devices",
				 st->tree->nr_typec_ports,
				 st->tree->nr_cables,
				 st->tree->nr_usb_devices);
		}
	}

	usbrep_tree_free(&fresh);
}

static void sleep_ms(long ms)
{
	struct timespec req;

	req.tv_sec = ms / 1000;
	req.tv_nsec = (ms % 1000) * 1000000L;
	nanosleep(&req, NULL);
}

static void draw_help_overlay(int rows, int cols)
{
	static const char *const lines[] = {
		"Keyboard shortcuts",
		"",
		"↑/↓  k/j     Move selection or scroll Details",
		"←/→  h/l     Collapse/expand or move to parent/child",
		"Enter/Space  Toggle expand / collapse",
		"Tab          Switch Tree / Details focus",
		"[ / ]        Scroll Details without leaving the tree",
		"/            Search and filter the tree",
		"e            Export a timestamped text report",
		"J            Export a timestamped JSON report",
		"r            Rescan sysfs",
		"p            On-demand sudo debugfs probe",
		"?            Toggle this help overlay",
		"q / Esc      Quit, or close help / clear filter",
	};
	int nlines = (int)(sizeof(lines) / sizeof(lines[0]));
	int height = nlines + 2;
	int width = 64;
	int y0;
	int x0;
	int i;
	WINDOW *win;

	if (height > rows - 2)
		height = rows - 2;
	if (width > cols - 2)
		width = cols - 2;
	if (height < 4 || width < 20)
		return;

	y0 = (rows - height) / 2;
	x0 = (cols - width) / 2;
	win = newwin(height, width, y0, x0);
	if (!win)
		return;

	wbkgd(win, COLOR_PAIR(CP_MAIN_BG));
	wattron(win, COLOR_PAIR(CP_BORDER_ACTIVE));
	box(win, 0, 0);
	wattroff(win, COLOR_PAIR(CP_BORDER_ACTIVE));
	wattron(win, COLOR_PAIR(CP_TITLE) | A_BOLD);
	mvwprintw(win, 0, 2, " Help ");
	wattroff(win, COLOR_PAIR(CP_TITLE) | A_BOLD);

	for (i = 0; i < nlines && i + 1 < height - 1; i++) {
		if (i == 0)
			wattron(win, COLOR_PAIR(CP_LABEL) | A_BOLD);
		mvwaddnstr(win, i + 1, 2, lines[i], width - 4);
		if (i == 0)
			wattroff(win, COLOR_PAIR(CP_LABEL) | A_BOLD);
	}

	wrefresh(win);
	delwin(win);
}

/* --------------------------------------------------------------------------
 * Public UI entry point & plain-text dump
 * -------------------------------------------------------------------------- */

int usbrep_ui_run(struct usbrep_tree *tree)
{
	struct ui_state st;
	WINDOW *tree_win = NULL;
	WINDOW *detail_win = NULL;
	int hotplug_fd;
	int prev_rows = -1;
	int prev_cols = -1;
	time_t last_power_tick = 0;
	bool running = true;
	bool need_redraw = true;

	memset(&st, 0, sizeof(st));
	st.tree = tree;
	ui_rebuild_rows(&st);

	hotplug_fd = usbrep_hotplug_open();

	if (!initscr()) {
		usbrep_hotplug_close(hotplug_fd);
		free(st.rows);
		return -EIO;
	}

	cbreak();
	noecho();
	keypad(stdscr, TRUE);
	nodelay(stdscr, TRUE);
	set_escdelay(25);
	curs_set(0);
	uei_init_colors();

	while (running) {
		struct pollfd pfds[2];
		nfds_t nfds = 1;
		int rows, cols;
		int pret;
		time_t now;

		getmaxyx(stdscr, rows, cols);
		if (rows != prev_rows || cols != prev_cols) {
			int body_h = rows - 2;

			if (tree_win) {
				delwin(tree_win);
				tree_win = NULL;
			}
			if (detail_win) {
				delwin(detail_win);
				detail_win = NULL;
			}

			if (body_h > 2 && cols >= UI_SPLIT_MIN_COLS) {
				int left_w = (cols * 56) / 100;
				int right_w = cols - left_w;

				tree_win = newwin(body_h, left_w, 1, 0);
				detail_win = newwin(body_h, right_w, 1, left_w);
			} else if (body_h > 2) {
				tree_win = newwin(body_h, cols, 1, 0);
			}

			if (tree_win)
				wbkgd(tree_win, COLOR_PAIR(CP_MAIN_BG));
			if (detail_win)
				wbkgd(detail_win, COLOR_PAIR(CP_MAIN_BG));

			prev_rows = rows;
			prev_cols = cols;
			erase();
			need_redraw = true;
		}

		if (need_redraw) {
			const struct usbrep_node *sel =
				st.nr_rows > 0 ? st.rows[st.selected].node :
						 NULL;

			draw_header(&st, cols);
			draw_footer(&st, rows, cols);
			wnoutrefresh(stdscr);

			if (tree_win)
				draw_tree_pane(tree_win, &st);
			if (detail_win)
				st.detail_total = usbrep_ui_draw_details(
					detail_win, sel, st.detail_scroll,
					st.detail_focus);
			doupdate();
			if (st.help_mode)
				draw_help_overlay(rows, cols);
			need_redraw = false;
		}

		pfds[0].fd = STDIN_FILENO;
		pfds[0].events = POLLIN;
		pfds[0].revents = 0;

		if (hotplug_fd >= 0) {
			pfds[1].fd = hotplug_fd;
			pfds[1].events = POLLIN;
			pfds[1].revents = 0;
			nfds = 2;
		}

		pret = poll(pfds, nfds, UI_POLL_TIMEOUT_MS);

		now = usbrep_monotonic_sec();
		if (usbrep_tree_expire_new(st.tree, now))
			need_redraw = true;
		if (now != last_power_tick) {
			last_power_tick = now;
			usbrep_tree_refresh_power(st.tree);
			need_redraw = true;
		}

		if (st.nr_rows > 0 &&
		    st.rows[st.selected].node->state == USBREP_STATE_NEW)
			need_redraw = true;

		if (pret < 0) {
			if (errno == EINTR)
				need_redraw = true;
			continue;
		}

		if (nfds == 2 && (pfds[1].revents & POLLIN)) {
			if (usbrep_hotplug_drain(hotplug_fd)) {
				sleep_ms(UI_HOTPLUG_SETTLE_MS);
				usbrep_hotplug_drain(hotplug_fd);
				handle_rescan(&st, true);
				need_redraw = true;
			}
		}

		if (!(pfds[0].revents & POLLIN))
			continue;

		for (;;) {
			int ch = getch();

			if (ch == ERR)
				break;

			st.status_msg[0] = '\0';
			need_redraw = true;

			if (st.help_mode) {
				if (ch == '?' || ch == 27 || ch == '\n' ||
				    ch == '\r' || ch == KEY_ENTER)
					st.help_mode = false;
				else if (ch == 'q' || ch == 'Q')
					running = false;
				continue;
			}

			if (st.search_mode) {
				size_t flen = strlen(st.filter);

				if (ch == 27) {
					st.filter[0] = '\0';
					st.search_mode = false;
					ui_rebuild_rows(&st);
					st.detail_scroll = 0;
				} else if (ch == '\n' || ch == '\r' ||
					   ch == KEY_ENTER) {
					st.search_mode = false;
				} else if (ch == KEY_BACKSPACE || ch == 127 ||
					   ch == 8) {
					if (flen > 0) {
						st.filter[flen - 1] = '\0';
						ui_rebuild_rows(&st);
						st.detail_scroll = 0;
					}
				} else if (ch >= 32 && ch < 127 &&
					   flen + 1 < sizeof(st.filter)) {
					st.filter[flen] = (char)ch;
					st.filter[flen + 1] = '\0';
					ui_rebuild_rows(&st);
					st.detail_scroll = 0;
				}
				continue;
			}

			switch (ch) {
			case 'q':
			case 'Q':
				running = false;
				break;
			case 27:
				if (st.filter[0]) {
					st.filter[0] = '\0';
					ui_rebuild_rows(&st);
					st.detail_scroll = 0;
				} else {
					running = false;
				}
				break;
			case '?':
				st.help_mode = true;
				st.search_mode = false;
				break;
			case '\t':
				if (detail_win)
					st.detail_focus = !st.detail_focus;
				break;
			case '/':
				st.search_mode = true;
				st.detail_focus = false;
				break;
			case '[':
				if (st.detail_scroll > 0)
					st.detail_scroll--;
				break;
			case ']':
				if (st.detail_scroll + 1 < st.detail_total)
					st.detail_scroll++;
				break;
			case 'e':
			case 'E':
			case 'J': {
				char path[USBREP_STR_MED];
				bool json = (ch == 'J');

				if (usbrep_export_report(st.tree, json, path,
							 sizeof(path)) == 0)
					snprintf(st.status_msg,
						 sizeof(st.status_msg),
						 "Exported report: %.96s",
						 path);
				else
					snprintf(st.status_msg,
						 sizeof(st.status_msg),
						 "Failed to export report.");
				break;
			}
			case KEY_UP:
			case 'k':
				if (st.detail_focus) {
					if (st.detail_scroll > 0)
						st.detail_scroll--;
				} else if (st.selected > 0) {
					st.selected--;
					st.detail_scroll = 0;
				}
				break;
			case KEY_DOWN:
			case 'j':
				if (st.detail_focus) {
					if (st.detail_scroll + 1 <
					    st.detail_total)
						st.detail_scroll++;
				} else if (st.selected + 1 < st.nr_rows) {
					st.selected++;
					st.detail_scroll = 0;
				}
				break;
			case KEY_RIGHT:
			case 'l':
				if (!st.detail_focus) {
					handle_right_key(&st);
					st.detail_scroll = 0;
				}
				break;
			case KEY_LEFT:
			case 'h':
				if (!st.detail_focus) {
					handle_left_key(&st);
					st.detail_scroll = 0;
				}
				break;
			case '\n':
			case '\r':
			case KEY_ENTER:
			case ' ':
				if (!st.detail_focus) {
					handle_toggle_key(&st);
					st.detail_scroll = 0;
				}
				break;
			case KEY_HOME:
			case 'g':
				if (st.detail_focus) {
					st.detail_scroll = 0;
				} else {
					st.selected = 0;
					st.detail_scroll = 0;
				}
				break;
			case KEY_END:
			case 'G':
				if (st.detail_focus) {
					if (st.detail_total > 1)
						st.detail_scroll =
							st.detail_total - 1;
				} else if (st.nr_rows > 0) {
					st.selected = st.nr_rows - 1;
					st.detail_scroll = 0;
				}
				break;
			case KEY_PPAGE:
				if (st.detail_focus) {
					st.detail_scroll =
						(st.detail_scroll > 10) ?
						st.detail_scroll - 10 : 0;
				} else {
					st.selected = (st.selected > 10) ?
						      st.selected - 10 : 0;
					st.detail_scroll = 0;
				}
				break;
			case KEY_NPAGE:
				if (st.detail_focus) {
					st.detail_scroll += 10;
					if (st.detail_total > 0 &&
					    st.detail_scroll >=
					    st.detail_total)
						st.detail_scroll =
							st.detail_total - 1;
				} else if (st.nr_rows > 0) {
					st.selected += 10;
					if (st.selected >= st.nr_rows)
						st.selected = st.nr_rows - 1;
					st.detail_scroll = 0;
				}
				break;
			case 'r':
			case 'R':
				handle_rescan(&st, false);
				break;
			case 'p':
			case 'P':
				if (st.nr_rows > 0) {
					usbrep_priv_probe_typec(
						st.rows[st.selected].node,
						st.status_msg,
						sizeof(st.status_msg));
					prev_rows = -1;
				}
				break;
			case KEY_RESIZE:
				prev_rows = -1;
				break;
			default:
				break;
			}

			if (!running)
				break;
		}
	}

	if (tree_win)
		delwin(tree_win);
	if (detail_win)
		delwin(detail_win);
	endwin();
	usbrep_hotplug_close(hotplug_fd);
	free(st.rows);
	return 0;
}
