//******************************************************************************
//
// This file is part of the OpenHoldem project
//    Source code:           https://github.com/OpenHoldem/openholdembot/
//    Forums:                http://www.maxinmontreal.com/forums/index.php
//    Licensed under GPL v3: http://www.gnu.org/licenses/gpl.html
//
//******************************************************************************
//
// Purpose: The newest frame of the captured window, see CNewestFrame.h
//
//******************************************************************************

#include "stdafx.h"
#include "CNewestFrame.h"

// Maximum time to wait, only at the start and after the table changed its size
const int kMaxMillisecondsToFirstFrame = 1000;

CNewestFrame::CNewestFrame() {
  InitializeSRWLock(&_lock);
  _frame_arrived = CreateEvent(NULL, FALSE, FALSE, NULL);
  _closed = false;
}

CNewestFrame::~CNewestFrame() {
  CloseHandle(_frame_arrived);
}

// A released frame returns to the frame-pool and needs the lock of the pool.
// Windows holds this lock when it calls Set(), so we must never release a frame
// while we hold our own lock: the old frame gets released at the end of the function.
void CNewestFrame::Set(IDirect3D11CaptureFrame *frame) {
  ComPtr<IDirect3D11CaptureFrame> old_frame = frame;
  AcquireSRWLockExclusive(&_lock);
  if (!_closed) _frame.Swap(old_frame);
  ReleaseSRWLockExclusive(&_lock);
  SetEvent(_frame_arrived);
}

ComPtr<IDirect3D11CaptureFrame> CNewestFrame::Get() {
  AcquireSRWLockShared(&_lock);
  ComPtr<IDirect3D11CaptureFrame> result = _frame;
  ReleaseSRWLockShared(&_lock);
  return result;
}

void CNewestFrame::Clear() {
  ComPtr<IDirect3D11CaptureFrame> old_frame;
  AcquireSRWLockExclusive(&_lock);
  _frame.Swap(old_frame);
  ResetEvent(_frame_arrived);
  ReleaseSRWLockExclusive(&_lock);
}

void CNewestFrame::WaitForNext() {
  WaitForSingleObject(_frame_arrived, kMaxMillisecondsToFirstFrame);
}

void CNewestFrame::Close() {
  ComPtr<IDirect3D11CaptureFrame> old_frame;
  AcquireSRWLockExclusive(&_lock);
  _closed = true;
  _frame.Swap(old_frame);
  ReleaseSRWLockExclusive(&_lock);
}
