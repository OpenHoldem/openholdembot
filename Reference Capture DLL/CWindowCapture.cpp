//******************************************************************************
//
// This file is part of the OpenHoldem project
//    Source code:           https://github.com/OpenHoldem/openholdembot/
//    Forums:                http://www.maxinmontreal.com/forums/index.php
//    Licensed under GPL v3: http://www.gnu.org/licenses/gpl.html
//
//******************************************************************************
//
// Purpose: Captures a window and provides its picture in a memory-DC,
//   see capturedll.cpp
//
//******************************************************************************

#include "stdafx.h"
#include "CWindowCapture.h"

// One frame in use, one waiting and one getting drawn
const int kNumberOfFrames = 3;

typedef ITypedEventHandler<Direct3D11CaptureFramePool*, IInspectable*> FrameHandler;

CWindowCapture::CWindowCapture(HWND hwnd) {
  _hwnd = hwnd;
  _dc = CreateCompatibleDC(NULL);
  _bitmap = NULL;
  _original_bitmap = NULL;
  _pixels = NULL;
  _width = 0;
  _height = 0;
  _title_height = 0;
  _token.value = 0;
}

CWindowCapture::~CWindowCapture() {
  Close();
  if (_bitmap != NULL) {
    SelectObject(_dc, _original_bitmap);
    DeleteObject(_bitmap);
  }
  DeleteDC(_dc);
}

HDC CWindowCapture::dc() const {
  return _dc;
}

bool CWindowCapture::Open() {
  // The window
  ComPtr<IGraphicsCaptureItemInterop> interop;
  ComPtr<IGraphicsCaptureItem> item;
  if (FAILED(RoGetActivationFactory(
      Wrappers::HStringReference(RuntimeClass_Windows_Graphics_Capture_GraphicsCaptureItem).Get(), IID_PPV_ARGS(&interop)))
      || FAILED(interop->CreateForWindow(_hwnd, IID_PPV_ARGS(&item)))
      || FAILED(item->get_Size(&_frame_size))) {
    return false;
  }
  // Graphics-card
  if (FAILED(D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
      NULL, 0, D3D11_SDK_VERSION, &_device, NULL, &_context))) {
    return false;
  }
  // Windows uses the same device in another thread
  ComPtr<ID3D11Multithread> multithread;
  if (SUCCEEDED(_context.As(&multithread))) multithread->SetMultithreadProtected(TRUE);
  ComPtr<IDXGIDevice> dxgi_device;
  ComPtr<IInspectable> inspectable;
  if (FAILED(_device.As(&dxgi_device))
      || FAILED(CreateDirect3D11DeviceFromDXGIDevice(dxgi_device.Get(), &inspectable))
      || FAILED(inspectable.As(&_winrt_device))) {
    return false;
  }
  // Frames
  ComPtr<IDirect3D11CaptureFramePoolStatics2> factory;
  if (FAILED(RoGetActivationFactory(
      Wrappers::HStringReference(RuntimeClass_Windows_Graphics_Capture_Direct3D11CaptureFramePool).Get(), IID_PPV_ARGS(&factory)))
      || FAILED(factory->CreateFreeThreaded(_winrt_device.Get(),
        DirectXPixelFormat_B8G8R8A8UIntNormalized, kNumberOfFrames, _frame_size, &_frame_pool))) {
    return false;
  }
  _newest_frame = std::make_shared<CNewestFrame>();
  std::shared_ptr<CNewestFrame> newest_frame = _newest_frame;
  auto on_frame = Callback<Implements<RuntimeClassFlags<ClassicCom>, FrameHandler, FtmBase>>(
    [newest_frame](IDirect3D11CaptureFramePool *frame_pool, IInspectable*) -> HRESULT {
      ComPtr<IDirect3D11CaptureFrame> frame;
      if (SUCCEEDED(frame_pool->TryGetNextFrame(&frame)) && frame) newest_frame->Set(frame.Get());
      return S_OK;
    });
  if (FAILED(_frame_pool->add_FrameArrived(on_frame.Get(), &_token))
      || FAILED(_frame_pool->CreateCaptureSession(item.Get(), &_session))) {
    return false;
  }
  // Like BitBlt(): without mouse-cursor
  ComPtr<IGraphicsCaptureSession2> session2;
  if (SUCCEEDED(_session.As(&session2))) session2->put_IsCursorCaptureEnabled(false);
  // Windows 11 only. Windows 10 always shows a yellow border
  // around the table, but this border is not part of the frames.
  ComPtr<IGraphicsCaptureSession3> session3;
  if (SUCCEEDED(_session.As(&session3))) session3->put_IsBorderRequired(false);
  if (FAILED(_session->StartCapture())) return false;
  _newest_frame->WaitForNext();
  return true;
}

void CWindowCapture::Close() {
  ComPtr<IClosable> closable;
  if (_newest_frame) _newest_frame->Close();
  if (_frame_pool && _token.value) _frame_pool->remove_FrameArrived(_token);
  if (_session && SUCCEEDED(_session.As(&closable))) closable->Close();
  if (_frame_pool && SUCCEEDED(_frame_pool.As(&closable))) closable->Close();
  _token.value = 0;
  _newest_frame.reset();
  _session.Reset();
  _frame_pool.Reset();
  _client_area.Reset();
  _winrt_device.Reset();
  _context.Reset();
  _device.Reset();
}

void CWindowCapture::AdaptBitmapToTable() {
  RECT client = {0};
  GetClientRect(_hwnd, &client);
  // Nothing to do if minimized or unchanged
  if ((client.right <= 0) || (client.bottom <= 0)) return;
  RECT window;
  POINT origin = {0, 0};
  if (FAILED(DwmGetWindowAttribute(_hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &window, sizeof(window)))
      || !ClientToScreen(_hwnd, &origin)) {
    return;
  }
  int title_height = max(origin.y - window.top, 0);
  int height = title_height + client.bottom;
  if ((client.right == _width) && (height == _height) && (title_height == _title_height)) return;
  BITMAPINFO info = {0};
  info.bmiHeader.biSize = sizeof(info.bmiHeader);
  info.bmiHeader.biWidth = client.right;
  info.bmiHeader.biHeight = -height;  // Top-down, like the frames
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  DWORD *pixels = NULL;
  HBITMAP bitmap = CreateDIBSection(NULL, &info, DIB_RGB_COLORS, (void**)&pixels, NULL, 0);
  if (bitmap == NULL) return;
  HGDIOBJ old_bitmap = SelectObject(_dc, bitmap);
  if (_bitmap == NULL) {
    _original_bitmap = old_bitmap;
  } else {
    DeleteObject(_bitmap);
  }
  _bitmap = bitmap;
  _pixels = pixels;
  _width = client.right;
  _height = height;
  _title_height = title_height;
  // (0, 0) stays the top-left corner of the client-area
  SetViewportOrgEx(_dc, 0, _title_height, NULL);
  _client_area.Reset();
}

void CWindowCapture::Blacken() {
  GdiFlush();
  if (_pixels != NULL) ZeroMemory(_pixels, _width * _height * sizeof(DWORD));
}

bool CWindowCapture::CopyNewestFrame() {
  if (!_session || (_pixels == NULL) || IsIconic(_hwnd)) return false;
  ComPtr<IDirect3D11CaptureFrame> frame = _newest_frame->Get();
  if (!frame) return false;
  SizeInt32 size;
  frame->get_ContentSize(&size);
  if ((size.Width != _frame_size.Width) || (size.Height != _frame_size.Height)) {
    // The table changed its size, the old frames don't fit any longer
    frame.Reset();
    _newest_frame->Clear();
    _frame_size = size;
    if (FAILED(_frame_pool->Recreate(_winrt_device.Get(),
        DirectXPixelFormat_B8G8R8A8UIntNormalized, kNumberOfFrames, size))) {
      return false;
    }
    _newest_frame->WaitForNext();
    frame = _newest_frame->Get();
    if (!frame) return false;
  }
  ComPtr<IDirect3DSurface> surface;
  ComPtr<IDirect3DDxgiInterfaceAccess> access;
  ComPtr<ID3D11Texture2D> whole_window;
  if (FAILED(frame->get_Surface(&surface)) || FAILED(surface.As(&access))
      || FAILED(access->GetInterface(IID_PPV_ARGS(&whole_window)))) {
    return false;
  }
  // The frame contains title-bar and borders too
  D3D11_TEXTURE2D_DESC description;
  whole_window->GetDesc(&description);
  RECT window;
  POINT origin = {0, 0};
  if (FAILED(DwmGetWindowAttribute(_hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &window, sizeof(window)))
      || !ClientToScreen(_hwnd, &origin)) {
    return false;
  }
  int left = origin.x - window.left;
  int top = origin.y - window.top - _title_height;
  // Does not fit if the display-scaling is not 100%
  if ((left < 0) || (top < 0)
      || (left + _width > (int)description.Width) || (top + _height > (int)description.Height)) {
    return false;
  }
  if (!_client_area) {
    description.Width = _width;
    description.Height = _height;
    description.MipLevels = 1;
    description.ArraySize = 1;
    description.Usage = D3D11_USAGE_STAGING;
    description.BindFlags = 0;
    description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    description.MiscFlags = 0;
    if (FAILED(_device->CreateTexture2D(&description, NULL, &_client_area))) return false;
  }
  D3D11_BOX box = {(UINT)left, (UINT)top, 0, (UINT)(left + _width), (UINT)(top + _height), 1};
  _context->CopySubresourceRegion(_client_area.Get(), 0, 0, 0, 0, whole_window.Get(), 0, &box);
  D3D11_MAPPED_SUBRESOURCE mapped;
  if (FAILED(_context->Map(_client_area.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return false;
  GdiFlush();
  for (int y = 0; y < _height; ++y) {
    memcpy(_pixels + y * _width, (BYTE*)mapped.pData + y * mapped.RowPitch, _width * sizeof(DWORD));
  }
  _context->Unmap(_client_area.Get(), 0);
  return true;
}

void CWindowCapture::Update() {
  // The graphics-card can get lost, e.g. when its driver gets updated
  if (_device && (_device->GetDeviceRemovedReason() != S_OK)) Close();
  if (!_session && !Open()) Close();
  AdaptBitmapToTable();
  if (!CopyNewestFrame()) Blacken();
}
