/* SPDX-License-Identifier: MIT */
/*
 * ui_details.h - Scrollable contextual Details pane renderer
 */

#ifndef USBREP_UI_DETAILS_H
#define USBREP_UI_DETAILS_H

#include "usbrep.h"

#include <ncursesw/ncurses.h>
#include <stdbool.h>

/**
 * usbrep_ui_draw_details - Render the scrollable Details pane for a node
 * @win:           Destination ncurses WINDOW
 * @node:          Selected topology tree node (may be NULL if tree is empty)
 * @scroll_offset: First virtual content line to display (0 = top)
 * @focused:       True if the Details pane currently has keyboard focus
 *
 * Stages all updates via wnoutrefresh(); caller invokes doupdate().
 *
 * Return: Total number of virtual content lines rendered for @node.
 */
int usbrep_ui_draw_details(WINDOW *win, const struct usbrep_node *node,
			   int scroll_offset, bool focused);

#endif /* USBREP_UI_DETAILS_H */
