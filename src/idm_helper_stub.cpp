// idm_helper_stub.cpp - benign replacement for IDM's proprietary IDMGrHlp.exe.
//
// IDM launches its separate helper to present counterfeit/licence warnings.
// Patching only IDMan.exe leaves that helper intact, so a delayed warning can
// still appear. This tiny native windowless executable intentionally does
// nothing and exits successfully. Build:
//   cl /nologo /std:c++20 /O2 /MT /EHsc /DUNICODE /D_UNICODE /W3 /utf-8 /Brepro ^
//      src\idm_helper_stub.cpp /Fe:dist\IDMGrHlp.stub.exe /link /SUBSYSTEM:WINDOWS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    return 0;
}
