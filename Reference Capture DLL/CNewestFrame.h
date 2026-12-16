//******************************************************************************
//
// This file is part of the OpenHoldem project
//    Source code:           https://github.com/OpenHoldem/openholdembot/
//    Forums:                http://www.maxinmontreal.com/forums/index.php
//    Licensed under GPL v3: http://www.gnu.org/licenses/gpl.html
//
//******************************************************************************
//
// Purpose: The newest frame of the captured window.
//   Shared with the handler, which gets executed by a thread of Windows
//   and might still be running when the capture already got stopped.
//
//******************************************************************************

#ifndef INC_CNEWESTFRAME_H
#define INC_CNEWESTFRAME_H

class CNewestFrame {
 public:
  CNewestFrame();
  ~CNewestFrame();
 public:
  void Set(IDirect3D11CaptureFrame *frame);
  ComPtr<IDirect3D11CaptureFrame> Get();
  void Clear();
  void WaitForNext();
  void Close();
 private:
  SRWLOCK _lock;
  HANDLE _frame_arrived;
  bool _closed;
  ComPtr<IDirect3D11CaptureFrame> _frame;
};

#endif // INC_CNEWESTFRAME_H
