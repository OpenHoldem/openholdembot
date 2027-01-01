//******************************************************************************
//
// This file is part of the OpenHoldem project
//    Source code:           https://github.com/OpenHoldem/openholdembot/
//    Forums:                http://www.maxinmontreal.com/forums/index.php
//    Licensed under GPL v3: http://www.gnu.org/licenses/gpl.html
//
//******************************************************************************
//
// Purpose: automatically connecting to unserved poker-tables,
//   using shared memory and a mutex to synchronize with other instaces.
//
//******************************************************************************

#include "stdafx.h"
#include "CAutoConnector.h"
#include "CUnconnectedReplayFrame.h"

#include <afxwin.h>
#include "..\CTablemap\CTablemap.h"
#include "..\CTablemap\CTablemapAccess.h"
#include "..\CTransform\CTransform.h"
#include "CAutoplayer.h"
#include "CCasinoInterface.h"
#include "CEngineContainer.h"
#include "CFlagsToolbar.h"
#include "CHeartbeatThread.h"
#include "CIteratorThread.h"
#include "COpenHoldemTitle.h"
#include "CPokerTrackerThread.h"
#include "CPopupHandler.h"
#include "CScraper.h"
#include "CSharedMem.h"
#include "CTableMapLoader.h"
#include "CTableState.h"
#include "CTablePositioner.h"
#include "CVersionInfo.h"
#include "CWatchdog.h"
#include "DialogScraperOutput.h"

#include "MainFrm.h"
#include "..\DLLs\WindowFunctions_DLL\window_functions.h"
#include "OpenHoldem.h"

CAutoConnector *p_autoconnector = NULL;
CArray <STableList, STableList> g_tlist; 

CAutoConnector::CAutoConnector() {
	write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] CAutoConnector()\n");
  CString MutexName = CString(Preferences()->mutex_name()) + "AutoConnector";
	_autoconnector_mutex = new CMutex(false, MutexName);
	set_attached_hwnd(NULL);
}

CAutoConnector::~CAutoConnector() {
	// Releasing the mutex in case we hold it.
	// If we don't hold it, Unlock() will "fail" silently.
	write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] ~CAutoConnector()\n");
	_autoconnector_mutex->Unlock();
	if (_autoconnector_mutex != NULL)	{
    write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] ~CAutoConnector() Deleting auto-connector-mutex\n");
		delete _autoconnector_mutex;
		_autoconnector_mutex = NULL;
	}
	write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] ~CAutoConnector() Marking table as not atached\n");
	set_attached_hwnd(NULL);
	write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] ~CAutoConnector() Finished\n");
}

bool CAutoConnector::IsConnectedToAnything() {
  HWND table = attached_hwnd();
  bool result = (table != NULL);
  write_log(Preferences()->debug_autoconnector(), 
    "[CAutoConnector] IsConnectedToAnything: %s\n",
    Bool2CString(result));
	return result;
}

bool CAutoConnector::IsConnectedToExistingWindow() {
  if (!IsConnectedToAnything()) {
    return false;
  }
  HWND table = attached_hwnd();
  bool result = IsWindow(table);
  write_log(Preferences()->debug_autoconnector(), 
    "[CAutoConnector] IsConnectedToexistingWindow: %s\n",
    Bool2CString(result));
  return result;
}

bool CAutoConnector::IsConnectedToGoneWindow() {
  if (!IsConnectedToAnything()) {
    return false;
  }
  if (IsConnectedToExistingWindow()) {
    return false;
  }
  write_log(Preferences()->debug_autoconnector(), 
    "[CAutoConnector] IsConnectedToGoneWindow: true\n");
  return true;
}

void CAutoConnector::Check_TM_Against_All_Windows_Or_TargetHWND(int tablemap_index, HWND targetHWnd) {
	write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] Check_TM_Against_All_Windows(..)\n");
  if (targetHWnd == NULL) {
		EnumWindows(EnumProcTopLevelWindowList, (LPARAM) tablemap_index);
  } else {
		EnumProcTopLevelWindowList(targetHWnd, (LPARAM) tablemap_index);
  }
}

void CAutoConnector::CheckIfWindowMatchesMoreThanOneTablemap(HWND hwnd) {
  // In OpenHoldem 9.0.1 we replaced clientsize in favour of clientsizemin/max
  // and targetsize. This caused the problem that some people used a very large
  // range of clientsizemin/max in combination with a very common titletext
  // like "Poker". As a consequence some tablemaps connected to nearly every
  // window (not even table).
  // To solve this problem we now detect if a table could be served 
  // by more than one tablemap. For performance reasons we do this exactly once
  // per table at connection.
  // http://www.maxinmontreal.com/forums/viewtopic.php?f=110&t=19407&start=90#p138038
  int num_loaded_tablemaps = p_tablemap_loader->NumberOfTableMapsLoaded();
  int num_matching_tablemaps = 0;
  CString matching_tablemaps = "";
  for (int i=0; i<num_loaded_tablemaps; ++i) {
    // See if it matches the specified table map
    if (Check_TM_Against_Single_Window(i, hwnd)) {
      ++num_matching_tablemaps;
      // Build "list" of matching tablemaps
      matching_tablemaps += p_tablemap_loader->GetTablemapPathToLoad(i);
      matching_tablemaps += "\n";
    }
  }
  if (num_matching_tablemaps > 1) {
    char text[MAX_WINDOW_TITLE] = { 0 };
    GetWindowText(hwnd, text, sizeof(text));
    CString title = text;
    CString error_message;
    error_message.Format("%s%s%s%s%s%s%s%s%s",
      "More than one tablemap fits to the same table\n\n",
      matching_tablemaps,
      "\nTable: ", 
      title,
      "\n\nThese tablemaps need to be adapted:\n",
      "  * clientsizemin/max\n",
      "  * titletext(s)\n",
      "  * and/or tablepoints\n",
      "to make the tablemap-selection-process unambiguous.");
    MessageBox_Error_Warning(error_message);
  }
}

void CAutoConnector::set_attached_hwnd(const HWND table) {
  CSLock lock(m_critsec);
  _attached_hwnd = table;
  assert(p_sharedmem != NULL);
  p_sharedmem->MarkPokerWindowAsAttached(table);
}

BOOL CALLBACK EnumProcTopLevelWindowList(HWND hwnd, LPARAM lparam) {
			char title[256];
			GetWindowText(hwnd, title, sizeof(title));
			char className[256];
			GetClassName(hwnd, className, sizeof(className));
			write_log(Preferences()->debug_autoconnector(), 
				"[CAutoConnector] checking window hwnd handle [%d] title [%s] classname [%s]\n",
				hwnd, title, className);

	STableList	tablelisthold;
	int					tablemap_index = (int)(lparam);
	
  if (!IsWindowVisible(hwnd)) {
	  write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] Window [%d] is not visible\n", hwnd);
    return true;
  }
  // Since OH 11.1.0 We do no longer check for (GetParent(hwnd) != NULL) 
  // because we want OpenHoldem to be able to connect to popups
  // e.g. to click a confirmation-button
  // or maybe even do more complicated hopper-tasks in the future.
  write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] EnumProcTopLevelWindowList - candidate found [%d]- Tablemap nr. [%d]\n", hwnd, tablemap_index);
	// See if it matches the currently loaded table map
  if (Check_TM_Against_Single_Window(tablemap_index, hwnd)) { 
		// Filter out served tables already here,
		// otherwise the other list used in the dialog
		// to select windows manually will cause us lots of headaches,
		// as the lists will be of different size 
		// and the indexes will not match.
    if (p_sharedmem->PokerWindowAttached(hwnd)) {
      write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] Window candidate already served: [%d]\n", hwnd);
    } else if (p_popup_handler->WinIsOpenHoldem(hwnd)) {
      write_log(Preferences()->debug_popup_blocker(), "[CAutoConnector] Window belongs to OpenHoldem\n");
		}	else {
			write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] Adding window candidate to the list: [%d]\n", hwnd);
			tablelisthold.hwnd = hwnd;
      tablelisthold.tablemap_index = tablemap_index;
			g_tlist.Add(tablelisthold); 
		}
	}
   // there is no benefit in try to shoot an offline frame for a minimized window
   // check posted here as we don t want modify existing code and avoid 
   // exporting data when not necessary
  else if (WinIsMinimized(hwnd)) {
	  write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] [%d] Window is minimized\n", hwnd);
	  return true;
  }
   // if not match the scraper folder why not shot a replay a frame .....
   // the problem is that the current function is not delcaread as part of this class
   // for this reason we need to export the target window to elaborate it
  else if (p_autoconnector->UnConnectedReplayFrameController(hwnd, className, title)) {
	  write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] UnConnectedReplayFrame shooted for window: [%d]\n", hwnd);
  }
  return true;  // keep processing through entire list of windows
}

void CAutoConnector::WriteLogTableReset(CString event_and_reason) {
  // Log a new connection, plus the version-info
  // (because of all the guys who report "bugs" of outdated versions)
	write_log(k_always_log_basic_information,
		"\n"
		"==============================================\n"
		"%s\n"
    "==============================================\n"
		"%s"    // Version info already contains a newline
		"==============================================\n",
    event_and_reason,
		p_version_info->GetVersionInfo());
}

void CAutoConnector::FailedToConnectBecauseNoWindowInList() {
	p_sharedmem->RememberTimeOfLastFailedAttemptToConnect();
	GoIntoPopupBlockingMode();
}

void CAutoConnector::FailedToConnectProbablyBecauseAllTablesAlreadyServed() {
	write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] Attempt to connect did fail\n");
	p_sharedmem->RememberTimeOfLastFailedAttemptToConnect();
	GoIntoPopupBlockingMode();
}

void CAutoConnector::GoIntoPopupBlockingMode() {
	// We have a free instance that has nothing to do.
	// Care about potential popups here, once per auto-connector-heartbeat.
	write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] Not connected. Going into popup-blocking mode.\n");
	if (p_sharedmem->AnyWindowAttached())	{
		// Only handle popups if at least one bot is connected to a table.
		// Especially stop popup-handling if the last table got closed
		// to allow "normal" human work again.
		assert(p_popup_handler != NULL);
		p_popup_handler->HandleAllWindows();
	} else {
    write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] No table connected at all. No need for popup-blocking.\n");
  }
}

bool CAutoConnector::Connect(HWND targetHWnd) {
	int					line = 0, ret = 0;
	char				title[MAX_WINDOW_TITLE] = {0};
	int					SelectedItem = kUndefined;
	CString			current_path = "";
	BOOL				bFound = false;
  // Potential race-condition, as some objects
  // (especially GUI objects) get created by another thread.
  // We just skip connection if OH is not yet initialized.
  // http://www.maxinmontreal.com/forums/viewtopic.php?f=156&t=19706
  // 
  // We have to check and return very early, we must not do this
  // after locking the mutex, otherwiese we block other instances forever.
  // http://www.maxinmontreal.com/forums/viewtopic.php?f=110&t=19407&p=140417#p140417
  if (p_table_positioner == NULL) return false;
  if (p_autoplayer == NULL) return false;
  if (p_casino_interface == NULL) return false;
  if (p_engine_container == NULL) return false;
  if (p_flags_toolbar == NULL) return false;
  if (p_scraper == NULL) return false;
  if (p_sharedmem == NULL) return false;
  if (p_tablemap == NULL) return false;
  if (p_tablemap_loader == NULL) return false;
  if (p_table_state == NULL) return false;
  if (p_table_positioner == NULL) return false;
	write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] Connect(..)\n");
  ASSERT(_autoconnector_mutex->m_hObject != NULL); 
	write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] Locking autoconnector-mutex\n");
	if (!_autoconnector_mutex->Lock(500))	{
		write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] Could not grab mutex; early exit\n");
		return false; 
	}
  // Clear global list for holding table candidates
	g_tlist.RemoveAll();
	write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] Number of tablemaps loaded: %i\n",
    p_tablemap_loader->NumberOfTableMapsLoaded());
	for (int tablemap_index=0; tablemap_index<p_tablemap_loader->NumberOfTableMapsLoaded(); tablemap_index++) {
		write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] Going to check TM nr. %d out of %d\n", 
			tablemap_index, p_tablemap_loader->NumberOfTableMapsLoaded());
		Check_TM_Against_All_Windows_Or_TargetHWND(tablemap_index, targetHWnd);
	}
	// Put global candidate table list in table select dialog variables
	int n_window_candidates = (int) g_tlist.GetSize();
  write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] Number of table candidates: %i\n", 
    n_window_candidates);
	if (n_window_candidates == 0) {
		FailedToConnectBecauseNoWindowInList();
	}	else 	{
		SelectedItem = SelectTableMapAndWindowAutomatically();
		if (SelectedItem == kUndefined) {
			FailedToConnectProbablyBecauseAllTablesAlreadyServed();
		}	else {
			write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] Window [%d] selected\n", g_tlist[SelectedItem].hwnd);
      // Load correct tablemap, and save hwnd/rect/numchairs of table that we are "attached" to
			set_attached_hwnd(g_tlist[SelectedItem].hwnd);
      CheckIfWindowMatchesMoreThanOneTablemap(attached_hwnd());
			assert(p_tablemap != NULL);
      CString tablemap_to_load = p_tablemap_loader->GetTablemapPathToLoad(g_tlist[SelectedItem].tablemap_index);
			write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] Selected tablemap: %s\n", tablemap_to_load);
			p_tablemap->LoadTablemap(tablemap_to_load);
			write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] Tablemap successfully loaded\n");
  		// Create bitmaps
			p_scraper->CreateBitmaps();
			write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] Scraper-bitmaps created\n");
      // Clear scraper fields
			p_table_state->Reset();
      p_casino_interface->Reset();
			write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] Table state cleared\n");
      // Reset symbols
			p_engine_container->UpdateOnConnection();
      write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] UpdateOnConnection executed (during connection)\n");
			write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] Going to continue with scraper output and scraper DLL\n");
      // Reset "ScraperOutput" dialog, if it is live
			if (m_ScraperOutputDlg) {
				m_ScraperOutputDlg->Reset();
			}
			p_flags_toolbar->ResetButtonsOnConnect();
      // The main GUI gets created by another thread.
      // This can be slowed down if there are popups (parse-errors).
      // Handle the race-condition
      WAIT_FOR_CONDITION(PMainframe() != NULL)
      assert(PMainframe() != NULL);
			// Reset display
			PMainframe()->ResetDisplay();
      // log OH title bar text and table reset
      WriteLogTableReset("NEW CONNECTION");
      p_table_positioner->ResizeToTargetSize();
			p_table_positioner->PositionMyWindow();
			p_autoplayer->EngageAutoPlayerUponConnectionIfNeeded();
		}
	}
	write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] Unlocking autoconnector-mutex\n");
	_autoconnector_mutex->Unlock();
	return (SelectedItem != kUndefined);
}

void CAutoConnector::Disconnect(CString reason_for_disconnection) {
	write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] Disconnect()\n");
  if (!IsConnectedToAnything()) {
    // Be extra safe.
    // This stupid error happened, when OnTimer() only checked if the window 
    // still existed, but not if we were connected at all.
    // Then Diconnect() plus Connect() lead to freezing.
    write_log(k_always_log_errors, "[CAutoConnector] ERROR: Disconnect() called while not connected\n");
    return;
  }
  // First close scraper-output-dialog,
  // as an updating dialog without a connected table can crash.
  CDlgScraperOutput::DestroyWindowSafely();
  // Make sure autoplayer is off
  write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] Stopping autoplayer\n");
  p_autoplayer->EngageAutoplayer(false);
	// Wait for mutex - "forever" if necessary, as we have to clean up.
	ASSERT(_autoconnector_mutex->m_hObject != NULL); 
	write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] Locking autoconnector-mutex\n");
  _autoconnector_mutex->Lock(INFINITE); 
	p_engine_container->UpdateOnDisconnection();
	// Clear "attached" info
	set_attached_hwnd(NULL);
	// Unattach OH.
	p_flags_toolbar->UnattachOHFromPokerWindow();
	p_flags_toolbar->ResetButtonsOnDisconnect();
	// Release mutex as soon as possible, after critical work is done
	write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] Unlocking autoconnector-mutex\n");
	_autoconnector_mutex->Unlock();	
	// Delete bitmaps
	p_scraper->DeleteBitmaps();
  // Clear scraper fields
	p_table_state->Reset();
  p_casino_interface->Reset();
	// Reset symbols
	p_engine_container->UpdateOnConnection();
	write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] UpdateOnConnection executed (disconnection)\n");
	write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] Going to continue with window title\n");
	// Change window title
	p_openholdem_title->UpdateTitle();
	// Reset Display 
	PMainframe()->ResetDisplay();
	// Reset "ScraperOutput" dialog, if it is live
	if (m_ScraperOutputDlg)	{
		m_ScraperOutputDlg->Reset();
	}
  CString message;
  message.Format("DISCONNECTION -- %s", reason_for_disconnection);
	WriteLogTableReset(message);
	write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] Disconnect done\n");
}

int CAutoConnector::SelectTableMapAndWindowAutomatically() {
	write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] SelectTableMapAndWindowAutomatically(..)\n");
  int n_window_candidates = (int)g_tlist.GetSize();
	for (int i=0; i<n_window_candidates; ++i) {
		if (!p_sharedmem->PokerWindowAttached(g_tlist[i].hwnd))	{
			write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] Chosen (table, TM)-pair in list: %d\n", i);
			return i;
		}
	}
	// No appropriate table found
	write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] No appropriate table found.\n");
	return kUndefined;
}

bool CAutoConnector::UnConnectedReplayFrameController(const HWND hwnd, char* name_of_class, char* window_name) {
	// This engine has to be enabled in the preferences (page "Replay frames", default: off)
	if (!Preferences()->unconnected_replay_frames()) {
		return false;
	}
	CUnconnectedReplayFrame curf;
	// optimized to minimize the iteraction with the shared memory
	// Old code: the disk space was checked here, before everything else, so with a full disk
	// the warning came up for every visible window without a tablemap, even for a browser.
	// Now we check it directly before the shot, only for windows that really need a frame.
	//if (!curf.CheckForDiskFreeSpace()) {
	//	write_log(k_always_log_errors, "[CAutoConnector] Not enough free space for shooting unconnected frames: [%d]\n", hwnd);
	//	return false;
	//}
	//else if (!curf.CheckWindowForUnconnectedReplayFrame(hwnd, name_of_class, window_name)) {
	if (!curf.CheckWindowForUnconnectedReplayFrame(hwnd, name_of_class, window_name)) {
		write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] Window [%d] is not eligible for an offline replay frame\n", hwnd);
		return false;
	}
	else if (p_sharedmem->WindowIspresentInList(hwnd)) {
		write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] Frame already shooted for window [%d]\n", hwnd);
		return false;
	}
	// EnumProcTopLevelWindowList() gets called once per tablemap, so up to now
	// we only know that one single tablemap does not match.
	// If any other tablemap matches then OH will connect to this table
	// and we neither need an unconnected frame nor want to delay the connection.
	for (int i = 0; i < p_tablemap_loader->NumberOfTableMapsLoaded(); ++i) {
		if (Check_TM_Against_Single_Window(i, hwnd)) {
			write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] Window [%d] matches tablemap nr. [%d], no unconnected frame\n", hwnd, i);
			return false;
		}
	}
	// Some clients (CoinPoker) need some seconds to draw a new table.
	// Up to then the window is black: no frame and not added to the list,
	// so we try it again at the next scan.
	if (curf.WindowIsStillEmpty(hwnd)) {
		write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] Window [%d] not drawn yet, trying again later\n", hwnd);
		return false;
	}
	if (!curf.CheckForDiskFreeSpace()) {
		write_log(k_always_log_errors, "[CAutoConnector] Not enough free space for shooting unconnected frames: [%d]\n", hwnd);
		return false;
	}
	//curf.GetWindowDisplayAffinityValue(hwnd);
	write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] Going to shot an unconnected replay frame for window: [%d]\n", hwnd);
	curf.directoryPath = curf.CreateOfflineReplaySessionDirectoryIfNecessary();
	if (!p_sharedmem->is_initialized_counter()) {
		curf.counter = curf.GetExistingScreenshotCount(curf.directoryPath);
		p_sharedmem->initialize_counter();
		p_sharedmem->UpdateCounter(curf.counter);
	}
	else {
		curf.counter = p_sharedmem->ReadCounter();
	}
	// the engine potentially do the scrape when the hndle exist
	// but the bit map info are not displayed yet - we haven t update 
	// neither the vector list nor the counter - busy_waiting 
	// for guarantee the thread resume at the right time to avoid :
	// - possible black or partial black scraper output
	// - race condition by uncoordinated shared memory access
	// Old code: the busy waiting kept one CPU core at 100% for the whole time.
	// Sleep() is as safe here: this thread holds the autoconnector mutex during
	// the complete Connect(), so no other instance can change the list or the counter.
	// If a client needs more time to draw its window (black frame) then increase the value.
	//curf.BusyWaiting(800);
	// Only an unconnected instance gets here, so 1 second does not slow down any running table.
	// With more than 15 new tables at once the watchdog of another instance
	// would consider this one as frozen and kill it, so we have to shout "ALIVE!" here, too,
	// as THF did in CFormulaParser::ParseFormula().
	assert(p_watchdog != NULL);
	p_watchdog->MarkThisInstanceAsAlive();
	Sleep(1000);
	// The window was only checked before the waiting and could be gone now.
	// Shooting a closed window creates an empty bitmap (54 bytes, header only),
	// a minimized one has no useful content. We neither update the counter nor the list,
	// so a minimized window gets its frame later, once it is restored.
	if (!IsWindow(hwnd) || WinIsMinimized(hwnd)) {
		write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] Window [%d] closed or minimized while waiting, no frame\n", hwnd);
		return false;
	}
	// hwnd vector for sharedmem from 0..49
	// New code: first take a slot in the list, then shoot. Without a free slot we don't shoot,
	// otherwise the same window would get shot again at every scan and fill the HDD.
	// The list reuses the slots of closed windows, so it should never be full.
	if (!p_sharedmem->InsertWindowInList(hwnd)) {
		write_log(k_always_log_errors, "[CAutoConnector] HWND vector for list of collected windows full\n"
			                           "[CAutoConnector] Impossible add the window [%d] to the list, no frame\n", hwnd);
		// Safety net: should never happen, but if it does then the user has to know it.
		// The box gets its own thread, so it blocks neither the heartbeat nor the autoconnector mutex.
		// Only once per instance, otherwise every scan would open another box.
		static bool warning_shown = false;
		if (!warning_shown) {
			warning_shown = true;
			AfxBeginThread([](LPVOID) -> UINT {
				MessageBox_Error_Warning("It appears that the vector used to keep trace of the unconnected frames is full.\n"
					"No more frames will be created for new poker windows that do not match any TM\n"
					"until some of the already collected windows get closed.\n"
					"For more info please get in contact with the dev team\n",
					"CUnconnectedReplayFramesShooter - SHARED MEMORY");
				return 0;
			}, NULL);
		}
		return false;
	}
	write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] Window [%d] added to the list of collected windows\n", hwnd);
	// Only for the log, so don't even collect the data if the log is disabled
	if (Preferences()->debug_autoconnector()) {
		curf.PrintWindowDimensions(hwnd);
	}
	curf.filePath.Format("%s\\frame%06d.bmp", curf.directoryPath.GetString(), curf.counter);
	curf.CaptureWindowBMP(hwnd, curf.filePath.GetString());
	// once the correct access order is ensured by using
	// busy_waiting instead of std sleep function 
	// is possible access the memory and update all
	p_sharedmem->IncrementCounter();
	// Old code: the window was added to the list here, after the shot.
	// If the list was full then the message box blocked the heartbeat of this instance
	// while it was holding the autoconnector mutex: the other instances could not connect
	// and after 15 seconds the watchdog of another instance killed this one as frozen.
	//if (p_sharedmem->InsertWindowInList(hwnd)) {
	//	write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] Window [%d] added to the list of collected windows\n", hwnd);
	//}
	//// sharedmem and dynamic memory allocator are not friend (at least with stdl)
	//// should never happen but anyay.....
	//else {
	//	write_log(k_always_log_errors, "[CAutoConnector] HWND vector for list of collected windows full\n"
	//		                           "[CAutoConnector] Impossible add the window [%d] to the list\n", hwnd);
	//	// At this point the engine could potentially fill the HDD with multiple and useless frames
	//	// to avoid this we emit a runtime msgbox error here that :
	//	// - will not stop or broke any running istances
	//	// - will keep the current isntnce awaiting input by warning the user
	//	MessageBox_Error_Warning("It appears that the vector used to keep trace of the unconnected frames is full.\n"
	//		"A total istances restart is required to clean up the vector otherwise multiple frames \n"
	//		"will be created for all poker window that will not match any TM and are not\n"
	//		"added to the vector yet - at least until all OH instances are restarted -\n"
	//		"For more info please get in contact with the dev team\n",
	//		"CUnconnectedReplayFramesShooter - SHARED MEMORY");
	//}
	return true;
}

double CAutoConnector::SecondsSinceLastFailedAttemptToConnect() {
	time_t last_failed_attempt_to_connect = p_sharedmem->GetTimeOfLastFailedAttemptToConnect(); 
	time_t CurrentTime;
	time(&CurrentTime);
	double _TimeSincelast_failed_attempt_to_connect = difftime(CurrentTime, last_failed_attempt_to_connect);
	write_log(Preferences()->debug_autoconnector(), "[CAutoConnector] TimeSincelast_failed_attempt_to_connect %f\n", _TimeSincelast_failed_attempt_to_connect);
	return _TimeSincelast_failed_attempt_to_connect;
}
