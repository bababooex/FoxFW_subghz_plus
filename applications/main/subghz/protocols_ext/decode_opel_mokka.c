/* decode_opel_mokka.fal : SD get_string for opel_mokka (ported from Fox firmware, 2026-12-12). */
#include "subghz_decode_plugin_desc.h"
#include <string.h>
#include <lib/subghz/protocols/opel_mokka.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/generic.h>

/* Mirrors lib/subghz/protocols/opel_mokka.c's struct exactly (same field order/size) -
 * this plugin reads the real decoder instance through this locally-duplicated layout. */
#define OM_HALFBITS    700
#define OM_FRAME_BYTES 36

typedef struct SubGhzProtocolDecoderOpelMokka {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;

    uint8_t hb[OM_HALFBITS];
    uint16_t hb_count;
    bool collecting;

    uint32_t key_id;
    uint8_t event;
    uint8_t frame[OM_FRAME_BYTES];
} SubGhzProtocolDecoderOpelMokka;

static void opel_mokka_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->decoder) return;
    SubGhzProtocolDecoderOpelMokka* instance = input->decoder;

    furi_string_cat_printf(
        output, "%s %ubit\r\n", instance->generic.protocol_name, instance->generic.data_count_bit);
    furi_string_cat_printf(
        output,
        "Key:%016llX\r\n",
        (unsigned long long)instance->generic.data);
    furi_string_cat_printf(
        output,
        "KeyId:%05lX Event:%02X\r\n",
        (unsigned long)instance->key_id,
        instance->event);
}

static const SubGhzDecodeEntry opel_mokka_items[] = {
    {.name = SUBGHZ_PROTOCOL_OPEL_MOKKA_NAME, .get_string = opel_mokka_decode}};
static const SubGhzDecodeRegistry opel_mokka_registry = {.items = opel_mokka_items, .size = 1};
static const FlipperAppPluginDescriptor decode_opel_mokka_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &opel_mokka_registry};
const FlipperAppPluginDescriptor* decode_opel_mokka_ep(void) {
    return &decode_opel_mokka_descriptor;
}
