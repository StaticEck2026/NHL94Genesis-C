/* mods/pcsprites: what its own files share (mod core, host, the vanilla build's stubs), kept out of src/ */
#pragma once
#include <stdint.h>

const uint8_t *pcs_fo_face(uint16_t *start);         /* (RULE_FACEOFF_PC: [179][64] the close-up's chars' PC face pixels, (k + 1) | side << 4, NULL none) */
