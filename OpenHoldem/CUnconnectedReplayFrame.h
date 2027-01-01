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

#ifndef INC_UNCONNECTEDCREPLAYFRAME_H
#define INC_UNCONNECTEDCREPLAYFRAME_H

class CUnconnectedReplayFrame {
	// CAutoConnector (and nobody else!) 
	// should get access to CaptureWindowBMP();
	friend class CAutoConnector;
	// to enable debugging we will use the autoconnector 
	// as it does not seem to make much sense 
	// to enable it without this engine
public:
	// public functions
	CUnconnectedReplayFrame();
	~CUnconnectedReplayFrame();
private:
	// private functions and variables - not available via accessors or mutators
	//DWORD GetWindowDisplayAffinityValue(HWND hwnd);
	void CaptureWindowBMP(HWND hwnd, const char* filename);
	bool WindowIsStillEmpty(HWND hwnd);
	void PrintWindowDimensions(HWND hwnd);
	bool CheckWindowForUnconnectedReplayFrame(HWND hwnd, char* name_of_class, char* window_name);
	CString CreateOfflineReplaySessionDirectoryIfNecessary();
	int GetExistingScreenshotCount(const CString& directoryPath);
	bool CheckForDiskFreeSpace();
	bool IsKnowPokerWindow(char* name_of_class, HWND hwnd);
	// No longer used, replaced by Sleep() in CAutoConnector
	//void BusyWaiting(int millisecond);
private:
	static int counter;
	CString directoryPath;
	CString filePath;
	const unsigned int FREE_SPACE_NEEDED_FOR_UNCONNECTEDREPLAY = 10000000;
};

#endif INC_UNCONNECTEDCREPLAYFRAME_H 