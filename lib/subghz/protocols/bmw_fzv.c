#include "bmw_fzv.h"
#include "../blocks/decoder.h"
#include "../blocks/generic.h"
#include "../blocks/math.h"
#include "decode_plugin.h"

#include <furi.h>
#include <string.h>
#include <stdlib.h>

/*
 * BMW FZV (Funkzentralverriegelung): a German BMW remote-central-locking
 * format, DECODE ONLY. KAT's own decoder (github.com/KaraZajac/KAT, src/
 * protocols/bmw_fzv.rs), worked out from two cars' fobs (~90 frames over 5
 * buttons). Not our bmw.c/bmw_v2.c/bmw_v3.c/bmw_cas3.c. Shares its physical
 * layer with Nissan V0: AM, differential Manchester, 500us half-bit (a
 * pulse of 320-700us is 1 half-bit, 800-1230us is 2; anything else ends the
 * burst).
 *
 * Frame (64 bits, MSB first): a fixed sync byte 0x30, then 48 bits of a
 * full-entropy encrypted rolling code (no known cipher, no checksum found),
 * with a per-car cleartext id byte at byte 6 (bits 48-55).
 *
 * A press sends the frame ~4 times, separated by a long low pulse that
 * ends each burst. To tell a real frame from noise that happens to carry
 * the 0x30 sync (a single 8-bit match is a weak lock), this decoder reports
 * a frame only once it has seen the SAME 64-bit frame twice: the first
 * sighting is held as `pending`, a matching second sighting reports it and
 * becomes `reported` so further copies of it are dropped until reset().
 */

#define BMW_FZV_FRAME_BITS 64u
#define BMW_FZV_HB_MAX 300u /* a frame is ~130 half-bits; a longer burst is noise */
#define BMW_FZV_HB_MIN 120u /* shorter than this cannot hold a 64-bit frame */
#define BMW_FZV_SYNC 0x30u

struct SubGhzProtocolDecoderBmwFzv {
    SubGhzProtocolDecoderBase base;
    SubGhzBlockDecoder decoder;
    SubGhzBlockGeneric generic;

    uint8_t hb[BMW_FZV_HB_MAX]; /* raw half-bit samples (0/1) of the burst in progress */
    uint16_t hb_len;

    bool have_pending;
    uint64_t pending; /* a frame seen once, awaiting a confirming second copy */
    bool have_reported;
    uint64_t reported; /* the last frame reported, to drop its remaining copies */
};

const SubGhzProtocolDecoder subghz_protocol_bmw_fzv_decoder = {
    .alloc = subghz_protocol_decoder_bmw_fzv_alloc,
    .free = subghz_protocol_decoder_bmw_fzv_free,
    .reset = subghz_protocol_decoder_bmw_fzv_reset,
    .feed = subghz_protocol_decoder_bmw_fzv_feed,
    .get_hash_data = subghz_protocol_decoder_bmw_fzv_get_hash_data,
    .serialize = subghz_protocol_decoder_bmw_fzv_serialize,
    .deserialize = subghz_protocol_decoder_bmw_fzv_deserialize,
    .get_string = subghz_protocol_decoder_bmw_fzv_get_string,
};

/* Decode-only - the 48-bit rolling code's cipher is unknown. */
const SubGhzProtocolEncoder subghz_protocol_bmw_fzv_encoder = {
    .alloc = NULL,
    .free = NULL,
    .deserialize = NULL,
    .stop = NULL,
    .yield = NULL,
};

const SubGhzProtocol subghz_protocol_bmw_fzv = {
    .name = SUBGHZ_PROTOCOL_BMW_FZV_NAME,
    .type = SubGhzProtocolTypeStatic,
    .flag = SubGhzProtocolFlag_433 | SubGhzProtocolFlag_315 | SubGhzProtocolFlag_AM |
            SubGhzProtocolFlag_Decodable | SubGhzProtocolFlag_Load | SubGhzProtocolFlag_Save,
    .decoder = &subghz_protocol_bmw_fzv_decoder,
    .encoder = &subghz_protocol_bmw_fzv_encoder,
};

void* subghz_protocol_decoder_bmw_fzv_alloc(SubGhzEnvironment* environment) {
    UNUSED(environment);
    SubGhzProtocolDecoderBmwFzv* instance = calloc(1, sizeof(*instance));
    furi_check(instance);
    instance->base.protocol = &subghz_protocol_bmw_fzv;
    instance->generic.protocol_name = SUBGHZ_PROTOCOL_BMW_FZV_NAME;
    return instance;
}

void subghz_protocol_decoder_bmw_fzv_free(void* context) {
    furi_check(context);
    free(context);
}

void subghz_protocol_decoder_bmw_fzv_reset(void* context) {
    furi_check(context);
    SubGhzProtocolDecoderBmwFzv* instance = context;
    instance->hb_len = 0;
    instance->have_pending = false;
    instance->have_reported = false;
}

/* Report a frame only on its second sighting; de-dup the copies of a reported frame. */
static bool bmw_fzv_confirm(SubGhzProtocolDecoderBmwFzv* instance, uint64_t data) {
    if(instance->have_reported && instance->reported == data) {
        return false; /* another copy of the frame already reported */
    }
    if(instance->have_pending && instance->pending == data) {
        instance->have_pending = false;
        instance->have_reported = true;
        instance->reported = data;
        return true;
    }
    instance->have_pending = true;
    instance->pending = data; /* first sighting; wait for a confirming copy */
    return false;
}

/* Differential-Manchester decode of the half-bit buffer, then find the 0x30 sync byte and apply
 * the repeat-confirmation gate. */
static bool bmw_fzv_process(SubGhzProtocolDecoderBmwFzv* instance) {
    uint16_t n = instance->hb_len;
    instance->hb_len = 0;
    if(n < BMW_FZV_HB_MIN) return false;

    bool bits[BMW_FZV_HB_MAX];
    uint16_t nbits = 0;
    uint16_t i = 0;
    while((uint32_t)i + 1 < n && nbits < BMW_FZV_HB_MAX) {
        uint8_t a = instance->hb[i];
        uint8_t b = instance->hb[i + 1];
        if(a == b) {
            i++;
            continue;
        }
        bits[nbits++] = (a == 0 && b == 1);
        i += 2;
    }

    int found = -1;
    for(uint16_t p = 0; p + BMW_FZV_FRAME_BITS <= nbits; p++) {
        uint8_t byte0 = 0;
        for(uint8_t k = 0; k < 8; k++) byte0 = (uint8_t)((byte0 << 1) | (bits[p + k] ? 1u : 0u));
        if(byte0 == BMW_FZV_SYNC) {
            found = p;
            break;
        }
    }
    if(found < 0) return false;

    uint64_t data = 0;
    for(uint16_t k = 0; k < BMW_FZV_FRAME_BITS; k++) {
        data = (data << 1) | (bits[(uint16_t)found + k] ? 1u : 0u);
    }

    if(!bmw_fzv_confirm(instance, data)) return false;

    instance->generic.serial = (uint32_t)((data >> 8) & 0xFFu);
    instance->generic.data = data;
    instance->generic.data_count_bit = BMW_FZV_FRAME_BITS;
    return true;
}

void subghz_protocol_decoder_bmw_fzv_feed(void* context, bool level, uint32_t duration) {
    furi_check(context);
    SubGhzProtocolDecoderBmwFzv* instance = context;

    uint8_t nh;
    if(duration >= 320 && duration <= 700) {
        nh = 1;
    } else if(duration >= 800 && duration <= 1230) {
        nh = 2;
    } else {
        if(bmw_fzv_process(instance) && instance->base.callback) {
            instance->base.callback(&instance->base, instance->base.context);
        }
        return;
    }

    for(uint8_t k = 0; k < nh; k++) {
        if(instance->hb_len < BMW_FZV_HB_MAX) {
            instance->hb[instance->hb_len++] = level ? 1u : 0u;
        }
    }
    if(instance->hb_len >= BMW_FZV_HB_MAX) {
        bmw_fzv_process(instance);
    }
}

uint8_t subghz_protocol_decoder_bmw_fzv_get_hash_data(void* context) {
    furi_check(context);
    SubGhzProtocolDecoderBmwFzv* instance = context;
    uint8_t hash = 0;
    for(size_t i = 0; i < sizeof(uint64_t); i++)
        hash = (uint8_t)((hash * 33u) ^ ((instance->generic.data >> (i * 8)) & 0xFFu));
    return hash;
}

SubGhzProtocolStatus subghz_protocol_decoder_bmw_fzv_serialize(
    void* context,
    FlipperFormat* flipper_format,
    SubGhzRadioPreset* preset) {
    furi_check(context);
    SubGhzProtocolDecoderBmwFzv* instance = context;
    return subghz_block_generic_serialize(&instance->generic, flipper_format, preset);
}

SubGhzProtocolStatus
    subghz_protocol_decoder_bmw_fzv_deserialize(void* context, FlipperFormat* flipper_format) {
    furi_check(context);
    SubGhzProtocolDecoderBmwFzv* instance = context;
    return subghz_block_generic_deserialize_check_count_bit(
        &instance->generic, flipper_format, BMW_FZV_FRAME_BITS);
}

void subghz_protocol_decoder_bmw_fzv_get_string(void* context, FuriString* output) {
    furi_check(context);
    SubGhzProtocolDecoderBmwFzv* instance = context;
    const SubGhzDecodeInput input = {
        .decoder = context,
        .generic = &instance->generic,
        .extra = NULL,
        .extra_count = 0,
        .aux = NULL,
    };
    subghz_decode_plugin_get_string(instance->generic.protocol_name, &input, output);
}
