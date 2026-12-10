#include "displayhdr.h"

#include <QScreen>

#if defined(Q_OS_WIN)
#include <windows.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#endif

bool DisplaySupportsHdr(QWindow *window)
{
	if(!window || !window->screen())
		return false;
#if defined(Q_OS_MACOS)
	return chiaki_mac_display_supports_hdr(window->screen()->name().toUtf8().constData());
#elif defined(Q_OS_WIN)
	using Microsoft::WRL::ComPtr;
	ComPtr<IDXGIFactory1> factory;
	if(FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))
		return false;
	// Screens are matched by monitor, since Qt names them for people and DXGI for GDI
	const HMONITOR monitor = MonitorFromWindow(reinterpret_cast<HWND>(window->winId()), MONITOR_DEFAULTTONEAREST);
	ComPtr<IDXGIAdapter1> adapter;
	for(UINT a = 0; factory->EnumAdapters1(a, &adapter) != DXGI_ERROR_NOT_FOUND; a++)
	{
		ComPtr<IDXGIOutput> output;
		for(UINT o = 0; adapter->EnumOutputs(o, &output) != DXGI_ERROR_NOT_FOUND; o++)
		{
			ComPtr<IDXGIOutput6> output6;
			DXGI_OUTPUT_DESC1 desc = {};
			if(SUCCEEDED(output.As(&output6)) && SUCCEEDED(output6->GetDesc1(&desc)) && desc.Monitor == monitor)
				return desc.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
		}
	}
	return false;
#else
	return false;
#endif
}
