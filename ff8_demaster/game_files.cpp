#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "game_files.h"

#include <windows.h>
#include <algorithm>
#include <cstring>
#include <new>

#include "file_read.h"
#include "mods_manifest.h"

namespace demaster
{
	namespace
	{
		constexpr size_t longestName = 1024;

		std::wstring Wide(const std::string_view text)
		{
			if (text.empty())
				return {};
			const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0);
			std::wstring wide(static_cast<size_t>(length), L'\0');
			if (length)
				MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), wide.data(), length);
			return wide;
		}

		// Windows takes a longer path than this only with the prefix, which turns its own clean-up of a path off: the parts
		// joined here are clean already.
		std::wstring Openable(std::wstring path)
		{
			if (path.size() < MAX_PATH || path.compare(0, 4, L"\\\\?\\") == 0)
				return path;
			return L"\\\\?\\" + path;
		}

		// A file read forward in large pieces.
		class ForwardReader
		{
		public:
			explicit ForwardReader(const std::wstring& path) : file(OpenToRead(path.c_str())) {}
			~ForwardReader() { if (file != INVALID_HANDLE_VALUE) CloseHandle(file); }
			ForwardReader(const ForwardReader&) = delete;
			ForwardReader& operator=(const ForwardReader&) = delete;

			bool Read(void* const into, size_t count)
			{
				auto* out = static_cast<char*>(into);
				while (count)
				{
					if (at == have)
					{
						DWORD got = 0;
						if (file == INVALID_HANDLE_VALUE || !ReadFile(file, piece.data(), static_cast<DWORD>(piece.size()), &got, nullptr) || !got)
							return false;
						at = 0;
						have = got;
					}
					const size_t take = std::min(count, have - at);
					std::memcpy(out, piece.data() + at, take);
					at += take;
					out += take;
					count -= take;
				}
				return true;
			}

		private:
			HANDLE file;
			std::vector<char> piece = std::vector<char>(256 * 1024);
			size_t at = 0, have = 0;
		};
	}

	bool GameFiles::ReadIndex(const std::wstring& path, const int16_t archive)
	{
		ForwardReader reader(path);
		uint32_t count = 0;
		if (!reader.Read(&count, 4) || count > 1000000)
			return false;
		const size_t namesBefore = names.size(), entriesBefore = entries.size();
		for (uint32_t index = 0; index < count; ++index)
		{
			uint32_t length = 0;
			Entry entry;
			entry.name = static_cast<uint32_t>(names.size());
			entry.archive = archive;
			bool read = reader.Read(&length, 4) && length <= longestName;
			if (read)
			{
				names.resize(names.size() + length + 1);
				read = reader.Read(names.data() + entry.name, length) && reader.Read(&entry.offset, 8) && reader.Read(&entry.bytes, 4);
			}
			if (!read)
			{
				names.resize(namesBefore);
				entries.resize(entriesBefore);
				return false;
			}
			entry.length = length;
			for (uint32_t character = 0; character < length; ++character)
				names[entry.name + character] = NameCharacter(names[entry.name + character]);
			entries.push_back(entry);
		}
		return true;
	}

	void GameFiles::ReadManifest(const std::wstring& gameFolder, const Log log)
	{
		const std::wstring path = gameFolder + L"\\mods\\mods_manifest.json";
		std::unique_ptr<char[]> text;
		size_t size = 0;
		if (!ReadFileRange(path.c_str(), 0, wholeFile, text, size))
		{
			log("Mods manifest: mods\\mods_manifest.json is missing or empty; the game's own files only\n");
			return;
		}
		if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.get(), static_cast<int>(size), nullptr, 0))
		{
			log("Mods manifest: refused, not UTF-8; the game's own files only\n");
			return;
		}
		ModsManifest manifest;
		size_t where = 0;
		if (const char* const wrong = ReadModsManifest({text.get(), size}, manifest, &where))
		{
			log("Mods manifest: refused, %s (byte %u); the game's own files only\n", wrong, static_cast<unsigned>(where));
			return;
		}
		for (const auto& source : manifest.sources)
		{
			std::string clean = source;
			std::replace(clean.begin(), clean.end(), '/', '\\');
			sources.push_back(gameFolder + L"\\" + Wide(clean));
		}
		for (const auto& file : manifest.files)
		{
			if (file.name.size() > longestName || file.source > INT16_MAX)
				continue;
			Entry entry;
			entry.name = static_cast<uint32_t>(names.size());
			entry.length = static_cast<uint32_t>(file.name.size());
			entry.source = static_cast<int16_t>(file.source);
			names.append(file.name.c_str(), file.name.size() + 1);
			entries.push_back(entry);
		}
		log("Mods manifest: %u files of %u sources\n", static_cast<unsigned>(manifest.files.size()), static_cast<unsigned>(sources.size()));
	}

	// One entry a name. They were added archives first, manifest last: for a name more than one has, the first archive's
	// place and the last mod's source.
	void GameFiles::Sort()
	{
		std::stable_sort(entries.begin(), entries.end(), [this](const Entry& a, const Entry& b) { return Name(a) < Name(b); });
		size_t kept = 0;
		manifestFiles = 0;
		for (size_t index = 0; index < entries.size(); ++index)
		{
			if (kept && Name(entries[kept - 1]) == Name(entries[index]))
			{
				auto& entry = entries[kept - 1];
				if (entries[index].source >= 0)
				{
					if (entry.source < 0)
						++manifestFiles;
					entry.source = entries[index].source;
				}
				else if (entry.archive < 0)
				{
					entry.archive = entries[index].archive;
					entry.offset = entries[index].offset;
					entry.bytes = entries[index].bytes;
				}
				continue;
			}
			if (entries[index].source >= 0)
				++manifestFiles;
			entries[kept++] = entries[index];
		}
		entries.resize(kept);
		entries.shrink_to_fit();
		names.shrink_to_fit();
	}

	void GameFiles::Load(const std::wstring& gameFolder, const Log log)
	{
		*this = GameFiles{};
		for (const wchar_t* const name : {L"main.zzz", L"other.zzz"})
		{
			archives.push_back(gameFolder + L"\\" + name);
			if (!ReadIndex(archives.back(), static_cast<int16_t>(archives.size() - 1)))
				log("Game files: %ls is missing or is not an archive of the game\n", name);
		}
		ReadManifest(gameFolder, log);
		Sort();
	}

	const GameFiles::Entry* GameFiles::Look(const std::string_view name) const
	{
		char key[longestName];
		if (name.size() > sizeof(key))
			return nullptr;
		for (size_t index = 0; index < name.size(); ++index)
			key[index] = NameCharacter(name[index]);
		const std::string_view asked(key, name.size());
		const auto found = std::lower_bound(entries.begin(), entries.end(), asked,
			[this](const Entry& entry, const std::string_view value) { return Name(entry) < value; });
		return found != entries.end() && Name(*found) == asked ? &*found : nullptr;
	}

	std::wstring GameFiles::ModPath(const Entry& entry) const
	{
		return Openable(sources[static_cast<size_t>(entry.source)] + L"\\" + Wide(Name(entry)));
	}

	bool GameFiles::ModPresent(const Entry& entry) const
	{
		if (entry.source < 0)
			return false;
		uint64_t bytes = 0;
		if (!entry.present)
			InterlockedExchange(&entry.present, FileSize(ModPath(entry).c_str(), bytes) ? 1 : 2); // two threads at once find the same
		return entry.present == 1;
	}

	bool GameFiles::Exists(const std::string_view name) const
	{
		const Entry* const entry = Look(name);
		return entry && (entry->archive >= 0 || ModPresent(*entry));
	}

	bool GameFiles::FindMod(const std::string_view name, std::wstring& path, uint64_t& bytes) const
	{
		const Entry* const entry = Look(name);
		if (!entry || entry->source < 0 || entry->present == 2)
			return false;
		path = ModPath(*entry);
		const bool there = FileSize(path.c_str(), bytes);
		if (!entry->present)
			InterlockedExchange(&entry->present, there ? 1 : 2);
		return there;
	}

	bool GameFiles::Find(const std::string_view name, Source& source) const
	{
		source = {};
		const Entry* const entry = Look(name);
		source.original = entry && entry->archive >= 0;
		if (FindMod(name, source.path, source.bytes))
			return true;
		if (!source.original)
			return false;
		source.path = Openable(archives[static_cast<size_t>(entry->archive)]);
		source.offset = entry->offset;
		source.bytes = entry->bytes;
		source.archive = true;
		return true;
	}

	bool GameFiles::ReadInto(const std::string_view name, std::unique_ptr<char[]>& bytes, size_t& room, size_t& size) const
	{
		size = 0;
		const Entry* const entry = Look(name);
		if (!entry)
			return false;
		if (ModPresent(*entry) && ReadFileRangeInto(ModPath(*entry).c_str(), 0, wholeFile, bytes, room, size))
			return true;
		return entry->archive >= 0
			&& ReadFileRangeInto(Openable(archives[static_cast<size_t>(entry->archive)]).c_str(), entry->offset, entry->bytes, bytes, room, size);
	}

	bool GameFiles::Read(const std::string_view name, std::unique_ptr<char[]>& bytes, size_t& size) const
	{
		bytes.reset();
		size_t room = 0;
		const bool read = ReadInto(name, bytes, room, size);
		if (!read)
			bytes.reset();
		return read;
	}

	size_t GameFiles::ReadStart(const std::string_view name, void* const bytes, const size_t count) const
	{
		Source source;
		if (!Find(name, source))
			return 0;
		std::unique_ptr<char[]> start;
		size_t size = 0;
		if (!ReadFileRange(source.path.c_str(), source.offset, std::min<uint64_t>(count, source.bytes), start, size))
			return 0;
		std::memcpy(bytes, start.get(), size);
		return size;
	}

	size_t GameFiles::List(const std::string_view folder, const std::function<void(const char* name)>& each) const
	{
		std::string prefix;
		prefix.reserve(folder.size() + 1);
		for (const char c : folder)
			prefix += NameCharacter(c);
		if (!prefix.empty() && prefix.back() != '\\')
			prefix += '\\';
		size_t count = 0;
		for (auto entry = std::lower_bound(entries.begin(), entries.end(), std::string_view(prefix),
			[this](const Entry& one, const std::string_view value) { return Name(one) < value; }); entry != entries.end(); ++entry)
		{
			const std::string_view name = Name(*entry);
			if (name.substr(0, prefix.size()) != prefix)
				break;
			if (name.find('\\', prefix.size()) != std::string_view::npos)
				continue;
			++count;
			if (each)
				each(names.data() + entry->name);
		}
		return count;
	}
}
