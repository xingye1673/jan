#include <windows.h>
extern "C" __declspec(dllexport) int BuildSmokeTest() { return 42; }
BOOL WINAPI DllMain(HINSTANCE, DWORD, LPVOID) { return TRUE; }
