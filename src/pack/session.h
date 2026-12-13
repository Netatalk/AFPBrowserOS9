/*
 * The Chooser session: the bridge fragment, its browse, and the list rows.
 * SPDX-License-Identifier: BSD-3-Clause
 */
#ifndef AFP_SESSION_H
#define AFP_SESSION_H

#include <Multiverse.h>

/* Loads the bridge from this RDEV's data fork and starts browsing. Does
   nothing if the session is already open; records any failure for the
   list to show. */
void SessionOpen(void);

/* fillListMsg: replaces the list's rows with the bridge's current
   services, sorted by name, with none selected. The first fill after
   SessionOpen waits briefly for replies. */
void SessionFillList(ListHandle list);

/* Refresh: asks the listed services to confirm they are still present,
   waits up to about three seconds for the answers, then refills the list
   last passed to SessionFillList. Leaves the list alone if its rows have
   not changed; otherwise keeps the selected service selected if it is
   still listed. */
void SessionRefresh(void);

/* selectMsg: records the service a row shows. Returns an error for a row
   that shows no service (a status row), which keeps it unselected. Does
   not call the List Manager. */
OSErr SessionSelectRow(long row);

/* deselectMsg: forgets the selection if this row shows it. Does not call
   the List Manager. */
void SessionDeselectRow(long row);

/* Connect: resolves the selected service and mounts it with AppleShare
   (connect.c), then reports any failure. Refills the list if the service
   has gone. */
void SessionConnect(void);

/* Stops browsing and closes the fragment. Safe to call when not open. */
void SessionClose(void);

#endif
