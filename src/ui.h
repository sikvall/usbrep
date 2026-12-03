/* SPDX-License-Identifier: MIT */
/*
 * ui.h - Interactive wide-UTF-8 ncurses tree explorer interface
 */

#ifndef USBREP_UI_H
#define USBREP_UI_H

#include "usbrep.h"

/**
 * usbrep_ui_run - Launch the interactive ncursesw USB & cable explorer
 * @tree: Initialized USB/Type-C topology tree (may be rescanned in-place)
 *
 * Initializes ncursesw in UTF-8 mode, renders the navigable tree and details
 * inspector, handles Up/Down/Left/Right traversal and live rescanning, and
 * restores the terminal state cleanly on exit.
 *
 * Return: 0 on normal exit, negative errno-style value on UI init failure.
 */
int usbrep_ui_run(struct usbrep_tree *tree);

/**
 * usbrep_tree_dump - Print a plain-text UTF-8 tree summary to stdout
 * @tree: Initialized USB/Type-C topology tree
 *
 * Useful for non-interactive inspection, scripting, or quick diagnostics.
 */
void usbrep_tree_dump(const struct usbrep_tree *tree);

#endif /* USBREP_UI_H */
