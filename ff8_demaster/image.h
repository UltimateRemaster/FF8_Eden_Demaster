#pragma once
#include <memory>
#include <bimg/bimg.h>
#include "renderer.h"

typedef std::unique_ptr<bimg::ImageContainer, decltype(&bimg::imageFree)> SafeBimg;
SafeBimg SafeBimgInit(bimg::ImageContainer* img = nullptr);
SafeBimg LoadImageFromFile(const char* const filename);
SafeBimg CreateImageRgba8(uint32_t width, uint32_t height, const void* rgba8);

bool DDSorPNG(char* buffer, size_t size, const char* fmt, ...);

void RenderTexture(const bimg::ImageContainer* img);
// The levels of `img` in `bytes`: its own memory, or the file it is the header of (direct_image.h).
void RenderTexture(const bimg::ImageContainer* img, const void* bytes, uint32_t bytesSize);
void RenderUncompressedTexture(const bimg::ImageContainer* img, const TextureFormatInfo& texInfo, const void* bytes, uint32_t bytesSize);
void RenderCompressedTexture(const bimg::ImageContainer* img, const TextureFormatInfo& texInfo, const void* bytes, uint32_t bytesSize);
// False when the file could not be read or is no image: nothing was sent.
bool LoadAndRenderTexture(const char* const filename);
// The same for a file whose levels are compressed; false for any other, with nothing sent.
bool LoadAndRenderCompressed(const char* const filename);