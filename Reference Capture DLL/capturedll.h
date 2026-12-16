//******************************************************************************
//
// This file is part of the OpenHoldem project
//    Source code:           https://github.com/OpenHoldem/openholdembot/
//    Forums:                http://www.maxinmontreal.com/forums/index.php
//    Licensed under GPL v3: http://www.gnu.org/licenses/gpl.html
//
//******************************************************************************
//
// Purpose: Optional capturing of poker-clients that draw with the graphics-card.
//   GetDC() + BitBlt() returns a black or frozen picture for such clients.
//   This DLL provides a memory-DC with the live picture of the table,
//   so that OpenHoldem can continue to BitBlt() as always.
//   Uses the official Windows.Graphics.Capture API,
//   requires Windows 10 version 1903 or later.
//
//******************************************************************************

#ifndef INC_CAPTUREDLL_H
#define INC_CAPTUREDLL_H

#include <windows.h>

// Starts capturing the client-area of a window, one window per process.
// The result can be used like GetDC(hwnd), but only as source of BitBlt().
// It stays valid until StopCapture() and must not be released or deleted.
typedef HDC (*start_capture_t)(HWND hwnd);
HDC StartCapture(HWND hwnd);

// Puts the newest picture into the DC, to be called once per heartbeat.
// Without current picture, e.g. if the table is minimized,
// the DC is completely black, it never contains an outdated picture.
typedef void (*update_capture_t)();
void UpdateCapture();

typedef void (*stop_capture_t)();
void StopCapture();

#endif // INC_CAPTUREDLL_H
