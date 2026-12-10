#pragma once

#include <functional>
#include <vector>

#ifndef FILE_DEVICE_UNKNOWN
#define FILE_DEVICE_UNKNOWN 0x00000022
#endif

#include <ddk/d4iface.h>
#include <ddk/d4drvif.h>
#include <sudovda/sudovda.h>

namespace VDISPLAY {
	enum class DRIVER_STATUS {
		UNKNOWN              = 1,
		OK                   = 0,
		FAILED               = -1,
		VERSION_INCOMPATIBLE = -2,
		WATCHDOG_FAILED      = -3
	};

	extern HANDLE SUDOVDA_DRIVER_HANDLE;

	LONG getDeviceSettings(const wchar_t* deviceName, DEVMODEW& devMode);
	LONG changeDisplaySettings(const wchar_t* deviceName, int width, int height, int refresh_rate);
	LONG changeDisplaySettings2(const wchar_t* deviceName, int width, int height, int refresh_rate, bool bApplyIsolated=false);	
	std::wstring getPrimaryDisplay();
	bool setPrimaryDisplay(const wchar_t* primaryDeviceName);
	bool getDisplayHDRByName(const wchar_t* displayName);
	bool setDisplayHDRByName(const wchar_t* displayName, bool enableAdvancedColor);
	// Windows display scaling (percent, e.g. 250) for the display with this GDI name.
	// Returns the scaling now in effect, or -1 if it could not be read.
	int setDisplayScaleByName(const wchar_t* displayName, int percent);
	// The Windows display scaling (percent) now in effect, or -1
	int getDisplayScaleByName(const wchar_t* displayName);

	void closeVDisplayDevice();
	DRIVER_STATUS openVDisplayDevice();
	bool startPingThread(std::function<void()> failCb);
	bool setRenderAdapterByName(const std::wstring& adapterName);
	std::wstring createVirtualDisplay(
		const char* s_client_uid,
		const char* s_client_name,
		uint32_t width,
		uint32_t height,
		uint32_t fps,
		const GUID& guid
	);
	bool removeVirtualDisplay(const GUID& guid);

	// Fold build: the layout of the PC's own displays (which are on, where they sit,
	// their size) from before a virtual display was added, so it can be put back when
	// the virtual display goes away while the app keeps running (trackpad mode).
	// Remember the active layout. Call right before adding a virtual display.
	bool saveDisplayLayout();
	// Displays that were on in the remembered layout, or -1 if none is remembered
	int savedDisplayLayoutSize();
	// Wait for a removed display to leave the layout and for Windows to settle, then put
	// the remembered layout back if Windows didn't. True if the layout now matches it.
	bool restoreDisplayLayout(const wchar_t* removedDisplayName);
	void clearSavedDisplayLayout();
	// Whether a display other than this one is on
	bool hasOtherActiveDisplay(const wchar_t* displayName);

	std::vector<std::wstring> matchDisplay(std::wstring sMatch);
}
