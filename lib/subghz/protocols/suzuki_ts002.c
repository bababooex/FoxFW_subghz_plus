#include "suzuki_ts002.h"
#include "../blocks/custom_btn_i.h"
#include "../blocks/decoder.h"
#include "../blocks/generic.h"
#include "../encode_plugin.h"
#include "decode_plugin.h"

#include <furi.h>
#include <stdlib.h>

/*
 * Suzuki TS002: Calsonic Kansei's two-button remote key for Suzuki (the
 * case reads "Calsonic Kansei Corp. TS002"). KAT's own decoder
 * (github.com/KaraZajac/KAT, src/protocols/suzuki_ts002.rs), worked out
 * from four real recordings (230 presses); no other reference reads this
 * signal. Not our suzuki.c (a different frame/timing).
 *
 * Decode + encode: the encoder is KAT's own "next press" rule (counter+1,
 * mod 512; Lock/Unlock, or the captured button again without its held
 * flag; the 13 fixed mask bits carried over unchanged) - KAT itself has
 * not tried this against a real car either, so treat a resynced remote
 * with the usual caution.
 *
 * Air format (AM, 433.91 MHz): pulse-width cells of 3 units (Te=256.8us):
 * bit 1 = HIGH 2 units + LOW 1 unit, bit 0 = HIGH 1 unit + LOW 2 units. A
 * press: 4 "0" cells, then the frame 4 times (a sync of 4 units carrier +
 * 4 units pause, 72 data bits, then 72 more cells that must ALL be "1" -
 * not stored, just a gate), then one more unit of carrier.
 *
 * Frame (72 bits): a fixed head byte (0x14 on the one remote recorded, not
 * itself checked here), a button byte (0x01 Lock, 0x02 Unlock, +0x20 once
 * held), a 24-bit ID, and a 32-bit "code". The code is NOT a cipher: it
 * holds the low 8 bits of the press counter (inverted, spread across four
 * bit-pairs - see C_POS) and, in the remaining 24 bits (R_POS), the ID
 * rotated left by that same counter byte and XORed with a mask built from
 * more counter bits, the button's low 2 bits, and 13 bits that stayed
 * constant across all 230 frames KAT read (FIXED_MASK / FIXED_SEEN) - the
 * gate is exactly reproducing that mask from the frame and checking it
 * against what the counter/button say it should be.
 *
 * Encoder (TX) externalized 2026-12-12: see
 * applications/main/subghz/protocols_ext/enc_suzuki_ts002.c. get_string's
 * display formatting externalized to decode_suzuki_ts002.c; the
 * de-obfuscation helpers below stay here because deserialize() (which
 * must keep working without an SD card) needs them too.
 */

#define SUZUKI_TS002_TE 257u
#define SUZUKI_TS002_TOL 110u
#define SUZUKI_TS002_SYNC_MIN 800u
#define SUZUKI_TS002_SYNC_MAX 1300u
#define SUZUKI_TS002_DATA_BITS 72u
#define SUZUKI_TS002_FILL_BITS 72u
#define SUZUKI_TS002_HELD 0x20u

static inline bool suzuki_ts002_is_short(uint32_t d) {
    uint32_t diff = (d > SUZUKI_TS002_TE) ? d - SUZUKI_TS002_TE : SUZUKI_TS002_TE - d;
    return diff <= SUZUKI_TS002_TOL;
}
static inline bool suzuki_ts002_is_long(uint32_t d) {
    uint32_t ref = 2u * SUZUKI_TS002_TE;
    uint32_t diff = (d > ref) ? d - ref : ref - d;
    return diff <= SUZUKI_TS002_TOL;
}
static inline bool suzuki_ts002_is_sync(uint32_t d) {
    return d >= SUZUKI_TS002_SYNC_MIN && d <= SUZUKI_TS002_SYNC_MAX;
}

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
#define SUZUKI_TS002_FIXED_SEEN 0x0020C4u

typedef enum {
    SuzukiTs002StepIdle = 0,
    SuzukiTs002StepSyncLow,
    SuzukiTs002StepHigh,
    SuzukiTs002StepLow,
} SuzukiTs002DecoderStep;

struct SubGhzProtocolDecoderSuzukiTs002 {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;
    uint32_t high; /* the duration of the cell's carrier half, while waiting for its pause */
    uint64_t hi64; /* the first 64 of the 72 data bits */
    uint8_t lo8; /* the last 8 of the 72 data bits */
    uint16_t count; /* 0..144 (72 data + 72 fill) */
};

const SubGhzProtocolDecoder subghz_protocol_suzuki_ts002_decoder = {
    .alloc = subghz_protocol_decoder_suzuki_ts002_alloc,
    .free = subghz_protocol_decoder_suzuki_ts002_free,
    .reset = subghz_protocol_decoder_suzuki_ts002_reset,
    .feed = subghz_protocol_decoder_suzuki_ts002_feed,
    .get_hash_data = subghz_protocol_decoder_suzuki_ts002_get_hash_data,
    .serialize = subghz_protocol_decoder_suzuki_ts002_serialize,
    .deserialize = subghz_protocol_decoder_suzuki_ts002_deserialize,
    .get_string = subghz_protocol_decoder_suzuki_ts002_get_string,
};

static const SubGhzEncoderExternal subghz_protocol_suzuki_ts002_encoder_ext =
    SUBGHZ_ENCODER_EXTERNAL("enc_suzuki_ts002");

const SubGhzProtocol subghz_protocol_suzuki_ts002 = {
    .name = SUBGHZ_PROTOCOL_SUZUKI_TS002_NAME,
    .type = SubGhzProtocolTypeDynamic,
    .flag = SubGhzProtocolFlag_433 | SubGhzProtocolFlag_AM | SubGhzProtocolFlag_Decodable |
            SubGhzProtocolFlag_Load | SubGhzProtocolFlag_Save | SubGhzProtocolFlag_Send,
    .decoder = &subghz_protocol_suzuki_ts002_decoder,
    .encoder = &subghz_protocol_suzuki_ts002_encoder_ext.vtable,
};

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
    generic->data_2 = fixed; /* the 13 fixed mask bits, carried over unchanged by the encoder */
    generic->extra_check = (fixed == SUZUKI_TS002_FIXED_SEEN) ? 1 : 0;
    return true;
}

void* subghz_protocol_decoder_suzuki_ts002_alloc(SubGhzEnvironment* environment) {
    UNUSED(environment);
    SubGhzProtocolDecoderSuzukiTs002* instance = calloc(1, sizeof(*instance));
    furi_check(instance);
    instance->base.protocol = &subghz_protocol_suzuki_ts002;
    instance->generic.protocol_name = SUBGHZ_PROTOCOL_SUZUKI_TS002_NAME;
    return instance;
}

void subghz_protocol_decoder_suzuki_ts002_free(void* context) {
    furi_check(context);
    free(context);
}

void subghz_protocol_decoder_suzuki_ts002_reset(void* context) {
    furi_check(context);
    SubGhzProtocolDecoderSuzukiTs002* instance = context;
    instance->decoder.parser_step = SuzukiTs002StepIdle;
}

static void
    suzuki_ts002_restart(SubGhzProtocolDecoderSuzukiTs002* instance, bool level, uint32_t duration) {
    instance->decoder.parser_step =
        (level && suzuki_ts002_is_sync(duration)) ? SuzukiTs002StepSyncLow : SuzukiTs002StepIdle;
}

void subghz_protocol_decoder_suzuki_ts002_feed(void* context, bool level, uint32_t duration) {
    furi_check(context);
    SubGhzProtocolDecoderSuzukiTs002* instance = context;

    switch(instance->decoder.parser_step) {
    case SuzukiTs002StepIdle:
        suzuki_ts002_restart(instance, level, duration);
        break;

    case SuzukiTs002StepSyncLow:
        if(!level && suzuki_ts002_is_sync(duration)) {
            instance->hi64 = 0;
            instance->lo8 = 0;
            instance->count = 0;
            instance->decoder.parser_step = SuzukiTs002StepHigh;
        } else {
            suzuki_ts002_restart(instance, level, duration);
        }
        break;

    case SuzukiTs002StepHigh:
        if(level && (suzuki_ts002_is_short(duration) || suzuki_ts002_is_long(duration))) {
            instance->high = duration;
            instance->decoder.parser_step = SuzukiTs002StepLow;
        } else {
            suzuki_ts002_restart(instance, level, duration);
        }
        break;

    case SuzukiTs002StepLow: {
        bool bit;
        bool ok = true;
        if(!level && suzuki_ts002_is_long(instance->high) && suzuki_ts002_is_short(duration)) {
            bit = true;
        } else if(!level && suzuki_ts002_is_short(instance->high) && suzuki_ts002_is_long(duration)) {
            bit = false;
        } else {
            ok = false;
            bit = false;
        }
        if(!ok) {
            suzuki_ts002_restart(instance, level, duration);
            break;
        }

        if(instance->count < SUZUKI_TS002_DATA_BITS) {
            if(instance->count < 64) {
                instance->hi64 = (instance->hi64 << 1) | (bit ? 1u : 0u);
            } else {
                instance->lo8 = (uint8_t)((instance->lo8 << 1) | (bit ? 1u : 0u));
            }
        } else if(!bit) {
            /* A 0 among the all-1 fill bits: not a valid frame. */
            instance->decoder.parser_step = SuzukiTs002StepIdle;
            break;
        }
        instance->count++;
        instance->decoder.parser_step = SuzukiTs002StepHigh;
        if(instance->count == SUZUKI_TS002_DATA_BITS + SUZUKI_TS002_FILL_BITS) {
            instance->decoder.parser_step = SuzukiTs002StepIdle;
            if(suzuki_ts002_fields(&instance->generic, instance->hi64, instance->lo8)) {
                if(instance->base.callback)
                    instance->base.callback(&instance->base, instance->base.context);
            }
        }
        break;
    }
    }
}

uint8_t subghz_protocol_decoder_suzuki_ts002_get_hash_data(void* context) {
    furi_check(context);
    SubGhzProtocolDecoderSuzukiTs002* instance = context;
    return subghz_protocol_blocks_get_hash_data(
        &instance->decoder, (instance->decoder.decode_count_bit / 8) + 1);
}

SubGhzProtocolStatus subghz_protocol_decoder_suzuki_ts002_serialize(
    void* context,
    FlipperFormat* flipper_format,
    SubGhzRadioPreset* preset) {
    furi_check(context);
    SubGhzProtocolDecoderSuzukiTs002* instance = context;
    SubGhzProtocolStatus status =
        subghz_block_generic_serialize(&instance->generic, flipper_format, preset);
    if(status != SubGhzProtocolStatusOk) return status;
    uint32_t lo8 = instance->generic.seed;
    if(!flipper_format_insert_or_update_uint32(flipper_format, "Lo8", &lo8, 1))
        return SubGhzProtocolStatusErrorParserOthers;
    return SubGhzProtocolStatusOk;
}

SubGhzProtocolStatus
    subghz_protocol_decoder_suzuki_ts002_deserialize(void* context, FlipperFormat* flipper_format) {
    furi_check(context);
    SubGhzProtocolDecoderSuzukiTs002* instance = context;
    SubGhzProtocolStatus status =
        subghz_block_generic_deserialize_check_count_bit(&instance->generic, flipper_format, 64);
    if(status != SubGhzProtocolStatusOk) return status;
    uint32_t lo8 = 0;
    flipper_format_rewind(flipper_format);
    flipper_format_read_uint32(flipper_format, "Lo8", &lo8, 1);
    if(!suzuki_ts002_fields(&instance->generic, instance->generic.data, (uint8_t)lo8))
        return SubGhzProtocolStatusErrorParserOthers;
    return SubGhzProtocolStatusOk;
}

void subghz_protocol_decoder_suzuki_ts002_get_string(void* context, FuriString* output) {
    furi_check(context);
    SubGhzProtocolDecoderSuzukiTs002* instance = context;
    /* Debug "Signal Settings" editor setup must run regardless of whether the SD-card
     * display plugin is available, so it stays here rather than in decode_suzuki_ts002.c. */
    subghz_custom_btn_set_original_if_unset(instance->generic.btn);
    subghz_custom_btn_set_max(2);
    subghz_block_generic_global_publish_btn(instance->generic.btn, 8);
    subghz_block_generic_global_publish_cnt(instance->generic.cnt, 9);

    const SubGhzDecodeInput input = {
        .decoder = context,
        .generic = &instance->generic,
        .extra = NULL,
        .extra_count = 0,
        .aux = NULL,
    };
    subghz_decode_plugin_get_string(instance->generic.protocol_name, &input, output);
}
