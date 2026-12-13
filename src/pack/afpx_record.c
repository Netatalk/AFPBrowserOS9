/*
 * AppleShare Client AFPXVolMountInfo records for interactive mounting.
 * SPDX-License-Identifier: BSD-3-Clause
 */
#include "afpx_record.h"

#include <string.h>

enum {
    kAppleShareMedia = 0x6166706d, /* 'afpm' */
    kVolMountExtendedFlags = 0x0080,
    kVolMountInteract = 0x8000,
    kAlternateAddressUsed = 0x0001,
    kAlternateAddressVersion = 0x00,
    kAFPTagTypeIPPort = 0x02,
    kAFPTagLengthIPPort = 0x08,
    kDefaultNBPInterval = 7,
    kDefaultNBPCount = 5
};

static void put16(uint8_t *p, unsigned value)
{
    p[0] = value >> 8;
    p[1] = value;
}

static int parse_number(const unsigned char **p, const unsigned char *end,
                        unsigned long limit, unsigned long *value)
{
    const unsigned char *start = *p;
    unsigned long n = 0;
    while (*p < end && **p >= '0' && **p <= '9') {
        n = n * 10 + (unsigned)(**p - '0');
        if (n > limit)
            return -1;
        ++*p;
    }
    *value = n;
    return *p == start ? -1 : 0;
}

int afpx_parse_ipv4(const unsigned char *text, uint8_t ip[4], uint16_t *port)
{
    const unsigned char *p = text + 1;
    const unsigned char *end = p + text[0];
    unsigned long value;
    for (int i = 0; i < 4; ++i) {
        if (i && (p == end || *p++ != '.'))
            return -1;
        if (parse_number(&p, end, 255, &value))
            return -1;
        ip[i] = (uint8_t)value;
    }
    *port = kAFPXDefaultPort;
    if (p < end) {
        if (*p++ != ':' || parse_number(&p, end, 65535, &value) || value == 0)
            return -1;
        *port = (uint16_t)value;
    }
    return p == end ? 0 : -1;
}

size_t afpx_build_interactive(uint8_t *out, const unsigned char *server,
                              const uint8_t ip[4], uint16_t port, int16_t uam_type)
{
    if (server[0] == 0 || server[0] > 31)
        return 0;
    memset(out, 0, kAFPXMaxRecordSize);

    /* TN1111: an absent string needs a real offset to an empty string. */
    size_t offset = kAFPXHeaderSize;
    const size_t empty = offset++;

    const size_t server_offset = offset;
    memcpy(out + offset, server, server[0] + 1u);
    offset += server[0] + 1u;

    offset = (offset + 1) & ~(size_t)1;
    const size_t alternate = offset;
    const uint8_t address[] = {
        kAlternateAddressVersion, 1,
        kAFPTagLengthIPPort, kAFPTagTypeIPPort,
        ip[0], ip[1], ip[2], ip[3], (uint8_t)(port >> 8), (uint8_t)port
    };
    memcpy(out + offset, address, sizeof address);
    offset += sizeof address;

    put16(out + kAFPXLength, (unsigned)offset);
    put16(out + kAFPXMedia, kAppleShareMedia >> 16);
    put16(out + kAFPXMedia + 2, kAppleShareMedia & 0xffff);
    put16(out + kAFPXFlags, kVolMountExtendedFlags | kVolMountInteract);
    out[kAFPXNBPInterval] = kDefaultNBPInterval;
    out[kAFPXNBPCount] = kDefaultNBPCount;
    put16(out + kAFPXUAMType, (uint16_t)uam_type);
    put16(out + kAFPXZoneNameOffset, (unsigned)empty);
    put16(out + kAFPXServerNameOffset, (unsigned)server_offset);
    put16(out + kAFPXVolNameOffset, (unsigned)empty);
    put16(out + kAFPXUserNameOffset, (unsigned)empty);
    put16(out + kAFPXUserPasswordOffset, (unsigned)empty);
    put16(out + kAFPXVolPasswordOffset, (unsigned)empty);
    put16(out + kAFPXExtendedFlags, kAlternateAddressUsed);
    put16(out + kAFPXUAMNameOffset, (unsigned)empty);
    put16(out + kAFPXAlternateAddressOffset, (unsigned)alternate);
    return offset;
}
