// SPDX-License-Identifier: MIT
// Sf2.h - SoundFont 2 banks, read into the same regions as SFZ. Written from the SoundFont 2.04 specification; no other player's code.
#pragma once

#include "Samples.h"
#include "Sfz.h"

#include <memory>
#include <string>

namespace ts
{
/** Whether a path names a SoundFont: "x.sf2", or "x.sf2@bank/program". */
bool isSf2 (const std::string& path);

/** "x.sf2@bank/program" for the preset that plays an address: that bank and program, else bank 0 (melodic) or 128 (drums) with the
    program, else the first preset of that bank. Empty if the file cannot be read or has nothing to give. */
std::string sf2Preset (const std::string& path, int bank, int program, bool drums);

/** One preset of a SoundFont, "x.sf2@bank/program", as regions; their samples are "x.sf2#n", the n-th sample header. */
Instrument readSf2 (const std::string& path);

/** The n-th sample of a SoundFont, from "x.sf2#n". */
std::shared_ptr<const Sample> readSf2Sample (const std::string& path, std::string& error);
} // namespace ts
