/* The icons of the six steps, of Album Art and of Release Dates, on a square of 48, in the lines and colours of ETA's logo. SPDX-License-Identifier: MIT
 * M x y: go there. L x y: line. C: curve, as in SVG. Z: close. O x y r: circle. A x y r from to: part of one, in degrees, clockwise from the right. */
typedef struct { const char *name, *line, *faint, *gold; } step_icon;
static const step_icon STEP_ICON[] = {
    { "unpack", "M 10 21 L 10 38 C 10 40.2 11.8 42 14 42 L 34 42 C 36.2 42 38 40.2 38 38 L 38 21 M 10 21 L 3.5 14.5 M 38 21 L 44.5 14.5", "M 10 21 L 18 21 M 30 21 L 38 21", "M 24 33 L 24 6 M 16.5 13.5 L 24 6 L 31.5 13.5" },
    { "duplicates", "O 18 30 13", "O 18 30 3.6", "A 30 18 13 195 435" },
    { "merge", "M 9 7 C 9 22 24 17 24 30 M 39 7 C 39 22 24 17 24 30", "", "M 24 30 L 24 41 M 16.5 33.5 L 24 41 L 31.5 33.5" },
    { "fix", "M 7 23 L 7 11 C 7 8.8 8.8 7 11 7 L 23 7 C 24.1 7 25.1 7.4 25.8 8.2 L 40.4 22.8 C 42 24.4 42 26.9 40.4 28.4 L 28.4 40.4 C 26.9 42 24.4 42 22.8 40.4 L 8.2 25.8 C 7.4 25.1 7 24.1 7 23 Z", "O 15.5 15.5 2.6", "M 20.5 27.5 L 25 32 L 33 23" },
    { "sort", "M 8 11 L 40 11 M 20 24 L 40 24", "M 11 17 L 11 21 C 11 22.7 12.3 24 14 24 M 23 30 L 23 34 C 23 35.7 24.3 37 26 37", "M 32 37 L 40 37" },
    { "covers", "M 9 9 L 30 9 C 32.2 9 34 10.8 34 13 L 34 35 C 34 37.2 32.2 39 30 39 L 9 39 C 6.8 39 5 37.2 5 35 L 5 13 C 5 10.8 6.8 9 9 9 Z", "O 25.5 17.5 2.8 M 5 33 L 14.5 23.5 L 22 31 L 26 27 L 34 35", "A 31 24 13 -62 62" },
    { "art", "M 9 7 L 18 7 C 19.1 7 20 7.9 20 9 L 20 18 C 20 19.1 19.1 20 18 20 L 9 20 C 7.9 20 7 19.1 7 18 L 7 9 C 7 7.9 7.9 7 9 7 Z M 30 7 L 39 7 C 40.1 7 41 7.9 41 9 L 41 18 C 41 19.1 40.1 20 39 20 L 30 20 C 28.9 20 28 19.1 28 18 L 28 9 C 28 7.9 28.9 7 30 7 Z M 9 28 L 18 28 C 19.1 28 20 28.9 20 30 L 20 39 C 20 40.1 19.1 41 18 41 L 9 41 C 7.9 41 7 40.1 7 39 L 7 30 C 7 28.9 7.9 28 9 28 Z", "", "M 28 34.5 L 33 39.5 L 42 29.5" },
    { "dates", "M 11 11 L 37 11 C 39.2 11 41 12.8 41 15 L 41 37 C 41 39.2 39.2 41 37 41 L 11 41 C 8.8 41 7 39.2 7 37 L 7 15 C 7 12.8 8.8 11 11 11 Z", "M 7 19 L 41 19 M 16 6 L 16 13 M 32 6 L 32 13", "M 17 30 L 22 35 L 31 25" } };
