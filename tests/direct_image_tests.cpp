// ============================================================
// THE LEVELS SENT FROM A FILE'S OWN BYTES ARE THOSE OF THE IMAGE BIMG MADE OF THEM (direct_image.h)
// Built and run by tools/run_tests.cmd (x86, no GL, no game), with files made here: every shape of a DDS, and what is to be
// refused. Folders after the first argument: every DDS under them, compared the same way.
// ============================================================
#include "../ff8_demaster/direct_image.h"
#include "../ff8_demaster/file_read.h"

#include <bx/allocator.h>
#include <bimg/decode.h>
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

namespace {
std::atomic<int> failures{0};
void Require(bool value, const std::string& what) {
    if (value) return;
    std::printf("FAIL: %s\n", what.c_str());
    ++failures;
}
// The levels sent from the file and those of the image made of it: the same count, format, sizes and bytes.
bool Same(const void* bytes, uint32_t size, std::string& why) {
    bimg::ImageContainer direct;
    if (!demaster::DirectImage(bytes, size, direct)) return why = "refused", false;
    bx::DefaultAllocator allocator;
    bx::Error error;
    bimg::ImageContainer* const made = bimg::imageParse(&allocator, bytes, size, bimg::TextureFormat::Count, &error);
    if (!made) return why = "bimg made no image of it", false;
    why.clear();
    if (made->m_format != direct.m_format || made->m_width != direct.m_width || made->m_height != direct.m_height || made->m_numMips != direct.m_numMips)
        why = "another format, size or number of levels";
    for (uint8_t level = 0; why.empty() && level < made->m_numMips; ++level) {
        bimg::ImageMip a, b;
        if (!bimg::imageGetRawData(*made, 0, level, made->m_data, made->m_size, a) || !bimg::imageGetRawData(direct, 0, level, bytes, size, b) ||
            a.m_width != b.m_width || a.m_height != b.m_height || a.m_size != b.m_size || std::memcmp(a.m_data, b.m_data, a.m_size) != 0)
            why = "level " + std::to_string(level) + " differs";
    }
    bimg::imageFree(made);
    return why.empty();
}
struct Shape {
    const char* what;
    uint32_t format, bits;   // DXGI; bits a texel
    uint32_t width, height, levels;
    bool good;
    uint32_t layers = 1, cube = 0, cut = 0;
};
std::vector<uint8_t> Dds(const Shape& shape) {   // a DDS with the DX10 header
    uint32_t header[37]{0x20534444, 124, 0x21007, shape.height, shape.width, 0, 1, shape.levels};
    header[19] = 32; header[20] = 4; header[21] = 0x30315844;   // "DX10"
    header[27] = 0x401008; header[28] = shape.cube ? 0xFE00u : 0u;
    header[32] = shape.format; header[33] = 3; header[34] = shape.cube ? 4u : 0u; header[35] = shape.layers;
    size_t bytes = 0;
    for (uint32_t level = 0; level < shape.levels; ++level) {
        uint32_t w = shape.width >> level, h = shape.height >> level;
        w = w ? w : 1; h = h ? h : 1;
        const bool blocks = shape.bits < 32;
        if (blocks) { w = (w + 3) / 4 * 4; h = (h + 3) / 4 * 4; }
        bytes += size_t(w) * h * shape.bits / 8;
    }
    std::vector<uint8_t> file(sizeof(header) + bytes * shape.layers * (shape.cube ? 6 : 1));
    std::memcpy(file.data(), header, sizeof(header));
    for (size_t i = sizeof(header); i < file.size(); ++i) file[i] = uint8_t(i * 131 + (i >> 9));
    file.resize(file.size() - shape.cut);
    return file;
}
}

int main(int count, char** arguments) {
    const Shape shapes[]{
        {"BC7, one level", 98, 8, 256, 256, 1, true},
        {"BC7, not square", 98, 8, 512, 128, 1, true},
        {"BC7, every level", 98, 8, 64, 64, 7, true},
        {"BC1, one level", 71, 4, 128, 128, 1, true},
        {"BC3, every level", 77, 8, 32, 32, 6, true},
        {"RGBA8, one level", 28, 32, 48, 20, 1, true},
        {"BGRA8, every level", 87, 32, 16, 16, 5, true},
        {"BC7, some of the levels", 98, 8, 64, 64, 3, false},
        {"BC7, sides not whole blocks", 98, 8, 62, 64, 1, false},
        {"BC7, an array", 98, 8, 64, 64, 1, false, 2},
        {"BC7, a cube", 98, 8, 64, 64, 1, false, 1, 1},
        {"BC7, cut short", 98, 8, 64, 64, 1, false, 1, 0, 1},
        {"BC7, the last level cut short", 98, 8, 64, 64, 7, false, 1, 0, 1},
    };
    for (const auto& shape : shapes) {
        const auto file = Dds(shape);
        bimg::ImageContainer image;
        std::string why;
        if (shape.good) Require(Same(file.data(), uint32_t(file.size()), why), std::string(shape.what) + ": " + why);
        else Require(!demaster::DirectImage(file.data(), uint32_t(file.size()), image), std::string(shape.what) + ": taken as it is");
    }
    bimg::ImageContainer image;
    const auto whole = Dds(shapes[0]);
    for (const uint32_t size : {0u, 3u, 4u, 100u, 148u}) Require(!demaster::DirectImage(whole.data(), size, image), "a header alone was taken");
    Require(!demaster::DirectImage("\x89PNG\r\n\x1a\n0000IHDR0000000000000", 40, image), "a PNG was taken as a DDS");

    std::vector<std::filesystem::path> files;
    for (int i = 1; i < count; ++i)
        for (const auto& entry : std::filesystem::recursive_directory_iterator(arguments[i]))
            if (entry.is_regular_file() && entry.path().extension() == ".dds") files.push_back(entry.path());
    std::atomic<size_t> next{0}, compared{0};
    std::vector<std::thread> threads;
    for (int i = 0; i < 6 && !files.empty(); ++i)
        threads.emplace_back([&] {
            std::unique_ptr<char[]> bytes;
            size_t room = 0, size = 0;
            for (size_t at; (at = next++) < files.size();) {
                std::string why = "not read";
                if (ReadFileRangeInto(files[at].c_str(), 0, wholeFile, bytes, room, size) && Same(bytes.get(), uint32_t(size), why)) ++compared;
                else Require(false, files[at].string() + ": " + why);
            }
        });
    for (auto& thread : threads) thread.join();
    if (failures) return 1;
    std::printf("direct images: the levels of a DDS are sent from its file's bytes, the same as bimg's own (%zu files of the folders given)\n", compared.load());
    return 0;
}
