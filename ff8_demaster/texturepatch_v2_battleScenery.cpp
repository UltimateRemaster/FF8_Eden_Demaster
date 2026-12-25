#include "coreHeader.h"
#include <chrono>

#include "config.h"
#include "opengl.h"
#include "demaster_extension.h"
#include "kept_textures.h"
#include "minhook/include/MinHook.h"
void TellTextureIdentity(DemasterTextureIdentity& identity, const std::string& replacement);
extern int BATTLE_STAGE_ANIMATION_DELAY;
extern BOOL BATTLE_STAGE_FORCE_RELOAD;

#define CRASHLOG OutputDebug("%s::%d::%s\n", __FILE__, __LINE__,__func__)

DWORD _bspBackAdd1;
DWORD _bspBackAdd2;



DWORD bAlreadyFreed;

unsigned char* buffer16;
unsigned char* buffer17;
unsigned char* buffer18;
unsigned char* buffer19;
unsigned char* buffer20;
unsigned char* buffer21;
unsigned char* buffer22;
DWORD lastStage;

// ============================================================
// THE STAGE'S PICTURES STAY LOADED (kept_textures.h)
// Only with the hooks of glDeleteTextures and wglDeleteContext in place, and in an engine that reads the texture's name
// back from its own stack after the upload; otherwise every page is sent each time, as before.
// ============================================================
static demaster::KeptTextures keptTextures;
static bool keptHooks, keptEngine;
static void* deleteTexturesTrampoline;
static void* deleteContextTrampoline;

static void __stdcall DeleteTexturesNow(GLsizei count, const GLuint* names)
{
	static_cast<void(__stdcall*)(GLsizei, const GLuint*)>(deleteTexturesTrampoline)(count, names);
}
static void __stdcall HookGlDeleteTextures(GLsizei count, const GLuint* names)
{
	const void* const context = wglGetCurrentContext();
	for (GLsizei i = 0; names && i < count; ++i)
	{
		if (!keptTextures.Returned(context, names[i]))
			DeleteTexturesNow(1, &names[i]);
		else if (GetCurrentBoundTextureID() == names[i])
			glBindTexture(GL_TEXTURE_2D, 0); // as a deletion leaves the binding
	}
	if (count < 0)
		DeleteTexturesNow(count, names); // GL's own error
}
static BOOL __stdcall HookWglDeleteContext(HGLRC context)
{
	const BOOL deleted = static_cast<BOOL(__stdcall*)(HGLRC)>(deleteContextTrampoline)(context);
	if (deleted)
		keptTextures.Forget(context);
	return deleted;
}
void CreateKeptTextureHooks()
{
	keptHooks = MH_CreateHookApi(L"OPENGL32", "glDeleteTextures", HookGlDeleteTextures, &deleteTexturesTrampoline) == MH_OK
		&& MH_CreateHookApi(L"OPENGL32", "wglDeleteContext", HookWglDeleteContext, &deleteContextTrampoline) == MH_OK;
}
int __cdecl TextureKept(uint32_t name)
{
	return keptTextures.Stays(wglGetCurrentContext(), name) ? 1 : 0;
}
static void DeleteTextures(const std::vector<uint32_t>& names)
{
	if (!names.empty())
		glDeleteTextures(static_cast<GLsizei>(names.size()), names.data());
}

struct battleSceneryPathandTexture
{
	std::string localPath{};
	SafeBimg buffer{ SafeBimgInit() };
	uint64_t picture{ 0 }; // a number of its own for every image loaded (kept_textures.h)
	operator bool() const noexcept
	{
		return !localPath.empty() && buffer;
	}
	operator bimg::ImageContainer* () const noexcept
	{
		return buffer.get();
	}
};
struct battleSceneryStructure
{
	DWORD tpage{};
	std::vector<battleSceneryPathandTexture> buffer{}; //use a vector to store animation frames.
	int width{ -1 };
	int height{ -1 };
	int channels{ -1 };
	bool bActive{ false };
private:
	int m_nextFrame{ 0 };
	std::chrono::steady_clock::time_point m_timestamp{ std::chrono::steady_clock::now() };
	//constexpr static std::chrono::milliseconds m_delay { 100 };
public:
	battleSceneryStructure(DWORD in_tpage) noexcept
		: tpage{ in_tpage }
	{
	}
	void restart_animation() noexcept
	{
		m_nextFrame = 1;
	}
	int currentFrame() const noexcept
	{
		return m_nextFrame - 1;
	}
	auto get_current_frame_number_and_iterate() noexcept
	
	{
		const auto current_time = std::chrono::steady_clock::now();
		const auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(current_time - m_timestamp);
		if (duration > std::chrono::milliseconds(BATTLE_STAGE_ANIMATION_DELAY))
		{
			// if (m_nextFrame != 1 || buffer.size()>0)
			// 	OutputDebug("%s::%d::Frame Update: duration: %lld ms, Current animation frame: %d\n", __func__, __LINE__, static_cast<long long int>(duration.count()), currentFrame());
			m_timestamp = current_time;
			++m_nextFrame;
		}
		return currentFrame();
	}
	auto& current() const noexcept
	{
		const auto current_frame = currentFrame();
		if (current_frame >= 0 && static_cast<size_t>(current_frame) < buffer.size())
			return buffer[current_frame];
		static const auto dummy = battleSceneryPathandTexture{};
		return dummy;
	}

	void clear()
	{
		for (const auto& image : buffer)
			DeleteTextures(keptTextures.Drop(wglGetCurrentContext(), image.picture));
		buffer.clear();
	}

	void update(battleSceneryPathandTexture&& new_img)
	{
		//OutputDebug("%s::%d::Updating: tpage: %d, buffer count: \n", __func__, __LINE__, tpage, buffer.size());

		const auto current_frame = currentFrame();
		if (static_cast<size_t>(current_frame) < buffer.size())
		{
			//OutputDebug("\tcurrent frame: %d\n\told path: %s\n\tnew path: %s\n", current_frame, buffer[current_frame].localPath.c_str(), new_img.localPath.c_str());
			DeleteTextures(keptTextures.Drop(wglGetCurrentContext(), buffer[current_frame].picture));
			buffer[current_frame] = std::move(new_img);
			return;
		}
		while (static_cast<size_t>(current_frame) > buffer.size()) //encase the size() is too small.
			buffer.emplace_back(battleSceneryPathandTexture{});
		buffer.emplace_back(std::move(new_img));
	}
};

battleSceneryStructure bss[] =
{
	{16},{17},{18},{19},{20},{21},{22},
};

bool LoadImageIntoBattleSceneryStruct(const size_t index, const DWORD tPage, const char* const localn)
{
	
	if (!bool(BATTLE_STAGE_FORCE_RELOAD) && bss[index].current() && bss[index].current().localPath == localn) //prevent loading an image that is loaded.
		return true;
	int palette = tex_header[52];
	//spamming so i put it here so it only logs when loading.
	OutputDebug("%s::Stage: %d, Tpage: %d, Palette: %d\n", __func__, currentStage, tPage, palette);

	SafeBimg img = LoadImageFromFile(localn);
	if (!img)
	{
		OutputDebug("%s::%d::Fail to load texture, clearing buffer vector: tpage: %d, buffer count: \n", __func__, __LINE__, tPage, bss[index].buffer.size());
		bss[index].bActive = false;
		bss[index].clear();
		return false;
	}

	bss[index].bActive = true;

	bss[index].width = img->m_width;

	bss[index].height = img->m_width;

	bss[index].channels = img->m_hasAlpha ? 4 : 3;

	static uint64_t pictures;
	bss[index].update({ localn, std::move(img), ++pictures });

	bss[index].tpage = tPage;
	OutputDebug("\t%s::Battle texture for page: %d", __func__, tPage);
	OutputDebug("\t%s::w: %d; h: %d; channels: %d\n", __func__, bss[index].width, bss[index].height, bss[index].channels);
	return true;
}
// The GL calls of one page sent (kept_textures.h, SendPicture).
struct StagePageGl
{
	const bimg::ImageContainer* image;
	bool Alive(uint32_t name) const { return glIsTexture(name) == GL_TRUE; }
	void Bind(uint32_t name) const { glBindTexture(GL_TEXTURE_2D, name); }
	void Delete(uint32_t name) const { glDeleteTextures(1, &name); }
	void Upload() const { RenderTexture(image); }
};
// Sends the page into the engine's new texture, the one bound; returns the texture the engine is to use for it.
DWORD _bspGl()
{
	DWORD tPage = gl_textures[50];
	DWORD texture = GetCurrentBoundTextureID();
	const HGLRC context = wglGetCurrentContext();
	static int keptStage = -1;
	if (keptStage != currentStage) // another stage: the pictures of the one before are not sent again
	{
		DeleteTextures(keptTextures.DropAll(context));
		keptStage = currentStage;
	}
	char localn[256]{ 0 };
	if (DDSorPNG(localn, 256, "textures\\battle.fs\\hd_new\\a0stg%03d_%d_%d", currentStage, tPage, bss[tPage - 16].get_current_frame_number_and_iterate()))
	{
		if (DDSorPNG(localn, 256, "textures\\battle.fs\\hd_new\\a0stg%03d_%d_%d", currentStage, tPage, 0))
			if (!DDSorPNG(localn, 256, "textures\\battle.fs\\hd_new\\a0stg%03d_%d", currentStage, tPage) && bss[tPage - 16].buffer.size() > 1)
				bss[tPage - 16].clear();
		bss[tPage - 16].restart_animation(); // prevents using the wrong frame number for the base texture
		                               // or resets if current frame number too high.
	}

	if (LoadImageIntoBattleSceneryStruct(tPage - 16, tPage, localn))
	{
		const auto& sent = bss[tPage - 16].current();
		if (keptHooks && keptEngine)
			texture = demaster::SendPicture(keptTextures, context, sent.picture, texture, StagePageGl{ sent });
		else
			RenderTexture(sent);
		// The stage page went as this file (demaster_extension.h, DemasterTextureStagePage).
		if (const bimg::ImageContainer* image = sent)
		{
			DemasterTextureIdentity identity{};
			identity.kind = DemasterTextureStagePage;
			identity.boundId = texture;
			identity.width = static_cast<int32_t>(image->m_width);
			identity.height = static_cast<int32_t>(image->m_height);
			identity.page = tPage;
			TellTextureIdentity(identity, sent.localPath);
		}
	}
	return texture;
}

DWORD _bspCheck()
{
	const DWORD textureType = gl_textures[48];
	const DWORD tPage = gl_textures[50];
	if (textureType != 11 || currentStage == -1 || tPage <16 || tPage > 21) //we want only battle textures
		return 0;
	char localn[256]{ 0 };
	if (!DDSorPNG(localn, 256, R"(textures\battle.fs\hd_new\a0stg%03d_%d)", currentStage, tPage)
		|| !DDSorPNG(localn, 256, "textures\\battle.fs\\hd_new\\a0stg%03d_%d_0", currentStage, tPage))
	{
		OutputDebug("%s: Happy at %s\n", __func__, localn);
		return 1;
	}
	OutputDebug("%s FAILED ON TEXTURE!; Expected: a0stg%03d_%d.(dds|png) or a0stg%03d_%d_0.(dds|png)\n",
		__func__, currentStage, tPage, currentStage, tPage);
	return 0;
}

DWORD _fbgCheck()
{
	if(!FIELD_BACKGROUND)
		return 0;
	return 0; //WIP
	return GetFieldBackgroundReplacementExist();
}

DWORD** ds_free;
DWORD** ds_teximg;

//this function hooks the pre-upload to VRAM data. Add new cases below for other modules
GLint MINFILTER, MAGFILTER;
__declspec(naked) void _bsp()
{
	//glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, &MINFILTER);
	//glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, &MAGFILTER);
	__asm
	{
		MOV DWORD PTR[ebp + 0x8], EAX
		MOV texturesPtr, EAX
		MOV EAX, [EBP + 0x10]
		MOV pixelsPtr, EAX
		MOV bAlreadyFreed, 0

		CALL _bspCheck
		TEST EAX, EAX
		JNZ _bspOk

		CALL WtpCheck //WORLD MODULE
		TEST EAX, EAX
		JNZ _wtpOk

		CALL _fbgCheck //Field background module
		TEST EAX, EAX
		JNZ _fbgOk



	_original:
		PUSH DWORD PTR[EBP + 0x10]
			PUSH 0x1401
			PUSH 0x80E1
			PUSH 0
			PUSH ESI
			PUSH EDI
			PUSH 0x8058
			PUSH 0
			PUSH 0xDE1
			MOV EAX, ds_teximg
			MOV EAX, [EAX]
			CALL EAX
			_out :
		JMP _bspBackAdd1

			_wtpOk :
		//MOV EAX, OFFSET IMAGE_BASE
		//	MOV EAX, [EAX]
		//	PUSH EAX
		//	PUSH DS_FREE
		//	CALL GetAddress
		//	MOV EBX, EAX
	//		POP EAX
	//		ADD EAX, EBX
			

			PUSH DWORD PTR[EBP + 0x10]
			MOV EAX, ds_free
			MOV EAX, [EAX]
			CALL EAX
			MOV bAlreadyFreed, 1
			CALL WtpGl
			JMP _out

			JMP _original

			_bspOk :
			PUSH DWORD PTR[EBP + 0x10]
				MOV EAX, ds_free
				MOV EAX, [EAX]
				CALL EAX
				MOV bAlreadyFreed, 1

				CALL _bspGl
				MOV DWORD PTR[EBP + 0x8], EAX // the texture the engine keeps for the page
				JMP _out

			_fbgOk: //FIELD BACKGROUND
			PUSH DWORD PTR[EBP + 0x10]
			MOV EAX, ds_free
			MOV EAX, [EAX]
			CALL EAX
			MOV bAlreadyFreed, 1
			CALL FbgGl
			JMP _out

	}
}

__declspec(naked) void _bspFree()
{
	__asm
	{
		CMP bAlreadyFreed, 1
		JE _out
		push   DWORD PTR[ebp + 0x10]
		MOV EAX, ds_free
		MOV EAX, [EAX]
		CALL EAX
		_out :
		JMP _bspBackAdd2
	}

}

void ApplyBattleFieldPatch()
{
	OutputDebug("Applying battle field patch\n");
	ds_free = (DWORD**)(IMAGE_BASE + GetAddress(DS_FREE));
	ds_teximg = (DWORD**)(IMAGE_BASE + GetAddress(DS_TEXIMG));
	OutputDebug("ApplyBattleFieldPatch():ds_free is at: %08X and ds_teximg is at: %08X\n", ds_free, ds_teximg);
	// After the upload the engine takes the texture's name from [EBP+8] (FFVIII_EFIGS.dll+0x1573FA1: MOV ESI,[EBP+8];
	// PUSH [EBP+0x10], before it frees the pixels and stores the name): read before the hook goes in.
	const unsigned char nameReadBack[]{ 0x8B, 0x75, 0x08, 0xFF, 0x75, 0x10 };
	keptEngine = std::memcmp(reinterpret_cast<const void*>(IMAGE_BASE + GetAddress(_BSPBACKADD1) + 0x52), nameReadBack,
		sizeof nameReadBack) == 0;
	OutputDebug("ApplyBattleFieldPatch(): stage pictures stay loaded: %s\n", keptEngine ? "yes" : "no, another engine");
	_bspBackAdd1 = (DWORD)InjectJMP(IMAGE_BASE + GetAddress(_BSPBACKADD1), (DWORD)_bsp, 38);
	_bspBackAdd2 = (DWORD)InjectJMP(IMAGE_BASE + GetAddress(_BSPBACKADD2), (DWORD)_bspFree, 9);

	//fixes balamb low-res and library low-res for example @ 15.08.2022
	DWORD bgPatchWidth = IMAGE_BASE + GetAddress(BGRESPATCH1);
	DWORD bgPatchHeight = IMAGE_BASE + GetAddress(BGRESPATCH1) + 0xC;
	ModPage(bgPatchWidth, 1);
	ModPage(bgPatchHeight, 1);
	*(BYTE*)bgPatchWidth = 0xE0; //SHL instead of SHR
	*(BYTE*)bgPatchHeight = 0xE0; //SHL instead of SHR

	//this disables textureLimit for resolution
	InjectJMP(IMAGE_BASE + GetAddress(BATTLEJMPPATCH1), (DWORD)(IMAGE_BASE + GetAddress(BATTLEJMPPATCH2)), 6);
}
#undef CRASHLOG