#pragma once

#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>

#include <atomic>

// Copies the game's back buffer before Nexus draws its UI and shows it in a
// separate "GW2 Clean Feed" window that OBS can capture with window capture.
class CleanFeed
{
public:
	using LogFn = void (*)(int aLevel, const char* aMessage);

	void Init(HMODULE aModule, LogFn aLog);
	void Shutdown();

	// Copies the current back buffer to the feed. Called on the render thread.
	void Capture(IDXGISwapChain* aGameSwapChain);

	void SetEnabled(bool aEnabled) { Enabled = aEnabled; }
	bool IsEnabled() const { return Enabled; }

private:
	bool EnsureWindow(UINT aWidth, UINT aHeight);
	bool EnsureSwapChain(ID3D11Device* aDevice, const D3D11_TEXTURE2D_DESC& aDesc);
	void ReleaseSwapChain();

	static DWORD WINAPI WindowThreadProc(LPVOID aParam);
	static LRESULT CALLBACK WndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);

	void Log(int aLevel, const char* aFmt, ...);

	HMODULE            Module        = nullptr;
	LogFn              LogCallback   = nullptr;
	std::atomic<bool>  Enabled       { true };

	// Window (owned by its own thread so it always pumps messages)
	HANDLE             WindowThread  = nullptr;
	HANDLE             WindowReady   = nullptr;
	std::atomic<HWND>  Window        { nullptr };
	UINT               WindowWidth   = 0;
	UINT               WindowHeight  = 0;

	// Feed swap chain (same device as the game)
	ID3D11Device*        Device      = nullptr;
	ID3D11DeviceContext* Context     = nullptr;
	IDXGISwapChain1*     SwapChain   = nullptr;
	UINT                 FeedWidth   = 0;
	UINT                 FeedHeight  = 0;
	DXGI_FORMAT          FeedFormat  = DXGI_FORMAT_UNKNOWN;
	DXGI_FORMAT          SourceFormat = DXGI_FORMAT_UNKNOWN;
	bool                 FlipModel   = true;

	// Back off after failures so a broken setup doesn't retry every frame.
	ULONGLONG            RetryAfterTick = 0;
	bool                 LoggedActive   = false;
};
