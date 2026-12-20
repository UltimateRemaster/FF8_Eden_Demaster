#pragma once
#include <windows.h>
#include <cstdint>
#include <cstring>

// ============================================================
// A LOOSE FILE IN PLACE OF AN ENTRY OF THE ENGINE'S ARCHIVES
// The engine opens every game file by name in one routine (FFVIII_EFIGS.dll+0x36460, FFVIII_JP.dll+0x36430): it looks
// the name up in the index of main.zzz or other.zzz and builds an object for that entry (+0x36AC0, +0x36A90):
//   +0x08 u64 where the entry starts in the archive     +0x1C FILE*
//   +0x10 u64 its size                                  +0x20 u64 the position inside the entry
// Reading, seeking, telling the size and checking the position all go by these fields, and by nothing else. A loose
// file is the whole of its own FILE*: it starts at 0 and has its own size. Written into its object when it is opened,
// that is all the engine needs, and any number of loose files and archive entries may stay open side by side.
//
// The upstream left the archive's start in the object and rewrote the engine's seek routine at every open instead: start
// 0 while the file opened last was loose, the object's own otherwise. A file still open when one of the other kind was
// opened was then read at the wrong place.
//
// Four places of the engine, each checked against its original bytes before the first one is changed:
//   name    the routine has the name: `Find` is asked for a loose file
//   lookup  the index gave the nearest entry, and no exact match is refused: a loose file needs none
//   open    the fopen of the archive: the loose file's instead, by the engine's own C runtime (the FILE* is its to read
//           and close) and with a Unicode path, which the engine's fopen does not take
//   seek    the first seek, to the entry's start: the object gets the loose file's start and size
// The bridges only move registers; the work is in functions the compiler sets up normally, in any build.
// ============================================================
namespace demaster::engine_file_open
{
	struct Sites
	{
		uintptr_t name;   // PUSH ECX; PUSH EDX; LEA ECX,[ESP+38h]
		uintptr_t lookup; // the JS after TEST EAX,EAX: the bridge takes the place of both
		uintptr_t open;   // PUSH mode; PUSH EDI; CALL [fopen]; ADD ESP,8
		uintptr_t seek;   // PUSH [EBP+10h]; PUSH [ESI+1Ch]
	};

	// The path of the loose file for a name, kept until the next call, and its size; null leaves the archive's entry.
	using Find = const wchar_t* (__cdecl*)(const char* name, uint64_t& size);

	inline Find find = nullptr;
	// The loose file of the open under way, from `name` to `seek`; null for an archive entry.
	inline const wchar_t* loosePath = nullptr;
	inline uint32_t looseSizeLow = 0, looseSizeHigh = 0;
	inline uint32_t openMode = 0; // the engine's own fopen mode, "rb"
	inline const wchar_t* const looseMode = L"rb";
	inline FARPROC openLoose = nullptr; // _wfopen of the engine's C runtime
	inline uintptr_t nameReturn = 0, lookupAccepted = 0, lookupRefused = 0, openReturn = 0, opened = 0, seekReturn = 0;

	inline void __cdecl ChooseFile(const char* const name)
	{
		if (!openLoose)
			if (const HMODULE runtime = GetModuleHandleW(L"MSVCR120.dll"))
				openLoose = GetProcAddress(runtime, "_wfopen");
		uint64_t size = 0;
		loosePath = openLoose ? find(name, size) : nullptr;
		looseSizeLow = static_cast<uint32_t>(size);
		looseSizeHigh = static_cast<uint32_t>(size >> 32);
	}

	// EDX: the name; ECX: its length.
	__declspec(naked) inline void NameBridge()
	{
		__asm
		{
			PUSH ECX //the engine's own two arguments of the call that follows
			PUSH EDX
			PUSH EDX
			CALL ChooseFile
			ADD ESP, 4
			MOV EDX, [ESP]
			LEA ECX, [ESP + 0x38]
			JMP nameReturn
		}
	}

	// EAX: the comparison of the name with the entry's, negative when the entry is another one; ESI: the entry.
	__declspec(naked) inline void LookupBridge()
	{
		__asm
		{
			CMP loosePath, 0
			JNE accepted
			TEST EAX, EAX
			JS refused
			accepted:
			MOV [ESP + 0x10], ESI
			JMP lookupAccepted
			refused:
			JMP lookupRefused
		}
	}

	// EDI: the archive's path. The engine drops the two arguments after its call, so they stay for it to drop.
	__declspec(naked) inline void OpenBridge()
	{
		__asm
		{
			CMP loosePath, 0
			JE archive
			PUSH looseMode
			PUSH loosePath
			CALL openLoose
			JMP opened
			archive:
			PUSH openMode
			PUSH EDI
			JMP openReturn
		}
	}

	// ESI: the object, its FILE* open; [EBP+0x10]: the entry's start. EAX is free, the seek's return value comes next.
	__declspec(naked) inline void SeekBridge()
	{
		__asm
		{
			CMP loosePath, 0
			JE archive
			MOV EAX, looseSizeLow
			MOV [ESI + 0x10], EAX
			MOV EAX, looseSizeHigh
			MOV [ESI + 0x14], EAX
			XOR EAX, EAX
			MOV [ESI + 0x08], EAX
			MOV [ESI + 0x0C], EAX
			MOV loosePath, EAX //this open is done with it
			PUSH EAX
			JMP file
			archive:
			PUSH DWORD PTR [EBP + 0x10]
			file:
			PUSH DWORD PTR [ESI + 0x1C]
			JMP seekReturn
		}
	}

	namespace detail
	{
		inline bool Holds(const uintptr_t address, const uint8_t* const bytes, const size_t count)
		{
			return std::memcmp(reinterpret_cast<const void*>(address), bytes, count) == 0;
		}

		// A jump to `bridge` over `count` bytes, the rest of them NOPs.
		inline void Jump(const uintptr_t address, const void* const bridge, const size_t count)
		{
			auto* const at = reinterpret_cast<uint8_t*>(address);
			at[0] = 0xE9;
			const auto distance = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(bridge) - address - 5);
			std::memcpy(at + 1, &distance, sizeof(distance));
			std::memset(at + 5, 0x90, count - 5);
		}
	}

	// False, with nothing changed, when a place does not hold the engine's original bytes or cannot be written.
	inline bool Install(const Sites& sites, const Find finder)
	{
		constexpr uint8_t name[]{0x51, 0x52, 0x8D, 0x4C, 0x24, 0x38};
		constexpr uint8_t lookup[]{0x85, 0xC0, 0x78, 0x06, 0x89, 0x74, 0x24, 0x10}; //TEST EAX,EAX; JS +6; MOV [ESP+10h],ESI
		constexpr uint8_t seek[]{0xFF, 0x75, 0x10, 0xFF, 0x76, 0x1C};
		constexpr size_t open = 6; //the addresses are relocated: only the instructions are compared
		constexpr size_t call = 6; //CALL [fopen], then ADD ESP,8
		if (!finder || !sites.name || !sites.lookup || !sites.open || !sites.seek)
			return false;
		const uintptr_t comparison = sites.lookup - 2;
		if (!detail::Holds(sites.name, name, sizeof(name)) || !detail::Holds(comparison, lookup, sizeof(lookup))
			|| !detail::Holds(sites.seek, seek, sizeof(seek)))
			return false;
		const auto* const opening = reinterpret_cast<const uint8_t*>(sites.open);
		if (opening[0] != 0x68 || opening[5] != 0x57 || opening[6] != 0xFF || opening[7] != 0x15
			|| opening[12] != 0x83 || opening[13] != 0xC4 || opening[14] != 0x08)
			return false;

		const struct { uintptr_t address; size_t count; const void* bridge; } places[]{
			{sites.name, sizeof(name), reinterpret_cast<const void*>(&NameBridge)},
			{comparison, sizeof(lookup), reinterpret_cast<const void*>(&LookupBridge)},
			{sites.open, open, reinterpret_cast<const void*>(&OpenBridge)},
			{sites.seek, sizeof(seek), reinterpret_cast<const void*>(&SeekBridge)},
		};
		for (const auto& place : places)
		{
			DWORD previous = 0;
			if (!VirtualProtect(reinterpret_cast<void*>(place.address), place.count, PAGE_EXECUTE_READWRITE, &previous))
				return false;
		}

		find = finder;
		loosePath = nullptr;
		std::memcpy(&openMode, opening + 1, sizeof(openMode));
		nameReturn = sites.name + sizeof(name);
		lookupAccepted = comparison + sizeof(lookup);
		lookupRefused = lookupAccepted + 2; //past the JMP of an accepted entry
		openReturn = sites.open + open;
		opened = openReturn + call;
		seekReturn = sites.seek + sizeof(seek);
		for (const auto& place : places)
			detail::Jump(place.address, place.bridge, place.count);
		FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
		return true;
	}
}
