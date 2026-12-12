/* decode_mercedes_v1.fal : SD get_string for mercedes_v1 (externalized 2026-12-12). */
#include "subghz_decode_plugin_desc.h"
#include <string.h>
#include <lib/subghz/protocols/mercedes_v1.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/generic.h>

#define MERCEDES_V1_CNT_MASK 0x3FFU
#define MERCEDES_V1_HOP_MASK 0x3FFFFFFFFFFFFFULL

/* Mirrors lib/subghz/protocols/mercedes_v1.c's struct exactly (same field order/size) -
 * this plugin reads the real decoder instance through this locally-duplicated layout. */
typedef struct SubGhzProtocolDecoderMercedesV1 {
    SubGhzProtocolDecoderBase base;

    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;

    uint64_t hi;
    uint64_t lo;
    uint16_t preamble_count;
    int8_t pair_chip;
    uint8_t nbits;
} SubGhzProtocolDecoderMercedesV1;

static bool mercedes_v1_get_bit(uint64_t hi, uint64_t lo, uint8_t i) {
    if(i < 64) {
        return (hi >> (63U - i)) & 1U;
    }
    return (lo >> (63U - (i - 64U))) & 1U;
}

static uint16_t mercedes_v1_bits(uint64_t hi, uint64_t lo, uint8_t start, uint8_t len) {
    uint16_t value = 0;
    for(uint8_t i = 0; i < len; i++) {
        value =
            (uint16_t)((value << 1) | (mercedes_v1_get_bit(hi, lo, (uint8_t)(start + i)) ? 1U : 0U));
    }
    return value;
}

static uint32_t mercedes_v1_get_counter(uint64_t hi, uint64_t lo) {
    uint32_t cnt = mercedes_v1_get_bit(hi, lo, 48) ? 0x200UL : 0UL;
    if(mercedes_v1_get_bit(hi, lo, 49)) cnt |= 0x100UL;
    for(uint8_t k = 0; k < 8; k++) {
        if(mercedes_v1_get_bit(hi, lo, (uint8_t)(57 + k))) {
            cnt |= (1UL << k);
        }
    }
    return cnt & MERCEDES_V1_CNT_MASK;
}

static void mercedes_v1_parse_fields(SubGhzBlockGeneric* instance) {
    const uint64_t hi = instance->data;
    const uint64_t lo = instance->data_2;

    instance->serial = ((uint32_t)mercedes_v1_bits(hi, lo, 16, 16) << 16) |
                       mercedes_v1_bits(hi, lo, 32, 16);
    instance->btn = mercedes_v1_get_bit(hi, lo, 1) ? 1 : 0;
    instance->cnt = mercedes_v1_get_counter(hi, lo);
    instance->data_count_bit = 122;
}

static const char* mercedes_v1_btn_name(uint8_t btn) {
    return btn ? "Unlock" : "Lock";
}

static void mercedes_v1_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->decoder) return;
    SubGhzProtocolDecoderMercedesV1* instance = input->decoder;
    mercedes_v1_parse_fields(&instance->generic);

    bool repeat_flag = !mercedes_v1_get_bit(instance->generic.data, instance->generic.data_2, 13);
    uint64_t hop = 0;
    for(uint8_t i = 67; i <= 120; i++) {
        hop = (hop << 1) |
              (mercedes_v1_get_bit(instance->generic.data, instance->generic.data_2, i) ? 1ULL :
                                                                                           0ULL);
    }

    furi_string_cat_printf(
        output,
        "%s 122bit\r\n"
        "Sn:%08lX\r\n"
        "Btn:%s Rpt:%u Cnt:%lu\r\n"
        "Hop:%014llX",
        instance->generic.protocol_name,
        (unsigned long)instance->generic.serial,
        mercedes_v1_btn_name(instance->generic.btn),
        repeat_flag ? 1U : 0U,
        (unsigned long)instance->generic.cnt,
        (unsigned long long)(hop & MERCEDES_V1_HOP_MASK));
}

static const SubGhzDecodeEntry mercedes_v1_items[] = {
    {.name = SUBGHZ_PROTOCOL_MERCEDES_V1_NAME, .get_string = mercedes_v1_decode}};
static const SubGhzDecodeRegistry mercedes_v1_registry = {
    .items = mercedes_v1_items, .size = 1};
static const FlipperAppPluginDescriptor decode_mercedes_v1_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &mercedes_v1_registry};
const FlipperAppPluginDescriptor* decode_mercedes_v1_ep(void) {
    return &decode_mercedes_v1_descriptor;
}
