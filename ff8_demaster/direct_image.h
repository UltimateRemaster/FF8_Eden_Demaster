#pragma once
// ============================================================
// AN IMAGE WHOSE LEVELS ARE SENT FROM THE BYTES OF ITS FILE
//
// bimg::imageParse copies the levels of a DDS out of the file's bytes, as they are, into an image of its own. For a DDS
// that is read only to be sent to GL that is one more allocation and one more copy of the whole file. The header alone
// (bimg's imageParse without an allocator) gives the same format and sizes, and imageGetRawData the same levels, in place.
//
// False for whatever imageParse would not copy level by level as it is: another kind of file, a cube, an array or a
// volume, sides that are not whole blocks, only some of the levels, or a file that ends before its last level.
//
// tests/direct_image_tests.cpp.
// ============================================================
#include <bimg/bimg.h>
#include <bx/error.h>
#include <cstdint>
#include <cstring>

namespace demaster {
inline bool DirectImage(const void* const bytes, const uint32_t size, bimg::ImageContainer& image) {
    if (size < 4 || std::memcmp(bytes, "DDS ", 4) != 0) return false;
    bx::Error error;
    if (!bimg::imageParse(image, bytes, size, &error) || !error.isOk()) return false;
    const bimg::ImageBlockInfo& block = bimg::getBlockInfo(image.m_format);
    if (image.m_cubeMap || image.m_numLayers != 1 || image.m_depth > 1 || !image.m_width || !image.m_height ||
        image.m_width > 0xFFFF || image.m_height > 0xFFFF || image.m_width % block.blockWidth || image.m_height % block.blockHeight ||
        (image.m_numMips != 1 && image.m_numMips != bimg::imageGetNumMips(image.m_format, uint16_t(image.m_width), uint16_t(image.m_height))))
        return false;
    bimg::ImageMip last;
    return bimg::imageGetRawData(image, 0, uint8_t(image.m_numMips - 1), bytes, size, last) &&
        size_t(last.m_data - static_cast<const uint8_t*>(bytes)) + last.m_size <= size;
}
}
