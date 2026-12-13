/*
 * Bounded AFP service table fed by a notifier-safe event queue.
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * DNS-SD browse callbacks run at Open Transport notifier time. They call
 * only ServiceTablePost and ServiceTablePostError, which copy the event into
 * a fixed ring without allocating memory or calling the Toolbox. Foreground
 * bridge calls drain the ring into the table. There is exactly one producer
 * (notifier time) and one consumer (foreground): the producer alone writes
 * head, lost, and producer_flags, and the consumer alone writes tail. Only
 * ServiceTableReset and ServiceTableBeginResync, which run while no browse
 * exists, write the producer's fields from the foreground.
 */
#ifndef AFP_SERVICE_TABLE_H
#define AFP_SERVICE_TABLE_H

#include "afp_bridge.h"

#define SERVICE_EVENT_QUEUE_SIZE 64u /* a power of two */

enum {
    kServiceEventAdd = 1,
    kServiceEventRemove = 2
};

typedef struct ServiceEvent {
    uint32_t kind;
    uint32_t interface_index;
    uint8_t name[AFP_BRIDGE_STRING_SIZE];
    uint8_t domain[AFP_BRIDGE_STRING_SIZE];
} ServiceEvent;

typedef struct ServiceEntry {
    AFPBridgeService service;
    uint32_t stale; /* listed before a resync and not yet reported again */
} ServiceEntry;

typedef struct ServiceTable {
    /* Notifier queue. */
    volatile uint32_t head;
    volatile uint32_t tail;
    volatile uint32_t lost;           /* events refused because the ring was full */
    volatile uint32_t producer_flags; /* kAFPBridgeNameTooLong, kAFPBridgeBrowseError */
    ServiceEvent events[SERVICE_EVENT_QUEUE_SIZE];

    /* Foreground state. */
    uint32_t lost_seen;   /* lost, as of the last drain */
    uint32_t refused;     /* a full table refused an add since the last resync */
    uint32_t next_id;     /* survives ServiceTableReset */
    uint32_t generation;
    uint32_t flags;       /* kAFPBridgeHistoryFlags bits */
    uint32_t stale_count;
    uint32_t count;
    ServiceEntry entries[AFP_BRIDGE_MAX_SERVICES];
} ServiceTable;

/* Foreground, with no producer running. Empties the queue and the table
   and clears the flags; service ids keep increasing. */
void ServiceTableReset(ServiceTable *table);

/* Notifier-safe. name and domain are C strings from DNS-SD. */
void ServiceTablePost(ServiceTable *table, uint32_t kind,
    uint32_t interface_index, const char *name, const char *domain);

/* Notifier-safe. Records a browse error reported by DNS-SD. */
void ServiceTablePostError(ServiceTable *table);

/* Foreground. Applies queued events to the table. An add for a known
   identity confirms a stale entry; an add the full table cannot hold sets
   kAFPBridgeTableFull and is remembered until the next resync. */
void ServiceTableDrain(ServiceTable *table);

/* Foreground, after a drain. Nonzero if the table may be missing services:
   events were lost, or a full table refused an add and now has room. */
int ServiceTableIncomplete(const ServiceTable *table);

/* Foreground, with no producer running: between stopping one browse and
   starting the next. Empties the queue, marks every entry stale, and clears
   the conditions ServiceTableIncomplete reports. */
void ServiceTableBeginResync(ServiceTable *table);

/* Foreground. Removes the entries still stale. */
void ServiceTableEndResync(ServiceTable *table);

/* Foreground. Removes every entry. Leaves the queue to the producer. */
void ServiceTableClear(ServiceTable *table);

/* Foreground. Copies up to capacity entries, in arrival order. Sets the
   generation, count, total, and flags fields of info. */
void ServiceTableSnapshot(const ServiceTable *table, AFPBridgeSnapshotInfo *info,
    AFPBridgeService *services, uint32_t capacity);

/* Foreground. Returns the current entry with this id, or NULL. */
const AFPBridgeService *ServiceTableFind(const ServiceTable *table,
    uint32_t service_id);

#endif
