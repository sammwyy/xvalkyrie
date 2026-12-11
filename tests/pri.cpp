#include "formats/pri/resources.hpp"
#include <catch2/catch.hpp>
#include <cstring>
#include <iterator>
#include <string_view>
#include <utility>
#include <vector>

namespace {
struct Writer {
    std::vector<std::uint8_t> bytes;
    void u8(unsigned value) { bytes.push_back(static_cast<std::uint8_t>(value)); }
    void u16(unsigned value) {
        u8(value & 0xff);
        u8(value >> 8);
    }
    void u32(std::uint32_t value) {
        u16(value & 0xffff);
        u16(value >> 16);
    }
    void text(std::string_view value) { bytes.insert(bytes.end(), value.begin(), value.end()); }
    // UTF-16 with its NUL
    void wide(std::string_view value) {
        for (const char c : value)
            u16(static_cast<unsigned char>(c));
        u16(0);
    }
    void pad(std::size_t to) { bytes.resize((bytes.size() + to - 1) / to * to); }
};
// A resource index written out by hand: Resources/AppName and Resources/Legal have their
// values in the map itself (UTF-16 and ASCII), Resources/Stored has its in a data section.
// `legal_offset` is where the map says the value of Legal is, from the end of its candidates.
std::vector<std::uint8_t> index(std::uint32_t legal_offset = 10) {
    Writer decisions, names, map, data;
    // one decision of one qualifier set, which has no qualifier: any language
    for (const unsigned count : {0, 0, 1, 1, 1, 0})
        decisions.u16(count);
    for (const unsigned field : {0, 1, 0, 0, 0})
        decisions.u16(field); // the decision, the set, the index table

    for (const unsigned field : {1, 1, 1, 0, 1, 0})
        names.u16(field);
    for (const unsigned field : {0, 0, 2, 3})
        names.u32(field); // checksum; two scopes, three items
    names.wide("");
    names.wide("");
    for (const unsigned field : {0, 0, 0})
        names.u16(field);
    for (const unsigned field : {5, 2, 3, 31, 0})
        names.u32(field); // 31 UTF-16 units of names
    struct Entry {
        unsigned parent, length, flags, offset, index;
    };
    // the root, the scope Resources and its three items
    for (const Entry &entry : {Entry{0, 0, 0x10, 0, 0},
                               {0, 9, 0x10, 0, 1},
                               {1, 7, 0, 10, 0},
                               {1, 5, 0, 18, 1},
                               {1, 6, 0, 24, 2}}) {
        names.u16(entry.parent);
        names.u32(0);
        names.u8(entry.length);
        names.u8(entry.flags);
        names.u16(entry.offset);
        names.u16(entry.index);
    }
    names.bytes.resize(names.bytes.size() + 2 * 8 + 3 * 2);
    for (const char *name : {"Resources", "AppName", "Legal", "Stored"})
        names.wide(name);

    // names in section 1, decisions in section 0; two value types, one group, one info
    // group, three infos
    for (const unsigned field : {0, 0, 1, 0, 0, 2, 1, 1})
        map.u16(field);
    for (const unsigned field : {3, 3, 16, 0})
        map.u32(field); // three infos, three candidates, 16 bytes of values, no large table
    for (const unsigned type : {0, 3}) {
        map.u32(4);
        map.u32(type); // UTF-16, ASCII
    }
    for (const unsigned field : {0, 0, 3, 0})
        map.u16(field); // the group from item 0, the info group of three from info 0
    for (const unsigned candidate : {0, 1, 2}) {
        map.u16(0);
        map.u16(candidate); // each info: the decision, its first candidate
    }
    map.u8(0); // in the map: value type, length, offset
    map.u8(0);
    map.u16(10);
    map.u32(0);
    map.u8(0);
    map.u8(1);
    map.u16(6);
    map.u32(legal_offset);
    map.u8(1); // in a data section: value type, 0, item, section
    map.u8(0);
    map.u16(0);
    map.u16(0);
    map.u16(3);
    map.wide("Game");
    map.text(std::string_view("Terms\0", 6));

    data.u32(0);
    data.u16(1); // one string, no blob
    data.u16(0);
    data.u32(22);
    data.u16(0);
    data.u16(22);
    data.wide("Kept apart");

    const std::pair<const char *, Writer *> sections[] = {{"[mrm_decn_info]", &decisions},
                                                          {"[mrm_hschema]", &names},
                                                          {"[mrm_res_map2_]", &map},
                                                          {"[mrm_dataitem]", &data}};
    Writer file, body;
    file.text("mrm_pri2");
    file.u32(0);
    file.u32(0);  // the file size, which is not read
    file.u32(32); // the table of contents
    file.u32(static_cast<std::uint32_t>(32 + 32 * std::size(sections)));
    file.u16(static_cast<unsigned>(std::size(sections)));
    file.pad(32);
    for (const auto &[kind, section] : sections) {
        section->pad(8);
        file.text(kind);
        file.pad(16);
        file.u32(0);
        file.u32(0);
        file.u32(static_cast<std::uint32_t>(body.bytes.size()));
        file.u32(static_cast<std::uint32_t>(32 + section->bytes.size()));
        // each section starts with a header of its own, of which nothing is read
        body.bytes.resize(body.bytes.size() + 32);
        body.bytes.insert(body.bytes.end(), section->bytes.begin(), section->bytes.end());
    }
    file.bytes.insert(file.bytes.end(), body.bytes.begin(), body.bytes.end());
    return file.bytes;
}
} // namespace

TEST_CASE("pri references") {
    const xv::pri::Strings strings{
        {"resources/appname", {{"fr-FR", "Jeu"}, {"en-GB", "Game (GB)"}, {"", "Game"}}},
        {"resources/onlyfrench", {{"fr-FR", "Seul"}}},
        {"other/name", {{"", "Other"}}}};
    CHECK(xv::pri::resolve(strings, "ms-resource:AppName", "fr-FR") == "Jeu");
    // the same language of another region, before the one for any language
    CHECK(xv::pri::resolve(strings, "ms-resource:AppName") == "Game (GB)");
    CHECK(xv::pri::resolve(strings, "MS-Resource:appname", "ja-JP") == "Game");
    CHECK(xv::pri::resolve(strings, "ms-resource:OnlyFrench") == "Seul");
    CHECK(xv::pri::resolve(strings, "ms-resource:///Other/Name") == "Other");
    CHECK(xv::pri::resolve(strings, "ms-resource:Other/Name") == "Other");
    CHECK_FALSE(xv::pri::resolve(strings, "ms-resource:Missing"));
    CHECK_FALSE(xv::pri::resolve(strings, "ms-resource:"));
    CHECK_FALSE(xv::pri::resolve(strings, "AppName"));
}

TEST_CASE("pri values in the map") {
    const auto strings = xv::pri::strings(index());
    CHECK(strings.size() == 3);
    // kept in the map itself, after its candidates
    CHECK(xv::pri::resolve(strings, "ms-resource:AppName") == "Game");
    CHECK(xv::pri::resolve(strings, "ms-resource:Legal") == "Terms");
    // kept in a data section
    CHECK(xv::pri::resolve(strings, "ms-resource:Stored") == "Kept apart");
    // a value said to be past the end of the file
    CHECK_THROWS(xv::pri::strings(index(0x100000)));
}

TEST_CASE("pri bad input") {
    std::vector<std::uint8_t> bytes(64);
    CHECK_THROWS(xv::pri::strings(bytes)); // no magic
    std::memcpy(bytes.data(), "mrm_pri2", 8);
    CHECK_THROWS(xv::pri::strings(std::span(bytes).first(16)));
    CHECK(xv::pri::strings(bytes).empty()); // no sections
    // a table of contents that points outside the file
    bytes[16] = 32; // the table
    bytes[24] = 3;  // three sections, of which there is room for one
    CHECK_THROWS(xv::pri::strings(bytes));
    // one resource map whose own tables are not there
    bytes[24] = 1;
    std::memcpy(bytes.data() + 32, "[mrm_res_map2_]", 15);
    bytes[32 + 24] = 200; // where the section is said to start
    CHECK_THROWS(xv::pri::strings(bytes));
}
