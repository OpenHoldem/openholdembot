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

#ifndef INC_CWINDOWCAPTURE_H
#define INC_CWINDOWCAPTURE_H

#include "CNewestFrame.h"

class CWindowCapture {
 public:
  CWindowCapture(HWND hwnd);
  ~CWindowCapture();
 public:
  void Update();
  HDC dc() const;
 private:
  bool Open();
  void Close();
  void AdaptBitmapToTable();
  bool CopyNewestFrame();
  void Blacken();
 private:
  HWND _hwnd;
  // What OpenHoldem gets to see
  HDC _dc;
  HBITMAP _bitmap;
  HGDIOBJ _original_bitmap;
  DWORD *_pixels;
  int _width;
  int _height;
  int _title_height;  // Included in _height
 private:
  ComPtr<ID3D11Device> _device;
  ComPtr<ID3D11DeviceContext> _context;
  ComPtr<ID3D11Texture2D> _client_area;
  ComPtr<IDirect3DDevice> _winrt_device;
  ComPtr<IDirect3D11CaptureFramePool> _frame_pool;
  ComPtr<IGraphicsCaptureSession> _session;
  std::shared_ptr<CNewestFrame> _newest_frame;
  EventRegistrationToken _token;
  SizeInt32 _frame_size;
};

#endif // INC_CWINDOWCAPTURE_H
