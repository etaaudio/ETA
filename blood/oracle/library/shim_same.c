/* 2.8.1's C once more, with Blood's cos, log2 and so on in place of the system's: then all the rest must be the same to the last bit.
 * SPDX-License-Identifier: MIT */
#define _GNU_SOURCE
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* mathematics.blood */
double blood_cos(double), blood_sin(double), blood_log2(double), blood_exp(double), blood_atan2(double, double);
float blood_logf(float), blood_powf(float, float);
#define cos blood_cos
#define sin blood_sin
#define log2 blood_log2
#define exp blood_exp
#define atan2 blood_atan2
#define logf blood_logf
#define powf blood_powf

/* the same names can't be there twice */
#define eta_begins b_begins_
#define eta_chosen_cover b_chosen_cover_
#define eta_clean b_clean_
#define eta_colour b_colour_
#define eta_compare b_compare_
#define eta_date b_date_
#define eta_date_name b_date_name_
#define eta_disc b_disc_
#define eta_disc_number b_disc_number_
#define eta_edition b_edition_
#define eta_filed b_filed_
#define eta_find b_find_
#define eta_find_folded b_find_folded_
#define eta_first_out b_first_out_
#define eta_fold b_fold_
#define eta_frames b_frames_
#define eta_glow_colour b_glow_colour_
#define eta_glow_second b_glow_second_
#define eta_hue b_hue_
#define eta_initial b_initial_
#define eta_key b_key_
#define eta_key_name b_key_name_
#define eta_key_place b_key_place_
#define eta_key_tint b_key_tint_
#define eta_labels b_labels_
#define eta_look b_look_
#define eta_loose b_loose_
#define eta_mastering b_mastering_
#define eta_name_fit b_name_fit_
#define eta_near b_near_
#define eta_odd_tracks b_odd_tracks_
#define eta_place b_place_
#define eta_scroll b_scroll_
#define eta_slash b_slash_
#define eta_sound_fits b_sound_fits_
#define eta_sound_label b_sound_label_
#define eta_sound_quality b_sound_quality_
#define eta_sound_rank b_sound_rank_
#define eta_sound_rate b_sound_rate_
#define eta_sound_section b_sound_section_
#define eta_sound_suggests b_sound_suggests_
#define eta_sound_tint b_sound_tint_
#define eta_sound_typed b_sound_typed_
#define eta_sound_worth b_sound_worth_
#define eta_starts b_starts_
#define eta_tags_free b_tags_free_
#define eta_tags_from_name b_tags_from_name_
#define eta_tags_read b_tags_read_
#define eta_tempo b_tempo_
#define eta_terms b_terms_
#define eta_together b_together_
#define eta_together_if b_together_if_
#define eta_without_disc b_without_disc_
#define eta_without_edition b_without_edition_
#define eta_without_take b_without_take_
#define eta_words_away b_words_away_
#include "LibraryCore.c"

#define P(name) b_##name
#include "hear.h"
