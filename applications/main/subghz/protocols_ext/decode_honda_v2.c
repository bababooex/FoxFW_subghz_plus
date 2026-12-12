/* decode_honda_v2.fal : SD get_string for honda_v2 (externalized 2026-12-12). */
#include "subghz_decode_plugin_desc.h"
#include <string.h>
#include <lib/subghz/protocols/honda_v2.h>
#include <lib/subghz/blocks/custom_btn_i.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/generic.h>

#define HONDA_V2_BTN_UNKNOWN 0x00U
#define HONDA_V2_BTN_LOCK    0x02U
#define HONDA_V2_BTN_UNLOCK  0x04U

/* Mirrors lib/subghz/protocols/honda_v2.c's struct exactly (same field order/size) -
 * this plugin reads the real decoder instance through this locally-duplicated layout. */
typedef struct SubGhzProtocolDecoderHondaV2 {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;

    uint16_t preamble_count;
    uint8_t raw[10];
    uint8_t bit_count;
    bool extra_bit;
    bool previous_bit;
    bool boundary_pad_skipped;
    bool pending_short;

    uint64_t key;
    uint16_t tail;
    uint32_t command_signature;
    uint32_t serial;
    uint32_t count;
    uint8_t button;
    uint8_t check;
    bool check_ok;
    bool tail_ok;
} SubGhzProtocolDecoderHondaV2;

static const char* honda_v2_button_name(uint8_t button) {
    switch(button) {
    case HONDA_V2_BTN_LOCK:
        return "Lock";
    case HONDA_V2_BTN_UNLOCK:
        return "Unlock";
    default:
        return "Unknown";
    }
}

static void honda_v2_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->decoder) return;
    SubGhzProtocolDecoderHondaV2* instance = input->decoder;

    furi_string_cat_printf(
        output, "%s %ubit\r\n", instance->generic.protocol_name, instance->generic.data_count_bit);
    furi_string_cat_printf(output, "Key:%016llX\r\n", (unsigned long long)instance->key);
    furi_string_cat_printf(
        output,
        "Sn:%06lX Btn:%02X [%s]\r\n",
        (unsigned long)instance->serial,
        instance->button,
        honda_v2_button_name(instance->button));
    furi_string_cat_printf(
        output,
        "BtnSig:%06lX\r\nCnt:%05lX CRC:%02X [%s]\r\nTail:%05lX [%s]\r\n",
        (unsigned long)instance->command_signature,
        (unsigned long)instance->count,
        instance->check,
        instance->check_ok ? "OK" : "ERR",
        (unsigned long)(((instance->tail >> 15) & 1U) ? 0x1FFFFUL : 0x0FFFFUL),
        instance->tail_ok ? "OK" : "ERR");
}

static const SubGhzDecodeEntry honda_v2_items[] = {
    {.name = SUBGHZ_PROTOCOL_HONDA_V2_NAME, .get_string = honda_v2_decode}};
static const SubGhzDecodeRegistry honda_v2_registry = {.items = honda_v2_items, .size = 1};
static const FlipperAppPluginDescriptor decode_honda_v2_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &honda_v2_registry};
const FlipperAppPluginDescriptor* decode_honda_v2_ep(void) {
    return &decode_honda_v2_descriptor;
}
