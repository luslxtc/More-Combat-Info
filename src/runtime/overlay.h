#pragma once
#include <d3d11.h>

namespace LabRuntime::Prototype {

void observeSwapChain(IDXGISwapChain* chain) noexcept;
#ifdef LAB_OVERLAY_TEST
void configureOverlayForTest();
void inspectOverlayForTest(bool& initialized,bool& stopped);
void stopOverlayForTest();
#endif
}
