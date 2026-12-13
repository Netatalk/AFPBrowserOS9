/* Host test for the resolve controller, with a fake mDNS cache.
   SPDX-License-Identifier: BSD-3-Clause */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "browse.h"
#include "resolve.h"

/* The fake platform. "cache" stands for mDNS's cache: what the hooks find
   whether or not a question is running, as for answers mDNS already holds. */
static struct {
    uint32_t ticks;
    int service_questions, address_questions; /* running */
    int service_starts, address_starts, stops;
    int32_t start_service_result, start_address_result;
    int srv_cached;
    char target[64];
    uint16_t port;
    uint32_t addresses[RESOLVE_MAX_ADDRESSES + 2];
    uint32_t address_count;
    int32_t network_result;
    uint32_t local_address, netmask;
    char last_name[64];
} fake;

uint32_t BrowsePlatformTicks(void)
{
    return fake.ticks;
}

int32_t ResolvePlatformStartService(const AFPBridgeService *service)
{
    assert(!fake.service_questions && !fake.address_questions);
    ++fake.service_starts;
    memcpy(fake.last_name, service->name + 1, service->name[0]);
    fake.last_name[service->name[0]] = 0;
    if (fake.start_service_result)
        return fake.start_service_result;
    fake.service_questions = 1;
    return 0;
}

int ResolvePlatformFindService(uint8_t *host, uint16_t *port)
{
    assert(fake.service_questions);
    if (!fake.srv_cached)
        return 0;
    host[0] = (uint8_t)strlen(fake.target);
    memcpy(host + 1, fake.target, host[0]);
    *port = fake.port;
    return 1;
}

int32_t ResolvePlatformStartAddress(void)
{
    assert(fake.service_questions && !fake.address_questions);
    ++fake.address_starts;
    if (fake.start_address_result)
        return fake.start_address_result;
    fake.address_questions = 1;
    return 0;
}

uint32_t ResolvePlatformFindAddresses(uint32_t *addresses, uint32_t capacity)
{
    assert(fake.address_questions);
    uint32_t count = fake.address_count < capacity ? fake.address_count : capacity;
    memcpy(addresses, fake.addresses, count * sizeof(*addresses));
    return count;
}

void ResolvePlatformStop(void)
{
    ++fake.stops;
    fake.service_questions = fake.address_questions = 0;
}

int32_t ResolvePlatformNetwork(uint32_t *address, uint32_t *netmask)
{
    if (fake.network_result)
        return fake.network_result;
    *address = fake.local_address;
    *netmask = fake.netmask;
    return 0;
}

/* Network byte order, whatever the host's. */
static uint32_t ip(unsigned a, unsigned b, unsigned c, unsigned d)
{
    uint8_t bytes[4] = { (uint8_t)a, (uint8_t)b, (uint8_t)c, (uint8_t)d };
    uint32_t address;
    memcpy(&address, bytes, 4);
    return address;
}

static AFPBridgeService make_service(uint32_t id, const char *name)
{
    AFPBridgeService service;
    memset(&service, 0, sizeof(service));
    service.service_id = id;
    service.name[0] = (uint8_t)strlen(name);
    memcpy(service.name + 1, name, service.name[0]);
    memcpy(service.domain, "\006local.", 7);
    return service;
}

static void reset(void)
{
    ResolveCancel();
    memset(&fake, 0, sizeof(fake));
    fake.ticks = 1000;
    fake.local_address = ip(192, 168, 0, 12);
    fake.netmask = ip(255, 255, 255, 0);
    strcpy(fake.target, "server.local.");
    fake.port = 548;
}

static void add_address(uint32_t address)
{
    fake.addresses[fake.address_count++] = address;
}

static AFPBridgeResolveResult result;

static int32_t poll(const AFPBridgeService *current)
{
    memset(&result, 0xAA, sizeof(result));
    return ResolvePoll(current, &result);
}

static void test_answer_from_cache(void)
{
    reset();
    AFPBridgeService service = make_service(7, "Server");
    fake.srv_cached = 1;
    fake.port = 10548;
    add_address(ip(192, 168, 0, 239));
    assert(ResolveStart(&service) == kAFPBridgeNoErr);
    assert(strcmp(fake.last_name, "Server") == 0);
    assert(ResolveServiceId() == 7);
    assert(poll(&service) == kAFPBridgeNoErr);
    assert(result.service_id == 7);
    assert(result.ipv4_address == ip(192, 168, 0, 239));
    assert(result.port == 10548 && result.reserved == 0);
    assert(result.host[0] == strlen("server.local.")
        && memcmp(result.host + 1, "server.local.", result.host[0]) == 0);
    assert(!fake.service_questions && !fake.address_questions);
    /* A finished resolve keeps its status, even if the service goes. */
    assert(poll(NULL) == kAFPBridgeNoErr && result.port == 10548);
    assert(ResolveServiceId() == 7);
}

static void test_answers_arrive(void)
{
    reset();
    AFPBridgeService service = make_service(3, "Server");
    assert(ResolveStart(&service) == kAFPBridgeNoErr);
    assert(poll(&service) == kAFPBridgePending);
    fake.ticks += 30;
    fake.srv_cached = 1;
    assert(poll(&service) == kAFPBridgePending);
    assert(fake.address_starts == 1 && fake.address_questions);
    fake.ticks += 30;
    assert(poll(&service) == kAFPBridgePending);
    assert(fake.address_starts == 1);
    add_address(ip(192, 168, 0, 20));
    assert(poll(&service) == kAFPBridgeNoErr);
    assert(result.ipv4_address == ip(192, 168, 0, 20) && result.port == 548);
}

static void test_timeout_without_srv(void)
{
    reset();
    AFPBridgeService service = make_service(3, "Gone");
    assert(ResolveStart(&service) == kAFPBridgeNoErr);
    fake.ticks += AFP_BRIDGE_RESOLVE_TICKS - 1;
    assert(poll(&service) == kAFPBridgePending);
    fake.ticks += 1;
    assert(poll(&service) == kAFPBridgeErrTimeout);
    assert(!fake.service_questions);
    assert(poll(&service) == kAFPBridgeErrTimeout);
}

static void test_no_ipv4(void)
{
    /* An IPv6-only server: an SRV record, but no A record. */
    reset();
    AFPBridgeService service = make_service(3, "Six");
    fake.srv_cached = 1;
    assert(ResolveStart(&service) == kAFPBridgeNoErr);
    assert(poll(&service) == kAFPBridgePending);
    fake.ticks += AFP_BRIDGE_RESOLVE_TICKS;
    assert(poll(&service) == kAFPBridgeErrNoIPv4);
    assert(!fake.service_questions && !fake.address_questions);

    /* Only unusable addresses count as none. */
    reset();
    fake.srv_cached = 1;
    add_address(ip(0, 0, 0, 0));
    add_address(ip(127, 0, 0, 1));
    assert(ResolveStart(&service) == kAFPBridgeNoErr);
    fake.ticks += AFP_BRIDGE_RESOLVE_TICKS;
    assert(poll(&service) == kAFPBridgeErrNoIPv4);
}

static void test_service_removed(void)
{
    reset();
    AFPBridgeService service = make_service(3, "Server");
    assert(ResolveStart(&service) == kAFPBridgeNoErr);
    assert(poll(&service) == kAFPBridgePending);
    assert(poll(NULL) == kAFPBridgeErrNoSuchService);
    assert(!fake.service_questions);
    /* Even if its answers turn up later. */
    fake.srv_cached = 1;
    add_address(ip(192, 168, 0, 20));
    assert(poll(&service) == kAFPBridgeErrNoSuchService);

    /* Another entry in its place is not the same service. */
    reset();
    assert(ResolveStart(&service) == kAFPBridgeNoErr);
    AFPBridgeService other = make_service(4, "Server");
    assert(poll(&other) == kAFPBridgeErrNoSuchService);

    reset();
    assert(ResolveStart(NULL) == kAFPBridgeErrNoSuchService);
    assert(fake.service_starts == 0 && ResolveServiceId() == 0);
}

static void test_cancel_and_restart(void)
{
    reset();
    AFPBridgeService first = make_service(3, "First");
    AFPBridgeService second = make_service(4, "Second");
    assert(poll(&first) == kAFPBridgeErrState);
    assert(ResolveStart(&first) == kAFPBridgeNoErr);
    ResolveCancel();
    assert(!fake.service_questions && ResolveServiceId() == 0);
    assert(poll(&first) == kAFPBridgeErrState);
    ResolveCancel(); /* nothing to cancel */

    /* Starting again replaces a running resolve. */
    assert(ResolveStart(&first) == kAFPBridgeNoErr);
    fake.srv_cached = 1;
    assert(poll(&first) == kAFPBridgePending && fake.address_questions);
    assert(ResolveStart(&second) == kAFPBridgeNoErr);
    assert(fake.service_questions && !fake.address_questions);
    assert(strcmp(fake.last_name, "Second") == 0 && ResolveServiceId() == 4);
    assert(poll(&first) == kAFPBridgeErrNoSuchService);

    /* A finished resolve is forgotten by the next start or a cancel. */
    reset();
    fake.srv_cached = 1;
    add_address(ip(192, 168, 0, 20));
    assert(ResolveStart(&first) == kAFPBridgeNoErr);
    assert(poll(&first) == kAFPBridgeNoErr);
    int stops = fake.stops;
    ResolveCancel();
    assert(fake.stops == stops); /* no question was running */
    assert(poll(&first) == kAFPBridgeErrState);
}

static void test_platform_errors(void)
{
    reset();
    AFPBridgeService service = make_service(3, "Server");
    fake.start_service_result = -65539;
    assert(ResolveStart(&service) == -65539);
    assert(ResolveServiceId() == 0 && poll(&service) == kAFPBridgeErrState);

    reset();
    fake.srv_cached = 1;
    fake.start_address_result = -65539;
    assert(ResolveStart(&service) == kAFPBridgeNoErr);
    assert(poll(&service) == -65539);
    assert(!fake.service_questions);
}

static void test_ticks_wrap(void)
{
    reset();
    AFPBridgeService service = make_service(3, "Server");
    fake.ticks = 0xFFFFFFF0u;
    assert(ResolveStart(&service) == kAFPBridgeNoErr);
    fake.ticks += 0x20; /* wraps */
    assert(poll(&service) == kAFPBridgePending);
    fake.ticks += AFP_BRIDGE_RESOLVE_TICKS;
    assert(poll(&service) == kAFPBridgeErrTimeout);
}

static void test_choose_address(void)
{
    uint32_t local = ip(192, 168, 0, 12), mask = ip(255, 255, 255, 0);
    uint32_t link_local = ip(169, 254, 3, 4), other = ip(10, 0, 0, 5);
    uint32_t same = ip(192, 168, 0, 200), loopback = ip(127, 0, 0, 1);

    uint32_t a[] = { link_local, other, same };
    assert(ResolveChooseAddress(a, 3, local, mask) == same);
    uint32_t b[] = { link_local, other };
    assert(ResolveChooseAddress(b, 2, local, mask) == other);
    uint32_t c[] = { loopback, link_local };
    assert(ResolveChooseAddress(c, 2, local, mask) == link_local);
    uint32_t d[] = { 0, loopback };
    assert(ResolveChooseAddress(d, 2, local, mask) == 0);
    assert(ResolveChooseAddress(a, 0, local, mask) == 0);
    /* Without a local address or netmask, no subnet preference. */
    uint32_t e[] = { link_local, same, other };
    assert(ResolveChooseAddress(e, 3, 0, 0) == same);
    /* 169.254 is only link-local with 254 in the second octet. */
    uint32_t f[] = { ip(169, 1, 2, 3), other };
    assert(ResolveChooseAddress(f, 2, local, mask) == ip(169, 1, 2, 3));

    /* Through a resolve, and without a network. */
    reset();
    AFPBridgeService service = make_service(3, "Server");
    fake.srv_cached = 1;
    add_address(link_local);
    add_address(other);
    add_address(same);
    assert(ResolveStart(&service) == kAFPBridgeNoErr);
    assert(poll(&service) == kAFPBridgeNoErr && result.ipv4_address == same);

    reset();
    fake.srv_cached = 1;
    fake.network_result = -3201;
    add_address(link_local);
    add_address(same);
    assert(ResolveStart(&service) == kAFPBridgeNoErr);
    assert(poll(&service) == kAFPBridgeNoErr && result.ipv4_address == same);

    /* More addresses than the controller considers. */
    reset();
    fake.srv_cached = 1;
    for (unsigned i = 0; i < RESOLVE_MAX_ADDRESSES + 2; ++i)
        add_address(ip(10, 0, 1, i + 1));
    assert(ResolveStart(&service) == kAFPBridgeNoErr);
    assert(poll(&service) == kAFPBridgeNoErr && result.ipv4_address == ip(10, 0, 1, 1));
}

int main(void)
{
    test_answer_from_cache();
    test_answers_arrive();
    test_timeout_without_srv();
    test_no_ipv4();
    test_service_removed();
    test_cancel_and_restart();
    test_platform_errors();
    test_ticks_wrap();
    test_choose_address();
    printf("resolve: all tests passed\n");
    return 0;
}
