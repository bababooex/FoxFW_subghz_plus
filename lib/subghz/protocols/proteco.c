#include "proteco.h"
#include "../blocks/decoder.h"
#include "../blocks/generic.h"
#include "../blocks/custom_btn_i.h"
#include "../encode_plugin.h"
#include "decode_plugin.h"

#include <furi.h>
#include <stdlib.h>

/*
 * Proteco MOVER gate remotes - 24-bit fixed code (22-bit serial, 2-bit
 * button). Ported from RogueMaster's lib/subghz/protocols/proteco.c (another
 * Flipper firmware fork; RogueMaster registers it, this tree didn't have
 * it), cross-checked against the KAT project's independent re-derivation
 * (github.com/KaraZajac/KAT, src/protocols/proteco.rs). Both agree on the
 * timing, frame layout and button table below; RogueMaster's own unit-test
 * captures are real recordings of one TX3 remote's buttons A/B/C.
 *
 * Air format (AM, 433.92 MHz): CAME-style line coding at Te ~440us (CAME
 * proper runs at ~320us - this remote's own oscillator is just slower). A
 * frame: a guard LOW of ~20.5*Te (~9.0 ms), a start HIGH of one Te, then 24
 * cells MSB-first, each a LOW then a HIGH: LOW 2*Te + HIGH Te = bit 1, LOW
 * Te + HIGH 2*Te = bit 0. The frame repeats while the button is held - the
 * LOW that closes one frame (checked against the frame's own measured Te,
 * 18.5..22.5 Te) is simultaneously the next frame's guard, so a held button
 * is read as one guard followed by back-to-back frames with no extra gap
 * between them.
 *
 * No checksum, no counter - this is a fixed code.
 */

#define PROTECO_TE_SHORT     440u
#define PROTECO_TE_LONG      880u
#define PROTECO_TE_DELTA     150u
#define PROTECO_BITS         24u
#define PROTECO_GUARD_MIN    (PROTECO_TE_SHORT * 4u)
#define PROTECO_GUARD_TE_X2_MIN 37u
#define PROTECO_GUARD_TE_X2_MAX 45u
#define PROTECO_BTN_MASK     0x3u

static inline bool proteco_in_tol(uint32_t x, uint32_t ref) {
    uint32_t diff = (x < ref) ? (ref - x) : (x - ref);
    return diff < (uint32_t)PROTECO_TE_DELTA;
}
#define PROTECO_IN_TOL(x, ref) proteco_in_tol((uint32_t)(x), (uint32_t)(ref))

/* subghz_protocol_proteco_btn: raw low 2 bits -> button 1..4 (so 0 keeps its
 * "no button seen yet" meaning). Raw 2 = A (the gate), raw 0 = B, raw 1 = C -
 * a TX3's real buttons; raw 3 = button 4, unverified (no sample seen). */
static const uint8_t proteco_btn[4] = {2, 3, 1, 4};

typedef enum {
    ProtecoStepReset = 0,
    ProtecoStepFoundStartBit,
    ProtecoStepSaveDuration,
    ProtecoStepCheckDuration,
} ProtecoDecoderStep;

struct SubGhzProtocolDecoderProteco {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;
    uint32_t te_sum;
    uint32_t guard;
};

static void proteco_fields(SubGhzBlockGeneric* generic, uint64_t data) {
    data &= 0xFFFFFFu;
    generic->data = data;
    generic->data_count_bit = PROTECO_BITS;
    generic->serial = (uint32_t)((data >> 2) & 0x3FFFFFu);
    generic->btn = proteco_btn[data & PROTECO_BTN_MASK];
}

const SubGhzProtocolDecoder subghz_protocol_proteco_decoder = {
    .alloc = subghz_protocol_decoder_proteco_alloc,
    .free = subghz_protocol_decoder_proteco_free,
    .reset = subghz_protocol_decoder_proteco_reset,
    .feed = subghz_protocol_decoder_proteco_feed,
    .get_hash_data = subghz_protocol_decoder_proteco_get_hash_data,
    .serialize = subghz_protocol_decoder_proteco_serialize,
    .deserialize = subghz_protocol_decoder_proteco_deserialize,
    .get_string = subghz_protocol_decoder_proteco_get_string,
};

static const SubGhzEncoderExternal subghz_protocol_proteco_encoder_ext =
    SUBGHZ_ENCODER_EXTERNAL("enc_proteco");

const SubGhzProtocol subghz_protocol_proteco = {
    .name = SUBGHZ_PROTOCOL_PROTECO_NAME,
    .type = SubGhzProtocolTypeStatic,
    .flag = SubGhzProtocolFlag_433 | SubGhzProtocolFlag_AM | SubGhzProtocolFlag_Decodable |
            SubGhzProtocolFlag_Load | SubGhzProtocolFlag_Save | SubGhzProtocolFlag_Send,
    .decoder = &subghz_protocol_proteco_decoder,
    .encoder = &subghz_protocol_proteco_encoder_ext.vtable,
};

void* subghz_protocol_decoder_proteco_alloc(SubGhzEnvironment* environment) {
    UNUSED(environment);
    SubGhzProtocolDecoderProteco* instance = calloc(1, sizeof(*instance));
    furi_check(instance);
    instance->base.protocol = &subghz_protocol_proteco;
    instance->generic.protocol_name = SUBGHZ_PROTOCOL_PROTECO_NAME;
    return instance;
}

void subghz_protocol_decoder_proteco_free(void* context) {
    furi_check(context);
    free(context);
}

void subghz_protocol_decoder_proteco_reset(void* context) {
    furi_check(context);
    SubGhzProtocolDecoderProteco* instance = context;
    instance->decoder.parser_step = ProtecoStepReset;
}

/* Is the LOW that opened this frame ~20.5 Te of the frame's own clock (the
 * mean Te over the start bit + 24 cells, i.e. te_sum / (24*3 + 1))? Matches
 * both a remote slightly off the nominal 440us and keeps out an unrelated
 * ~9ms low that merely sits near a 24-bit frame by coincidence. */
static bool proteco_guard_ok(const SubGhzProtocolDecoderProteco* instance) {
    uint32_t te = instance->te_sum / (PROTECO_BITS * 3u + 1u);
    uint32_t lo = te * PROTECO_GUARD_TE_X2_MIN / 2u;
    uint32_t hi = te * PROTECO_GUARD_TE_X2_MAX / 2u;
    return instance->guard >= lo && instance->guard <= hi;
}

void subghz_protocol_decoder_proteco_feed(void* context, bool level, uint32_t duration) {
    furi_check(context);
    SubGhzProtocolDecoderProteco* instance = context;

    switch(instance->decoder.parser_step) {
    case ProtecoStepReset:
        if(!level && duration >= PROTECO_GUARD_MIN) {
            instance->guard = duration;
            instance->decoder.parser_step = ProtecoStepFoundStartBit;
        }
        break;

    case ProtecoStepFoundStartBit:
        if(level && PROTECO_IN_TOL(duration, PROTECO_TE_SHORT)) {
            instance->decoder.decode_data = 0;
            instance->decoder.decode_count_bit = 0;
            instance->te_sum = duration;
            instance->decoder.parser_step = ProtecoStepSaveDuration;
        } else {
            instance->decoder.parser_step = ProtecoStepReset;
        }
        break;

    /* A cell opens on the LOW - unless this LOW is long enough to be the
     * guard that closes the frame (and opens the next one). */
    case ProtecoStepSaveDuration:
        if(level) {
            instance->decoder.parser_step = ProtecoStepReset;
            break;
        }
        if(duration >= PROTECO_GUARD_MIN) {
            bool found = (instance->decoder.decode_count_bit == PROTECO_BITS) &&
                         proteco_guard_ok(instance);
            instance->guard = duration;
            instance->decoder.parser_step = ProtecoStepFoundStartBit;
            if(found) {
                proteco_fields(&instance->generic, instance->decoder.decode_data);
                if(instance->base.callback)
                    instance->base.callback(&instance->base, instance->base.context);
            }
            break;
        }
        instance->decoder.te_last = duration;
        instance->te_sum += duration;
        instance->decoder.parser_step = ProtecoStepCheckDuration;
        break;

    /* ...and closes on the HIGH. */
    case ProtecoStepCheckDuration:
        if(!level) {
            instance->decoder.parser_step = ProtecoStepReset;
            break;
        }
        if(PROTECO_IN_TOL(instance->decoder.te_last, PROTECO_TE_SHORT) &&
           PROTECO_IN_TOL(duration, PROTECO_TE_LONG)) {
            subghz_protocol_blocks_add_bit(&instance->decoder, 0);
        } else if(
            PROTECO_IN_TOL(instance->decoder.te_last, PROTECO_TE_LONG) &&
            PROTECO_IN_TOL(duration, PROTECO_TE_SHORT)) {
            subghz_protocol_blocks_add_bit(&instance->decoder, 1);
        } else {
            instance->decoder.parser_step = ProtecoStepReset;
            break;
        }
        instance->te_sum += duration;
        instance->decoder.parser_step = ProtecoStepSaveDuration;
        break;
    }
}

uint8_t subghz_protocol_decoder_proteco_get_hash_data(void* context) {
    furi_check(context);
    SubGhzProtocolDecoderProteco* instance = context;
    return subghz_protocol_blocks_get_hash_data(
        &instance->decoder, (instance->decoder.decode_count_bit / 8) + 1);
}

SubGhzProtocolStatus subghz_protocol_decoder_proteco_serialize(
    void* context,
    FlipperFormat* flipper_format,
    SubGhzRadioPreset* preset) {
    furi_check(context);
    SubGhzProtocolDecoderProteco* instance = context;
    return subghz_block_generic_serialize(&instance->generic, flipper_format, preset);
}

SubGhzProtocolStatus
    subghz_protocol_decoder_proteco_deserialize(void* context, FlipperFormat* flipper_format) {
    furi_check(context);
    SubGhzProtocolDecoderProteco* instance = context;
    SubGhzProtocolStatus status = subghz_block_generic_deserialize_check_count_bit(
        &instance->generic, flipper_format, PROTECO_BITS);
    if(status != SubGhzProtocolStatusOk) return status;
    proteco_fields(&instance->generic, instance->generic.data);
    return SubGhzProtocolStatusOk;
}

void subghz_protocol_decoder_proteco_get_string(void* context, FuriString* output) {
    furi_check(context);
    SubGhzProtocolDecoderProteco* instance = context;

    /* Debug "Signal Settings" editor setup must run regardless of whether the SD-card
     * display plugin is available, so it stays here rather than in decode_proteco.c. */
    subghz_custom_btn_set_original_if_unset(instance->generic.btn);
    subghz_custom_btn_set_max(4);
    subghz_block_generic_global_publish_btn(instance->generic.btn, 2);

    const SubGhzDecodeInput input = {
        .decoder = context,
        .generic = &instance->generic,
        .extra = NULL,
        .extra_count = 0,
        .aux = NULL,
    };
    subghz_decode_plugin_get_string(instance->generic.protocol_name, &input, output);
}
