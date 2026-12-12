#include "freezer.h"
#include "../blocks/decoder.h"
#include "../blocks/generic.h"
#include "../encode_plugin.h"
#include "decode_plugin.h"

#include <furi.h>
#include <stdlib.h>

/*
 * Freezer - 24-bit fixed code (20-bit serial, 4-bit button). Ported from
 * RogueMaster's lib/subghz/protocols/freezer.c (no other reference has it),
 * cross-checked against the KAT project's independent re-derivation
 * (github.com/KaraZajac/KAT, src/protocols/freezer.rs).
 *
 * Air format (AM, 433.92 MHz): a carrier-off gap of at least 30*te_short
 * (7500us) opens a frame, then a lone short HIGH that belongs to no cell,
 * then 24 cells MSB-first, each a LOW then a HIGH: short LOW + long HIGH =
 * bit 1, long LOW + short HIGH = bit 0 (nominal short 250us, long 500us).
 * The encoder closes each frame with a 9000us (36*te_short) gap.
 *
 * No checksum - RogueMaster's own decoder instead requires the SAME 24-bit
 * frame to repeat once before reporting it (a remote repeats its frame for
 * as long as the button is held; a stray run of plausible noise bits does
 * not repeat identically). This file keeps that requirement: the first copy
 * of a press is never reported, only the second and later ones.
 */

#define FREEZER_TE_SHORT  250u
#define FREEZER_BITS      24u
/* The C's own split classification, not a window around te_short/te_long:
 * "the measured classes are only 33us apart while each spreads over 200us".
 * Anything over SYMBOL_MAX (700us) is refused on purpose, to keep Princeton
 * frames (long symbol ~1170us) from being misread as Freezer. */
#define FREEZER_SYMBOL_MIN   120u
#define FREEZER_SYMBOL_SPLIT 375u
#define FREEZER_SYMBOL_MAX   700u
#define FREEZER_GAP_MIN      (FREEZER_TE_SHORT * 30u)

static inline bool freezer_is_short(uint32_t d) {
    return d >= FREEZER_SYMBOL_MIN && d <= FREEZER_SYMBOL_SPLIT;
}
static inline bool freezer_is_long(uint32_t d) {
    return d > FREEZER_SYMBOL_SPLIT && d <= FREEZER_SYMBOL_MAX;
}

typedef enum {
    FreezerStepReset = 0,
    FreezerStepStart,
    FreezerStepSaveDuration,
    FreezerStepCheckDuration,
} FreezerDecoderStep;

struct SubGhzProtocolDecoderFreezer {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;
    uint64_t last_data;
};

static void freezer_fields(SubGhzBlockGeneric* generic, uint64_t data) {
    data &= 0xFFFFFFu;
    generic->data = data;
    generic->data_count_bit = FREEZER_BITS;
    generic->serial = (uint32_t)((data >> 4) & 0xFFFFFu);
    generic->btn = (uint8_t)(data & 0xFu);
}

const SubGhzProtocolDecoder subghz_protocol_freezer_decoder = {
    .alloc = subghz_protocol_decoder_freezer_alloc,
    .free = subghz_protocol_decoder_freezer_free,
    .reset = subghz_protocol_decoder_freezer_reset,
    .feed = subghz_protocol_decoder_freezer_feed,
    .get_hash_data = subghz_protocol_decoder_freezer_get_hash_data,
    .serialize = subghz_protocol_decoder_freezer_serialize,
    .deserialize = subghz_protocol_decoder_freezer_deserialize,
    .get_string = subghz_protocol_decoder_freezer_get_string,
};

static const SubGhzEncoderExternal subghz_protocol_freezer_encoder_ext =
    SUBGHZ_ENCODER_EXTERNAL("enc_freezer");

const SubGhzProtocol subghz_protocol_freezer = {
    .name = SUBGHZ_PROTOCOL_FREEZER_NAME,
    .type = SubGhzProtocolTypeStatic,
    .flag = SubGhzProtocolFlag_433 | SubGhzProtocolFlag_AM | SubGhzProtocolFlag_Decodable |
            SubGhzProtocolFlag_Load | SubGhzProtocolFlag_Save | SubGhzProtocolFlag_Send,
    .decoder = &subghz_protocol_freezer_decoder,
    .encoder = &subghz_protocol_freezer_encoder_ext.vtable,
};

void* subghz_protocol_decoder_freezer_alloc(SubGhzEnvironment* environment) {
    UNUSED(environment);
    SubGhzProtocolDecoderFreezer* instance = calloc(1, sizeof(*instance));
    furi_check(instance);
    instance->base.protocol = &subghz_protocol_freezer;
    instance->generic.protocol_name = SUBGHZ_PROTOCOL_FREEZER_NAME;
    return instance;
}

void subghz_protocol_decoder_freezer_free(void* context) {
    furi_check(context);
    free(context);
}

void subghz_protocol_decoder_freezer_reset(void* context) {
    furi_check(context);
    SubGhzProtocolDecoderFreezer* instance = context;
    instance->decoder.parser_step = FreezerStepReset;
    instance->last_data = 0;
}

void subghz_protocol_decoder_freezer_feed(void* context, bool level, uint32_t duration) {
    furi_check(context);
    SubGhzProtocolDecoderFreezer* instance = context;

    switch(instance->decoder.parser_step) {
    case FreezerStepReset:
        if(!level && duration >= FREEZER_GAP_MIN) {
            instance->decoder.decode_data = 0;
            instance->decoder.decode_count_bit = 0;
            instance->decoder.parser_step = FreezerStepStart;
        }
        break;

    case FreezerStepStart:
        instance->decoder.parser_step =
            (level && freezer_is_short(duration)) ? FreezerStepSaveDuration : FreezerStepReset;
        break;

    /* A cell opens on the LOW - unless this LOW is the gap that closes the
     * frame (and, on this protocol, opens the next one too). */
    case FreezerStepSaveDuration:
        if(level) {
            instance->decoder.parser_step = FreezerStepReset;
            break;
        }
        if(duration >= FREEZER_GAP_MIN) {
            bool full = (instance->decoder.decode_count_bit == FREEZER_BITS);
            bool found = full && instance->last_data != 0 &&
                         instance->decoder.decode_data == instance->last_data;
            if(found) freezer_fields(&instance->generic, instance->decoder.decode_data);
            instance->last_data = full ? instance->decoder.decode_data : 0;
            instance->decoder.decode_data = 0;
            instance->decoder.decode_count_bit = 0;
            instance->decoder.parser_step = FreezerStepStart;
            if(found && instance->base.callback)
                instance->base.callback(&instance->base, instance->base.context);
            break;
        }
        instance->decoder.te_last = duration;
        instance->decoder.parser_step = FreezerStepCheckDuration;
        break;

    /* ...and closes on the HIGH. */
    case FreezerStepCheckDuration:
        if(!level) {
            instance->decoder.parser_step = FreezerStepReset;
            break;
        }
        if(freezer_is_short(instance->decoder.te_last) && freezer_is_long(duration)) {
            subghz_protocol_blocks_add_bit(&instance->decoder, 1);
            instance->decoder.parser_step = FreezerStepSaveDuration;
        } else if(
            freezer_is_long(instance->decoder.te_last) && freezer_is_short(duration)) {
            subghz_protocol_blocks_add_bit(&instance->decoder, 0);
            instance->decoder.parser_step = FreezerStepSaveDuration;
        } else {
            /* A broken cell clears the repeat memory too - a stray run of
             * plausible-looking noise should not get a second chance to
             * match a now-stale last_data. */
            instance->last_data = 0;
            instance->decoder.parser_step = FreezerStepReset;
        }
        break;
    }
}

uint8_t subghz_protocol_decoder_freezer_get_hash_data(void* context) {
    furi_check(context);
    SubGhzProtocolDecoderFreezer* instance = context;
    return subghz_protocol_blocks_get_hash_data(
        &instance->decoder, (instance->decoder.decode_count_bit / 8) + 1);
}

SubGhzProtocolStatus subghz_protocol_decoder_freezer_serialize(
    void* context,
    FlipperFormat* flipper_format,
    SubGhzRadioPreset* preset) {
    furi_check(context);
    SubGhzProtocolDecoderFreezer* instance = context;
    return subghz_block_generic_serialize(&instance->generic, flipper_format, preset);
}

SubGhzProtocolStatus
    subghz_protocol_decoder_freezer_deserialize(void* context, FlipperFormat* flipper_format) {
    furi_check(context);
    SubGhzProtocolDecoderFreezer* instance = context;
    SubGhzProtocolStatus status = subghz_block_generic_deserialize_check_count_bit(
        &instance->generic, flipper_format, FREEZER_BITS);
    if(status != SubGhzProtocolStatusOk) return status;
    freezer_fields(&instance->generic, instance->generic.data);
    return SubGhzProtocolStatusOk;
}

void subghz_protocol_decoder_freezer_get_string(void* context, FuriString* output) {
    furi_check(context);
    SubGhzProtocolDecoderFreezer* instance = context;
    const SubGhzDecodeInput input = {
        .decoder = context,
        .generic = &instance->generic,
        .extra = NULL,
        .extra_count = 0,
        .aux = NULL,
    };
    subghz_decode_plugin_get_string(instance->generic.protocol_name, &input, output);
}
