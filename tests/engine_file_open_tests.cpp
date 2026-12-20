// ============================================================
// MODS' FILES AND ARCHIVE ENTRIES OPEN SIDE BY SIDE, IN THE ENGINE'S OWN ROUTINES (engine_file_open.h, game_files.h)
// The game's DLL is mapped with DONT_RESOLVE_DLL_REFERENCES (no DllMain, no game), its C runtime imports are filled in,
// and its archive, open, read, seek and size routines run on a small game written here: an archive, and a mod with a file of
// another size for one of its entries, in a folder whose name no code page holds whole. Every byte read is compared with
// the file it must come from.
// usage: engine_file_open_tests <FFVIII_EFIGS.dll | FFVIII_JP.dll> <scratch folder>
// Built for one engine at a time, as the Demaster is (JAPANESE_PATCH); run by tools/run_tests.cmd when the game is found.
// ============================================================
#include "../ff8_demaster/engine_file_open.h"
#include "../ff8_demaster/game_files.h"
#include "../ff8_demaster/mymemory.h"
#include "game_folder.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace
{
	int failures = 0;

	void Require(const bool value, const std::string& what)
	{
		if (value) return;
		std::printf("FAIL: %s\n", what.c_str());
		++failures;
	}

	using game_folder::Bytes;
	using game_folder::Entry;
	using game_folder::Pattern;

	// The engine's imports from the C and C++ runtimes it ships with: all these routines use.
	bool ResolveRuntime(const HMODULE engine, const std::filesystem::path& folder)
	{
		auto* const base = reinterpret_cast<uint8_t*>(engine);
		const auto* const nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
		const auto& directory = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
		unsigned resolved = 0;
		for (auto* import = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + directory.VirtualAddress); import->Name; ++import)
		{
			const std::string name = reinterpret_cast<const char*>(base + import->Name);
			if (_strnicmp(name.c_str(), "msvc", 4) != 0) continue;
			const HMODULE runtime = LoadLibraryExA((folder / name).string().c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
			if (!runtime) return false;
			const auto* names = reinterpret_cast<const IMAGE_THUNK_DATA32*>(base + import->OriginalFirstThunk);
			auto* slots = reinterpret_cast<IMAGE_THUNK_DATA32*>(base + import->FirstThunk);
			for (; names->u1.AddressOfData; ++names, ++slots)
			{
				const char* const symbol = IMAGE_SNAP_BY_ORDINAL32(names->u1.Ordinal)
					? MAKEINTRESOURCEA(IMAGE_ORDINAL32(names->u1.Ordinal))
					: reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData)->Name;
				const FARPROC address = GetProcAddress(runtime, symbol);
				DWORD previous = 0;
				if (!address || !VirtualProtect(slots, sizeof(*slots), PAGE_READWRITE, &previous)) return false;
				slots->u1.Function = reinterpret_cast<DWORD>(address);
				++resolved;
			}
		}
		return resolved != 0;
	}

	// The engine's file object, by its virtual table.
	struct EngineFile
	{
		using Delete = void* (__thiscall*)(void*, uint8_t);
		using Read = uint32_t (__thiscall*)(void*, void*, uint32_t);
		using Seek = uint64_t (__thiscall*)(void*, int, uint64_t);
		using CheckPosition = void (__thiscall*)(void*);
		using Size = uint32_t (__thiscall*)(void*);

		void* object = nullptr;

		template <class Function> [[nodiscard]] Function At(const unsigned slot) const
		{
			return reinterpret_cast<Function>((*static_cast<void***>(object))[slot]);
		}
		[[nodiscard]] uint32_t Length() const { return At<Size>(5)(object); }
		[[nodiscard]] Bytes Take(const uint32_t count) const
		{
			Bytes bytes(count);
			bytes.resize(At<Read>(1)(object, bytes.data(), count));
			return bytes;
		}
		uint64_t Go(const int origin, const int64_t offset) const { return At<Seek>(3)(object, origin, static_cast<uint64_t>(offset)); }
		// The engine's own check: it ends the process when the FILE* is not where the object says it is.
		void Check() const { At<CheckPosition>(4)(object); }
		void Close()
		{
			if (object) At<Delete>(0)(object, 1);
			object = nullptr;
		}
	};

	bool Same(const Bytes& read, const Bytes& whole, const size_t from, const size_t count)
	{
		return from + count <= whole.size() && read.size() == count && std::memcmp(read.data(), whole.data() + from, count) == 0;
	}

	demaster::GameFiles files;

	// As iopatch.cpp asks.
	const wchar_t* __cdecl FindMod(const char* const name, uint64_t& size)
	{
		static std::wstring path;
		return files.FindMod(name, path, size) ? path.c_str() : nullptr;
	}
}

int main(const int count, char** const arguments)
{
	if (count != 3)
	{
		std::printf("usage: engine_file_open_tests <engine DLL> <scratch folder>\n");
		return 2;
	}
	const auto library = std::filesystem::absolute(arguments[1]);
	const auto scratch = std::filesystem::absolute(arguments[2]);
	const HMODULE module = LoadLibraryExA(library.string().c_str(), nullptr, DONT_RESOLVE_DLL_REFERENCES);
	if (!module || !ResolveRuntime(module, library.parent_path()))
	{
		std::printf("FAIL: the engine could not be mapped (%lu)\n", GetLastError());
		return 1;
	}
	const auto engine = reinterpret_cast<uintptr_t>(module);

	// `packed` stands in the archive only, `replaced` in both, `added` as a loose file only (between the other names).
	const std::vector<Entry> entries{
		{"data\\a_first.bin", Pattern(1111, 1)},
		{"data\\m_packed.bin", Pattern(5000, 2)},
		{"data\\r_replaced.bin", Pattern(700, 3)},
		{"textures\\z_last.bin", Pattern(900, 4)},
	};
	const Bytes& packed = entries[1].bytes;
	const Bytes loose = Pattern(3000, 5), added = Pattern(1234, 6);
	std::error_code ignored;
	std::filesystem::remove_all(scratch, ignored);
	game_folder::WriteArchive(scratch / "main.zzz", entries);
	const auto mod = scratch / "mods" / L"Tradu\u00e7\u00e3o \u65e5\u672c";
	game_folder::WriteFile(mod / "data" / "r_replaced.bin", loose);
	game_folder::WriteFile(mod / "data" / "n_added.bin", added);
	std::filesystem::create_directories(mod / "data" / "a_first.bin"); // a folder is no file
	game_folder::WriteText(scratch / "mods" / "mods_manifest.json", R"({"schema":1,"sources":["mods\\Tradu\u00e7\u00e3o \u65e5\u672c"],"files":{)"
		R"("data\\r_replaced.bin":0,"Data/N_added.bin":0,"data\\a_first.bin":0,"data\\n_gone.bin":0,"textures\\z_last.bin":0}})");
	std::filesystem::current_path(scratch);
	files.Load(scratch.wstring(), &game_folder::Quiet);
	Require(files.ManifestFiles() == 5, "the test's own manifest was not read");

	const auto site = [&](const ADDRESS_NAME name) { return engine + PATCHADDRESS.at(name)[FORCEGAME]; };
	const uintptr_t openRoutine = site(IOFUNC1) - 0x6C, archiveConstructor = openRoutine - 0x420;
	{
		namespace bridges = demaster::engine_file_open;
		bridges::Sites sites{site(IOFUNC1), site(IOFUNC6), site(IOFUNC2), site(IOFUNC3)};
		// Bytes that are not the engine's: nothing is touched.
		bridges::Sites wrong = sites;
		wrong.seek += 1;
		Require(!bridges::Install(wrong, &FindMod), "installed over bytes that are not the engine's");
		Require(*reinterpret_cast<const uint8_t*>(sites.name) == 0x51, "a refused installation changed the engine");
		Require(bridges::Install(sites, &FindMod), "the engine's bytes were refused");
		Require(!bridges::Install(sites, &FindMod), "installed twice");
	}

	using Construct = void* (__thiscall*)(void*, const char*);
	using Open = void* (__thiscall*)(void*, const char*);
	alignas(8) uint8_t archive[0x80]{};
	reinterpret_cast<Construct>(archiveConstructor)(archive, "main.zzz");
	const auto open = [&](const char* name) { return EngineFile{reinterpret_cast<Open>(openRoutine)(archive, name)}; };

	// ---- each kind by itself, with the names as the engine passes them (any case, either slash) ----
	{
		EngineFile file = open("DATA/M_Packed.bin");
		Require(file.object && file.Length() == packed.size(), "packed: size");
		Require(Same(file.Take(64), packed, 0, 64), "packed: first bytes");
		Require(file.Go(0, 4000) == 4000 && Same(file.Take(100), packed, 4000, 100), "packed: seek from the start");
		Require(Same(file.Take(5000), packed, 4100, 900), "packed: reading stops at the entry's end");
		file.Close();
	}
	{
		EngineFile file = open("data\\r_replaced.bin");
		Require(file.object && file.Length() == loose.size(), "loose: its own size, not the entry's");
		Require(Same(file.Take(static_cast<uint32_t>(loose.size())), loose, 0, loose.size()), "loose: the whole file");
		Require(file.Go(0, 2900) == 2900 && Same(file.Take(50), loose, 2900, 50), "loose: seek from the start");
		Require(file.Go(0, 10) == 10 && file.Go(1, 90) == 100 && Same(file.Take(50), loose, 100, 50), "loose: seek from here");
		file.Close();
	}
	{
		EngineFile file = open("data\\n_added.bin");
		Require(file.object && file.Length() == added.size() && Same(file.Take(1234), added, 0, 1234), "a loose file the archive does not have");
		file.Close();
		Require(!open("data\\n_missing.bin").object, "a name nobody has gives no file");
		file = open("data\\a_first.bin");
		Require(file.object && file.Length() == 1111 && Same(file.Take(1111), entries[0].bytes, 0, 1111), "a folder of that name leaves the entry");
		file.Close();
		file = open("textures\\z_last.bin");
		Require(file.object && file.Length() == 900 && Same(file.Take(900), entries[3].bytes, 0, 900), "a mod's file that is gone leaves the entry");
		file.Close();
		Require(!open("data\\n_gone.bin").object, "a mod's file that is gone, and no entry, gives no file");
	}

	// ---- both kinds open at once, in either order: each keeps its own place ----
	for (const bool looseFirst : {true, false})
	{
		const std::string order = looseFirst ? " (loose opened first)" : " (archive opened first)";
		EngineFile a = open(looseFirst ? "data\\r_replaced.bin" : "data\\m_packed.bin");
		EngineFile b = open(looseFirst ? "data\\m_packed.bin" : "data\\r_replaced.bin");
		EngineFile& one = looseFirst ? a : b;
		EngineFile& entry = looseFirst ? b : a;
		Require(one.Go(0, 1500) == 1500 && Same(one.Take(200), loose, 1500, 200), "side by side: the loose file after a seek" + order);
		Require(entry.Go(0, 2500) == 2500 && Same(entry.Take(200), packed, 2500, 200), "side by side: the entry after a seek" + order);
		Require(Same(one.Take(100), loose, 1700, 100), "side by side: the loose file goes on" + order);
		Require(Same(entry.Take(100), packed, 2700, 100), "side by side: the entry goes on" + order);
		Require(entry.Go(2, -40) == packed.size() - 40 && Same(entry.Take(40), packed, packed.size() - 40, 40),
		        "side by side: the entry from its end" + order);
		Require(one.Go(2, -40) == loose.size() - 40 && Same(one.Take(40), loose, loose.size() - 40, 40),
		        "side by side: the loose file from its end" + order);
		if (!failures)
		{
			entry.Check();
			one.Check();
		}
		a.Close();
		b.Close();
	}

	std::printf("%s: %s\n", library.filename().string().c_str(), failures ? "FAILED" : "engine file open tests passed");
	return failures ? 1 : 0;
}
