#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// ============================================================
// THE MODS MANIFEST: WHICH FILE OF WHICH MOD STANDS FOR EACH FILE OF THE GAME (docs/MODS_MANIFEST.md)
// mods\mods_manifest.json, UTF-8, written by whatever manages the mods; every choice (which mods, in which order, which
// variant) is already made in it:
//   {
//     "schema": 1,
//     "sources": ["mods\\Some Mod", "mods\\Another Mod\\Variant"],
//     "files": { "textures\\battle.fs\\hd_new\\c0m001_0.dds": 0, "data\\field.fs": 1 }
//   }
// A file is named as the game names it; its number is the folder of `sources` it is in, under that same name. Any other
// member is ignored. Nothing here touches the disk: tests/game_files_tests.cpp.
// ============================================================
namespace demaster
{
	// The key of a file's name: the engine's own (FFVIII_EFIGS.dll+0x35FB0), 'A' to 'Z' lowered and '/' turned into '\'.
	inline char NameCharacter(const char c)
	{
		if (c >= 'A' && c <= 'Z')
			return static_cast<char>(c - 'A' + 'a');
		return c == '/' ? '\\' : c;
	}

	// A path that stays under the folder it is joined to: no drive, no root, no empty, "." or ".." part.
	inline bool StaysInside(const std::string_view path)
	{
		size_t begin = 0;
		while (begin <= path.size())
		{
			const size_t end = (std::min)(path.find_first_of("\\/", begin), path.size());
			const std::string_view part = path.substr(begin, end - begin);
			if (part.empty() || part == "." || part == ".." || part.find(':') != std::string_view::npos)
				return false;
			begin = end + 1;
		}
		return true;
	}

	struct ModsManifest
	{
		struct File
		{
			std::string name;    // its key
			uint32_t source = 0; // index in `sources`
		};
		std::vector<std::string> sources; // UTF-8, relative to the game's folder
		std::vector<File> files;          // in the order of the manifest; a name given twice counts by its last one
	};

	namespace manifest_detail
	{
		// A JSON reader for this file: values it has no use for are checked and skipped.
		class Reader
		{
		public:
			explicit Reader(const std::string_view text) : text(text)
			{
				if (text.substr(0, 3) == "\xEF\xBB\xBF")
					at = 3;
			}

			[[nodiscard]] size_t Position() const { return at; }

			bool Is(const char c)
			{
				Blank();
				if (at >= text.size() || text[at] != c)
					return false;
				++at;
				return true;
			}

			bool End()
			{
				Blank();
				return at == text.size();
			}

			bool String(std::string& out)
			{
				out.clear();
				if (!Is('"'))
					return false;
				while (at < text.size())
				{
					const char c = text[at++];
					if (c == '"')
						return true;
					if (static_cast<unsigned char>(c) < 0x20)
						return false;
					if (c != '\\')
					{
						out += c;
						continue;
					}
					if (at >= text.size())
						return false;
					switch (text[at++])
					{
					case '"': out += '"'; break;
					case '\\': out += '\\'; break;
					case '/': out += '/'; break;
					case 'b': out += '\b'; break;
					case 'f': out += '\f'; break;
					case 'n': out += '\n'; break;
					case 'r': out += '\r'; break;
					case 't': out += '\t'; break;
					case 'u':
						if (!Escaped(out))
							return false;
						break;
					default: return false;
					}
				}
				return false;
			}

			// A whole number from 0 to 999999999.
			bool Number(uint32_t& out)
			{
				Blank();
				const size_t begin = at;
				out = 0;
				while (at < text.size() && text[at] >= '0' && text[at] <= '9' && at - begin < 9)
					out = out * 10 + static_cast<uint32_t>(text[at++] - '0');
				return at != begin && (at >= text.size() || std::string_view("0123456789.eE").find(text[at]) == std::string_view::npos);
			}

			// The members of an object: `member` reads the value of each.
			template <class Member> bool Object(Member&& member)
			{
				if (!Is('{'))
					return false;
				if (Is('}'))
					return true;
				std::string name;
				do
				{
					if (!String(name) || !Is(':') || !member(name))
						return false;
				}
				while (Is(','));
				return Is('}');
			}

			template <class Item> bool Array(Item&& item)
			{
				if (!Is('['))
					return false;
				if (Is(']'))
					return true;
				do
				{
					if (!item())
						return false;
				}
				while (Is(','));
				return Is(']');
			}

			bool Skip(const unsigned depth = 0)
			{
				Blank();
				if (depth > 64 || at >= text.size())
					return false;
				std::string ignored;
				switch (text[at])
				{
				case '"': return String(ignored);
				case '{': return Object([&](const std::string&) { return Skip(depth + 1); });
				case '[': return Array([&] { return Skip(depth + 1); });
				default: break;
				}
				const size_t begin = at;
				while (at < text.size() && std::string_view(",]} \t\r\n").find(text[at]) == std::string_view::npos)
					++at;
				const std::string_view word = text.substr(begin, at - begin);
				return word == "true" || word == "false" || word == "null"
					|| (!word.empty() && word.find_first_not_of("+-.0123456789eE") == std::string_view::npos);
			}

		private:
			void Blank()
			{
				while (at < text.size() && (text[at] == ' ' || text[at] == '\t' || text[at] == '\r' || text[at] == '\n'))
					++at;
			}

			bool Hexadecimal(uint32_t& out)
			{
				out = 0;
				for (int digit = 0; digit < 4; ++digit, ++at)
				{
					if (at >= text.size())
						return false;
					const char c = text[at];
					uint32_t value = 0;
					if (c >= '0' && c <= '9') value = static_cast<uint32_t>(c - '0');
					else if (c >= 'a' && c <= 'f') value = static_cast<uint32_t>(c - 'a' + 10);
					else if (c >= 'A' && c <= 'F') value = static_cast<uint32_t>(c - 'A' + 10);
					else return false;
					out = out << 4 | value;
				}
				return true;
			}

			// After "\u": one UTF-16 unit, or a pair of them, as UTF-8.
			bool Escaped(std::string& out)
			{
				uint32_t code = 0;
				if (!Hexadecimal(code) || (code >= 0xDC00 && code <= 0xDFFF))
					return false;
				if (code >= 0xD800 && code <= 0xDBFF)
				{
					uint32_t low = 0;
					if (text.substr(at, 2) != "\\u")
						return false;
					at += 2;
					if (!Hexadecimal(low) || low < 0xDC00 || low > 0xDFFF)
						return false;
					code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
				}
				if (code < 0x80)
					out += static_cast<char>(code);
				else if (code < 0x800)
				{
					out += static_cast<char>(0xC0 | code >> 6);
					out += static_cast<char>(0x80 | (code & 0x3F));
				}
				else if (code < 0x10000)
				{
					out += static_cast<char>(0xE0 | code >> 12);
					out += static_cast<char>(0x80 | (code >> 6 & 0x3F));
					out += static_cast<char>(0x80 | (code & 0x3F));
				}
				else
				{
					out += static_cast<char>(0xF0 | code >> 18);
					out += static_cast<char>(0x80 | (code >> 12 & 0x3F));
					out += static_cast<char>(0x80 | (code >> 6 & 0x3F));
					out += static_cast<char>(0x80 | (code & 0x3F));
				}
				return true;
			}

			std::string_view text;
			size_t at = 0;
		};
	}

	// Null on success; else what is wrong with it, and nothing of it counts. One bad line refuses the whole manifest: half a
	// list of mods is a game nobody chose.
	inline const char* ReadModsManifest(const std::string_view text, ModsManifest& manifest, size_t* const where = nullptr)
	{
		manifest = {};
		manifest_detail::Reader reader(text);
		const char* wrong = nullptr;
		const auto refuse = [&](const char* const why)
		{
			if (!wrong) wrong = why;
			return false;
		};
		uint32_t schema = 0;
		bool sources = false, files = false;
		const bool whole = reader.Object([&](const std::string& member)
		{
			if (member == "schema")
				return reader.Number(schema) && (schema == 1 || refuse("a schema this build does not know"));
			if (member == "sources")
			{
				sources = true;
				return reader.Array([&]
				{
					std::string folder;
					if (!reader.String(folder))
						return false;
					if (!StaysInside(folder))
						return refuse("a source outside the game's folder");
					manifest.sources.push_back(std::move(folder));
					return true;
				});
			}
			if (member == "files")
			{
				files = true;
				return reader.Object([&](const std::string& name)
				{
					ModsManifest::File file;
					if (!StaysInside(name))
						return refuse("a file name that leaves its source");
					file.name.reserve(name.size());
					for (const char c : name)
						file.name += NameCharacter(c);
					if (!reader.Number(file.source))
						return false;
					manifest.files.push_back(std::move(file));
					return true;
				});
			}
			return reader.Skip();
		}) && reader.End();
		if (!whole)
			refuse("not the JSON it should be");
		else if (schema != 1 || !sources || !files)
			refuse("schema, sources or files missing");
		else
			for (const auto& file : manifest.files)
				if (file.source >= manifest.sources.size())
				{
					refuse("a file of a source that is not listed");
					break;
				}
		if (where)
			*where = reader.Position();
		if (wrong)
			manifest = {};
		return wrong;
	}
}
