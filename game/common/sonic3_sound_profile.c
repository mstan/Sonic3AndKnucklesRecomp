#include "sonic3_sound_profile.h"

const S3SoundProfile s3_sound_profile = {
    .bank_base = 0x400000,
    .donor_count = 7,
    .psg_bases = {103,112,125,138,64,151,202},
    .pal_track = 0x31,
    .prototype_super_slot = 0x33,
    .preserve_ending_slot = 1,
    .legacy_psg_period_policy = 0,
    .prototype_competition_at_jump = 0,
    .prototype_cnz_repair = 1,
    .prototype_modulation_increment = 1,
    .retail_envelope_loop_repair = 0,
    .reserve_logo_sample = 0,
};
