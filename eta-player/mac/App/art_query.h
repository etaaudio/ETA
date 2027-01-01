/* What Album Art searches MusicBrainz for, on the Mac and on Windows. SPDX-License-Identifier: MIT */
#ifndef ART_QUERY_H
#define ART_QUERY_H
#include <stddef.h>
/* An artist or an album title as it is best asked for, in place (UTF-8): without underscores, a track number or year in front, disc numbers ("CD 1"),
 * formats ("[FLAC]", "24-96", "320kbps", "DSD64", "Hi-Res"), remaster and edition notes ("(Remastered 2011)", "Deluxe Edition") and catalog numbers ("[ABC-1234]").
 * If nothing would be left, it is only without underscores. */
void art_query(char *s);
/* For an album whose tags have no artist or title: from its folder's name ("Artist - Title"; above "CD 1", the folder that has it). Fills only those that are empty. */
void art_query_guess(const char *folder, char *artist, size_t artist_size, char *title, size_t title_size);
/* Pick Covers on Windows (the Mac's is CoverTour, in AlbumInside.swift): of the albums without a cover, those with pictures, the one with the most first, else in their order.
 * order: n places; what it returns of them are used. */
int art_tour(const int *pictures, int n, int *order);
/* Which picture the grid shows for an album without a cover, on Windows (the Mac has it from the library's Art.files): the lowest first, by the file's name. beside: it is in the songs' folder. */
int art_rank(const char *name, int beside);
#endif
