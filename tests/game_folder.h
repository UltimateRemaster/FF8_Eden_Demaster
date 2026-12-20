#pragma once
// ============================================================
// A GAME'S FOLDER FOR THE TESTS: ITS ARCHIVES, ITS MODS AND THEIR MANIFEST, WRITTEN WHERE A TEST ASKS
// ============================================================
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace game_folder
{
	using Bytes = std::vector<uint8_t>;

	// Bytes that differ from place to place and from seed to seed.
	inline Bytes Pattern(const size_t count, const uint32_t seed)
	{
		Bytes bytes(count);
		uint32_t state = seed;
		for (auto& byte : bytes)
		{
			state = state * 1664525u + 1013904223u;
			byte = static_cast<uint8_t>(state >> 24);
		}
		return bytes;
	}

	struct Entry
	{
		std::string name;
		Bytes bytes;
	};

	inline void WriteFile(const std::filesystem::path& path, const Bytes& bytes)
	{
		std::filesystem::create_directories(path.parent_path());
		std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
	}
	inline void WriteText(const std::filesystem::path& path, const std::string& text) { WriteFile(path, Bytes(text.begin(), text.end())); }

	// The archives' format (game_files.h): u32 count; per entry u32 name length, name, u64 start, u32 size; the bytes.
	inline void WriteArchive(const std::filesystem::path& path, const std::vector<Entry>& entries)
	{
		Bytes out;
		const auto put = [&](const void* data, const size_t count)
		{
			const auto* from = static_cast<const uint8_t*>(data);
			out.insert(out.end(), from, from + count);
		};
		uint64_t start = 4;
		for (const auto& entry : entries) start += 4 + entry.name.size() + 8 + 4;
		const auto count = static_cast<uint32_t>(entries.size());
		put(&count, 4);
		for (const auto& entry : entries)
		{
			const auto length = static_cast<uint32_t>(entry.name.size()), size = static_cast<uint32_t>(entry.bytes.size());
			put(&length, 4);
			put(entry.name.data(), length);
			put(&start, 8);
			put(&size, 4);
			start += size;
		}
		for (const auto& entry : entries) put(entry.bytes.data(), entry.bytes.size());
		WriteFile(path, out);
	}

	inline void Quiet(const char*, ...) {}
}
