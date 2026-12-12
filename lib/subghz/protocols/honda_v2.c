#include "honda_v2.h"

#include "../encode_plugin.h"
#include "decode_plugin.h"

#include "../blocks/const.h"
#include "../blocks/custom_btn_i.h"
#include "../blocks/decoder.h"
#include "../blocks/encoder.h"
#include "../blocks/generic.h"
#include "../blocks/math.h"

#include <string.h>

static void honda_v2_u64_to_bytes_be(uint64_t data, uint8_t bytes[8]) {
    for(size_t j = 0; j < 8; j++)
        bytes[j] = (uint8_t)((data >> ((7U - j) * 8U)) & 0xFFU);
}

static uint64_t honda_v2_bytes_to_u64_be(const uint8_t bytes[8]) {
    uint64_t data = 0;
    for(size_t j = 0; j < 8; j++)
        data = (data << 8U) | bytes[j];
    return data;
}

static void
    honda_v2_flipper_update_or_insert_u32(FlipperFormat* ff, const char* key, uint32_t value) {
    flipper_format_rewind(ff);
    if(!flipper_format_update_uint32(ff, key, &value, 1)) {
        flipper_format_rewind(ff);
        flipper_format_insert_or_update_uint32(ff, key, &value, 1);
    }
}

static void honda_v2_get_string_setup_editor(
    uint8_t btn,
    uint32_t cnt,
    uint8_t btn_bits,
    uint8_t cnt_bits,
    uint8_t max_btns) {
    subghz_block_generic_global.btn_is_available = true;
    subghz_block_generic_global.cnt_is_available = true;
    subghz_block_generic_global.btn_length_bit = btn_bits;
    subghz_block_generic_global.cnt_length_bit = cnt_bits;
    subghz_block_generic_global.current_btn = btn;
    subghz_block_generic_global.current_cnt = cnt;
    subghz_custom_btn_set_original_if_unset(btn);
    subghz_custom_btn_set_max(max_btns);
}

#define TAG "HondaV2"

static const SubGhzBlockConst subghz_protocol_honda_v2_const = {
    .te_short = 250,
    .te_long = 500,
    .te_delta = 100,
    .min_count_bit_for_found = 81,
};

#define HONDA_V2_MIN_PREAMBLE_PAIRS 64U
#define HONDA_V2_SYNC_US            750U
#define HONDA_V2_SYNC_DELTA_US      120U
#define HONDA_V2_BTN_UNKNOWN        0x00U
#define HONDA_V2_BTN_LOCK           0x02U
#define HONDA_V2_BTN_UNLOCK         0x04U

#define HONDA_V2_SIG_UNLOCK 0xA285E3UL
#define HONDA_V2_SIG_LOCK   0xC20363UL

#define HONDA_V2_BTN_SIG      "BtnSig"
#define HONDA_V2_FF_CHECK     "Check"
#define HONDA_V2_FF_TAIL      "Tail"
#define HONDA_V2_FF_EXTRA_BIT "ExtraBit"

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

typedef enum {
    HondaV2DecoderStepReset = 0,
    HondaV2DecoderStepPreambleLow,
    HondaV2DecoderStepPreambleHigh,
    HondaV2DecoderStepSyncLow,
    HondaV2DecoderStepData,
} HondaV2DecoderStep;

static uint8_t honda_v2_button_from_signature(uint32_t signature);
static uint8_t honda_v2_calculate_check(uint32_t count);
static bool honda_v2_calculate_tail_msb(uint32_t count);
static uint16_t honda_v2_calculate_tail(uint32_t count);
static void honda_v2_parse_key_fields(
    uint64_t key,
    uint32_t* signature,
    uint32_t* serial,
    uint32_t* count,
    uint8_t* button,
    uint8_t* check);
static bool honda_v2_validate_frame(
    uint64_t key,
    uint16_t tail,
    bool extra_bit,
    bool* check_ok,
    bool* tail_ok);
static bool honda_v2_add_decoded_bit(SubGhzProtocolDecoderHondaV2* instance, bool bit);
static bool honda_v2_process_transition(
    SubGhzProtocolDecoderHondaV2* instance,
    bool level,
    uint32_t duration);
static bool honda_v2_finish_frame(SubGhzProtocolDecoderHondaV2* instance);

const SubGhzProtocolDecoder subghz_protocol_honda_v2_decoder = {
    .alloc = subghz_protocol_decoder_honda_v2_alloc,
    .free = subghz_protocol_decoder_honda_v2_free,
    .feed = subghz_protocol_decoder_honda_v2_feed,
    .reset = subghz_protocol_decoder_honda_v2_reset,
    .get_hash_data = subghz_protocol_decoder_honda_v2_get_hash_data,
    .serialize = subghz_protocol_decoder_honda_v2_serialize,
    .deserialize = subghz_protocol_decoder_honda_v2_deserialize,
    .get_string = subghz_protocol_decoder_honda_v2_get_string,
};

static const SubGhzEncoderExternal subghz_protocol_honda_v2_encoder_ext =
    SUBGHZ_ENCODER_EXTERNAL("enc_honda_v2");

const SubGhzProtocol subghz_protocol_honda_v2 = {
    .name = SUBGHZ_PROTOCOL_HONDA_V2_NAME,
    .type = SubGhzProtocolTypeDynamic,
    .flag = SubGhzProtocolFlag_315 | SubGhzProtocolFlag_433 | SubGhzProtocolFlag_FM |
            SubGhzProtocolFlag_Decodable | SubGhzProtocolFlag_Load | SubGhzProtocolFlag_Save |
            SubGhzProtocolFlag_Send,
    .decoder = &subghz_protocol_honda_v2_decoder,
    .encoder = &subghz_protocol_honda_v2_encoder_ext.vtable,
};

static bool honda_v2_is_short(uint32_t duration) {
    return DURATION_DIFF(duration, subghz_protocol_honda_v2_const.te_short) <
           (int32_t)subghz_protocol_honda_v2_const.te_delta;
}

static bool honda_v2_is_long(uint32_t duration) {
    return DURATION_DIFF(duration, subghz_protocol_honda_v2_const.te_long) <
           (int32_t)subghz_protocol_honda_v2_const.te_delta;
}

static bool honda_v2_is_sync(uint32_t duration) {
    return DURATION_DIFF(duration, HONDA_V2_SYNC_US) < HONDA_V2_SYNC_DELTA_US;
}

static uint8_t honda_v2_button_from_signature(uint32_t signature) {
    if(signature == HONDA_V2_SIG_UNLOCK) {
        return HONDA_V2_BTN_UNLOCK;
    } else if(signature == HONDA_V2_SIG_LOCK) {
        return HONDA_V2_BTN_LOCK;
    }
    return HONDA_V2_BTN_UNKNOWN;
}

static uint8_t honda_v2_calculate_check(uint32_t count) {
    const uint8_t c0 = ((count >> 1) ^ (count >> 2) ^ (count >> 3) ^ (count >> 4) ^ (count >> 6)) &
                       1U;
    const uint8_t c1 = ((count >> 0) ^ (count >> 2) ^ (count >> 3) ^ (count >> 4) ^ (count >> 5) ^
                        (count >> 6) ^ 1U) &
                       1U;
    const uint8_t c2 = ((count >> 1) ^ (count >> 3) ^ (count >> 4) ^ (count >> 5) ^ (count >> 6)) &
                       1U;

    return (uint8_t)(c0 | (c1 << 1) | (c2 << 2));
}

static bool honda_v2_calculate_tail_msb(uint32_t count) {
    const uint8_t tail = ((count >> 0) ^ (count >> 2) ^ (count >> 4) ^ (count >> 5)) & 1U;
    return tail != 0U;
}

static uint16_t honda_v2_calculate_tail(uint32_t count) {
    return honda_v2_calculate_tail_msb(count) ? 0xFFFFU : 0x7FFFU;
}

static void honda_v2_parse_key_fields(
    uint64_t key,
    uint32_t* signature,
    uint32_t* serial,
    uint32_t* count,
    uint8_t* button,
    uint8_t* check) {
    uint8_t key_bytes[8];
    honda_v2_u64_to_bytes_be(key, key_bytes);

    const uint32_t sig = ((uint32_t)key_bytes[0] << 16) | ((uint32_t)key_bytes[1] << 8) |
                         key_bytes[2];
    const uint32_t sn = ((uint32_t)key_bytes[3] << 16) | ((uint32_t)key_bytes[4] << 8) |
                        key_bytes[5];
    const uint32_t cnt = ((uint32_t)key_bytes[6] << 1) | ((key_bytes[7] >> 7) & 1U);

    if(signature) *signature = sig;
    if(serial) *serial = sn;
    if(count) *count = cnt;
    if(button) *button = honda_v2_button_from_signature(sig);
    if(check) *check = key_bytes[7] & 0x07U;
}

static bool honda_v2_validate_frame(
    uint64_t key,
    uint16_t tail,
    bool extra_bit,
    bool* check_ok,
    bool* tail_ok) {
    uint8_t key_bytes[8];
    honda_v2_u64_to_bytes_be(key, key_bytes);

    const uint32_t count = ((uint32_t)key_bytes[6] << 1) | ((key_bytes[7] >> 7) & 1U);
    const uint8_t expected_check = honda_v2_calculate_check(count);
    const uint16_t expected_tail = honda_v2_calculate_tail(count);

    const bool local_check_ok = ((key_bytes[7] & 0x78U) == 0U) &&
                                ((key_bytes[7] & 0x07U) == expected_check);
    const bool local_tail_ok = (tail == expected_tail) && extra_bit;

    if(check_ok) *check_ok = local_check_ok;
    if(tail_ok) *tail_ok = local_tail_ok;

    return local_check_ok && local_tail_ok;
}

static bool honda_v2_add_decoded_bit(SubGhzProtocolDecoderHondaV2* instance, bool bit) {
    if(instance->bit_count < 80U) {
        const uint8_t byte_index = instance->bit_count / 8U;
        const uint8_t bit_index = 7U - (instance->bit_count % 8U);
        if(bit) {
            instance->raw[byte_index] |= (uint8_t)(1U << bit_index);
        }
    } else if(instance->bit_count == 80U) {
        instance->extra_bit = bit;
    } else {
        return false;
    }

    instance->bit_count++;
    return true;
}

static bool honda_v2_finish_frame(SubGhzProtocolDecoderHondaV2* instance) {
    const uint64_t key = honda_v2_bytes_to_u64_be(instance->raw);
    const uint16_t tail = ((uint16_t)instance->raw[8] << 8) | instance->raw[9];

    if(!honda_v2_validate_frame(
           key, tail, instance->extra_bit, &instance->check_ok, &instance->tail_ok)) {
        return false;
    }

    instance->key = key;
    instance->tail = tail;

    honda_v2_parse_key_fields(
        key,
        &instance->command_signature,
        &instance->serial,
        &instance->count,
        &instance->button,
        &instance->check);

    instance->generic.data = instance->key;
    instance->generic.data_count_bit = subghz_protocol_honda_v2_const.min_count_bit_for_found;
    instance->generic.serial = instance->serial;
    instance->generic.btn = instance->button;
    instance->generic.cnt = instance->count;

    return true;
}

static bool honda_v2_process_transition(
    SubGhzProtocolDecoderHondaV2* instance,
    bool level,
    uint32_t duration) {
    if(!instance->boundary_pad_skipped) {
        if(level && honda_v2_is_short(duration)) {
            instance->boundary_pad_skipped = true;
            return true;
        }
        instance->boundary_pad_skipped = true;
    }

    if(instance->pending_short) {
        if(!instance->previous_bit && !level && honda_v2_is_short(duration)) {
            instance->pending_short = false;
            return honda_v2_add_decoded_bit(instance, false);
        } else if(instance->previous_bit && level && honda_v2_is_short(duration)) {
            instance->pending_short = false;
            return honda_v2_add_decoded_bit(instance, true);
        }
        return false;
    }

    if(!instance->previous_bit) {
        if(level && honda_v2_is_long(duration)) {
            instance->previous_bit = true;
            return honda_v2_add_decoded_bit(instance, true);
        } else if(level && honda_v2_is_short(duration)) {
            instance->pending_short = true;
            return true;
        }
        return false;
    }

    if(!level && honda_v2_is_long(duration)) {
        instance->previous_bit = false;
        return honda_v2_add_decoded_bit(instance, false);
    } else if(!level && honda_v2_is_short(duration)) {
        instance->pending_short = true;
        return true;
    }

    return false;
}

void* subghz_protocol_decoder_honda_v2_alloc(SubGhzEnvironment* environment) {
    UNUSED(environment);
    SubGhzProtocolDecoderHondaV2* instance = calloc(1, sizeof(SubGhzProtocolDecoderHondaV2));
    furi_check(instance);

    instance->base.protocol = &subghz_protocol_honda_v2;
    instance->generic.protocol_name = instance->base.protocol->name;

    return instance;
}

void subghz_protocol_decoder_honda_v2_free(void* context) {
    furi_check(context);
    SubGhzProtocolDecoderHondaV2* instance = context;
    free(instance);
}

void subghz_protocol_decoder_honda_v2_reset(void* context) {
    furi_check(context);
    SubGhzProtocolDecoderHondaV2* instance = context;

    instance->decoder.parser_step = HondaV2DecoderStepReset;
    instance->decoder.te_last = 0;
    instance->preamble_count = 0;
    memset(instance->raw, 0, sizeof(instance->raw));
    instance->bit_count = 0;
    instance->extra_bit = false;
    instance->previous_bit = true;
    instance->boundary_pad_skipped = false;
    instance->pending_short = false;
}

void subghz_protocol_decoder_honda_v2_feed(void* context, bool level, uint32_t duration) {
    furi_check(context);
    SubGhzProtocolDecoderHondaV2* instance = context;

    switch(instance->decoder.parser_step) {
    case HondaV2DecoderStepReset:
        if(level && honda_v2_is_short(duration)) {
            instance->preamble_count = 0;
            instance->decoder.parser_step = HondaV2DecoderStepPreambleLow;
        }
        break;

    case HondaV2DecoderStepPreambleLow:
        if(!level && honda_v2_is_short(duration)) {
            instance->preamble_count++;
            instance->decoder.parser_step = HondaV2DecoderStepPreambleHigh;
        } else {
            instance->decoder.parser_step = HondaV2DecoderStepReset;
        }
        break;

    case HondaV2DecoderStepPreambleHigh:
        if(level && honda_v2_is_short(duration)) {
            instance->decoder.parser_step = HondaV2DecoderStepPreambleLow;
        } else if(
            level && honda_v2_is_sync(duration) &&
            instance->preamble_count >= HONDA_V2_MIN_PREAMBLE_PAIRS) {
            instance->decoder.parser_step = HondaV2DecoderStepSyncLow;
        } else {
            instance->decoder.parser_step = HondaV2DecoderStepReset;
        }
        break;

    case HondaV2DecoderStepSyncLow:
        if(!level && honda_v2_is_sync(duration)) {
            memset(instance->raw, 0, sizeof(instance->raw));
            instance->bit_count = 0;
            instance->extra_bit = false;
            instance->previous_bit = true;
            instance->boundary_pad_skipped = false;
            instance->pending_short = false;
            honda_v2_add_decoded_bit(instance, true);
            instance->decoder.parser_step = HondaV2DecoderStepData;
        } else {
            instance->decoder.parser_step = HondaV2DecoderStepReset;
        }
        break;

    case HondaV2DecoderStepData:
        if(!honda_v2_process_transition(instance, level, duration)) {
            instance->decoder.parser_step = HondaV2DecoderStepReset;
            break;
        }

        if(instance->bit_count == subghz_protocol_honda_v2_const.min_count_bit_for_found) {
            if(honda_v2_finish_frame(instance) && instance->base.callback) {
                instance->base.callback(&instance->base, instance->base.context);
            }
            instance->decoder.parser_step = HondaV2DecoderStepReset;
        }
        break;
    }

    instance->decoder.te_last = duration;
}

uint8_t subghz_protocol_decoder_honda_v2_get_hash_data(void* context) {
    furi_check(context);
    SubGhzProtocolDecoderHondaV2* instance = context;

    SubGhzBlockDecoder decoder = {
        .decode_data = instance->key,
        .decode_count_bit = 64,
    };
    uint8_t hash = subghz_protocol_blocks_get_hash_data(&decoder, 9);
    hash ^= (uint8_t)(instance->tail >> 8);
    hash ^= (uint8_t)instance->tail;
    hash ^= instance->extra_bit ? 1U : 0U;
    return hash;
}

SubGhzProtocolStatus subghz_protocol_decoder_honda_v2_serialize(
    void* context,
    FlipperFormat* flipper_format,
    SubGhzRadioPreset* preset) {
    furi_check(context);
    SubGhzProtocolDecoderHondaV2* instance = context;

    SubGhzProtocolStatus ret =
        subghz_block_generic_serialize(&instance->generic, flipper_format, preset);

    if(ret == SubGhzProtocolStatusOk) {
        uint8_t key_bytes[8];
        honda_v2_u64_to_bytes_be(instance->key, key_bytes);
        flipper_format_rewind(flipper_format);
        flipper_format_insert_or_update_hex(flipper_format, "Key", key_bytes, sizeof(key_bytes));
        honda_v2_flipper_update_or_insert_u32(flipper_format, "Serial", instance->serial);
        honda_v2_flipper_update_or_insert_u32(flipper_format, "Btn", instance->button);
        honda_v2_flipper_update_or_insert_u32(
            flipper_format, HONDA_V2_BTN_SIG, instance->command_signature);
        honda_v2_flipper_update_or_insert_u32(flipper_format, "Cnt", instance->count);
        honda_v2_flipper_update_or_insert_u32(flipper_format, HONDA_V2_FF_CHECK, instance->check);
        honda_v2_flipper_update_or_insert_u32(flipper_format, HONDA_V2_FF_TAIL, instance->tail);
        honda_v2_flipper_update_or_insert_u32(
            flipper_format, HONDA_V2_FF_EXTRA_BIT, instance->extra_bit ? 1U : 0U);
    }

    return ret;
}

SubGhzProtocolStatus
    subghz_protocol_decoder_honda_v2_deserialize(void* context, FlipperFormat* flipper_format) {
    furi_check(context);
    SubGhzProtocolDecoderHondaV2* instance = context;

    SubGhzProtocolStatus ret = subghz_block_generic_deserialize_check_count_bit(
        &instance->generic,
        flipper_format,
        subghz_protocol_honda_v2_const.min_count_bit_for_found);

    if(ret == SubGhzProtocolStatusOk) {
        uint8_t key_bytes[8] = {0};
        bool have_key = false;

        flipper_format_rewind(flipper_format);
        if(flipper_format_read_hex(flipper_format, "Key", key_bytes, sizeof(key_bytes))) {
            instance->key = honda_v2_bytes_to_u64_be(key_bytes);
            have_key = true;
        }

        if(!have_key) {
            instance->key = instance->generic.data;
            honda_v2_u64_to_bytes_be(instance->key, key_bytes);
        }

        uint32_t temp = 0;
        flipper_format_rewind(flipper_format);
        if(flipper_format_read_uint32(flipper_format, HONDA_V2_FF_TAIL, &temp, 1)) {
            instance->tail = temp & 0xFFFFU;
        } else {
            const uint32_t count = ((uint32_t)key_bytes[6] << 1) | ((key_bytes[7] >> 7) & 1U);
            instance->tail = honda_v2_calculate_tail(count);
        }

        flipper_format_rewind(flipper_format);
        if(flipper_format_read_uint32(flipper_format, HONDA_V2_FF_EXTRA_BIT, &temp, 1)) {
            instance->extra_bit = (temp & 1U) != 0;
        } else {
            instance->extra_bit = true;
        }

        honda_v2_validate_frame(
            instance->key,
            instance->tail,
            instance->extra_bit,
            &instance->check_ok,
            &instance->tail_ok);
        honda_v2_parse_key_fields(
            instance->key,
            &instance->command_signature,
            &instance->serial,
            &instance->count,
            &instance->button,
            &instance->check);

        instance->generic.data = instance->key;
        instance->generic.data_count_bit = subghz_protocol_honda_v2_const.min_count_bit_for_found;
        instance->generic.serial = instance->serial;
        instance->generic.btn = instance->button;
        instance->generic.cnt = instance->count;
    }

    return ret;
}

void subghz_protocol_decoder_honda_v2_get_string(void* context, FuriString* output) {
    furi_check(context);
    SubGhzProtocolDecoderHondaV2* instance = context;

    /* Debug "Signal Settings" editor setup must run regardless of whether the SD-card
     * display plugin is available, so it stays here rather than in decode_honda_v2.c. */
    honda_v2_get_string_setup_editor(instance->button, instance->count, 4, 16, 2);

    const SubGhzDecodeInput input = {
        .decoder = context,
        .generic = &instance->generic,
        .extra = NULL,
        .extra_count = 0,
        .aux = NULL,
    };
    subghz_decode_plugin_get_string(instance->generic.protocol_name, &input, output);
}

