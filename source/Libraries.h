// SPDX-License-Identifier: GPL-3.0-or-later
// Libraries.h - where TommyRompler finds its instruments, the same for the plug-in and the command line, in this order:
//   - the folder "library" in the plug-in's Resources (what ships with it), when there is one;
//   - every line of %APPDATA%\TommyRompler\libraries.txt (a folder or a map file; # starts a comment);
//   - every path in the environment variable TOMMYROMPLER_LIBRARIES, apart by ';'.
// A later library's entry wins over an earlier one's as exact.
#pragma once

#include <Library.h>
#include <Samples.h>

#include <juce_core/juce_core.h>

namespace rompler
{
inline juce::File configFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("TommyRompler").getChildFile ("libraries.txt");
}

inline juce::StringArray libraryPaths (const juce::File& shipped = {})
{
    juce::StringArray paths;
    if (shipped.isDirectory())
        paths.add (shipped.getFullPathName());
    for (auto line : juce::StringArray::fromLines (configFile().loadFileAsString()))
        if (line = line.upToFirstOccurrenceOf ("#", false, false).trim(); line.isNotEmpty())
            paths.add (line);
    for (const auto& p : juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("TOMMYROMPLER_LIBRARIES", {}), ";", ""))
        if (p.trim().isNotEmpty())
            paths.add (p.trim());
    return paths;
}

inline void addAll (ts::Library& library, const juce::StringArray& paths)
{
    for (const auto& p : paths)
        library.add (p.toStdString());
}

/** One pool for every copy of the plug-in in a process: an instrument on several tracks is read once. */
inline ts::SamplePool& sharedPool()
{
    static ts::SamplePool pool { ts::makeFileReader() };
    return pool;
}
} // namespace rompler
