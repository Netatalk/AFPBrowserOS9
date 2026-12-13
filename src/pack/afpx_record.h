/*
 * AppleShare Client AFPXVolMountInfo records for interactive mounting.
 * SPDX-License-Identifier: BSD-3-Clause
 */
#ifndef AFPX_RECORD_H
#define AFPX_RECORD_H

/* Builds AppleShare Client 3.7+ AFPXVolMountInfo records (Apple TN1111).
   Pure C with no Toolbox dependencies, so the host can test it. */
#include <stddef.h>
#include <stdint.h>

enum {
    kAFPXHeaderSize = 30,
    kAFPXDefaultPort = 548,
    kAFPXEncryptPassword = 3,
    /* Header plus empty string, Str31 server name, padding, and one tag. */
    kAFPXMaxRecordSize = kAFPXHeaderSize + 1 + 32 + 1 + 10
};

/* Byte offsets of the record's 68K-aligned fields. */
enum {
    kAFPXLength = 0,
    kAFPXMedia = 2,
    kAFPXFlags = 6,
    kAFPXNBPInterval = 8,
    kAFPXNBPCount = 9,
    kAFPXUAMType = 10,
    kAFPXZoneNameOffset = 12,
    kAFPXServerNameOffset = 14,
    kAFPXVolNameOffset = 16,
    kAFPXUserNameOffset = 18,
    kAFPXUserPasswordOffset = 20,
    kAFPXVolPasswordOffset = 22,
    kAFPXExtendedFlags = 24,
    kAFPXUAMNameOffset = 26,
    kAFPXAlternateAddressOffset = 28
};

/* Parses a Pascal string "a.b.c.d" or "a.b.c.d:port". Port defaults to 548.
   Returns 0 on success. */
int afpx_parse_ipv4(const unsigned char *text, uint8_t ip[4], uint16_t *port);

/* Writes an interactive record into out, which must hold
   kAFPXMaxRecordSize bytes: empty zone, volume, user, passwords, and UAM name;
   volMountInteract and volMountExtendedFlags set; one IP-with-port tag.
   server is a Pascal string of 1 to 31 bytes. Returns the record length, or 0
   if server is invalid. */
size_t afpx_build_interactive(uint8_t *out, const unsigned char *server,
                              const uint8_t ip[4], uint16_t port, int16_t uam_type);

#endif
