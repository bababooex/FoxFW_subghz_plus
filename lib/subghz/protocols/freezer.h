#pragma once

#include "base.h"

// Freezer - 24-bit fixed code (20-bit serial + 4-bit button). See
// freezer.c for the source and timing.
#define SUBGHZ_PROTOCOL_FREEZER_NAME "Freezer"

typedef struct SubGhzProtocolDecoderFreezer SubGhzProtocolDecoderFreezer;

extern const SubGhzProtocolDecoder subghz_protocol_freezer_decoder;
extern const SubGhzProtocol subghz_protocol_freezer;

/* Encoder: externalized (see applications/main/subghz/protocols_ext/enc_freezer.c, loaded as a
 * "enc_freezer" SD plugin, 2026-12-12); get_string display: externalized the same way as
 * "decode_freezer". Core only keeps the decoder. */

void* subghz_protocol_decoder_freezer_alloc(SubGhzEnvironment* environment);
void subghz_protocol_decoder_freezer_free(void* context);
void subghz_protocol_decoder_freezer_reset(void* context);
void subghz_protocol_decoder_freezer_feed(void* context, bool level, uint32_t duration);
uint8_t subghz_protocol_decoder_freezer_get_hash_data(void* context);
SubGhzProtocolStatus subghz_protocol_decoder_freezer_serialize(
    void* context,
    FlipperFormat* flipper_format,
    SubGhzRadioPreset* preset);
SubGhzProtocolStatus
    subghz_protocol_decoder_freezer_deserialize(void* context, FlipperFormat* flipper_format);
void subghz_protocol_decoder_freezer_get_string(void* context, FuriString* output);
