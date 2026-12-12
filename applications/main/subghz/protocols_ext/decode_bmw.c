/* decode_bmw.fal : SD get_string for bmw (externalized 2026-12-12). */
#include "subghz_decode_plugin_desc.h"
#include <string.h>
#include <lib/subghz/protocols/bmw.h>
#include <lib/subghz/blocks/custom_btn_i.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/generic.h>

#define BMW_HOP_MASK   0x7FFFFFFFFFFFULL
#define BMW_BTN_UNLOCK 0x1U
#define BMW_BTN_LOCK   0x2U
#define BMW_BTN_TRUNK  0x3U

/* Mirrors lib/subghz/protocols/bmw.c's struct exactly (same field order/size) -
 * this plugin reads the real decoder instance through this locally-duplicated layout. */
typedef struct SubGhzProtocolDecoderBMW {
    SubGhzProtocolDecoderBase base;

    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;

    uint64_t decode_head;
    uint16_t preamble_count;
    uint16_t header_bits;
    uint16_t sync_reg;
    int8_t pair_chip;
    bool invert;
} SubGhzProtocolDecoderBMW;

static const char* bmw_btn_name(uint8_t btn) {
    switch(btn) {
    case BMW_BTN_UNLOCK:
        return "Unlock";
    case BMW_BTN_LOCK:
        return "Lock";
    case BMW_BTN_TRUNK:
        return "Trunk";
    default:
        return "?";
    }
}

static void bmw_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->decoder) return;
    SubGhzProtocolDecoderBMW* instance = input->decoder;

    furi_string_cat_printf(
        output,
        "%s 128bit\r\n"
        "Sn:%08lX\r\n"
        "Btn:%s Cnt:%u\r\n"
        "Hop:%012llX",
        instance->generic.protocol_name,
        (unsigned long)instance->generic.serial,
        bmw_btn_name(instance->generic.btn),
        (unsigned int)instance->generic.cnt,
        (unsigned long long)(instance->generic.data_2 & BMW_HOP_MASK));
}

static const SubGhzDecodeEntry bmw_items[] = {
    {.name = SUBGHZ_PROTOCOL_BMW_NAME, .get_string = bmw_decode}};
static const SubGhzDecodeRegistry bmw_registry = {.items = bmw_items, .size = 1};
static const FlipperAppPluginDescriptor decode_bmw_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &bmw_registry};
const FlipperAppPluginDescriptor* decode_bmw_ep(void) {
    return &decode_bmw_descriptor;
}
