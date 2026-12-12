/* decode_microchip_hcs361.fal : SD get_string for microchip_hcs361 (externalized 2026-12-12). */
#include "subghz_decode_plugin_desc.h"

#include <string.h>

#include <lib/subghz/protocols/microchip_hcs361.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/generic.h>

/* mirrors lib/subghz/protocols/microchip_hcs361.c's struct SubGhzProtocolDecoderMicrochipHcs361 layout */
typedef struct SubGhzProtocolDecoderMicrochipHcs361 {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;
    uint32_t hop;
    uint32_t fix;
    uint8_t tail;
    uint8_t count;
} SubGhzProtocolDecoderMicrochipHcs361;

static void microchip_hcs361_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->decoder) return;
    SubGhzProtocolDecoderMicrochipHcs361* instance = input->decoder;
    furi_string_cat_printf(
        output,
        "%s 67bit\r\n"
        "Hop(enc):%08lX\r\n"
        "Sn:%07lX Btn:%01X\r\n"
        "KeeLoq hop - manufacturer key\r\n"
        "not tried, shown encrypted\r\n",
        instance->generic.protocol_name,
        (unsigned long)instance->hop,
        (unsigned long)instance->generic.serial,
        instance->generic.btn);
}

static const SubGhzDecodeEntry decode_microchip_hcs361_items[] = {
    {.name = SUBGHZ_PROTOCOL_MICROCHIP_HCS361_NAME, .get_string = microchip_hcs361_decode},
};
static const SubGhzDecodeRegistry decode_microchip_hcs361_registry = {
    .items = decode_microchip_hcs361_items,
    .size = COUNT_OF(decode_microchip_hcs361_items),
};
static const FlipperAppPluginDescriptor decode_microchip_hcs361_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &decode_microchip_hcs361_registry};
const FlipperAppPluginDescriptor* decode_microchip_hcs361_ep(void) {
    return &decode_microchip_hcs361_descriptor;
}
