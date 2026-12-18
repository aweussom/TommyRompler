// SPDX-License-Identifier: MIT
// Library.h - which instrument a bank and a program mean. Instruments come from maps (text files) and from kit folders.
//
// A map, one line each, fields apart by tabs or spaces; # starts a comment; paths are relative to the map's own folder:
//   $NAME = path                                   a name for a folder, used as $NAME/... below
//   melodic  <msb> <lsb> <program>  <file.sfz>     an instrument; * for any; a program can be a range, 40-47
//   drums    <msb> <lsb> <program>  <file.sfz>     a drum kit
// A kit folder is named MMM-LLL-PPP-Name (bank MSB, LSB, program, all from 0) and holds MMM-LLL-PPP-Name.sfz: such folders are found
// directly in a library folder, or in a folder below it.
//
// The most exact entry wins: the MSB counts most, then the LSB, then the program; an entry with more stars loses.
#pragma once

#include <string>
#include <vector>

namespace ts
{
struct Address
{
    int msb = 0, lsb = 0, program = 0;
    bool operator== (const Address&) const = default;
    std::string text() const;
};

class Library
{
public:
    /** Reads a map file, or every map (*.tsv) and kit folder in a folder. Problems are kept in problems(). */
    void add (const std::string& path);
    /** The instrument for an address, or "" if nothing fits. Drums: the exact kit; for an MSB other than 126 or 127 (GM sends none)
        the same as 127; then the bank's first kit, the standard kit 127/0/0, any kit. Percussion (126) is never a stand-in. */
    std::string find (Address a, bool drums) const;
    size_t size() const { return entries_.size(); }
    const std::vector<std::string>& problems() const { return problems_; }

private:
    struct Entry
    {
        bool drums = false;
        int msb = -1, lsb = -1, low = -1, high = -1; // -1: any
        std::string sfz;
    };
    void addMap (const std::string& file);
    void addKits (const std::string& folder, int depth);

    std::vector<Entry> entries_;
    std::vector<std::string> problems_;
};
} // namespace ts
