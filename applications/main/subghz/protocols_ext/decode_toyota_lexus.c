/* decode_toyota_lexus.fal : SD get_string for toyota_lexus (externalized 2026-12-11). */
#include "subghz_decode_plugin_desc.h"
#include <string.h>
#include <lib/subghz/protocols/toyota_lexus.h>
#include <lib/subghz/blocks/custom_btn_i.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/generic.h>

#define TOYOTA_PAYLOAD_BYTES  12U
#define TOYOTA_FRAME_BYTES    15U
#define TOYOTA_MASK_STRIDE    16U
#define TOYOTA_ESTIMA_XOR     0x05U
#define TOYOTA_RETOUCH_XOR    0x09U
#define TOYOTA_BASE_BUTTON    0xD1U

static const uint8_t toyota_masks[] = {
    0x00, 0x32, 0x41, 0x11, 0x32, 0x42, 0x2D, 0x42, 0x18, 0x41, 0x04, 0x20, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x19, 0x41, 0x50, 0x0A, 0x12, 0x00, 0x13, 0x12, 0x51, 0x44, 0x04, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x4E, 0x00, 0x41, 0x10, 0x06, 0x0D, 0x41, 0x00, 0x19, 0x4C, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x2C, 0x41, 0x00, 0x3A, 0x40, 0x08, 0x12, 0x08, 0x4D, 0x48, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x16, 0x41, 0x41, 0x1A, 0x50, 0x04, 0x03, 0x02, 0x15, 0x4C, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x09, 0x41, 0x41, 0x38, 0x16, 0x2C, 0x43, 0x08, 0x08, 0x48, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x2B, 0x41, 0x50, 0x1A, 0x06, 0x2D, 0x11, 0x12, 0x04, 0x0C, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x21, 0x41, 0x00, 0x20, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

typedef struct {
    uint8_t data[TOYOTA_PAYLOAD_BYTES];
    uint8_t selector;
} ToyotaBlock;

/* Mirrors lib/subghz/protocols/toyota_lexus.c's struct exactly (same field order/size) -
 * this plugin reads the real decoder instance through this locally-duplicated layout. */
typedef struct SubGhzProtocolDecoderToyotaLexus {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;

    uint8_t frame[TOYOTA_FRAME_BYTES];
    uint8_t bit_count;
    bool short_pending;

    uint8_t reported[TOYOTA_PAYLOAD_BYTES];
    bool have_reported;
} SubGhzProtocolDecoderToyotaLexus;

static uint8_t toyota_selector(const uint8_t* block) {
    const uint8_t b7 = block[7];
    const uint8_t b8 = block[8];
    const uint8_t b9 = block[9];
    const uint8_t b10 = block[10];
    const uint8_t b11 = block[11];
    uint8_t selector = 0;
    if((b11 & 0x20U) == 0) selector ^= 0x01U;
    if((b11 & 0x04U) != 0) selector ^= 0x02U;
    if((b11 & 0x20U) != 0) selector ^= 0x04U;
    if((b9 & 0x08U) != 0) selector ^= 0x04U;
    if((b8 & 0x08U) != 0) selector ^= 0x04U;
    if((b8 & 0x08U) != 0) selector ^= 0x04U;
    if((b11 & 0x20U) != 0) selector ^= 0x08U;
    if((b11 & 0x04U) != 0) selector ^= 0x08U;
    if((b9 & 0x40U) != 0) selector ^= 0x08U;
    if((b11 & 0x04U) == 0) selector ^= 0x10U;
    if((b10 & 0x40U) != 0) selector ^= 0x10U;
    if((b9 & 0x08U) != 0) selector ^= 0x10U;
    if((b11 & 0x04U) != 0) selector ^= 0x20U;
    if((b9 & 0x40U) != 0) selector ^= 0x20U;
    if((b8 & 0x08U) != 0) selector ^= 0x20U;
    if((b11 & 0x20U) != 0) selector ^= 0x40U;
    if((b9 & 0x40U) != 0) selector ^= 0x40U;
    if((b7 & 0x10U) != 0) selector ^= 0x40U;
    return selector;
}

static void toyota_apply_masks(uint8_t* block, uint8_t selector) {
    for(uint8_t bit = 0; bit < 8U; bit++) {
        if((selector & (uint8_t)(1U << bit)) == 0) continue;
        const uint8_t* mask = &toyota_masks[(size_t)bit * TOYOTA_MASK_STRIDE];
        for(uint8_t index = 0; index < TOYOTA_PAYLOAD_BYTES; index++) {
            block[index] ^= mask[index];
        }
    }
}

static void toyota_transform(ToyotaBlock* block) {
    block->selector = toyota_selector(block->data);
    toyota_apply_masks(block->data, block->selector);
}

static uint32_t toyota_fixed_id(const uint8_t* data) {
    return ((uint32_t)(data[4] & 0x0FU) << 20) | ((uint32_t)(data[6] >> 4) << 16) |
           ((uint32_t)data[8] << 8) | data[11];
}

static uint8_t toyota_counter_mix(uint8_t counter, bool second_half) {
    uint8_t mix = (counter & 1U) ? TOYOTA_RETOUCH_XOR : 0U;
    if(second_half) mix ^= TOYOTA_ESTIMA_XOR;
    return mix;
}

static void toyota_apply_mix(uint8_t* data, uint8_t mix) {
    data[1] ^= mix;
    data[3] ^= mix;
}

static bool toyota_recover(
    const uint8_t* wire,
    uint8_t plain[TOYOTA_PAYLOAD_BYTES],
    uint8_t* counter,
    bool* second_half) {
    ToyotaBlock standard;
    memcpy(standard.data, wire, TOYOTA_PAYLOAD_BYTES);
    toyota_transform(&standard);
    const uint32_t fixed = toyota_fixed_id(standard.data);
    bool found = false;

    for(uint8_t candidate = 0; candidate < 128U; candidate++) {
        for(uint8_t half = 0; half < 2U; half++) {
            uint8_t block[TOYOTA_PAYLOAD_BYTES];
            memcpy(block, wire, sizeof(block));
            toyota_apply_masks(block, candidate);
            toyota_apply_mix(block, toyota_counter_mix(candidate, half != 0U));
            if(toyota_fixed_id(block) != fixed || block[3] != TOYOTA_BASE_BUTTON) continue;
            if(found) return false;
            found = true;
            memcpy(plain, block, sizeof(block));
            *counter = candidate;
            *second_half = half != 0U;
        }
    }
    return found;
}

static void toyota_bytes_from_generic(
    const SubGhzBlockGeneric* generic,
    uint8_t out[TOYOTA_PAYLOAD_BYTES]) {
    for(size_t i = 0; i < 8U; i++) {
        out[i] = (uint8_t)(generic->data >> (56U - (8U * i)));
    }
    for(size_t i = 0; i < 4U; i++) {
        out[8U + i] = (uint8_t)(generic->data_2 >> (24U - (8U * i)));
    }
}

static void toyota_lexus_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->decoder) return;
    SubGhzProtocolDecoderToyotaLexus* instance = input->decoder;

    uint8_t wire[TOYOTA_PAYLOAD_BYTES];
    uint8_t plain[TOYOTA_PAYLOAD_BYTES];
    uint8_t counter = 0;
    bool second_half = false;
    toyota_bytes_from_generic(&instance->generic, wire);
    const bool known = toyota_recover(wire, plain, &counter, &second_half);

    ToyotaBlock block;
    memcpy(block.data, wire, sizeof(wire));
    toyota_transform(&block);

    const uint32_t fixed = toyota_fixed_id(known ? plain : block.data);
    const uint8_t button = known ? plain[3] : block.data[3];

    furi_string_cat_printf(
        output,
        "%s %ubit\r\n"
        "Key:%08lX%08lX%08lX\r\n"
        "Sn:%06lX Btn:%02X",
        instance->generic.protocol_name,
        instance->generic.data_count_bit,
        (unsigned long)(uint32_t)(instance->generic.data >> 32),
        (unsigned long)(uint32_t)instance->generic.data,
        (unsigned long)(uint32_t)instance->generic.data_2,
        (unsigned long)fixed,
        button);
    if(known) {
        furi_string_cat_printf(output, "\r\nCnt:%02X", counter);
    }
}

static const SubGhzDecodeEntry toyota_lexus_items[] = {
    {.name = SUBGHZ_PROTOCOL_TOYOTA_LEXUS_NAME, .get_string = toyota_lexus_decode}};
static const SubGhzDecodeRegistry toyota_lexus_registry = {
    .items = toyota_lexus_items, .size = 1};
static const FlipperAppPluginDescriptor decode_toyota_lexus_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &toyota_lexus_registry};
const FlipperAppPluginDescriptor* decode_toyota_lexus_ep(void) {
    return &decode_toyota_lexus_descriptor;
}
