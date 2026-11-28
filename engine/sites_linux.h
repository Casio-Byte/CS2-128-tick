/*
 * sites_linux.h - patch tables for the Linux CS2 dedicated server
 * (game/bin/linuxsteamrt64/libengine2.so, game/csgo/bin/linuxsteamrt64/libserver.so,
 *  game/csgo/bin/linuxsteamrt64/libclient.so).
 *
 * EMPTY: the Linux .so files are different binaries from the Windows DLLs, so the
 * Windows tables (sites_1420.h) cannot be used. Until a Linux build has been
 * analysed with tools/v4 and its table added here, the Linux tool refuses to patch
 * and changes nothing.
 *
 * Entry layout when added (same tp_dll / tp_site types as Windows):
 *   static const tp_dll *const TPL_BUILD_XXXX[3] = { &LIBENGINE2_SO, &LIBSERVER_SO, &LIBCLIENT_SO_or_NULL };
 *   then list it in tpl_builds[] / tpl_build_names[] and raise TPL_NBUILDS.
 */
#pragma once
#ifndef TPL_CUSTOM_TABLES
#define TPL_NBUILDS 0
static const tp_dll *const *tpl_builds[1] = { NULL };
static const char *tpl_build_names[1] = { NULL };
#endif
