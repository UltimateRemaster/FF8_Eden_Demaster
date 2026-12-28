#pragma once
#include <windows.h>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>

// ============================================================
// A FILE, OR A PIECE OF ONE, IN ONE READ
// LoadImageFromFile read every texture through std::fstream (seekg, read): the stream refills its small buffer over and
// over, 18 ms for a 21.3 MB DDS already in the system cache against 5.5 ms for one ReadFile of the same bytes
// (measured, x86). A battle stage reads 40 to 120 MB of them at its start.
// ============================================================
inline HANDLE OpenToRead(const wchar_t* path) {
    return CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                       FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
}

// The size of a file; false for a missing one or a folder. By its attributes: opening it only for this costs many times
// more, and some addons ask for thousands. Those of a link are the link's own, so the file behind it is opened.
inline bool FileSize(const wchar_t* path, uint64_t& bytes) {
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(path, GetFileExInfoStandard, &data) || (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return false;
    if (!(data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
        bytes = uint64_t(data.nFileSizeHigh) << 32 | data.nFileSizeLow;
        return true;
    }
    const HANDLE file = OpenToRead(path);
    if (file == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER length{};
    const bool known = GetFileSizeEx(file, &length) != 0;
    CloseHandle(file);
    bytes = uint64_t(length.QuadPart);
    return known;
}

inline constexpr uint64_t wholeFile = ~0ull;

// `count` bytes from `offset`, or all from there to the end (wholeFile), into `bytes`, which has room for `room` and is
// replaced when that is not enough. False, and `size` 0, when the file cannot be opened, there is nothing there or not
// all of it can be read.
inline bool ReadFileRangeInto(const wchar_t* path, uint64_t offset, uint64_t count, std::unique_ptr<char[]>& bytes, size_t& room, size_t& size) {
    size = 0;
    const HANDLE file = OpenToRead(path);
    if (file == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER length{}, start{};
    start.QuadPart = LONGLONG(offset);
    bool good = GetFileSizeEx(file, &length) && offset <= uint64_t(length.QuadPart);
    if (good && count == wholeFile) count = uint64_t(length.QuadPart) - offset;
    good = good && count && count <= 0x7FFFFFFF && count <= uint64_t(length.QuadPart) - offset &&
           (!offset || SetFilePointerEx(file, start, nullptr, FILE_BEGIN));
    if (good && room < size_t(count)) {
        bytes.reset();   // before the new one: the two never take the game's address space together
        bytes.reset(new (std::nothrow) char[size_t(count)]);
        room = bytes ? size_t(count) : 0;
        good = room != 0;
    }
    size_t done = 0;
    while (good && done < size_t(count)) {
        DWORD got = 0;
        if (!ReadFile(file, bytes.get() + done, DWORD(size_t(count) - done), &got, nullptr) || !got) break;
        done += got;
    }
    CloseHandle(file);
    if (!good || done != size_t(count)) return false;
    size = done;
    return true;
}
// The same into new memory; nothing in `bytes` when it is false: LoadImageFromFile then returns no image.
inline bool ReadFileRange(const wchar_t* path, uint64_t offset, uint64_t count, std::unique_ptr<char[]>& bytes, size_t& size) {
    bytes.reset();
    size_t room = 0;
    const bool read = ReadFileRangeInto(path, offset, count, bytes, room, size);
    if (!read) bytes.reset();
    return read;
}
