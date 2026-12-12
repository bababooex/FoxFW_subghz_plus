/* decode_subaru_v1.fal : SD get_string for subaru_v1 (externalized 2026-12-11). */
#include "subghz_decode_plugin_desc.h"
#include <string.h>
#include <lib/subghz/protocols/subaru_v1.h>
#include <lib/subghz/blocks/custom_btn_i.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/generic.h>

typedef enum {
    SubaruV1DecoderStepReset = 0,
    SubaruV1DecoderStepPreamble,
    SubaruV1DecoderStepData,
} SubaruV1DecoderStep;

/* Mirrors lib/subghz/protocols/subaru_v1.c's struct exactly (same field order/size) - this
 * plugin reads the real decoder instance through this locally-duplicated layout. */
typedef struct SubGhzProtocolDecoderSubaruV1 {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;

    SubaruV1DecoderStep step;
    uint16_t preamble;
    uint16_t halves;
    bool pending_first;
    uint64_t data;

    uint32_t serial;
    uint8_t btn;
    uint32_t cnt;
} SubGhzProtocolDecoderSubaruV1;

static const char* subaru_v1_get_button_name(uint8_t btn) {
    switch(btn & 0x0F) {
    case 0x1:
        return "Lock";
    case 0x2:
        return "Unlock";
    case 0xB:
        return "Trunk";
    case 0xA:
        return "Panic";
    default:
        return "Unknown";
    }
}

static void subaru_v1_bytes_of(uint64_t data, uint8_t b[7]) {
    for(size_t i = 0; i < 7; i++) {
        b[i] = (uint8_t)((data >> ((6U - i) * 8U)) & 0xFFU);
    }
}

static void subaru_v1_decode_fields(
    uint64_t data,
    uint32_t* out_serial,
    uint8_t* out_btn,
    uint32_t* out_cnt) {
    uint8_t b[7];
    subaru_v1_bytes_of(data, b);
    *out_serial = ((uint32_t)b[0] << 16) | ((uint32_t)b[1] << 8) | b[2];
    *out_btn = (uint8_t)(b[3] >> 4);
    *out_cnt = (((uint32_t)(b[3] & 0x0F)) << 16) | ((uint32_t)b[4] << 8) | b[5];
}

static void subaru_v1_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->decoder) return;
    SubGhzProtocolDecoderSubaruV1* instance = input->decoder;

    subaru_v1_decode_fields(
        instance->generic.data, &instance->serial, &instance->btn, &instance->cnt);
    instance->generic.serial = instance->serial;
    instance->generic.btn = instance->btn;
    instance->generic.cnt = instance->cnt;

    /* "Sn:"/"Cnt:" (no space before the value) so the Transmitter screen's compact
     * on-screen row (txv_after() in transmitter.c) can find them. */
    furi_string_cat_printf(
        output,
        "%s %ubit\r\n"
        "Key:%014llX\r\n"
        "Sn:%06lX Btn:%02X [%s]\r\nCnt:%05lX\r\n",
        instance->generic.protocol_name,
        instance->generic.data_count_bit,
        (unsigned long long)instance->generic.data,
        (unsigned long)instance->serial,
        instance->btn,
        subaru_v1_get_button_name(instance->btn),
        (unsigned long)instance->cnt);
}

static const SubGhzDecodeEntry subaru_v1_items[] = {
    {.name = SUBGHZ_PROTOCOL_SUBARU_V1_NAME, .get_string = subaru_v1_decode}};
static const SubGhzDecodeRegistry subaru_v1_registry = {.items = subaru_v1_items, .size = 1};
static const FlipperAppPluginDescriptor decode_subaru_v1_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &subaru_v1_registry};
const FlipperAppPluginDescriptor* decode_subaru_v1_ep(void) {
    return &decode_subaru_v1_descriptor;
}
