#pragma once

#include <windows.h>
#include <dxgi.h>

// Hooks IDXGISwapChain::Present by replacing its entry in the swap chain's
// vtable. Code hooks (MinHook/Detours/retour, used by Nexus, arcdps, axidps and
// the Linux DX11 overlay) patch the start of the Present function itself. A
// vtable entry is read before that function is ever entered, so our callback
// runs before every one of those hooks, no matter who loaded first.
namespace PresentHook
{
	using Callback = void (*)(IDXGISwapChain* aSwapChain);
	using LogFn    = void (*)(int aLevel, const char* aMessage);

	// Installs the hook on the vtable used by aSwapChain. Safe to call again.
	bool Install(IDXGISwapChain* aSwapChain, Callback aCallback, LogFn aLog);

	// The swap chain the game presents to. Only its Presents trigger the callback.
	void SetTarget(IDXGISwapChain* aSwapChain);

	bool IsInstalled();

	// Checks the vtable entry is still ours; logs once if something replaced it.
	void Check();

	// Restores the vtable entry if it is still ours.
	void Uninstall();

	// Logs what the Present function chain looks like (which modules hook it).
	void LogChain(IDXGISwapChain* aSwapChain);
}
