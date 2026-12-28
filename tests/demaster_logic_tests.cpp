// ============================================================
// THE DEMASTER'S PURE LOGIC: WHICH CONTENT IS INSTALLED, THE SIZE OF EVERY MIP LEVEL IT SENDS, AND WHAT IT NEED NOT SEND AGAIN
// Built and run by tools/run_tests.cmd (x86, no GL, no game). A failure names what went wrong and exits with 1.
// ============================================================
#include "../ff8_demaster/content_profile.h"
#include "../ff8_demaster/file_read.h"
#include "../ff8_demaster/image_header.h"
#include "../ff8_demaster/kept_textures.h"
#include "../ff8_demaster/upload_levels.h"
#include "game_folder.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <fstream>
#include <string>
#include <vector>
#include <windows.h>

namespace {
int failures = 0;
void Require(bool value, const std::string& what) {
    if (value) return;
    std::printf("FAIL: %s\n", what.c_str());
    ++failures;
}

// A file that starts like a PNG of the given size (only the IHDR is read).
void WritePng(const std::filesystem::path& file, uint32_t width, uint32_t height) {
    const unsigned char header[24]{0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A, 0, 0, 0, 13, 'I', 'H', 'D', 'R',
        static_cast<unsigned char>(width >> 24), static_cast<unsigned char>(width >> 16), static_cast<unsigned char>(width >> 8),
        static_cast<unsigned char>(width), static_cast<unsigned char>(height >> 24), static_cast<unsigned char>(height >> 16),
        static_cast<unsigned char>(height >> 8), static_cast<unsigned char>(height)};
    std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(header), sizeof header);
}
void WriteFile(const std::filesystem::path& file) { std::ofstream(file, std::ios::binary) << "DDS "; }

// ============================================================
// Every mip level goes with its own size: a 2048x1024 chain of 12 levels is 2048x1024, 1024x512, ... 2x1, 1x1.
// The upstream loop sent 2048x1024 for every level (GL refused the compressed ones past the first).
// ============================================================
void MipLevels() {
    struct Sent {uint32_t level, width, height, size;};
    std::vector<Sent> sent;
    const unsigned char bytes[16]{};
    demaster::SendLevels(2048, 1024, 12,
        [&](uint32_t level, const void*& data, uint32_t& size) {
            if (level == 5) return false;   // a level bimg cannot give is skipped, the others still go
            data = bytes;
            size = 100 + level;
            return true;
        },
        [&](uint32_t level, uint32_t width, uint32_t height, const void* data, uint32_t size) {
            Require(data == bytes, "a level was sent without the bytes read for it");
            sent.push_back({level, width, height, size});
        });
    Require(sent.size() == 11, "12 levels with one unreadable should send 11, sent " + std::to_string(sent.size()));
    for (const auto& level : sent) {
        const uint32_t width = (std::max)(1u, 2048u >> level.level), height = (std::max)(1u, 1024u >> level.level);
        Require(level.width == width && level.height == height,
                "level " + std::to_string(level.level) + " went as " + std::to_string(level.width) + "x" +
                std::to_string(level.height) + ", its own size is " + std::to_string(width) + "x" + std::to_string(height));
        Require(level.size == 100 + level.level, "level " + std::to_string(level.level) + " went with another level's byte count");
        Require(level.level != 5, "the unreadable level 5 was sent");
    }
    Require(demaster::LevelExtent(1536, 10) == 1 && demaster::LevelExtent(1536, 9) == 3 && demaster::LevelExtent(7, 40) == 1,
            "level extents of 1536 (levels 9 and 10) or past 32 levels are wrong");
}

// ============================================================
// The names Lunar Cry 4's sub-image replacement packs (texture.cpp, d2f6320): magNNN_K.dds and c0m121/122/126_K.dds.
// ============================================================
void PackedNames() {
    Require(demaster::PackedChunk("mag005_0.dds") == 0 && demaster::PackedChunk("MAG183_12.DDS") == 12,
            "a MAG chunk's .dds was not read");
    Require(demaster::PackedChunk("c0m121_4.dds") == 4 && demaster::PackedChunk("c0m126_2.dds") == 2,
            "an Ultimecia chunk's .dds was not read");
    Require(demaster::PackedChunk("c0m123_0.dds") == -1 && demaster::PackedChunk("c0m095_0.dds") == -1,
            "a monster Lunar Cry 4 does not pack was read as packed");
    Require(demaster::PackedChunk("mag005_0.png") == -1 && demaster::PackedChunk("mag089_2_jp.dds") == -1 &&
            demaster::PackedChunk("mag05_0.dds") == -1 && demaster::PackedChunk("mag005_.dds") == -1 &&
            demaster::PackedChunk("a0stg001_16.dds") == -1,
            "a name that is no packed chunk was read as one");
}

// ============================================================
// The content profile from a hd_new folder: an even chunk's .dds beside a 4x4 .png is Lunar Cry 4 or later.
// ============================================================
void Profiles(const std::filesystem::path& root) {
    using demaster::ContentProfile;
    // A game whose battle textures are these, all of a mod: a PNG of that size, or any .dds.
    struct Texture { const char* name; uint32_t width = 0, height = 0; };
    const auto game = [&root](const char* folder, const std::vector<Texture>& textures) {
        const auto path = root / folder;
        std::filesystem::remove_all(path);
        std::string files;
        for (const auto& texture : textures) {
            const auto file = path / "mods" / "Art" / "textures" / "battle.fs" / "hd_new" / texture.name;
            std::filesystem::create_directories(file.parent_path());
            if (texture.width) WritePng(file, texture.width, texture.height);
            else WriteFile(file);
            files += std::string(files.empty() ? "" : ",") + "\"textures/battle.fs/hd_new/" + texture.name + "\":0";
        }
        game_folder::WriteText(path / "mods" / "mods_manifest.json", "{\"schema\":1,\"sources\":[\"mods/Art\"],\"files\":{" + files + "}}");
        demaster::GameFiles loaded;
        loaded.Load(path.wstring(), &game_folder::Quiet);
        Require(loaded.ManifestFiles() == textures.size(), std::string("the test's own game was not read: ") + folder);
        return loaded;
    };
    const auto lc4 = game("lc4", {{"mag005_0.dds"}, {"mag005_0.png", 4, 4}, {"mag005_1.png", 4, 4}});
    Require(demaster::DetectContent(lc4) == ContentProfile::LunarCry4, "Lunar Cry 4 MAG packing was not recognized");
    Require(demaster::DetectContent(game("ultimecia", {{"c0m121_2.dds"}, {"c0m121_2.png", 4, 4}})) == ContentProfile::LunarCry4,
            "Lunar Cry 4 Ultimecia packing was not recognized");
    const auto standard = game("standard", {{"mag005_0.png", 512, 256}, {"mag005_1.png", 512, 256}, {"c0m095_0.dds"}});
    Require(demaster::DetectContent(standard) == ContentProfile::Standard, "standard content was taken for Lunar Cry 4");
    Require(demaster::DetectContent(game("real-art", {{"mag005_0.dds"}, {"mag005_0.png", 512, 256}})) == ContentProfile::Standard,
            "a .dds beside real art was taken for Lunar Cry 4");
    Require(demaster::DetectContent(game("odd", {{"mag005_1.dds"}, {"mag005_1.png", 4, 4}})) == ContentProfile::Standard,
            "an odd chunk's .dds was taken for Lunar Cry 4 packing");
    Require(demaster::DetectContent(demaster::GameFiles()) == ContentProfile::Standard, "a game without those textures was not standard content");
    Require(demaster::ChooseContent(0, lc4) == ContentProfile::Standard && demaster::ChooseContent(1, standard) == ContentProfile::LunarCry4 &&
            demaster::ChooseContent(-1, lc4) == ContentProfile::LunarCry4 && demaster::ChooseContent(7, standard) == ContentProfile::Standard,
            "CONTENT_PROFILE 0, 1 or the files' choice was not honoured");
}

// ============================================================
// The battle character atlas is sized from the first texture's header alone (image_header.h): a PNG's IHDR, a DDS
// header's height then width; a missing file or a cut one gives zero. The monster and GF atlases keep their side.
// ============================================================
ImageHeaderSize HeaderOf(const std::filesystem::path& file) {
    unsigned char header[IMAGE_HEADER_BYTES]{};
    std::ifstream in(file, std::ios::binary);
    in.read(reinterpret_cast<char*>(header), sizeof header);
    return ImageHeader(header, size_t(in.gcount()));
}
void ImageHeaders(const std::filesystem::path& root) {
    std::filesystem::create_directories(root);
    WritePng(root / "wide.png", 1536, 576);
    const auto png = HeaderOf(root / "wide.png");
    Require(png.width == 1536 && png.height == 576, "a PNG's size was not read from its IHDR");
    {
        uint32_t header[5]{0x20534444, 124, 0x1007, 512, 1024};   // "DDS ", dwSize, dwFlags, dwHeight, dwWidth
        std::ofstream(root / "wide.dds", std::ios::binary).write(reinterpret_cast<const char*>(header), sizeof header);
    }
    const auto dds = HeaderOf(root / "wide.dds");
    Require(dds.width == 1024 && dds.height == 512 && dds.dds && !png.dds, "a DDS's size was not read as height then width");
    // The battle atlases keep the side they were always sized from: a PNG's width, a DDS's height (the upstream reader
    // took dwHeight for the width); and lastGetImageResolution's view of a DDS keeps both sides as it saw them.
    Require(AtlasSide(png) == 1536 && AtlasSide(dds) == 512 && AtlasSize(dds).width == 512 && AtlasSize(dds).height == 1024,
            "the side a battle atlas is sized from changed for a PNG or a DDS");
    WriteFile(root / "short.dds");   // "DDS " alone
    const auto none = HeaderOf(root / "missing.png");
    const auto shortOne = HeaderOf(root / "short.dds");
    Require(!none.width && !none.height && !shortOne.width && !shortOne.height, "a missing or cut file gave a size");
}

// ============================================================
// A texture file is read whole in one read (file_read.h): every byte as on disk, larger than one read of the old
// stream's buffer; a missing or empty file gives nothing (LoadImageFromFile then returns no image, as before). A piece of
// one, as an entry of an archive is, comes whole or not at all.
// ============================================================
void WholeFiles(const std::filesystem::path& root) {
    std::filesystem::create_directories(root);
    std::vector<char> written(3 * 1024 * 1024 + 17);
    for (size_t i = 0; i < written.size(); ++i) written[i] = char(i * 31 + (i >> 11));
    std::ofstream(root / "big.dds", std::ios::binary).write(written.data(), std::streamsize(written.size()));
    std::ofstream(root / "empty.dds", std::ios::binary).close();
    std::unique_ptr<char[]> bytes;
    size_t size = 0;
    Require(ReadFileRange((root / "big.dds").c_str(), 0, wholeFile, bytes, size) && size == written.size() &&
                std::memcmp(bytes.get(), written.data(), size) == 0,
            "a file was not read whole with its bytes");
    Require(!ReadFileRange((root / "missing.dds").c_str(), 0, wholeFile, bytes, size) && !bytes && !size, "a missing file gave bytes");
    Require(!ReadFileRange((root / "empty.dds").c_str(), 0, wholeFile, bytes, size) && !bytes && !size, "an empty file gave bytes");
    Require(ReadFileRange((root / "big.dds").c_str(), 1000003, 77777, bytes, size) && size == 77777 &&
                std::memcmp(bytes.get(), written.data() + 1000003, size) == 0,
            "a piece of a file was not read with its bytes");
    Require(!ReadFileRange((root / "big.dds").c_str(), written.size() - 10, 11, bytes, size) && !bytes && !size,
            "a piece past the end of the file gave bytes");
    // Into memory already there: it is used again while it is enough, and never told to hold what was not read.
    size_t room = 0;
    Require(ReadFileRangeInto((root / "big.dds").c_str(), 0, wholeFile, bytes, room, size) && room == written.size() && size == room,
            "a file was not read into new memory of its size");
    const char* const first = bytes.get();
    Require(ReadFileRangeInto((root / "big.dds").c_str(), 1000003, 77777, bytes, room, size) && bytes.get() == first && size == 77777 &&
                room == written.size() && std::memcmp(first, written.data() + 1000003, size) == 0,
            "a smaller file was not read into the memory already there");
    Require(!ReadFileRangeInto((root / "missing.dds").c_str(), 0, wholeFile, bytes, room, size) && !size && bytes.get() == first,
            "a missing file was told as read");
    uint64_t length = 0;
    Require(FileSize((root / "big.dds").c_str(), length) && length == written.size() && !FileSize(root.c_str(), length),
            "a file's size was not told, or a folder gave one");
}

// ============================================================
// A battle stage that sends all its pages again (kept_textures.h): the parade's car, stage 147, is 11 textures of five
// pages; page 17 goes through 3 files and page 18 through 16. The engine deletes the names, makes new ones and sends
// every page each time. A picture already loaded is given back: 64 turns send each file once (22 uploads; every one of
// the 704 was sent), and each texture the engine holds always has the picture of its page.
// ============================================================
struct Card {   // the names and what each holds, as GL gives them: the lowest free number, gone when deleted
    demaster::KeptTextures& kept;
    const void* context;
    std::map<uint32_t, uint64_t> holds{};
    uint32_t bound = 0;
    unsigned uploads = 0;
    uint32_t Make() {
        uint32_t name = 1;
        while (holds.count(name)) ++name;
        holds[name] = 0;
        return bound = name;
    }
    void Delete(uint32_t name) {   // the Demaster's hook of glDeleteTextures
        if (name && !kept.Returned(context, name)) holds.erase(name);
    }
    void Delete(const std::vector<uint32_t>& names) { for (const auto name : names) Delete(name); }
};
struct Sending {   // the GL calls of one page sent
    Card& card;
    uint64_t picture;
    bool Alive(uint32_t name) { return card.holds.count(name) != 0; }
    void Bind(uint32_t name) { card.bound = name; }
    void Delete(uint32_t name) { card.Delete(name); }
    void Upload() { card.holds[card.bound] = picture; ++card.uploads; }
};
void KeptStagePictures() {
    struct Page {unsigned files, palettes;};
    const Page pages[]{{1, 2}, {3, 4}, {16, 2}, {1, 1}, {1, 2}};
    const int first = 0, second = 0;   // two GL contexts
    demaster::KeptTextures kept;
    Card card{kept, &first};
    std::vector<uint32_t> slots(11);
    const auto send = [&](Card& to, unsigned turn, uint64_t stage) {
        for (auto& name : slots) { to.Delete(name); name = 0; }
        size_t slot = 0;
        for (unsigned page = 0; page < 5; ++page) for (unsigned palette = 0; palette < pages[page].palettes; ++palette) {
            const uint64_t picture = stage * 1000 + page * 100 + turn % pages[page].files + 1;
            slots[slot] = demaster::SendPicture(kept, to.context, picture, to.Make(), Sending{to, picture});
            Require(to.holds.count(slots[slot]) && to.holds[slots[slot]] == picture, "a page of the stage has the picture of another");
            ++slot;
        }
        size_t at = 0;   // still so once the whole stage is sent
        for (unsigned page = 0; page < 5; ++page) for (unsigned palette = 0; palette < pages[page].palettes; ++palette, ++at)
            Require(to.holds.count(slots[at]) && to.holds[slots[at]] == stage * 1000 + page * 100 + turn % pages[page].files + 1,
                    "a page sent later took the texture of another");
    };
    for (unsigned turn = 0; turn < 64; ++turn) send(card, turn, 147);
    Require(card.uploads == 22, "64 turns of 22 files should send 22, sent " + std::to_string(card.uploads));
    Require(card.holds.size() == 22, "22 pictures in use should be 22 textures, are " + std::to_string(card.holds.size()));

    // A deletion is known before it comes, and only for what is given back.
    const auto page17 = slots[2], other = card.Make();
    Require(kept.Stays(&first, page17) && !kept.Stays(&second, page17) && !kept.Stays(&first, other) && !kept.Stays(&first, 0),
            "what a deletion leaves loaded was told wrong");
    card.Delete(other);
    Require(!card.holds.count(other), "a texture of the engine's own was not deleted");

    // One file changes (BATTLE_STAGE_FORCE_RELOAD, a page of another picture): the one before goes when the engine lets it.
    const auto before = card.holds.size();
    card.Delete(kept.Drop(&first, 147 * 1000 + 100 + 63 % 3 + 1));
    Require(card.holds.count(page17) && !kept.Stays(&first, page17), "a picture dropped went from under the engine");
    for (size_t slot = 2; slot < 6; ++slot) { card.Delete(slots[slot]); slots[slot] = 0; }
    Require(!card.holds.count(page17) && card.holds.size() == before - 1, "a picture dropped stayed loaded after the engine let it go");

    // Another stage: every texture of the one before goes, at once or when the engine lets it go.
    card.Delete(kept.DropAll(&first));
    send(card, 0, 79);
    Require(card.holds.size() == 5, "the textures of the stage before stayed loaded");

    // Another context deletes a texture of the same number: it is not ours to hold back, and ours is not held any more.
    Require(!kept.Returned(&second, slots[0]), "a texture of another context was held back");
    const auto uploads = card.uploads;
    send(card, 1, 79);
    Require(card.uploads == uploads + 1 + 1 + 1, "a picture no longer held should be sent again with the two new files");

    // A texture gone without the engine's deletion is sent again.
    card.holds.erase(slots[10]);
    const auto alive = card.uploads;
    send(card, 1, 79);
    Require(card.uploads == alive + 1, "a texture that is gone was given back");

    // The context goes (the soft reset): the numbers start again and are other textures.
    kept.Forget(&second);
    Require(kept.Stays(&first, slots[0]), "the end of another context took the pictures of this one");
    kept.Forget(&first);
    Card fresh{kept, &first};   // the driver may give the new context the old handle
    const auto engine = fresh.Make();
    Require(!kept.Stays(&first, engine), "a texture of the new context was taken for one of the old");
    fresh.Delete(engine);
    Require(fresh.holds.empty(), "a texture of the new context was held back");
    std::fill(slots.begin(), slots.end(), 0);
    send(fresh, 0, 79);
    Require(fresh.uploads == 5, "the new context should be sent the 5 files again, got " + std::to_string(fresh.uploads));
}
}

int main(int count, char** arguments) {
    if (count != 2) {
        std::printf("usage: demaster_logic_tests <scratch folder>\n");
        return 2;
    }
    const auto root = std::filesystem::absolute(arguments[1]) / std::to_string(GetCurrentProcessId());
    MipLevels();
    PackedNames();
    Profiles(root);
    ImageHeaders(root / "image-headers");
    WholeFiles(root / "whole-files");
    KeptStagePictures();
    std::error_code ignored;
    std::filesystem::remove_all(root, ignored);
    if (failures) return 1;
    std::printf("Demaster logic: mip level sizes, packed chunk names, content profiles, image header sizes, whole-file reads and kept stage pictures passed\n");
    return 0;
}
