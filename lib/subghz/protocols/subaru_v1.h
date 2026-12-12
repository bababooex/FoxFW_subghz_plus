#pragma once

#include "base.h"
#include <lib/toolbox/level_duration.h>

// Subaru V1: US 2012-2019 remote-head key (FCC ID CWTWB1U811 family), 315 MHz. Ported from
// doctor-firmware's subaru_v1.c (itself a port of KAT's independent re-derivation,
// github.com/KaraZajac/KAT, src/protocols/subaru_v1.rs), adapted onto this tree's actual
// generic/custom-button API (2026-12-03). Decode + encode; distinct from subaru.c (the
// already-registered "SUBARU" protocol) and subaru_rke_alt.c (an unrelated, unverified
// 48-bit placeholder decoder).
#define SUBGHZ_PROTOCOL_SUBARU_V1_NAME "Subaru V1"

extern const SubGhzProtocolDecoder subghz_protocol_subaru_v1_decoder;
extern const SubGhzProtocol subghz_protocol_subaru_v1;

void* subghz_protocol_decoder_subaru_v1_alloc(SubGhzEnvironment* environment);
void subghz_protocol_decoder_subaru_v1_reset(void* context);
void subghz_protocol_decoder_subaru_v1_feed(void* context, bool level, uint32_t duration);
uint8_t subghz_protocol_decoder_subaru_v1_get_hash_data(void* context);
SubGhzProtocolStatus subghz_protocol_decoder_subaru_v1_serialize(
    void* context,
    FlipperFormat* flipper_format,
    SubGhzRadioPreset* preset);
SubGhzProtocolStatus subghz_protocol_decoder_subaru_v1_deserialize(
    void* context,
    FlipperFormat* flipper_format);
void subghz_protocol_decoder_subaru_v1_get_string(void* context, FuriString* output);

// Encoder: externalized (see applications/main/subghz/protocols_ext/enc_subaru_v1.c,
// loaded as a "enc_subaru_v1" SD plugin, 2026-12-11). These prototypes exist only so that
// plugin's own (name-mangled) definitions have something to match against; core never calls
// or links them directly - subghz_protocol_subaru_v1's .encoder field is an external bridge.
void* subghz_protocol_encoder_subaru_v1_alloc(SubGhzEnvironment* environment);
void subghz_protocol_encoder_subaru_v1_free(void* context);
SubGhzProtocolStatus subghz_protocol_encoder_subaru_v1_deserialize(
    void* context,
    FlipperFormat* flipper_format);
void subghz_protocol_encoder_subaru_v1_stop(void* context);
LevelDuration subghz_protocol_encoder_subaru_v1_yield(void* context);
