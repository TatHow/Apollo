#include <windows.h>
#include <iostream>
#include <vector>
#include <setupapi.h>
#include <initguid.h>
#include <combaseapi.h>
#include <thread>
#include <algorithm>
#include <cstdlib>
#include <mutex>
#include <string_view>

#include <wrl/client.h>
#include <dxgi.h>
#include <highlevelmonitorconfigurationapi.h>
#include <physicalmonitorenumerationapi.h>
#include <dxgi1_6.h>

#include "virtual_display.h"

using namespace SUDOVDA;

namespace VDISPLAY {
// {dff7fd29-5b75-41d1-9731-b32a17a17104}
// static const GUID DEFAULT_DISPLAY_GUID = { 0xdff7fd29, 0x5b75, 0x41d1, { 0x97, 0x31, 0xb3, 0x2a, 0x17, 0xa1, 0x71, 0x04 } };

HANDLE SUDOVDA_DRIVER_HANDLE = INVALID_HANDLE_VALUE;

// START ISOLATED DISPLAY DECLARATIONS
struct positionwidthheight;
struct coordinates;
struct coordinatesdifferences;
struct coordinates
{
	int x;
	int y;
};

struct positionwidthheight
{
	struct coordinates position;
	int width;
	int height;
	int modeindex;
};

struct coordinatesdifferences
{
	struct coordinates left;
	struct coordinates right;
	struct coordinates Difference;
	struct coordinates AbsDifference;

};

std::vector <std::wstring> matchDisplay(std::wstring sMatch);
std::vector< struct positionwidthheight*>rearrangeVirtualDisplayForLowerRight(std::vector< struct positionwidthheight*> displays);
std::string printAllDisplays(std::vector< struct positionwidthheight*> displays);
std::vector < struct coordinates > moveToBeConnected(std::vector < struct coordinates > unknown, std::vector< struct coordinates> connected);

// END ISOLATED DISPLAY DECLARATIONS

LONG getDeviceSettings(const wchar_t* deviceName, DEVMODEW& devMode) {
	devMode.dmSize = sizeof(DEVMODEW);
	return EnumDisplaySettingsW(deviceName, ENUM_CURRENT_SETTINGS, &devMode);
}

LONG changeDisplaySettings2(const wchar_t* deviceName, int width, int height, int refresh_rate, bool bApplyIsolated) {
	UINT32 pathCount = 0;
	UINT32 modeCount = 0;
	if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount)) {
		wprintf(L"[SUDOVDA] Failed to query display configuration size.\n");
		return ERROR_INVALID_PARAMETER;
	}

	std::vector<DISPLAYCONFIG_PATH_INFO> pathArray(pathCount);
	std::vector<DISPLAYCONFIG_MODE_INFO> modeArray(modeCount);
	std::vector<struct positionwidthheight *> displayArray;
	struct positionwidthheight *pCurrentElement;

	if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, pathArray.data(), &modeCount, modeArray.data(), nullptr) != ERROR_SUCCESS) {
		wprintf(L"[SUDOVDA] Failed to query display configuration.\n");
		return ERROR_INVALID_PARAMETER;
	}

	bool bAtVirtualDisplay;
	bool bVirtualDisplayAlreadyAdded = false;
	std::string sDisplayOutput;

	if (bApplyIsolated == true)
	{
		for (UINT32 i = 0; i < pathCount; i++) {
			DISPLAYCONFIG_SOURCE_DEVICE_NAME sourceName = {};
			sourceName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
			sourceName.header.size = sizeof(sourceName);
			sourceName.header.adapterId = pathArray[i].sourceInfo.adapterId;
			sourceName.header.id = pathArray[i].sourceInfo.id;
			bAtVirtualDisplay = false;

			if (DisplayConfigGetDeviceInfo(&sourceName.header) != ERROR_SUCCESS) {
				continue;
			}

			auto* sourceInfo = &pathArray[i].sourceInfo;
			auto* targetInfo = &pathArray[i].targetInfo;

			if (std::wstring_view(sourceName.viewGdiDeviceName) == std::wstring_view(deviceName))
			{
				bAtVirtualDisplay = true;
			}

			if ( true ) {
				for (UINT32 j = 0; j < modeCount; j++) {
					if (
						modeArray[j].infoType == DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE &&
						modeArray[j].adapterId.HighPart == sourceInfo->adapterId.HighPart &&
						modeArray[j].adapterId.LowPart == sourceInfo->adapterId.LowPart &&
						modeArray[j].id == sourceInfo->id
						) {
						auto* sourceMode = &modeArray[j].sourceMode;

						wprintf(L"[SUDOVDA] Current mode found: [%dx%dx%d]\n", sourceMode->width, sourceMode->height, targetInfo->refreshRate);

						pCurrentElement = new (struct positionwidthheight);

						pCurrentElement->position.x = modeArray[j].sourceMode.position.x;
						pCurrentElement->position.y = modeArray[j].sourceMode.position.y;
						pCurrentElement->height = modeArray[j].sourceMode.height;
						pCurrentElement->width = modeArray[j].sourceMode.width;
						pCurrentElement->modeindex = j;

						// This is the virtual display - insert at the front of the vector
						if (bAtVirtualDisplay == true && bVirtualDisplayAlreadyAdded == false)
						{
							displayArray.insert( displayArray.begin()+0, pCurrentElement);
							bVirtualDisplayAlreadyAdded = true;
						} else 	{
							displayArray.push_back(pCurrentElement);
						}
					}
				}
			}
		}

		sDisplayOutput = "";
		sDisplayOutput += "Before: \n";
		sDisplayOutput += printAllDisplays(displayArray);

		displayArray = rearrangeVirtualDisplayForLowerRight(displayArray);

		sDisplayOutput += "";
		sDisplayOutput += "After: \n";
		sDisplayOutput += printAllDisplays(displayArray);

		int iIndex;
		int xdifference, ydifference = 0;
		for (iIndex = 0; iIndex < displayArray.size(); iIndex += 1)
		{

			// Find the primary display and get the offset to apply to all of the displays to keep the same primary
			if( modeArray[(displayArray[iIndex]->modeindex)].sourceMode.position.x == 0 &&
			    modeArray[(displayArray[iIndex]->modeindex)].sourceMode.position.y == 0 )
				{
					xdifference = (displayArray[iIndex]->position.x) * -1;
					ydifference = (displayArray[iIndex]->position.y) * -1;
					break;
				}
		}

		// Set all of the OS Displays to their new locations; Do not change the primary
		// Update the real vector for the system call
		for (iIndex = 0; iIndex < displayArray.size(); iIndex += 1)
		{
			modeArray[(displayArray[iIndex]->modeindex)].sourceMode.position.x = displayArray[iIndex]->position.x + xdifference;
			modeArray[(displayArray[iIndex]->modeindex)].sourceMode.position.y = displayArray[iIndex]->position.y + ydifference;
			modeArray[(displayArray[iIndex]->modeindex)].sourceMode.height = displayArray[iIndex]->height;
			modeArray[(displayArray[iIndex]->modeindex)].sourceMode.width = displayArray[iIndex]->width;
		}

		// Apply the changes only if the virtual display was found
		if( bVirtualDisplayAlreadyAdded == true ) {
			LONG status = SetDisplayConfig(
				pathCount,
				pathArray.data(),
				modeCount,
				modeArray.data(),
				SDC_APPLY
				| SDC_USE_SUPPLIED_DISPLAY_CONFIG
				| SDC_SAVE_TO_DATABASE
			);
			if (status != ERROR_SUCCESS) {
				wprintf(L"[SUDOVDA] Failed to apply display settings.\n");
			} else {
				wprintf(L"[SUDOVDA] Display settings updated successfully.\n");
			}
		}
		for (iIndex = 0; iIndex < displayArray.size(); iIndex += 1)
		{
			if (displayArray[iIndex] != nullptr)
			{
				delete displayArray[iIndex];
			}
			displayArray.clear();
		}
	}

	// After performing the isolated display movements, do the regular movements
	for (UINT32 i = 0; i < pathCount; i++) {
		DISPLAYCONFIG_SOURCE_DEVICE_NAME sourceName = {};
		sourceName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
		sourceName.header.size = sizeof(sourceName);
		sourceName.header.adapterId = pathArray[i].sourceInfo.adapterId;
		sourceName.header.id = pathArray[i].sourceInfo.id;

		if (DisplayConfigGetDeviceInfo(&sourceName.header) != ERROR_SUCCESS) {
			continue;
		}

		auto* sourceInfo = &pathArray[i].sourceInfo;
		auto* targetInfo = &pathArray[i].targetInfo;

		if (std::wstring_view(sourceName.viewGdiDeviceName) == std::wstring_view(deviceName)) {
			wprintf(L"[SUDOVDA] Display found: %ls\n", deviceName);
			for (UINT32 j = 0; j < modeCount; j++) {
				if (
					modeArray[j].infoType == DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE &&
					modeArray[j].adapterId.HighPart == sourceInfo->adapterId.HighPart &&
					modeArray[j].adapterId.LowPart == sourceInfo->adapterId.LowPart &&
					modeArray[j].id == sourceInfo->id
				) {
					auto* sourceMode = &modeArray[j].sourceMode;

					wprintf(L"[SUDOVDA] Current mode found: [%dx%dx%d]\n", sourceMode->width, sourceMode->height, targetInfo->refreshRate);

					sourceMode->width = width;
					sourceMode->height = height;

					targetInfo->refreshRate = {(UINT32)refresh_rate, 1000};

					// Apply the changes
					LONG status = SetDisplayConfig(
						pathCount,
						pathArray.data(),
						modeCount,
						modeArray.data(),
						SDC_APPLY
						| SDC_USE_SUPPLIED_DISPLAY_CONFIG
						| SDC_SAVE_TO_DATABASE
					);
					if (status != ERROR_SUCCESS) {
						wprintf(L"[SUDOVDA] Failed to apply display settings.\n");
					} else {
						wprintf(L"[SUDOVDA] Display settings updated successfully.\n");
					}

					return status;
				}
			}

			wprintf(L"[SUDOVDA] Mode [%dx%dx%d] not found for display: %ls\n", width, height, refresh_rate, deviceName);
			return ERROR_INVALID_PARAMETER;
		}
	}

	wprintf(L"[SUDOVDA] Display not found: %ls\n", deviceName);
	return ERROR_DEVICE_NOT_CONNECTED;
}

LONG changeDisplaySettings(const wchar_t* deviceName, int width, int height, int refresh_rate) {
	DEVMODEW devMode = {};
	devMode.dmSize = sizeof(devMode);

	// Old method to set at least baseline refresh rate
	if (EnumDisplaySettingsW(deviceName, ENUM_CURRENT_SETTINGS, &devMode)) {
		DWORD targetRefreshRate = refresh_rate / 1000;
		DWORD altRefreshRate = targetRefreshRate;

		if (refresh_rate % 1000) {
			if (refresh_rate % 1000 >= 900) {
				targetRefreshRate += 1;
			} else {
				altRefreshRate += 1;
			}
		} else {
			altRefreshRate -= 1;
		}

		wprintf(L"[SUDOVDA] Applying baseline display mode [%dx%dx%d] for %ls.\n", width, height, targetRefreshRate, deviceName);

		devMode.dmPelsWidth = width;
		devMode.dmPelsHeight = height;
		devMode.dmDisplayFrequency = targetRefreshRate;
		devMode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_DISPLAYFREQUENCY;

		auto res = ChangeDisplaySettingsExW(deviceName, &devMode, NULL, CDS_UPDATEREGISTRY, NULL);

		if (res != ERROR_SUCCESS) {
			wprintf(L"[SUDOVDA] Failed to apply baseline display mode, trying alt mode: [%dx%dx%d].\n", width, height, altRefreshRate);
			devMode.dmDisplayFrequency = altRefreshRate;
			res = ChangeDisplaySettingsExW(deviceName, &devMode, NULL, CDS_UPDATEREGISTRY, NULL);
			if (res != ERROR_SUCCESS) {
				wprintf(L"[SUDOVDA] Failed to apply alt baseline display mode.\n");
			}
		}

		if (res == ERROR_SUCCESS) {
			wprintf(L"[SUDOVDA] Baseline display mode applied successfully.");
		}
	}

	// Use new method to set refresh rate if fine tuned
	return changeDisplaySettings2(deviceName, width, height, refresh_rate);
}


std::wstring getPrimaryDisplay() {
	DISPLAY_DEVICEW displayDevice;
	displayDevice.cb = sizeof(DISPLAY_DEVICE);

	std::wstring primaryDeviceName;

	int deviceIndex = 0;
	while (EnumDisplayDevicesW(NULL, deviceIndex, &displayDevice, 0)) {
		if (displayDevice.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) {
			primaryDeviceName = displayDevice.DeviceName;
			break;
		}
		deviceIndex++;
	}

	return primaryDeviceName;
}

bool setPrimaryDisplay(const wchar_t* primaryDeviceName) {
	DEVMODEW primaryDevMode{};
	if (!getDeviceSettings(primaryDeviceName, primaryDevMode)) {
		return false;
	};

	int offset_x = primaryDevMode.dmPosition.x;
	int offset_y = primaryDevMode.dmPosition.y;

	LONG result;

	DISPLAY_DEVICEW displayDevice;
	displayDevice.cb = sizeof(DISPLAY_DEVICEA);
	int device_index = 0;

	while (EnumDisplayDevicesW(NULL, device_index, &displayDevice, 0)) {
		device_index++;
		if (!(displayDevice.StateFlags & DISPLAY_DEVICE_ACTIVE)) {
			continue;
		}

		DEVMODEW devMode{};
		if (getDeviceSettings(displayDevice.DeviceName, devMode)) {
			devMode.dmPosition.x -= offset_x;
			devMode.dmPosition.y -= offset_y;
			devMode.dmFields = DM_POSITION;

			result = ChangeDisplaySettingsExW(displayDevice.DeviceName, &devMode, NULL, CDS_UPDATEREGISTRY | CDS_NORESET, NULL);
			if (result != DISP_CHANGE_SUCCESSFUL) {
				wprintf(L"[SUDOVDA] Changing config for display %ls failed!\n\n", displayDevice.DeviceName);
				return false;
			}
		}
	}

	// Update primary device's config to ensure it's primary
	primaryDevMode.dmPosition.x = 0;
	primaryDevMode.dmPosition.y = 0;
	primaryDevMode.dmFields = DM_POSITION;
	result = ChangeDisplaySettingsExW(primaryDeviceName, &primaryDevMode, NULL, CDS_UPDATEREGISTRY | CDS_NORESET | CDS_SET_PRIMARY, NULL);
	if (result != DISP_CHANGE_SUCCESSFUL) {
		wprintf(L"[SUDOVDA] Changing config for primary display %ls failed!\n\n", primaryDeviceName);
		return false;
	}

	wprintf(L"[SUDOVDA] Applying primary display %ls ...\n\n", primaryDeviceName);

	result = ChangeDisplaySettingsExW(NULL, NULL, NULL, 0, NULL);
	if (result != DISP_CHANGE_SUCCESSFUL) {
		wprintf(L"[SUDOVDA] Applying display coinfig failed!\n\n");
		return false;
	}

	return true;
}

bool findDisplayIds(const wchar_t* displayName, LUID& adapterId, uint32_t& targetId) {
	UINT32 pathCount;
	UINT32 modeCount;
	if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount)) {
		return false;
	}

	std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
	std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
	if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount, modes.data(), nullptr)) {
		return false;
	}

	auto path = std::find_if(paths.begin(), paths.end(), [&displayName](DISPLAYCONFIG_PATH_INFO _path) {
		DISPLAYCONFIG_PATH_SOURCE_INFO sourceInfo = _path.sourceInfo;

		DISPLAYCONFIG_SOURCE_DEVICE_NAME sourceName = {};
		sourceName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
		sourceName.header.size = sizeof(sourceName);
		sourceName.header.adapterId = sourceInfo.adapterId;
		sourceName.header.id = sourceInfo.id;

		if (DisplayConfigGetDeviceInfo(&sourceName.header) != ERROR_SUCCESS) {
			return false;
		}

		return std::wstring_view(displayName) == sourceName.viewGdiDeviceName;
	});

	if (path == paths.end()) {
		return false;
	}

	adapterId = path->sourceInfo.adapterId;
	targetId = path->targetInfo.id;

	return true;
}

bool getDisplayHDR(const LUID& adapterLuid, const wchar_t* displayName) {
	Microsoft::WRL::ComPtr<IDXGIFactory1> dxgiFactory;
	HRESULT hr = CreateDXGIFactory1(IID_PPV_ARGS(&dxgiFactory));
	if (FAILED(hr)) {
		wprintf(L"[SUDOVDA] CreateDXGIFactory1 failed in getDisplayHDR! hr=0x%lx\n", hr);
		return false;
	}

	for (UINT adapterIdx = 0; ; ++adapterIdx) {
		Microsoft::WRL::ComPtr<IDXGIAdapter1> currentAdapter;
		hr = dxgiFactory->EnumAdapters1(adapterIdx, currentAdapter.ReleaseAndGetAddressOf());

		if (hr == DXGI_ERROR_NOT_FOUND) {
			break; // No more adapters
		}
		if (FAILED(hr)) {
			wprintf(L"[SUDOVDA] EnumAdapters1 failed for index %u in getDisplayHDR! hr=0x%lx\n", adapterIdx, hr);
			break;
		}

		DXGI_ADAPTER_DESC1 adapterDesc;
		hr = currentAdapter->GetDesc1(&adapterDesc);
		if (FAILED(hr)) {
			wprintf(L"[SUDOVDA] GetDesc1 (Adapter) failed for index %u in getDisplayHDR! hr=0x%lx\n", adapterIdx, hr);
			continue;
		}

		if (adapterDesc.AdapterLuid.LowPart == adapterLuid.LowPart &&
			adapterDesc.AdapterLuid.HighPart == adapterLuid.HighPart) {

			std::wstring_view displayName_view{displayName};

			// Adapter found. Now iterate its outputs and match against targetGdiDeviceName.
			for (UINT outputIdx = 0; ; ++outputIdx) {
				Microsoft::WRL::ComPtr<IDXGIOutput> dxgiOutput;
				hr = currentAdapter->EnumOutputs(outputIdx, dxgiOutput.ReleaseAndGetAddressOf());

				if (hr == DXGI_ERROR_NOT_FOUND) {
					wprintf(L"[SUDOVDA] No more DXGI outputs on matched adapter for GDI name %ls.\n", displayName);
					break; // No more outputs on this adapter
				}
				if (FAILED(hr) || !dxgiOutput) {
					continue; // Error, try next output
				}

				DXGI_OUTPUT_DESC dxgiOutputDesc;
				hr = dxgiOutput->GetDesc(&dxgiOutputDesc);
				if (FAILED(hr)) {
					continue;
				}

				MONITORINFOEXW monitorInfoEx = {};
				monitorInfoEx.cbSize = sizeof(MONITORINFOEXW);
				if (GetMonitorInfoW(dxgiOutputDesc.Monitor, &monitorInfoEx)) {
					if (displayName_view == monitorInfoEx.szDevice) {
						// This is the correct output!
						wprintf(L"[SUDOVDA] Matched DXGI output GDI name: %ls\n", monitorInfoEx.szDevice);
						Microsoft::WRL::ComPtr<IDXGIOutput6> dxgiOutput6;
						hr = dxgiOutput.As(&dxgiOutput6);

						if (SUCCEEDED(hr) && dxgiOutput6) {
							DXGI_OUTPUT_DESC1 outputDesc1;
							hr = dxgiOutput6->GetDesc1(&outputDesc1);
							if (SUCCEEDED(hr)) {
								if (outputDesc1.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020) {
									return true; // HDR Active
								}
							} else {
								wprintf(L"[SUDOVDA] GetDesc1 (Output) failed for %ls. hr=0x%lx\n", monitorInfoEx.szDevice, hr);
							}
						} else {
							wprintf(L"[SUDOVDA] QueryInterface for IDXGIOutput6 failed for %ls. hr=0x%lx. HDR check method not available or output not capable.\n", monitorInfoEx.szDevice, hr);
						}
						// Matched the output, checked HDR (it was false or error). This is the only output we care about for this adapter.
						return false; // Return false as HDR not active or error for this specific display
					}
				} else {
					DWORD lastError = GetLastError();
					wprintf(L"[SUDOVDA] GetMonitorInfoW failed for HMONITOR 0x%p from DXGI output %ls. Error: %lu\n", dxgiOutputDesc.Monitor, dxgiOutputDesc.DeviceName, lastError);
				}
			} // end output enumeration loop for the matched adapter

			// If output loop completes, the targetGdiDeviceName was not found among this adapter's DXGI outputs.
			wprintf(L"[SUDOVDA] Target GDI name %ls not found among DXGI outputs of the matched adapter.\n", displayName);
			return false;
		}
	} // end adapter enumeration loop

	// If adapter loop completes without finding the adapterLuidFromCaller
	wprintf(L"[SUDOVDA] Target adapter LUID {%lx-%lx} not found via DXGI.\n", adapterLuid.HighPart, adapterLuid.LowPart);
	return false;
}

bool setDisplayHDR(const LUID& adapterId, const uint32_t& targetId, bool enableAdvancedColor) {
	DISPLAYCONFIG_SET_ADVANCED_COLOR_STATE setHdrInfo = {};
	setHdrInfo.header.type = DISPLAYCONFIG_DEVICE_INFO_SET_ADVANCED_COLOR_STATE;
	setHdrInfo.header.size = sizeof(setHdrInfo);
	setHdrInfo.header.adapterId = adapterId;
	setHdrInfo.header.id = targetId;
	setHdrInfo.enableAdvancedColor = enableAdvancedColor;

	return DisplayConfigSetDeviceInfo(&setHdrInfo.header) == ERROR_SUCCESS;
}

bool getDisplayHDRByName(const wchar_t* displayName) {
	LUID adapterId;
	uint32_t targetId;

	if (!findDisplayIds(displayName, adapterId, targetId)) {
		wprintf(L"[SUDOVDA] Failed to find display IDs for %ls!\n", displayName);
		return false;
	}

	return getDisplayHDR(adapterId, displayName);
}

// Undocumented DisplayConfig requests behind the Settings app's "Scale" option
// (the same ones used by tools such as SetDPI). Scale values are steps relative
// to the display's recommended scale.
namespace {
	constexpr int DPI_SCALE_GET = -3;
	constexpr int DPI_SCALE_SET = -4;
	constexpr int DPI_VALUES[] = {100, 125, 150, 175, 200, 225, 250, 300, 350, 400, 450, 500};
	constexpr int DPI_VALUE_COUNT = sizeof(DPI_VALUES) / sizeof(DPI_VALUES[0]);

	struct dpi_scale_get_t {
		DISPLAYCONFIG_DEVICE_INFO_HEADER header;
		int32_t minScaleRel;
		int32_t curScaleRel;
		int32_t maxScaleRel;
	};

	struct dpi_scale_set_t {
		DISPLAYCONFIG_DEVICE_INFO_HEADER header;
		int32_t scaleRel;
	};

	bool findDisplaySource(const wchar_t* displayName, LUID& adapterId, uint32_t& sourceId) {
		UINT32 pathCount;
		UINT32 modeCount;
		if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount)) {
			return false;
		}
		std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
		std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
		if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount, modes.data(), nullptr)) {
			return false;
		}
		for (UINT32 i = 0; i < pathCount; i++) {
			DISPLAYCONFIG_SOURCE_DEVICE_NAME sourceName = {};
			sourceName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
			sourceName.header.size = sizeof(sourceName);
			sourceName.header.adapterId = paths[i].sourceInfo.adapterId;
			sourceName.header.id = paths[i].sourceInfo.id;
			if (DisplayConfigGetDeviceInfo(&sourceName.header) != ERROR_SUCCESS) {
				continue;
			}
			if (std::wstring_view(displayName) == sourceName.viewGdiDeviceName) {
				adapterId = paths[i].sourceInfo.adapterId;
				sourceId = paths[i].sourceInfo.id;
				return true;
			}
		}
		return false;
	}

	bool getDpiScale(const LUID& adapterId, uint32_t sourceId, dpi_scale_get_t& info) {
		info = {};
		info.header.type = (DISPLAYCONFIG_DEVICE_INFO_TYPE) DPI_SCALE_GET;
		info.header.size = sizeof(info);
		info.header.adapterId = adapterId;
		info.header.id = sourceId;
		return DisplayConfigGetDeviceInfo(&info.header) == ERROR_SUCCESS;
	}
}

int setDisplayScaleByName(const wchar_t* displayName, int percent) {
	LUID adapterId;
	uint32_t sourceId;
	if (!findDisplaySource(displayName, adapterId, sourceId)) {
		return -1;
	}

	dpi_scale_get_t info;
	if (!getDpiScale(adapterId, sourceId, info)) {
		return -1;
	}

	// The recommended scale sits at index -minScaleRel of the value table
	int recommended = -info.minScaleRel;
	int current = recommended + info.curScaleRel;
	int maxIndex = (std::min)(recommended + info.maxScaleRel, DPI_VALUE_COUNT - 1);
	auto valueAt = [](int index) {
		return DPI_VALUES[std::clamp(index, 0, DPI_VALUE_COUNT - 1)];
	};

	int target = 0;
	for (int i = 0; i < DPI_VALUE_COUNT; i++) {
		if (std::abs(DPI_VALUES[i] - percent) < std::abs(DPI_VALUES[target] - percent)) {
			target = i;
		}
	}
	target = std::clamp(target, 0, (std::max)(maxIndex, 0));

	if (target != current) {
		dpi_scale_set_t request = {};
		request.header.type = (DISPLAYCONFIG_DEVICE_INFO_TYPE) DPI_SCALE_SET;
		request.header.size = sizeof(request);
		request.header.adapterId = adapterId;
		request.header.id = sourceId;
		request.scaleRel = target - recommended;
		DisplayConfigSetDeviceInfo(&request.header);

		if (!getDpiScale(adapterId, sourceId, info)) {
			return -1;
		}
		current = recommended + info.curScaleRel;
	}

	return valueAt(current);
}

int getDisplayScaleByName(const wchar_t* displayName) {
	LUID adapterId;
	uint32_t sourceId;
	dpi_scale_get_t info;
	if (!findDisplaySource(displayName, adapterId, sourceId) || !getDpiScale(adapterId, sourceId, info)) {
		return -1;
	}
	int index = -info.minScaleRel + info.curScaleRel;
	return DPI_VALUES[std::clamp(index, 0, DPI_VALUE_COUNT - 1)];
}

bool setDisplayHDRByName(const wchar_t* displayName, bool enableAdvancedColor) {
	LUID adapterId;
	uint32_t targetId;

	if (!findDisplayIds(displayName, adapterId, targetId)) {
		return false;
	}

	return setDisplayHDR(adapterId, targetId, enableAdvancedColor);
}

// Fold build: the layout of the PC's own displays from before a virtual display
// was added, so it can be put back when the virtual display goes away while the
// app keeps running (trackpad mode). Windows normally switches back to the layout
// it remembers for the remaining displays, but not always (a display left off, or
// another display made primary), which breaks multi-monitor setups.
namespace {
	struct display_layout_t {
		std::vector<DISPLAYCONFIG_PATH_INFO> paths;
		std::vector<DISPLAYCONFIG_MODE_INFO> modes;
	};

	std::mutex layoutMutex;
	bool hasSavedLayout = false;
	display_layout_t savedLayout;

	// The SudoVDA adapter (all virtual displays are on it), and when we last removed one
	bool knowsVirtualAdapter = false;
	LUID virtualAdapter {};
	bool removedVirtualDisplay = false;
	ULONGLONG lastRemovalTick = 0;

	bool queryDisplayLayout(display_layout_t &layout) {
		for (int attempt = 0; attempt < 3; attempt++) {
			UINT32 pathCount = 0;
			UINT32 modeCount = 0;
			if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS) {
				return false;
			}
			if (pathCount == 0) {
				// No display is on
				layout.paths.clear();
				layout.modes.clear();
				return true;
			}
			std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
			std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
			LONG result = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount, modes.data(), nullptr);
			if (result == ERROR_INSUFFICIENT_BUFFER) {
				// The layout changed in between, ask again
				continue;
			}
			if (result != ERROR_SUCCESS) {
				return false;
			}
			paths.resize(pathCount);
			modes.resize(modeCount);
			layout.paths = std::move(paths);
			layout.modes = std::move(modes);
			return true;
		}
		return false;
	}

	bool sameAdapter(const LUID &a, const LUID &b) {
		return a.LowPart == b.LowPart && a.HighPart == b.HighPart;
	}

	// Where on the desktop a path's display sits, and its size
	const DISPLAYCONFIG_SOURCE_MODE* sourceModeOf(const display_layout_t &layout, const DISPLAYCONFIG_PATH_INFO &path) {
		for (const auto &mode : layout.modes) {
			if (
				mode.infoType == DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE &&
				sameAdapter(mode.adapterId, path.sourceInfo.adapterId) &&
				mode.id == path.sourceInfo.id
			) {
				return &mode.sourceMode;
			}
		}
		return nullptr;
	}

	std::wstring sourceNameOf(const DISPLAYCONFIG_PATH_INFO &path) {
		DISPLAYCONFIG_SOURCE_DEVICE_NAME sourceName = {};
		sourceName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
		sourceName.header.size = sizeof(sourceName);
		sourceName.header.adapterId = path.sourceInfo.adapterId;
		sourceName.header.id = path.sourceInfo.id;
		if (DisplayConfigGetDeviceInfo(&sourceName.header) != ERROR_SUCCESS) {
			return std::wstring();
		}
		return std::wstring(sourceName.viewGdiDeviceName);
	}

	bool layoutHasDisplay(const display_layout_t &layout, const wchar_t* displayName) {
		for (const auto &path : layout.paths) {
			if (sourceNameOf(path) == displayName) {
				return true;
			}
		}
		return false;
	}

	bool layoutUsesAdapter(const display_layout_t &layout, const LUID &adapter) {
		for (const auto &path : layout.paths) {
			if (sameAdapter(path.targetInfo.adapterId, adapter) || sameAdapter(path.sourceInfo.adapterId, adapter)) {
				return true;
			}
		}
		return false;
	}

	// The same displays are on, at the same place and size on the desktop
	bool sameLayout(const display_layout_t &a, const display_layout_t &b) {
		if (a.paths.size() != b.paths.size()) {
			return false;
		}
		for (const auto &path : a.paths) {
			const DISPLAYCONFIG_PATH_INFO* match = nullptr;
			for (const auto &other : b.paths) {
				if (sameAdapter(other.targetInfo.adapterId, path.targetInfo.adapterId) && other.targetInfo.id == path.targetInfo.id) {
					match = &other;
					break;
				}
			}
			if (match == nullptr) {
				return false;
			}
			const DISPLAYCONFIG_SOURCE_MODE* mode = sourceModeOf(a, path);
			const DISPLAYCONFIG_SOURCE_MODE* otherMode = sourceModeOf(b, *match);
			if (mode == nullptr || otherMode == nullptr) {
				if (mode != otherMode) {
					return false;
				}
				continue;
			}
			if (
				mode->position.x != otherMode->position.x ||
				mode->position.y != otherMode->position.y ||
				mode->width != otherMode->width ||
				mode->height != otherMode->height
			) {
				return false;
			}
		}
		return true;
	}

	// Poll the layout until a display is gone (stillThere returns false) and the
	// layout has stayed the same for a moment, or until it matches `target`.
	// Returns false if the display was still there when time ran out.
	template<class F>
	bool waitForLayout(display_layout_t &layout, F stillThere, const display_layout_t* target, ULONGLONG timeoutMs) {
		const ULONGLONG start = GetTickCount64();
		display_layout_t current;
		display_layout_t previous;
		bool havePrevious = false;
		bool gone = false;
		ULONGLONG stableSince = 0;
		while (GetTickCount64() - start < timeoutMs) {
			Sleep(150);
			if (!queryDisplayLayout(current)) {
				havePrevious = false;
				continue;
			}
			if (stillThere(current)) {
				gone = false;
				havePrevious = false;
				continue;
			}
			gone = true;
			layout = current;
			if (target != nullptr && sameLayout(current, *target)) {
				return true;
			}
			if (havePrevious && sameLayout(current, previous)) {
				if (GetTickCount64() - stableSince >= 600) {
					return true;
				}
			} else {
				previous = current;
				havePrevious = true;
				stableSince = GetTickCount64();
			}
		}
		return gone;
	}

	LONG applyLayout(display_layout_t layout) {
		const UINT32 flags = SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_SAVE_TO_DATABASE;
		LONG result = SetDisplayConfig((UINT32) layout.paths.size(), layout.paths.data(), (UINT32) layout.modes.size(), layout.modes.data(), flags);
		if (result != ERROR_SUCCESS) {
			printf("[SUDOVDA] Restoring the display layout returned %ld, trying again with adjustments allowed\n", result);
			result = SetDisplayConfig((UINT32) layout.paths.size(), layout.paths.data(), (UINT32) layout.modes.size(), layout.modes.data(), flags | SDC_ALLOW_CHANGES);
		}
		return result;
	}
}

void closeVDisplayDevice() {
	if (SUDOVDA_DRIVER_HANDLE == INVALID_HANDLE_VALUE) {
		return;
	}

	CloseHandle(SUDOVDA_DRIVER_HANDLE);

	SUDOVDA_DRIVER_HANDLE = INVALID_HANDLE_VALUE;
}

DRIVER_STATUS openVDisplayDevice() {
	uint32_t retryInterval = 20;
	while (true) {
		SUDOVDA_DRIVER_HANDLE = OpenDevice(&SUVDA_INTERFACE_GUID);
		if (SUDOVDA_DRIVER_HANDLE == INVALID_HANDLE_VALUE) {
			if (retryInterval > 320) {
				printf("[SUDOVDA] Open device failed!\n");
				return DRIVER_STATUS::FAILED;
			}
			retryInterval *= 2;
			Sleep(retryInterval);
			continue;
		}

		break;
	}

	if (!CheckProtocolCompatible(SUDOVDA_DRIVER_HANDLE)) {
		printf("[SUDOVDA] SUDOVDA protocol not compatible with driver!\n");
		closeVDisplayDevice();
		return DRIVER_STATUS::VERSION_INCOMPATIBLE;
	}

	return DRIVER_STATUS::OK;
}

bool startPingThread(std::function<void()> failCb) {
	if (SUDOVDA_DRIVER_HANDLE == INVALID_HANDLE_VALUE) {
		return false;
	}

	VIRTUAL_DISPLAY_GET_WATCHDOG_OUT watchdogOut;
	if (GetWatchdogTimeout(SUDOVDA_DRIVER_HANDLE, watchdogOut)) {
		printf("[SUDOVDA] Watchdog: Timeout %d, Countdown %d\n", watchdogOut.Timeout, watchdogOut.Countdown);
	} else {
		printf("[SUDOVDA] Watchdog fetch failed!\n");
		return false;
	}

	if (watchdogOut.Timeout) {
		auto sleepInterval = watchdogOut.Timeout * 1000 / 3;
		std::thread ping_thread([sleepInterval, failCb = std::move(failCb)]{
			uint8_t fail_count = 0;
			for (;;) {
				if (!sleepInterval) return;
				if (!PingDriver(SUDOVDA_DRIVER_HANDLE)) {
					fail_count += 1;
					if (fail_count > 3) {
						failCb();
						return;
					}
				};
				Sleep(sleepInterval);
			}
		});

		ping_thread.detach();
	}

	return true;
}

bool setRenderAdapterByName(const std::wstring& adapterName) {
	if (SUDOVDA_DRIVER_HANDLE == INVALID_HANDLE_VALUE) {
		return false;
	}

	Microsoft::WRL::ComPtr<IDXGIFactory1> factory;
	if (!SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
		return false;
	}

	Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
	DXGI_ADAPTER_DESC desc;
	int i = 0;
	while (SUCCEEDED(factory->EnumAdapters(i, &adapter))) {
		i += 1;

		if (!SUCCEEDED(adapter->GetDesc(&desc))) {
			continue;
		}

		if (std::wstring_view(desc.Description) != adapterName) {
			continue;
		}

		if (SetRenderAdapter(SUDOVDA_DRIVER_HANDLE, desc.AdapterLuid)) {
			return true;
		}
	}

	return false;
}

std::wstring createVirtualDisplay(
	const char* s_client_uid,
	const char* s_client_name,
	uint32_t width,
	uint32_t height,
	uint32_t fps,
	const GUID& guid
) {
	if (SUDOVDA_DRIVER_HANDLE == INVALID_HANDLE_VALUE) {
		return std::wstring();
	}

	VIRTUAL_DISPLAY_ADD_OUT output;
	if (!AddVirtualDisplay(SUDOVDA_DRIVER_HANDLE, width, height, fps, guid, s_client_name, s_client_uid, output)) {
		printf("[SUDOVDA] Failed to add virtual display.\n");
		return std::wstring();
	}

	{
		std::lock_guard<std::mutex> lock(layoutMutex);
		virtualAdapter = output.AdapterLuid;
		knowsVirtualAdapter = true;
	}

	uint32_t retryInterval = 20;
	wchar_t deviceName[CCHDEVICENAME]{};
	bool extended = false;
	while (!GetAddedDisplayName(output, deviceName)) {
		Sleep(retryInterval);
		if (retryInterval > 320) {
			if (extended) {
				printf("[SUDOVDA] Cannot get name for newly added virtual display!\n");
				return std::wstring();
			}
			// Fold build: Windows can attach the display but leave it switched off,
			// when the topology it remembers for this set of displays (for example
			// one saved while "deactivate other displays" was in effect) doesn't
			// include it. Extend the desktop onto every display and look again.
			printf("[SUDOVDA] Virtual display not active yet, extending the desktop onto it\n");
			LONG result = SetDisplayConfig(0, nullptr, 0, nullptr, SDC_TOPOLOGY_EXTEND | SDC_APPLY);
			printf("[SUDOVDA] SetDisplayConfig(EXTEND) returned %ld\n", result);
			extended = true;
			retryInterval = 40;
		}
		retryInterval *= 2;
	}

	wprintf(L"[SUDOVDA] Virtual display added successfully: %ls\n", deviceName);
	printf("[SUDOVDA] Configuration: W: %d, H: %d, FPS: %d\n", width, height, fps);

	return std::wstring(deviceName);
}

bool removeVirtualDisplay(const GUID& guid) {
	if (SUDOVDA_DRIVER_HANDLE == INVALID_HANDLE_VALUE) {
		return false;
	}

	if (RemoveVirtualDisplay(SUDOVDA_DRIVER_HANDLE, guid)) {
		printf("[SUDOVDA] Virtual display removed successfully.\n");
		std::lock_guard<std::mutex> lock(layoutMutex);
		removedVirtualDisplay = true;
		lastRemovalTick = GetTickCount64();
		return true;
	} else {
		return false;
	}
}

bool saveDisplayLayout() {
	display_layout_t layout;
	if (!queryDisplayLayout(layout)) {
		printf("[SUDOVDA] Could not read the display layout\n");
		clearSavedDisplayLayout();
		return false;
	}

	bool justRemoved = false;
	LUID adapter {};
	{
		std::lock_guard<std::mutex> lock(layoutMutex);
		justRemoved = knowsVirtualAdapter && removedVirtualDisplay && GetTickCount64() - lastRemovalTick < 5000;
		adapter = virtualAdapter;
	}

	if (justRemoved && layoutUsesAdapter(layout, adapter)) {
		// A virtual display removed a moment ago (the previous app) is still on, and the
		// other displays may still be arranged around it. Let Windows finish first.
		printf("[SUDOVDA] Waiting for the previous virtual display to go away\n");
		if (!waitForLayout(layout, [&adapter](const display_layout_t &current) { return layoutUsesAdapter(current, adapter); }, nullptr, 3000)) {
			printf("[SUDOVDA] Previous virtual display still on, not saving the display layout\n");
			clearSavedDisplayLayout();
			return false;
		}
	}

	std::lock_guard<std::mutex> lock(layoutMutex);
	savedLayout = std::move(layout);
	hasSavedLayout = true;
	printf("[SUDOVDA] Saved the display layout (%u displays on)\n", (unsigned) savedLayout.paths.size());
	return true;
}

int savedDisplayLayoutSize() {
	std::lock_guard<std::mutex> lock(layoutMutex);
	return hasSavedLayout ? (int) savedLayout.paths.size() : -1;
}

void clearSavedDisplayLayout() {
	std::lock_guard<std::mutex> lock(layoutMutex);
	hasSavedLayout = false;
	savedLayout = display_layout_t {};
}

bool hasOtherActiveDisplay(const wchar_t* displayName) {
	display_layout_t layout;
	if (!queryDisplayLayout(layout)) {
		return false;
	}
	for (const auto &path : layout.paths) {
		std::wstring name = sourceNameOf(path);
		if (!name.empty() && name != displayName) {
			return true;
		}
	}
	return false;
}

bool restoreDisplayLayout(const wchar_t* removedDisplayName) {
	display_layout_t saved;
	LUID adapter {};
	bool knowsAdapter = false;
	{
		std::lock_guard<std::mutex> lock(layoutMutex);
		if (!hasSavedLayout || savedLayout.paths.empty()) {
			return false;
		}
		saved = savedLayout;
		adapter = virtualAdapter;
		knowsAdapter = knowsVirtualAdapter;
	}

	if (knowsAdapter && layoutUsesAdapter(saved, adapter)) {
		// Saved while another virtual display was on: putting it back would fail
		printf("[SUDOVDA] Saved display layout includes a virtual display, not restoring it\n");
		return false;
	}

	// Windows rearranges the remaining displays by itself once the removed one is gone.
	// Wait for that to finish, then step in only if the result isn't what was there before.
	display_layout_t current;
	auto removedStillOn = [removedDisplayName](const display_layout_t &layout) {
		return removedDisplayName != nullptr && removedDisplayName[0] != L'\0' && layoutHasDisplay(layout, removedDisplayName);
	};
	if (!waitForLayout(current, removedStillOn, &saved, 4000)) {
		printf("[SUDOVDA] Virtual display still on, not restoring the display layout\n");
		return false;
	}
	if (sameLayout(current, saved)) {
		printf("[SUDOVDA] Display layout is back to how it was before the virtual display\n");
		return true;
	}

	printf("[SUDOVDA] Putting back the display layout from before the virtual display (%u displays)\n", (unsigned) saved.paths.size());
	LONG result = applyLayout(saved);
	if (result != ERROR_SUCCESS) {
		printf("[SUDOVDA] Restoring the display layout failed: %ld\n", result);
		return false;
	}

	// Give the layout a moment to take effect before the displays are used
	for (int i = 0; i < 10; i++) {
		Sleep(150);
		if (queryDisplayLayout(current) && sameLayout(current, saved)) {
			printf("[SUDOVDA] Display layout restored\n");
			return true;
		}
	}
	printf("[SUDOVDA] Display layout applied, but Windows reports a different one\n");
	return false;
}

// START ISOLATED DISPLAY METHODS
// Shows the coordinates/height/width for the displays in the vector structure
std::string printAllDisplays(std::vector< struct positionwidthheight*> displays) {
	int iIndex;
	std::string sOutput;

	for (iIndex = 0; iIndex < displays.size(); iIndex++)
	{
		sOutput += "Index: ";
		sOutput += std::to_string(iIndex);
		sOutput += ", X : ";
		sOutput += std::to_string(displays[iIndex]->position.x);
		sOutput += ", Y : ";
		sOutput += std::to_string(displays[iIndex]->position.y);
		sOutput += ", width : ";
		sOutput += std::to_string(displays[iIndex]->width);
		sOutput += ", height : ";
		sOutput += std::to_string(displays[iIndex]->height);
		sOutput += "\n";

	}
	return sOutput;
}

// Helper method for the rearrangeVirtualDisplayForLowerRight() method to move the unknown unconnected display to be connected to the
// second display which is assumed to be already connected
//
// It will return the move that the unknown display would need to perform
std::vector < struct coordinates > moveToBeConnected(std::vector < struct coordinates > unknown, std::vector< struct coordinates> connected) {
	// Figure out if the boxes are connected
	// Assume that there are 4 points
	int iIndex, iIndex2;

	std::vector< struct coordinatesdifferences > differences;

	std::vector< struct coordinatesdifferences > vertical;
	std::vector< struct coordinatesdifferences > horizontal;

	std::vector < struct coordinates >moveResult;

	std::vector < struct coordinates > unknown2;

	struct coordinatesdifferences sTemp1;
	struct coordinates sNoMove;

	sNoMove.x = 0;
	sNoMove.y = 0;

	struct coordinates sDoMove;
	sDoMove.x = 0;
	sDoMove.y = 0;

	bool bCornerConnect = false;
	bool bVerticalConnect = false;
	bool bHorizontalConnect = false;

	int iCountLess;
	int iCountGreater;

	// Subtract all of the points
	for (iIndex = 0; iIndex < connected.size(); iIndex += 1) {
		for (iIndex2 = 0; iIndex2 < unknown.size(); iIndex2 += 1) {
			sTemp1.left.x = connected[iIndex].x;
			sTemp1.left.y = connected[iIndex].y;
			sTemp1.right.x = unknown[iIndex2].x;
			sTemp1.right.y = unknown[iIndex2].y;

			sTemp1.Difference.x = sTemp1.left.x - sTemp1.right.x;
			sTemp1.Difference.y = sTemp1.left.y - sTemp1.right.y;

			sTemp1.AbsDifference.x = abs(sTemp1.Difference.x);
			sTemp1.AbsDifference.y = abs(sTemp1.Difference.y);

			differences.push_back(sTemp1);
		}
	}

	for (iIndex = 0; iIndex < differences.size(); iIndex += 1) {

		// See if they are any corner connects
		sTemp1 = differences[iIndex];
		if (sTemp1.AbsDifference.x <= 1 && sTemp1.AbsDifference.y <= 1) {
			bCornerConnect = true;
			break;
		}

		// See if there are any vertical connects
		if (sTemp1.AbsDifference.x <= 1) {
			vertical.push_back(sTemp1);
		}

		// See if there are any horizontal connects
		if (sTemp1.AbsDifference.y <= 1) {
			horizontal.push_back(sTemp1);
		}
	}

	// Check the vertical connects
	iCountLess = 0;
	iCountGreater = 0;
	for (iIndex = 0; iIndex < vertical.size(); iIndex += 1) {
		if (vertical[iIndex].left.y <= vertical[iIndex].right.y) {
			iCountLess += 1;
		}
		if (vertical[iIndex].left.y >= vertical[iIndex].right.y) {
			iCountGreater += 1;
		}
	}

	// Check the sum off all of the counts
	if (((iCountLess > 0) && (iCountGreater == 0)) ||
		((iCountGreater > 0) && (iCountLess == 0)) ||
		(iCountLess == 0 && iCountGreater == 0)) {
		// Boxes are on the same vertical but above or below each other
		bVerticalConnect = false;
	} else {
		bVerticalConnect = true;
	}

	// Check the horizontal connects
	iCountLess = 0;
	iCountGreater = 0;
	for (iIndex = 0; iIndex < horizontal.size(); iIndex += 1) {
		if (horizontal[iIndex].left.x <= horizontal[iIndex].right.x) {
			iCountLess += 1;
		}
		if (horizontal[iIndex].left.x >= horizontal[iIndex].right.x) {
			iCountGreater += 1;
		}
	}
	// Check the sum off all of the counts
	if (((iCountLess > 0) && (iCountGreater == 0)) ||
		((iCountGreater > 0) && (iCountLess == 0)) ||
		(iCountLess == 0 && iCountGreater == 0)) {
		// Boxes are on the same horizontal but to the left or right of each other
		bHorizontalConnect = false;
	} else {
		bHorizontalConnect = true;
	}

	// End the logic if there is no move required
	if (bHorizontalConnect == true ||
		bVerticalConnect == true ||
		bCornerConnect == true) {
		moveResult.push_back(sNoMove);
		return moveResult;
	}

	// Otherwise, show the move required
	int iShortestX = INT_MAX;
	int iShortestXIndex = -1;

	// Try the horizontal (x) move first
	for (iIndex = 0; iIndex < differences.size(); iIndex += 1) {
		if (differences[iIndex].AbsDifference.x < iShortestX) {
			iShortestXIndex = iIndex;
			iShortestX = differences[iIndex].AbsDifference.x;
		}
	}

	if (iShortestX <= 1) {
		// X move is not required
	} else {
		// This is the X to move
		sDoMove.x = differences[iShortestXIndex].Difference.x;

		// Perform the x move on the left so that we can check the y
		unknown2 = unknown;
		for (iIndex = 0; iIndex < unknown2.size(); iIndex += 1) {
			unknown2[iIndex].x += sDoMove.x;
		}

		// Call oneself recursively only once so that we can see if there is Y to do.
		std::vector < struct coordinates >moveResult2;
		moveResult2 = moveToBeConnected(unknown2, connected);

		// Format the answer for a return
		sDoMove.y = moveResult2[0].y;

		moveResult.push_back(sDoMove);
		return moveResult;
	}

	// Figure out the y move required
	// Otherwise, show the move required
	int iShortestY = INT_MAX;
	int iShortestYIndex = -1;

	// Try the horizontal (x) move first
	for (iIndex = 0; iIndex < differences.size(); iIndex += 1) {
		if (differences[iIndex].AbsDifference.y < iShortestY) {
			iShortestYIndex = iIndex;
			iShortestY = differences[iIndex].AbsDifference.y;
		}
	}

	if (iShortestY <= 1) {
		// Y move is not required
	} else {
		// This is the Y to move
		sDoMove.y = differences[iShortestYIndex].Difference.y;
		moveResult.push_back(sDoMove);
		return moveResult;
	}
	moveResult.push_back(sNoMove);
	return moveResult;
}

// Main method to rearrange the displays to have one isolated display in the lower right and
// move the other displays as necessary especially if there are holes
std::vector< struct positionwidthheight*>rearrangeVirtualDisplayForLowerRight(std::vector< struct positionwidthheight*> displays) {

	// Make a temporary connected List based on the current Displays
	// Here connected means that the displays are "touching" by either the
	// vertical axis or a horizontal axis or a corner.
	int count = displays.size();
	std::vector< int > vConnected(count, 0);

	// Need the index of the virtual display to put into the lower right corner as primary
	int changeIndex = 0;

	// Find the Maxx and Maxy for the current displays
	int imaxx = INT_MIN;
	int imaxy = INT_MIN;
	int imaxindex = -1;

	int itempx;
	int itempy;
	int itempvalid = 0;

	// Figure out the maxx and maxy, and the index for that rectangle
	for (int index = 0; index < count; index++) {
		itempx = displays[index]->position.x + displays[index]->width;
		itempy = displays[index]->position.y + displays[index]->height;
		itempvalid = 1;
		if (changeIndex == index) {
			itempvalid = 0;
		}
		if (itempvalid > 0) {
			if (imaxx < itempx) {
				imaxx = itempx;
				imaxy = itempy;
				imaxindex = index;
			} else if (imaxx == itempx) {
				if (imaxy < itempy) {
					imaxy = itempy;
					imaxindex = index;
				}
			}
		}
	}


	// Adjust all of the other windows based on the offset for the display that will be 0,0 in the lower right corner.
	if (imaxindex > -1) {
		// Adjusting other displays based on the offset for the display that will be 0,0 in the lower right corner
		for (int index = 0; index < count; index++) {
			itempvalid = 1;
			if (changeIndex == index) {
				itempvalid = 0;
			}
			if (itempvalid > 0) {
				displays[index]->position.x -= imaxx;
				displays[index]->position.y -= imaxy;
			}
		}
	}

	// Get the location, width and height of the window that is moving
	// Make sure the correct display is set to 0,0.
	for (int index = 0; index < count; index++) {
			if (index == changeIndex) {
				displays[index]->position.x = 0;
				displays[index]->position.y = 0;
				vConnected[index] = 1;
			}
	}

	bool bAddedConnected;
	int connectedboxx, connectedboxy, connectedboxwidth, connectedboxheight;
	int secondboxx, secondboxy, secondboxwidth, secondboxheight, secondboxindex;

	bool bFirstTime = true;
	int xmin;
	int ymin;
	int minindexconnected;
	int minindexnonconnected;

	std::vector< struct coordinates> connectedboxpoints;
	std::vector< struct coordinates> secondboxpoints;
	struct coordinates sTempCoordinates;

	// MAIN LOOP to rearrange displays to be connected to each other.
	// This is either corner to corner or vertical side or horizontal side
	do {
		xmin = INT_MAX;
		ymin = INT_MAX;
		minindexconnected = -1;
		minindexnonconnected = -1;

		do {
			bAddedConnected = false;

			for (int index = 0; index < count; index++) {
				if (vConnected[index] == 1) {
					// Skip the virtual window if this is not the first time because we do not want an displays connected to it
					if (bFirstTime == false && index == changeIndex) {
						continue;
					}

					connectedboxx = displays[index]->position.x;
					connectedboxy = displays[index]->position.y;
					connectedboxwidth = displays[index]->width;
					connectedboxheight = displays[index]->height;

					connectedboxpoints.clear();

					sTempCoordinates.x = connectedboxx;
					sTempCoordinates.y = connectedboxy;
					connectedboxpoints.push_back(sTempCoordinates);

					sTempCoordinates.x = connectedboxx + connectedboxwidth;
					sTempCoordinates.y = connectedboxy;
					connectedboxpoints.push_back(sTempCoordinates);

					sTempCoordinates.x = connectedboxx;
					sTempCoordinates.y = connectedboxy + connectedboxheight;
					connectedboxpoints.push_back(sTempCoordinates);

					sTempCoordinates.x = connectedboxx + connectedboxwidth;
					sTempCoordinates.y = connectedboxy + connectedboxheight;
					connectedboxpoints.push_back(sTempCoordinates);

					// Go through all other boxes and see if there is a connected box to this one
					for (int index2 = 0; index2 < count; index2++) {
						if (index2 == index || vConnected[index2] == 1 || index2 == changeIndex) {
							// Skip oneself and the skip boxes already connected and skip over changeIndex
							continue;
						}
						secondboxx = displays[index2]->position.x;
						secondboxy = displays[index2]->position.y;
						secondboxwidth = displays[index2]->width;
						secondboxheight = displays[index2]->height;
						secondboxindex = index2;

						secondboxpoints.clear();

						sTempCoordinates.x = secondboxx;
						sTempCoordinates.y = secondboxy;
						secondboxpoints.push_back(sTempCoordinates);

						sTempCoordinates.x = secondboxx + secondboxwidth;
						sTempCoordinates.y = secondboxy;
						secondboxpoints.push_back(sTempCoordinates);

						sTempCoordinates.x = secondboxx;
						sTempCoordinates.y = secondboxy + secondboxheight;
						secondboxpoints.push_back(sTempCoordinates);

						sTempCoordinates.x = secondboxx + secondboxwidth;
						sTempCoordinates.y = secondboxy + secondboxheight;
						secondboxpoints.push_back(sTempCoordinates);

						// What would it take to MOVE the display to be connected to another connected display
						// The result of this may not be used as there may be a closer display when we go through the list
						std::vector < struct coordinates > sToMove = moveToBeConnected(secondboxpoints, connectedboxpoints);

						// No movement necessary
						if (sToMove[0].x == 0 && sToMove[0].y == 0) {
							vConnected[secondboxindex] = 1;

							// NEWLY ADDED
							bFirstTime = false;

							bAddedConnected = true;
							xmin = INT_MAX;
							ymin = INT_MAX;

							// Need to restart the whole loop sequence to not connect more than one at the same time.
							break;
						} else {
							if (index != changeIndex) {
								// Want to see if this display would be the closest one to move via the x coordinates
								if (abs(sToMove[0].x) < xmin) {
									xmin = abs(sToMove[0].x);
									ymin = abs(sToMove[0].y);
									minindexconnected = index;
									minindexnonconnected = index2;
								}
							}
						}
					}
				}

				// Need to restart the whole loop sequence to not connect more than one at the same time.
				if (bAddedConnected == true) {
					break;
				}
			}
		} while (bAddedConnected == true);

		// We are finish adding the connected box during the initial pass throguh
		// We should also have the minimal display to move
		bFirstTime = false;

		if (xmin != INT_MAX || ymin != INT_MAX) {
			connectedboxx = displays[minindexconnected]->position.x;
			connectedboxy = displays[minindexconnected]->position.y;
			connectedboxwidth = displays[minindexconnected]->width;
			connectedboxheight = displays[minindexconnected]->height;

			connectedboxpoints.clear();

			sTempCoordinates.x = connectedboxx;
			sTempCoordinates.y = connectedboxy;
			connectedboxpoints.push_back(sTempCoordinates);

			sTempCoordinates.x = connectedboxx + connectedboxwidth;
			sTempCoordinates.y = connectedboxy;
			connectedboxpoints.push_back(sTempCoordinates);

			sTempCoordinates.x = connectedboxx;
			sTempCoordinates.y = connectedboxy + connectedboxheight;
			connectedboxpoints.push_back(sTempCoordinates);

			sTempCoordinates.x = connectedboxx + connectedboxwidth;
			sTempCoordinates.y = connectedboxy + connectedboxheight;
			connectedboxpoints.push_back(sTempCoordinates);



			secondboxx = displays[minindexnonconnected]->position.x;
			secondboxy = displays[minindexnonconnected]->position.y;
			secondboxwidth = displays[minindexnonconnected]->width;
			secondboxheight = displays[minindexnonconnected]->height;
			secondboxindex = minindexnonconnected;

			secondboxpoints.clear();

			sTempCoordinates.x = secondboxx;
			sTempCoordinates.y = secondboxy;
			secondboxpoints.push_back(sTempCoordinates);

			sTempCoordinates.x = secondboxx + secondboxwidth;
			sTempCoordinates.y = secondboxy;
			secondboxpoints.push_back(sTempCoordinates);

			sTempCoordinates.x = secondboxx;
			sTempCoordinates.y = secondboxy + secondboxheight;
			secondboxpoints.push_back(sTempCoordinates);

			sTempCoordinates.x = secondboxx + secondboxwidth;
			sTempCoordinates.y = secondboxy + secondboxheight;
			secondboxpoints.push_back(sTempCoordinates);

			// Perform the actual move
			std::vector < struct coordinates > sToMove = moveToBeConnected(secondboxpoints, connectedboxpoints);

			// Apply the move to the array of displays
			displays[minindexnonconnected]->position.x += sToMove[0].x;
			displays[minindexnonconnected]->position.y += sToMove[0].y;
		}
	} while (xmin != INT_MAX);

	return displays;
}

// Utility function to match the DeviceString to the Display Names
// Typical DeviceStrings are the driver names
//
// Example: matchDisplay(L"SudoMaker Virtual Display Adapter")
// Result: L"\\\\.\\Display2"

std::vector <std::wstring> matchDisplay(std::wstring sMatch) {
	DISPLAY_DEVICEW displayDevice;
	displayDevice.cb = sizeof(DISPLAY_DEVICE);

	std::wstring matchDeviceName;

	std::vector <std::wstring>vMatches;

	int deviceIndex = 0;
	while (EnumDisplayDevicesW(NULL, deviceIndex, &displayDevice, 0)) {
		if (std::wstring(displayDevice.DeviceString) == sMatch &&
			displayDevice.StateFlags > 0) {
			matchDeviceName = displayDevice.DeviceName;
			vMatches.push_back(matchDeviceName);
		}
		deviceIndex++;
	}
	return vMatches;
}

// END ISOLATED DISPLAY METHODS
}