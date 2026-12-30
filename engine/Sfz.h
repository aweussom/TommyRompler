// SPDX-License-Identifier: MIT
// Sfz.h - reads an SFZ file into regions. Opcodes it does not know are listed, not refused: a sound with an unknown nicety still plays.
#pragma once

#include "Region.h"

#include <set>
#include <string>
#include <vector>

namespace ts
{
struct Instrument
{
    std::vector<Region> regions;
    float width = 0, dimension = 0; // x_width, x_dimension in <control>: Width.h
    int swDefault = -1;              // the keyswitch held when it is loaded
    std::set<std::string> unknown;   // opcodes read but not understood
    std::vector<std::string> errors; // a file that could not be read, a bad value
};

/** Reads an SFZ file, with its #include files. */
Instrument readSfz (const std::string& path);
/** Reads SFZ text; folder is where its samples and #include files are looked for. */
Instrument parseSfz (const std::string& text, const std::string& folder);

/** A MIDI note from a number or a name: "60", "c4", "C#4", "db4" are all middle C and up. -1 if it is neither. */
int noteNumber (const std::string& text);
} // namespace ts
