/*
 * Connect: resolve the selected service and mount it with AppleShare.
 * SPDX-License-Identifier: BSD-3-Clause
 */
#ifndef AFP_CONNECT_H
#define AFP_CONNECT_H

#include <Multiverse.h>

#include "afp_bridge.h"

/* Resource IDs, in the range the Chooser package owns. */
enum {
    kConnectProgressDialogID = -4080, /* 'DLOG'/'DITL': resolving */
    kConnectErrorAlertID = -4079,     /* 'ALRT'/'DITL': ^0 message, ^1 detail */
    kConnectStringsID = -4080         /* 'STR#': messages, see connect.c */
};

/* ConnectService's result when AppleShare Client 3.7.2 or later is
   missing. Outside the bridge's and Mac OS's ranges. */
enum { kConnectErrNoAppleShare = -66101 };

/* The bridge's resolve exports, as routine descriptors. */
typedef struct ConnectBridge {
    UniversalProcPtr start_resolve;
    UniversalProcPtr poll_resolve;
    UniversalProcPtr cancel_resolve;
} ConnectBridge;

/* Checks for AppleShare Client, resolves service with a cancellable
   progress dialog, and mounts it interactively: AppleShare shows its login
   dialog and volume list. Returns noErr when a volume was mounted or was
   already mounted, userCanceledErr when the user cancelled, or the error:
   kConnectErrNoAppleShare, a bridge status, or AppleShare's result.
   Shows nothing itself; pass the result to ConnectReport. */
long ConnectService(const ConnectBridge *bridge, const AFPBridgeService *service);

/* Tells the user why connecting to service failed. Silent for noErr,
   userCanceledErr, and an already mounted volume. */
void ConnectReport(const AFPBridgeService *service, long error);

#endif
