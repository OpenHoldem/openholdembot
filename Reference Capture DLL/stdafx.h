//******************************************************************************
//
// This file is part of the OpenHoldem project
//    Source code:           https://github.com/OpenHoldem/openholdembot/
//    Forums:                http://www.maxinmontreal.com/forums/index.php
//    Licensed under GPL v3: http://www.gnu.org/licenses/gpl.html
//
//******************************************************************************
//
// Purpose: Headers of Windows, common for all files of this DLL.
//
// Uses the WinRT ABI and WRL instead of C++/WinRT: this compiles with VS 2015.
// Needs the Windows 10 SDK (18362 or later).
//
//******************************************************************************

#ifndef INC_STDAFX_H
#define INC_STDAFX_H

#if (_MSC_VER < 1910)
// Missing in VS 2015, but used by <wchar.h> of the newer Windows 10 SDKs.
// Same operation, just another name.
#include <emmintrin.h>
#define _mm_loadu_si64(address) _mm_loadl_epi64((__m128i const*)(address))
#endif

#include <windows.h>
#include <d3d11_4.h>
#include <dwmapi.h>
#include <memory>
#include <roapi.h>
#include <string.h>
#include <wrl.h>
#include <windows.graphics.capture.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>

using namespace Microsoft::WRL;
using namespace ABI::Windows::Foundation;
using namespace ABI::Windows::Graphics;
using namespace ABI::Windows::Graphics::Capture;
using namespace ABI::Windows::Graphics::DirectX;
using namespace ABI::Windows::Graphics::DirectX::Direct3D11;
using ::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess;

#endif // INC_STDAFX_H
