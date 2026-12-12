#include "ford_v1_jlr.h"
#include <string.h>

// AES-128 encrypt-only primitives, duplicated per this codebase's established per-file
// convention (see applications/main/subghz/protocols_ext/enc_kia_v6.c) rather than shared.
// Only encryption is needed: the Feistel round function F_i(x) = AES-Encrypt(key, pad(x))[4i..4i+3]
// is used identically for both enciphering and deciphering (see ford_v1_jlr_decipher/_encipher).

static const uint8_t ford_v1_jlr_aes_sbox[256] = {
    0x63, 0x7c, 0x77, 0x7b, 0xf2, 0x6b, 0x6f, 0xc5, 0x30, 0x01, 0x67, 0x2b, 0xfe, 0xd7, 0xab,
    0x76, 0xca, 0x82, 0xc9, 0x7d, 0xfa, 0x59, 0x47, 0xf0, 0xad, 0xd4, 0xa2, 0xaf, 0x9c, 0xa4,
    0x72, 0xc0, 0xb7, 0xfd, 0x93, 0x26, 0x36, 0x3f, 0xf7, 0xcc, 0x34, 0xa5, 0xe5, 0xf1, 0x71,
    0xd8, 0x31, 0x15, 0x04, 0xc7, 0x23, 0xc3, 0x18, 0x96, 0x05, 0x9a, 0x07, 0x12, 0x80, 0xe2,
    0xeb, 0x27, 0xb2, 0x75, 0x09, 0x83, 0x2c, 0x1a, 0x1b, 0x6e, 0x5a, 0xa0, 0x52, 0x3b, 0xd6,
    0xb3, 0x29, 0xe3, 0x2f, 0x84, 0x53, 0xd1, 0x00, 0xed, 0x20, 0xfc, 0xb1, 0x5b, 0x6a, 0xcb,
    0xbe, 0x39, 0x4a, 0x4c, 0x58, 0xcf, 0xd0, 0xef, 0xaa, 0xfb, 0x43, 0x4d, 0x33, 0x85, 0x45,
    0xf9, 0x02, 0x7f, 0x50, 0x3c, 0x9f, 0xa8, 0x51, 0xa3, 0x40, 0x8f, 0x92, 0x9d, 0x38, 0xf5,
    0xbc, 0xb6, 0xda, 0x21, 0x10, 0xff, 0xf3, 0xd2, 0xcd, 0x0c, 0x13, 0xec, 0x5f, 0x97, 0x44,
    0x17, 0xc4, 0xa7, 0x7e, 0x3d, 0x64, 0x5d, 0x19, 0x73, 0x60, 0x81, 0x4f, 0xdc, 0x22, 0x2a,
    0x90, 0x88, 0x46, 0xee, 0xb8, 0x14, 0xde, 0x5e, 0x0b, 0xdb, 0xe0, 0x32, 0x3a, 0x0a, 0x49,
    0x06, 0x24, 0x5c, 0xc2, 0xd3, 0xac, 0x62, 0x91, 0x95, 0xe4, 0x79, 0xe7, 0xc8, 0x37, 0x6d,
    0x8d, 0xd5, 0x4e, 0xa9, 0x6c, 0x56, 0xf4, 0xea, 0x65, 0x7a, 0xae, 0x08, 0xba, 0x78, 0x25,
    0x2e, 0x1c, 0xa6, 0xb4, 0xc6, 0xe8, 0xdd, 0x74, 0x1f, 0x4b, 0xbd, 0x8b, 0x8a, 0x70, 0x3e,
    0xb5, 0x66, 0x48, 0x03, 0xf6, 0x0e, 0x61, 0x35, 0x57, 0xb9, 0x86, 0xc1, 0x1d, 0x9e, 0xe1,
    0xf8, 0x98, 0x11, 0x69, 0xd9, 0x8e, 0x94, 0x9b, 0x1e, 0x87, 0xe9, 0xce, 0x55, 0x28, 0xdf,
    0x8c, 0xa1, 0x89, 0x0d, 0xbf, 0xe6, 0x42, 0x68, 0x41, 0x99, 0x2d, 0x0f, 0xb0, 0x54, 0xbb,
    0x16};

static const uint8_t ford_v1_jlr_aes_rcon[10] =
    {0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80, 0x1b, 0x36};

static uint8_t ford_v1_jlr_gf_mul2(uint8_t x) {
    return (uint8_t)(((x >> 7) * 0x1b) ^ (x << 1));
}

static void ford_v1_jlr_aes_addroundkey(uint8_t* state, const uint8_t* round_key) {
    for(int col = 0; col < 4; col++) {
        state[col * 4] ^= round_key[col * 4];
        state[col * 4 + 1] ^= round_key[col * 4 + 1];
        state[col * 4 + 2] ^= round_key[col * 4 + 2];
        state[col * 4 + 3] ^= round_key[col * 4 + 3];
    }
}

static void ford_v1_jlr_aes_subbytes(uint8_t* state) {
    for(int row = 0; row < 4; row++) {
        for(int col = 0; col < 4; col++) {
            state[row + col * 4] = ford_v1_jlr_aes_sbox[state[row + col * 4]];
        }
    }
}

static void ford_v1_jlr_aes_shiftrows(uint8_t* state) {
    uint8_t temp;
    temp = state[1];
    state[1] = state[5];
    state[5] = state[9];
    state[9] = state[13];
    state[13] = temp;
    temp = state[2];
    state[2] = state[10];
    state[10] = temp;
    temp = state[6];
    state[6] = state[14];
    state[14] = temp;
    temp = state[3];
    state[3] = state[15];
    state[15] = state[11];
    state[11] = state[7];
    state[7] = temp;
}

static void ford_v1_jlr_aes_mixcolumns(uint8_t* state) {
    uint8_t a, b, c, d;
    for(int i = 0; i < 4; i++) {
        a = state[i * 4];
        b = state[i * 4 + 1];
        c = state[i * 4 + 2];
        d = state[i * 4 + 3];
        state[i * 4] = (uint8_t)(ford_v1_jlr_gf_mul2(a) ^ ford_v1_jlr_gf_mul2(b) ^ b ^ c ^ d);
        state[i * 4 + 1] = (uint8_t)(a ^ ford_v1_jlr_gf_mul2(b) ^ ford_v1_jlr_gf_mul2(c) ^ c ^ d);
        state[i * 4 + 2] = (uint8_t)(a ^ b ^ ford_v1_jlr_gf_mul2(c) ^ ford_v1_jlr_gf_mul2(d) ^ d);
        state[i * 4 + 3] = (uint8_t)(ford_v1_jlr_gf_mul2(d) ^ a ^ b ^ c ^ ford_v1_jlr_gf_mul2(a));
    }
}

static void ford_v1_jlr_aes_key_expansion(const uint8_t* key, uint8_t* round_keys) {
    for(int i = 0; i < 16; i++) {
        round_keys[i] = key[i];
    }

    for(int i = 4; i < 44; i++) {
        int prev_word_idx = (i - 1) * 4;
        uint8_t b0 = round_keys[prev_word_idx];
        uint8_t b1 = round_keys[prev_word_idx + 1];
        uint8_t b2 = round_keys[prev_word_idx + 2];
        uint8_t b3 = round_keys[prev_word_idx + 3];

        if((i % 4) == 0) {
            uint8_t new_b0 = (uint8_t)(ford_v1_jlr_aes_sbox[b1] ^ ford_v1_jlr_aes_rcon[(i / 4) - 1]);
            uint8_t new_b1 = ford_v1_jlr_aes_sbox[b2];
            uint8_t new_b2 = ford_v1_jlr_aes_sbox[b3];
            uint8_t new_b3 = ford_v1_jlr_aes_sbox[b0];
            b0 = new_b0;
            b1 = new_b1;
            b2 = new_b2;
            b3 = new_b3;
        }

        int back_word_idx = (i - 4) * 4;
        b0 = (uint8_t)(b0 ^ round_keys[back_word_idx]);
        b1 = (uint8_t)(b1 ^ round_keys[back_word_idx + 1]);
        b2 = (uint8_t)(b2 ^ round_keys[back_word_idx + 2]);
        b3 = (uint8_t)(b3 ^ round_keys[back_word_idx + 3]);

        int curr_word_idx = i * 4;
        round_keys[curr_word_idx] = b0;
        round_keys[curr_word_idx + 1] = b1;
        round_keys[curr_word_idx + 2] = b2;
        round_keys[curr_word_idx + 3] = b3;
    }
}

static void ford_v1_jlr_aes128_encrypt(const uint8_t* expanded_key, uint8_t* data) {
    uint8_t state[16];
    memcpy(state, data, 16);
    ford_v1_jlr_aes_addroundkey(state, &expanded_key[0]);
    for(int round = 1; round < 10; round++) {
        ford_v1_jlr_aes_subbytes(state);
        ford_v1_jlr_aes_shiftrows(state);
        ford_v1_jlr_aes_mixcolumns(state);
        ford_v1_jlr_aes_addroundkey(state, &expanded_key[round * 16]);
    }
    ford_v1_jlr_aes_subbytes(state);
    ford_v1_jlr_aes_shiftrows(state);
    ford_v1_jlr_aes_addroundkey(state, &expanded_key[160]);
    memcpy(data, state, 16);
}

// F_i(x) = AES-128(key, 0^12 . x)[4i .. 4i+3], x is the 4-byte half, i in {1,2,3}.
static void ford_v1_jlr_round_f(const uint8_t key[16], const uint8_t half[4], int i, uint8_t out[4]) {
    uint8_t expanded_key[176];
    ford_v1_jlr_aes_key_expansion(key, expanded_key);

    uint8_t block[16] = {0};
    memcpy(&block[12], half, 4);
    ford_v1_jlr_aes128_encrypt(expanded_key, block);
    memcpy(out, &block[4 * i], 4);
}

const char* ford_v1_jlr_button_name(uint8_t button) {
    switch(button) {
    case 0x01: return "Lock";
    case 0x02: return "Unlock";
    case 0x04: return "Trunk";
    case 0x08: return "Light";
    case 0x10: return "Panic";
    default: return "Unknown";
    }
}

void ford_v1_jlr_plain_bytes(const FordV1JlrPress* press, uint8_t out[8]) {
    out[0] = press->button;
    out[1] = (uint8_t)((press->counter >> 16) & 0xFFU);
    out[2] = (uint8_t)((press->counter >> 8) & 0xFFU);
    out[3] = (uint8_t)(press->counter & 0xFFU);
    out[4] = (uint8_t)((press->id >> 24) & 0xFFU);
    out[5] = (uint8_t)((press->id >> 16) & 0xFFU);
    out[6] = (uint8_t)((press->id >> 8) & 0xFFU);
    out[7] = (uint8_t)(press->id & 0xFFU);
}

static void ford_v1_jlr_unpack_plain(const uint8_t plain[8], FordV1JlrPress* out) {
    out->button = plain[0];
    out->counter = ((uint32_t)plain[1] << 16) | ((uint32_t)plain[2] << 8) | plain[3];
    out->id = ((uint32_t)plain[4] << 24) | ((uint32_t)plain[5] << 16) | ((uint32_t)plain[6] << 8) |
              plain[7];
}

void ford_v1_jlr_decipher(const uint8_t payload[8], const uint8_t key[16], uint8_t plain[8]) {
    uint8_t l[4], r[4];
    memcpy(l, &payload[0], 4);
    memcpy(r, &payload[4], 4);

    uint8_t f[4];
    ford_v1_jlr_round_f(key, r, 1, f);
    uint8_t m1[4];
    for(int i = 0; i < 4; i++) m1[i] = (uint8_t)(l[i] ^ f[i]);

    ford_v1_jlr_round_f(key, m1, 2, f);
    uint8_t m2[4];
    for(int i = 0; i < 4; i++) m2[i] = (uint8_t)(r[i] ^ f[i]);

    ford_v1_jlr_round_f(key, m2, 3, f);
    uint8_t m3[4];
    for(int i = 0; i < 4; i++) m3[i] = (uint8_t)(m1[i] ^ f[i]);

    memcpy(&plain[0], m3, 4);
    memcpy(&plain[4], m2, 4);
}

void ford_v1_jlr_encipher(const uint8_t plain[8], const uint8_t key[16], uint8_t payload[8]) {
    uint8_t m3[4], m2[4];
    memcpy(m3, &plain[0], 4);
    memcpy(m2, &plain[4], 4);

    uint8_t f[4];
    ford_v1_jlr_round_f(key, m2, 3, f);
    uint8_t m1[4];
    for(int i = 0; i < 4; i++) m1[i] = (uint8_t)(m3[i] ^ f[i]);

    ford_v1_jlr_round_f(key, m1, 2, f);
    uint8_t r[4];
    for(int i = 0; i < 4; i++) r[i] = (uint8_t)(m2[i] ^ f[i]);

    ford_v1_jlr_round_f(key, r, 1, f);
    uint8_t l[4];
    for(int i = 0; i < 4; i++) l[i] = (uint8_t)(m1[i] ^ f[i]);

    memcpy(&payload[0], l, 4);
    memcpy(&payload[4], r, 4);
}

bool ford_v1_jlr_try_decipher(const uint8_t payload[8], const uint8_t key[16], FordV1JlrPress* out) {
    bool key_is_zero = true;
    for(int i = 0; i < 16; i++) {
        if(key[i] != 0) {
            key_is_zero = false;
            break;
        }
    }
    if(key_is_zero) return false;

    uint8_t plain[8];
    ford_v1_jlr_decipher(payload, key, plain);
    ford_v1_jlr_unpack_plain(plain, out);
    return true;
}
