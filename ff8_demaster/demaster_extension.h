#pragma once
// ============================================================
// DEMASTER EXTENSION API, VERSION 1 (ABI, X86)
//
// Addons that work beside the Demaster used to find its functions and data at fixed addresses of one build. This
// build hands them over by one export instead, together with a few places where an addon may hook in:
//
//   const DemasterExtensionV1* __cdecl DemasterGetExtensionV1();
//
// An addon keeps a copy of this structure. Its layout is a contract: fields are only ever appended, `size` says
// how many a build has, `version` stays 1 for this layout. Plain pointers, no C++ types.
// The export fills the structure on every call and needs no DllMain: it may be called in an image mapped without
// initialization (contentProfile then says -1).
// ============================================================
#include <cstdint>

extern "C" {
// Called instead of the upload of a decoded hashOutput replacement (texture.cpp, TextureHashingSaveLoad), with the
// key of the replacement (high 64 bits of its texture hash), the decoded image (bimg::ImageContainer*) on the first
// load or nullptr on a cache hit, and the glTexImage2D arguments the Demaster would send through the trampoline
// (texImage2DTrampolineSlot). The hook sends whatever it decides, and tells any observer of its own.
typedef void* (__cdecl* DemasterReplacementUpload)(uint64_t key, const void* image, uint32_t target, int32_t level,
    int32_t internalFormat, int32_t width, int32_t height, int32_t border, uint32_t format, uint32_t type, const void* pixels);
// Told after every glTexImage2D the Demaster sends itself through the trampoline, around every hook of the
// OPENGL32 entry, with the arguments it sent.
typedef void (__cdecl* DemasterUploadObserver)(uint32_t target, int32_t level, int32_t internalFormat, int32_t width,
    int32_t height, int32_t border, uint32_t format, uint32_t type, const void* pixels);
// Told with the file's name after every LoadImageIntoWorldStruct that returns true for a slot below 35.
typedef void (__cdecl* DemasterWorldTextureObserver)(const char* file);
// What the Demaster made of a texture it saw sent (setTextureIdentityObserver): told after every level-0
// glTexImage2D of GL_TEXTURE_2D its hook sees (texture.cpp, HookGlTexImage2D) and after every battle stage page it
// sends from a file (texturepatch_v2_battleScenery.cpp, _bspGl), with the texture bound then. The pointers live only
// for the call.
enum : uint32_t {
    DemasterTextureNotHashed = 0,       // passed on as it came: not hashed (hashing off, no data, 1024 or larger)
    DemasterTextureHashed = 1,          // hashed, no replacement: passed on as it came
    DemasterTextureHashReplaced = 2,    // hashed and sent as the hashOutput file `replacement` instead
    DemasterTextureStagePage = 3,       // a battle stage page sent as the file `replacement` (`page`: 16..21)
};
struct DemasterTextureIdentity {
    uint32_t size;                      // sizeof(DemasterTextureIdentity) of the build that filled it
    uint32_t kind;                      // DemasterTexture*
    uint32_t boundId;                   // GL_TEXTURE_BINDING_2D at the upload
    int32_t width, height, internalFormat;   // as the engine sent it (kinds 0..2); the file's image (kind 3)
    uint32_t textureType;               // the texture type the Demaster read last from the engine's texture header
    uint32_t page;                      // kind 3: the stage page; 0 otherwise
    uint64_t hashHigh, hashLow;         // kinds 1, 2: XXH128 of the engine's level 0 (seed 0x85EBCA77); 0 otherwise
    const char* replacement;            // kinds 2, 3: the name of the file sent in its place; null otherwise
    const char* engineFile;             // the name of the file the engine opened last; null when none
};
typedef void (__cdecl* DemasterTextureIdentityObserver)(const DemasterTextureIdentity* identity);
// Where the bytes of a file of the game are (findGameFile): the whole of `path`, or `bytes` of it from `offset` when it
// is an archive of the game.
struct DemasterGameFile {
    uint32_t size;                      // sizeof(DemasterGameFile), set by the caller
    uint32_t archive;                   // 1: inside an archive; 0: a file of a mod
    uint32_t original;                  // 1: an archive has a file of this name, whichever one answers (the engine goes by
                                        // its archives alone when it asks whether a file exists, FFVIII_EFIGS.dll+0x36710)
    uint32_t reserved;                  // 0
    uint64_t offset, bytes;
    wchar_t path[1024];                 // absolute
};
typedef void (__cdecl* DemasterGameFileName)(const char* name, void* context);

struct DemasterExtensionV1 {
    uint32_t size;                    // sizeof(DemasterExtensionV1) of the build that filled it
    uint32_t version;                 // 1
    int32_t contentProfile;           // 0: content for the standard Demaster 1.3.7; 1: Lunar Cry 4 or later; -1: not decided
    uint32_t reserved;                // 0

    // ---- images ----
    // SafeBimg __cdecl LoadImageFromFile(const char* name): returned through hidden storage {deleter, image}. The name
    // is a game file's (findGameFile), not a path.
    void* loadImageFromFile;
    // SafeBimg __cdecl CreateImageRgba8(uint32_t width, uint32_t height, const void* rgba8): an RGBA8 image (bimg
    // format 59) in the Demaster's own bimg allocator, freed by the owner's deleter; returned like loadImageFromFile.
    void* createImageRgba8;
    // XXH128_hash_t* __cdecl TextureHash(XXH128_hash_t* out, const void* data, size_t bytes, uint64_t seed): the only
    // hash the texture hashing calls (seed 0x85EBCA77), a function of its own in every build.
    void* textureHash;
    // The Demaster's import slot of KERNEL32!GetFileAttributesExW (whether a mod's file is there, asked once a file).
    void** fileAttributesSlot;
    // The slot that holds the MinHook trampoline of OPENGL32!glTexImage2D, and the entry of the Demaster's own
    // glTexImage2D hook.
    void** texImage2DTrampolineSlot;
    void* hookGlTexImage2D;

    // ---- battle ----
    // TexFuncMonsterTexProvider: rows of 32 bytes (file name pointer first), the table the engine is pointed at.
    const void* monsterTextureTable;
    uint32_t monsterTextureCount;
    // The detour installed on the engine's battle atlas size query (BHP_ATLAS).
    void* getAtlasResolutionGfs;

    // ---- hook points (null removes) ----
    void(__cdecl* setWorldTextureObserver)(DemasterWorldTextureObserver observer);
    void(__cdecl* setReplacementUpload)(DemasterReplacementUpload upload);
    void(__cdecl* setUploadObserver)(DemasterUploadObserver observer);

    // ---- added after the first layout (present when size reaches it) ----
    // 1 when the glTexSubImage2D the engine sends now, with the file it opened last, is dropped by the Demaster: no
    // GL call at all, the bound texture keeps what it had. Ask right before the call reaches the Demaster's hook.
    int(__cdecl* subImageDropped)(void);
    // bool __cdecl ImageGetRawData(const bimg::ImageContainer& image, uint16_t side, uint8_t level, const void* data,
    // uint32_t size, bimg::ImageMip& mip): the bimg reader of one level of a decoded image (the `image` a
    // replacement-upload hook is handed).
    void* imageGetRawData;
    // The GL format of every bimg format, indexed by bimg::TextureFormat: rows of 24 bytes {internal format, internal
    // sRGB format, format, sRGB format, type, supported}.
    const void* textureFormatTable;
    uint32_t textureFormatCount;
    // What the Demaster made of each texture it saw sent (DemasterTextureIdentity, above).
    void(__cdecl* setTextureIdentityObserver)(DemasterTextureIdentityObserver observer);
    // The world texture slot (0..34) whose decoded image holds all `bytes` bytes at `pixels`, or -1. A world image is
    // decoded once (texturepatch_v2_world.cpp, LoadImageIntoWorldStruct) and only read after that (RenderTexture): the
    // same bytes stay at the same place until the process ends. Ask on the thread that sends the textures.
    int32_t(__cdecl* worldImageSlot)(const void* pixels, uint32_t bytes);

    // ---- the game's files, with the mods of mods\mods_manifest.json in place (docs/MODS_MANIFEST.md) ----
    // A file goes by the game's name for it ("textures\\battle.fs\\hd_new\\c0m001_0.png"), in any case and with either
    // slash: every name the Demaster hands out and takes is one of these. The lists are read once, before the game starts,
    // and never change: any thread may ask.
    // 1 and `file` filled when a mod or an archive of the game has it; 0 otherwise.
    int32_t(__cdecl* findGameFile)(const char* name, DemasterGameFile* file);
    // Calls `each` (null: only counts) with the name, in lower case, of every file right inside a folder
    // ("textures\\cards"), in order; how many there are. Nothing is looked for on disk: findGameFile tells whether a
    // mod's file is there.
    uint32_t(__cdecl* listGameFiles)(const char* folder, DemasterGameFileName each, void* context);
    // How many files the manifest gives; 0 also without a manifest or with one that was refused (the log says which).
    uint32_t manifestFileCount;

    // ---- pictures that stay loaded (kept_textures.h) ----
    // 1 when a glDeleteTextures of `name` now, in the current context, leaves the texture loaded: it holds a picture of
    // the battle stage, and the engine is given the same texture back when it sends that picture again (told as a
    // DemasterTextureStagePage with no upload before it). Ask before the call reaches the Demaster's hook.
    int(__cdecl* textureKept)(uint32_t name);
};
}
