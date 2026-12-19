#include "kia_mobis.h"
#include "../blocks/decoder.h"
#include "../blocks/generic.h"
#include "../blocks/math.h"
#include "decode_plugin.h"
#include <lib/toolbox/manchester_decoder.h>

#include <furi.h>
#include <string.h>
#include <stdlib.h>

/*
 * Kia Mobis: Hyundai Mobis's smart keys for Kia/Hyundai (2017-2019
 * boards), DECODE ONLY. KAT's own decoder (github.com/KaraZajac/KAT,
 * src/protocols/kia_mobis.rs), worked out from three real recordings (a
 * Kia Niro, K7 and Sportage QL, ten presses each); no other reference
 * reads this signal.
 *
 * Air format: 2-FSK Manchester, Te=194.8us. A burst: at least 6 one bits,
 * then a fixed 16-bit word, then the 72-bit frame - found the same way as
 * gm_rfa.c (a rolling window + a run-length gate), except the run here is
 * of ONE bits, not zeros. No checksum exists, but unlike
 * kia_denso.c/kia_forte.c no repeat-confirmation is used either (KAT
 * reports every valid burst on its own) - the 16-bit word already makes a
 * chance match unlikely enough on its own.
 *
 * Frame (72 bits): a 28-bit press counter (goes up by one every press,
 * shared across all three fobs seen - not a per-fob identity), a 4-bit
 * button nibble (only 1 or 2 seen; which is which isn't known), then 40
 * bits that change with every press (no known cipher: KAT tried every
 * common CRC-8 polynomial, a sum and an XOR over the obvious spans and
 * none held). No fob ID in the clear.
 *
 * KIA_MOBIS_WORD below is corrected from KAT's documented 0x6AC2: that
 * value never occurs in a real K7 capture (checked with a JS simulation
 * of this decoder's exact bit extraction). 0x953D does, right before a
 * 72-bit frame whose first 28 bits read as a smoothly-stepping counter
 * across 11 bursts in a row (268435445..268435453). It isn't a
 * mistranscription: KAT's own burst reader tries both tone-to-level
 * polarities (0x6AC2 is its "normal" polarity word) where this decoder,
 * like kia_denso.c, only reads one - 0x953D is exactly 0x6AC2's bit
 * complement, the same real signal read the other way round. Both
 * polarities are tried below, the same as KAT, rather than picking one.
 */

#define KIA_MOBIS_TE 195u
#define KIA_MOBIS_TOL 60u
#define KIA_MOBIS_WORD 0x953Du /* 16 bits; the polarity this hardware actually sends */
#define KIA_MOBIS_WORD_INV 0x6AC2u /* KAT's own constant: the other tone-to-level polarity */
#define KIA_MOBIS_WORD_BITS 16u
#define KIA_MOBIS_MIN_ONES 6u
#define KIA_MOBIS_FRAME_BYTES 9u /* 72 bits */
#define KIA_MOBIS_FRAME_BITS (KIA_MOBIS_FRAME_BYTES * 8u)
#define KIA_MOBIS_RESET_GAP 2500u

#define KIA_MOBIS_IN_TOL(x, ref) (DURATION_DIFF((x), (ref)) < KIA_MOBIS_TOL)

typedef enum {
    KiaMobisStepSearching = 0,
    KiaMobisStepCollecting,
} KiaMobisDecoderStep;

struct SubGhzProtocolDecoderKiaMobis {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;
    ManchesterState manchester_state;
    uint32_t window; /* rolling last-16-bits window, for the word match */
    uint32_t one_run; /* consecutive one bits before `window` */
    uint32_t zero_run; /* consecutive zero bits before `window`, for the inverted-polarity word */
    bool inverted; /* matched KIA_MOBIS_WORD_INV: every collected bit is flipped back */
    uint8_t frame[KIA_MOBIS_FRAME_BYTES];
    uint8_t count;
};

const SubGhzProtocolDecoder subghz_protocol_kia_mobis_decoder = {
    .alloc = subghz_protocol_decoder_kia_mobis_alloc,
    .free = subghz_protocol_decoder_kia_mobis_free,
    .reset = subghz_protocol_decoder_kia_mobis_reset,
    .feed = subghz_protocol_decoder_kia_mobis_feed,
    .get_hash_data = subghz_protocol_decoder_kia_mobis_get_hash_data,
    .serialize = subghz_protocol_decoder_kia_mobis_serialize,
    .deserialize = subghz_protocol_decoder_kia_mobis_deserialize,
    .get_string = subghz_protocol_decoder_kia_mobis_get_string,
};

/* Decode-only - the cipher is unknown. */
const SubGhzProtocolEncoder subghz_protocol_kia_mobis_encoder = {
    .alloc = NULL,
    .free = NULL,
    .deserialize = NULL,
    .stop = NULL,
    .yield = NULL,
};

const SubGhzProtocol subghz_protocol_kia_mobis = {
    .name = SUBGHZ_PROTOCOL_KIA_MOBIS_NAME,
    .type = SubGhzProtocolTypeStatic,
    .flag = SubGhzProtocolFlag_433 | SubGhzProtocolFlag_FM | SubGhzProtocolFlag_Decodable |
            SubGhzProtocolFlag_Load | SubGhzProtocolFlag_Save,
    .decoder = &subghz_protocol_kia_mobis_decoder,
    .encoder = &subghz_protocol_kia_mobis_encoder,
};

void* subghz_protocol_decoder_kia_mobis_alloc(SubGhzEnvironment* environment) {
    UNUSED(environment);
    SubGhzProtocolDecoderKiaMobis* instance = calloc(1, sizeof(*instance));
    furi_check(instance);
    instance->base.protocol = &subghz_protocol_kia_mobis;
    instance->generic.protocol_name = SUBGHZ_PROTOCOL_KIA_MOBIS_NAME;
    return instance;
}

void subghz_protocol_decoder_kia_mobis_free(void* context) {
    furi_check(context);
    free(context);
}

static void kia_mobis_reset_search(SubGhzProtocolDecoderKiaMobis* instance) {
    instance->decoder.parser_step = KiaMobisStepSearching;
    instance->window = 0;
    instance->one_run = 0;
    instance->zero_run = 0;
    instance->manchester_state = ManchesterStateMid1;
    manchester_advance(
        instance->manchester_state, ManchesterEventReset, &instance->manchester_state, NULL);
}

void subghz_protocol_decoder_kia_mobis_reset(void* context) {
    furi_check(context);
    kia_mobis_reset_search(context);
}

void subghz_protocol_decoder_kia_mobis_feed(void* context, bool level, uint32_t duration) {
    furi_check(context);
    SubGhzProtocolDecoderKiaMobis* instance = context;

    if(duration > KIA_MOBIS_RESET_GAP) {
        kia_mobis_reset_search(instance);
        return;
    }

    ManchesterEvent event;
    if(KIA_MOBIS_IN_TOL(duration, KIA_MOBIS_TE)) {
        event = level ? ManchesterEventShortHigh : ManchesterEventShortLow;
    } else if(KIA_MOBIS_IN_TOL(duration, 2u * KIA_MOBIS_TE)) {
        event = level ? ManchesterEventLongHigh : ManchesterEventLongLow;
    } else {
        kia_mobis_reset_search(instance);
        return;
    }

    bool bit;
    if(!manchester_advance(
           instance->manchester_state, event, &instance->manchester_state, &bit)) {
        return;
    }

    if(instance->decoder.parser_step == KiaMobisStepCollecting) {
        if(bit != instance->inverted)
            instance->frame[instance->count / 8] |= (uint8_t)(0x80 >> (instance->count % 8));
        instance->count++;
        if(instance->count == KIA_MOBIS_FRAME_BITS) {
            const uint8_t* f = instance->frame;
            uint32_t counter_button =
                ((uint32_t)f[0] << 24) | ((uint32_t)f[1] << 16) | ((uint32_t)f[2] << 8) | f[3];
            instance->generic.cnt = (counter_button >> 4) & 0xFFFFu; /* low 16 bits, as KAT shows */
            instance->generic.btn = (uint8_t)(counter_button & 0xFu);
            uint64_t data = 0;
            for(int i = 1; i < 9; i++) data = (data << 8) | f[i];
            instance->generic.data = data;
            instance->generic.data_count_bit = 64;
            kia_mobis_reset_search(instance);
            if(instance->base.callback)
                instance->base.callback(&instance->base, instance->base.context);
            return;
        }
        return;
    }

    /* Searching: does this bit complete a word match (the last 16 bits,
     * including this one), either polarity, with at least MIN_ONES
     * matching bits right before it? */
    uint32_t candidate =
        ((instance->window << 1) | (bit ? 1u : 0u)) & ((1u << KIA_MOBIS_WORD_BITS) - 1u);
    bool aging_one = ((instance->window >> (KIA_MOBIS_WORD_BITS - 1)) & 1u) != 0;
    if(candidate == KIA_MOBIS_WORD && instance->one_run >= KIA_MOBIS_MIN_ONES) {
        instance->inverted = false;
    } else if(candidate == KIA_MOBIS_WORD_INV && instance->zero_run >= KIA_MOBIS_MIN_ONES) {
        instance->inverted = true;
    } else {
        instance->one_run = aging_one ? instance->one_run + 1 : 0;
        instance->zero_run = aging_one ? 0 : instance->zero_run + 1;
        instance->window = candidate;
        return;
    }
    instance->decoder.parser_step = KiaMobisStepCollecting;
    memset(instance->frame, 0, sizeof(instance->frame));
    instance->count = 0;
}

uint8_t subghz_protocol_decoder_kia_mobis_get_hash_data(void* context) {
    furi_check(context);
    SubGhzProtocolDecoderKiaMobis* instance = context;
    uint8_t hash = 0;
    for(size_t i = 0; i < sizeof(instance->frame); i++) hash = (hash * 33u) ^ instance->frame[i];
    return hash;
}

SubGhzProtocolStatus subghz_protocol_decoder_kia_mobis_serialize(
    void* context,
    FlipperFormat* flipper_format,
    SubGhzRadioPreset* preset) {
    furi_check(context);
    SubGhzProtocolDecoderKiaMobis* instance = context;
    return subghz_block_generic_serialize(&instance->generic, flipper_format, preset);
}

SubGhzProtocolStatus
    subghz_protocol_decoder_kia_mobis_deserialize(void* context, FlipperFormat* flipper_format) {
    furi_check(context);
    SubGhzProtocolDecoderKiaMobis* instance = context;
    return subghz_block_generic_deserialize_check_count_bit(&instance->generic, flipper_format, 64);
}

void subghz_protocol_decoder_kia_mobis_get_string(void* context, FuriString* output) {
    furi_check(context);
    SubGhzProtocolDecoderKiaMobis* instance = context;
    const SubGhzDecodeInput input = {
        .decoder = context,
        .generic = &instance->generic,
        .extra = NULL,
        .extra_count = 0,
        .aux = NULL,
    };
    subghz_decode_plugin_get_string(instance->generic.protocol_name, &input, output);
}
