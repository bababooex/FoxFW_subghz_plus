/* enc_suzuki_ts002.fal : SD encoder for suzuki_ts002 (externalized 2026-12-12). */
/* plugin-unique globals (fbt also links plugin sources into firmware.elf) */
#define subghz_protocol_suzuki_ts002 enc_suzuki_ts002__subghz_protocol_suzuki_ts002
#define subghz_protocol_encoder_suzuki_ts002_alloc \
    enc_suzuki_ts002__subghz_protocol_encoder_suzuki_ts002_alloc
#define subghz_protocol_encoder_suzuki_ts002_free \
    enc_suzuki_ts002__subghz_protocol_encoder_suzuki_ts002_free
#define subghz_protocol_encoder_suzuki_ts002_deserialize \
    enc_suzuki_ts002__subghz_protocol_encoder_suzuki_ts002_deserialize
#define subghz_protocol_encoder_suzuki_ts002_stop \
    enc_suzuki_ts002__subghz_protocol_encoder_suzuki_ts002_stop
#define subghz_protocol_encoder_suzuki_ts002_yield \
    enc_suzuki_ts002__subghz_protocol_encoder_suzuki_ts002_yield
#include <lib/subghz/encode_plugin.h>
#include <flipper_application/flipper_application.h>
#include <string.h>
#include <lib/subghz/protocols/suzuki_ts002.h>
#include <lib/subghz/blocks/encoder.h>
#include <lib/subghz/blocks/generic.h>
#include <lib/subghz/blocks/custom_btn_i.h>
#include <furi.h>
#include <furi_hal.h>

/* Same de-obfuscation tables/helpers as lib/subghz/protocols/suzuki_ts002.c - duplicated
 * here because this plugin is its own translation unit; see that file for the writeup. */

/* Code bit that holds r0..r23 (r0 is the frame's first/MSB-most of the 24). */
static const uint8_t suzuki_ts002_r_pos[24] = {25, 24, 21, 20, 3,  2,  1,  0,  19, 18, 15, 14,
                                                13, 12, 11, 10, 7,  6,  5,  4,  29, 28, 27, 26};
/* Code bit that holds the inverse of counter bit 0..7. */
static const uint8_t suzuki_ts002_c_pos[8] = {30, 31, 16, 17, 8, 9, 22, 23};
/* Mask index (r number, 0 = bit 23) that holds the inverse of counter bit 0..8. */
static const uint8_t suzuki_ts002_c_mask[9] = {9, 8, 19, 18, 5, 4, 15, 14, 13};
/* Mask indices of the button byte's bit 1 and bit 0. */
static const uint8_t suzuki_ts002_b_mask[2] = {2, 3};
#define SUZUKI_TS002_FIXED_MASK 0xC338CFu
#define SUZUKI_TS002_HELD       0x20u
#define SUZUKI_TS002_DATA_BITS  72u
#define SUZUKI_TS002_FILL_BITS  72u
#define SUZUKI_TS002_TE         257u

static uint32_t suzuki_ts002_rotl24(uint32_t value, uint32_t by) {
    by %= 24u;
    if(by == 0) return value & 0xFFFFFFu;
    return ((value << by) | (value >> (24u - by))) & 0xFFFFFFu;
}

static uint32_t suzuki_ts002_mask(uint16_t counter, uint8_t button) {
    uint32_t m = 0;
    for(int i = 0; i < 9; i++) {
        uint32_t bit = (~((uint32_t)counter >> i)) & 1u;
        m |= bit << (23 - suzuki_ts002_c_mask[i]);
    }
    m |= (uint32_t)((button >> 1) & 1u) << (23 - suzuki_ts002_b_mask[0]);
    m |= (uint32_t)(button & 1u) << (23 - suzuki_ts002_b_mask[1]);
    return m;
}

static bool suzuki_ts002_fields(SubGhzBlockGeneric* generic, uint64_t hi64, uint8_t lo8) {
    uint32_t id = (uint32_t)((hi64 >> 24) & 0xFFFFFFu);
    if(id == 0 || id == 0xFFFFFFu) return false;
    uint8_t button = (uint8_t)((hi64 >> 48) & 0xFFu);
    uint32_t code = (uint32_t)(((hi64 & 0xFFFFFFu) << 8) | lo8);

    uint16_t low = 0;
    for(int i = 0; i < 8; i++) {
        uint32_t bit = (~(code >> suzuki_ts002_c_pos[i])) & 1u;
        low |= (uint16_t)(bit << i);
    }
    uint32_t r = 0;
    for(int i = 0; i < 24; i++) {
        r = (r << 1) | ((code >> suzuki_ts002_r_pos[i]) & 1u);
    }
    uint32_t m = r ^ suzuki_ts002_rotl24(id, low);
    uint16_t counter = low;
    {
        uint32_t bit9 = (~(m >> (23 - suzuki_ts002_c_mask[8]))) & 1u;
        counter |= (uint16_t)(bit9 << 8);
    }
    uint32_t fixed_inv = (~(uint32_t)SUZUKI_TS002_FIXED_MASK) & 0xFFFFFFu;
    if((m & fixed_inv) != suzuki_ts002_mask(counter, button)) return false;

    uint32_t fixed = m & SUZUKI_TS002_FIXED_MASK;
    generic->data = hi64;
    generic->data_count_bit = 64;
    generic->seed = lo8;
    generic->serial = id;
    generic->btn = button;
    generic->cnt = counter;
    generic->data_2 = fixed;
    return true;
}

/* Bit `i` (0 = the frame's last/LSB-most bit, 71 = its first/MSB-most) of
 * the 72-bit frame split the same way the decoder accumulates it: the top
 * 64 bits in hi64, the bottom 8 in lo8. */
static inline bool suzuki_ts002_frame_bit(uint64_t hi64, uint8_t lo8, int i) {
    if(i >= 8) return ((hi64 >> (i - 8)) & 1u) != 0;
    return ((lo8 >> i) & 1u) != 0;
}

/* The inverse of suzuki_ts002_fields()'s de-obfuscation: rebuilds the
 * 72-bit frame (as hi64/lo8) from head/button/id/counter/fixed. Same
 * construction as KAT's own Fields::frame(). */
static void suzuki_ts002_build(
    uint8_t head,
    uint8_t button,
    uint32_t id,
    uint16_t counter,
    uint32_t fixed,
    uint64_t* hi64_out,
    uint8_t* lo8_out) {
    uint32_t r = suzuki_ts002_rotl24(id, counter & 0xFFu) ^ suzuki_ts002_mask(counter, button) ^
                 (fixed & SUZUKI_TS002_FIXED_MASK);
    uint32_t code = 0;
    for(int k = 0; k < 24; k++) {
        uint32_t bit = (r >> (23 - k)) & 1u;
        code |= bit << suzuki_ts002_r_pos[k];
    }
    for(int i = 0; i < 8; i++) {
        uint32_t bit = (~((uint32_t)counter >> i)) & 1u;
        code |= bit << suzuki_ts002_c_pos[i];
    }
    uint64_t hi64 = ((uint64_t)head << 56) | ((uint64_t)button << 48) |
                    ((uint64_t)(id & 0xFFFFFFu) << 24) | (uint64_t)((code >> 8) & 0xFFFFFFu);
    *hi64_out = hi64;
    *lo8_out = (uint8_t)(code & 0xFFu);
}

#define SUZUKI_TS002_COPIES 4u
#define SUZUKI_TS002_LEAD_ZEROS 4u
#define SUZUKI_TS002_FINAL_GAP 10000u
#define SUZUKI_TS002_UPLOAD_CAPACITY                                                \
    (2u * SUZUKI_TS002_LEAD_ZEROS +                                                 \
     SUZUKI_TS002_COPIES * (2u + 2u * SUZUKI_TS002_DATA_BITS + 2u * SUZUKI_TS002_FILL_BITS) + \
     4u)

typedef struct SubGhzProtocolEncoderSuzukiTs002 {
    SubGhzProtocolEncoderBase base;
    SubGhzProtocolBlockEncoder encoder;
    SubGhzBlockGeneric generic;
    bool overflow;
} SubGhzProtocolEncoderSuzukiTs002;

static void
    suzuki_ts002_emit(SubGhzProtocolEncoderSuzukiTs002* instance, bool level, uint32_t duration) {
    size_t size = instance->encoder.size_upload;
    LevelDuration* upload = instance->encoder.upload;
    if(size && level_duration_get_level(upload[size - 1]) == level) {
        upload[size - 1] =
            level_duration_make(level, duration + level_duration_get_duration(upload[size - 1]));
    } else if(size < SUZUKI_TS002_UPLOAD_CAPACITY) {
        upload[size] = level_duration_make(level, duration);
        instance->encoder.size_upload++;
    } else {
        instance->overflow = true;
    }
}

/* A press: 4 "0" cells, the frame SUZUKI_TS002_COPIES times back-to-back
 * (each its own sync + 72 data bits + 72 "1" fill bits, no gap between
 * copies), then one more unit of carrier and the final gap - same as
 * KAT's own upload(). */
static void
    suzuki_ts002_transmit(SubGhzProtocolEncoderSuzukiTs002* instance, uint64_t hi64, uint8_t lo8) {
    for(uint32_t i = 0; i < SUZUKI_TS002_LEAD_ZEROS; i++) {
        suzuki_ts002_emit(instance, true, SUZUKI_TS002_TE);
        suzuki_ts002_emit(instance, false, 2u * SUZUKI_TS002_TE);
    }
    for(uint32_t copy = 0; copy < SUZUKI_TS002_COPIES; copy++) {
        suzuki_ts002_emit(instance, true, 4u * SUZUKI_TS002_TE);
        suzuki_ts002_emit(instance, false, 4u * SUZUKI_TS002_TE);
        for(int i = (int)SUZUKI_TS002_DATA_BITS - 1; i >= 0; i--) {
            bool one = suzuki_ts002_frame_bit(hi64, lo8, i);
            suzuki_ts002_emit(instance, true, one ? 2u * SUZUKI_TS002_TE : SUZUKI_TS002_TE);
            suzuki_ts002_emit(instance, false, one ? SUZUKI_TS002_TE : 2u * SUZUKI_TS002_TE);
        }
        for(uint32_t i = 0; i < SUZUKI_TS002_FILL_BITS; i++) {
            suzuki_ts002_emit(instance, true, 2u * SUZUKI_TS002_TE);
            suzuki_ts002_emit(instance, false, SUZUKI_TS002_TE);
        }
    }
    suzuki_ts002_emit(instance, true, SUZUKI_TS002_TE);
    suzuki_ts002_emit(instance, false, SUZUKI_TS002_FINAL_GAP);
}

static void* subghz_protocol_encoder_suzuki_ts002_alloc(SubGhzEnvironment* environment) {
    UNUSED(environment);
    SubGhzProtocolEncoderSuzukiTs002* instance = calloc(1, sizeof(*instance));
    furi_check(instance);
    instance->base.protocol = &subghz_protocol_suzuki_ts002;
    instance->generic.protocol_name = SUBGHZ_PROTOCOL_SUZUKI_TS002_NAME;
    instance->encoder.upload = malloc(SUZUKI_TS002_UPLOAD_CAPACITY * sizeof(LevelDuration));
    furi_check(instance->encoder.upload);
    return instance;
}

static void subghz_protocol_encoder_suzuki_ts002_free(void* context) {
    furi_check(context);
    SubGhzProtocolEncoderSuzukiTs002* instance = context;
    free(instance->encoder.upload);
    free(instance);
}

static void subghz_protocol_encoder_suzuki_ts002_stop(void* context) {
    furi_check(context);
    SubGhzProtocolEncoderSuzukiTs002* instance = context;
    instance->encoder.is_running = false;
    instance->encoder.front = 0;
}

static LevelDuration subghz_protocol_encoder_suzuki_ts002_yield(void* context) {
    furi_check(context);
    SubGhzProtocolEncoderSuzukiTs002* instance = context;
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

static SubGhzProtocolStatus subghz_protocol_encoder_suzuki_ts002_deserialize(
    void* context, FlipperFormat* flipper_format) {
    furi_check(context);
    SubGhzProtocolEncoderSuzukiTs002* instance = context;
    subghz_protocol_encoder_suzuki_ts002_stop(instance);

    SubGhzProtocolStatus status =
        subghz_block_generic_deserialize_check_count_bit(&instance->generic, flipper_format, 64);
    if(status != SubGhzProtocolStatusOk) return status;
    uint32_t lo8_u32 = 0;
    flipper_format_rewind(flipper_format);
    flipper_format_read_uint32(flipper_format, "Lo8", &lo8_u32, 1);
    uint8_t lo8 = (uint8_t)lo8_u32;
    if(!suzuki_ts002_fields(&instance->generic, instance->generic.data, lo8))
        return SubGhzProtocolStatusErrorParserOthers;

    uint8_t captured_button = instance->generic.btn;
    subghz_custom_btn_set_original_if_unset(captured_button);
    uint8_t button;
    switch(subghz_custom_btn_get()) {
    case SUBGHZ_CUSTOM_BTN_UP:
        button = 0x01; /* Lock */
        break;
    case SUBGHZ_CUSTOM_BTN_DOWN:
        button = 0x02; /* Unlock */
        break;
    default:
        button = subghz_custom_btn_get_original() & (uint8_t)~SUZUKI_TS002_HELD;
        break;
    }
    if(button != 0x01 && button != 0x02) button = captured_button & (uint8_t)~SUZUKI_TS002_HELD;

    uint8_t head = (uint8_t)((instance->generic.data >> 56) & 0xFFu);
    uint32_t fixed = (uint32_t)instance->generic.data_2;

    /* "Next press": the counter advances (9 bits, wraps); the 13 fixed
     * mask bits stay as captured - same rule as KAT's own Fields::next(). */
    int32_t mult = furi_hal_subghz_get_rolling_counter_mult();
    uint32_t presses = (mult < 1 || mult > 512) ? 1u : (uint32_t)mult;
    uint16_t counter = (uint16_t)instance->generic.cnt;
    for(uint32_t p = 0; p < presses; p++) counter = (uint16_t)((counter + 1u) & 0x1FFu);

    uint64_t hi64;
    uint8_t lo8_out;
    suzuki_ts002_build(head, button, instance->generic.serial, counter, fixed, &hi64, &lo8_out);

    instance->encoder.size_upload = 0;
    instance->overflow = false;
    suzuki_ts002_transmit(instance, hi64, lo8_out);
    if(instance->overflow) return SubGhzProtocolStatusErrorEncoderGetUpload;

    uint32_t repeat = 1;
    flipper_format_rewind(flipper_format);
    flipper_format_read_uint32(flipper_format, "Repeat", &repeat, 1);
    instance->encoder.repeat = repeat;

    /* Persist the advanced frame back into "Key"/"Lo8" - so a second press
     * in the same Transmitter session (deserialize called again without
     * the file being reloaded from disk) continues from here, not from
     * the frame that was originally captured. Same pattern as vag_v1.c. */
    uint8_t key_data[sizeof(uint64_t)] = {0};
    for(size_t i = 0; i < sizeof(uint64_t); i++) {
        key_data[sizeof(uint64_t) - i - 1] = (uint8_t)((hi64 >> (i * 8)) & 0xFFu);
    }
    flipper_format_rewind(flipper_format);
    if(!flipper_format_insert_or_update_hex(flipper_format, "Key", key_data, sizeof(key_data)))
        return SubGhzProtocolStatusErrorParserOthers;
    uint32_t lo8_save = lo8_out;
    flipper_format_rewind(flipper_format);
    if(!flipper_format_insert_or_update_uint32(flipper_format, "Lo8", &lo8_save, 1))
        return SubGhzProtocolStatusErrorParserOthers;

    suzuki_ts002_fields(&instance->generic, hi64, lo8_out);
    subghz_block_generic_global.current_cnt = instance->generic.cnt;
    subghz_block_generic_global.current_btn = instance->generic.btn;

    instance->encoder.is_running = true;
    return SubGhzProtocolStatusOk;
}

static const SubGhzProtocolEncoder enc_suzuki_ts002_vt = {
    .alloc = subghz_protocol_encoder_suzuki_ts002_alloc,
    .free = subghz_protocol_encoder_suzuki_ts002_free,
    .deserialize = subghz_protocol_encoder_suzuki_ts002_deserialize,
    .stop = subghz_protocol_encoder_suzuki_ts002_stop,
    .yield = subghz_protocol_encoder_suzuki_ts002_yield,
};

const SubGhzProtocol subghz_protocol_suzuki_ts002 = {
    .name = SUBGHZ_PROTOCOL_SUZUKI_TS002_NAME,
    .type = SubGhzProtocolTypeDynamic,
    .flag = SubGhzProtocolFlag_433 | SubGhzProtocolFlag_AM | SubGhzProtocolFlag_Decodable |
            SubGhzProtocolFlag_Load | SubGhzProtocolFlag_Save | SubGhzProtocolFlag_Send,
    .decoder = NULL,
    .encoder = &enc_suzuki_ts002_vt,
};

static const SubGhzEncodePluginEntry enc_suzuki_ts002_entry = {
    .name = SUBGHZ_PROTOCOL_SUZUKI_TS002_NAME, .encoder = &enc_suzuki_ts002_vt};
static const FlipperAppPluginDescriptor enc_suzuki_ts002_descriptor = {
    .appid = SUBGHZ_ENCODE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_ENCODE_PLUGIN_API_VERSION,
    .entry_point = &enc_suzuki_ts002_entry};
const FlipperAppPluginDescriptor* enc_suzuki_ts002_ep(void) {
    return &enc_suzuki_ts002_descriptor;
}
