"""The title screen's capitals (Rogue Letters Title) as pen strokes, in a
20x15 cell: the letters of NEW GAME, CONTINUE, OPTIONS and INSECTRON cut
out of the title's picture (word_letters.py), the cap height rows 2-13. The
notation is skeletons.py's; the nodes start where the console's pixels put
them (dump_cells.py CHARS --font title).

The design: wide capitals, as square as round, stems a little wider than
the bars (an oval pen); rounds are rectangles with rounded corners (a
straight piece, t, then a corner arc to u), and every stroke ends level
with the cap height or the baseline (diagonals cut level, h; their meeting
points flat, as the console's).
"""

SKELETONS = {
    # Stems, and the diagonal from the left stem's top to the right one's
    # foot, cut level at both.
    "N": ["5.8,2.0 5.8,13.9",
          "13.8,2.0 13.8,13.9",
          "6.5,2.0h 13.2,13.9h"],
    "E": ["14.4,3.0 6.5,3.0c 6.5,12.9c 14.6,12.9",
          "6.5,7.7j 13.8,7.7"],
    # Two Vs side by side, their tops cut level; the middle top is where
    # their ends meet, flat.
    "W": ["3.7,2.0h 6.5,13.9c 9.5,2.0h",
          "9.5,2.0h 12.5,13.9c 15.3,2.0h"],
    # The C's frame, its right side up to the bar's top, and the bar into it
    # as far as the console's (its end at column 9). The frame as the fit
    # drew it, but its top arm ends at row 6, a pixel above the bar: the
    # console paints that row (its core a third covered) as the dark edge,
    # the G's gap; a third of a pixel lower, as the fit had it, the gap came
    # out a thin grey line (2026-11-29, the user). Its right leg ends on the
    # bar's centre line, where the bar's round end stands as far out as the
    # leg (ended higher, the two edges met in a step). Both held (PULL_FOR).
    "G": ["14.111,6.0h 14.095,5.058t 12.423,3.006u 7.668,2.996t 5.787,6.522u 5.897,10.178t 8.638,13.005u "
          "11.796,12.991t 14.188,10.049u 14.2,8.0h",
          "10.3,8.0 14.2,8.0j"],
    # A flat top as wide as the console's (a short bar between the legs).
    "A": ["5.6,13.9h 9.0,3.0c 10.9,3.0c 14.6,13.9h",
          "7.0,10.0j 13.2,10.0j"],
    "M": ["5.0,2.0 5.0,13.9",
          "14.6,2.0 14.6,13.9",
          "5.6,2.0h 9.8,13.9c 14.0,2.0h"],
    "C": ["14.2,6.4h 14.2,4.6t 12.6,3.0u 7.4,3.0t 5.8,4.6u 5.8,11.3t 7.4,12.9u 12.6,12.9t 14.2,11.3u "
          "14.2,9.0h"],
    "O": ["5.8,4.6t 7.4,3.0u 12.9,3.0t 14.5,4.6u 14.5,11.3t 12.9,12.9u 7.4,12.9t 5.8,11.3u z"],
    "T": ["4.6,3.0 15.4,3.0",
          "10.0,3.0j 10.0,13.9"],
    "I": ["9.8,2.0 9.8,13.9"],
    "U": ["5.5,2.0 5.5,10.8t 7.6,12.9u 11.4,12.9t 13.5,10.8u 13.5,2.0"],
    # P and R: the stem, and the bowl from the stem's top round to it.
    "P": ["6.0,2.0 6.0,13.9",
          "6.0,3.0j 12.4,3.0t 13.4,4.0u 13.4,7.3t 12.4,8.3u 6.0,8.3j"],
    "S": ["13.3,6.0h 13.3,4.6t 11.7,3.0u 7.4,3.0t 5.8,4.6u 5.8,5.9t 7.4,7.5u 11.9,7.5t 13.5,9.1u 13.5,11.3t "
          "11.9,12.9u 7.4,12.9t 5.8,11.3u 5.8,9.3h"],
    "R": ["6.1,2.0 6.1,13.9",
          "6.1,3.0j 12.1,3.0t 13.6,4.5u 13.6,6.5t 12.1,8.0u 6.1,8.0j",
          "13.0,8.0j 14.3,13.9h"],
}

LIMIT_FOR = {}
# The G held where it is drawn (2026-11-29, the user: too long inside, no
# gap): free, the fit took the bar a pixel further in than the console's,
# its round end reaching for the column the console's square end half
# covers, and the top arm down to a third of a pixel above the bar.
PULL_FOR = {"G": [100.0, 100.0]}
GLYPH_FOR = {}

# The N's and W's strokes meet at the cap height and the baseline, each end
# cut level there, as the console's (flat where they meet): their ends lie
# on one another's by design, not a join to mark (check_glyphs.py's "end").
ACCEPT = {"N": {"end"}, "W": {"end"}}
