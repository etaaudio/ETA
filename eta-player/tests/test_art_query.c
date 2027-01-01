/* mac/App/art_query.c: what Album Art searches MusicBrainz for, on the Mac and on Windows. Invented names only. make -C mac test-app. SPDX-License-Identifier: MIT */
#include "../mac/App/art_query.h"
#include <stdio.h>
#include <string.h>

static int bad;
static void q(const char *in, const char *want)
{
    char s[600];
    snprintf(s, sizeof s, "%s", in);
    art_query(s);
    if (strcmp(s, want)) { bad++; printf("FAIL \"%s\" -> \"%s\", not \"%s\"\n", in, s, want); }
}
static void g(const char *folder, const char *artist, const char *title, const char *want_artist, const char *want_title)
{
    char a[200], t[200];
    snprintf(a, sizeof a, "%s", artist); snprintf(t, sizeof t, "%s", title);
    art_query_guess(folder, a, sizeof a, t, sizeof t);
    if (strcmp(a, want_artist) || strcmp(t, want_title)) { bad++; printf("FAIL %s -> \"%s\" / \"%s\"\n", folder, a, t); }
}

int main(void)
{
    q("Glass Harbor", "Glass Harbor");
    q("Glass Harbor (Remastered 2011) [FLAC]", "Glass Harbor");
    q("Glass_Harbor_(Remaster)_[FLAC]_24-96", "Glass Harbor");
    q("Glass Harbor CD 1", "Glass Harbor");
    q("Glass Harbor (Disc 2)", "Glass Harbor");
    q("Glass Harbor - Disc 2 of 3", "Glass Harbor");
    q("Glass Harbor CD2", "Glass Harbor");
    q("Glass Harbor [2011] [WEB 320kbps]", "Glass Harbor");
    q("Glass Harbor 24bit-96kHz Hi-Res", "Glass Harbor");
    q("Glass Harbor (24/192)", "Glass Harbor");
    q("Glass Harbor DSD64", "Glass Harbor");
    q("Glass Harbor [ABC-1234]", "Glass Harbor");
    q("Glass Harbor (ABCD 12345)", "Glass Harbor");
    q("Glass Harbor (Deluxe Edition)", "Glass Harbor");
    q("Glass Harbor - 20th Anniversary Edition", "Glass Harbor");
    q("Glass Harbor 2011 Remastered", "Glass Harbor");
    q("01 - Glass Harbor", "Glass Harbor");
    q("01 Glass Harbor", "Glass Harbor");
    q("1. Glass Harbor", "Glass Harbor");
    q("2009 - Northern Lines", "Northern Lines");
    q("Nora_Vale", "Nora Vale");
    q("  Northern   Lines  ", "Northern Lines");
    /* what stays */
    q("1907", "1907");
    q("53", "53");
    q("2 Moons Over Elm", "2 Moons Over Elm");
    q("12cc Sunrise", "12cc Sunrise");
    q("Live at the Copper Hall (1986)", "Live at the Copper Hall");
    q("Northern Lines (Live)", "Northern Lines (Live)");
    q("Discotheque Nights", "Discotheque Nights");
    q("Web of Paper", "Web of Paper");
    q("...And Then the Rain", "...And Then the Rain");
    q("Volume 2", "Volume 2");
    q("Café Ølsen – Två", "Café Ølsen – Två");
    q("[FLAC]", "[FLAC]");
    q("", "");
    /* words that also say how it was saved, or which edition it is */
    q("The Ape Garden", "The Ape Garden");
    q("Naked Ape", "Naked Ape");
    q("Hotel Deluxe", "Hotel Deluxe");
    q("Night Edition", "Night Edition");
    q("Songs (Part 100)", "Songs (Part 100)");
    q("Songs [Part-100]", "Songs [Part-100]");
    q("Lines (Live 2011 Remaster)", "Lines (Live 2011 Remaster)");
    q("Glass (Web of Paper)", "Glass (Web of Paper)");
    q("Harbor (Bonus Beats)", "Harbor (Bonus Beats)");
    q("Harbor (The Deluxe Hotel) [FLAC]", "Harbor (The Deluxe Hotel)");
    q("Glass Harbor 24bit APE", "Glass Harbor");
    q("Glass Harbor [APE]", "Glass Harbor");
    q("Glass Harbor Super Deluxe Edition", "Glass Harbor");
    q("Glass Harbor Deluxe Remastered", "Glass Harbor");
    q("Glass Harbor (Super Deluxe)", "Glass Harbor");
    q("Glass Harbor (20th Anniversary Edition, Remastered)", "Glass Harbor");
    q("Glass Harbor (2011 Stereo Remaster)", "Glass Harbor");
    q("Glass Harbor (Deluxe Version with Bonus Tracks)", "Glass Harbor");
    q("Glass Harbor (Disc 2: Live)", "Glass Harbor");
    q("Glass Harbor (Live) (Remastered 2011)", "Glass Harbor (Live)");
    q("{FLAC() - })Live])", "- })Live])");   /* brackets in brackets */
    /* tags missing: the folder's name */
    g("/Music/Nora Vale - Glass Harbor (2011) [FLAC]", "", "", "Nora Vale", "Glass Harbor");
    g("/Music/Copper Lanterns/Northern Lines/CD 1", "", "", "", "Northern Lines");
    g("D:\\Music\\Ilse Moor - Harbour Lights\\Disc 2", "", "", "Ilse Moor", "Harbour Lights");
    g("/Music/Quiet_Room_320kbps", "", "", "", "Quiet Room");
    g("/Music/Nora Vale - Glass Harbor", "nora vale", "", "nora vale", "Glass Harbor");
    g("/Music/Glass Harbor - Live", "Nora Vale", "", "Nora Vale", "Glass Harbor - Live");
    g("/Music/2009 - Northern Lines", "", "", "", "Northern Lines");
    g("/Music/Nora Vale/2009 - Northern Lines", "Nora Vale", "", "Nora Vale", "Northern Lines");
    g("/Music/2009 - Nora Vale - Glass Harbor", "", "", "Nora Vale", "Glass Harbor");
    g("/Music/01 - Glass Harbor/CD 2", "", "", "", "Glass Harbor");
    g("/Music/Anything", "Nora Vale", "Glass Harbor", "Nora Vale", "Glass Harbor");
    /* Pick Covers on Windows: the most pictures first, the same order otherwise; none: left out */
    int pictures[] = { 1, 0, 5, 2, 5, 0 }, order[6], want[] = { 2, 4, 3, 0 };
    int n = art_tour(pictures, 6, order);
    if (n != 4 || memcmp(order, want, sizeof want)) { bad++; printf("FAIL art_tour: %d albums\n", n); }
    if (art_tour(pictures, 0, order) != 0) { bad++; printf("FAIL art_tour of none\n"); }
    /* the picture the grid shows: cover.jpg and the like beside the songs, then a name with cover or front, then the rest */
    const char *names[] = { "cover.jpg", "Cover.PNG", "Folder.jpg", "folder.png", "FRONT.jpg", "Box-Front.jpg", "IMG_2041.jpg" };
    for (int i = 1; i < 7; i++) if (art_rank(names[i - 1], 1) >= art_rank(names[i], 1)) { bad++; printf("FAIL %s doesn't go before %s\n", names[i - 1], names[i]); }
    if (art_rank("folder.jpg", 0) != art_rank("back.jpg", 0) || art_rank("cover.jpg", 0) != art_rank("my cover.jpg", 1)) { bad++; printf("FAIL a name in Scans counts as beside the songs\n"); }
    printf(bad ? "%d failed\n" : "ok   art query\n", bad);
    return bad != 0;
}
