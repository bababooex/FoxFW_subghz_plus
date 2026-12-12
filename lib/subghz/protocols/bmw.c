#include "bmw.h"

#include "../encode_plugin.h"
#include "decode_plugin.h"

#include "../blocks/const.h"
#include "../blocks/decoder.h"
#include "../blocks/encoder.h"
#include "../blocks/generic.h"

#include "../blocks/custom_btn_i.h"

#include <furi.h>
#include <stdlib.h>

/*
 * BMW: a generic BMW rolling-code remote (not our bmw_cas3.c/bmw_cas4.c/bmw_v2.c/bmw_v3.c -
 * those are different, already-registered BMW frames). Adapted from a reference C port of
 * this decoder/encoder onto this tree's actual API - the original used a few things this
 * codebase doesn't have (a `SubGhzBlockGeneric` with extra `data_3`/`validation_field`/
 * `extra`/`te` fields, and a `subghz_custom_btn_map_get()` lookup table). None of those are
 * load-bearing: `data_3` ("hop") is always just `data_2 & BMW_HOP_MASK` recomputed on demand,
 * `validation_field` is always the same fixed byte, `te` is always the same fixed constant -
 * and the button map is the same plain UP/DOWN switch every other protocol in this tree uses.
 * The actual protocol logic (preamble/sync hunt, Manchester chip-pairing, field layout) is
 * unchanged from the reference.
 *
 * Air format (AM, 433.92 MHz): Manchester-like "chip pairs" at one unit (62us): a 0 is a
 * short-then-long or long-then-short pulse PAIR read as two "chips" (01 = logical 1, 10 =
 * logical 0 - see bmw_add_chip()), behind a preamble of alternating short pulses and an AGC
 * gap, then a 16-bit sync word (0x599E, or its bitwise inverse if the whole frame was
 * captured inverted - bmw_normalize_stored_payload() undoes that before storing).
 *
 * Frame (128 bits): sync(16) | serial(32) | button(8, only the low 2 bits matter) | fixed
 * check byte(8, always 0x89) | counter(17, split low-bit-first across two positions) | a
 * 47-bit "hop" payload (cipher unknown, copied forward unchanged - same as this session's
 * other cipher-unknown rolling protocols).
 */

#define BMW_TE_US             62
#define BMW_TE1_MIN_US        40
#define BMW_TE1_MAX_US        90
#define BMW_TE2_MIN_US        100
#define BMW_TE2_MAX_US        160
#define BMW_GAP_US            400
#define BMW_PREAMBLE_MIN      32
#define BMW_PREAMBLE_MAX      280
#define BMW_PREAMBLE_BITS     212
#define BMW_SYNC              0x599EU
#define BMW_SYNC_INV          0xA661U
#define BMW_HEADER_HUNT_MAX   40
#define BMW_PAYLOAD_BITS      128
#define BMW_FIXED_VALUE       0x89U
#define BMW_CNT_BITS          17
#define BMW_CNT_MASK          0x1FFFFU
#define BMW_HOP_MASK          0x7FFFFFFFFFFFULL
#define BMW_BTN_TEMPLATE      0x01U
#define BMW_BTN_TEMPLATE_MASK 0xE7U
#define BMW_BTN_XX_MASK       0x3U
#define BMW_BTN_UNLOCK        0x1U
#define BMW_BTN_LOCK          0x2U
#define BMW_BTN_TRUNK         0x3U
#define BMW_BTN_MAX           2

static const SubGhzBlockConst subghz_protocol_bmw_const = {
    .te_short = BMW_TE_US,
    .te_long = BMW_TE_US * 2,
    .te_delta = 25,
    .min_count_bit_for_found = BMW_PAYLOAD_BITS,
};

typedef enum {
    BMWDecoderStepReset = 0,
    BMWDecoderStepAgc,
    BMWDecoderStepWaitPreambleHigh,
    BMWDecoderStepPreambleLow,
    BMWDecoderStepPreambleHigh,
    BMWDecoderStepHeader,
    BMWDecoderStepData,
} BMWDecoderStep;

struct SubGhzProtocolDecoderBMW {
    SubGhzProtocolDecoderBase base;

    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;

    uint64_t decode_head;
    uint16_t preamble_count;
    uint16_t header_bits;
    uint16_t sync_reg;
    int8_t pair_chip;
    bool invert;
};

const SubGhzProtocolDecoder subghz_protocol_bmw_decoder = {
    .alloc = subghz_protocol_decoder_bmw_alloc,
    .free = subghz_protocol_decoder_bmw_free,
    .feed = subghz_protocol_decoder_bmw_feed,
    .reset = subghz_protocol_decoder_bmw_reset,
    .get_hash_data = subghz_protocol_decoder_bmw_get_hash_data,
    .serialize = subghz_protocol_decoder_bmw_serialize,
    .deserialize = subghz_protocol_decoder_bmw_deserialize,
    .get_string = subghz_protocol_decoder_bmw_get_string,
};

static const SubGhzEncoderExternal subghz_protocol_bmw_encoder_ext =
    SUBGHZ_ENCODER_EXTERNAL("enc_bmw");

const SubGhzProtocol subghz_protocol_bmw = {
    .name = SUBGHZ_PROTOCOL_BMW_NAME,
    .type = SubGhzProtocolTypeDynamic,
    .flag = SubGhzProtocolFlag_433 | SubGhzProtocolFlag_AM | SubGhzProtocolFlag_Decodable |
            SubGhzProtocolFlag_Load | SubGhzProtocolFlag_Save | SubGhzProtocolFlag_Send,
    .decoder = &subghz_protocol_bmw_decoder,
    .encoder = &subghz_protocol_bmw_encoder_ext.vtable,
};

static bool bmw_is_1t(uint32_t duration) {
    return (duration >= BMW_TE1_MIN_US) && (duration <= BMW_TE1_MAX_US);
}

static bool bmw_is_2t(uint32_t duration) {
    return (duration >= BMW_TE2_MIN_US) && (duration <= BMW_TE2_MAX_US);
}

static uint8_t bmw_chips(uint32_t duration) {
    if(bmw_is_1t(duration)) return 1;
    if(bmw_is_2t(duration)) return 2;
    return 0;
}

static void bmw_normalize_stored_payload(SubGhzBlockGeneric* instance) {
    if((uint16_t)(instance->data >> 48) == BMW_SYNC_INV) {
        instance->data = ~instance->data;
        instance->data_2 = ~instance->data_2;
    }
}

static uint8_t bmw_wire_xx(uint8_t btn_byte) {
    return (uint8_t)((btn_byte >> 3) & BMW_BTN_XX_MASK);
}

static uint32_t bmw_wire_cnt(uint64_t lo) {
    return (uint32_t)((((lo >> 48) & 0xFFFFU) << 1) | ((lo >> 47) & 1U));
}

/* `serial`/`btn`/`cnt` are re-derived from data/data_2 every time they're needed - the "hop"
 * (bits [46:0] of data_2) and the fixed check byte aren't stored separately: the hop is read
 * straight out of data_2 wherever it's needed (see bmw_rebuild_payload), and the check byte
 * is always BMW_FIXED_VALUE. */
static void bmw_parse_fields(SubGhzBlockGeneric* instance) {
    const uint64_t hi = instance->data;
    const uint64_t lo = instance->data_2;
    const uint8_t btn_byte = (uint8_t)((hi >> 8) & 0xFFU);

    instance->serial = (uint32_t)(hi >> 16);
    instance->btn = bmw_wire_xx(btn_byte);
    instance->cnt = bmw_wire_cnt(lo) & BMW_CNT_MASK;
}

static bool bmw_fields_valid(const SubGhzBlockGeneric* instance) {
    const uint64_t hi = instance->data;
    const uint16_t sync = (uint16_t)(hi >> 48);
    const uint8_t btn_byte = (uint8_t)((hi >> 8) & 0xFFU);
    const uint8_t fixed = (uint8_t)(hi & 0xFFULL);

    if(sync != BMW_SYNC) return false;
    if((btn_byte & BMW_BTN_TEMPLATE_MASK) != BMW_BTN_TEMPLATE) return false;
    if(bmw_wire_xx(btn_byte) == 0) return false;
    if(fixed != BMW_FIXED_VALUE) return false;
    return true;
}

void* subghz_protocol_decoder_bmw_alloc(SubGhzEnvironment* environment) {
    UNUSED(environment);
    SubGhzProtocolDecoderBMW* instance = malloc(sizeof(SubGhzProtocolDecoderBMW));
    instance->base.protocol = &subghz_protocol_bmw;
    instance->generic.protocol_name = instance->base.protocol->name;
    instance->pair_chip = -1;
    return instance;
}

void subghz_protocol_decoder_bmw_free(void* context) {
    furi_check(context);
    free(context);
}

static void bmw_reset_soft(SubGhzProtocolDecoderBMW* instance) {
    instance->decoder.parser_step = BMWDecoderStepReset;
    instance->decoder.decode_data = 0;
    instance->decoder.decode_count_bit = 0;
    instance->decode_head = 0;
    instance->preamble_count = 0;
    instance->header_bits = 0;
    instance->sync_reg = 0;
    instance->pair_chip = -1;
    instance->invert = false;
}

void subghz_protocol_decoder_bmw_reset(void* context) {
    furi_check(context);
    bmw_reset_soft(context);
}

static void bmw_try_callback(SubGhzProtocolDecoderBMW* instance) {
    if(instance->decoder.decode_count_bit != subghz_protocol_bmw_const.min_count_bit_for_found)
        return;
    instance->generic.data = instance->decode_head;
    instance->generic.data_2 = instance->decoder.decode_data;
    instance->generic.data_count_bit = BMW_PAYLOAD_BITS;
    if(!bmw_fields_valid(&instance->generic)) {
        bmw_reset_soft(instance);
        return;
    }
    bmw_parse_fields(&instance->generic);
    subghz_custom_btn_set_original_if_unset(instance->generic.btn);
    subghz_custom_btn_set_max(BMW_BTN_MAX);
    if(instance->base.callback) {
        instance->base.callback(&instance->base, instance->base.context);
    }
    bmw_reset_soft(instance);
}

static void bmw_seed_payload_sync(SubGhzProtocolDecoderBMW* instance) {
    instance->decoder.decode_data = 0;
    instance->decoder.decode_count_bit = 0;
    instance->decode_head = 0;
    for(int8_t i = 15; i >= 0; i--) {
        subghz_protocol_blocks_add_to_128_bit(
            &instance->decoder, (BMW_SYNC >> i) & 1, &instance->decode_head);
    }
}

static void bmw_add_logical_bit(SubGhzProtocolDecoderBMW* instance, bool bit) {
    switch(instance->decoder.parser_step) {
    case BMWDecoderStepHeader:
        instance->sync_reg = (uint16_t)((instance->sync_reg << 1) | (bit ? 1U : 0U));
        instance->header_bits++;
        if(instance->sync_reg == BMW_SYNC) {
            instance->invert = false;
            bmw_seed_payload_sync(instance);
            instance->decoder.parser_step = BMWDecoderStepData;
        } else if(instance->sync_reg == BMW_SYNC_INV) {
            instance->invert = true;
            bmw_seed_payload_sync(instance);
            instance->decoder.parser_step = BMWDecoderStepData;
        } else if(instance->header_bits >= BMW_HEADER_HUNT_MAX) {
            bmw_reset_soft(instance);
        }
        break;
    case BMWDecoderStepData: {
        bool value = instance->invert ? !bit : bit;
        if(instance->decoder.decode_count_bit >=
           subghz_protocol_bmw_const.min_count_bit_for_found) {
            bmw_try_callback(instance);
            return;
        }
        subghz_protocol_blocks_add_to_128_bit(
            &instance->decoder, value ? 1 : 0, &instance->decode_head);
        if(instance->decoder.decode_count_bit ==
           subghz_protocol_bmw_const.min_count_bit_for_found) {
            bmw_try_callback(instance);
        }
        break;
    }
    default:
        bmw_reset_soft(instance);
        break;
    }
}

static void bmw_add_chip(SubGhzProtocolDecoderBMW* instance, bool chip) {
    if(instance->pair_chip < 0) {
        instance->pair_chip = chip ? 1 : 0;
        return;
    }
    const uint8_t first = (uint8_t)instance->pair_chip;
    const uint8_t second = chip ? 1 : 0;
    instance->pair_chip = -1;
    if(first == 0 && second == 1) {
        bmw_add_logical_bit(instance, true);
    } else if(first == 1 && second == 0) {
        bmw_add_logical_bit(instance, false);
    } else {
        bmw_reset_soft(instance);
    }
}

static void bmw_enter_header(SubGhzProtocolDecoderBMW* instance, bool level) {
    instance->decoder.parser_step = BMWDecoderStepHeader;
    instance->header_bits = 0;
    instance->sync_reg = 0;
    instance->invert = false;
    instance->decoder.decode_data = 0;
    instance->decoder.decode_count_bit = 0;
    instance->decode_head = 0;
    instance->pair_chip = level ? 1 : 0;
}

static void bmw_finish_gap(SubGhzProtocolDecoderBMW* instance, bool level) {
    if(instance->decoder.parser_step == BMWDecoderStepHeader ||
       instance->decoder.parser_step == BMWDecoderStepData) {
        if(instance->pair_chip == 0 && level) {
            bmw_add_logical_bit(instance, true);
        } else if(instance->pair_chip == 1 && !level) {
            bmw_add_logical_bit(instance, false);
        }
        instance->pair_chip = -1;
        bmw_try_callback(instance);
    }
    bmw_reset_soft(instance);
}

void subghz_protocol_decoder_bmw_feed(void* context, bool level, uint32_t duration) {
    furi_check(context);
    SubGhzProtocolDecoderBMW* instance = context;

    if(duration >= BMW_GAP_US) {
        bmw_finish_gap(instance, level);
        return;
    }

    const uint8_t n = bmw_chips(duration);
    if(n == 0) {
        bmw_reset_soft(instance);
        return;
    }

    switch(instance->decoder.parser_step) {
    case BMWDecoderStepReset:
        if(level && n == 2) {
            instance->decoder.parser_step = BMWDecoderStepAgc;
        } else if(level && n == 1) {
            instance->preamble_count = 0;
            instance->decoder.parser_step = BMWDecoderStepPreambleLow;
        } else if(!level && n == 1) {
            instance->preamble_count = 0;
            instance->decoder.parser_step = BMWDecoderStepPreambleHigh;
        }
        break;

    case BMWDecoderStepAgc:
        if(!level && (n == 1 || n == 2)) {
            instance->decoder.parser_step = BMWDecoderStepWaitPreambleHigh;
        } else if(level && n == 1) {
            instance->preamble_count = 0;
            instance->decoder.parser_step = BMWDecoderStepPreambleLow;
        } else {
            bmw_reset_soft(instance);
        }
        break;

    case BMWDecoderStepWaitPreambleHigh:
        if(level && n == 1) {
            instance->preamble_count = 0;
            instance->decoder.parser_step = BMWDecoderStepPreambleLow;
        } else if(level && n == 2) {
            instance->decoder.parser_step = BMWDecoderStepAgc;
        } else if(!level && (n == 1 || n == 2)) {
        } else {
            bmw_reset_soft(instance);
        }
        break;

    case BMWDecoderStepPreambleLow:
        if(!level && n == 1) {
            instance->preamble_count++;
            if(instance->preamble_count > BMW_PREAMBLE_MAX) {
                bmw_reset_soft(instance);
                break;
            }
            instance->decoder.parser_step = BMWDecoderStepPreambleHigh;
        } else if(!level && n == 2 && instance->preamble_count >= BMW_PREAMBLE_MIN) {
            bmw_enter_header(instance, false);
        } else {
            bmw_reset_soft(instance);
        }
        break;

    case BMWDecoderStepPreambleHigh:
        if(level && n == 1) {
            instance->decoder.parser_step = BMWDecoderStepPreambleLow;
        } else if(level && n == 2 && instance->preamble_count >= BMW_PREAMBLE_MIN) {
            bmw_enter_header(instance, true);
        } else {
            bmw_reset_soft(instance);
        }
        break;

    case BMWDecoderStepHeader:
    case BMWDecoderStepData:
        for(uint8_t i = 0; i < n; i++) {
            if(instance->decoder.parser_step != BMWDecoderStepHeader &&
               instance->decoder.parser_step != BMWDecoderStepData) {
                break;
            }
            bmw_add_chip(instance, level);
        }
        break;

    default:
        bmw_reset_soft(instance);
        break;
    }

    instance->decoder.te_last = duration;
}

uint8_t subghz_protocol_decoder_bmw_get_hash_data(void* context) {
    furi_check(context);
    SubGhzProtocolDecoderBMW* instance = context;
    uint64_t mix = instance->generic.data ^ instance->generic.data_2;
    return (uint8_t)(mix ^ (mix >> 8) ^ (mix >> 16) ^ (mix >> 24) ^ (mix >> 32) ^ (mix >> 40));
}

SubGhzProtocolStatus subghz_protocol_decoder_bmw_serialize(
    void* context,
    FlipperFormat* flipper_format,
    SubGhzRadioPreset* preset) {
    furi_check(context);
    SubGhzProtocolDecoderBMW* instance = context;
    SubGhzProtocolStatus ret =
        subghz_block_generic_serialize(&instance->generic, flipper_format, preset);
    if(ret != SubGhzProtocolStatusOk) return ret;

    /* data_2 (the low 64 bits) isn't handled by the generic serializer - same convention
     * as beninca_arc.c's own 128-bit frame. */
    uint8_t lo_bytes[sizeof(uint64_t)] = {0};
    for(size_t i = 0; i < sizeof(lo_bytes); i++) {
        lo_bytes[sizeof(lo_bytes) - i - 1] =
            (uint8_t)((instance->generic.data_2 >> (i * 8)) & 0xFFU);
    }
    flipper_format_rewind(flipper_format);
    if(!flipper_format_insert_or_update_hex(flipper_format, "Data", lo_bytes, sizeof(lo_bytes))) {
        return SubGhzProtocolStatusErrorParserOthers;
    }
    return SubGhzProtocolStatusOk;
}

SubGhzProtocolStatus
    subghz_protocol_decoder_bmw_deserialize(void* context, FlipperFormat* flipper_format) {
    furi_check(context);
    SubGhzProtocolDecoderBMW* instance = context;
    SubGhzProtocolStatus ret = subghz_block_generic_deserialize_check_count_bit(
        &instance->generic, flipper_format, BMW_PAYLOAD_BITS);
    if(ret != SubGhzProtocolStatusOk) return ret;

    uint8_t lo_bytes[sizeof(uint64_t)] = {0};
    flipper_format_rewind(flipper_format);
    if(!flipper_format_read_hex(flipper_format, "Data", lo_bytes, sizeof(lo_bytes))) {
        return SubGhzProtocolStatusErrorParserOthers;
    }
    instance->generic.data_2 = 0;
    for(size_t i = 0; i < sizeof(lo_bytes); i++) {
        instance->generic.data_2 = (instance->generic.data_2 << 8) | lo_bytes[i];
    }

    bmw_normalize_stored_payload(&instance->generic);
    bmw_parse_fields(&instance->generic);
    return ret;
}

void subghz_protocol_decoder_bmw_get_string(void* context, FuriString* output) {
    furi_check(context);
    SubGhzProtocolDecoderBMW* instance = context;
    bmw_parse_fields(&instance->generic);

    /* Debug "Signal Settings" editor setup must run regardless of whether the SD-card
     * display plugin is available, so it stays here rather than in decode_bmw.c. */
    subghz_block_generic_global.btn_is_available = true;
    subghz_block_generic_global.cnt_is_available = true;
    subghz_block_generic_global.btn_length_bit = 2;
    subghz_block_generic_global.cnt_length_bit = BMW_CNT_BITS;
    subghz_block_generic_global.current_btn = instance->generic.btn;
    subghz_block_generic_global.current_cnt = instance->generic.cnt;
    subghz_custom_btn_set_original_if_unset(instance->generic.btn);
    subghz_custom_btn_set_max(BMW_BTN_MAX);

    const SubGhzDecodeInput input = {
        .decoder = context,
        .generic = &instance->generic,
        .extra = NULL,
        .extra_count = 0,
        .aux = NULL,
    };
    subghz_decode_plugin_get_string(instance->generic.protocol_name, &input, output);
}
