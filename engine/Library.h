// SPDX-License-Identifier: MIT
// Library.h - which instrument a bank and a program mean. Instruments come from maps (text files) and from kit folders.
//
// A map, one line each, fields apart by tabs or spaces; # starts a comment; paths are relative to the map's own folder:
//   $NAME = path                                   a name for a folder, used as $NAME/... below
//   melodic  <msb> <lsb> <program>  <file.sfz>     an instrument; * for any; a program can be a range, 40-47
//   drums    <msb> <lsb> <program>  <file.sfz>     a drum kit
//   label    <msb> <lsb> <program>  <category><TAB><type><TAB><name>
//                                                  what the instrument at that address is called and where a browser shows it;
//                                                  categories are shown in the order their first label comes. Tabs, as names
//                                                  have spaces. A label names; it plays nothing. One at MSB 126 or 127 names a
//                                                  kit, any other an instrument, as for kit folders.
// A kit folder is named MMM-LLL-PPP-Name (bank MSB, LSB, program, all from 0) and holds MMM-LLL-PPP-Name.sfz: such folders are found
// directly in a library folder, or in a folder below it.
//
// The most exact entry wins: the MSB counts most, then the LSB, then the program; an entry with more stars loses.
#pragma once

#include <string>
#include <utility>
#include <vector>

namespace ts
{
struct Address
{
    int msb = 0, lsb = 0, program = 0;
    bool operator== (const Address&) const = default;
    std::string text() const;
};

/** One instrument the libraries can play, for a browser. */
struct Item
{
    bool drums = false;
    Address address;
    std::string name, category, type, sfz; // category "" when no label gives one
};

class Library
{
public:
    /** Reads a map file, or every map (*.tsv) and kit folder in a folder. Problems are kept in problems(). */
    void add (const std::string& path);
    /** The instrument for an address, or "" if nothing fits. Drums: the exact kit; for an MSB other than 126 or 127 (GM sends none)
        the same as 127; then the bank's first kit, the standard kit 127/0/0, any kit. Percussion (126) is never a stand-in. */
    std::string find (Address a, bool drums) const;
    /** The keys the instrument find() gives plays at that address: its map line's "keys <low>-<high>", else all (0, 127). */
    std::pair<int, int> keys (Address a, bool drums) const;
    size_t size() const { return entries_.size(); }
    /** Everything a program change reaches, one per address and kind: a kit folder, or a map line with its program (or range) given;
        a star in its bank is listed as 0 (GM's melodic lines are "melodic 0 * 5"). A drums line with a star is not listed. The
        instrument is the one find() gives. Sorted by category (in the labels' order; those without one last), then type, then name. */
    std::vector<Item> items() const;
    /** The label's name for what plays at an address, if a label names it; else "". */
    std::string nameOf (Address a, bool drums) const;
    const std::vector<std::string>& problems() const { return problems_; }

private:
    struct Entry
    {
        bool drums = false;
        int msb = -1, lsb = -1, low = -1, high = -1; // -1: any
        int keyLow = 0, keyHigh = 127;
        std::string sfz;
    };
    const Entry* entryFor (Address a, bool drums) const;
    struct Label
    {
        std::string category, type, name;
    };
    void addMap (const std::string& file);
    void addKits (const std::string& folder, int depth);

    std::vector<Entry> entries_;
    std::vector<std::pair<Address, Label>> labels_; // a later one for the same address wins
    std::vector<std::string> categories_; // in the order their first label came
    std::vector<std::string> problems_;
};
} // namespace ts
