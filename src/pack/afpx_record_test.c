/* Host test for afpx_record.c. Run by scripts/build.sh.
   SPDX-License-Identifier: BSD-3-Clause */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "afpx_record.h"

static unsigned get16(const uint8_t *p, size_t offset)
{
    return (unsigned)p[offset] << 8 | p[offset + 1];
}

static int parse(const char *text, uint8_t ip[4], uint16_t *port)
{
    unsigned char pascal[256];
    pascal[0] = (unsigned char)strlen(text);
    memcpy(pascal + 1, text, pascal[0]);
    return afpx_parse_ipv4(pascal, ip, port);
}

int main(void)
{
    uint8_t ip[4];
    uint16_t port;
    assert(parse("128.0.10.1", ip, &port) == 0);
    assert(ip[0] == 128 && ip[1] == 0 && ip[2] == 10 && ip[3] == 1 && port == 548);
    assert(parse("192.168.0.239:10548", ip, &port) == 0 && port == 10548);
    const char *bad[] = { "", "1.2.3", "1.2.3.4.5", "256.0.0.1", "1.2.3.4:",
        "1.2.3.4:0", "1.2.3.4:65536", "1..3.4", "1.2.3.4 ", "host:548" };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; ++i)
        assert(parse(bad[i], ip, &port) != 0);

    /* Apple TN1111's alternate-address example: 128.0.10.1, port 548. */
    const uint8_t tn1111[] = { 0x00, 0x01, 0x08, 0x02, 0x80, 0x00, 0x0a, 0x01, 0x02, 0x24 };
    const unsigned char server[] = "\x13" "Daniels-MacBook-Pro";
    uint8_t record[kAFPXMaxRecordSize];
    assert(parse("128.0.10.1", ip, &port) == 0);
    size_t length = afpx_build_interactive(record, server, ip, port, kAFPXEncryptPassword);

    assert(length == get16(record, kAFPXLength));
    assert(memcmp(record + kAFPXMedia, "afpm", 4) == 0);
    assert(get16(record, kAFPXFlags) == 0x8080);
    assert(get16(record, kAFPXUAMType) == 3);
    assert(get16(record, kAFPXExtendedFlags) == 1);

    unsigned empty = get16(record, kAFPXZoneNameOffset);
    assert(empty >= kAFPXHeaderSize && record[empty] == 0);
    const size_t empty_fields[] = { kAFPXVolNameOffset, kAFPXUserNameOffset,
        kAFPXUserPasswordOffset, kAFPXVolPasswordOffset, kAFPXUAMNameOffset };
    for (size_t i = 0; i < sizeof empty_fields / sizeof *empty_fields; ++i)
        assert(get16(record, empty_fields[i]) == empty);

    unsigned name = get16(record, kAFPXServerNameOffset);
    assert(memcmp(record + name, server, server[0] + 1u) == 0);
    unsigned alternate = get16(record, kAFPXAlternateAddressOffset);
    assert(alternate % 2 == 0 && alternate + sizeof tn1111 == length);
    assert(memcmp(record + alternate, tn1111, sizeof tn1111) == 0);
    assert(length <= kAFPXMaxRecordSize);

    const unsigned char longest[] = "\x1f" "0123456789012345678901234567890";
    assert(afpx_build_interactive(record, longest, ip, port, 3) <= kAFPXMaxRecordSize);
    assert(afpx_build_interactive(record, (const unsigned char *)"\0", ip, port, 3) == 0);
    assert(afpx_build_interactive(record, (const unsigned char *)"\x20", ip, port, 3) == 0);

    printf("afpx_record: %zu-byte record matches TN1111 layout\n", length);
    return 0;
}
