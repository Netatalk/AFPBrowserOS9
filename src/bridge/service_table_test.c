/* Host test for the service table and Mac OS Roman conversion.
   SPDX-License-Identifier: BSD-3-Clause */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "mac_roman.h"
#include "service_table.h"

AFP_BRIDGE_CHECK_LAYOUT();

static ServiceTable table;
static AFPBridgeSnapshotInfo info;
static AFPBridgeService services[AFP_BRIDGE_MAX_SERVICES];

static int pascal_is(const uint8_t *pascal, const char *expected)
{
    return pascal[0] == strlen(expected)
        && memcmp(pascal + 1, expected, pascal[0]) == 0;
}

static void snapshot(void)
{
    ServiceTableDrain(&table);
    ServiceTableSnapshot(&table, &info, services, AFP_BRIDGE_MAX_SERVICES);
}

static void add(uint32_t interface_index, const char *name)
{
    ServiceTablePost(&table, kServiceEventAdd, interface_index, name, "local.");
}

static void removed(uint32_t interface_index, const char *name)
{
    ServiceTablePost(&table, kServiceEventRemove, interface_index, name, "local.");
}

static void test_mac_roman(void)
{
    uint8_t utf8[64], mac[64];
    const char *input = "Daniel\xE2\x80\x99s Mac \xC3\xA9\xF0\x9F\x98\x80!";
    utf8[0] = (uint8_t)strlen(input);
    memcpy(utf8 + 1, input, utf8[0]);
    AFPUTF8ToMacRoman(utf8, mac, sizeof(mac));
    /* U+2019 -> 0xD5, U+00E9 -> 0x8E, U+1F600 -> '?' */
    assert(pascal_is(mac, "Daniel\xD5s Mac \x8E?!"));

    AFPUTF8ToMacRoman(utf8, mac, 4);
    assert(pascal_is(mac, "Dan"));
}

static void test_identity(void)
{
    ServiceTableReset(&table);
    add(2, "Alpha");
    add(2, "Beta");
    add(2, "Alpha");
    add(3, "Alpha");
    snapshot();
    assert(info.count == 3 && info.total == 3 && info.flags == 0);
    assert(pascal_is(services[0].name, "Alpha") && services[0].interface_index == 2);
    assert(pascal_is(services[1].display_name, "Beta"));
    assert(pascal_is(services[2].domain, "local.") && services[2].interface_index == 3);
    uint32_t beta = services[1].service_id;
    uint32_t generation = info.generation;
    assert(services[0].service_id && beta != services[0].service_id);

    removed(2, "Alpha");
    removed(9, "Gamma");
    ServiceTableDrain(&table);
    ServiceTableSnapshot(&table, &info, services, 1);
    assert(info.count == 1 && info.total == 2 && info.generation != generation);
    assert(services[0].service_id == beta);
    assert(ServiceTableFind(&table, beta) != NULL);

    /* A reset keeps ids unique for the fragment's lifetime. */
    ServiceTableReset(&table);
    assert(ServiceTableFind(&table, beta) == NULL);
    add(2, "Beta");
    snapshot();
    assert(info.total == 1 && services[0].service_id > beta);

    /* A remove and an add of the same name give a new id. */
    uint32_t first = services[0].service_id;
    removed(2, "Beta");
    add(2, "Beta");
    snapshot();
    assert(info.total == 1 && services[0].service_id != first);
}

static void test_display_names(void)
{
    ServiceTableReset(&table);
    /* Names that differ only in characters Mac OS Roman lacks convert
       alike, as does one name seen on two interfaces. */
    add(0, "Server \xF0\x9F\x98\x80");
    add(0, "Server \xF0\x9F\x8D\x8E");
    add(0, "Server ?");
    add(1, "Server ?");
    snapshot();
    assert(info.total == 4);
    assert(pascal_is(services[0].display_name, "Server ?"));
    assert(pascal_is(services[1].display_name, "Server ? (2)"));
    assert(pascal_is(services[2].display_name, "Server ? (3)"));
    assert(pascal_is(services[3].display_name, "Server ? (4)"));

    /* The suffix stays with its entry; a freed suffix is reused. */
    removed(0, "Server \xF0\x9F\x98\x80");
    add(0, "Server \xE2\x98\x83");
    snapshot();
    assert(pascal_is(services[0].display_name, "Server ? (2)"));
    assert(pascal_is(services[3].display_name, "Server ?"));

    /* A 63-byte name is shortened to make room for the suffix. */
    char long_name[64];
    memset(long_name, 'L', 63);
    long_name[63] = '\0';
    ServiceTableReset(&table);
    add(0, long_name);
    add(1, long_name);
    snapshot();
    assert(info.total == 2 && services[0].display_name[0] == 63);
    assert(services[1].display_name[0] == 63);
    assert(memcmp(services[1].display_name + 61, "(2)", 3) == 0);
    assert(services[1].display_name[60] == ' ' && services[1].display_name[59] == 'L');
}

static void test_bounds(void)
{
    ServiceTableReset(&table);
    char long_name[80];
    memset(long_name, 'x', sizeof(long_name) - 1);
    long_name[sizeof(long_name) - 1] = '\0';
    add(2, long_name);
    snapshot();
    assert(info.flags == kAFPBridgeNameTooLong && info.total == 0);
    assert(!ServiceTableIncomplete(&table));

    /* One more event than the queue holds: the last is lost. */
    ServiceTableReset(&table);
    char name[16];
    for (unsigned i = 0; i < SERVICE_EVENT_QUEUE_SIZE + 1; ++i) {
        snprintf(name, sizeof(name), "Server %u", i);
        add(1, name);
    }
    snapshot();
    assert(info.total == AFP_BRIDGE_MAX_SERVICES);
    assert(info.flags == (kAFPBridgeEventsLost | kAFPBridgeTableFull));
    assert(ServiceTableIncomplete(&table));

    ServiceTablePostError(&table);
    snapshot();
    assert(info.flags & kAFPBridgeBrowseError);
}

static void test_full_table(void)
{
    ServiceTableReset(&table);
    char name[16];
    for (unsigned i = 0; i < AFP_BRIDGE_MAX_SERVICES + 1; ++i) {
        snprintf(name, sizeof(name), "Server %u", i);
        add(1, name);
    }
    snapshot();
    assert(info.total == AFP_BRIDGE_MAX_SERVICES && info.flags == kAFPBridgeTableFull);
    /* Full, so a refused service could not fit yet. */
    assert(!ServiceTableIncomplete(&table));
    removed(1, "Server 0");
    snapshot();
    assert(info.total == AFP_BRIDGE_MAX_SERVICES - 1 && ServiceTableIncomplete(&table));
}

static void test_resync(void)
{
    ServiceTableReset(&table);
    add(0, "Alpha");
    add(0, "Beta");
    add(0, "Gamma");
    snapshot();
    uint32_t alpha = services[0].service_id, gamma = services[2].service_id;
    uint32_t generation = info.generation;

    /* Events queued before the browse stopped are discarded. */
    add(0, "Stray");
    ServiceTableBeginResync(&table);
    snapshot();
    assert(info.total == 3 && info.generation == generation);
    assert(table.stale_count == 3);

    /* The new browse reports Alpha and Gamma again, and Delta for the
       first time. Beta stays stale until the resync ends. */
    add(0, "Gamma");
    add(0, "Delta");
    add(0, "Alpha");
    snapshot();
    assert(info.total == 4 && table.stale_count == 1);
    assert(ServiceTableFind(&table, alpha) && ServiceTableFind(&table, gamma));

    /* A stale entry can also be removed outright. */
    ServiceTableEndResync(&table);
    snapshot();
    assert(info.total == 3 && table.stale_count == 0);
    assert(services[0].service_id == alpha && pascal_is(services[0].name, "Alpha"));
    assert(services[1].service_id == gamma);
    assert(pascal_is(services[2].name, "Delta"));

    ServiceTableBeginResync(&table);
    removed(0, "Delta");
    snapshot();
    assert(info.total == 2 && table.stale_count == 2);
    ServiceTableEndResync(&table);
    snapshot();
    assert(info.total == 0);

    /* Resync clears the incomplete conditions. */
    for (unsigned i = 0; i < SERVICE_EVENT_QUEUE_SIZE + 1; ++i)
        removed(0, "Nothing");
    snapshot();
    assert(ServiceTableIncomplete(&table));
    ServiceTableBeginResync(&table);
    assert(!ServiceTableIncomplete(&table));
    snapshot();
    assert(!ServiceTableIncomplete(&table) && (info.flags & kAFPBridgeEventsLost));

    /* Clear empties the table but leaves queued events to be applied. */
    add(0, "Alpha");
    snapshot();
    generation = info.generation;
    add(0, "Beta");
    ServiceTableClear(&table);
    snapshot();
    assert(info.total == 1 && pascal_is(services[0].name, "Beta"));
    assert(info.generation != generation);
}

static void test_export_names(void)
{
    static const char *const names[] = {
        AFP_BRIDGE_EXPORT_START_BROWSE, AFP_BRIDGE_EXPORT_SNAPSHOT,
        AFP_BRIDGE_EXPORT_START_RESOLVE, AFP_BRIDGE_EXPORT_POLL_RESOLVE,
        AFP_BRIDGE_EXPORT_CANCEL_RESOLVE, AFP_BRIDGE_EXPORT_STOP_BROWSE,
        AFP_BRIDGE_EXPORT_VERIFY,
    };
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
        assert((unsigned char)names[i][0] == strlen(names[i] + 1));
}

int main(void)
{
    test_export_names();
    test_mac_roman();
    test_identity();
    test_display_names();
    test_bounds();
    test_full_table();
    test_resync();
    puts("service table tests passed");
    return 0;
}
