/* SPDX-License-Identifier: MIT */
/*
 * theme.h - UEI color profile definitions for usbrep ncursesw UI
 *
 * Adopted from UEI-Logg (preset 0: "UEI-tema") with 256-color and 8-color
 * terminal fallbacks.
 */

#ifndef USBREP_THEME_H
#define USBREP_THEME_H

#include "usbrep.h"

#include <ncursesw/ncurses.h>

enum ui_color_pair {
	CP_MAIN_BG = 1,
	CP_TOPBAR,
	CP_BORDER,
	CP_BORDER_ACTIVE,
	CP_TITLE,
	CP_LABEL,
	CP_SELECTED,
	CP_GROUP,
	CP_TYPEC,
	CP_CABLE,
	CP_BUS,
	CP_SUBNODE,
	CP_NEW,
	CP_DISCONNECTED,
};

/**
 * uei_init_colors - Initialize ncurses color pairs using the UEI palette
 */
void uei_init_colors(void);

/**
 * uei_node_attr - Return ncurses display attributes for a topology tree node
 * @node: Tree node to style
 *
 * Return: Combined COLOR_PAIR() and attribute flags (A_BOLD / A_DIM).
 */
attr_t uei_node_attr(const struct usbrep_node *node);

#endif /* USBREP_THEME_H */
