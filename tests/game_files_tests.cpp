// ============================================================
// THE MODS MANIFEST AND THE GAME'S FILES BY NAME (mods_manifest.h, game_files.h)
// A game written here: two archives, two mods (one in a folder of accented letters and Japanese, with a path longer than
// 260 characters in it) and their manifest. Built and run by tools/run_tests.cmd (x86, no GL, no game).
// ============================================================
#include "../ff8_demaster/game_files.h"
#include "../ff8_demaster/mods_manifest.h"
#include "game_folder.h"

#include <windows.h>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <thread>

namespace
{
	using namespace game_folder;
	using demaster::GameFiles;
	using demaster::ModsManifest;
	using demaster::ReadModsManifest;

	int failures = 0;
	void Require(const bool value, const std::string& what)
	{
		if (value) return;
		std::printf("FAIL: %s\n", what.c_str());
		++failures;
	}

	std::string told;
	void Tell(const char* format, ...)
	{
		char line[512]{};
		va_list arguments;
		va_start(arguments, format);
		vsnprintf(line, sizeof(line), format, arguments);
		va_end(arguments);
		told += line;
	}

	void Manifests()
	{
		ModsManifest manifest;
		const std::string good = "\xEF\xBB\xBF" R"( { "made by" : {"a":[1,-2.5e3,true,null,"\"x"]}, "schema":1,
			"sources" : ["mods\\Tradu\u00e7\u00E3o", "mods/\ud83d\ude00/Sub"] ,
			"files":{"Textures/Cards\\A.PNG" : 1, "data\\field.fs":0} } )";
		Require(!ReadModsManifest(good, manifest), "a good manifest was refused");
		Require(manifest.sources.size() == 2 && manifest.sources[0] == "mods\\Tradu\xC3\xA7\xC3\xA3o"
		        && manifest.sources[1] == "mods/\xF0\x9F\x98\x80/Sub", "the sources were not read as written");
		Require(manifest.files.size() == 2 && manifest.files[0].name == "textures\\cards\\a.png" && manifest.files[0].source == 1
		        && manifest.files[1].name == "data\\field.fs" && manifest.files[1].source == 0, "the files were not read by their keys");
		Require(!ReadModsManifest(R"({"schema":1,"sources":[],"files":{}})", manifest) && manifest.files.empty(), "a manifest without mods was refused");

		for (const char* const bad : {
			"", "{", "[]", "null",
			R"({"schema":1,"sources":["m"],"files":{"a":0})", // cut
			R"({"schema":1,"sources":["m"],"files":{"a":0}} x)", // more after the end
			R"({"schema":1,"sources":["m"],"files":{"a":0,}})",
			R"({"schema":2,"sources":["m"],"files":{"a":0}})", // a schema of the future
			R"({"sources":["m"],"files":{"a":0}})", R"({"schema":1,"files":{}})", R"({"schema":1,"sources":["m"]})",
			R"({"schema":1,"sources":["m"],"files":{"a":1}})", // a source that is not there
			R"({"schema":1,"sources":["m"],"files":{"a":-1}})", R"({"schema":1,"sources":["m"],"files":{"a":0.5}})",
			R"({"schema":1,"sources":["m"],"files":{"a":4294967296}})",
			R"({"schema":1,"sources":["C:\\mods"],"files":{}})", R"({"schema":1,"sources":["\\\\server\\mods"],"files":{}})",
			R"({"schema":1,"sources":["mods\\..\\.."],"files":{}})", R"({"schema":1,"sources":[""],"files":{}})",
			R"({"schema":1,"sources":["m"],"files":{"..\\FFVIII.exe":0}})", R"({"schema":1,"sources":["m"],"files":{"/a":0}})",
			R"({"schema":1,"sources":["m\ud83d"],"files":{}})", R"({"schema":1,"sources":["m\x"],"files":{}})"})
			Require(ReadModsManifest(bad, manifest) && manifest.files.empty() && manifest.sources.empty(), std::string("accepted: ") + bad);
		Require(ReadModsManifest("{\"x\":" + std::string(100000, '['), manifest) != nullptr, "endless nesting was accepted");
	}

	bool Is(const GameFiles& files, const std::string& name, const Bytes& bytes)
	{
		std::unique_ptr<char[]> read;
		size_t size = 0;
		return files.Read(name, read, size) && size == bytes.size() && std::memcmp(read.get(), bytes.data(), size) == 0;
	}

	void Files(const std::filesystem::path& root)
	{
		const auto game = root / "game";
		const Bytes original = Pattern(5000, 1), card = Pattern(700, 2), movie = Pattern(9000, 3), field = Pattern(300, 4), last = Pattern(40, 5);
		const Bytes modCard = Pattern(1500, 6), modNew = Pattern(123, 7), modDeep = Pattern(321, 8), winner = Pattern(77, 9);
		WriteArchive(game / "main.zzz", {{"textures\\Cards\\cards_01.png", card}, {"data\\original.bin", original}, {"data\\field.fs", field}, {"z.bin", last}});
		WriteArchive(game / "other.zzz", {{"data\\movies\\disc00_00h.avi", movie}, {"z.bin", original}});
		const auto accented = game / "mods" / L"A\u00e7\u00e3o \u65e5\u672c";
		WriteFile(accented / "textures" / "cards" / "CARDS_01.png", modCard);
		WriteFile(accented / "textures" / "cards" / "new.dds", modNew);
		WriteFile(accented / "textures" / "cards" / "deeper" / "x.png", modNew);
		WriteFile(accented / "both.bin", modNew);
		WriteFile(game / "mods" / "B" / "both.bin", winner);
		std::filesystem::create_directories(accented / "data" / "field.fs"); // a folder is no file
		std::string deep = "deep";
		while (deep.size() < 300) deep += "\\a folder of thirty characters_";
		{
			const std::wstring folder = L"\\\\?\\" + accented.wstring() + L"\\" + std::wstring(deep.begin(), deep.end());
			std::filesystem::create_directories(folder);
			WriteFile(folder + L"\\deep.bin", modDeep);
		}
		std::string deepName = deep + "\\deep.bin", deepJson;
		for (const char c : deepName) deepJson += c == '\\' ? std::string("\\\\") : std::string(1, c);
		const std::string manifest = "{\"schema\":1,\"sources\":[\"mods/A\xC3\xA7\xC3\xA3o \xE6\x97\xA5\xE6\x9C\xAC\",\"mods\\\\B\"],\"files\":{"
			"\"textures/cards/cards_01.png\":0,\"Textures\\\\cards\\\\new.dds\":0,\"textures/cards/gone.png\":0,\"textures/cards/deeper/x.png\":0,"
			"\"both.bin\":0,\"BOTH.bin\":1,\"data/field.fs\":0,\"" + deepJson + "\":0}}";
		WriteText(game / "mods" / "mods_manifest.json", manifest);

		GameFiles files;
		Require(!files.Exists("data\\original.bin"), "a file was there before any list was read");
		files.Load(game.wstring(), &Tell);
		Require(files.ManifestFiles() == 7, "the manifest gives " + std::to_string(files.ManifestFiles()) + " files, not 7: " + told);

		// ---- who has each file ----
		Require(Is(files, "data/ORIGINAL.bin", original), "a file only the archive has");
		Require(Is(files, "data\\movies\\disc00_00h.avi", movie), "a file of the second archive");
		Require(Is(files, "z.bin", last), "a name in both archives is the first one's");
		Require(Is(files, "textures\\CARDS\\cards_01.png", modCard), "the mod's file in place of the archive's");
		Require(Is(files, "textures\\cards\\new.dds", modNew), "a file only a mod has");
		Require(Is(files, "both.bin", winner), "a name given twice is the last one's");
		Require(Is(files, deepName, modDeep), "a path longer than 260 characters");
		Require(Is(files, "data\\field.fs", field), "a folder of that name in the mod leaves the archive's");
		std::unique_ptr<char[]> bytes;
		size_t size = 1;
		Require(!files.Exists("textures\\cards\\gone.png") && !files.Read("textures\\cards\\gone.png", bytes, size) && !bytes && !size,
		        "a mod's file that is not there was found");
		Require(!files.Exists("textures\\cards") && !files.Exists("") && !files.Exists(std::string(5000, 'a')), "a folder, nothing or an endless name was a file");

		// ---- where it is ----
		GameFiles::Source source;
		Require(files.Find("data\\original.bin", source) && source.archive && source.original && source.bytes == original.size() && source.offset
		        && source.path == (game / "main.zzz").wstring(), "the place of an archive's file");
		Require(files.Find("textures\\cards\\new.dds", source) && !source.archive && !source.original && source.bytes == modNew.size() && !source.offset
		        && std::filesystem::equivalent(source.path, accented / "textures" / "cards" / "new.dds"), "the place of a mod's file");
		Require(files.Find("textures\\cards\\cards_01.png", source) && !source.archive && source.original, "a mod's file with an original behind it");
		std::wstring path;
		uint64_t length = 0;
		Require(!files.FindMod("data\\original.bin", path, length) && files.FindMod("both.bin", path, length) && length == winner.size(), "only the mods' files");
		char start[24]{};
		Require(files.ReadStart("data\\original.bin", start, sizeof(start)) == 24 && !std::memcmp(start, original.data(), 24), "the first bytes of an archive's file");
		WriteFile(accented / "textures" / "cards" / "new.dds", Pattern(10, 11));
		Require(files.ReadStart("textures\\cards\\new.dds", start, sizeof(start)) == 10 && !std::memcmp(start, Pattern(10, 11).data(), 10),
		        "a file shorter than what was asked, changed since the game started");

		// ---- a folder's files ----
		std::string listed;
		const size_t count = files.List("Textures/Cards", [&](const char* name) { listed += std::string(name) + "|"; });
		Require(count == 3 && listed == "textures\\cards\\cards_01.png|textures\\cards\\gone.png|textures\\cards\\new.dds|", "the files of a folder: " + listed);
		Require(files.List("textures\\card", nullptr) == 0 && files.List("data\\", nullptr) == 2, "a folder is its whole name");

		// ---- a mod's file that goes away while the game runs: the archive's again ----
		std::filesystem::remove(accented / "textures" / "cards" / "CARDS_01.png");
		Require(Is(files, "textures\\cards\\cards_01.png", card) && files.Find("textures\\cards\\cards_01.png", source) && source.archive
		        && files.ReadStart("textures\\cards\\cards_01.png", start, sizeof(start)) == 24 && !std::memcmp(start, card.data(), 24),
		        "a mod's file removed after it was found leaves the archive's");

		// ---- any thread may ask ----
		{
			GameFiles fresh;
			fresh.Load(game.wstring(), &Quiet);
			std::vector<std::thread> threads;
			volatile long wrong = 0;
			for (int thread = 0; thread < 8; ++thread)
				threads.emplace_back([&]
				{
					for (int turn = 0; turn < 200; ++turn)
						if (!Is(fresh, "both.bin", winner) || !Is(fresh, "data\\original.bin", original) || fresh.Exists("textures\\cards\\gone.png"))
							InterlockedIncrement(&wrong);
				});
			for (auto& thread : threads) thread.join();
			Require(!wrong, "threads asking together got wrong answers");
		}

		// ---- what is missing or wrong is told, and the rest stands ----
		told.clear();
		WriteText(game / "mods" / "mods_manifest.json", manifest.substr(0, manifest.size() - 1));
		files.Load(game.wstring(), &Tell);
		Require(!files.ManifestFiles() && Is(files, "textures\\cards\\cards_01.png", card) && !files.Exists("both.bin") && told.find("refused") != std::string::npos,
		        "a cut manifest: the game's own files, and the log says so");
		told.clear();
		WriteText(game / "mods" / "mods_manifest.json", "{\"schema\":1,\"sources\":[\"mods/\xE7\"],\"files\":{}}");
		files.Load(game.wstring(), &Tell);
		Require(told.find("UTF-8") != std::string::npos, "a manifest that is not UTF-8 was not refused");
		std::filesystem::remove(game / "mods" / "mods_manifest.json");
		WriteText(game / "other.zzz", std::string("\x05\0\0\0\x09\0\0\0xyz", 11)); // an index that ends inside a name
		told.clear();
		files.Load(game.wstring(), &Tell);
		Require(!files.ManifestFiles() && Is(files, "z.bin", last) && !files.Exists("data\\movies\\disc00_00h.avi")
		        && told.find("other.zzz") != std::string::npos && told.find("missing or empty") != std::string::npos, "no manifest and a broken archive: " + told);
	}
}

int main(const int count, char** const arguments)
{
	if (count != 2)
	{
		std::printf("usage: game_files_tests <scratch folder>\n");
		return 2;
	}
	const auto root = std::filesystem::absolute(arguments[1]) / std::to_string(GetCurrentProcessId());
	Manifests();
	Files(root);
	std::error_code ignored;
	std::filesystem::remove_all(L"\\\\?\\" + root.wstring(), ignored);
	if (failures) return 1;
	std::printf("Game files: the mods manifest, mods over archives, places, folders, threads and what is missing passed\n");
	return 0;
}
