#include "CleanFeed.h"

#include <cstdarg>
#include <cstdio>

namespace
{
	constexpr const wchar_t* kWindowClass = L"GW2CleanFeedWindow";
	constexpr const wchar_t* kWindowTitle = L"GW2 Clean Feed";
	constexpr UINT           kMsgQuit     = WM_APP + 1;
	constexpr ULONGLONG      kRetryMs     = 5000;

	// Log levels match Nexus's ELogLevel.
	constexpr int LL_Critical = 1;
	constexpr int LL_Warning  = 2;
	constexpr int LL_Info     = 3;

	template <typename T>
	void SafeRelease(T*& aPtr)
	{
		if (aPtr) { aPtr->Release(); aPtr = nullptr; }
	}

	// Flip-model swap chains only accept a few non-sRGB formats. Copying between
	// formats of the same family (e.g. *_UNORM_SRGB -> *_UNORM) is allowed.
	DXGI_FORMAT ToFlipFormat(DXGI_FORMAT aFormat)
	{
		switch (aFormat)
		{
		case DXGI_FORMAT_R8G8B8A8_UNORM:
		case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
		case DXGI_FORMAT_R8G8B8A8_TYPELESS:
			return DXGI_FORMAT_R8G8B8A8_UNORM;
		case DXGI_FORMAT_B8G8R8A8_UNORM:
		case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
		case DXGI_FORMAT_B8G8R8A8_TYPELESS:
			return DXGI_FORMAT_B8G8R8A8_UNORM;
		case DXGI_FORMAT_R10G10B10A2_UNORM:
		case DXGI_FORMAT_R10G10B10A2_TYPELESS:
			return DXGI_FORMAT_R10G10B10A2_UNORM;
		case DXGI_FORMAT_R16G16B16A16_FLOAT:
		case DXGI_FORMAT_R16G16B16A16_TYPELESS:
			return DXGI_FORMAT_R16G16B16A16_FLOAT;
		default:
			return DXGI_FORMAT_UNKNOWN;
		}
	}

	CleanFeed* g_Instance = nullptr;
}

void CleanFeed::Log(int aLevel, const char* aFmt, ...)
{
	if (!LogCallback) { return; }
	char buffer[512];
	va_list args;
	va_start(args, aFmt);
	vsnprintf(buffer, sizeof(buffer), aFmt, args);
	va_end(args);
	LogCallback(aLevel, buffer);
}

void CleanFeed::Init(HMODULE aModule, LogFn aLog)
{
	Module      = aModule;
	LogCallback = aLog;
	g_Instance  = this;
}

void CleanFeed::Shutdown()
{
	ReleaseSwapChain();

	if (WindowThread)
	{
		HWND hwnd = Window.load();
		if (hwnd) { PostMessageW(hwnd, kMsgQuit, 0, 0); }
		WaitForSingleObject(WindowThread, 2000);
		CloseHandle(WindowThread);
		WindowThread = nullptr;
	}
	if (WindowReady) { CloseHandle(WindowReady); WindowReady = nullptr; }

	UnregisterClassW(kWindowClass, Module);
	g_Instance = nullptr;
}

///----------------------------------------------------------------------------------------------------
/// Window
///----------------------------------------------------------------------------------------------------

LRESULT CALLBACK CleanFeed::WndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	switch (uMsg)
	{
	case WM_CLOSE:
		// Closing the feed window by accident would kill the stream source.
		// It goes away when the addon unloads or the game closes.
		return 0;
	case WM_ERASEBKGND:
		return 1;
	case kMsgQuit:
		DestroyWindow(hWnd);
		return 0;
	case WM_DESTROY:
		PostQuitMessage(0);
		return 0;
	}
	return DefWindowProcW(hWnd, uMsg, wParam, lParam);
}

DWORD WINAPI CleanFeed::WindowThreadProc(LPVOID aParam)
{
	CleanFeed* self = static_cast<CleanFeed*>(aParam);

	WNDCLASSEXW wc{};
	wc.cbSize        = sizeof(wc);
	wc.lpfnWndProc   = &CleanFeed::WndProc;
	wc.hInstance     = self->Module;
	wc.hCursor       = LoadCursor(nullptr, IDC_ARROW);
	wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
	wc.lpszClassName = kWindowClass;
	RegisterClassExW(&wc);

	DWORD style = WS_OVERLAPPEDWINDOW;
	RECT rect{ 0, 0, (LONG)self->WindowWidth, (LONG)self->WindowHeight };
	AdjustWindowRect(&rect, style, FALSE);

	HWND hwnd = CreateWindowExW(
		WS_EX_APPWINDOW, kWindowClass, kWindowTitle, style,
		CW_USEDEFAULT, CW_USEDEFAULT, rect.right - rect.left, rect.bottom - rect.top,
		nullptr, nullptr, self->Module, nullptr);

	if (hwnd)
	{
		// Show without taking focus away from the game.
		ShowWindow(hwnd, SW_SHOWNOACTIVATE);
	}
	self->Window.store(hwnd);
	SetEvent(self->WindowReady);

	if (!hwnd) { return 1; }

	MSG msg;
	while (GetMessageW(&msg, nullptr, 0, 0) > 0)
	{
		TranslateMessage(&msg);
		DispatchMessageW(&msg);
	}
	self->Window.store(nullptr);
	return 0;
}

bool CleanFeed::EnsureWindow(UINT aWidth, UINT aHeight)
{
	if (Window.load()) { return true; }
	if (WindowThread) { return false; } // still starting, or failed earlier

	WindowWidth  = aWidth;
	WindowHeight = aHeight;
	WindowReady  = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	WindowThread = CreateThread(nullptr, 0, &CleanFeed::WindowThreadProc, this, 0, nullptr);
	if (!WindowThread)
	{
		Log(LL_Critical, "Could not start the Clean Feed window thread.");
		return false;
	}

	// Wait briefly; if the window isn't ready yet, try again next frame.
	WaitForSingleObject(WindowReady, 100);
	if (!Window.load())
	{
		Log(LL_Warning, "Clean Feed window is not ready yet.");
		return false;
	}
	Log(LL_Info, "Created the \"GW2 Clean Feed\" window (%ux%u). Capture it in OBS with Window Capture.", aWidth, aHeight);
	return true;
}

///----------------------------------------------------------------------------------------------------
/// Swap chain
///----------------------------------------------------------------------------------------------------

void CleanFeed::ReleaseSwapChain()
{
	// No ClearState here: Context is the game's own immediate context.
	SafeRelease(SwapChain);
	SafeRelease(Context);
	SafeRelease(Device);
	FeedWidth = FeedHeight = 0;
	FeedFormat = SourceFormat = DXGI_FORMAT_UNKNOWN;
}

bool CleanFeed::EnsureSwapChain(ID3D11Device* aDevice, const D3D11_TEXTURE2D_DESC& aDesc)
{
	if (SwapChain && Device == aDevice &&
		FeedWidth == aDesc.Width && FeedHeight == aDesc.Height && SourceFormat == aDesc.Format)
	{
		return true;
	}

	// Recreate instead of calling ResizeBuffers: Nexus hooks ResizeBuffers for
	// the game's swap chain, and we don't want to go through that hook.
	ReleaseSwapChain();

	HWND hwnd = Window.load();
	if (!hwnd) { return false; }

	IDXGIDevice*   dxgiDevice  = nullptr;
	IDXGIAdapter*  dxgiAdapter = nullptr;
	IDXGIFactory2* factory     = nullptr;

	bool ok = false;
	do
	{
		if (FAILED(aDevice->QueryInterface(__uuidof(IDXGIDevice), (void**)&dxgiDevice))) { break; }
		if (FAILED(dxgiDevice->GetAdapter(&dxgiAdapter))) { break; }
		if (FAILED(dxgiAdapter->GetParent(__uuidof(IDXGIFactory2), (void**)&factory)))
		{
			Log(LL_Critical, "IDXGIFactory2 is not available; Clean Feed needs DXGI 1.2 or newer.");
			break;
		}

		DXGI_SWAP_CHAIN_DESC1 desc{};
		desc.Width            = aDesc.Width;
		desc.Height           = aDesc.Height;
		desc.SampleDesc.Count = 1;
		desc.BufferUsage      = DXGI_USAGE_RENDER_TARGET_OUTPUT;
		desc.Scaling          = DXGI_SCALING_STRETCH;
		desc.AlphaMode        = DXGI_ALPHA_MODE_IGNORE;

		DXGI_FORMAT flipFormat = ToFlipFormat(aDesc.Format);
		HRESULT hr = E_FAIL;
		if (flipFormat != DXGI_FORMAT_UNKNOWN)
		{
			desc.Format      = flipFormat;
			desc.BufferCount = 2;
			desc.SwapEffect  = DXGI_SWAP_EFFECT_FLIP_DISCARD;
			hr = factory->CreateSwapChainForHwnd(aDevice, hwnd, &desc, nullptr, nullptr, &SwapChain);
			FlipModel = SUCCEEDED(hr);
		}
		if (FAILED(hr))
		{
			// Fall back to the old blt model with the game's exact format.
			desc.Format      = aDesc.Format;
			desc.BufferCount = 1;
			desc.SwapEffect  = DXGI_SWAP_EFFECT_DISCARD;
			hr = factory->CreateSwapChainForHwnd(aDevice, hwnd, &desc, nullptr, nullptr, &SwapChain);
			FlipModel = false;
		}
		if (FAILED(hr))
		{
			Log(LL_Critical, "Could not create the Clean Feed swap chain (hr=0x%08lX, format=%u).",
				(unsigned long)hr, (unsigned)aDesc.Format);
			break;
		}

		factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES);

		Device = aDevice;
		Device->AddRef();
		Device->GetImmediateContext(&Context);

		FeedWidth    = aDesc.Width;
		FeedHeight   = aDesc.Height;
		FeedFormat   = desc.Format;
		SourceFormat = aDesc.Format;
		ok = true;

		Log(LL_Info, "Clean Feed swap chain ready: %ux%u, format %u, %s model.",
			FeedWidth, FeedHeight, (unsigned)FeedFormat, FlipModel ? "flip" : "blt");
	} while (false);

	SafeRelease(factory);
	SafeRelease(dxgiAdapter);
	SafeRelease(dxgiDevice);

	if (!ok) { ReleaseSwapChain(); }
	return ok;
}

///----------------------------------------------------------------------------------------------------
/// Per frame
///----------------------------------------------------------------------------------------------------

void CleanFeed::OnPreRender(IDXGISwapChain* aGameSwapChain)
{
	if (!Enabled || !aGameSwapChain) { return; }
	if (RetryAfterTick && GetTickCount64() < RetryAfterTick) { return; }
	RetryAfterTick = 0;

	ID3D11Texture2D* backBuffer = nullptr;
	if (FAILED(aGameSwapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&backBuffer)) || !backBuffer)
	{
		return;
	}

	ID3D11Device* device = nullptr;
	backBuffer->GetDevice(&device);

	D3D11_TEXTURE2D_DESC bbDesc{};
	backBuffer->GetDesc(&bbDesc);

	do
	{
		if (!device || bbDesc.Width == 0 || bbDesc.Height == 0) { break; }

		if (!EnsureWindow(bbDesc.Width, bbDesc.Height)) { break; }

		if (!EnsureSwapChain(device, bbDesc))
		{
			RetryAfterTick = GetTickCount64() + kRetryMs;
			break;
		}

		ID3D11Texture2D* feedBuffer = nullptr;
		if (FAILED(SwapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&feedBuffer)) || !feedBuffer)
		{
			break;
		}

		if (bbDesc.SampleDesc.Count > 1)
		{
			Context->ResolveSubresource(feedBuffer, 0, backBuffer, 0, FeedFormat);
		}
		else
		{
			Context->CopyResource(feedBuffer, backBuffer);
		}
		feedBuffer->Release();

		// Present1, not Present: Nexus and other overlays hook Present and would
		// otherwise draw their UI onto the feed too.
		DXGI_PRESENT_PARAMETERS params{};
		UINT flags = FlipModel ? DXGI_PRESENT_DO_NOT_WAIT : 0;
		HRESULT hr = SwapChain->Present1(0, flags, &params);

		if (hr == DXGI_ERROR_WAS_STILL_DRAWING)
		{
			break; // OBS/compositor is behind; skip this frame rather than stall the game.
		}
		if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET)
		{
			Log(LL_Warning, "Device lost; recreating the Clean Feed swap chain.");
			ReleaseSwapChain();
			RetryAfterTick = GetTickCount64() + kRetryMs;
			break;
		}
		if (FAILED(hr))
		{
			Log(LL_Warning, "Clean Feed Present1 failed (hr=0x%08lX).", (unsigned long)hr);
			ReleaseSwapChain();
			RetryAfterTick = GetTickCount64() + kRetryMs;
			break;
		}

		if (!LoggedActive)
		{
			Log(LL_Info, "Clean Feed is running. In OBS, use Window Capture on \"GW2 Clean Feed\" and don't minimise that window.");
			LoggedActive = true;
		}
	} while (false);

	SafeRelease(device);
	backBuffer->Release();
}
