#include <stdlib.h>
#include <stdbool.h>
#include <locale.h>
#include "prodpolicy.h"

void hexdump(const uint8_t *p, size_t n, const char *ofs);
char *utf16le_to_utf8(const uint8_t *p, size_t bytes, size_t *out_len);
bool looks_like_utf16_name(const uint8_t *p, size_t bytes);
const char *type_name(uint16_t type);
void print_value(const uint8_t *data, size_t data_len, uint16_t type);
bool dump_record(const uint8_t *data, size_t data_len, size_t ofs, size_t *next_ofs);

int32_t wmain(void) {
    _wsetlocale(LC_CTYPE, L"");
    enable_ansi_escape();

    HKEY key = NULL;
    uint8_t *buf = NULL;
    DWORD ecode = ERROR_SUCCESS, type = 0, size = 0;

    _Check_status_(RegOpenKeyEx(HKEY_LOCAL_MACHINE, ProductOptions, 0, KEY_QUERY_VALUE, &key));
    _Check_status_(RegQueryValueEx(key, ProductPolicy, NULL, &type, NULL, &size));

    if (type != REG_BINARY || size < sizeof(PREFACE)) {
        ecode = ERROR_DATATYPE_MISMATCH;
        get_last_error(ecode);
        goto cleanup;
    }

    buf = (uint8_t *)malloc(size);
    if (!buf) {
        ecode = ERROR_OUTOFMEMORY;
        get_last_error(ecode);
        goto cleanup;
    }

    _Check_status_(RegQueryValueEx(key, ProductPolicy, NULL, NULL, buf, &size));

    log("=== ProductPolicy ===");
    log("  Key   : HKLM\\%ws", ProductOptions);
    log("  Value : %ws", ProductPolicy);
    log("  Size  : %u bytes (0x%08X)\n", size, size);

    const PREFACE *p = (const PREFACE *)buf;
    log("=== Global Header (0x00..0x13, 20 bytes) ===");
    log("  TotalSize = 0x%08X (%u)", p->TotalSize, p->TotalSize);
    log("  DataSize  = 0x%08X (%u)", p->DataSize, p->DataSize);
    log("  EndMarker = 0x%08X (%u)", p->EndMarker, p->EndMarker);
    log("  Reserved  = 0x%08X", p->Reserved);
    log("  Version   = %u\n", p->Version);

    uint64_t expected = (uint64_t)sizeof(PREFACE) + p->DataSize + p->EndMarker;
    log("  integrity : %zu + %u + %u = %llu vs TotalSize=%u => %s\n",
        sizeof(PREFACE), p->DataSize, p->EndMarker, expected, p->TotalSize,
        (expected == p->TotalSize) ? "OK" : "MISMATCH"
    );

    log("=== Records (start as 0x14) ===");

    size_t ofs = sizeof(PREFACE);
    size_t recEnd = ofs + p->DataSize;
    if (recEnd > size) recEnd = size;

    int32_t idx = 0, errors = 0;
    while (ofs + sizeof(ENTRY) <= recEnd) {
        size_t next = 0;
        if (dump_record(buf, size, ofs, &next)) {
            ofs = next;
            idx++;
        } else {
            log("[0x%08llX] *** PARSE ERROR ***", ofs);
            hexdump(buf + ofs, 64, X3);
            errors++;
            break;
        }
    }

    log("\033[36m%s\033[0m", SEPARATOR);
    log("Total records  : %d", idx);
    log("Errors occured : %d\n", errors);

    if (ofs + p->EndMarker <= size) {
        log("=== End Marker @ 0x%08zX", ofs);
        if (p->EndMarker >= 4)
            log("  Value  : 0x%02X (\033[36m%02X %02X %02X %02X\033[0m)",
                buf[ofs], buf[ofs], buf[ofs + 1], buf[ofs + 2], buf[ofs + 3]
            );
        else
            log("  Value  : 0x%02X", buf[ofs]);
    }

cleanup:
    if (buf) free(buf);
    if (key) _Ok_(RegCloseKey(key));

    return ecode;
}

void hexdump(const uint8_t *p, size_t n, const char *ofs) {
    for (size_t i = 0; i < n; i += 16) {
        add("%s\033[36;1m%08zX\033[0m  ", ofs, i);
        size_t k = (n - i < 16) ? n - i : 16;
        for (size_t j = 0; j < 16; j++) {
            if (j < k)
                add("\033[36m%02X\033[0m ", p[i + j]);
            else
                add(X3);
            
            if (j == 7) add(X);
        }
        add(" |");
        for (size_t j = 0; j < k; j++) {
            uint8_t c = p[i + j];
            add("\033[1;97m%c\033[0m", (c >= 0x20 && c < 0x7F) ? c : '.');
        }
        add("|\n");
    }
}

char *utf16le_to_utf8(const uint8_t *p, size_t bytes, size_t *out_len) {
    if (!p || bytes == 0 || (bytes % 2) != 0)
        return NULL;
    
    size_t n = bytes / 2;
    char *out = malloc(n * 4 + 1);
    if (!out)
        return NULL;
    
    size_t j = 0;
    for (size_t i = 0; i < n; i++) {
        uint16_t wc = (uint16_t)(p[2 * i] | (p[2 * i + 1] << 8));
        if (wc == 0) break;

        if (wc < 0x80) {
            out[j++] = (char)wc;
        } else if (wc < 0x800) {
            out[j++] = (char)(0xC0 | (wc >> 6));
            out[j++] = (char)(0x80 | (wc & 0x3F));
        } else if (wc >= 0xD800 && wc <= 0xDFFF) {
            out[j++] = '?';
        } else {
            out[j++] = (char)(0xE0 | (wc >> 12));
            out[j++] = (char)(0x80 | ((wc >> 6) & 0x3F));
            out[j++] = (char)(0x80 | (wc & 0x3F));
        }
    }
    out[j] = '\0';
    if (out_len) *out_len = j;

    return out;
}

bool looks_like_utf16_name(const uint8_t *p, size_t bytes) {
    if (bytes < 2 || (bytes % 2)) return false;

    size_t n = bytes / 2, printable = 0;
    for (size_t i = 0; i < n; i++) {
        uint16_t wc = (uint16_t)(p[2 * i] | (p[2 * i + 1] << 8));
        if (wc == 0) return printable > 0;

        if ((wc >= 0x20 && wc < 0x7F) || wc == '\t' || wc == '\r' || wc == '\n') {
            printable++;
            continue;
        }

        return false;
    }

    return printable > 0;
}

const char *type_name(uint16_t type) {
    switch (type) {
        case 0:  return "REG_NONE";
        case 1:  return "REG_SZ";
        case 2:  return "REG_EXPAND_SZ";
        case 3:  return "REG_BINARY";
        case 4:  return "REG_DWORD";
        case 5:  return "REG_DWORD_BIG_ENDIAN";
        case 6:  return "REG_LINK";
        case 7:  return "REG_MULTI_SZ";
        case 8:  return "REG_RESOURCE_LIST";
        case 9:  return "REG_FULL_RESOURCE_DESCRIPTOR";
        case 10: return "REG_RESOURCE_REQUIREMENTS_LIST";
        case 11: return "REG_QWORD";
        default: return "REG_UNKNOWN";
    }
}

void print_value(const uint8_t *data, size_t data_len, uint16_t type) {
    switch (type) {
        case REG_SZ:
            if (looks_like_utf16_name(data, data_len)) {
                char *s = utf16le_to_utf8(data, data_len, NULL);
                log("  Value  = \"%s\" (REG_SZ)", s ? s : "?");
                free(s);
            } else {
                log("  Value  = <binary %zu bytes, REG_SZ>", data_len);
                hexdump(data, data_len, X6);
            }
            return;
        case REG_BINARY:
            log("  Value  = <binary %zu bytes, REG_BINARY>", data_len);
            hexdump(data, data_len, X6);
            return;
        case REG_DWORD:
            if (data_len == 4) {
                uint32_t d;
                memcpy(&d, data, 4);
                log("  Value  = %u (0x%08X) (REG_DWORD)", d, d);
            } else {
                log("  Value  = <unexpected %zu bytes, REG_DWORD>", data_len);
                hexdump(data, data_len, X6);
            }
            return;
        case REG_MULTI_SZ:
            log("  Value  = <multi-sz, %zu bytes>:", data_len);
            {
                size_t n = data_len / 2;
                int32_t strnum = 0;
                for (size_t i = 0; i < n;) {
                    uint16_t wc = (uint16_t)(data[2 * i] | (data[2 * i + 1] << 8));
                    if (wc == 0) {
                        i++;
                        continue;
                    }

                    size_t start = i;
                    while (i < n) {
                        wc = (uint16_t)(data[2 * i] | (data[2 * i + 1] << 8));
                        if (wc == 0) break;
                        i++;
                    }

                    char *s = utf16le_to_utf8(data + 2 * start, (i - start) * 2, NULL);
                    log("%s[%d \"%s\"]", X6, strnum++, s ? s : "?");
                    free(s);
                    i++;
                }
                if (strnum == 0) log("%s<empty", X6);
            }
            return;
        case REG_QWORD:
            if (data_len == 8) {
                uint64_t q;
                memcpy(&q, data, 8);
                log("  Value  = %llu (0x%016llX) (REG_QWORD)", q, q);
            } else {
                log("  Value  = <unexpected %zu bytes, REG_QWORD>", data_len);
                hexdump(data, data_len, X6);
            }
            return;
        default:
            log("  Value  = %s, %zu bytes", type_name(type), data_len);
            hexdump(data, data_len, X6);
            return;
    }
}

bool dump_record(const uint8_t *data, size_t data_len, size_t ofs, size_t *next_ofs) {
    if (ofs > data_len || data_len - ofs < sizeof(ENTRY))
        return false;

    const ENTRY *e = (const ENTRY *)(data + ofs);
    if (e->Size < sizeof(ENTRY) || (e->Size % 4) != 0 || e->Size > data_len - ofs)
        return false;
    if (e->Name == 0 || (e->Name % 2) != 0) return false;
    if (e->Data > e->Size - sizeof(ENTRY))  return false;

    size_t gap      = (size_t)e->Size - sizeof(ENTRY) - e->Name - e->Data;
    size_t name_ofs = ofs + sizeof(ENTRY);
    size_t data_ofs = name_ofs + e->Name;

    if (name_ofs + e->Name > data_len)                    return false;
    if (!looks_like_utf16_name(data + name_ofs, e->Name)) return false;

    log("\033[36m%s\033[0m", SEPARATOR);
    log("[0x%08llX] Size=%u  Name=%u  Type=%u (%s)  Data=%u  Flags=0x%08X  Reserved=0x%08X",
        ofs, e->Size, e->Name, e->Type, type_name(e->Type), e->Data, e->Flags, e->Reserved
    );
    log("  Gap    = %zu bytes", gap);

    char *name = utf16le_to_utf8(data + name_ofs, e->Name, NULL);
    log("  Name   = \"\033[1;97m%s\033[0m\"", name ? name : "?");
    free(name);

    print_value(data + data_ofs, e->Data, e->Type);

    *next_ofs = ofs + e->Size;
    return true;
}