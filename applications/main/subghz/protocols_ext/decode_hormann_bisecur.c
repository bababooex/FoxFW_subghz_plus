/* decode_hormann_bisecur.fal : SD get_string for hormann_bisecur (externalized 2026-12-12). */
#include "subghz_decode_plugin_desc.h"

#include <lib/subghz/protocols/hormann_bisecur.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/generic.h>
#include <lib/subghz/blocks/math.h>
#include <lib/toolbox/manchester_decoder.h>

#define TAG "SubGhzProtocolHormannBiSecur"

/* mirrors lib/subghz/protocols/hormann_bisecur.c's struct SubGhzProtocolDecoderHormannBiSecur layout */
typedef struct SubGhzProtocolDecoderHormannBiSecur {
    SubGhzProtocolDecoderBase base;

    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;

    uint8_t sync_cnt;
    ManchesterState manchester_saved_state;

    uint8_t type;
    uint8_t data[22];
    uint8_t crc;
} SubGhzProtocolDecoderHormannBiSecur;

static uint8_t
    hormann_bisecur_crc(SubGhzProtocolDecoderHormannBiSecur* instance) {
    furi_assert(instance);

    switch(instance->type) {
    case 0x50:
        return ~(subghz_protocol_blocks_crc8(instance->data + 1, 20, 0x07, 0x00) ^ 0x55);
    case 0x70:
        return subghz_protocol_blocks_crc8le(instance->data, 21, 0x07, 0xFF);
    }

    FURI_LOG_E(TAG, "Unknown type 0x%02X", instance->type);

    return 0;
}

static bool hormann_bisecur_check_crc(SubGhzProtocolDecoderHormannBiSecur* instance) {
    furi_assert(instance);

    if(instance->type != 0x50 && instance->type != 0x70) {
        FURI_LOG_W(TAG, "Unknown type 0x%02X", instance->type);
        return false;
    }

    return hormann_bisecur_crc(instance) == instance->crc;
}

static void hormann_bisecur_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->decoder) return;
    SubGhzProtocolDecoderHormannBiSecur* instance = input->decoder;
    bool valid_crc = hormann_bisecur_check_crc(instance);

    furi_string_cat_printf(
        output,
        "%s\r\n"
        "%dbit CRC:0x%02X %s\r\n"
        "Type:0x%02X Sn:0x%08lX\r\n"
        "Key:%016llX\r\n"
        "Key:%016llX\r\n",
        instance->generic.protocol_name,
        instance->generic.data_count_bit,
        instance->crc,
        valid_crc ? "OK" : "WRONG",
        instance->type,
        instance->generic.serial,
        instance->generic.data,
        instance->generic.data_2);
}

static const SubGhzDecodeEntry decode_hormann_bisecur_items[] = {
    {.name = SUBGHZ_PROTOCOL_HORMANN_BISECUR_NAME, .get_string = hormann_bisecur_decode},
};
static const SubGhzDecodeRegistry decode_hormann_bisecur_registry = {
    .items = decode_hormann_bisecur_items,
    .size = COUNT_OF(decode_hormann_bisecur_items),
};
static const FlipperAppPluginDescriptor decode_hormann_bisecur_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &decode_hormann_bisecur_registry};
const FlipperAppPluginDescriptor* decode_hormann_bisecur_ep(void) {
    return &decode_hormann_bisecur_descriptor;
}
