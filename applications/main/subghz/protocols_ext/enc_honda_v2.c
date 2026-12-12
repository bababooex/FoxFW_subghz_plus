/* enc_honda_v2.fal : SD encoder for honda_v2 (externalized 2026-12-12). */
/* plugin-unique globals (fbt also links plugin sources into firmware.elf) */
#define subghz_protocol_honda_v2 enc_honda_v2__subghz_protocol_honda_v2
#define subghz_protocol_encoder_honda_v2_alloc enc_honda_v2__subghz_protocol_encoder_honda_v2_alloc
#define subghz_protocol_encoder_honda_v2_deserialize \
    enc_honda_v2__subghz_protocol_encoder_honda_v2_deserialize
#define subghz_protocol_encoder_honda_v2_free enc_honda_v2__subghz_protocol_encoder_honda_v2_free
#define subghz_protocol_encoder_honda_v2_stop enc_honda_v2__subghz_protocol_encoder_honda_v2_stop
#define subghz_protocol_encoder_honda_v2_yield enc_honda_v2__subghz_protocol_encoder_honda_v2_yield
#include <lib/subghz/encode_plugin.h>
#include <flipper_application/flipper_application.h>
#include <string.h>
#include <lib/subghz/protocols/honda_v2.h>
#include <lib/subghz/blocks/const.h>
#include <lib/subghz/blocks/custom_btn_i.h>
#include <lib/subghz/blocks/encoder.h>
#include <lib/subghz/blocks/generic.h>
#include <lib/subghz/blocks/math.h>

static const SubGhzBlockConst subghz_protocol_honda_v2_const = {
    .te_short = 250,
    .te_long = 500,
    .te_delta = 100,
    .min_count_bit_for_found = 81,
};

#define HONDA_V2_PREAMBLE_PAIRS  319U
#define HONDA_V2_SYNC_US         750U
#define HONDA_V2_UPLOAD_CAPACITY 1024U
#define HONDA_V2_GAP_US          50000U
#define HONDA_V2_BTN_UNKNOWN     0x00U
#define HONDA_V2_BTN_LOCK        0x02U
#define HONDA_V2_BTN_UNLOCK      0x04U

#define HONDA_V2_SIG_UNLOCK 0xA285E3UL
#define HONDA_V2_SIG_LOCK   0xC20363UL

#define HONDA_V2_BTN_SIG      "BtnSig"
#define HONDA_V2_FF_CHECK     "Check"
#define HONDA_V2_FF_TAIL      "Tail"
#define HONDA_V2_FF_EXTRA_BIT "ExtraBit"

typedef struct SubGhzProtocolEncoderHondaV2 {
    SubGhzProtocolEncoderBase base;
    SubGhzProtocolBlockEncoder encoder;
    SubGhzBlockGeneric generic;

    uint64_t key;
    uint16_t tail;
    uint32_t command_signature;
    uint32_t serial;
    uint32_t count;
    uint8_t button;
    uint8_t check;
} SubGhzProtocolEncoderHondaV2;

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

static SubGhzProtocolStatus
    honda_v2_verify_protocol_name(FlipperFormat* ff, const char* expected_name) {
    if(!ff || !expected_name) return SubGhzProtocolStatusError;
    FuriString* tmp = furi_string_alloc();
    if(!tmp) return SubGhzProtocolStatusError;
    SubGhzProtocolStatus result = SubGhzProtocolStatusError;
    flipper_format_rewind(ff);
    if(!flipper_format_read_string(ff, "Protocol", tmp))
        result = SubGhzProtocolStatusErrorParserOthers;
    else if(furi_string_equal_str(tmp, expected_name))
        result = SubGhzProtocolStatusOk;
    furi_string_free(tmp);
    return result;
}

static uint32_t honda_v2_encoder_read_repeat(FlipperFormat* ff, uint32_t default_repeat) {
    if(!ff) return default_repeat;
    flipper_format_rewind(ff);
    uint32_t tmp = 0;
    return flipper_format_read_uint32(ff, "Repeat", &tmp, 1) ? tmp : default_repeat;
}

static uint8_t honda_v2_get_btn_code(void) {
    switch(subghz_custom_btn_get()) {
    case SUBGHZ_CUSTOM_BTN_UP:
        return 0x02;
    case SUBGHZ_CUSTOM_BTN_OK:
        return 0x04;
    default:
        return subghz_custom_btn_get_original();
    }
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

static uint8_t honda_v2_button_from_signature(uint32_t signature) {
    if(signature == HONDA_V2_SIG_UNLOCK) {
        return HONDA_V2_BTN_UNLOCK;
    } else if(signature == HONDA_V2_SIG_LOCK) {
        return HONDA_V2_BTN_LOCK;
    }
    return HONDA_V2_BTN_UNKNOWN;
}

static uint32_t honda_v2_signature_from_button(uint8_t button) {
    switch(button) {
    case HONDA_V2_BTN_LOCK:
        return HONDA_V2_SIG_LOCK;
    case HONDA_V2_BTN_UNLOCK:
        return HONDA_V2_SIG_UNLOCK;
    default:
        return 0;
    }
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

static uint64_t honda_v2_build_key(uint32_t signature, uint32_t serial, uint32_t count) {
    uint8_t key_bytes[8] = {0};
    key_bytes[0] = (uint8_t)((signature >> 16) & 0xFFU);
    key_bytes[1] = (uint8_t)((signature >> 8) & 0xFFU);
    key_bytes[2] = (uint8_t)(signature & 0xFFU);
    key_bytes[3] = (uint8_t)((serial >> 16) & 0xFFU);
    key_bytes[4] = (uint8_t)((serial >> 8) & 0xFFU);
    key_bytes[5] = (uint8_t)(serial & 0xFFU);
    key_bytes[6] = (uint8_t)((count >> 1) & 0xFFU);

    const bool counter_lsb = (count & 1U) != 0;
    const uint8_t check = honda_v2_calculate_check(count);
    key_bytes[7] = (counter_lsb ? 0x80U : 0x00U) | check;

    return honda_v2_bytes_to_u64_be(key_bytes);
}

static bool honda_v2_encoder_add_level(
    SubGhzProtocolEncoderHondaV2* instance,
    size_t* index,
    bool level,
    uint32_t duration) {
    if(*index >= HONDA_V2_UPLOAD_CAPACITY) {
        return false;
    }
    instance->encoder.upload[(*index)++] = level_duration_make(level, duration);
    return true;
}

static bool honda_v2_encoder_add_bit(
    SubGhzProtocolEncoderHondaV2* instance,
    size_t* index,
    bool* previous_bit,
    bool bit) {
    const uint32_t te_short = subghz_protocol_honda_v2_const.te_short;
    const uint32_t te_long = subghz_protocol_honda_v2_const.te_long;

    if(!*previous_bit && !bit) {
        if(!honda_v2_encoder_add_level(instance, index, true, te_short) ||
           !honda_v2_encoder_add_level(instance, index, false, te_short)) {
            return false;
        }
    } else if(!*previous_bit && bit) {
        if(!honda_v2_encoder_add_level(instance, index, true, te_long)) {
            return false;
        }
    } else if(*previous_bit && !bit) {
        if(!honda_v2_encoder_add_level(instance, index, false, te_long)) {
            return false;
        }
    } else {
        if(!honda_v2_encoder_add_level(instance, index, false, te_short) ||
           !honda_v2_encoder_add_level(instance, index, true, te_short)) {
            return false;
        }
    }

    *previous_bit = bit;
    return true;
}

static bool honda_v2_build_upload(SubGhzProtocolEncoderHondaV2* instance) {
    furi_check(instance);

    size_t index = 0;
    const uint32_t te_short = subghz_protocol_honda_v2_const.te_short;

    uint8_t key_bytes[8];
    honda_v2_u64_to_bytes_be(instance->key, key_bytes);

    for(uint16_t i = 0; i < HONDA_V2_PREAMBLE_PAIRS; i++) {
        if(!honda_v2_encoder_add_level(instance, &index, true, te_short) ||
           !honda_v2_encoder_add_level(instance, &index, false, te_short)) {
            return false;
        }
    }

    if(!honda_v2_encoder_add_level(instance, &index, true, HONDA_V2_SYNC_US) ||
       !honda_v2_encoder_add_level(instance, &index, false, HONDA_V2_SYNC_US) ||
       !honda_v2_encoder_add_level(instance, &index, true, te_short)) {
        return false;
    }

    bool previous_bit = true;
    if(!honda_v2_encoder_add_bit(instance, &index, &previous_bit, false)) {
        return false;
    }

    for(uint8_t bit_index = 2; bit_index < 64; bit_index++) {
        const uint8_t byte_index = bit_index / 8U;
        const uint8_t bit_in_byte = 7U - (bit_index % 8U);
        const bool bit = (key_bytes[byte_index] >> bit_in_byte) & 1U;
        if(!honda_v2_encoder_add_bit(instance, &index, &previous_bit, bit)) {
            return false;
        }
    }

    instance->tail = honda_v2_calculate_tail(instance->count);
    for(uint8_t bit_index = 0; bit_index < 16; bit_index++) {
        const bool bit = (instance->tail >> (15U - bit_index)) & 1U;
        if(!honda_v2_encoder_add_bit(instance, &index, &previous_bit, bit)) {
            return false;
        }
    }

    if(!honda_v2_encoder_add_bit(instance, &index, &previous_bit, true)) {
        return false;
    }

    if(!honda_v2_encoder_add_level(instance, &index, false, HONDA_V2_GAP_US)) {
        return false;
    }

    instance->encoder.front = 0;
    instance->encoder.size_upload = index;
    return true;
}

void* subghz_protocol_encoder_honda_v2_alloc(SubGhzEnvironment* environment) {
    UNUSED(environment);
    SubGhzProtocolEncoderHondaV2* instance = malloc(sizeof(SubGhzProtocolEncoderHondaV2));
    furi_check(instance);

    instance->base.protocol = &subghz_protocol_honda_v2;
    instance->generic.protocol_name = instance->base.protocol->name;
    instance->encoder.repeat = 3;
    instance->encoder.front = 0;
    instance->encoder.is_running = false;
    instance->encoder.upload = malloc(HONDA_V2_UPLOAD_CAPACITY * sizeof(LevelDuration));
    furi_check(instance->encoder.upload);
    instance->encoder.size_upload = HONDA_V2_UPLOAD_CAPACITY;

    return instance;
}

void subghz_protocol_encoder_honda_v2_free(void* context) {
    furi_check(context);
    SubGhzProtocolEncoderHondaV2* instance = context;
    free(instance->encoder.upload);
    free(instance);
}

void subghz_protocol_encoder_honda_v2_stop(void* context) {
    furi_check(context);
    SubGhzProtocolEncoderHondaV2* instance = context;
    instance->encoder.is_running = false;
    instance->encoder.front = 0;
}

LevelDuration subghz_protocol_encoder_honda_v2_yield(void* context) {
    furi_check(context);
    SubGhzProtocolEncoderHondaV2* instance = context;

    if(instance->encoder.repeat == 0 || !instance->encoder.is_running ||
       instance->encoder.size_upload == 0) {
        instance->encoder.is_running = false;
        return level_duration_reset();
    }

    LevelDuration ret = instance->encoder.upload[instance->encoder.front];

    if(++instance->encoder.front == instance->encoder.size_upload) {
        if(!subghz_block_generic_global.endless_tx) instance->encoder.repeat--;
        instance->encoder.front = 0;
    }

    return ret;
}

SubGhzProtocolStatus
    subghz_protocol_encoder_honda_v2_deserialize(void* context, FlipperFormat* flipper_format) {
    furi_check(context);
    SubGhzProtocolEncoderHondaV2* instance = context;
    SubGhzProtocolStatus ret = SubGhzProtocolStatusError;

    instance->encoder.is_running = false;
    instance->encoder.front = 0;
    instance->encoder.repeat = 3;

    do {
        if(honda_v2_verify_protocol_name(flipper_format, instance->base.protocol->name) !=
           SubGhzProtocolStatusOk) {
            break;
        }

        SubGhzBlockGeneric generic = {0};
        SubGhzProtocolStatus load_status = subghz_block_generic_deserialize_check_count_bit(
            &generic, flipper_format, subghz_protocol_honda_v2_const.min_count_bit_for_found);
        if(load_status != SubGhzProtocolStatusOk) {
            break;
        }
        instance->generic = generic;

        instance->serial = instance->generic.serial & 0xFFFFFFU;
        instance->button = instance->generic.btn;
        instance->count = instance->generic.cnt & 0x1FFU;

        uint8_t key_bytes[8] = {0};
        bool have_key = false;
        flipper_format_rewind(flipper_format);
        if(flipper_format_read_hex(flipper_format, "Key", key_bytes, sizeof(key_bytes))) {
            instance->key = honda_v2_bytes_to_u64_be(key_bytes);
            have_key = true;
        }

        if(have_key) {
            honda_v2_parse_key_fields(
                instance->key,
                &instance->command_signature,
                &instance->serial,
                &instance->count,
                &instance->button,
                &instance->check);
        }

        uint32_t u32 = 0;
        bool have_button = false;

        flipper_format_rewind(flipper_format);
        if(flipper_format_read_uint32(flipper_format, "Serial", &u32, 1)) {
            instance->serial = u32 & 0xFFFFFFU;
        }

        flipper_format_rewind(flipper_format);
        if(flipper_format_read_uint32(flipper_format, "Cnt", &u32, 1)) {
            instance->count = u32 & 0x1FFU;
        }

        flipper_format_rewind(flipper_format);
        if(flipper_format_read_uint32(flipper_format, "Btn", &u32, 1)) {
            instance->button = (uint8_t)u32;
            have_button = true;
        }

        subghz_custom_btn_set_original_if_unset(instance->button);
        instance->button = honda_v2_get_btn_code();
        subghz_block_generic_global_button_override_get(&instance->button);

        {
            uint32_t cnt_u32 = instance->count;
            if(!subghz_block_generic_global_counter_override_get(&cnt_u32)) {
                cnt_u32 += furi_hal_subghz_get_rolling_counter_mult();
            }
            instance->count = cnt_u32 & 0x1FFU;
        }

        flipper_format_rewind(flipper_format);
        if(flipper_format_read_uint32(flipper_format, HONDA_V2_BTN_SIG, &u32, 1)) {
            instance->command_signature = u32 & 0xFFFFFFU;
        }

        if(have_button) {
            const uint32_t signature = honda_v2_signature_from_button(instance->button);
            if(signature != 0U) {
                instance->command_signature = signature;
            }
        }

        if(instance->command_signature == 0U) {
            break;
        }

        instance->key =
            honda_v2_build_key(instance->command_signature, instance->serial, instance->count);

        honda_v2_u64_to_bytes_be(instance->key, key_bytes);
        instance->tail = honda_v2_calculate_tail(instance->count);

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

        flipper_format_rewind(flipper_format);
        instance->encoder.repeat = honda_v2_encoder_read_repeat(flipper_format, 3);

        if(!honda_v2_build_upload(instance) || instance->encoder.size_upload == 0U) {
            break;
        }

        flipper_format_rewind(flipper_format);
        flipper_format_insert_or_update_hex(flipper_format, "Key", key_bytes, sizeof(key_bytes));
        honda_v2_flipper_update_or_insert_u32(flipper_format, "Serial", instance->serial);
        honda_v2_flipper_update_or_insert_u32(flipper_format, "Btn", instance->button);
        honda_v2_flipper_update_or_insert_u32(
            flipper_format, HONDA_V2_BTN_SIG, instance->command_signature);
        honda_v2_flipper_update_or_insert_u32(flipper_format, "Cnt", instance->count);
        honda_v2_flipper_update_or_insert_u32(flipper_format, HONDA_V2_FF_CHECK, instance->check);
        honda_v2_flipper_update_or_insert_u32(flipper_format, HONDA_V2_FF_TAIL, instance->tail);
        honda_v2_flipper_update_or_insert_u32(flipper_format, HONDA_V2_FF_EXTRA_BIT, 1U);

        instance->encoder.is_running = true;
        ret = SubGhzProtocolStatusOk;
    } while(false);

    return ret;
}

static const SubGhzProtocolEncoder enc_honda_v2_vt = {
    .alloc = subghz_protocol_encoder_honda_v2_alloc,
    .free = subghz_protocol_encoder_honda_v2_free,
    .deserialize = subghz_protocol_encoder_honda_v2_deserialize,
    .stop = subghz_protocol_encoder_honda_v2_stop,
    .yield = subghz_protocol_encoder_honda_v2_yield,
};

const SubGhzProtocol subghz_protocol_honda_v2 = {
    .name = SUBGHZ_PROTOCOL_HONDA_V2_NAME,
    .type = SubGhzProtocolTypeDynamic,
    .flag = SubGhzProtocolFlag_315 | SubGhzProtocolFlag_433 | SubGhzProtocolFlag_FM |
            SubGhzProtocolFlag_Decodable | SubGhzProtocolFlag_Load | SubGhzProtocolFlag_Save |
            SubGhzProtocolFlag_Send,
    .decoder = NULL,
    .encoder = &enc_honda_v2_vt,
};

static const SubGhzEncodePluginEntry enc_honda_v2_entry = {
    .name = SUBGHZ_PROTOCOL_HONDA_V2_NAME, .encoder = &enc_honda_v2_vt};
static const FlipperAppPluginDescriptor enc_honda_v2_descriptor = {
    .appid = SUBGHZ_ENCODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_ENCODE_PLUGIN_API_VERSION,
    .entry_point = &enc_honda_v2_entry};
const FlipperAppPluginDescriptor* enc_honda_v2_ep(void) {
    return &enc_honda_v2_descriptor;
}
