#pragma once
// ============================================================
// WHICH LUNAR CRY CONTENT IS INSTALLED, READ FROM THE FILES THE DEMASTER LOADS
//
// The Demaster of Lunar Cry 4 (upstream commit d2f6320) expects MAG art and
// Ultimecia's c0m121/122/126 art packed as one .dds for each even chunk, with a
// 4x4 .png left as a placeholder for every chunk: it uploads that .dds when the
// engine sends the chunk by glTexSubImage2D, drops the odd chunk, halves the MAG
// atlas width and keeps the engine's own monster atlas size. The standard
// Demaster 1.3.7 expects the real art in the .png and does none of that
// (docs/LUNARCRY4_DEMASTER_DIFF.md, 4.2 and 5.7). So the content tells which of
// the two behaviours it was made for: an even chunk's .dds beside a 4x4 .png of
// the same name is Lunar Cry 4 or later.
//
// No GL and no game state: tests/demaster_logic_tests.cpp.
// ============================================================
#include <cctype>
#include <cstdint>
#include <string>

#include "game_files.h"
#include "image_header.h"

namespace demaster {
enum class ContentProfile : int { Standard = 0, LunarCry4 = 1 };

// The chunk of a packed file name: "magNNN_K.dds" or "c0m121_K.dds", "c0m122_K.dds", "c0m126_K.dds", in any case.
// -1 for any other name.
inline int PackedChunk(const std::string& name) {
    std::string lower;
    lower.reserve(name.size());
    for (const char c : name) lower += char(std::tolower(static_cast<unsigned char>(c)));
    const auto digit = [&lower](size_t at) { return at < lower.size() && std::isdigit(static_cast<unsigned char>(lower[at])); };
    const bool mag = lower.compare(0, 3, "mag") == 0 && digit(3) && digit(4) && digit(5);
    const bool ultimecia = lower.compare(0, 6, "c0m121") == 0 || lower.compare(0, 6, "c0m122") == 0 ||
                           lower.compare(0, 6, "c0m126") == 0;
    if ((!mag && !ultimecia) || lower.size() < 8 || lower[6] != '_') return -1;
    size_t at = 7;
    int chunk = 0;
    while (digit(at) && at < 11) chunk = chunk * 10 + (lower[at++] - '0');
    if (at == 7 || lower.compare(at, std::string::npos, ".dds") != 0) return -1;
    return chunk;
}

// Where the battle textures are.
inline constexpr const char* BATTLE_TEXTURES = "textures\\battle.fs\\hd_new";

// Lunar Cry 4 or later: some even chunk's .dds stands beside a 4x4 .png of the same name among the battle textures.
// Anything else, none at all included, is standard content.
inline ContentProfile DetectContent(const GameFiles& files) {
    ContentProfile profile = ContentProfile::Standard;
    files.List(BATTLE_TEXTURES, [&](const char* const name) {
        std::string file(name);
        const int chunk = PackedChunk(file.substr(file.rfind('\\') + 1));
        if (profile == ContentProfile::LunarCry4 || chunk < 0 || chunk % 2) return;
        file.replace(file.size() - 4, 4, ".png");
        unsigned char header[IMAGE_HEADER_BYTES]{};
        const ImageHeaderSize size = ImageHeader(header, files.ReadStart(file, header, sizeof(header)));
        if (!size.dds && size.width == 4 && size.height == 4) profile = ContentProfile::LunarCry4;
    });
    return profile;
}

// The profile in use: `configured` 0 or 1 is the user's choice in demaster.conf (CONTENT_PROFILE); any other value
// (the default, -1) lets the files decide.
inline ContentProfile ChooseContent(int configured, const GameFiles& files) {
    if (configured == 0) return ContentProfile::Standard;
    if (configured == 1) return ContentProfile::LunarCry4;
    return DetectContent(files);
}
}
