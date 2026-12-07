#ifndef PRODPOLICY_H
#define PRODPOLICY_H

#ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
#endif

#ifndef UNICODE
    #define UNICODE
#endif

#ifndef _UNICODE
    #define _UNICODE
#endif

#include <stdio.h>
#include <stdint.h>
#include <windows.h>

#pragma comment (lib, "advapi32")

static const wchar_t * const ProductOptions =
    L"SYSTEM\\CurrentControlSet\\Control\\ProductOptions";

static const wchar_t * const ProductPolicy = L"ProductPolicy";

#define SEPARATOR "------------------------------------------------------------"
#define X   " "
#define X3  "   "
#define X6  "      "
#define EOL "\r\n"
#define len(x) (sizeof(x) / sizeof((x)[0]))
#define PRINTLN(stream, eol, fmt, ...) do { \
    fprintf(stream, fmt, ##__VA_ARGS__);    \
    fprintf(stream, eol ? EOL : "");        \
} while(0)
#define add(fmt, ...) PRINTLN(stdout, 0, fmt, ##__VA_ARGS__)
#define err(fmt, ...) PRINTLN(stderr, 1, "\033[1;91m" fmt "\033[0m", ##__VA_ARGS__)
#define log(fmt, ...) PRINTLN(stdout, 1, fmt, ##__VA_ARGS__)

#pragma pack(push, 1)
typedef struct _PREFACE {
    uint32_t TotalSize;
    uint32_t DataSize;
    uint32_t EndMarker;
    uint32_t Reserved;
    uint32_t Version;
} PREFACE;

typedef struct _ENTRY {
    uint16_t Size;
    uint16_t Name;
    uint16_t Type;
    uint16_t Data;
    uint32_t Flags;
    uint32_t Reserved;
} ENTRY;
#pragma pack(pop)

void enable_ansi_escape(void) {
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (out == INVALID_HANDLE_VALUE) return;

    DWORD mode = 0;
    if (!GetConsoleMode(out, &mode)) return;

    mode |= ENABLE_VIRTUAL_TERMINAL_PROCESSING;
    SetConsoleMode(out, mode);
}

void get_last_error(DWORD ecode) {
    LPWSTR msg = NULL;
    DWORD size = FormatMessage(
        FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS |
        FORMAT_MESSAGE_ALLOCATE_BUFFER, NULL, ecode, GetUserDefaultLangID(),
        (LPWSTR)&msg, 0, NULL
    );

    if (size) {
        err("%.*ws", (int32_t)(size - sizeof(wchar_t)), msg);
        if (LocalFree(msg) != NULL)
            err("[!] LocalFree fatal error.");
        
        return;
    }

    err("[!] Unknown error: %u", ecode);
}

#define CHECK(status, action) do { \
    DWORD _err_ = (status);        \
    if (_err_ !=ERROR_SUCCESS) {   \
        get_last_error(_err_);     \
        if (action) {              \
            ecode = _err_;         \
            goto cleanup;          \
        }                          \
    }                              \
} while(0)
#define _Check_status_(status) CHECK(status, 1)
#define _Ok_(status) CHECK(status, 0)

#endif