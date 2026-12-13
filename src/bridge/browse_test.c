/* Host test for the browse controller, with a fake DNS-SD and network.
   SPDX-License-Identifier: BSD-3-Clause */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "browse.h"

/* The fake platform. "present" stands for mDNS's cache: a new browse
   reports every present service, as mDNS does from its cache. */
#define MAX_PRESENT 48
static struct {
    int running;
    int starts, stops;
    int32_t start_result;
    int32_t address_result;
    uint32_t address;
    uint32_t ticks;
    uint32_t verify_window;
    unsigned verify_count;   /* answers BrowsePlatformVerify ages */
    unsigned verify_pending; /* aged answers still waiting */
    unsigned present_count;
    char present[MAX_PRESENT][16];
} fake;

int32_t BrowsePlatformStart(void)
{
    assert(!fake.running);
    ++fake.starts;
    if (fake.start_result)
        return fake.start_result;
    fake.running = 1;
    return 0;
}

void BrowsePlatformStop(void)
{
    assert(fake.running);
    ++fake.stops;
    fake.running = 0;
}

int32_t BrowsePlatformAddress(uint32_t *address)
{
    if (fake.address_result)
        return fake.address_result;
    *address = fake.address;
    return 0;
}

uint32_t BrowsePlatformVerify(uint32_t window)
{
    assert(fake.running);
    fake.verify_window = window;
    fake.verify_pending = fake.verify_count;
    return fake.verify_count;
}

uint32_t BrowsePlatformVerifying(uint32_t window)
{
    assert(window == fake.verify_window);
    return fake.verify_pending;
}

uint32_t BrowsePlatformTicks(void)
{
    return fake.ticks;
}

static AFPBridgeSnapshotInfo info;
static AFPBridgeService services[AFP_BRIDGE_MAX_SERVICES];

static void appear(const char *name)
{
    assert(fake.present_count < MAX_PRESENT);
    snprintf(fake.present[fake.present_count++], sizeof(fake.present[0]), "%s", name);
    if (fake.running)
        BrowsePost(kServiceEventAdd, 0, name, "local.");
}

static void disappear(const char *name)
{
    for (unsigned i = 0; i < fake.present_count; ++i) {
        if (strcmp(fake.present[i], name) == 0) {
            memmove(fake.present[i], fake.present[i + 1],
                (fake.present_count - i - 1) * sizeof(fake.present[0]));
            --fake.present_count;
            break;
        }
    }
    if (fake.running)
        BrowsePost(kServiceEventRemove, 0, name, "local.");
}

/* mDNS answers a new browse from its cache at its next mDNS_Execute. */
static void replay_cache(void)
{
    assert(fake.running);
    for (unsigned i = 0; i < fake.present_count; ++i)
        BrowsePost(kServiceEventAdd, 0, fake.present[i], "local.");
}

static void snapshot(void)
{
    assert(BrowseUpdate() == kAFPBridgeNoErr);
    BrowseSnapshot(&info, services, AFP_BRIDGE_MAX_SERVICES);
}

static uint32_t id_of(const char *name)
{
    for (uint32_t i = 0; i < info.count; ++i)
        if (services[i].name[0] == strlen(name)
            && memcmp(services[i].name + 1, name, services[i].name[0]) == 0)
            return services[i].service_id;
    return 0;
}

static void reset_fake(void)
{
    BrowseStop(); /* kAFPBridgeErrState when not browsing */
    memset(&fake, 0, sizeof(fake));
    fake.address = 0xC0A80002u;
    fake.ticks = 1000;
}

static void test_lifecycle(void)
{
    reset_fake();
    assert(BrowseUpdate() == kAFPBridgeErrState);
    fake.start_result = -65540;
    assert(BrowseStart() == -65540);
    assert(BrowseUpdate() == kAFPBridgeErrState);
    fake.start_result = 0;

    appear("Alpha");
    assert(BrowseStart() == kAFPBridgeNoErr);
    assert(BrowseStart() == kAFPBridgeErrState);
    replay_cache();
    appear("Beta");
    snapshot();
    assert(info.total == 2 && info.flags == 0 && info.restarts == 0);
    assert(info.ipv4_address == 0xC0A80002u);
    uint32_t alpha = id_of("Alpha");
    assert(alpha && BrowseFind(alpha));

    disappear("Alpha");
    snapshot();
    assert(info.total == 1 && !BrowseFind(alpha));

    assert(BrowseStop() == kAFPBridgeNoErr);
    assert(!fake.running && fake.stops == 1);
    assert(BrowseStop() == kAFPBridgeErrState);
    assert(BrowseUpdate() == kAFPBridgeErrState);
    assert(!BrowseFind(id_of("Beta")));
}

static void test_overflow(void)
{
    reset_fake();
    assert(BrowseStart() == kAFPBridgeNoErr);
    appear("Alpha");
    appear("Beta");
    snapshot();
    uint32_t alpha = id_of("Alpha"), beta = id_of("Beta");

    /* A burst larger than the queue while nobody drains: Gamma's add is
       among the lost events, and Beta goes. */
    disappear("Beta");
    for (unsigned i = 0; i < SERVICE_EVENT_QUEUE_SIZE; ++i) {
        BrowsePost(kServiceEventRemove, 0, "Flap", "local.");
    }
    appear("Gamma");
    snapshot();
    assert(info.restarts == 1 && (info.flags & kAFPBridgeResyncing));
    assert(info.flags & kAFPBridgeEventsLost);
    assert(fake.stops == 1 && fake.starts == 2 && fake.running);
    /* Until mDNS replays its cache, the old entries stay listed. */
    assert(info.total == 1 && id_of("Alpha") == alpha);

    replay_cache();
    snapshot();
    assert(info.total == 2 && id_of("Alpha") == alpha && id_of("Gamma"));
    assert(info.restarts == 1);

    fake.ticks += AFP_BRIDGE_RESYNC_TICKS;
    snapshot();
    assert(!(info.flags & kAFPBridgeResyncing) && info.restarts == 1);
    assert(info.total == 2 && id_of("Alpha") == alpha && !id_of("Beta"));
    assert(!BrowseFind(beta));
}

static void test_stale_purge(void)
{
    reset_fake();
    assert(BrowseStart() == kAFPBridgeNoErr);
    appear("Alpha");
    appear("Beta");
    snapshot();
    /* Beta vanishes silently, as when its remove was among lost events. */
    fake.present_count = 1;
    for (unsigned i = 0; i <= SERVICE_EVENT_QUEUE_SIZE; ++i)
        BrowsePost(kServiceEventRemove, 0, "Flap", "local.");
    snapshot();
    replay_cache();
    fake.ticks += AFP_BRIDGE_RESYNC_TICKS - 1;
    snapshot();
    assert(info.total == 2 && (info.flags & kAFPBridgeResyncing));
    fake.ticks += 1;
    snapshot();
    assert(info.total == 1 && id_of("Alpha") && !id_of("Beta"));
}

static void test_full_table(void)
{
    reset_fake();
    assert(BrowseStart() == kAFPBridgeNoErr);
    char name[16];
    for (unsigned i = 0; i < AFP_BRIDGE_MAX_SERVICES + 2; ++i) {
        snprintf(name, sizeof(name), "Server %u", i);
        appear(name);
    }
    snapshot();
    assert(info.total == AFP_BRIDGE_MAX_SERVICES && (info.flags & kAFPBridgeTableFull));
    assert(info.restarts == 0);
    uint32_t kept = id_of("Server 5");

    /* Two entries go: the two refused services can now be listed. */
    disappear("Server 0");
    disappear("Server 1");
    snapshot();
    assert(info.restarts == 1 && info.total == AFP_BRIDGE_MAX_SERVICES - 2);
    replay_cache();
    snapshot();
    assert(info.total == AFP_BRIDGE_MAX_SERVICES);
    assert(id_of("Server 32") && id_of("Server 33") && id_of("Server 5") == kept);
    fake.ticks += AFP_BRIDGE_RESYNC_TICKS;
    snapshot();
    assert(info.total == AFP_BRIDGE_MAX_SERVICES && info.restarts == 1);
    assert(!(info.flags & kAFPBridgeResyncing));
}

static void test_network(void)
{
    reset_fake();
    assert(BrowseStart() == kAFPBridgeNoErr);
    appear("Alpha");
    appear("Beta");
    snapshot();
    uint32_t alpha = id_of("Alpha");

    /* TCP/IP closes: the table empties, and the browse keeps running. */
    fake.address_result = -3201;
    snapshot();
    assert(info.total == 0 && (info.flags & kAFPBridgeNetworkDown));
    assert(info.ipv4_address == 0 && fake.running && info.restarts == 0);
    BrowsePost(kServiceEventAdd, 0, "Alpha", "local.");
    snapshot();
    assert(info.total == 0);

    /* A configured interface without an address counts as down. */
    fake.address_result = 0;
    fake.address = 0;
    snapshot();
    assert(info.total == 0 && (info.flags & kAFPBridgeNetworkDown));

    /* TCP/IP returns: restart, so mDNS reports everything again. */
    fake.address = 0xC0A80002u;
    snapshot();
    assert(!(info.flags & kAFPBridgeNetworkDown) && info.restarts == 1);
    replay_cache();
    snapshot();
    assert(info.total == 2 && id_of("Alpha") != alpha);

    /* A new address: entries stay listed until the window ends; those
       reported again keep their ids. */
    alpha = id_of("Alpha");
    fake.address = 0x0A000005u;
    snapshot();
    assert(info.restarts == 2 && info.total == 2 && info.ipv4_address == 0x0A000005u);
    disappear("Beta");
    appear("Gamma");
    replay_cache();
    fake.ticks += AFP_BRIDGE_RESYNC_TICKS;
    snapshot();
    assert(info.total == 2 && id_of("Alpha") == alpha && id_of("Gamma") && !id_of("Beta"));
}

static void test_restart_failure(void)
{
    reset_fake();
    assert(BrowseStart() == kAFPBridgeNoErr);
    appear("Alpha");
    snapshot();

    fake.start_result = -65539;
    fake.address = 0x0A000005u;
    snapshot();
    assert(!fake.running && info.restarts == 1);
    assert((info.flags & (kAFPBridgeNotBrowsing | kAFPBridgeBrowseError))
        == (kAFPBridgeNotBrowsing | kAFPBridgeBrowseError));
    assert(info.total == 1);

    /* Each call retries; the window still ends on time. */
    snapshot();
    assert(!fake.running && fake.starts == 3);
    fake.start_result = 0;
    snapshot();
    assert(fake.running && !(info.flags & kAFPBridgeNotBrowsing));
    replay_cache();
    fake.ticks += AFP_BRIDGE_RESYNC_TICKS;
    snapshot();
    assert(info.total == 1 && info.restarts == 1);

    /* A failed restart that never recovers drops entries it cannot confirm. */
    fake.start_result = -65539;
    fake.address = 0x0A000006u;
    snapshot();
    fake.ticks += AFP_BRIDGE_RESYNC_TICKS;
    snapshot();
    assert(info.total == 0 && (info.flags & kAFPBridgeNotBrowsing));
    int stops = fake.stops;
    assert(BrowseStop() == kAFPBridgeNoErr && fake.stops == stops);
    fake.start_result = 0;
}

static void test_verify(void)
{
    reset_fake();
    assert(BrowseVerify() == kAFPBridgeErrState);
    assert(BrowseStart() == kAFPBridgeNoErr);

    /* Nothing cached: nothing to wait for. */
    assert(BrowseVerify() == kAFPBridgeNoErr);
    snapshot();
    assert(!(info.flags & kAFPBridgeVerifying));

    appear("Alpha");
    appear("Beta");
    appear("Gamma");
    snapshot();
    uint32_t alpha = id_of("Alpha");

    /* Beta vanished without a goodbye. Alpha and Gamma answer; Beta's
       record expires and mDNS reports its removal in the same pass. */
    fake.verify_count = 3;
    assert(BrowseVerify() == kAFPBridgeNoErr);
    assert(fake.verify_window == AFP_BRIDGE_VERIFY_TICKS);
    snapshot();
    assert(info.total == 3 && (info.flags & kAFPBridgeVerifying));
    fake.verify_pending = 1; /* Alpha and Gamma answered */
    snapshot();
    assert(info.flags & kAFPBridgeVerifying);
    fake.verify_pending = 0;
    disappear("Beta");
    snapshot();
    assert(!(info.flags & kAFPBridgeVerifying));
    assert(info.total == 2 && id_of("Alpha") == alpha && !id_of("Beta"));

    /* Verification ends at the deadline even if mDNS still waits. */
    fake.verify_count = 2;
    assert(BrowseVerify() == kAFPBridgeNoErr);
    fake.ticks += AFP_BRIDGE_VERIFY_MAX_TICKS - 1;
    snapshot();
    assert(info.flags & kAFPBridgeVerifying);
    fake.ticks += 1;
    snapshot();
    assert(!(info.flags & kAFPBridgeVerifying));

    /* No verification while the network is down; going down ends one. */
    assert(BrowseVerify() == kAFPBridgeNoErr);
    fake.address_result = -3201;
    snapshot();
    assert(!(info.flags & kAFPBridgeVerifying));
    fake.verify_window = 0;
    assert(BrowseVerify() == kAFPBridgeNoErr && fake.verify_window == 0);
    fake.address_result = 0;

    /* Stopping ends a verification. */
    snapshot();
    assert(BrowseVerify() == kAFPBridgeNoErr);
    assert(BrowseStop() == kAFPBridgeNoErr);
    assert(BrowseStart() == kAFPBridgeNoErr);
    snapshot();
    assert(!(info.flags & kAFPBridgeVerifying));
}

int main(void)
{
    test_lifecycle();
    test_overflow();
    test_stale_purge();
    test_full_table();
    test_network();
    test_restart_failure();
    test_verify();
    reset_fake();
    puts("browse controller tests passed");
    return 0;
}
