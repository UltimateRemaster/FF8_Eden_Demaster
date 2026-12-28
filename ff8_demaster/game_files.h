#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

// ============================================================
// EVERY FILE OF THE GAME BY ITS NAME, WHEREVER IT IS
// The mod's file the manifest gives for that name (mods_manifest.h); without one, the game's own, inside main.zzz or
// other.zzz, read there. Nothing is extracted and no folder is searched: a name is looked up in a list read once, when the
// game starts, and never changed after that, so any thread may ask.
//
// A name is the game's ("textures\battle.fs\hd_new\c0m001_0.png"), in any case, with either slash.
//
// A mod's file is looked for on disk the first time its name is asked for. One that is not there any more (a mod's folder
// emptied by hand) counts as not in the manifest: the game's own file stands again.
//
// The archives' format: u32 count; per entry u32 name length, name, u64 start, u32 size; the entries are not compressed.
// ============================================================
namespace demaster
{
	class GameFiles
	{
	public:
		// Where a file's bytes are: the whole of `path`, or `bytes` of it from `offset` when it is an archive.
		struct Source
		{
			std::wstring path;
			uint64_t offset = 0;
			uint64_t bytes = 0;
			bool archive = false;
			bool original = false; // an archive has a file of this name, whichever one answers
		};
		using Log = void (*)(const char* format, ...);

		// Reads main.zzz, other.zzz and mods\mods_manifest.json of the game's folder. An archive or a manifest that is missing
		// or wrong is told to `log` and gives no file.
		void Load(const std::wstring& gameFolder, Log log);

		[[nodiscard]] bool Exists(std::string_view name) const;
		// False when nobody has the file.
		bool Find(std::string_view name, Source& source) const;
		// Only the mod's file: false also for a name only the archives have.
		bool FindMod(std::string_view name, std::wstring& path, uint64_t& bytes) const;
		// The whole file in one read. False, and nothing in `bytes`, when it is missing, empty or cannot be read whole.
		bool Read(std::string_view name, std::unique_ptr<char[]>& bytes, size_t& size) const;
		// The same into `bytes`, which has room for `room` and is replaced when that is not enough (ReadFileRangeInto).
		bool ReadInto(std::string_view name, std::unique_ptr<char[]>& bytes, size_t& room, size_t& size) const;
		// Its first bytes, up to `count`; how many there were.
		size_t ReadStart(std::string_view name, void* bytes, size_t count) const;
		// The names of the files right inside a folder ("textures\cards"), lower case, in order; how many. As the lists give
		// them: a mod's file is not looked for on disk here (a folder has thousands), so one that is gone is still named.
		size_t List(std::string_view folder, const std::function<void(const char* name)>& each) const;

		[[nodiscard]] uint32_t ManifestFiles() const { return manifestFiles; }

	private:
		struct Entry
		{
			uint32_t name = 0; // in `names`, with its terminator
			uint32_t length = 0;
			uint64_t offset = 0;
			uint32_t bytes = 0;
			int16_t archive = -1; // in `archives`; -1: no archive has it
			int16_t source = -1;  // in `sources`; -1: no mod has it
			mutable volatile long present = 0; // the mod's file on disk: 0 not looked for yet, 1 there, 2 not
		};

		[[nodiscard]] std::string_view Name(const Entry& entry) const { return {names.data() + entry.name, entry.length}; }
		[[nodiscard]] const Entry* Look(std::string_view name) const;
		[[nodiscard]] std::wstring ModPath(const Entry& entry) const;
		[[nodiscard]] bool ModPresent(const Entry& entry) const;
		bool ReadIndex(const std::wstring& path, int16_t archive);
		void ReadManifest(const std::wstring& gameFolder, Log log);
		void Sort();

		std::string names;
		std::vector<Entry> entries; // by name
		std::vector<std::wstring> archives, sources;
		uint32_t manifestFiles = 0;
	};

	// The game's, loaded by DllMain.
	inline GameFiles gameFiles;
}
