/* SPDX-License-Identifier: MIT */
/*
 * theme.c - UEI color profile implementation (from UEI-Logg preset 0)
 */

#include "theme.h"

struct uei_color {
	short c256;
	short c8;
};

static const struct uei_color uei_bg_main       = { 17,  COLOR_BLUE    };
static const struct uei_color uei_fg_text       = { 221, COLOR_YELLOW  };
static const struct uei_color uei_border        = { 29,  COLOR_GREEN   };
static const struct uei_color uei_border_active = { 178, COLOR_YELLOW  };
static const struct uei_color uei_title         = { 255, COLOR_WHITE   };
static const struct uei_color uei_label         = { 221, COLOR_YELLOW  };
static const struct uei_color uei_sel_bg        = { 24,  COLOR_BLUE    };
static const struct uei_color uei_sel_fg        = { 208, COLOR_YELLOW  };
static const struct uei_color uei_topbar_bg     = { 250, COLOR_WHITE   };
static const struct uei_color uei_topbar_fg     = { 236, COLOR_BLACK   };
static const struct uei_color uei_phosphor      = { 84,  COLOR_GREEN   };
static const struct uei_color uei_frost         = { 117, COLOR_CYAN    };
static const struct uei_color uei_turquoise     = { 37,  COLOR_CYAN    };
static const struct uei_color uei_neon_new      = { 212, COLOR_MAGENTA };
static const struct uei_color uei_muted_grey    = { 244, COLOR_WHITE   };

static short uei_pick(const struct uei_color *c)
{
	return (COLORS >= 256) ? c->c256 : c->c8;
}

void uei_init_colors(void)
{
	short bg;

	if (!has_colors())
		return;

	start_color();

	bg = uei_pick(&uei_bg_main);

	init_pair(CP_MAIN_BG,       uei_pick(&uei_fg_text),       bg);
	init_pair(CP_TOPBAR,        uei_pick(&uei_topbar_fg),
				    uei_pick(&uei_topbar_bg));
	init_pair(CP_BORDER,        uei_pick(&uei_border),        bg);
	init_pair(CP_BORDER_ACTIVE, uei_pick(&uei_border_active), bg);
	init_pair(CP_TITLE,         uei_pick(&uei_title),         bg);
	init_pair(CP_LABEL,         uei_pick(&uei_label),         bg);
	init_pair(CP_SELECTED,      uei_pick(&uei_sel_fg),
				    uei_pick(&uei_sel_bg));
	init_pair(CP_GROUP,         uei_pick(&uei_title),         bg);
	init_pair(CP_TYPEC,         uei_pick(&uei_phosphor),      bg);
	init_pair(CP_CABLE,         uei_pick(&uei_border_active), bg);
	init_pair(CP_BUS,           uei_pick(&uei_frost),         bg);
	init_pair(CP_SUBNODE,       uei_pick(&uei_turquoise),     bg);
	init_pair(CP_NEW,           uei_pick(&uei_neon_new),      bg);
	init_pair(CP_DISCONNECTED,  uei_pick(&uei_muted_grey),    bg);

	bkgd(COLOR_PAIR(CP_MAIN_BG));
}

attr_t uei_node_attr(const struct usbrep_node *node)
{
	if (node->state == USBREP_STATE_DISCONNECTED)
		return COLOR_PAIR(CP_DISCONNECTED) | A_DIM;
	if (node->state == USBREP_STATE_NEW)
		return COLOR_PAIR(CP_NEW) | A_BOLD;

	switch (node->type) {
	case USBREP_NODE_GROUP:
		return COLOR_PAIR(CP_GROUP) | A_BOLD;
	case USBREP_NODE_TYPEC_PORT:
	case USBREP_NODE_POWER_SUPPLY:
		return COLOR_PAIR(CP_TYPEC) | A_BOLD;
	case USBREP_NODE_TYPEC_CABLE:
	case USBREP_NODE_TYPEC_PLUG:
	case USBREP_NODE_TYPEC_PDO:
	case USBREP_NODE_USB4_RETIMER:
		return COLOR_PAIR(CP_CABLE) | A_BOLD;
	case USBREP_NODE_TYPEC_PARTNER:
	case USBREP_NODE_EXTCON:
		return COLOR_PAIR(CP_TYPEC);
	case USBREP_NODE_USB_BUS:
	case USBREP_NODE_USB_HUB:
	case USBREP_NODE_USB4_DOMAIN:
	case USBREP_NODE_USB4_ROUTER:
		return COLOR_PAIR(CP_BUS) | A_BOLD;
	case USBREP_NODE_USB_INTERFACE:
	case USBREP_NODE_TYPEC_ALTMODE:
		return COLOR_PAIR(CP_SUBNODE);
	default:
		return COLOR_PAIR(CP_MAIN_BG);
	}
}
