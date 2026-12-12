#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

// JLR-style encrypted Ford V1 variant: a 3-round AES-based Feistel cipher over the 8-byte
// payload (raw[7..14], same range our ford_v1.c already extracts as "Key_2"/data2). Ported
// from doctor-firmware's ford_v1_jlr.c onto this tree's conventions (2026-12-03). The key
// database file scan from the original is intentionally NOT ported (no SD-wide key list here,
// no dedicated key-entry scene yet) - decode/decipher only works when a 16-byte key is already
// present in the .sub file's "JLR Key" field. Encoding/replay of a captured frame works
// regardless (ford_v1.c replays the raw captured bytes, cipher-agnostic); synthesizing a new
// button press with an incremented counter requires a known key and is not implemented here.
#define FORD_V1_JLR_KEY_FIELD "JLR Key"
#define FORD_V1_JLR_KEY_BYTES 16U
#define FORD_V1_JLR_COUNTER_MASK 0x00FFFFFFU

typedef struct {
    uint8_t button;
    uint32_t counter; // 24-bit
    uint32_t id;
} FordV1JlrPress;

const char* ford_v1_jlr_button_name(uint8_t button);

void ford_v1_jlr_plain_bytes(const FordV1JlrPress* press, uint8_t out[8]);
void ford_v1_jlr_decipher(const uint8_t payload[8], const uint8_t key[16], uint8_t plain[8]);
void ford_v1_jlr_encipher(const uint8_t plain[8], const uint8_t key[16], uint8_t payload[8]);

// Deciphers payload with key and unpacks the result into *out. There is no integrity checksum
// in this port (the "folded" 16-bit value from the original is informational only, kept for
// display), so this always "succeeds" when a non-zero key is supplied - a wrong key simply
// yields garbage button/counter/id values.
bool ford_v1_jlr_try_decipher(const uint8_t payload[8], const uint8_t key[16], FordV1JlrPress* out);
