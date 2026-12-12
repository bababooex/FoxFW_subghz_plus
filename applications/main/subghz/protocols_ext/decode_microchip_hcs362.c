/* decode_microchip_hcs362.fal : SD get_string for microchip_hcs362 (externalized 2026-12-12). */
#include "subghz_decode_plugin_desc.h"

#include <string.h>

#include <lib/subghz/protocols/microchip_hcs362.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/generic.h>

/* mirrors lib/subghz/protocols/microchip_hcs362.c's struct SubGhzProtocolDecoderMicrochipHcs362 layout */
typedef struct SubGhzProtocolDecoderMicrochipHcs362 {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;
    uint32_t hop;
    uint32_t fix;
    uint8_t tail;
    uint8_t count;
} SubGhzProtocolDecoderMicrochipHcs362;

static void microchip_hcs362_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->decoder) return;
    SubGhzProtocolDecoderMicrochipHcs362* instance = input->decoder;
    furi_string_cat_printf(
        output,
        "%s 69bit\r\n"
        "Hop(enc):%08lX\r\n"
        "Sn:%07lX Btn:%01X\r\n"
        "KeeLoq hop - manufacturer key\r\n"
        "not tried, shown encrypted\r\n",
        instance->generic.protocol_name,
        (unsigned long)instance->hop,
        (unsigned long)instance->generic.serial,
        instance->generic.btn);
}

static const SubGhzDecodeEntry decode_microchip_hcs362_items[] = {
    {.name = SUBGHZ_PROTOCOL_MICROCHIP_HCS362_NAME, .get_string = microchip_hcs362_decode},
};
static const SubGhzDecodeRegistry decode_microchip_hcs362_registry = {
    .items = decode_microchip_hcs362_items,
    .size = COUNT_OF(decode_microchip_hcs362_items),
};
static const FlipperAppPluginDescriptor decode_microchip_hcs362_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &decode_microchip_hcs362_registry};
const FlipperAppPluginDescriptor* decode_microchip_hcs362_ep(void) {
    return &decode_microchip_hcs362_descriptor;
}
