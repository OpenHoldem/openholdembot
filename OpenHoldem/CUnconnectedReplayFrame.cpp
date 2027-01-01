//******************************************************************************
//
// This file is part of the OpenHoldem project
//    Source code:           https://github.com/OpenHoldem/openholdembot/
//    Forums:                http://www.maxinmontreal.com/forums/index.php
//    Licensed under GPL v3: http://www.gnu.org/licenses/gpl.html
//
//******************************************************************************
//
// Purpose: shot frame for (poker related) windows that not match any loaded TM 
//          for unconnected (any windows attached) istance only 
//          during the scan of all dekstop windows done by the auto-connector
//
//******************************************************************************

#include "stdafx.h"
#include "CUnconnectedReplayFrame.h"
#include <experimental/filesystem>

#include <string>
#include <afxstr.h>
#include <psapi.h>
#include "..\DLLs\WindowFunctions_DLL\window_functions.h"
#include "CPopupHandler.h"
#include "CSharedMem.h"
#include <unordered_set>


int CUnconnectedReplayFrame::counter = 0;

CUnconnectedReplayFrame::CUnconnectedReplayFrame(void) {}
CUnconnectedReplayFrame::~CUnconnectedReplayFrame(void) {}


/*
// Function to get the value of WindowDisplayAffinity
DWORD CUnconnectedReplayFrame::GetWindowDisplayAffinityValue(HWND hwnd) {
	DWORD displayAffinity = -1;
	if (hwnd == NULL) {
		write_log(true, "Error: invalid window handle.\n");
		return -1; // Error value
	}

	if (GetWindowDisplayAffinity(hwnd, &displayAffinity)) {
		write_log(true, "Got WindowDisplayAffinity: 0x%08lX\n", displayAffinity); // Log the value
		return displayAffinity; // Returns the value: WDA_NONE, WDA_MONITOR or WDA_EXCLUDEFROMCAPTURE
	}
	else {
		write_log(true, "Error: could not get the value of WindowDisplayAffinity.\n");
		return -1; // Error value
	}
}
*/

void CUnconnectedReplayFrame::CaptureWindowBMP(HWND hwnd, const char* filename) {
	RECT rc;
	GetWindowRect(hwnd, &rc);
	int width = rc.right - rc.left;
	int height = rc.bottom - rc.top;

	HDC hdcScreen = GetDC(NULL);
	HDC hdcMemDC = CreateCompatibleDC(hdcScreen);

	HBITMAP hbmScreen = CreateCompatibleBitmap(hdcScreen, width, height);
	HGDIOBJ old_bitmap = SelectObject(hdcMemDC, hbmScreen);

	// Why PrintWindow(), although we have capture.dll:
	// * We need one single picture of many different windows. capture.dll is made for
	//   the opposite: it starts a capture once and then reads the same table at every
	//   heartbeat. Here we would have to start and stop a capture for every window.
	// * With flag 2 (PW_RENDERFULLCONTENT) PrintWindow() also works for clients that draw
	//   with the graphics-card (CoinPoker), even if another window covers the table.
	//   capture.dll can do that too, only GetDC() + BitBlt() can't (see capturedll.cpp).
	// * capture.dll is optional. This way the unconnected frames work without it.
	// Windows before 8.1 does not know flag 2 and refuses it, then we have to take the picture without it.
	if (!PrintWindow(hwnd, hdcMemDC, 2)) {
		PrintWindow(hwnd, hdcMemDC, 0);
	}
	// GetDIBits() and DeleteObject() require a bitmap that is not selected into a DC
	SelectObject(hdcMemDC, old_bitmap);

	BITMAP bmpScreen;
	GetObject(hbmScreen, sizeof(BITMAP), &bmpScreen);

	BITMAPFILEHEADER   bmfHeader;
	BITMAPINFOHEADER   bi;

	bi.biSize = sizeof(BITMAPINFOHEADER);
	bi.biWidth = bmpScreen.bmWidth;
	bi.biHeight = bmpScreen.bmHeight;
	bi.biPlanes = 1;
	bi.biBitCount = 32;
	bi.biCompression = BI_RGB;
	bi.biSizeImage = 0;
	bi.biXPelsPerMeter = 0;
	bi.biYPelsPerMeter = 0;
	bi.biClrUsed = 0;
	bi.biClrImportant = 0;

	DWORD dwBmpSize = ((bmpScreen.bmWidth * bi.biBitCount + 31) / 32) * 4 * bmpScreen.bmHeight;

	HANDLE hDIB = GlobalAlloc(GHND, dwBmpSize);
	char *lpbitmap = (char *)GlobalLock(hDIB);

	GetDIBits(hdcMemDC, hbmScreen, 0, (UINT)bmpScreen.bmHeight, lpbitmap, (BITMAPINFO *)&bi, DIB_RGB_COLORS);

	HANDLE hFile = CreateFile(filename, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);

	DWORD dwSizeofDIB = dwBmpSize + sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);

	bmfHeader.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
	bmfHeader.bfSize = dwSizeofDIB;
	bmfHeader.bfType = 0x4D42;

	DWORD dwBytesWritten = 0;
	WriteFile(hFile, (LPSTR)&bmfHeader, sizeof(BITMAPFILEHEADER), &dwBytesWritten, NULL);
	WriteFile(hFile, (LPSTR)&bi, sizeof(BITMAPINFOHEADER), &dwBytesWritten, NULL);
	WriteFile(hFile, (LPSTR)lpbitmap, dwBmpSize, &dwBytesWritten, NULL);
	GlobalUnlock(hDIB);
	GlobalFree(hDIB);
	CloseHandle(hFile);

	DeleteObject(hbmScreen);
	DeleteDC(hdcMemDC);
	ReleaseDC(NULL, hdcScreen);
}

// True as long as the client did not draw the table yet: some clients (CoinPoker)
// show a black window for some seconds. Not only for black, but for any single colour.
// Checks 17 points: 2 squares with 8 points each, one inside the other, and the center.
// All points are relative to the size of the window, so this works for all rooms.
bool CUnconnectedReplayFrame::WindowIsStillEmpty(HWND hwnd) {
	RECT rc;
	GetClientRect(hwnd, &rc);
	HDC hdcScreen = GetDC(NULL);
	HDC hdcMemDC = CreateCompatibleDC(hdcScreen);
	HBITMAP bitmap = CreateCompatibleBitmap(hdcScreen, rc.right, rc.bottom);
	HGDIOBJ old_bitmap = SelectObject(hdcMemDC, bitmap);
	// 3 = as for the frame (2), but without title-bar: that one gets drawn at once
	if (!PrintWindow(hwnd, hdcMemDC, 3)) {
		PrintWindow(hwnd, hdcMemDC, PW_CLIENTONLY);
	}
	COLORREF center = GetPixel(hdcMemDC, rc.right / 2, rc.bottom / 2);
	bool empty = true;
	// Large square: 10%, 50%, 90% of the window; small square: 30%, 50%, 70%
	for (int margin = 10; margin <= 30; margin += 20) {
		for (int y = margin; y <= 100 - margin; y += 50 - margin) {
			for (int x = margin; x <= 100 - margin; x += 50 - margin) {
				if (GetPixel(hdcMemDC, rc.right * x / 100, rc.bottom * y / 100) != center) {
					empty = false;
				}
			}
		}
	}
	SelectObject(hdcMemDC, old_bitmap);
	DeleteObject(bitmap);
	DeleteDC(hdcMemDC);
	ReleaseDC(NULL, hdcScreen);
	return empty;
}
void CUnconnectedReplayFrame::PrintWindowDimensions(HWND hwnd) {
	RECT rect;
	int width = 0;
	int height = 0;

	if (GetWindowRect(hwnd, &rect)) {
		width = rect.right - rect.left;
		height = rect.bottom - rect.top;
		write_log(Preferences()->debug_autoconnector(), "[CUnConnectedReplayFrame] Detected window dimensions fow window [%d] - "
			                                                                       "width in pixel is [%i] - "
			                                                                       "height in pixel is [%i]\n", hwnd, width, height);
	}
	else {
		write_log(Preferences()->debug_autoconnector(), "[CUnConnectedReplayFrame] Error in detecting window dimensions\n");
	}
}

bool CUnconnectedReplayFrame::CheckWindowForUnconnectedReplayFrame(HWND hwnd, char* name_of_class, char* window_name) {
	// all unminimized window will be passed here
	write_log(Preferences()->debug_autoconnector(),
		"[CUnConnectedReplayFrame] checking if window hwnd handle [%d] title [%s] classname [%s] is eligible for an offline replay frame\n",
		hwnd, window_name, name_of_class);

	// optimize control list - 3 step - less resources cost = highest position
	// first: allarm windows
	if (!IsWindow(hwnd)) {
		write_log(Preferences()->debug_autoconnector(), "[CUnConnectedReplayFrame] [%d] Is not a window\n", hwnd);
		return false;
	}
	if (WinIsZeroSized(hwnd)) { // can happen in window
		write_log(Preferences()->debug_autoconnector(), "[CUnConnectedReplayFrame] [%d] Window is zero-sized\n", hwnd);
		return false;
	}
	if (WinIsOutOfScreen(hwnd)) { // there is no benefit 
		write_log(Preferences()->debug_autoconnector(), "[CUnConnectedReplayFrame] [%d] Window is out of screen\n", hwnd);
		return false;
	}
	if (WinIsDesktop(hwnd)) { // always present
		write_log(Preferences()->debug_autoconnector(), "[CUnConnectedReplayFrame] [%d] Window is desktop\n", hwnd);
		return false;
	}
	// second: probably existing window
	if (p_sharedmem->PokerWindowAttached(hwnd)) { // always present when at least one istance is connected
		write_log(Preferences()->debug_autoconnector(), "[CUnConnectedReplayFrame] [%d] Window is a served poker table\n", hwnd);
		return false;
	}
	if (p_popup_handler->WinIsOpenHoldem(hwnd)) {
		write_log(Preferences()->debug_autoconnector(), "[CUnConnectedReplayFrame] [%d] Window belongs to OpenHoldem\n", hwnd);
		return false;
	}
	// third: class-exe check vs list
	if (!IsKnowPokerWindow(name_of_class, hwnd)) {
		write_log(Preferences()->debug_autoconnector(), "[CUnConnectedReplayFrame] [%d] Is not a poker window\n", hwnd);
		return false;
	}
	return true;
}

CString CUnconnectedReplayFrame::CreateOfflineReplaySessionDirectoryIfNecessary() {
	CString path;
	path.Format("%sofflinereplay", OpenHoldemDirectory());

	if (GetFileAttributes(path.GetString()) == INVALID_FILE_ATTRIBUTES) {
		write_log(Preferences()->debug_autoconnector(), "[CUnConnectedReplayFrame] Creating off line replay directory %s\n", path);
		SHCreateDirectoryEx(NULL, path.GetString(), NULL);
	}

	return path;
}

int CUnconnectedReplayFrame::GetExistingScreenshotCount(const CString& directoryPath) {
	// Highest existing number + 1, not the number of files:
	// if some old frames got deleted then the number of files is too low
	// and we would overwrite the newest frames.
	int next_frame = 0;
	for (const auto& entry : std::experimental::filesystem::directory_iterator(directoryPath.GetString())) {
		int number = 0;
		if (sscanf_s(entry.path().filename().string().c_str(), "frame%d.bmp", &number) == 1) {
			next_frame = max(next_frame, number + 1);
		}
	}
	return next_frame;
}

bool CUnconnectedReplayFrame::CheckForDiskFreeSpace() {

	ULARGE_INTEGER	free_bytes_for_user_on_disk = { 0 },
		total_bytes_on_disk = { 0 },
		free_bytes_total_on_disk = { 0 };
	//  Sanity check: Enough disk-space for replay frame?	
	GetDiskFreeSpaceEx(
		OpenHoldemDirectory(),  //  Directory on disk of interest
		&free_bytes_for_user_on_disk,
		&total_bytes_on_disk,
		&free_bytes_total_on_disk);
	if (free_bytes_for_user_on_disk.QuadPart < FREE_SPACE_NEEDED_FOR_UNCONNECTEDREPLAY) {
		write_log(Preferences()->debug_autoconnector(), "[CUnConnectedReplayFrame] Not enough disk-space\n");
		// Old code: the box blocked the heartbeat while this instance was holding
		// the autoconnector mutex: the other instances could not connect and after
		// 15 seconds the watchdog of another instance killed this one as frozen.
		//MessageBox_Error_Warning("Not enough disk space to create unconnected replay-frame.");
		// New code: the box gets its own thread, so OH keeps working while it is open.
		// Only once per instance, otherwise every scan would open another box.
		static bool warning_shown = false;
		if (!warning_shown) {
			warning_shown = true;
			AfxBeginThread([](LPVOID) -> UINT {
				MessageBox_Error_Warning("Not enough disk space to create unconnected replay-frame.");
				return 0;
			}, NULL);
		}
		return false;
	}
	return true;
}

// No longer used: replaced by executable_name() and the list known_executables below.
//bool is_ipoker_window_by_exe(HWND window) {
//	const std::vector<const char*> program_names = { "PokerClient.exe", "casino.exe" };
//	for (const char* name : program_names) {
//		if (WinBelongsToExecutable(window, name)) {
//			return true;
//		}
//	}
//	return false;
//}

//// Class and executable together, because
//// * every Unity game has this class
//// * the lobby has the same executable, but another class
//bool is_coinpoker_table(const char* classname, HWND window) {
//	return strcmp(classname, "UnityWndClass") == 0 && WinBelongsToExecutable(window, "CoinPoker.exe");
//}

// Name of the executable a window belongs to, lower-case and without path.
// WinBelongsToExecutable() would open the process again for every name of the list
// and it is case-sensitive.
std::string executable_name(HWND window) {
	DWORD process_id = 0;
	GetWindowThreadProcessId(window, &process_id);
	HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process_id);
	if (process == NULL) {
		return "";
	}
	char path[MAX_PATH] = "";
	// Not QueryFullProcessImageName(): Windows XP does not have it, so OpenHoldem would not even start there.
	GetProcessImageFileName(process, path, MAX_PATH);
	CloseHandle(process);
	CString name = PathFindFileName(path);
	return name.MakeLower().GetString();
}

bool CUnconnectedReplayFrame::IsKnowPokerWindow(char* classname, HWND hwnd) {
	// Old code: only iPoker and CoinPoker were recognized by their executable
	// and a check for the first letter of the class came before everything else.
	//// fast exit
	//// 'U' added for CoinPoker (UnityWndClass)
	////if (classname[0] != 'A' && classname[0] != 'C' && classname[0] != 'Q' && classname[0] != 'w') {
	//if (classname[0] != 'A' && classname[0] != 'C' && classname[0] != 'Q' && classname[0] != 'U' && classname[0] != 'w') {
	//	return false;
	//}
	//// ipoker check 
	//if (is_ipoker_window_by_exe(hwnd)) {
	//	write_log(Preferences()->debug_autoconnector(), "[CUnConnectedReplayFrame] Window belongs to Ipoker\n");
	//	return true;
	//}
	//// coinpoker check
	//if (is_coinpoker_table(classname, hwnd)) {
	//	write_log(Preferences()->debug_autoconnector(), "[CUnConnectedReplayFrame] Window belongs to CoinPoker\n");
	//	return true;
	//}
	// New code: one list of executables (lower-case) for all rooms.
	// The class can't replace it: it changes with the version of the client (Qt)
	// or it is the same as the class of a browser (ACR, Bodog).
	// The lobby has the same executable, so it gets a frame too, that's no problem.
	static const std::unordered_set<std::string> known_executables = {
		"888poker.exe",
		"acrpoker.exe", "americascardroom.exe", "blackchippoker.exe", "gameclient.exe", "yapoker.exe", // WPN
		"betmgmpoker.exe", "borgatapoker.exe", "partygaming.exe", "partypoker.exe", // partypoker
		"casino.exe", "pokerclient.exe", // iPoker
		"clubwpt gold.exe", "wptglobal.exe",
		"coinpoker.exe",
		"ggnet.exe",
		"pokerbros.exe",
		"pokerstars.exe", "pokerstarsuk.exe", // maybe here in .it snai and sisal 
		"pppoker.exe",
		"winamax.exe",
		// Add more executables here
	};
	std::string executable = executable_name(hwnd);
	if (known_executables.find(executable) != known_executables.end()) {
		write_log(Preferences()->debug_autoconnector(), "[CUnConnectedReplayFrame] Window belongs to %s\n", executable.c_str());
		return true;
	}
	// Written for every window, not only for poker: this is no detection.
	// If the title in the log above belongs to a poker table of a missing room
	// then this is the name to add to the list.
	write_log(Preferences()->debug_autoconnector(), "[CUnConnectedReplayFrame] Executable [%s] is not in the list of poker clients\n", executable.c_str());
	// know window list
	static const std::unordered_set<std::string> knownClassNames = {
		"QWidget", // peoples
		// Class of ALL Chromium programs (Chrome, Brave, VS Code, Discord...),
		// so it can't identify a poker client and we would shoot private windows.
		// Bodog has to be detected by its executable, see known_executables
		//"Chrome_WidgetWin_1", // bodog
		"ApolloRuntimeContentWindow", // gg"
		"wxWindowNR", // pw365
		//"Qt51513QWindowOwnDCIcon", // ipoker.it
		//"Qt51517QWindowOwnDCIcon", // ipoker.com
		//"       QWindowOwnDC    ", // pop up goldbet
		//"QWindowIcon", // log in ipoker - goldbet
		// Add more class names here
	};

	return knownClassNames.find(classname) != knownClassNames.end();
}

// No longer used: CAutoConnector now uses Sleep() for the waiting before the shot.
// The busy waiting kept one CPU core at 100% and the autoconnector mutex
// already protects the shared memory during the complete Connect().
//void CUnconnectedReplayFrame::BusyWaiting(int time_in_millisecond) {
//	 auto start = std::chrono::steady_clock::now();
//	 while (std::chrono::steady_clock::now() - start < std::chrono::milliseconds(time_in_millisecond)) {
//			// working
//		}
//}