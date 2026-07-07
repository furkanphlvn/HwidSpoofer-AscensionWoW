#define _CRT_SECURE_NO_WARNINGS  // En baþta ekle
#include <windows.h>
#include <iostream>
#include <string>
#include <cstring>

bool InjectDLL(HANDLE hProcess, const wchar_t* dllPath) {
    SIZE_T pathLen = (wcslen(dllPath) + 1) * sizeof(wchar_t);

    LPVOID remoteMem = VirtualAllocEx(hProcess, NULL, pathLen,
        MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);

    if (!remoteMem) {
        std::cerr << "VirtualAllocEx failed: " << GetLastError() << "\n";
        return false;
    }

    if (!WriteProcessMemory(hProcess, remoteMem, dllPath, pathLen, NULL)) {
        std::cerr << "WriteProcessMemory failed: " << GetLastError() << "\n";
        VirtualFreeEx(hProcess, remoteMem, 0, MEM_RELEASE);
        return false;
    }

    HMODULE hKernel32 = GetModuleHandleW(L"kernel32.dll");
    if (!hKernel32) {
        VirtualFreeEx(hProcess, remoteMem, 0, MEM_RELEASE);
        return false;
    }

    LPVOID loadLibraryAddr = (LPVOID)GetProcAddress(hKernel32, "LoadLibraryW");
    if (!loadLibraryAddr) {
        VirtualFreeEx(hProcess, remoteMem, 0, MEM_RELEASE);
        return false;
    }

    HANDLE hThread = CreateRemoteThread(hProcess, NULL, 0,
        (LPTHREAD_START_ROUTINE)loadLibraryAddr, remoteMem, 0, NULL);

    if (!hThread) {
        std::cerr << "CreateRemoteThread failed: " << GetLastError() << "\n";
        VirtualFreeEx(hProcess, remoteMem, 0, MEM_RELEASE);
        return false;
    }

    WaitForSingleObject(hThread, INFINITE);
    VirtualFreeEx(hProcess, remoteMem, 0, MEM_RELEASE);
    CloseHandle(hThread);

    return true;
}

// Injector'un bulunduðu dizini al
std::wstring GetInjectorDirectory() {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(NULL, path, MAX_PATH);

    wchar_t* lastSlash = wcsrchr(path, L'\\');
    if (lastSlash) {
        *lastSlash = L'\0';
    }

    return std::wstring(path);
}

int wmain(int argc, wchar_t* argv[]) {
    std::wstring injectorDir = GetInjectorDirectory();
    std::wstring dllPath = injectorDir + L"\\dxsupport.dll";
    std::wstring ascensionPath = injectorDir + L"\\Ascension.exe";

    if (GetFileAttributesW(dllPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        std::wcerr << L"DLL not found: " << dllPath << L"\n";
        return 1;
    }

    if (GetFileAttributesW(ascensionPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        std::wcerr << L"Ascension.exe not found: " << ascensionPath << L"\n";
        return 1;
    }

    // wcscpy_s kullan
    size_t cmdLen = ascensionPath.length() + 20; // " -console" için yer
    wchar_t* cmdLineBuffer = new wchar_t[cmdLen];

    // Güvenli kopyalama
    wcscpy_s(cmdLineBuffer, cmdLen, L"\"");
    wcscat_s(cmdLineBuffer, cmdLen, ascensionPath.c_str());
    wcscat_s(cmdLineBuffer, cmdLen, L"\" -console");

    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi = { 0 };

    if (!CreateProcessW(ascensionPath.c_str(), cmdLineBuffer,
        NULL, NULL, FALSE,
        CREATE_SUSPENDED,
        NULL, NULL, &si, &pi)) {
        std::cerr << "CreateProcess failed: " << GetLastError() << "\n";
        delete[] cmdLineBuffer;
        return 1;
    }

    delete[] cmdLineBuffer;

    std::wcout << L"Process created, PID: " << pi.dwProcessId << L"\n";

    if (!InjectDLL(pi.hProcess, dllPath.c_str())) {
        TerminateProcess(pi.hProcess, 1);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return 1;
    }

    std::cout << "DLL injected successfully\n";

    ResumeThread(pi.hThread);

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    return 0;
}