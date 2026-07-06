#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <winioctl.h>
#include <ntddstor.h>
#include <string>
#include <cstring>
#include <ctime>
#include "MinHook.h"

// ==================== GERÇEKÇI SPOOF VERILER ====================

// Random GUID üretici
std::wstring GenerateRandomGuid() {
    srand((unsigned)time(NULL) ^ GetCurrentProcessId());
    wchar_t guid[40];

    // swprintf_s kullan veya format düzelt
    unsigned long part1 = (unsigned long)(rand() * (unsigned long long)rand());
    unsigned short part2 = (unsigned short)(rand() % 0xFFFF);
    unsigned short part3 = (unsigned short)((rand() % 0x0FFF) + 0x4000);
    unsigned short part4 = (unsigned short)((rand() % 0x3FFF) + 0x8000);
    unsigned long long part5 = ((unsigned long long)rand() * rand() * rand()) % 0xFFFFFFFFFFFFULL;

    swprintf_s(guid, L"%08lX-%04hX-%04hX-%04hX-%012llX",
        part1, part2, part3, part4, part5);

    return std::wstring(guid);
}

// Gerçekçi PC isimleri
const wchar_t* g_pcNames[] = {
    L"DESKTOP-PC42", L"DESKTOP-WIN11", L"DESKTOP-HOME",
    L"DESKTOP-GAMING", L"DESKTOP-WORK", L"PC-DESKTOP01",
    L"DESKTOP-USER", L"DESKTOP-NEW", L"DESKTOP-2024",
    L"DESKTOP-MAIN", L"DESKTOP-FAST", L"DESKTOP-PRO"
};

// Gerçekçi GPU ID'leri (NVIDIA)
const wchar_t* g_gpuIds[] = {
    L"PCI\\VEN_10DE&DEV_1F91&SUBSYS_37521462&REV_A1",  // GTX 1650
    L"PCI\\VEN_10DE&DEV_2187&SUBSYS_139D10DE&REV_A1",  // GTX 1660 Super
    L"PCI\\VEN_10DE&DEV_1E84&SUBSYS_37521462&REV_A1",  // RTX 2070
    L"PCI\\VEN_10DE&DEV_2204&SUBSYS_38921462&REV_A1",  // RTX 3070
    L"PCI\\VEN_10DE&DEV_2486&SUBSYS_407D1458&REV_A1",  // RTX 3060 Ti
    L"PCI\\VEN_10DE&DEV_2503&SUBSYS_00000000&REV_A1",  // RTX 3060
    L"PCI\\VEN_10DE&DEV_2782&SUBSYS_00000000&REV_A1",  // RTX 4070
    L"PCI\\VEN_10DE&DEV_2684&SUBSYS_00000000&REV_A1",  // RTX 4090
    // AMD GPU'ler
    L"PCI\\VEN_1002&DEV_73DF&SUBSYS_00000000&REV_C1",  // RX 6700 XT
    L"PCI\\VEN_1002&DEV_73FF&SUBSYS_00000000&REV_C1",  // RX 6600
    L"PCI\\VEN_1002&DEV_744C&SUBSYS_00000000&REV_00"   // RX 7900 XTX
};

// Gerçekçi disk serial formatları
const char* g_diskSerials[] = {
    "S3F0NX0KA12345",      // Samsung
    "WD-WCAV12345678",     // Western Digital
    "5VM12345",            // Seagate
    "KINGSTON123456",      // Kingston
    "CT5001234567890",     // Crucial
    "NVME1234567890ABC",   // Generic NVMe
    "SSD123456789",        // Generic SSD
    "HD1234567890"         // Generic HDD
};

// Seçilen değerler (global)
std::wstring g_spoofedMachineGuid;
const wchar_t* g_spoofedComputerName;
const wchar_t* g_spoofedGpuId;
char g_fakeDiskSerial[21];

void InitSpoofValues() {
    srand((unsigned)time(NULL) ^ GetCurrentProcessId());

    g_spoofedMachineGuid = GenerateRandomGuid();
    g_spoofedComputerName = g_pcNames[rand() % (sizeof(g_pcNames) / sizeof(g_pcNames[0]))];
    g_spoofedGpuId = g_gpuIds[rand() % (sizeof(g_gpuIds) / sizeof(g_gpuIds[0]))];

    const char* serial = g_diskSerials[rand() % (sizeof(g_diskSerials) / sizeof(g_diskSerials[0]))];
    strncpy(g_fakeDiskSerial, serial, 20);
    g_fakeDiskSerial[20] = '\0';
}

#ifndef _ATA_IDENTIFY_DEFINED
#define _ATA_IDENTIFY_DEFINED

#pragma pack(push, 1)
typedef struct _IDSECTOR {
    USHORT wGenConfig;
    USHORT wNumCyls;
    USHORT wReserved;
    USHORT wNumHeads;
    USHORT wBytesPerTrack;
    USHORT wBytesPerSector;
    USHORT wSectorsPerTrack;
    USHORT wVendorUnique[3];
    USHORT sSerialNumber[10];
} IDSECTOR;
#pragma pack(pop)

#endif

// ==================== HOOK PROTOTIPLER ====================

typedef LSTATUS(WINAPI* RegQueryValueExW_t)(HKEY, LPCWSTR, LPDWORD, LPDWORD, LPBYTE, LPDWORD);
typedef LSTATUS(WINAPI* RegQueryValueExA_t)(HKEY, LPCSTR, LPDWORD, LPDWORD, LPBYTE, LPDWORD);
typedef BOOL(WINAPI* DeviceIoControl_t)(HANDLE, DWORD, LPVOID, DWORD, LPVOID, DWORD, LPDWORD, LPOVERLAPPED);

RegQueryValueExW_t origRegQueryValueExW = nullptr;
RegQueryValueExA_t origRegQueryValueExA = nullptr;
DeviceIoControl_t origDeviceIoControl = nullptr;

// ==================== HELPER FONKSIYONLAR ====================

void StringToAtaSerial(USHORT* dest, const char* src) {
    char padded[21] = { 0 };
    size_t len = strlen(src);
    memcpy(padded, src, len < 20 ? len : 20);

    for (size_t i = len; i < 20; i++) {
        padded[i] = ' ';
    }

    for (int i = 0; i < 10; i++) {
        dest[i] = (padded[i * 2 + 1] << 8) | padded[i * 2];
    }
}

// ==================== HOOK IMPLEMENTASYONLARI ====================

LSTATUS WINAPI HookedRegQueryValueExW(
    HKEY hKey,
    LPCWSTR lpValueName,
    LPDWORD lpReserved,
    LPDWORD lpType,
    LPBYTE lpData,
    LPDWORD lpcbData
) {
    LSTATUS result = origRegQueryValueExW(hKey, lpValueName, lpReserved, lpType, lpData, lpcbData);

    if (result != ERROR_SUCCESS || !lpData || !lpcbData || !lpType)
        return result;

    if (lpValueName && _wcsicmp(lpValueName, L"MachineGuid") == 0) {
        if (*lpType == REG_SZ) {
            size_t len = g_spoofedMachineGuid.length();
            size_t bytes = (len + 1) * sizeof(wchar_t);

            if (*lpcbData >= bytes) {
                memcpy(lpData, g_spoofedMachineGuid.c_str(), bytes);
                *lpcbData = (DWORD)bytes;
            }
        }
    }

    if (lpValueName && _wcsicmp(lpValueName, L"ComputerName") == 0) {
        if (*lpType == REG_SZ) {
            size_t len = wcslen(g_spoofedComputerName);
            size_t bytes = (len + 1) * sizeof(wchar_t);

            if (*lpcbData >= bytes) {
                memcpy(lpData, g_spoofedComputerName, bytes);
                *lpcbData = (DWORD)bytes;
            }
        }
    }

    return result;
}

LSTATUS WINAPI HookedRegQueryValueExA(
    HKEY hKey,
    LPCSTR lpValueName,
    LPDWORD lpReserved,
    LPDWORD lpType,
    LPBYTE lpData,
    LPDWORD lpcbData
) {
    if (lpValueName && _stricmp(lpValueName, "MachineGuid") == 0) {
        if (lpData && lpcbData) {
            std::string ansiGuid(g_spoofedMachineGuid.begin(), g_spoofedMachineGuid.end());
            size_t len = ansiGuid.length();
            if (*lpcbData >= len + 1) {
                memcpy(lpData, ansiGuid.c_str(), len + 1);
                if (lpType) *lpType = REG_SZ;
                *lpcbData = (DWORD)(len + 1);
                return ERROR_SUCCESS;
            }
        }
    }

    return origRegQueryValueExA(hKey, lpValueName, lpReserved, lpType, lpData, lpcbData);
}

BOOL WINAPI HookedDeviceIoControl(
    HANDLE hDevice,
    DWORD dwIoControlCode,
    LPVOID lpInBuffer,
    DWORD nInBufferSize,
    LPVOID lpOutBuffer,
    DWORD nOutBufferSize,
    LPDWORD lpBytesReturned,
    LPOVERLAPPED lpOverlapped
) {
    BOOL result = origDeviceIoControl(hDevice, dwIoControlCode, lpInBuffer,
        nInBufferSize, lpOutBuffer, nOutBufferSize, lpBytesReturned, lpOverlapped);

    if (!result || !lpOutBuffer)
        return result;

    if (dwIoControlCode == SMART_RCV_DRIVE_DATA) {
        if (nOutBufferSize >= sizeof(IDSECTOR)) {
            IDSECTOR* pIdentify = (IDSECTOR*)lpOutBuffer;
            StringToAtaSerial(pIdentify->sSerialNumber, g_fakeDiskSerial);
        }
    }
    else if (dwIoControlCode == IOCTL_STORAGE_QUERY_PROPERTY) {
        if (nOutBufferSize >= sizeof(STORAGE_DEVICE_DESCRIPTOR)) {
            STORAGE_DEVICE_DESCRIPTOR* pDescriptor = (STORAGE_DEVICE_DESCRIPTOR*)lpOutBuffer;

            if (pDescriptor->SerialNumberOffset != 0 &&
                pDescriptor->SerialNumberOffset < nOutBufferSize) {

                char* pSerial = (char*)lpOutBuffer + pDescriptor->SerialNumberOffset;
                size_t maxLen = nOutBufferSize - pDescriptor->SerialNumberOffset;

                size_t copyLen = strlen(g_fakeDiskSerial);
                if (copyLen > maxLen - 1) copyLen = maxLen - 1;

                memcpy(pSerial, g_fakeDiskSerial, copyLen);
                pSerial[copyLen] = '\0';

                if (lpBytesReturned) {
                    *lpBytesReturned = (DWORD)(pDescriptor->SerialNumberOffset + copyLen + 1);
                }
            }
        }
    }

    return result;
}

// ==================== DLL MAIN ====================

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID lpReserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);

        // Spoof değerlerini başlat
        InitSpoofValues();

        if (MH_Initialize() != MH_OK) return FALSE;

        MH_CreateHook(&RegQueryValueExW, &HookedRegQueryValueExW, (LPVOID*)&origRegQueryValueExW);
        MH_CreateHook(&RegQueryValueExA, &HookedRegQueryValueExA, (LPVOID*)&origRegQueryValueExA);
        MH_CreateHook(&DeviceIoControl, &HookedDeviceIoControl, (LPVOID*)&origDeviceIoControl);

        MH_EnableHook(&RegQueryValueExW);
        MH_EnableHook(&RegQueryValueExA);
        MH_EnableHook(&DeviceIoControl);
    }
    else if (reason == DLL_PROCESS_DETACH) {
        MH_Uninitialize();
    }

    return TRUE;
}