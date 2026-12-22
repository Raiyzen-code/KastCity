#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace phone {
void init();
void tick();
void shutdown(bool processExiting = false);
void toggle();
bool isOpen();
bool isTyping();
bool isPointOverPhone(POINT screenPt);
bool available();
void onKeyboard(DWORD key, WORD repeats, BYTE scanCode, BOOL isExtended,
                BOOL isWithAlt, BOOL wasDownBefore, BOOL isUpNow);
}  // namespace phone
