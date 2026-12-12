/* decode_datsun_lada.fal : SD get_string for datsun_lada (externalized 2026-12-12). */
#include "subghz_decode_plugin_desc.h"
#include <lib/subghz/protocols/datsun_lada.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/generic.h>

#define DATSUN_LADA_FRAME_BYTES 11U

/* Mirrors lib/subghz/protocols/datsun_lada.c's struct exactly (same field order/size) -
 * this plugin reads the real decoder instance through this locally-duplicated layout. */
typedef struct SubGhzProtocolDecoderDatsunLada {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;
    uint8_t receive_data[DATSUN_LADA_FRAME_BYTES];
    bool marker;
    bool glue;
    uint8_t raw[DATSUN_LADA_FRAME_BYTES];
    uint32_t state;
    bool learnable;
    uint8_t checkpoint[DATSUN_LADA_FRAME_BYTES];
    bool has_checkpoint;
} SubGhzProtocolDecoderDatsunLada;

static void datsun_lada_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->decoder) return;
    SubGhzProtocolDecoderDatsunLada* instance = input->decoder;

    furi_string_cat_printf(output, "%s 88bit\r\nKey:", instance->generic.protocol_name);
    for(size_t i = 0; i < sizeof(instance->raw); i++) {
        if(i == 6) furi_string_cat_printf(output, "\r\n");
        furi_string_cat_printf(output, "%02X", instance->raw[10 - i]);
    }
    furi_string_cat_printf(
        output,
        "\r\nSn:%08lX Btn:%02X\r\n",
        (unsigned long)instance->generic.serial,
        instance->generic.btn);
    if(instance->learnable) {
        furi_string_cat_printf(output, "Cnt:%04lX\r\n", (unsigned long)instance->generic.cnt);
    } else {
        furi_string_cat_printf(output, "Check failed\r\n");
    }
}

static const SubGhzDecodeEntry datsun_lada_items[] = {
    {.name = SUBGHZ_PROTOCOL_DATSUN_LADA_NAME, .get_string = datsun_lada_decode}};
static const SubGhzDecodeRegistry datsun_lada_registry = {
    .items = datsun_lada_items, .size = 1};
static const FlipperAppPluginDescriptor decode_datsun_lada_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &datsun_lada_registry};
const FlipperAppPluginDescriptor* decode_datsun_lada_ep(void) {
    return &decode_datsun_lada_descriptor;
}
