//******************************************************************************
//
// This file is part of the OpenHoldem project
//    Source code:           https://github.com/OpenHoldem/openholdembot/
//    Forums:                http://www.maxinmontreal.com/forums/index.php
//    Licensed under GPL v3: http://www.gnu.org/licenses/gpl.html
//
//******************************************************************************
//
// Purpose: Optional capturing of poker-clients that draw with the graphics-card,
//   see capturedll.h
//
// Why GetDC() + BitBlt() is not enough (tested on Windows 10 22H2):
//   * Such clients hand their frames directly to the desktop window manager
//     (flip-model swapchain) and never draw into the GDI-bitmap of their window.
//   * Windows creates this bitmap when GDI reads the window for the first time
//     and fills it with whatever the screen shows at this position,
//     even if that is another window which covers the table.
//   * Afterwards nobody updates it. BitBlt() still succeeds, but always returns
//     the same old picture. Moving the table changes nothing, resizing it
//     only copies the old picture and fills the new area with black.
//   * This does not depend on the graphics-card: the same test-window
//     with a classic swapchain (blt-model) can be read by GDI without problems.
//
// How it works:
//   * Windows delivers a frame whenever the table gets redrawn. The handler only
//     keeps the newest one (CNewestFrame), so UpdateCapture() never has to wait for it.
//   * UpdateCapture() copies the client-area of this frame into a bitmap
//     that is selected into our memory-DC (CWindowCapture).
//   * The title-bar is in this bitmap too, above the client-area at negative
//     y-coordinates. Some clients draw blinds and game-type there,
//     but don't tell them to GetWindowText().
//
//******************************************************************************

#include "stdafx.h"
#include "capturedll.h"

#include "CWindowCapture.h"

static SRWLOCK capture_lock = SRWLOCK_INIT;
static CWindowCapture *p_capture = NULL;

HDC StartCapture(HWND hwnd) {
  AcquireSRWLockExclusive(&capture_lock);
  // WinRT without (un)initializing COM for the threads of OpenHoldem
  static CO_MTA_USAGE_COOKIE mta = NULL;
  if (mta == NULL) CoIncrementMTAUsage(&mta);
  delete p_capture;
  p_capture = new CWindowCapture(hwnd);
  p_capture->Update();
  HDC result = p_capture->dc();
  ReleaseSRWLockExclusive(&capture_lock);
  return result;
}

void UpdateCapture() {
  AcquireSRWLockExclusive(&capture_lock);
  if (p_capture != NULL) p_capture->Update();
  ReleaseSRWLockExclusive(&capture_lock);
}

void StopCapture() {
  AcquireSRWLockExclusive(&capture_lock);
  delete p_capture;
  p_capture = NULL;
  ReleaseSRWLockExclusive(&capture_lock);
}
