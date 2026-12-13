#pragma once

/*
 * PSA 2-Button "older code" block cipher: four rounds of a byte mix and a popcount-driven byte
 * rotation, under a 16-byte table recovered (by differential cryptanalysis of one key's presses)
 * for this remote family. Ported from KAT (github.com/KaraZajac/KAT, src/protocols/psa.rs +
 * psa_two_button.rs). Header-only so it can be vendored into the SD plugins that need it
 * (enc_psa_two_button.fal, decode_psa_two_button.fal) without adding to resident flash.
 */

#include <furi.h>
#include <string.h>

static const uint8_t psa_two_button_cipher_table[16] = {
    0x00,
    0x00,
    0x00,
    0x00,
    0x2D,
    0x55,
    0x3A,
    0xCB,
    0x67,
    0x84,
    0xDC,
    0x09,
    0x81,
    0x6B,
    0x4B,
    0xBB,
};

static inline void psa_two_button_u64_to_be(uint64_t v, uint8_t out[8]) {
    for(size_t i = 0; i < 8; i++) {
        out[i] = (uint8_t)((v >> ((7U - i) * 8U)) & 0xFFU);
    }
}

static inline uint64_t psa_two_button_be_to_u64(const uint8_t in[8]) {
    uint64_t v = 0;
    for(size_t i = 0; i < 8; i++) {
        v = (v << 8U) | in[i];
    }
    return v;
}

/* The byte rotation a round applies: the number of 1-bits over the eight bytes, a multiple of
 * eight mapped to one. */
static inline uint32_t psa_two_button_rotation(const uint8_t t[8]) {
    uint32_t bits = 0;
    for(size_t i = 0; i < 8; i++) {
        bits += (uint32_t)__builtin_popcount((unsigned int)t[i]);
    }
    uint8_t b = (uint8_t)bits;
    return (b & 7U) == 0U ? 1U : (uint32_t)b;
}

static inline void psa_two_button_mix(const uint8_t b[8], const size_t ki[4], uint8_t out[8]) {
    out[0] = (uint8_t)(b[0] ^ b[2] ^ psa_two_button_cipher_table[ki[0]]);
    out[1] = (uint8_t)(b[1] ^ b[3] ^ psa_two_button_cipher_table[ki[1]]);
    out[2] = b[0];
    out[3] = b[1];
    out[4] = (uint8_t)(b[4] ^ b[6] ^ psa_two_button_cipher_table[ki[2]]);
    out[5] = (uint8_t)(b[5] ^ b[7] ^ psa_two_button_cipher_table[ki[3]]);
    out[6] = b[4];
    out[7] = b[5];
}

/* The four key-table indices round r uses (12,13,14,15 then down to 0,1,2,3). */
static inline void psa_two_button_key_indices(size_t r, size_t ki[4]) {
    size_t base = 12U - 4U * r;
    ki[0] = base;
    ki[1] = base + 1U;
    ki[2] = base + 2U;
    ki[3] = base + 3U;
}

/* Decipher the 8-byte block: four rounds, each a mix then a data-dependent rotation (last round
 * omits the rotation). */
static inline void psa_two_button_decrypt(const uint8_t block[8], uint8_t out[8]) {
    uint8_t b[8];
    memcpy(b, block, 8);
    for(size_t r = 0; r < 4; r++) {
        size_t ki[4];
        psa_two_button_key_indices(r, ki);
        uint8_t t[8];
        psa_two_button_mix(b, ki, t);
        if(r < 3) {
            uint32_t rot = psa_two_button_rotation(t);
            for(size_t i = 0; i < 8; i++) {
                b[i] = t[(i + rot) % 8U];
            }
        } else {
            memcpy(b, t, 8);
        }
    }
    memcpy(out, b, 8);
}

/* Encipher a plaintext block (the inverse of psa_two_button_decrypt). */
static inline void psa_two_button_encrypt(const uint8_t pt[8], uint8_t out[8]) {
    uint8_t b[8];
    memcpy(b, pt, 8);
    for(int rr = 3; rr >= 0; rr--) {
        size_t r = (size_t)rr;
        uint8_t t[8];
        if(r < 3) {
            uint32_t rot = psa_two_button_rotation(b);
            for(size_t i = 0; i < 8; i++) {
                t[(i + rot) % 8U] = b[i];
            }
        } else {
            memcpy(t, b, 8);
        }
        size_t ki[4];
        psa_two_button_key_indices(r, ki);
        b[0] = t[2];
        b[1] = t[3];
        b[2] = (uint8_t)(t[0] ^ t[2] ^ psa_two_button_cipher_table[ki[0]]);
        b[3] = (uint8_t)(t[1] ^ t[3] ^ psa_two_button_cipher_table[ki[1]]);
        b[4] = t[6];
        b[5] = t[7];
        b[6] = (uint8_t)(t[4] ^ t[6] ^ psa_two_button_cipher_table[ki[2]]);
        b[7] = (uint8_t)(t[5] ^ t[7] ^ psa_two_button_cipher_table[ki[3]]);
    }
    memcpy(out, b, 8);
}

/* The two equal check bytes the deciphered block carries (bytes 6 and 7): a function of the
 * 8-bit sum of the other six plaintext bytes. When the term lands on zero the byte is sent as
 * 0xFF. */
static inline uint8_t psa_two_button_check_byte(const uint8_t pt[8]) {
    uint8_t sum = 0;
    for(size_t i = 0; i < 6; i++) {
        sum = (uint8_t)(sum + pt[i]);
    }
    uint8_t h =
        (uint8_t)(((uint8_t)(pt[3] << 3)) ^ (uint8_t)(((uint8_t)(0U - (sum >> 2))) & 0x3FU));
    return h == 0U ? 0xFFU : h;
}

/* Decipher the code; on a verified block return true and the 16-bit press counter. */
static inline bool psa_two_button_cipher_decode(uint64_t code, uint16_t* counter_out) {
    uint8_t block[8];
    psa_two_button_u64_to_be(code, block);
    uint8_t pt[8];
    psa_two_button_decrypt(block, pt);
    if(pt[6] == pt[7] && pt[6] == psa_two_button_check_byte(pt)) {
        if(counter_out) *counter_out = (uint16_t)(((uint16_t)pt[2] << 8U) | pt[3]);
        return true;
    }
    return false;
}

/* The 64-bit code of the next press (counter + 1), keeping this remote's constant bytes and a
 * fresh check byte. Returns false if the current code does not decipher under the table. */
static inline bool psa_two_button_cipher_next_code(uint64_t code, uint64_t* next_out) {
    uint8_t block[8];
    psa_two_button_u64_to_be(code, block);
    uint8_t pt[8];
    psa_two_button_decrypt(block, pt);
    if(!(pt[6] == pt[7] && pt[6] == psa_two_button_check_byte(pt))) {
        return false;
    }
    uint16_t next = (uint16_t)((((uint16_t)pt[2] << 8U) | pt[3]) + 1U);
    pt[2] = (uint8_t)(next >> 8U);
    pt[3] = (uint8_t)(next & 0xFFU);
    pt[6] = psa_two_button_check_byte(pt);
    pt[7] = pt[6];
    uint8_t ct[8];
    psa_two_button_encrypt(pt, ct);
    if(next_out) *next_out = psa_two_button_be_to_u64(ct);
    return true;
}
