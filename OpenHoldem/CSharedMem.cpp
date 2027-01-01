//******************************************************************************
//
// This file is part of the OpenHoldem project
//    Source code:           https://github.com/OpenHoldem/openholdembot/
//    Forums:                http://www.maxinmontreal.com/forums/index.php
//    Licensed under GPL v3: http://www.gnu.org/licenses/gpl.html
//
//******************************************************************************
//
// Purpose: Synchronization, mainly info about connected and unconected tables
//   for the auto-connector and the offline replay frame shooter 
//   (CUnconnectedReplayFrame)
//
// Synchronization: who protects what?
//   * ENT (m_critsec) only protects against other threads of the SAME instance.
//     m_critsec is a normal class member, it is not located in the shared memory.
//     Every OpenHoldem has its own one, so it never blocks other instances.
//   * The autoconnector-mutex is a named Windows mutex, locked by
//     CAutoConnector::Connect() and CAutoConnector::Disconnect().
//     It protects against other instances and against other threads.
//   Everything that gets called from inside Connect() is safe because of the mutex,
//   e.g. the list of collected windows and the counter for the unconnected frames.
//   Outside of Connect() and Disconnect() ENT alone is NOT enough: two instances
//   could use the same slot or the same frame number at the same time.
//   Whoever needs these functions there has to lock the mutex, too.
//
//
// The shared memory only gets shared between instances of the SAME exe-file.
//   Instances that got started from different folders don't share this memory,
//   and neither does a renamed copy of the exe in the same folder:
//   every exe-file has its own shared memory.
//   Only the named mutexes still work, if the mutex name in the ini-files is the same.
//   Such instances don't know each other: they could connect to the same table
//   and they use separate lists and counters for the unconnected frames.
//   So always start all instances from the same exe-file.
//   The shared memory is empty again once the last instance got closed.
//
//******************************************************************************

#include "stdafx.h"
#include "CSharedMem.h"


#include "crc32hash.h"
#include "CSessionCounter.h"
#include "CSymbolEngineRandom.h"
#include "..\DLLs\WindowFunctions_DLL\window_functions.h"


#define ENT CSLock lock(m_critsec);

// For an introduction about shared memory see:
//   * http://www.programmersheaven.com/mb/Win32API/156366/156366/shared-memory-and-dll/
//   * http://www.open-std.org/jtc1/sc22/wg21/docs/papers/2006/n2044.html
//   * http://www.codeproject.com/KB/threads/SharedMemory_IPC_Threads.aspx
//   * http://www.fstsoft.de/shared.htm (german)
//
// We chose the first solution for its simplicity

///////////////////////////////////////////////////////////////////////////////////
//
// SHARED MEMORY for communication and synchronisation of OH-instances.
//
///////////////////////////////////////////////////////////////////////////////////

#pragma data_seg(kOpenHoldemSharedmemorySegment)  

__declspec(allocate(kOpenHoldemSharedmemorySegment)) static	HWND	 attached_poker_windows[MAX_SESSION_IDS] = { NULL };	// for the auto-connector
__declspec(allocate(kOpenHoldemSharedmemorySegment)) static	time_t last_failed_attempt_to_connect;	// last time any instance failed; to avoid superflous attempts by other instances of OH
__declspec(allocate(kOpenHoldemSharedmemorySegment)) static	int		 session_ID_of_last_instance_that_failed_to_connect;
// Old code: no room for the terminating NULL if all MAX_SESSION_IDS tables are connected.
//__declspec(allocate(kOpenHoldemSharedmemorySegment)) static	HWND	 dense_list_of_attached_poker_windows[MAX_SESSION_IDS] = { NULL }; // for the table positioner
// New code: one more element, so that there is always room for the terminating NULL.
__declspec(allocate(kOpenHoldemSharedmemorySegment)) static	HWND	 dense_list_of_attached_poker_windows[MAX_SESSION_IDS + 1] = { NULL }; // for the table positioner
__declspec(allocate(kOpenHoldemSharedmemorySegment)) static	int		 size_of_dense_list_of_attached_poker_windows;
__declspec(allocate(kOpenHoldemSharedmemorySegment)) static	int		 CRC_of_main_mutexname;
__declspec(allocate(kOpenHoldemSharedmemorySegment)) static	int    openholdem_PIDs[MAX_SESSION_IDS] = { NULL }; // process IDs for popup-blocker
__declspec(allocate(kOpenHoldemSharedmemorySegment)) static HWND	 list_of_collected_poker_windows[MAX_UNCONNECT_RF] = { NULL }; // for the offline replay frame shooter
__declspec(allocate(kOpenHoldemSharedmemorySegment)) static	int    value_counter_sh = NULL;
__declspec(allocate(kOpenHoldemSharedmemorySegment)) static	bool   inizialization_counter = NULL;

#pragma data_seg()
#pragma comment(linker, "/SECTION:.ohshmem,RWS")		// RWS: read, write, shared

///////////////////////////////////////////////////////////////////////////////////
//
// CLASS CSharedMem to access the shared memory
//
///////////////////////////////////////////////////////////////////////////////////

CSharedMem *p_sharedmem = NULL;

CSharedMem::CSharedMem() {
	// We can verify the mutex here,
	// because preferences have already been loaded.
	VerifyMainMutexName();
  AquireOwnProcessID();
}

CSharedMem::~CSharedMem() {
  write_log(Preferences()->debug_sharedmem(), "[CSharedMem] Terminating %d\n", p_sessioncounter->session_id());
}

void CSharedMem::AquireOwnProcessID() {
  write_log(Preferences()->debug_sharedmem(), "[CSharedMem] Aquiring own process IG\n");
  assert(p_sessioncounter != NULL);
  AssertRange(p_sessioncounter->session_id(), 0, MAX_SESSION_IDS - 1);
  int my_PID = GetCurrentProcessId();
  // Share our process ID for autostarter, watchdog and popup-blocker
  openholdem_PIDs[p_sessioncounter->session_id()] = my_PID;
  if (my_PID == 0) {
    // GetCurrentProcessId() can fail on some systems,
    // on startup or in general.
    // http://www.maxinmontreal.com/forums/viewtopic.php?f=156&t=20520
    write_log(k_always_log_errors, "ERROR getting my own process ID.\n");
    write_log(k_always_log_errors, "This might be caused by Windows XP security settings.\n");
    write_log(k_always_log_errors, "Features like the auto-starter will be temporary disabled\n");
  }
}

bool CSharedMem::PokerWindowAttached(HWND Window) {
	ENT;
	for (int i=0; i<MAX_SESSION_IDS; i++)	{
		if (attached_poker_windows[i] == Window) {
			// Window found. Already attached.
			return true;
		}
	}
	// Window not found. Not attached.
	return false;
}

bool CSharedMem::AnyWindowAttached() {
	for (int i=0; i<MAX_SESSION_IDS; i++)	{
		if (attached_poker_windows[i] != NULL) {
			return true;
		}
	}
	return false;
}

void CSharedMem::MarkPokerWindowAsAttached(HWND Window) {
  ENT;
	attached_poker_windows[p_sessioncounter->session_id()] = Window;	
}

void CSharedMem::RememberTimeOfLastFailedAttemptToConnect() {
	ENT;
	time(&last_failed_attempt_to_connect);
	write_log(Preferences()->debug_autoconnector(), "[CSharedMem] Set last_failed_attempt_to_connect %d\n", last_failed_attempt_to_connect);
	session_ID_of_last_instance_that_failed_to_connect = p_sessioncounter->session_id();
	write_log(Preferences()->debug_autoconnector(), "[CSharedMem] Instance %d failed to connect\n", session_ID_of_last_instance_that_failed_to_connect);
}

time_t CSharedMem::GetTimeOfLastFailedAttemptToConnect() {
	ENT;
	write_log(Preferences()->debug_autoconnector(), "[CSharedMem] Get last_failed_attempt_to_connect %d\n", last_failed_attempt_to_connect);
	write_log(Preferences()->debug_autoconnector(), "[CSharedMem] Stored by failed session ID: %d\n", session_ID_of_last_instance_that_failed_to_connect);
	return last_failed_attempt_to_connect;
}

bool CSharedMem::is_initialized_counter() {
	ENT;
		return inizialization_counter;
}

int CSharedMem::ReadCounter() {
	ENT;
	return value_counter_sh;
}

void CSharedMem::IncrementCounter() {
	ENT;
		value_counter_sh++;
}

void CSharedMem::initialize_counter() {
	ENT;
	inizialization_counter = true;
}

void CSharedMem::UpdateCounter(int existing_shot) {
	ENT;
	value_counter_sh = existing_shot;
}

bool CSharedMem::WindowIspresentInList(HWND window) {
	ENT;
	for (int i = 0; i < MAX_UNCONNECT_RF; i++) {
		if (list_of_collected_poker_windows[i] == window) {
			// Window found. Already collected as offline RF.
			write_log(Preferences()->debug_sharedmem(), "[CSharedMem] The window candidate for the offline RF already present in list [%d]\n", window);
			return true;
		}
	}
	return false;
}

bool CSharedMem::InsertWindowInList(HWND window) {
	ENT;
	// Old code: only slots that were never used counted as free, so the list got full
	// after MAX_UNCONNECT_RF windows, even if nearly all of them were already closed.
	//if (list_of_collected_poker_windows[MAX_UNCONNECT_RF - 1] != NULL) {
	//	return false;
	//}
	//
	//for (int i = 0; i < MAX_UNCONNECT_RF; i++) {
	//	if (list_of_collected_poker_windows[i] == NULL) {
	//		write_log(Preferences()->debug_sharedmem(), "[CSharedMem] Adding window [%d] to the list of collected poker windows\n", window);
	//		list_of_collected_poker_windows[i] = window;
	//		break;
	//	}
	//}
	//return true;
	// New code: a slot is free if it was never used or if its window does no longer exist.
	// This way the list only gets full with MAX_UNCONNECT_RF windows open at the same time.
	for (int i = 0; i < MAX_UNCONNECT_RF; i++) {
		if (list_of_collected_poker_windows[i] == NULL || !IsWindow(list_of_collected_poker_windows[i])) {
			write_log(Preferences()->debug_sharedmem(), "[CSharedMem] Adding window [%d] to the list of collected poker windows\n", window);
			list_of_collected_poker_windows[i] = window;
			return true;
		}
	}
	return false;
}

HWND *CSharedMem::GetDenseListOfConnectedPokerWindows() {
	ENT;
	// Some functions like TileWindows() and CascadeWindows()
	// need a dense list of poker-tables without NULLs inbetween,
	// otherwise non-tables would be affected, too.
	//
	// See e.g. TileWindows():
	//   http://msdn.microsoft.com/en-us/library/windows/desktop/ms633554(v=vs.85).aspx
	//   lpKids [in, optional]
	//   Type: const HWND*
  //   An array of handles to the child windows to arrange. 
	//   If a specified child window is a top-level window 
	//   with the style WS_EX_TOPMOST or WS_EX_TOOLWINDOW, 
	//   the child window is not arranged. If this parameter is NULL, 
	//   all child windows of the specified parent window 
	//   (or of the desktop window) are arranged.
	CreateDenseListOfConnectedPokerWindows();
	return dense_list_of_attached_poker_windows;
}

// This list is only needed to tile the tables, see TileSingleWindow().
// Tiling is probably no longer really necessary: since Windows 8 the desktop composition
// can't be turned off any more, so windows don't get drawn directly to the screen,
// but to off-screen surfaces. A table can therefore be scraped even if it is
// completely covered by other windows (tested with GetDC() + BitBlt() on Windows 10 22H2).
// It only must not be minimized. And the mouse DLL brings the table
// to the foreground before it clicks.
// Without desktop composition (e.g. Windows 7 without Aero) tables still must not overlap.
//   https://learn.microsoft.com/en-us/windows/win32/dwm/dwm-overview
//   https://learn.microsoft.com/en-us/windows/win32/api/dwmapi/nf-dwmapi-dwmenablecomposition
void CSharedMem::CreateDenseListOfConnectedPokerWindows() {
	write_log(Preferences()->debug_table_positioner(), "[CSharedMem] CreateDenseListOfConnectedPokerWindows()\n");
	int size_of_list = 0;
	for (int i=0; i<MAX_SESSION_IDS; i++)	{
		if (attached_poker_windows[i] != NULL) {
			write_log(Preferences()->debug_table_positioner(), "[CSharedMem] First HWND: %i\n", attached_poker_windows[i]);
			dense_list_of_attached_poker_windows[size_of_list] = attached_poker_windows[i];
			size_of_list++;
		}
	}
	// TileSingleWindow() does not know the size of the list, it reads up to the first NULL.
	// Without this line old tables that are already closed stayed at the end of the list
	// if there are less tables than before. GetWindowRect() fails for a closed table,
	// so the new table got placed with random coordinates.
	dense_list_of_attached_poker_windows[size_of_list] = NULL;
	write_log(Preferences()->debug_table_positioner(), "[CSharedMem] Total tables %i\n", size_of_list);
	// Only at the very end update the size of the list.
	// This helps to avoid potential race-conditions,
	// if another application uses the list at the same time,
	// although at least the creation of the list is protected.
	// Updating the content of the list doesn't harm much,
	// but working with an incorrect size would.
	size_of_dense_list_of_attached_poker_windows = size_of_list;
}

int CSharedMem::SizeOfDenseListOfAttachedPokerWindows() {
	return size_of_dense_list_of_attached_poker_windows;
}

void CSharedMem::VerifyMainMutexName() {
	// Some people were "smart" enough to use multiple ini-files
	// with differing mutex names:
	//
	// This leads to lots of problems:
	// * autoplayer actions no longer synchronized
	// * no longer unique session ID
	// * all bots try to write to the same log-file
	int CRC = crc32((const unsigned char *) Preferences()->mutex_name());
	if (CRC_of_main_mutexname == 0)	{
		// Set the mutex
		// We have a potential race-condition here, but can't do anything.
		// But chances are very low that all instances interrupt
		// each other at the same time and same point.
		CRC_of_main_mutexname = CRC;
	}	else if (CRC_of_main_mutexname != CRC) {
		// Another instance set another CRC,
		// i.e. has another name for the main mutex
		// ==> failure.
		// We assume that the user is present at the very first
		// test-run, so we throw an interactive message, no matter what.
		MessageBox_Interactive("Incorrect mutex name.\n"
			"It is strictly necessary that all instances\n"
			"of OpenHoldem get the same main mutex name,\n"
			"otherwise very important functionality will fail:\n"
			"  * autoplayer synchronization\n"
			"  * session ID\n"
			"  * unique log-files\n"
			"Going to terminate...",
			"Mutex Error", 0);
		PostQuitMessage(-1);
	}
}

bool CSharedMem::IsAnyOpenHoldemProcess(int PID) {
	for (int i=0; i<MAX_SESSION_IDS; i++)	{
		if (openholdem_PIDs[i] == PID) {
			return true;
		}
	}
	return false;
}

int CSharedMem::LowestConnectedSessionID() {
  Dump();
  for (int i = 0; i<MAX_SESSION_IDS; ++i) {
    if (attached_poker_windows[i] != NULL) {
      return i;
    }
  }
  return kUndefined;
}

int CSharedMem::LowestUnconnectedSessionID() {
  Dump();
  write_log(Preferences()->debug_sharedmem(), "[CSharedMem] LowestUnconnectedSessionID()\n");
  for (int i = 0; i < MAX_SESSION_IDS; ++i) {
    if (openholdem_PIDs[i] == 0) {
      // ID not used (bot probably terminated)
      write_log(Preferences()->debug_sharedmem(), "[CSharedMem] ID %i not running\n", i);
      continue;
    }
    if (attached_poker_windows[i] == NULL) {
      write_log(Preferences()->debug_sharedmem(), "[CSharedMem] ID %i not connected\n", i);
      return i;
    }
    if (!IsWindow(attached_poker_windows[i])) {
      write_log(Preferences()->debug_sharedmem(), "[CSharedMem] ID %i connected to not a window\n", i);
      return i;
    }
  }
  write_log(Preferences()->debug_sharedmem(), "[CSharedMem] LowestUnconnectedSessionID not found\n");
  return kUndefined;
}

int CSharedMem::NBotsPresent() {
  Dump();
  write_log(Preferences()->debug_sharedmem(), "[CSharedMem] NBotsPresent()\n");
  int result = 0;
  for (int i = 0; i < MAX_SESSION_IDS; ++i) {
    if (openholdem_PIDs[i] != 0) {
      write_log(Preferences()->debug_sharedmem(), "[CSharedMem] ID %i running\n", i);
      ++result;
    }
  }
  write_log(Preferences()->debug_sharedmem(), "[CSharedMem] NBotsPresent: %i\n", result);
  return result;
}

int CSharedMem::NUnoccupiedBots() {
  Dump();
  return (NBotsPresent() - NTablesConnected());
}

int CSharedMem::NTablesConnected() {
  Dump();
  int result = 0;
  for (int i = 0; i < MAX_SESSION_IDS; ++i) {
    if (attached_poker_windows[i] != 0) {
      ++result;
    }
  }
  return result;
}

//http://stackoverflow.com/questions/1238379/detecting-if-a-process-is-still-runnning
bool isProcessRunning(DWORD processID)
{
  if (HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processID))
  {
    DWORD exitCodeOut;
    // Old code: it returned without closing the handle we got from OpenProcess().
    // The watchdog calls this function at every heartbeat for every running
    // OpenHoldem (itself included), so one handle per call stayed open
    // until OpenHoldem got closed.
    //if (GetExitCodeProcess(process, &exitCodeOut) != 0)
    //{
    //  // Return if the process is still active
    //  return exitCodeOut == STILL_ACTIVE;
    //}
    // New code: ask first, then close the handle, then return the answer.
    // This way the handle gets closed in every case, also if the question fails.
    // GetExitCodeProcess returns zero on failure
    BOOL success = GetExitCodeProcess(process, &exitCodeOut);
    CloseHandle(process);
    if (success != 0)
    {
      // Return if the process is still active
      return exitCodeOut == STILL_ACTIVE;
    }
  }
  return false;
}

bool CSharedMem::IsDeadOpenHoldemProcess(int open_holdem_iD) {
  if (openholdem_PIDs[open_holdem_iD] == NULL) {
    return false;
  }
  if (isProcessRunning(openholdem_PIDs[open_holdem_iD])) {
    return false;
  }
  write_log(Preferences()->debug_sharedmem(), "[CSharedMem] Dead process %d %d detected\n",
    open_holdem_iD, openholdem_PIDs[open_holdem_iD]);
  return true;
}

void CSharedMem::CleanUpProcessMemory(int open_holdem_iD) {
  // Clear my process ID
  openholdem_PIDs[open_holdem_iD] = 0;
  // Clear my attached window
  attached_poker_windows[open_holdem_iD] = NULL;
}

void CSharedMem::Dump() {
  if (!Preferences()->debug_sharedmem()) {
    return;
  }
  write_log(Preferences()->debug_sharedmem(), "[CSharedMem] last failed attempt to connect: %d\n", last_failed_attempt_to_connect);
  write_log(Preferences()->debug_sharedmem(), "[CSharedMem] failed session ID %d\n", session_ID_of_last_instance_that_failed_to_connect);
  write_log(Preferences()->debug_sharedmem(), "[CSharedMem] CRC of main mutex name %d\n", CRC_of_main_mutexname);
  write_log(Preferences()->debug_sharedmem(), "[CSharedMem] size of dense list %d\n", size_of_dense_list_of_attached_poker_windows);
  write_log(Preferences()->debug_sharedmem(), "[CSharedMem] ID  OpenHoldem-PID     poker-table\n");
  for (int i = 0; i < MAX_SESSION_IDS; ++i) {
    write_log(Preferences()->debug_sharedmem(), "[CSharedMem] %2d %15d %15d\n", 
      i, openholdem_PIDs[i], attached_poker_windows[i]);
  }
}

int CSharedMem::OpenHoldemProcessID(int session_ID) {
  assert(session_ID >= 0);
  assert(session_ID < MAX_SESSION_IDS);
  int process_ID = openholdem_PIDs[session_ID];
  assert(p_sessioncounter != NULL);
  if ((session_ID == p_sessioncounter->session_id())
    && (process_ID == 0)) {
    // Own process ID not available
    // Try to aquire new one
    AquireOwnProcessID();
    // Continue with new result, no matter what,
    // as some systems might fail completely.
    // Features like the auto-starter might be turned off.
    process_ID = openholdem_PIDs[session_ID];
  }
  return process_ID;
}

int CSharedMem::OpenHoldemProcessID() {
  assert(p_sessioncounter != NULL);
  int my_session_ID = p_sessioncounter->session_id();
  return openholdem_PIDs[my_session_ID];
}