#include "image.h"

#include "debug.h"
#include <bimg/bimg.h>

#include "coreHeader.h"
#include "opengl.h"
#include "upload_levels.h"
#include "direct_image.h"

#include <mutex>

SafeBimg SafeBimgInit(bimg::ImageContainer* img) { return {img, bimg::imageFree}; }

static SafeBimg ParseImage(const char* bytes, size_t filesize);

SafeBimg LoadImageFromFile(const char* const filename)
{
	CheckGlew();
	char msg[1024]{0};
	OutputDebug("%s - Opening File: %s\n", __func__, filename);
	
	// The whole file in one read (file_read.h): a stream's refills cost three times the read of a DDS in the cache.
	std::unique_ptr<char[]> buffer;
	size_t filesize = 0;
	if (!demaster::gameFiles.Read(filename, buffer, filesize))
		return SafeBimgInit();
	return ParseImage(buffer.get(), filesize);
}

static SafeBimg ParseImage(const char* const bytes, const size_t filesize)
{
	// REQUIRED BY BIMG FILE DECODING
	static bx::DefaultAllocator texAllocator{};
	bx::Error error{};
	constexpr static bimg::TextureFormat::Enum format{bimg::TextureFormat::Enum::Count};
	bimg::ImageContainer* img = bimg::imageParse(&texAllocator, bytes, static_cast<uint32_t>(filesize)
		,format, &error);
	
	if (error.isOk())
		return SafeBimgInit(img);
	
	OutputDebug("%s::%d::bimg error: %s ", __func__, __LINE__, error.getMessage().getPtr());
	return SafeBimgInit();
}

// An RGBA8 image of given pixels in this Demaster's bimg allocator, owned like LoadImageFromFile's result (its deleter
// frees it through the allocator the container records): demaster_extension.h, createImageRgba8.
static bx::DefaultAllocator edenImageAllocator{};
SafeBimg CreateImageRgba8(const uint32_t width, const uint32_t height, const void* const rgba8)
{
	if (!width || !height || width > 0xFFFF || height > 0xFFFF || !rgba8)
		return SafeBimgInit();
	return SafeBimgInit(bimg::imageAlloc(&edenImageAllocator, bimg::TextureFormat::RGBA8, static_cast<uint16_t>(width),
		static_cast<uint16_t>(height), 0, 1, false, false, rgba8));
}

//the name of a game file: appends DDS checks if file exists and then checks for PNG. returns false if atleast one exists. true on failure.
bool DDSorPNG(char* buffer, const size_t inSize, const char* fmt, ...)
{
	const size_t size = inSize - 4U; //for extension
	va_list args;
	va_start(args, fmt);
	int argLength = vsnprintf(buffer, size, fmt, args);
	strcat(buffer, ".dds");
	va_end(args);
	if (!demaster::gameFiles.Exists(buffer))
	{
		va_start(args, fmt);
		vsnprintf(buffer, size, fmt, args);
		strcat(buffer, ".png");
		va_end(args);
		return !demaster::gameFiles.Exists(buffer); //if it exist, then it should return false on success, right?
	}
	return false;
}
void RenderTexture(const bimg::ImageContainer* img)
{
	RenderTexture(img, img->m_data, img->m_size);
}
void RenderTexture(const bimg::ImageContainer* img, const void* bytes, uint32_t bytesSize)
{
	const TextureFormatInfo& texInfo = s_textureFormat[img->m_format];
	if (isCompressed(img->m_format))
		RenderCompressedTexture(img, texInfo, bytes, bytesSize);
	else
		RenderUncompressedTexture(img, texInfo, bytes, bytesSize);
}

void RenderUncompressedTexture(const bimg::ImageContainer* img, const TextureFormatInfo& texInfo, const void* bytes, uint32_t bytesSize)
{
	CheckGlew();
	// Every level with its own size (upload_levels.h); the loop sent the size of level 0 for all of them.
	demaster::SendLevels(img->m_width, img->m_height, img->m_numMips,
		[img, bytes, bytesSize](uint32_t lod, const void*& data, uint32_t& size)
		{
			bimg::ImageMip mip{};
			if (!imageGetRawData(*img, 0, static_cast<uint8_t>(lod), bytes, bytesSize, mip))
				return false;
			data = mip.m_data;
			size = mip.m_size;
			return true;
		},
		[&texInfo](uint32_t lod, uint32_t width, uint32_t height, const void* data, uint32_t)
		{
			glTexImage2D(GL_TEXTURE_2D, static_cast<GLint>(lod), static_cast<GLint>(texInfo.m_internalFmt)
				, static_cast<GLsizei>(width), static_cast<GLsizei>(height), 0
				, texInfo.m_fmt, texInfo.m_type, data);
		});
}

void RenderCompressedTexture(const bimg::ImageContainer* img, const TextureFormatInfo& texInfo, const void* bytes, uint32_t bytesSize)
{
	if (!GLEW_ARB_texture_compression)
	{
		OutputDebug("Texture is compressed, but compression is not supported on your GPU. Skipping draw.");
		return;
	}
	// Every level with its own size (upload_levels.h); the loop sent the size of level 0 for all of them, and GL refused
	// every level past the first (its byte count is the level's, not level 0's).
	demaster::SendLevels(img->m_width, img->m_height, img->m_numMips,
		[img, bytes, bytesSize](uint32_t lod, const void*& data, uint32_t& size)
		{
			bimg::ImageMip mip{};
			if (!bimg::imageGetRawData(*img, 0, static_cast<uint8_t>(lod), bytes, bytesSize, mip))
				return false;
			data = mip.m_data;
			size = mip.m_size;
			return true;
		},
		[&texInfo](uint32_t lod, uint32_t width, uint32_t height, const void* data, uint32_t size)
		{
			glCompressedTexImage2D(GL_TEXTURE_2D, static_cast<GLint>(lod), texInfo.m_internalFmt,
			                       static_cast<GLsizei>(width), static_cast<GLsizei>(height), 0,
			                       static_cast<GLsizei>(size), data);
		});
}

// ============================================================
// A FILE READ ONLY TO BE SENT
// A field's background sends the same file several times in a row, once for each palette and for every page the engine has
// no palette of yet, and 30 to 45 files at a field's start. Each was read into new memory, copied into an image of new
// memory, sent and freed: 1.5 to 2.6 ms for a 1536x1536 BC7 on the game's thread. The file now stays in one buffer: the
// same file again is not read, another takes its place, and the levels of a DDS go from there (direct_image.h): 0.25 ms,
// and 0.4 more when it is read (measured, x86, RTX 5070 Ti, the files in the system's cache).
// The compressed images sent in the place of a hashed texture go the same way: a summon sends a dozen of them in one
// frame, some of them twice.
// ============================================================
// `onlyCompressed`: a file whose levels are not compressed, or do not go from its own bytes, is left to the caller.
static bool LoadAndRender(const char* const filename, const bool onlyCompressed)
{
	static std::mutex lock; // the engine sends textures from more than one thread
	static std::string held; // the file in `bytes`; empty: none
	static std::unique_ptr<char[]> bytes;
	static size_t room = 0, size = 0;
	const std::lock_guard guard(lock);
	CheckGlew();
	if (held != filename)
	{
		held.clear();
		if (!demaster::gameFiles.ReadInto(filename, bytes, room, size) || size > 0xFFFFFFFF)
		{
			OutputDebug("%s - File not read: %s\n", __func__, filename);
			return false;
		}
		held = filename;
	}
	OutputDebug("%s - File: %s\n", __func__, filename);
	bimg::ImageContainer image;
	if (demaster::DirectImage(bytes.get(), static_cast<uint32_t>(size), image))
	{
		if (onlyCompressed && !bimg::isCompressed(image.m_format))
			return false;
		RenderTexture(&image, bytes.get(), static_cast<uint32_t>(size));
		return true;
	}
	if (onlyCompressed)
		return false;
	const SafeBimg img = ParseImage(bytes.get(), size);
	if (img)
		RenderTexture(img.get());
	return img != nullptr;
}
bool LoadAndRenderTexture(const char* const filename) { return LoadAndRender(filename, false); }
bool LoadAndRenderCompressed(const char* const filename) { return LoadAndRender(filename, true); }

