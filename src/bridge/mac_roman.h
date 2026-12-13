/* SPDX-License-Identifier: BSD-3-Clause */
#ifndef AFP_MAC_ROMAN_H
#define AFP_MAC_ROMAN_H

#include <stdint.h>

/* Converts a UTF-8 Pascal string to a Mac OS Roman Pascal string of at most
   mac_size - 1 characters. Unmappable characters become '?'. */
void AFPUTF8ToMacRoman(const uint8_t *utf8, uint8_t *mac, unsigned mac_size);

#endif
