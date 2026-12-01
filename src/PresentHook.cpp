#include "PresentHook.h"

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace
{
	constexpr int    LL_Warning     = 2;
	constexpr int    LL_Info        = 3;
	constexpr size_t kPresentSlot   = 8; // IUnknown(3) + IDXGIObject(4) + IDXGIDeviceSubObject(1)

	using PresentFn = HRESULT (STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);

	PresentHook::Callback          g_Callback  = nullptr;
	PresentHook::LogFn             g_Log       = nullptr;
	void**                         g_VTable    = nullptr;
	PresentFn                      g_Original  = nullptr;
	std::atomic<IDXGISwapChain*>   g_Target    { nullptr };
	bool                           g_LostWarned = false;
	thread_local bool              t_InHook    = false;

	void Log(int aLevel, const char* aFmt, ...)
	{
		if (!g_Log) { return; }
		char buffer[512];
		va_list args;
		va_start(args, aFmt);
		vsnprintf(buffer, sizeof(buffer), aFmt, args);
		va_end(args);
		g_Log(aLevel, buffer);
	}

	HRESULT STDMETHODCALLTYPE HookedPresent(IDXGISwapChain* aSwapChain, UINT aSyncInterval, UINT aFlags)
	{
		// Test presents (DXGI_PRESENT_TEST) don't show a frame; skip them.
		if (!t_InHook && g_Callback && aSwapChain == g_Target.load() && !(aFlags & DXGI_PRESENT_TEST))
		{
			t_InHook = true;
			g_Callback(aSwapChain);
			t_InHook = false;
		}
		return g_Original(aSwapChain, aSyncInterval, aFlags);
	}

	bool WriteSlot(void** aSlot, void* aValue)
	{
		DWORD oldProtect = 0;
		if (!VirtualProtect(aSlot, sizeof(void*), PAGE_READWRITE, &oldProtect)) { return false; }
		*aSlot = aValue;
		DWORD unused = 0;
		VirtualProtect(aSlot, sizeof(void*), oldProtect, &unused);
		FlushInstructionCache(GetCurrentProcess(), aSlot, sizeof(void*));
		return true;
	}

	void ModuleName(const void* aAddress, char* aOut, size_t aSize)
	{
		HMODULE module = nullptr;
		if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
			(LPCSTR)aAddress, &module) && module)
		{
			char path[MAX_PATH]{};
			GetModuleFileNameA(module, path, MAX_PATH);
			const char* name = strrchr(path, '\\');
			snprintf(aOut, aSize, "%s", name ? name + 1 : path);
		}
		else
		{
			snprintf(aOut, aSize, "(no module)");
		}
	}

	// Follows a jmp at the start of a function, if there is one.
	const BYTE* FollowJump(const BYTE* aCode)
	{
		MEMORY_BASIC_INFORMATION mbi{};
		if (!VirtualQuery(aCode, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) { return nullptr; }

		if (aCode[0] == 0xE9) // jmp rel32
		{
			int32_t rel = 0;
			memcpy(&rel, aCode + 1, sizeof(rel));
			return aCode + 5 + rel;
		}
		if (aCode[0] == 0xFF && aCode[1] == 0x25) // jmp [rip+rel32]
		{
			int32_t rel = 0;
			memcpy(&rel, aCode + 2, sizeof(rel));
			const BYTE* const* slot = (const BYTE* const*)(aCode + 6 + rel);
			if (!VirtualQuery(slot, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) { return nullptr; }
			return *slot;
		}
		if (aCode[0] == 0x48 && aCode[1] == 0xB8 && aCode[10] == 0xFF && aCode[11] == 0xE0) // mov rax, imm64; jmp rax
		{
			const BYTE* target = nullptr;
			memcpy(&target, aCode + 2, sizeof(target));
			return target;
		}
		return nullptr;
	}
}

bool PresentHook::Install(IDXGISwapChain* aSwapChain, Callback aCallback, LogFn aLog)
{
	g_Callback = aCallback;
	g_Log      = aLog;
	if (!aSwapChain) { return false; }

	void** vtable = *reinterpret_cast<void***>(aSwapChain);
	if (g_VTable == vtable && vtable[kPresentSlot] == (void*)&HookedPresent) { return true; }
	if (g_VTable && g_VTable != vtable)
	{
		Log(LL_Warning, "The game's swap chain uses a different vtable than before; not re-hooking.");
		return false;
	}

	PresentFn current = (PresentFn)vtable[kPresentSlot];
	if ((void*)current == (void*)&HookedPresent) { return true; }

	g_Original = current;
	g_VTable   = vtable;
	SetTarget(aSwapChain);

	if (!WriteSlot(&vtable[kPresentSlot], (void*)&HookedPresent))
	{
		Log(LL_Warning, "Could not write the swap chain vtable (error %lu).", GetLastError());
		g_VTable   = nullptr;
		g_Original = nullptr;
		return false;
	}

	char module[MAX_PATH];
	ModuleName((void*)current, module, sizeof(module));
	Log(LL_Info, "Hooked Present ahead of all other hooks (vtable previously pointed into %s).", module);
	return true;
}

void PresentHook::SetTarget(IDXGISwapChain* aSwapChain)
{
	g_Target.store(aSwapChain);
}

bool PresentHook::IsInstalled()
{
	return g_VTable && g_VTable[kPresentSlot] == (void*)&HookedPresent;
}

void PresentHook::Check()
{
	if (!g_VTable || g_LostWarned) { return; }
	if (g_VTable[kPresentSlot] != (void*)&HookedPresent)
	{
		char module[MAX_PATH];
		ModuleName(g_VTable[kPresentSlot], module, sizeof(module));
		Log(LL_Warning, "Something replaced our Present vtable hook (now points into %s). Addons drawn by it may show on the feed.", module);
		g_LostWarned = true;
	}
}

void PresentHook::Uninstall()
{
	if (g_VTable && g_VTable[kPresentSlot] == (void*)&HookedPresent && g_Original)
	{
		WriteSlot(&g_VTable[kPresentSlot], (void*)g_Original);
	}
	g_Callback = nullptr;
	g_Target.store(nullptr);
}

void PresentHook::LogChain(IDXGISwapChain* aSwapChain)
{
	if (!aSwapChain) { return; }

	void** vtable = *reinterpret_cast<void***>(aSwapChain);
	const BYTE* code = (const BYTE*)vtable[kPresentSlot];
	if ((void*)code == (void*)&HookedPresent) { code = (const BYTE*)g_Original; }

	char chain[1024] = "Present chain: ";
	for (int i = 0; i < 8 && code; i++)
	{
		char module[MAX_PATH];
		ModuleName(code, module, sizeof(module));
		size_t len = strlen(chain);
		snprintf(chain + len, sizeof(chain) - len, "%s%s", i ? " -> " : "", module);
		code = FollowJump(code);
	}
	Log(LL_Info, "%s", chain);
}
