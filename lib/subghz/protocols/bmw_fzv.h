#pragma once

#include "base.h"

// BMW FZV (Funkzentralverriegelung) - a German BMW remote-central-locking
// format, DECODE ONLY. KAT's own decoder (github.com/KaraZajac/KAT, src/
// protocols/bmw_fzv.rs), worked out from two cars' fobs (~90 frames over 5
// buttons). Not our bmw.c/bmw_v2.c/bmw_v3.c/bmw_cas3.c - a distinct format
// that shares its physical layer with Nissan V0 (AM, differential
// Manchester, 500us half-bit) and is registered ahead of it so a frame
// isn't mis-read as Nissan V0's weaker 12-bit lock. See bmw_fzv.c.
#define SUBGHZ_PROTOCOL_BMW_FZV_NAME "BMW FZV"

typedef struct SubGhzProtocolDecoderBmwFzv SubGhzProtocolDecoderBmwFzv;

extern const SubGhzProtocolDecoder subghz_protocol_bmw_fzv_decoder;
extern const SubGhzProtocol subghz_protocol_bmw_fzv;

void* subghz_protocol_decoder_bmw_fzv_alloc(SubGhzEnvironment* environment);
void subghz_protocol_decoder_bmw_fzv_free(void* context);
void subghz_protocol_decoder_bmw_fzv_reset(void* context);
void subghz_protocol_decoder_bmw_fzv_feed(void* context, bool level, uint32_t duration);
uint8_t subghz_protocol_decoder_bmw_fzv_get_hash_data(void* context);
SubGhzProtocolStatus subghz_protocol_decoder_bmw_fzv_serialize(
    void* context,
    FlipperFormat* flipper_format,
    SubGhzRadioPreset* preset);
SubGhzProtocolStatus
    subghz_protocol_decoder_bmw_fzv_deserialize(void* context, FlipperFormat* flipper_format);
void subghz_protocol_decoder_bmw_fzv_get_string(void* context, FuriString* output);
