/* decode_subaru.fal : SD get_string for subaru (externalized 2026-12-13). */
#include "subghz_decode_plugin_desc.h"

#include <lib/subghz/protocols/subaru.h>
#include <lib/subghz/blocks/decoder.h>
#include <lib/subghz/blocks/generic.h>
#include <lib/subghz/blocks/custom_btn_i.h>

/* mirrors lib/subghz/protocols/subaru.c's struct SubGhzProtocolDecoderSubaru layout exactly -
 * get_string there re-derives serial/btn/cnt from generic.data each call, so this plugin needs
 * its own copy of that math (same split already used by enc_subaru.c for its own fields). */
struct SubGhzProtocolDecoderSubaru {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;

    uint16_t header_count;

    uint64_t key;
    uint32_t serial;
    uint8_t btn;
    uint16_t cnt;
};

static const char* subaru_get_button_name(uint8_t btn) {
    static const char* const names[4] = {"Lock", "Unlock", "Trunk", "Panic"};
    return names[btn & 0x03];
}

static void subaru_u64_to_bytes_be(uint64_t data, uint8_t bytes[8]) {
    for(size_t i = 0; i < 8; i++) {
        bytes[i] = (uint8_t)((data >> ((7U - i) * 8U)) & 0xFFU);
    }
}

static void subaru_rotate_left_3bytes(uint8_t* b0, uint8_t* b1, uint8_t* b2, uint8_t count) {
    for(uint8_t i = 0; i < count; i++) {
        uint8_t t = *b0;
        *b0 = (uint8_t)((*b0 << 1) | (*b1 >> 7));
        *b1 = (uint8_t)((*b1 << 1) | (*b2 >> 7));
        *b2 = (uint8_t)((*b2 << 1) | (t >> 7));
    }
}

static bool subaru_decode_fields_exact(
    const uint8_t* kb,
    uint32_t* out_serial,
    uint8_t* out_btn,
    uint16_t* out_cnt) {
    const uint8_t b0 = kb[0];
    const uint8_t b1 = kb[1];
    const uint8_t b2 = kb[2];
    const uint8_t b3 = kb[3];
    const uint8_t b4 = kb[4];
    const uint8_t b5 = kb[5];
    const uint8_t b6 = kb[6];
    const uint8_t b7 = kb[7];

    *out_btn = b0 & 0x0F;
    *out_serial = ((uint32_t)b1 << 16) | ((uint32_t)b2 << 8) | b3;

    uint8_t lo = 0;
    if((b4 & 0x40) == 0) lo |= 0x01;
    if((b4 & 0x80) == 0) lo |= 0x02;
    if((b5 & 0x01) == 0) lo |= 0x04;
    if((b5 & 0x02) == 0) lo |= 0x08;
    if((b6 & 0x01) == 0) lo |= 0x10;
    if((b6 & 0x02) == 0) lo |= 0x20;
    if((b5 & 0x40) == 0) lo |= 0x40;
    if((b5 & 0x80) == 0) lo |= 0x80;
    uint8_t reg_sh1 = (uint8_t)(((b7 & 0x0F) << 4) | (b5 & 0x0C) | ((b6 >> 6) & 0x03));
    uint8_t reg_sh2 = (uint8_t)(((b6 & 0x3C) << 2) | ((b7 >> 4) & 0x0F));

    uint8_t ser0 = b3;
    uint8_t ser1 = b1;
    uint8_t ser2 = b2;
    subaru_rotate_left_3bytes(&ser0, &ser1, &ser2, (uint8_t)(4U + lo));

    uint8_t t1 = (uint8_t)(ser1 ^ reg_sh1);
    uint8_t t2 = (uint8_t)(ser2 ^ reg_sh2);

    uint8_t hi =
        (uint8_t)((((t1 & 0x10) == 0) ? 0x04 : 0x00) | (((t1 & 0x20) == 0) ? 0x08 : 0x00) |
                  (((t2 & 0x80) == 0) ? 0x02 : 0x00) | (((t2 & 0x40) == 0) ? 0x01 : 0x00) |
                  (((t1 & 0x01) == 0) ? 0x40 : 0x00) | (((t1 & 0x02) == 0) ? 0x80 : 0x00) |
                  (((t2 & 0x08) == 0) ? 0x20 : 0x00) | (((t2 & 0x04) == 0) ? 0x10 : 0x00));

    const uint8_t local34 = ser0;

    const uint8_t x1 = (uint8_t)(b1 ^ reg_sh1);
    const uint8_t x2 = (uint8_t)(b2 ^ reg_sh2);
    const uint8_t reg_hi_inv = (uint8_t)(~hi);
    const uint8_t expect1 = (uint8_t)(((x1 ^ (uint8_t)(reg_hi_inv << 2)) & 0x30) |
                                      ((x1 ^ (uint8_t)(reg_hi_inv >> 6)) & 0x03) |
                                      ((x1 ^ (uint8_t)(~lo << 2)) & 0xCC));
    const uint8_t expect2 = (uint8_t)(((x2 ^ (uint8_t)(reg_hi_inv >> 2)) & 0x0C) |
                                      ((x2 ^ (uint8_t)(reg_hi_inv << 6)) & 0xC0) |
                                      ((x2 ^ (uint8_t)(~lo >> 2)) & 0x33));

    const bool valid = (((uint8_t)(b1 ^ expect1) | (uint8_t)(b2 ^ expect2)) == 0) &&
                       ((uint8_t)(b0 ^ local34) == lo);

    *out_cnt = (uint16_t)((uint16_t)hi << 8 | lo);

    return valid;
}

static void subaru_decode(const SubGhzDecodeInput* input, FuriString* output) {
    if(!input || !input->decoder) return;
    struct SubGhzProtocolDecoderSubaru* instance = input->decoder;

    subghz_block_generic_global.btn_is_available = true;
    subghz_block_generic_global.cnt_is_available = true;
    subghz_block_generic_global.btn_length_bit = 4;
    subghz_block_generic_global.cnt_length_bit = 16;
    subghz_block_generic_global.current_btn = instance->generic.btn;
    subghz_block_generic_global.current_cnt = instance->generic.cnt;
    if(subghz_custom_btn_get_original() == 0) {
        subghz_custom_btn_set_original(instance->generic.btn);
    }
    subghz_custom_btn_set_max(4);

    uint8_t b[8];
    subaru_u64_to_bytes_be(instance->generic.data, b);
    (void)subaru_decode_fields_exact(b, &instance->serial, &instance->btn, &instance->cnt);
    instance->key = instance->generic.data;
    instance->generic.serial = instance->serial;
    instance->generic.btn = instance->btn;
    instance->generic.cnt = instance->cnt;

    furi_string_cat_printf(
        output,
        "%s %dbit\r\n"
        "Key:%016llX\r\n"
        "Sn:%06lX Btn:%02X [%s]\r\nCnt:%04lX\r\n",
        instance->generic.protocol_name,
        instance->generic.data_count_bit,
        (unsigned long long)instance->generic.data,
        (unsigned long)instance->serial,
        instance->btn,
        subaru_get_button_name(instance->btn),
        (unsigned long)instance->cnt);
}

static const SubGhzDecodeEntry decode_subaru_items[] = {
    {.name = SUBGHZ_PROTOCOL_SUBARU_NAME, .get_string = subaru_decode},
};
static const SubGhzDecodeRegistry decode_subaru_registry = {
    .items = decode_subaru_items,
    .size = COUNT_OF(decode_subaru_items),
};
static const FlipperAppPluginDescriptor decode_subaru_descriptor = {
    .appid = SUBGHZ_DECODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_DECODE_PLUGIN_API_VERSION,
    .entry_point = &decode_subaru_registry};
const FlipperAppPluginDescriptor* decode_subaru_ep(void) {
    return &decode_subaru_descriptor;
}
