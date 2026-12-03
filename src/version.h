/* SPDX-License-Identifier: MIT */
/*
 * version.h - Single source of truth for usbrep release and build metadata
 *
 * The configure script extracts USBREP_NAME and USBREP_VERSION directly from
 * this header so the binary, Makefile, and distribution packages always match.
 */

#ifndef USBREP_VERSION_H
#define USBREP_VERSION_H

#define USBREP_NAME		"usbrep"
#define USBREP_VERSION_MAJOR	0
#define USBREP_VERSION_MINOR	1
#define USBREP_VERSION_PATCH	0
#define USBREP_VERSION		"0.1.0"

#define USBREP_AUTHOR		"Täpp Anders Sikvall <anders@sikvall.se>"
#define USBREP_LICENSE		"MIT"

#ifndef USBREP_BUILD_DATE
#define USBREP_BUILD_DATE	__DATE__ " " __TIME__
#endif

#endif /* USBREP_VERSION_H */
