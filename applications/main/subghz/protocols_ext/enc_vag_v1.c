/* enc_vag_v1.fal : SD encoder for vag_v1 (externalized 2026-12-12). */
/* plugin-unique globals (fbt also links plugin sources into firmware.elf) */
#define subghz_protocol_vag_v1 enc_vag_v1__subghz_protocol_vag_v1
#define subghz_protocol_encoder_vag_v1_alloc enc_vag_v1__subghz_protocol_encoder_vag_v1_alloc
#define subghz_protocol_encoder_vag_v1_deserialize \
    enc_vag_v1__subghz_protocol_encoder_vag_v1_deserialize
#define subghz_protocol_encoder_vag_v1_free enc_vag_v1__subghz_protocol_encoder_vag_v1_free
#define subghz_protocol_encoder_vag_v1_stop enc_vag_v1__subghz_protocol_encoder_vag_v1_stop
#define subghz_protocol_encoder_vag_v1_yield enc_vag_v1__subghz_protocol_encoder_vag_v1_yield
#include <lib/subghz/encode_plugin.h>
#include <flipper_application/flipper_application.h>
#include <lib/subghz/protocols/vag_v1.h>
#include <lib/subghz/blocks/custom_btn_i.h>
#include <lib/subghz/blocks/encoder.h>
#include <lib/subghz/blocks/generic.h>
#include <furi.h>
#include <stdlib.h>

#define VAG_V1_UNIT            500u
#define VAG_V1_BITS            60u
#define VAG_V1_POLY            0x1000087u
#define VAG_V1_STEP_TICKS      23u
#define VAG_V1_BTN_UNLOCK      1u
#define VAG_V1_BTN_LOCK        2u
#define VAG_V1_COPIES          3u
#define VAG_V1_COPY_GAP        10000u
#define VAG_V1_FINAL_GAP       100000u
#define VAG_V1_UPLOAD_CAPACITY (VAG_V1_COPIES * (4u + 2u * VAG_V1_BITS) + 8u)

typedef struct SubGhzProtocolEncoderVagV1 {
    SubGhzProtocolEncoderBase base;
    SubGhzProtocolBlockEncoder encoder;
    SubGhzBlockGeneric generic;
    bool overflow;
} SubGhzProtocolEncoderVagV1;

static inline uint8_t vag_v1_frame_byte(uint64_t frame, uint32_t k) {
    return (uint8_t)((frame >> (8u * k)) & 0xFFu);
}

static bool vag_v1_parse(uint64_t frame, uint32_t* uid, uint32_t* state, uint8_t* button) {
    uint8_t s0 = vag_v1_frame_byte(frame, 4);
    uint8_t s1 = vag_v1_frame_byte(frame, 5);
    uint8_t s2 = vag_v1_frame_byte(frame, 6);
    uint32_t st = (uint32_t)s0 | ((uint32_t)s1 << 8) | ((uint32_t)s2 << 16);
    uint8_t btn = (uint8_t)((frame >> 56) & 0xFu);
    if(st == 0 || (btn != VAG_V1_BTN_UNLOCK && btn != VAG_V1_BTN_LOCK)) return false;
    uint8_t m = s0 ^ s1 ^ s2;
    *uid = ((uint32_t)(vag_v1_frame_byte(frame, 0) ^ m) << 24) |
           ((uint32_t)(vag_v1_frame_byte(frame, 1) ^ m) << 16) |
           ((uint32_t)(vag_v1_frame_byte(frame, 2) ^ m) << 8) |
           (uint32_t)(vag_v1_frame_byte(frame, 3) ^ m);
    *state = st;
    *button = btn;
    return true;
}

static uint64_t vag_v1_build(uint32_t uid, uint32_t state, uint8_t button) {
    uint8_t s0 = (uint8_t)state;
    uint8_t s1 = (uint8_t)(state >> 8);
    uint8_t s2 = (uint8_t)(state >> 16);
    uint8_t m = s0 ^ s1 ^ s2;
    uint8_t by[7] = {
        (uint8_t)((uid >> 24) ^ m),
        (uint8_t)((uid >> 16) ^ m),
        (uint8_t)((uid >> 8) ^ m),
        (uint8_t)(uid ^ m),
        s0,
        s1,
        s2,
    };
    uint64_t frame = 0;
    for(size_t k = 0; k < 7; k++) frame |= (uint64_t)by[k] << (8u * k);
    frame |= (uint64_t)(button & 0xFu) << 56;
    return frame;
}

static uint32_t vag_v1_tick(uint32_t state) {
    state <<= 1;
    if(state & 0x1000000u) state ^= VAG_V1_POLY;
    return state & 0xFFFFFFu;
}

static uint32_t vag_v1_step(uint32_t state, uint32_t presses) {
    for(uint32_t p = 0; p < presses; p++) {
        for(uint32_t i = 0; i < VAG_V1_STEP_TICKS; i++) state = vag_v1_tick(state);
    }
    return state;
}

static void vag_v1_emit(SubGhzProtocolEncoderVagV1* instance, bool level, uint32_t duration) {
    size_t size = instance->encoder.size_upload;
    LevelDuration* upload = instance->encoder.upload;
    if(size && level_duration_get_level(upload[size - 1]) == level) {
        upload[size - 1] =
            level_duration_make(level, duration + level_duration_get_duration(upload[size - 1]));
    } else if(size < VAG_V1_UPLOAD_CAPACITY) {
        upload[size] = level_duration_make(level, duration);
        instance->encoder.size_upload++;
    } else {
        instance->overflow = true;
    }
}

static void vag_v1_transmit(SubGhzProtocolEncoderVagV1* instance, uint64_t frame) {
    for(size_t copy = 0; copy < VAG_V1_COPIES; copy++) {
        vag_v1_emit(instance, true, 3u * VAG_V1_UNIT);
        vag_v1_emit(instance, false, 3u * VAG_V1_UNIT);
        for(size_t i = 0; i < VAG_V1_BITS; i++) {
            bool one = ((frame >> i) & 1u) == 1u;
            vag_v1_emit(instance, true, one ? 2u * VAG_V1_UNIT : VAG_V1_UNIT);
            vag_v1_emit(instance, false, one ? VAG_V1_UNIT : 2u * VAG_V1_UNIT);
        }
        vag_v1_emit(instance, true, 2u * VAG_V1_UNIT);
        vag_v1_emit(
            instance, false, (copy + 1 < VAG_V1_COPIES) ? VAG_V1_COPY_GAP : VAG_V1_FINAL_GAP);
    }
}

void* subghz_protocol_encoder_vag_v1_alloc(SubGhzEnvironment* environment) {
    UNUSED(environment);
    SubGhzProtocolEncoderVagV1* instance = calloc(1, sizeof(*instance));
    furi_check(instance);
    instance->base.protocol = &subghz_protocol_vag_v1;
    instance->generic.protocol_name = SUBGHZ_PROTOCOL_VAG_V1_NAME;
    instance->encoder.upload = malloc(VAG_V1_UPLOAD_CAPACITY * sizeof(LevelDuration));
    furi_check(instance->encoder.upload);
    return instance;
}

void subghz_protocol_encoder_vag_v1_free(void* context) {
    furi_check(context);
    SubGhzProtocolEncoderVagV1* instance = context;
    free(instance->encoder.upload);
    free(instance);
}

void subghz_protocol_encoder_vag_v1_stop(void* context) {
    furi_check(context);
    SubGhzProtocolEncoderVagV1* instance = context;
    instance->encoder.is_running = false;
    instance->encoder.front = 0;
}

LevelDuration subghz_protocol_encoder_vag_v1_yield(void* context) {
    furi_check(context);
    SubGhzProtocolEncoderVagV1* instance = context;
    if(!instance->encoder.is_running || !instance->encoder.repeat) {
        instance->encoder.is_running = false;
        return level_duration_reset();
    }
    LevelDuration value = instance->encoder.upload[instance->encoder.front++];
    if(instance->encoder.front == instance->encoder.size_upload) {
        instance->encoder.front = 0;
        if(!subghz_block_generic_global.endless_tx) instance->encoder.repeat--;
    }
    return value;
}

SubGhzProtocolStatus
    subghz_protocol_encoder_vag_v1_deserialize(void* context, FlipperFormat* flipper_format) {
    furi_check(context);
    SubGhzProtocolEncoderVagV1* instance = context;
    subghz_protocol_encoder_vag_v1_stop(instance);

    SubGhzProtocolStatus status = subghz_block_generic_deserialize_check_count_bit(
        &instance->generic, flipper_format, VAG_V1_BITS);
    if(status != SubGhzProtocolStatusOk) return status;

    uint32_t uid, state;
    uint8_t captured_button;
    if(!vag_v1_parse(instance->generic.data, &uid, &state, &captured_button))
        return SubGhzProtocolStatusErrorParserOthers;

    uint32_t state_override = 0;
    flipper_format_rewind(flipper_format);
    if(flipper_format_read_uint32(flipper_format, "State", &state_override, 1)) {
        state_override &= 0xFFFFFFu;
        if(state_override != 0u) state = state_override;
    }

    subghz_custom_btn_set_original_if_unset(captured_button);
    uint8_t button;
    switch(subghz_custom_btn_get()) {
    case SUBGHZ_CUSTOM_BTN_UP:
        button = VAG_V1_BTN_LOCK;
        break;
    case SUBGHZ_CUSTOM_BTN_DOWN:
        button = VAG_V1_BTN_UNLOCK;
        break;
    default:
        button = subghz_custom_btn_get_original();
        break;
    }
    if(button != VAG_V1_BTN_LOCK && button != VAG_V1_BTN_UNLOCK) button = captured_button;
    subghz_block_generic_global_button_override_get(&button);

    uint32_t next_state;
    if(subghz_block_generic_global_counter_override_get(&next_state)) {
        next_state &= 0xFFFFFFu;
        if(next_state == 0u) next_state = 1u;
    } else {
        int32_t mult = furi_hal_subghz_get_rolling_counter_mult();
        uint32_t presses = (mult < 1 || mult > 1000) ? 1u : (uint32_t)mult;
        next_state = vag_v1_step(state, presses);
    }
    uint64_t frame = vag_v1_build(uid, next_state, button);

    instance->encoder.size_upload = 0;
    instance->overflow = false;
    vag_v1_transmit(instance, frame);
    if(instance->overflow) return SubGhzProtocolStatusErrorEncoderGetUpload;

    uint32_t repeat = 1;
    flipper_format_rewind(flipper_format);
    flipper_format_read_uint32(flipper_format, "Repeat", &repeat, 1);
    instance->encoder.repeat = repeat;

    uint8_t key_data[sizeof(uint64_t)] = {0};
    for(size_t i = 0; i < sizeof(uint64_t); i++) {
        key_data[sizeof(uint64_t) - i - 1] = (frame >> (i * 8)) & 0xFF;
    }
    flipper_format_rewind(flipper_format);
    if(!flipper_format_insert_or_update_hex(flipper_format, "Key", key_data, sizeof(key_data)))
        return SubGhzProtocolStatusErrorParserOthers;
    instance->generic.data = frame;
    instance->generic.cnt = next_state;
    instance->generic.btn = button;
    subghz_block_generic_global.current_cnt = next_state;
    subghz_block_generic_global.current_btn = button;

    instance->encoder.is_running = true;
    return SubGhzProtocolStatusOk;
}

static const SubGhzProtocolEncoder enc_vag_v1_vt = {
    .alloc = subghz_protocol_encoder_vag_v1_alloc,
    .free = subghz_protocol_encoder_vag_v1_free,
    .deserialize = subghz_protocol_encoder_vag_v1_deserialize,
    .stop = subghz_protocol_encoder_vag_v1_stop,
    .yield = subghz_protocol_encoder_vag_v1_yield,
};

const SubGhzProtocol subghz_protocol_vag_v1 = {
    .name = SUBGHZ_PROTOCOL_VAG_V1_NAME,
    .type = SubGhzProtocolTypeDynamic,
    .flag = SubGhzProtocolFlag_433 | SubGhzProtocolFlag_315 | SubGhzProtocolFlag_AM |
            SubGhzProtocolFlag_Decodable | SubGhzProtocolFlag_Load | SubGhzProtocolFlag_Save |
            SubGhzProtocolFlag_Send,
    .decoder = NULL,
    .encoder = &enc_vag_v1_vt,
};

static const SubGhzEncodePluginEntry enc_vag_v1_entry = {
    .name = SUBGHZ_PROTOCOL_VAG_V1_NAME, .encoder = &enc_vag_v1_vt};
static const FlipperAppPluginDescriptor enc_vag_v1_descriptor = {
    .appid = SUBGHZ_ENCODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_ENCODE_PLUGIN_API_VERSION,
    .entry_point = &enc_vag_v1_entry};
const FlipperAppPluginDescriptor* enc_vag_v1_ep(void) {
    return &enc_vag_v1_descriptor;
}
