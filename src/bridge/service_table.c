/* SPDX-License-Identifier: BSD-3-Clause */
#include "service_table.h"

#include <string.h>

#include "mac_roman.h"

/* Orders the event copy before the head update, and the head read before
   the event copy, for the producer and the consumer respectively. */
#if defined(__powerpc__) || defined(__ppc__)
#define MEMORY_BARRIER() __asm__ volatile ("sync" ::: "memory")
#else
#define MEMORY_BARRIER() __sync_synchronize()
#endif

/* Copies a C string into a Pascal string buffer; returns 0 if it is too
   long to fit. */
static int copy_pascal(uint8_t *destination, const char *source)
{
    uint32_t length = 0;
    while (source[length]) {
        if (length == AFP_BRIDGE_STRING_SIZE - 1)
            return 0;
        destination[length + 1] = (uint8_t)source[length];
        ++length;
    }
    destination[0] = (uint8_t)length;
    return 1;
}

static int same_pascal(const uint8_t *a, const uint8_t *b)
{
    return a[0] == b[0] && memcmp(a + 1, b + 1, a[0]) == 0;
}

void ServiceTableReset(ServiceTable *table)
{
    uint32_t next_id = table->next_id ? table->next_id : 1;
    uint32_t generation = table->generation;
    memset(table, 0, sizeof(*table));
    table->next_id = next_id;
    table->generation = generation + 1;
}

void ServiceTablePost(ServiceTable *table, uint32_t kind,
    uint32_t interface_index, const char *name, const char *domain)
{
    uint32_t head = table->head;
    if (head - table->tail >= SERVICE_EVENT_QUEUE_SIZE) {
        table->lost = table->lost + 1;
        return;
    }
    ServiceEvent *event = &table->events[head & (SERVICE_EVENT_QUEUE_SIZE - 1)];
    if (!copy_pascal(event->name, name) || !copy_pascal(event->domain, domain)) {
        /* Such a service could not be identified exactly; leave it out.
           DNS-SD labels are at most 63 bytes, so this should not happen. */
        table->producer_flags |= kAFPBridgeNameTooLong;
        return;
    }
    event->kind = kind;
    event->interface_index = interface_index;
    MEMORY_BARRIER();
    table->head = head + 1;
}

void ServiceTablePostError(ServiceTable *table)
{
    table->producer_flags |= kAFPBridgeBrowseError;
}

static ServiceEntry *find_identity(ServiceTable *table, const ServiceEvent *event)
{
    for (uint32_t i = 0; i < table->count; ++i) {
        ServiceEntry *entry = &table->entries[i];
        if (entry->service.interface_index == event->interface_index
            && same_pascal(entry->service.name, event->name)
            && same_pascal(entry->service.domain, event->domain))
            return entry;
    }
    return NULL;
}

static int display_name_used(const ServiceTable *table, const uint8_t *name)
{
    for (uint32_t i = 0; i < table->count; ++i)
        if (same_pascal(table->entries[i].service.display_name, name))
            return 1;
    return 0;
}

/* Sets service->display_name from its UTF-8 name. If another entry already
   shows that name, appends " (2)", " (3)", and so on, shortening the name
   so that the suffix fits. The table holds at most AFP_BRIDGE_MAX_SERVICES
   entries, so a free suffix exists below that bound. */
static void set_display_name(const ServiceTable *table, AFPBridgeService *service)
{
    uint8_t base[AFP_BRIDGE_STRING_SIZE];
    AFPUTF8ToMacRoman(service->name, base, sizeof(base));
    memcpy(service->display_name, base, sizeof(base));
    for (unsigned number = 2; display_name_used(table, service->display_name);
         ++number) {
        char suffix[8];
        unsigned length = 0, digits = 0;
        char reversed[4];
        for (unsigned n = number; n; n /= 10)
            reversed[digits++] = (char)('0' + n % 10);
        suffix[length++] = ' ';
        suffix[length++] = '(';
        while (digits)
            suffix[length++] = reversed[--digits];
        suffix[length++] = ')';

        unsigned keep = base[0];
        if (keep + length > AFP_BRIDGE_STRING_SIZE - 1)
            keep = AFP_BRIDGE_STRING_SIZE - 1 - length;
        memcpy(service->display_name + 1, base + 1, keep);
        memcpy(service->display_name + 1 + keep, suffix, length);
        service->display_name[0] = (uint8_t)(keep + length);
    }
}

static void remove_entry(ServiceTable *table, ServiceEntry *entry)
{
    if (entry->stale)
        --table->stale_count;
    ServiceEntry *end = &table->entries[--table->count];
    memmove(entry, entry + 1, (size_t)((char *)end - (char *)entry));
    ++table->generation;
}

static void apply(ServiceTable *table, const ServiceEvent *event)
{
    ServiceEntry *entry = find_identity(table, event);
    if (event->kind == kServiceEventAdd) {
        if (entry) {
            if (entry->stale) {
                entry->stale = 0;
                --table->stale_count;
            }
            return;
        }
        if (table->count == AFP_BRIDGE_MAX_SERVICES) {
            table->flags |= kAFPBridgeTableFull;
            table->refused = 1;
            return;
        }
        AFPBridgeService *service = &table->entries[table->count].service;
        memset(service, 0, sizeof(*service));
        service->service_id = table->next_id++;
        if (!table->next_id)
            table->next_id = 1;
        service->interface_index = event->interface_index;
        memcpy(service->name, event->name, sizeof(service->name));
        memcpy(service->domain, event->domain, sizeof(service->domain));
        set_display_name(table, service);
        table->entries[table->count].stale = 0;
        ++table->count;
        ++table->generation;
    } else if (event->kind == kServiceEventRemove && entry) {
        remove_entry(table, entry);
    }
}

void ServiceTableDrain(ServiceTable *table)
{
    uint32_t head = table->head;
    MEMORY_BARRIER();
    uint32_t tail = table->tail;
    for (; tail != head; ++tail)
        apply(table, &table->events[tail & (SERVICE_EVENT_QUEUE_SIZE - 1)]);
    MEMORY_BARRIER();
    table->tail = tail;
    table->lost_seen = table->lost;
    if (table->lost_seen)
        table->flags |= kAFPBridgeEventsLost;
    table->flags |= table->producer_flags;
}

int ServiceTableIncomplete(const ServiceTable *table)
{
    return table->lost_seen != 0
        || (table->refused && table->count < AFP_BRIDGE_MAX_SERVICES);
}

void ServiceTableBeginResync(ServiceTable *table)
{
    table->head = 0;
    table->tail = 0;
    table->lost = 0;
    table->lost_seen = 0;
    table->refused = 0;
    for (uint32_t i = 0; i < table->count; ++i)
        table->entries[i].stale = 1;
    table->stale_count = table->count;
}

void ServiceTableEndResync(ServiceTable *table)
{
    for (uint32_t i = table->count; i-- > 0;)
        if (table->entries[i].stale)
            remove_entry(table, &table->entries[i]);
}

void ServiceTableClear(ServiceTable *table)
{
    if (table->count)
        ++table->generation;
    table->count = 0;
    table->stale_count = 0;
    table->refused = 0;
}

void ServiceTableSnapshot(const ServiceTable *table, AFPBridgeSnapshotInfo *info,
    AFPBridgeService *services, uint32_t capacity)
{
    uint32_t count = table->count < capacity ? table->count : capacity;
    for (uint32_t i = 0; i < count; ++i)
        services[i] = table->entries[i].service;
    info->generation = table->generation;
    info->count = count;
    info->total = table->count;
    info->flags = table->flags;
}

const AFPBridgeService *ServiceTableFind(const ServiceTable *table,
    uint32_t service_id)
{
    for (uint32_t i = 0; i < table->count; ++i)
        if (table->entries[i].service.service_id == service_id)
            return &table->entries[i].service;
    return NULL;
}
