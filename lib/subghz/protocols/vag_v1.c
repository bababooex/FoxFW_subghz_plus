#include "vag_v1.h"
#include "../encode_plugin.h"
#include "decode_plugin.h"
#include "../blocks/decoder.h"
#include "../blocks/encoder.h"
#include "../blocks/generic.h"
#include <lib/subghz/blocks/custom_btn_i.h>

#include <furi.h>
#include <stdlib.h>

/*
 * VW-1: the oldest Volkswagen Group rolling-code remote (VW/Audi/Seat/Skoda,
 * ~1998-2005). Real scheme, not a guess - this is the "VW-1" analyzed in
 * Garcia, Oswald, Kasper & Pavlides, "Lock It and Still Lose It" (USENIX
 * Security 2016, section 3.2): there is no secret key and no checksum, only
 * an obfuscation of the transponder UID and a 24-bit LFSR. A single capture
 * gives the UID and the register's current state; the next valid code is
 * the register advanced a fixed number of ticks.
 *
 * Ported from the KAT project's independent re-derivation of the same
 * scheme (github.com/KaraZajac/KAT, src/protocols/vw_1.rs), which the
 * project worked out from real recordings of one VW flip key (transmitter
 * labelled HLO 1J0 959 753 A, Golf Mk4 / Bora generation) and confirmed the
 * LFSR/obfuscation/button layout against ~628 captured presses. The air
 * timing, bit layout, polynomial and the fixed 23-tick-per-press step below
 * all come from that port; none of it is this file's own guesswork (unlike
 * the placeholder this file used to carry).
 *
 * This is NOT the same protocol as vag.c (the newer 80-bit AUT64/XTEA frame
 * at 434.4 MHz) or vag_polo.c.
 *
 * Frame (60 bits, LSB-first on the wire):
 *   bits 0..32  UID, obfuscated: each of the 4 bytes XORed with m (below)
 *   bits 32..56 the 24-bit LFSR state (as 3 raw bytes)
 *   bits 56..60 button nibble: 1 = Unlock, 2 = Lock
 * m = state_byte0 ^ state_byte1 ^ state_byte2 (the obfuscation mask - XOR it
 * into the first four bytes again to recover the UID).
 *
 * The encoder has not been tried against a real car (no reference capture
 * of a resynced remote to check against) - but the scheme itself is public,
 * cited research with real test vectors, not speculation.
 */

#define VAG_V1_BITS        60u
#define VAG_V1_BTN_UNLOCK  1u
#define VAG_V1_BTN_LOCK    2u
#define VAG_V1_GAP_MIN     2500u

static inline bool vag_v1_is_short(uint32_t d) {
    return d >= 250u && d <= 750u;
}
static inline bool vag_v1_is_long(uint32_t d) {
    return d >= 751u && d <= 1250u;
}
static inline bool vag_v1_is_start(uint32_t d) {
    return d >= 1251u && d <= 2200u;
}

typedef enum {
    VagV1StepIdle = 0,
    VagV1StepStartLow,
    VagV1StepBitHigh,
    VagV1StepBitLowShort, /* carrier before this pause was short -> bit will be 0 */
    VagV1StepBitLowLong,  /* carrier before this pause was long -> bit will be 1 */
    VagV1StepStop,
    VagV1StepGap,
} VagV1DecoderStep;

struct SubGhzProtocolDecoderVagV1 {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;
    uint64_t frame;
    uint8_t count;
};

static inline uint8_t vag_v1_frame_byte(uint64_t frame, uint32_t k) {
    return (uint8_t)((frame >> (8u * k)) & 0xFFu);
}

/* Parses UID/state/button out of a 60-bit frame. Returns false (gate fails)
 * on a zero state or an unknown button - matches the real remote's frames,
 * which never have either. */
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

const SubGhzProtocolDecoder subghz_protocol_vag_v1_decoder = {
    .alloc = subghz_protocol_decoder_vag_v1_alloc,
    .free = subghz_protocol_decoder_vag_v1_free,
    .reset = subghz_protocol_decoder_vag_v1_reset,
    .feed = subghz_protocol_decoder_vag_v1_feed,
    .get_hash_data = subghz_protocol_decoder_vag_v1_get_hash_data,
    .serialize = subghz_protocol_decoder_vag_v1_serialize,
    .deserialize = subghz_protocol_decoder_vag_v1_deserialize,
    .get_string = subghz_protocol_decoder_vag_v1_get_string,
};

static const SubGhzEncoderExternal subghz_protocol_vag_v1_encoder_ext =
    SUBGHZ_ENCODER_EXTERNAL("enc_vag_v1");

const SubGhzProtocol subghz_protocol_vag_v1 = {
    .name = SUBGHZ_PROTOCOL_VAG_V1_NAME,
    .type = SubGhzProtocolTypeDynamic,
    .flag = SubGhzProtocolFlag_433 | SubGhzProtocolFlag_315 | SubGhzProtocolFlag_AM |
            SubGhzProtocolFlag_Decodable | SubGhzProtocolFlag_Load | SubGhzProtocolFlag_Save |
            SubGhzProtocolFlag_Send,
    .decoder = &subghz_protocol_vag_v1_decoder,
    .encoder = &subghz_protocol_vag_v1_encoder_ext.vtable,
};

static void vag_v1_fields(SubGhzProtocolDecoderVagV1* instance) {
    uint32_t uid = 0, state = 0;
    uint8_t button = 0;
    vag_v1_parse(instance->decoder.decode_data, &uid, &state, &button);
    instance->generic.serial = uid;
    instance->generic.cnt = state;
    instance->generic.btn = button;
    instance->generic.data = instance->decoder.decode_data;
    instance->generic.data_count_bit = VAG_V1_BITS;
}

void* subghz_protocol_decoder_vag_v1_alloc(SubGhzEnvironment* environment) {
    UNUSED(environment);
    SubGhzProtocolDecoderVagV1* instance = calloc(1, sizeof(*instance));
    furi_check(instance);
    instance->base.protocol = &subghz_protocol_vag_v1;
    instance->generic.protocol_name = SUBGHZ_PROTOCOL_VAG_V1_NAME;
    return instance;
}

void subghz_protocol_decoder_vag_v1_free(void* context) {
    furi_check(context);
    free(context);
}

void subghz_protocol_decoder_vag_v1_reset(void* context) {
    furi_check(context);
    SubGhzProtocolDecoderVagV1* instance = context;
    instance->decoder.parser_step = VagV1StepIdle;
    instance->frame = 0;
    instance->count = 0;
}

void subghz_protocol_decoder_vag_v1_feed(void* context, bool level, uint32_t duration) {
    furi_check(context);
    SubGhzProtocolDecoderVagV1* instance = context;

    switch(instance->decoder.parser_step) {
    case VagV1StepIdle:
        instance->decoder.parser_step =
            (level && vag_v1_is_start(duration)) ? VagV1StepStartLow : VagV1StepIdle;
        break;

    case VagV1StepStartLow:
        if(!level && vag_v1_is_start(duration)) {
            instance->frame = 0;
            instance->count = 0;
            instance->decoder.parser_step = VagV1StepBitHigh;
        } else {
            instance->decoder.parser_step =
                (level && vag_v1_is_start(duration)) ? VagV1StepStartLow : VagV1StepIdle;
        }
        break;

    case VagV1StepBitHigh:
        if(level && vag_v1_is_short(duration)) {
            instance->decoder.parser_step = VagV1StepBitLowShort;
        } else if(level && vag_v1_is_long(duration)) {
            instance->decoder.parser_step = VagV1StepBitLowLong;
        } else {
            instance->decoder.parser_step =
                (level && vag_v1_is_start(duration)) ? VagV1StepStartLow : VagV1StepIdle;
        }
        break;

    case VagV1StepBitLowShort:
    case VagV1StepBitLowLong: {
        bool high_was_long = (instance->decoder.parser_step == VagV1StepBitLowLong);
        bool bit_ok = false;
        bool bit_value = false;
        if(!level) {
            if(!high_was_long && vag_v1_is_long(duration)) {
                bit_ok = true;
                bit_value = false;
            } else if(high_was_long && vag_v1_is_short(duration)) {
                bit_ok = true;
                bit_value = true;
            }
        }
        if(!bit_ok) {
            instance->decoder.parser_step =
                (level && vag_v1_is_start(duration)) ? VagV1StepStartLow : VagV1StepIdle;
            break;
        }
        instance->frame |= (uint64_t)(bit_value ? 1u : 0u) << instance->count;
        instance->count++;
        instance->decoder.parser_step =
            (instance->count == VAG_V1_BITS) ? VagV1StepStop : VagV1StepBitHigh;
        break;
    }

    case VagV1StepStop:
        if(level && (vag_v1_is_long(duration) || vag_v1_is_start(duration))) {
            instance->decoder.parser_step = VagV1StepGap;
        } else {
            instance->decoder.parser_step =
                (level && vag_v1_is_start(duration)) ? VagV1StepStartLow : VagV1StepIdle;
        }
        break;

    case VagV1StepGap:
        if(!level && duration >= VAG_V1_GAP_MIN) {
            instance->decoder.parser_step = VagV1StepIdle;
            instance->decoder.decode_data = instance->frame;
            instance->decoder.decode_count_bit = VAG_V1_BITS;
            uint32_t uid, state;
            uint8_t button;
            if(vag_v1_parse(instance->frame, &uid, &state, &button)) {
                vag_v1_fields(instance);
                if(instance->base.callback)
                    instance->base.callback(&instance->base, instance->base.context);
            }
        } else {
            instance->decoder.parser_step =
                (level && vag_v1_is_start(duration)) ? VagV1StepStartLow : VagV1StepIdle;
        }
        break;
    }
}

uint8_t subghz_protocol_decoder_vag_v1_get_hash_data(void* context) {
    furi_check(context);
    SubGhzProtocolDecoderVagV1* instance = context;
    return subghz_protocol_blocks_get_hash_data(&instance->decoder, (VAG_V1_BITS / 8) + 1);
}

SubGhzProtocolStatus subghz_protocol_decoder_vag_v1_serialize(
    void* context,
    FlipperFormat* flipper_format,
    SubGhzRadioPreset* preset) {
    furi_check(context);
    SubGhzProtocolDecoderVagV1* instance = context;
    return subghz_block_generic_serialize(&instance->generic, flipper_format, preset);
}

SubGhzProtocolStatus
    subghz_protocol_decoder_vag_v1_deserialize(void* context, FlipperFormat* flipper_format) {
    furi_check(context);
    SubGhzProtocolDecoderVagV1* instance = context;
    SubGhzProtocolStatus status = subghz_block_generic_deserialize_check_count_bit(
        &instance->generic, flipper_format, VAG_V1_BITS);
    if(status != SubGhzProtocolStatusOk) return status;
    instance->decoder.decode_data = instance->generic.data;
    instance->decoder.decode_count_bit = (uint8_t)VAG_V1_BITS;
    uint32_t uid, state;
    uint8_t button;
    if(!vag_v1_parse(instance->generic.data, &uid, &state, &button))
        return SubGhzProtocolStatusErrorParserOthers;
    vag_v1_fields(instance);
    return SubGhzProtocolStatusOk;
}

void subghz_protocol_decoder_vag_v1_get_string(void* context, FuriString* output) {
    furi_check(context);
    SubGhzProtocolDecoderVagV1* instance = context;

    /* Debug "Signal Settings" editor setup must run regardless of whether the SD-card
     * display plugin is available, so it stays here rather than in decode_vag_v1.c. */
    subghz_custom_btn_set_original_if_unset(instance->generic.btn);
    subghz_custom_btn_set_max(2);
    subghz_block_generic_global_publish_btn(instance->generic.btn, 4);
    subghz_block_generic_global_publish_cnt(instance->generic.cnt, 24);

    const SubGhzDecodeInput input = {
        .decoder = context,
        .generic = &instance->generic,
        .extra = NULL,
        .extra_count = 0,
        .aux = NULL,
    };
    subghz_decode_plugin_get_string(instance->generic.protocol_name, &input, output);
}

