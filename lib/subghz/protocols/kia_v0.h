#pragma once

#include "base.h"

#define SUBGHZ_PROTOCOL_KIA_V0_NAME "KIA/HYU V0"

typedef struct SubGhzProtocolDecoderKIA SubGhzProtocolDecoderKIA;

extern const SubGhzProtocolDecoder subghz_protocol_kia_decoder;
extern const SubGhzProtocol subghz_protocol_kia_v0;

/* Encoder: externalized (see applications/main/subghz/protocols_ext/enc_kia_v0.c, loaded as a
 * "enc_kia_v0" SD plugin, 2026-12-12); get_string display: externalized the same way as
 * "decode_kia_v0". Core only keeps the decoder. */

void* subghz_protocol_decoder_kia_alloc(SubGhzEnvironment* environment);

void subghz_protocol_decoder_kia_free(void* context);

void subghz_protocol_decoder_kia_reset(void* context);

void subghz_protocol_decoder_kia_feed(void* context, bool level, uint32_t duration);

uint8_t subghz_protocol_decoder_kia_get_hash_data(void* context);

SubGhzProtocolStatus subghz_protocol_decoder_kia_serialize(
    void* context,
    FlipperFormat* flipper_format,
    SubGhzRadioPreset* preset);

SubGhzProtocolStatus
    subghz_protocol_decoder_kia_deserialize(void* context, FlipperFormat* flipper_format);

void subghz_protocol_decoder_kia_get_string(void* context, FuriString* output);
