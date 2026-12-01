#include <windows.h>
#include <cstring>

#include "Nexus.h"
#include "CleanFeed.h"

#ifndef CLEANFEED_VERSION_MAJOR
#define CLEANFEED_VERSION_MAJOR 0
#define CLEANFEED_VERSION_MINOR 1
#define CLEANFEED_VERSION_BUILD 0
#define CLEANFEED_VERSION_REVISION 0
#endif

namespace
{
	constexpr const char* kName          = "GW2 Clean Feed";
	constexpr const char* kKeybindToggle = "KB_CLEANFEED_TOGGLE";

	HMODULE           g_Module = nullptr;
	AddonAPI_t*       g_API    = nullptr;
	AddonDefinition_t g_Def{};
	CleanFeed         g_Feed;

	void NexusLog(int aLevel, const char* aMessage)
	{
		if (g_API && g_API->Log) { g_API->Log((ELogLevel)aLevel, kName, aMessage); }
	}

	void PreRender()
	{
		if (!g_API) { return; }
		g_Feed.OnPreRender(static_cast<IDXGISwapChain*>(g_API->SwapChain));
	}

	void OnToggle(const char* aIdentifier, bool aIsRelease)
	{
		if (aIsRelease || strcmp(aIdentifier, kKeybindToggle) != 0) { return; }
		g_Feed.SetEnabled(!g_Feed.IsEnabled());
		NexusLog(LOGL_INFO, g_Feed.IsEnabled() ? "Clean Feed resumed." : "Clean Feed paused (window keeps the last frame).");
	}

	void AddonLoad(AddonAPI_t* aApi)
	{
		g_API = aApi;
		g_Feed.Init(g_Module, &NexusLog);

		g_API->GUI_Register(RT_PreRender, &PreRender);
		g_API->InputBinds_RegisterWithString(kKeybindToggle, &OnToggle, "(null)");

		NexusLog(LOGL_INFO, "Loaded. A \"GW2 Clean Feed\" window will open with the game image and no addons.");
	}

	void AddonUnload()
	{
		if (g_API)
		{
			g_API->GUI_Deregister(&PreRender);
			g_API->InputBinds_Deregister(kKeybindToggle);
		}
		g_Feed.Shutdown();
		g_API = nullptr;
	}
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID)
{
	if (ul_reason_for_call == DLL_PROCESS_ATTACH)
	{
		g_Module = hModule;
		DisableThreadLibraryCalls(hModule);
	}
	return TRUE;
}

extern "C" __declspec(dllexport) AddonDefinition_t* GetAddonDef()
{
	g_Def.Signature   = 0xA3E1C0F5; // random, unlisted addon
	g_Def.APIVersion  = NEXUS_API_VERSION;
	g_Def.Name        = kName;
	g_Def.Version     = { CLEANFEED_VERSION_MAJOR, CLEANFEED_VERSION_MINOR, CLEANFEED_VERSION_BUILD, CLEANFEED_VERSION_REVISION };
	g_Def.Author      = "Turbotylar";
	g_Def.Description = "Gives OBS a clean copy of the game with all addons hidden, in a separate \"GW2 Clean Feed\" window. Works on Windows and Linux (Proton).";
	g_Def.Load        = &AddonLoad;
	g_Def.Unload      = &AddonUnload;
	g_Def.Flags       = AF_None;
	g_Def.Provider    = UP_GitHub;
	g_Def.UpdateLink  = "https://github.com/NexusMyBeloved/GW2CleanFeed";
	return &g_Def;
}
