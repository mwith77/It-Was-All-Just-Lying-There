#define _CRT_RAND_S

#include <windows.h>
#include <bcrypt.h>
#include <climits>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#pragma comment(lib, "bcrypt.lib")

#undef near
#undef far

#define TLOU_PLUGIN
#include "tlou_plugin_sdk.h"

#ifdef _MSC_VER
#define LYING_GUARD_TRY    __try
#define LYING_GUARD_EXCEPT __except (EXCEPTION_EXECUTE_HANDLER)
#else
#define LYING_GUARD_TRY    if (1)
#define LYING_GUARD_EXCEPT else
#endif

static const char* const modBaseName = "it_was_all_just_lying_there";


static char global_logPath[MAX_PATH];
static char global_iniPath[MAX_PATH];

#define LYING_LOG_MOST_BYTES (1024u * 1024u)
#define LYING_LOG_LINE_MOST  4096

static SRWLOCK global_logLock = SRWLOCK_INIT;

static void writeLog(const char* fmt, ...) {
    if (!global_logPath[0]) return;
    char line[LYING_LOG_LINE_MOST];
    SYSTEMTIME now;
    GetLocalTime(&now);
    int used = sprintf_s(line, "%04u-%02u-%02u %02u:%02u:%02u.%03u  ",
                         now.wYear, now.wMonth, now.wDay, now.wHour,
                         now.wMinute, now.wSecond, now.wMilliseconds);
    if (used < 0) return;
    va_list ap;
    va_start(ap, fmt);
    const int text = _vsnprintf_s(line + used, sizeof(line) - used - 1,
                                  _TRUNCATE, fmt, ap);
    va_end(ap);
    used = text < 0 ? (int)strlen(line) : used + text;
    line[used++] = '\n';

    AcquireSRWLockExclusive(&global_logLock);
    char* out = (char*)malloc(LYING_LOG_MOST_BYTES);
    if (out) {
        memcpy(out, line, (size_t)used);
        size_t total = (size_t)used;
        const HANDLE old = CreateFileA(global_logPath, GENERIC_READ,
                                       FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                       FILE_ATTRIBUTE_NORMAL, nullptr);
        if (old != INVALID_HANDLE_VALUE) {
            DWORD got = 0;
            const DWORD room = (DWORD)(LYING_LOG_MOST_BYTES - total);
            if (ReadFile(old, out + total, room, &got, nullptr)) {
                LARGE_INTEGER size;
                if (GetFileSizeEx(old, &size) && size.QuadPart > (LONGLONG)got)
                    while (got > 0 && out[total + got - 1] != '\n') --got;
                total += got;
            }
            CloseHandle(old);
        }
        char fresh[MAX_PATH];
        if (sprintf_s(fresh, "%s.new", global_logPath) > 0) {
            const HANDLE file = CreateFileA(fresh, GENERIC_WRITE, 0, nullptr,
                                            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL,
                                            nullptr);
            if (file != INVALID_HANDLE_VALUE) {
                DWORD wrote = 0;
                const BOOL ok = WriteFile(file, out, (DWORD)total, &wrote, nullptr)
                             && wrote == (DWORD)total;
                CloseHandle(file);
                if (ok) MoveFileExA(fresh, global_logPath, MOVEFILE_REPLACE_EXISTING);
                else DeleteFileA(fresh);
            }
        }
        free(out);
    }
    ReleaseSRWLockExclusive(&global_logLock);
}

static int formatInto(char* out, size_t room, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    const int written = _vsnprintf_s(out, room, _TRUNCATE, fmt, ap);
    va_end(ap);
    if (written >= 0) return 1;
    out[0] = 0;
    return 0;
}


static int global_partTwo = 0;

static HRSRC findSettingsResource(HMODULE module, LPCSTR name, LPCSTR type) {
    if (global_partTwo && !IS_INTRESOURCE(name)
        && strcmp(name, "DEFAULT_SETTINGS") == 0)
        name = "PART_TWO_DEFAULT_SETTINGS";
    return FindResourceA(module, name, type);
}

#define FindResourceA findSettingsResource



extern "C" IMAGE_DOS_HEADER __ImageBase;

static const char utf8ByteOrderMark[] = "\xEF\xBB\xBF";

static const char missingSettingMark[] = "\x01missing\x01";

static const char* defaultSettingsText(HMODULE module, DWORD* length) {
    *length = 0;
    const HRSRC found = FindResourceA(module, "DEFAULT_SETTINGS",
                                      (LPCSTR)RT_RCDATA);
    const HGLOBAL loaded = found ? LoadResource(module, found) : nullptr;
    const char* text = loaded ? (const char*)LockResource(loaded) : nullptr;
    if (!text) return nullptr;
    DWORD size = SizeofResource(module, found);
    if (size >= 3 && memcmp(text, utf8ByteOrderMark, 3) == 0) {
        text += 3;
        size -= 3;
    }
    if (!size) return nullptr;
    *length = size;
    return text;
}

static int settingIsPresent(const char* path, const char* section,
                            const char* key) {
    char held[sizeof(missingSettingMark) + 1];
    SetLastError(0);
    GetPrivateProfileStringA(section, key, missingSettingMark, held,
                             (DWORD)sizeof(held), path);
    const DWORD error = GetLastError();
    if (strcmp(held, missingSettingMark) != 0) return 1;
    if (error == ERROR_FILE_NOT_FOUND) return 0;
    SetLastError(error);
    return -1;
}

struct DefaultSetting {
    char section[256];
    char key[256];
    char value[512];
};

static int copyTrimmed(char* out, size_t room, const char* first,
                       const char* last) {
    while (first < last && (*first == ' ' || *first == '\t')) ++first;
    while (last > first && (last[-1] == ' ' || last[-1] == '\t')) --last;
    out[0] = 0;
    if ((size_t)(last - first) >= room) return 0;
    memcpy(out, first, (size_t)(last - first));
    out[last - first] = 0;
    return 1;
}

static int nextDefaultSetting(const char** at, const char* end,
                              DefaultSetting* setting) {
    while (*at < end) {
        const char* first = *at;
        const char* last = first;
        while (last < end && *last != '\r' && *last != '\n') ++last;
        *at = last;
        while (*at < end && (**at == '\r' || **at == '\n')) ++*at;

        while (first < last && (*first == ' ' || *first == '\t')) ++first;
        if (first == last || *first == ';') continue;
        if (*first == '[') {
            const char* close = (const char*)memchr(first, ']',
                                                    (size_t)(last - first));
            if (!close
                || !copyTrimmed(setting->section, sizeof(setting->section),
                                first + 1, close))
                setting->section[0] = 0;
            continue;
        }
        const char* equals = (const char*)memchr(first, '=',
                                                 (size_t)(last - first));
        if (!setting->section[0] || !equals
            || !copyTrimmed(setting->key, sizeof(setting->key), first, equals)
            || !setting->key[0]
            || !copyTrimmed(setting->value, sizeof(setting->value), equals + 1,
                            last))
            continue;
        return 1;
    }
    return 0;
}

#define LYING_SETTINGS_FILE_MOST_BYTES (10u * 1024u * 1024u)

static const int lineBlank = 0;
static const int lineComment = 1;
static const int lineHeader = 2;
static const int lineKey = 3;
static const int lineOther = 4;

struct SettingsLine {
    int kind;
    const char* name;
    size_t nameLength;
    const char* next;
};

static int plainSettingsText(const char* text, size_t length) {
    for (size_t at = 0; at < length; ++at) {
        const unsigned char each = (unsigned char)text[at];
        if ((each >= 0x20 && each <= 0x7E) || each == '\t' || each == '\n')
            continue;
        if (each == '\r' && at + 1 < length && text[at + 1] == '\n') continue;
        return 0;
    }
    return 1;
}

static int nextSettingsLine(const char** at, const char* end,
                            SettingsLine* line) {
    if (*at >= end) return 0;
    const char* first = *at;
    const char* last = (const char*)memchr(first, '\n', (size_t)(end - first));
    line->next = last ? last + 1 : end;
    *at = line->next;
    if (!last) last = end;
    else if (last > first && last[-1] == '\r') --last;
    while (first < last && (*first == ' ' || *first == '\t')) ++first;
    line->name = first;
    line->nameLength = 0;
    if (first == last) {
        line->kind = lineBlank;
        return 1;
    }
    if (*first == ';') {
        line->kind = lineComment;
        return 1;
    }
    const char* nameEnd = last;
    if (*first == '[') {
        line->kind = lineHeader;
        ++first;
        const char* close = (const char*)memchr(first, ']',
                                                (size_t)(last - first));
        if (close) nameEnd = close;
        while (first < nameEnd && (*first == ' ' || *first == '\t')) ++first;
    } else {
        const char* equals = (const char*)memchr(first, '=',
                                                 (size_t)(last - first));
        if (!equals) {
            line->kind = lineOther;
            return 1;
        }
        line->kind = lineKey;
        nameEnd = equals;
    }
    while (nameEnd > first && (nameEnd[-1] == ' ' || nameEnd[-1] == '\t'))
        --nameEnd;
    line->name = first;
    line->nameLength = (size_t)(nameEnd - first);
    return 1;
}

static int sameSettingsName(const char* name, size_t length,
                            const char* text) {
    for (size_t at = 0; at < length; ++at) {
        char fromName = name[at];
        char fromText = text[at];
        if (!fromText) return 0;
        if (fromName >= 'a' && fromName <= 'z')
            fromName = (char)(fromName - 'a' + 'A');
        if (fromText >= 'a' && fromText <= 'z')
            fromText = (char)(fromText - 'a' + 'A');
        if (fromName != fromText) return 0;
    }
    return text[length] == 0;
}

static int findSettingsSection(const char* text, const char* end,
                               const char* name, const char** first,
                               const char** sectionEnd) {
    int found = 0;
    SettingsLine line;
    for (const char* at = text; at < end;) {
        const char* const lineAt = at;
        nextSettingsLine(&at, end, &line);
        if (line.kind != lineHeader) continue;
        if (found) {
            *sectionEnd = lineAt;
            return 1;
        }
        if (sameSettingsName(line.name, line.nameLength, name)) {
            found = 1;
            *first = line.next;
        }
    }
    if (found) *sectionEnd = end;
    return found;
}

static int sectionHoldsKey(const char* first, const char* sectionEnd,
                           const char* key) {
    SettingsLine line;
    while (nextSettingsLine(&first, sectionEnd, &line))
        if (line.kind == lineKey
            && sameSettingsName(line.name, line.nameLength, key))
            return 1;
    return 0;
}

static const char* settingsInsertPlace(const char* first,
                                       const char* sectionEnd,
                                       const char* end) {
    const char* place = first;
    int lastBlank = 0;
    SettingsLine line;
    for (const char* at = first; nextSettingsLine(&at, sectionEnd, &line);) {
        lastBlank = line.kind == lineBlank;
        if (line.kind == lineKey) place = line.next;
    }
    return sectionEnd == end && lastBlank ? end : place;
}

struct PooledSetting {
    const char* section;
    const char* key;
    const char* value;
    size_t sectionLength;
    size_t keyLength;
    size_t valueLength;
};

static const char* poolText(char** pool, const char* text, size_t length) {
    char* const copy = *pool;
    memcpy(copy, text, length);
    copy[length] = 0;
    *pool += length + 1;
    return copy;
}

static int poolDefaultSettings(const char* text, DWORD length,
                               PooledSetting** settings, size_t* count) {
    *settings = nullptr;
    *count = 0;
    size_t found = 0, bytes = 0;
    const char* at = text;
    DefaultSetting setting = {};
    while (nextDefaultSetting(&at, text + length, &setting)) {
        ++found;
        bytes += strlen(setting.section) + strlen(setting.key)
               + strlen(setting.value) + 3;
    }
    if (!found) return 1;
    PooledSetting* const pooled =
        (PooledSetting*)malloc(found * sizeof(PooledSetting) + bytes);
    if (!pooled) return 0;
    char* pool = (char*)(pooled + found);
    at = text;
    setting.section[0] = 0;
    for (size_t index = 0; index < found; ++index) {
        nextDefaultSetting(&at, text + length, &setting);
        PooledSetting* const each = pooled + index;
        each->sectionLength = strlen(setting.section);
        each->keyLength = strlen(setting.key);
        each->valueLength = strlen(setting.value);
        each->section = poolText(&pool, setting.section, each->sectionLength);
        each->key = poolText(&pool, setting.key, each->keyLength);
        each->value = poolText(&pool, setting.value, each->valueLength);
    }
    *settings = pooled;
    *count = found;
    return 1;
}

static int completeSettingsText(const char* file, size_t fileLength,
                                PooledSetting* settings, size_t count,
                                char** completed, size_t* completedLength) {
    *completed = nullptr;
    *completedLength = 0;
    const char* const fileEnd = file + fileLength;
    size_t missing = 0, adding = 0;
    const char* lookedUp = nullptr;
    int found = 0;
    const char* first = nullptr;
    const char* sectionEnd = nullptr;
    for (size_t index = 0; index < count; ++index) {
        const PooledSetting setting = settings[index];
        if (!lookedUp || strcmp(lookedUp, setting.section) != 0) {
            lookedUp = setting.section;
            found = findSettingsSection(file, fileEnd, setting.section, &first,
                                        &sectionEnd);
        }
        int present = found && sectionHoldsKey(first, sectionEnd, setting.key);
        for (size_t earlier = 0; earlier < missing && !present; ++earlier)
            present = settings[earlier].keyLength == setting.keyLength
                   && sameSettingsName(settings[earlier].key,
                                       settings[earlier].keyLength, setting.key)
                   && sameSettingsName(settings[earlier].section,
                                       settings[earlier].sectionLength,
                                       setting.section);
        if (present) continue;
        adding += setting.keyLength + setting.valueLength + 3;
        if (!missing
            || !sameSettingsName(settings[missing - 1].section,
                                 settings[missing - 1].sectionLength,
                                 setting.section))
            adding += setting.sectionLength + 4;
        settings[missing++] = setting;
    }
    if (!missing) return 1;

    size_t used = fileLength;
    while (used && (file[used - 1] == ' ' || file[used - 1] == '\t')) --used;
    if (!used) return 0;
    char* const text = (char*)malloc(used + 2 + adding);
    if (!text) return 0;
    memcpy(text, file, used);
    if (text[used - 1] != '\n') {
        text[used++] = '\r';
        text[used++] = '\n';
    }
    for (size_t run = 0; run < missing;) {
        const PooledSetting& head = settings[run];
        size_t runEnd = run + 1;
        size_t bytes = head.keyLength + head.valueLength + 3;
        while (runEnd < missing
               && sameSettingsName(settings[runEnd].section,
                                   settings[runEnd].sectionLength,
                                   head.section)) {
            bytes += settings[runEnd].keyLength + settings[runEnd].valueLength
                   + 3;
            ++runEnd;
        }
        char* place = text + used;
        const char* runFirst = nullptr;
        const char* runSectionEnd = nullptr;
        const int known = findSettingsSection(text, text + used, head.section,
                                              &runFirst, &runSectionEnd);
        if (known)
            place = text + (settingsInsertPlace(runFirst, runSectionEnd,
                                                text + used) - text);
        else
            bytes += head.sectionLength + 4;
        memmove(place + bytes, place, (size_t)(text + used - place));
        char* out = place;
        if (!known) {
            *out++ = '[';
            memcpy(out, head.section, head.sectionLength);
            out += head.sectionLength;
            *out++ = ']';
            *out++ = '\r';
            *out++ = '\n';
        }
        for (size_t index = run; index < runEnd; ++index) {
            memcpy(out, settings[index].key, settings[index].keyLength);
            out += settings[index].keyLength;
            *out++ = '=';
            memcpy(out, settings[index].value, settings[index].valueLength);
            out += settings[index].valueLength;
            *out++ = '\r';
            *out++ = '\n';
        }
        used += bytes;
        run = runEnd;
    }
    *completed = text;
    *completedLength = used;
    return 1;
}

static char* readSettingsFile(const char* path,
                              BY_HANDLE_FILE_INFORMATION* asRead,
                              DWORD* length) {
    *length = 0;
    const HANDLE file = CreateFileA(path, GENERIC_READ,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE
                                        | FILE_SHARE_DELETE,
                                    nullptr, OPEN_EXISTING,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return nullptr;
    char* text = nullptr;
    OVERLAPPED whole = {};
    if (LockFileEx(file, 0, 0, MAXDWORD, MAXDWORD, &whole)) {
        DWORD got = 0;
        if (GetFileInformationByHandle(file, asRead) && !asRead->nFileSizeHigh
            && asRead->nFileSizeLow <= LYING_SETTINGS_FILE_MOST_BYTES) {
            text = (char*)malloc(asRead->nFileSizeLow ? asRead->nFileSizeLow
                                                      : 1);
            if (text
                && (!ReadFile(file, text, asRead->nFileSizeLow, &got, nullptr)
                    || got != asRead->nFileSizeLow)) {
                free(text);
                text = nullptr;
            }
        }
        UnlockFileEx(file, 0, MAXDWORD, MAXDWORD, &whole);
        *length = text ? got : 0;
    }
    CloseHandle(file);
    return text;
}

static int replaceSettingsFile(const char* path, const char* text,
                               size_t length,
                               const BY_HANDLE_FILE_INFORMATION* asRead,
                               DWORD* error) {
    *error = ERROR_SUCCESS;
    char newPath[MAX_PATH];
    if (_snprintf_s(newPath, sizeof(newPath), _TRUNCATE, "%s.new", path) < 0) {
        *error = ERROR_FILENAME_EXCED_RANGE;
        return 0;
    }
    int made = 0;
    const HANDLE out = CreateFileA(newPath, GENERIC_WRITE, 0, nullptr,
                                   CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL,
                                   nullptr);
    if (out == INVALID_HANDLE_VALUE) {
        *error = GetLastError();
    } else {
        made = 1;
        DWORD wrote = 0;
        if (!WriteFile(out, text, (DWORD)length, &wrote, nullptr))
            *error = GetLastError();
        else if (wrote != (DWORD)length) *error = ERROR_WRITE_FAULT;
        else if (!FlushFileBuffers(out)) *error = GetLastError();
        if (!CloseHandle(out) && *error == ERROR_SUCCESS)
            *error = GetLastError();
    }
    if (*error == ERROR_SUCCESS) {
        WIN32_FILE_ATTRIBUTE_DATA now;
        if (!GetFileAttributesExA(path, GetFileExInfoStandard, &now))
            *error = GetLastError();
        else if (CompareFileTime(&now.ftLastWriteTime, &asRead->ftLastWriteTime)
                 || now.nFileSizeHigh != asRead->nFileSizeHigh
                 || now.nFileSizeLow != asRead->nFileSizeLow) {
            DeleteFileA(newPath);
            return 0;
        }
    }
    for (int tries = 0; *error == ERROR_SUCCESS; ++tries) {
        if (MoveFileExA(newPath, path,
                        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            return 1;
        *error = GetLastError();
        if (tries >= 2 || (*error != ERROR_SHARING_VIOLATION
                           && *error != ERROR_ACCESS_DENIED))
            break;
        *error = ERROR_SUCCESS;
        Sleep(100);
    }
    if (made) DeleteFileA(newPath);
    return 0;
}

static int addMissingSettingsAtOnce(const char* path, const char* text,
                                    DWORD length) {
    BY_HANDLE_FILE_INFORMATION asRead = {};
    DWORD fileLength = 0;
    char* const file = readSettingsFile(path, &asRead, &fileLength);
    if (!file) return 0;
    int done = 0;
    PooledSetting* settings = nullptr;
    size_t count = 0;
    char* completed = nullptr;
    size_t completedLength = 0;
    DWORD error = ERROR_SUCCESS;
    if (plainSettingsText(file, fileLength)
        && poolDefaultSettings(text, length, &settings, &count)
        && completeSettingsText(file, fileLength, settings, count, &completed,
                                &completedLength))
        done = !completed
            || replaceSettingsFile(path, completed, completedLength, &asRead,
                                   &error);
    free(completed);
    free(settings);
    free(file);
    return done;
}

static void addMissingSettings(const char* path, const char* text,
                               DWORD length) {
    if (addMissingSettingsAtOnce(path, text, length)) return;
    const char* at = text;
    DefaultSetting setting = {};
    while (nextDefaultSetting(&at, text + length, &setting)) {
        const int present = settingIsPresent(path, setting.section,
                                             setting.key);
        if (present > 0) continue;
        if (present < 0) {
            const DWORD error = GetLastError();
            writeLog("SETTINGS %s could not be read (Windows error %lu), so "
                     "[%s] %s and the settings after it were not looked up, "
                     "and those it lacks take their default values", path,
                     error, setting.section, setting.key);
            return;
        }
        if (!WritePrivateProfileStringA(setting.section, setting.key,
                                        setting.value, path)) {
            const DWORD error = GetLastError();
            writeLog("SETTINGS [%s] %s could not be added to %s (Windows error "
                     "%lu), so it and the settings after it that the file "
                     "lacks take their default values", setting.section,
                     setting.key, path, error);
            return;
        }
    }
}

static void writeDefaultSettings(HMODULE module, const char* path) {
    if (!path || !path[0]) return;
    DWORD length = 0;
    const char* const text = defaultSettingsText(module, &length);
    if (!text) {
        writeLog("SETTINGS the default settings are not built into this DLL, "
                 "so none were written to %s", path);
        return;
    }

    int empty = 0;
    const HANDLE file = CreateFileA(path, GENERIC_READ,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE
                                        | FILE_SHARE_DELETE,
                                    nullptr, OPEN_EXISTING,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        if (error != ERROR_FILE_NOT_FOUND) {
            writeLog("SETTINGS %s could not be read (Windows error %lu), so "
                     "no settings were added to it, and those it lacks take "
                     "their default values", path, error);
            return;
        }
    } else {
        OVERLAPPED whole = {};
        LARGE_INTEGER size = {};
        char first[3] = {};
        DWORD got = 0;
        const BOOL locked = LockFileEx(file, 0, 0, MAXDWORD, MAXDWORD, &whole);
        const BOOL looked = locked && GetFileSizeEx(file, &size)
                            && ReadFile(file, first, (DWORD)sizeof(first),
                                        &got, nullptr);
        const DWORD error = looked ? ERROR_SUCCESS : GetLastError();
        if (locked) UnlockFileEx(file, 0, MAXDWORD, MAXDWORD, &whole);
        CloseHandle(file);
        if (!looked) {
            writeLog("SETTINGS %s could not be read (Windows error %lu), so "
                     "no settings were added to it, and those it lacks take "
                     "their default values", path, error);
            return;
        }
        if (size.QuadPart > 0) {
            if (got == sizeof(first)
                && memcmp(first, utf8ByteOrderMark, sizeof(first)) == 0)
                writeLog("SETTINGS %s starts with a UTF-8 byte-order mark, "
                         "which Windows reads as part of its first line, so no "
                         "settings were added to it", path);
            else
                addMissingSettings(path, text, length);
            return;
        }
        empty = 1;
    }

    char newPath[MAX_PATH];
    if (_snprintf_s(newPath, sizeof(newPath), _TRUNCATE, "%s.new", path) < 0) {
        writeLog("SETTINGS %s is too long a path to write the default "
                 "settings beside it", path);
        return;
    }
    const HANDLE out = CreateFileA(newPath, GENERIC_WRITE, 0, nullptr,
                                   CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL,
                                   nullptr);
    if (out == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        writeLog("SETTINGS %s could not be made (Windows error %lu), so the "
                 "default settings were not written to %s", newPath, error,
                 path);
        return;
    }
    DWORD written = 0;
    DWORD error = ERROR_SUCCESS;
    if (!WriteFile(out, text, length, &written, nullptr)) error = GetLastError();
    else if (written != length) error = ERROR_WRITE_FAULT;
    else if (!FlushFileBuffers(out)) error = GetLastError();
    if (!CloseHandle(out) && error == ERROR_SUCCESS) error = GetLastError();

    if (error == ERROR_SUCCESS) {
        DWORD kept = ERROR_SUCCESS;
        if (empty) {
            const HANDLE old = CreateFileA(path, DELETE | FILE_READ_ATTRIBUTES,
                                           0, nullptr, OPEN_EXISTING,
                                           FILE_ATTRIBUTE_NORMAL, nullptr);
            if (old == INVALID_HANDLE_VALUE) {
                if (GetLastError() != ERROR_FILE_NOT_FOUND) kept = GetLastError();
            } else {
                LARGE_INTEGER size = {};
                FILE_DISPOSITION_INFO gone = { TRUE };
                if (GetFileSizeEx(old, &size) && size.QuadPart == 0
                    && !SetFileInformationByHandle(old, FileDispositionInfo,
                                                   &gone, (DWORD)sizeof(gone)))
                    kept = GetLastError();
                CloseHandle(old);
            }
        }
        if (kept != ERROR_SUCCESS) {
            DeleteFileA(newPath);
            writeLog("SETTINGS %s is empty and could not be replaced (Windows "
                     "error %lu), so the default settings were not written to "
                     "it, and the settings take their default values", path,
                     kept);
            return;
        }
        if (MoveFileExA(newPath, path, 0)) return;
        error = GetLastError();
    }
    DeleteFileA(newPath);
    if (error == ERROR_ALREADY_EXISTS || error == ERROR_FILE_EXISTS) {
        addMissingSettings(path, text, length);
        return;
    }
    writeLog("SETTINGS the default settings could not be written to %s "
             "(Windows error %lu), so the settings take their default values",
             path, error);
}

#ifndef FindResourceA
#error FindResourceA must stand for findSettingsResource to the end of writeDefaultSettings
#endif
#undef FindResourceA


#define LYING_SMALLEST_POINTER 0x10000ull

#define LYING_LARGEST_POINTER 0x00007FFFFFFFFFFFull

static int readQword(uint64_t address, uint64_t* out) {
    if (address < LYING_SMALLEST_POINTER
        || address > LYING_LARGEST_POINTER)
        return 0;
    int ok = 0;
    LYING_GUARD_TRY { *out = *(const uint64_t*)address; ok = 1; }
    LYING_GUARD_EXCEPT { ok = 0; }
    return ok;
}

static void copyText(char* out, size_t size, uint64_t address) {
    out[0] = 0;
    if (address < LYING_SMALLEST_POINTER
        || address > LYING_LARGEST_POINTER)
        return;
    LYING_GUARD_TRY {
        const char* s = (const char*)address;
        size_t i = 0;
        while (i + 1 < size && s[i]) {
            if ((unsigned char)s[i] < 0x20 || (unsigned char)s[i] > 0x7e) {
                out[0] = 0;
                return;
            }
            out[i] = s[i];
            ++i;
        }
        out[i] = 0;
    } LYING_GUARD_EXCEPT { out[0] = 0; }
}

static uint64_t global_moduleBase = 0;
static uint64_t global_textBase = 0;
static uint64_t global_textSize = 0;

static int findTheCode() {
    HMODULE game = GetModuleHandleA(nullptr);
    if (!game) return 0;
    global_moduleBase = (uint64_t)game;
    const IMAGE_DOS_HEADER* dos = (const IMAGE_DOS_HEADER*)game;
    const IMAGE_NT_HEADERS64* nt =
        (const IMAGE_NT_HEADERS64*)((const uint8_t*)game + dos->e_lfanew);
    const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        if (memcmp(section[i].Name, ".text", 5) != 0) continue;
        global_textBase = global_moduleBase + section[i].VirtualAddress;
        global_textSize = section[i].Misc.VirtualSize;
        return 1;
    }
    return 0;
}

static uint64_t onlyPlaceOf(const uint8_t* pattern, size_t length) {
    if (!global_textBase || global_textSize < length) return 0;
    const uint8_t* text = (const uint8_t*)global_textBase;
    const uint64_t last = global_textSize - length;
    uint64_t found = 0;
    int count = 0;
    LYING_GUARD_TRY {
        for (uint64_t at = 0; at <= last; ++at) {
            if (text[at] != pattern[0]) continue;
            if (memcmp(text + at, pattern, length) != 0) continue;
            found = global_textBase + at;
            if (++count > 1) break;
        }
    } LYING_GUARD_EXCEPT { count = 0; }
    return count == 1 ? found : 0;
}

static const int mostPatternBytes = 160;

static int parsePattern(const char* text, uint8_t* bytes, uint8_t* care,
                        int room) {
    int length = 0;
    for (const char* at = text; *at; ) {
        while (*at == ' ') ++at;
        if (!*at) break;
        if (length >= room) return 0;
        if (at[0] == '?' && at[1] == '?') {
            bytes[length] = 0;
            care[length++] = 0;
            at += 2;
            continue;
        }
        char* stop = nullptr;
        const unsigned long value = strtoul(at, &stop, 16);
        if (!stop || stop == at || value > 0xFF) return 0;
        bytes[length] = (uint8_t)value;
        care[length++] = 1;
        at = stop;
    }
    return length && care[0] ? length : 0;
}

static int bytesMatch(const uint8_t* at, const uint8_t* bytes,
                      const uint8_t* care, int length) {
    for (int i = 0; i < length; ++i)
        if (care[i] && at[i] != bytes[i]) return 0;
    return 1;
}

static uint64_t firstPlaceIn(const char* pattern, int* count) {
    *count = 0;
    uint8_t bytes[mostPatternBytes], care[mostPatternBytes];
    const int size = parsePattern(pattern, bytes, care, mostPatternBytes);
    if (!size || !global_textBase || global_textSize < (uint64_t)size) return 0;
    uint64_t found = 0;
    int hits = 0;
    LYING_GUARD_TRY {
        const uint8_t* at = (const uint8_t*)global_textBase;
        const uint8_t* last = (const uint8_t*)(global_textBase + global_textSize
                                               - (uint64_t)size);
        while (at <= last && hits < 3) {
            const uint8_t* hit = (const uint8_t*)memchr(
                at, bytes[0], (size_t)(last - at) + 1);
            if (!hit) break;
            if (bytesMatch(hit, bytes, care, size)) {
                if (!hits) found = (uint64_t)hit;
                ++hits;
            }
            at = hit + 1;
        }
    } LYING_GUARD_EXCEPT { hits = 0; found = 0; }
    *count = hits;
    return found;
}

static uint64_t onlyPlaceIn(const char* pattern) {
    int count = 0;
    const uint64_t found = firstPlaceIn(pattern, &count);
    return count == 1 ? found : 0;
}

static int codeHolds(uint64_t at, const char* pattern) {
    uint8_t bytes[mostPatternBytes], care[mostPatternBytes];
    const int size = parsePattern(pattern, bytes, care, mostPatternBytes);
    if (!size || at < LYING_SMALLEST_POINTER) return 0;
    int holds = 0;
    LYING_GUARD_TRY {
        holds = bytesMatch((const uint8_t*)at, bytes, care, size);
    }
    LYING_GUARD_EXCEPT { holds = 0; }
    return holds;
}

static const char* const loaderJumpFive = "E9 ?? ?? ?? ??";
static const char* const loaderJumpSix = "E9 ?? ?? ?? ?? 90";
static const char* const loaderJumpSeven = "E9 ?? ?? ?? ?? 90 90";
static const char* const loaderJumpEight = "E9 ?? ?? ?? ?? 90 90 90";
static const char* const loaderJumpNine = "E9 ?? ?? ?? ?? 90 90 90 90";
static const char* const loaderJumpEleven =
    "E9 ?? ?? ?? ?? 90 90 90 90 90 90";

static int readInt32(uint64_t address, int32_t* out) {
    int ok = 0;
    LYING_GUARD_TRY { memcpy(out, (const void*)address, 4); ok = 1; }
    LYING_GUARD_EXCEPT { ok = 0; }
    return ok;
}

static uint64_t ripTarget(uint64_t at, int displacementAt, int length) {
    int32_t displacement = 0;
    if (!readInt32(at + (uint64_t)displacementAt, &displacement)) return 0;
    return at + (uint64_t)length + (uint64_t)(int64_t)displacement;
}


static uint64_t idOfName(const char* text) {
    uint64_t hash = 0xCBF29CE484222325ull;
    for (const unsigned char* at = (const unsigned char*)text; *at; ++at) {
        hash ^= (uint64_t)*at;
        hash *= 0x100000001B3ull;
    }
    return hash;
}


#define LYING_GROUP_CRAFTING_MATERIALS  0
#define LYING_GROUP_AMMO                1
#define LYING_GROUP_ITEMS               2
#define LYING_GROUP_PARTS               3
#define LYING_GROUP_COUNT               4

static const char* const groupName[LYING_GROUP_COUNT] = {
    "crafting-materials", "ammo", "items", "parts-and-supplements"
};

static const int groupQuartered[LYING_GROUP_COUNT] = { 1, 0, 0, 0 };

static const int mostQuarteredLimit = 2499;

static const int bothSides = 0;
static const int sideEllie = 1;
static const int sideAbby = 2;
static const int noReturnOnly = 3;

struct Item {
    const char* plain;
    const char* gameName;
    int         quartered;
    int         vanilla;
    int         group;
    int         owner;
    const char* upgrade;
    int         vanillaBonus;
    const char* settingsOf;
    int         noReturnBonus;
    const char* santaBarbara;
    int         keepsGameLimit;
};

static const Item partOneItems[] = {
    { "rag",                 "t1x-rag",                         1,    3, LYING_GROUP_CRAFTING_MATERIALS },
    { "binding",             "t1x-binding",                     1,    3, LYING_GROUP_CRAFTING_MATERIALS },
    { "blade",               "t1x-blade",                       1,    3, LYING_GROUP_CRAFTING_MATERIALS },
    { "alcohol",             "t1x-alcohol",                     1,    3, LYING_GROUP_CRAFTING_MATERIALS },
    { "explosive",           "t1x-explosive",                   1,    3, LYING_GROUP_CRAFTING_MATERIALS },
    { "sugar",               "t1x-sugar",                       1,    3, LYING_GROUP_CRAFTING_MATERIALS },

    { "parts",               "t1x-parts",                       0, 9999, LYING_GROUP_PARTS },
    { "supplements",         "t1x-player-upgrade-supplements",  0, 9999, LYING_GROUP_PARTS },

    { "ammo-9mm",            "t1x-ammo-9mm",                    0,   14, LYING_GROUP_AMMO },
    { "ammo-shotgun",        "t1x-ammo-shotgun",                0,   10, LYING_GROUP_AMMO },
    { "ammo-rifle",          "t1x-ammo-rifle",                  0,    6, LYING_GROUP_AMMO },
    { "ammo-revolver",       "t1x-ammo-revolver",               0,   12, LYING_GROUP_AMMO },
    { "ammo-arrow",          "t1x-ammo-arrow",                  0,    8, LYING_GROUP_AMMO },
    { "ammo-flamethrower",   "t1x-ammo-flamethrower",           0,  100, LYING_GROUP_AMMO },
    { "ammo-assault-rifle",  "t1x-ammo-assault-rifle",          0,   60, LYING_GROUP_AMMO },
    { "ammo-shorty",         "t1x-ammo-pistol-shotgun",         0,    4, LYING_GROUP_AMMO },
    { "ammo-el-diablo",      "t1x-ammo-pistol-uber",            0,    6, LYING_GROUP_AMMO },

    { "health-kit",          "t1x-health-kit",                  0,    3, LYING_GROUP_ITEMS },
    { "molotov",             "t1x-molotov",                     0,    3, LYING_GROUP_ITEMS },
    { "nail-bomb",           "t1x-nail-bomb",                   0,    3, LYING_GROUP_ITEMS },
    { "smoke-bomb",          "t1x-smoke-bomb",                  0,    3, LYING_GROUP_ITEMS },
    { "shiv",                "t1x-shiv",                        0,    3, LYING_GROUP_ITEMS },
};

static const Item partTwoItems[] = {
    { "alcohol",                     "alcohol",                     1,    3, LYING_GROUP_CRAFTING_MATERIALS, bothSides },
    { "binding",                     "binding",                     1,    3, LYING_GROUP_CRAFTING_MATERIALS, bothSides },
    { "blade",                       "blade",                       1,    3, LYING_GROUP_CRAFTING_MATERIALS, bothSides },
    { "canister",                    "canister",                    1,    3, LYING_GROUP_CRAFTING_MATERIALS, bothSides },
    { "explosive",                   "explosive",                   1,    3, LYING_GROUP_CRAFTING_MATERIALS, bothSides },
    { "rag",                         "rag",                         1,    3, LYING_GROUP_CRAFTING_MATERIALS, bothSides },

    { "parts",                       "parts",                       0, 9999, LYING_GROUP_PARTS, bothSides },
    { "supplements",                 "player-upgrade-supplements",  0, 9999, LYING_GROUP_PARTS, bothSides },
    { "currency",                    "vendor-currency",             0, 1000, LYING_GROUP_PARTS, noReturnOnly,
      nullptr, 0, nullptr, 0, nullptr, 1 },

    { "ammo-pistol",                 "ammo-pistol",                 0,   16, LYING_GROUP_AMMO, bothSides },
    { "ammo-shotgun",                "ammo-shotgun",                0,    8, LYING_GROUP_AMMO, sideEllie,
      nullptr, 0, nullptr, 0, "santa-barbara-ammo-shotgun" },
    { "ammo-shotgun-baserri",        "ammo-shotgun-baserri",        0,    8, LYING_GROUP_AMMO, sideAbby },
    { "ammo-shotgun-dragons-breath", "ammo-shotgun-dragons-breath", 0,    4, LYING_GROUP_AMMO, sideAbby,
      "dragons-breath-crafting-amount-increase", 2 },
    { "ammo-rifle",                  "ammo-rifle",                  0,    9, LYING_GROUP_AMMO, sideEllie },
    { "ammo-rifle-vepr",             "ammo-rifle-vepr",             0,   18, LYING_GROUP_AMMO, sideAbby },
    { "ammo-rifle-mpx5",             "ammo-rifle-mpx5",             0,   60, LYING_GROUP_AMMO, sideEllie },
    { "ammo-revolver",               "ammo-revolver",               0,   12, LYING_GROUP_AMMO, sideEllie },
    { "ammo-revolver-joel",          "ammo-revolver-joel",          0,   24, LYING_GROUP_AMMO, noReturnOnly },
    { "ammo-xcaliber",               "ammo-xcaliber",               0,    8, LYING_GROUP_AMMO, sideAbby,
      "xcaliber-ammo-crafting-amount-increase", 0, nullptr, 0,
      "santa-barbara-ammo-xcaliber" },
    { "ammo-arrow",                  "ammo-arrow",                  0,    6, LYING_GROUP_AMMO, sideEllie,
      "arrow-crafting-amount-increase", 0 },
    { "ammo-crossbow",               "ammo-crossbow",               0,    6, LYING_GROUP_AMMO, sideAbby },
    { "ammo-arrow-explosive",        "ammo-arrow-explosive",        0,    3, LYING_GROUP_AMMO, sideEllie,
      "bomb-arrow-crafting-amount-increase", 1 },
    { "ammo-flamethrower",           "ammo-flamethrower",           0,  100, LYING_GROUP_AMMO, sideAbby },

    { "health-kit",                  "health-kit",                  0,    3, LYING_GROUP_ITEMS, bothSides,
      "health-kit-crafting-amount-increase", 1, nullptr, 1 },
    { "molotov",                     "molotov",                     0,    3, LYING_GROUP_ITEMS, sideEllie },
    { "pipe-bomb",                   "pipe-bomb",                   0,    4, LYING_GROUP_ITEMS, sideAbby,
      "pipe-bomb-amount-increase", 2 },
    { "shiv",                        "shiv",                        0,    4, LYING_GROUP_ITEMS, sideAbby,
      "shiv-craft-triple", 2 },
    { "smoke-bomb",                  "smoke-bomb",                  0,    3, LYING_GROUP_ITEMS, sideEllie,
      "stun-bomb-amount-increase", 1 },
    { "stun-bomb",                   "stun-bomb",                   0,    3, LYING_GROUP_ITEMS, sideEllie,
      nullptr, 0, "smoke-bomb" },
    { "trap-bomb",                   "trap-bomb",                   0,    3, LYING_GROUP_ITEMS, sideEllie,
      "mine-amount-increase", 1 },
};

static const int partOneItemCount =
    (int)(sizeof(partOneItems) / sizeof(partOneItems[0]));
static const int partTwoItemCount =
    (int)(sizeof(partTwoItems) / sizeof(partTwoItems[0]));
static const int mostItems = partOneItemCount > partTwoItemCount
                           ? partOneItemCount : partTwoItemCount;

static const Item* global_items = partOneItems;
static int global_itemCount = partOneItemCount;

#define LYING_MAX_BANDS          10
#define LYING_BAND_COUNT_DEFAULT 1

struct ItemSetting {
    int      on;
    double   band[LYING_MAX_BANDS];
    int      limit;
    int      limitFromGroup;
    int      bonus;
    uint64_t id;
    uint64_t upgradeId;
};

static ItemSetting global_setting[mostItems];

static int global_bandCount[LYING_GROUP_COUNT] = {
    LYING_BAND_COUNT_DEFAULT, LYING_BAND_COUNT_DEFAULT, LYING_BAND_COUNT_DEFAULT, LYING_BAND_COUNT_DEFAULT
};

static int global_bandEnd[LYING_GROUP_COUNT][LYING_MAX_BANDS - 1];

static int global_randomise[LYING_GROUP_COUNT];

static volatile double global_runBonusPartsMultiplier = 1;
static volatile double global_tradingPostMultiplier = 1;
static volatile double global_startingKitMultiplier = 1;
static const char* const runBonusPartsKey = "noReturnMultiplyRunBonusParts";
static const char* const tradingPostKey = "noReturnMultiplyTradingPostPurchases";
static const char* const startingKitKey = "noReturnMultiplyStartingKits";


static volatile LONG64 global_randomState = 0;
static const uint64_t randomStep = 0x9E3779B97F4A7C15ull;

static void seedRandomNumbers() {
    unsigned int low = 0, high = 0;
    if (rand_s(&low) != 0 || rand_s(&high) != 0) {
        unsigned int both[2] = {};
        if (BCRYPT_SUCCESS(BCryptGenRandom(nullptr, (PUCHAR)both,
                                           (ULONG)sizeof(both),
                                           BCRYPT_USE_SYSTEM_PREFERRED_RNG))) {
            low = both[0];
            high = both[1];
        } else {
            LARGE_INTEGER now = {};
            QueryPerformanceCounter(&now);
            low = now.LowPart ^ GetCurrentThreadId();
            high = (unsigned int)now.HighPart ^ GetCurrentProcessId();
            writeLog("RANDOM Windows gave no random number to start from, so "
                     "pickup sizes are randomised from the clock instead");
        }
    }
    InterlockedExchange64(&global_randomState,
                          (LONG64)(((uint64_t)high << 32) | low));
}

static uint64_t mixBits(uint64_t state) {
    state = (state ^ (state >> 30)) * 0xBF58476D1CE4E5B9ull;
    state = (state ^ (state >> 27)) * 0x94D049BB133111EBull;
    return state ^ (state >> 31);
}

static uint64_t splitMix64(uint64_t state) {
    return mixBits(state + randomStep);
}

static double fractionOfNumber(uint64_t number) {
    return (double)(number >> 11) / 9007199254740991.0;
}

static double randomFraction() {
    return fractionOfNumber(mixBits((uint64_t)InterlockedAdd64(
        &global_randomState, (LONG64)randomStep)));
}

static const double fractionMean = 0.5;
static const double fractionStandardDeviation = 0.2;
static const double fractionLowest = 0.0;
static const double fractionHighest = 1.0;

static double inverseNormal(double probability) {
    const double q = probability - 0.5;
    if (fabs(q) <= 0.425) {
        const double r = 0.180625 - q * q;
        return q * (((((((2509.0809287301226727 * r
                          + 33430.575583588128105) * r
                         + 67265.770927008700853) * r
                        + 45921.953931549871457) * r
                       + 13731.693765509461125) * r
                      + 1971.5909503065514427) * r
                     + 133.14166789178437745) * r
                    + 3.387132872796366608)
                 / (((((((5226.4952788528545610 * r
                          + 28729.085735721942674) * r
                         + 39307.89580009271061) * r
                        + 21213.794301586595867) * r
                       + 5394.1960214247511077) * r
                      + 687.1870074920579083) * r
                     + 42.313330701600911252) * r
                    + 1.0);
    }
    double r = sqrt(-log(q < 0 ? probability : 1.0 - probability));
    double z;
    if (r <= 5.0) {
        r -= 1.6;
        z = (((((((7.7454501427834140764e-4 * r
                  + 0.0227238449892691845833) * r
                 + 0.24178072517745061177) * r
                + 1.27045825245236838258) * r
               + 3.64784832476320460504) * r
              + 5.7694972214606914055) * r
             + 4.6303378461565452959) * r
            + 1.42343711074968357734)
          / (((((((1.05075007164441684324e-9 * r
                  + 5.475938084995344946e-4) * r
                 + 0.0151986665636164571966) * r
                + 0.14810397642748007459) * r
               + 0.68976733498510000455) * r
              + 1.6763848301838038494) * r
             + 2.05319162663775882187) * r
            + 1.0);
    } else {
        r -= 5.0;
        z = (((((((2.01033439929228813265e-7 * r
                  + 2.71155556874348757815e-5) * r
                 + 1.24266094738807843860e-3) * r
                + 0.0265321895265761230930) * r
               + 0.296560571828504891230) * r
              + 1.78482653991729133580) * r
             + 5.46378491116411436990) * r
            + 6.65790464350110377720)
          / (((((((2.04426310338993978564e-15 * r
                  + 1.42151175831644588870e-7) * r
                 + 1.84631831751005468180e-5) * r
                + 7.86869131145613259100e-4) * r
               + 0.0148753612908506148525) * r
              + 0.136929880922735805310) * r
             + 0.599832206555887937690) * r
            + 1.0);
    }
    return q < 0 ? -z : z;
}

static double normalFraction(double uniform) {
    const double shareBelowLowest =
        0.5 * erfc((fractionMean - fractionLowest) / fractionStandardDeviation
                   / sqrt(2.0));
    const double shareBelowHighest =
        0.5 * erfc((fractionMean - fractionHighest) / fractionStandardDeviation
                   / sqrt(2.0));
    const double z = inverseNormal(
        shareBelowLowest + uniform * (shareBelowHighest - shareBelowLowest));
    double fraction = fractionMean + fractionStandardDeviation * z;
    if (fraction < fractionLowest) fraction = fractionLowest;
    if (fraction > fractionHighest) fraction = fractionHighest;
    return fraction;
}

static volatile LONG   global_seedKnown = 0;
static volatile LONG64 global_seed = 0;

static int global_fullNameAt = 0;

static volatile LONG global_recordsOn = 0;

static double pickupUniform(uint64_t object, uint64_t item) {
    uint64_t name = 0;
    if (!global_recordsOn || !global_fullNameAt || !global_seedKnown
        || !readQword(object + (uint64_t)global_fullNameAt, &name) || !name)
        return randomFraction();
    const uint64_t seed = (uint64_t)global_seed;
    return fractionOfNumber(splitMix64(seed ^ splitMix64(name ^ item)));
}


static const char* defaultSettingValue(const char* section, const char* key,
                                       char* out, size_t room) {
    DWORD length = 0;
    const char* const text = defaultSettingsText((HMODULE)&__ImageBase,
                                                 &length);
    if (!text) return nullptr;
    const char* at = text;
    DefaultSetting setting = {};
    while (nextDefaultSetting(&at, text + length, &setting)) {
        if (_stricmp(setting.section, section) != 0
            || _stricmp(setting.key, key) != 0) continue;
        const size_t size = strlen(setting.value) + 1;
        if (size > room) return nullptr;
        memcpy(out, setting.value, size);
        return out;
    }
    return nullptr;
}

static const int absentNumber = INT_MIN;

static int settingInt(const char* section, const char* key, int fallback) {
    const int number = (int)GetPrivateProfileIntA(section, key, absentNumber,
                                                  global_iniPath);
    if (number != absentNumber) return number;
    if (settingIsPresent(global_iniPath, section, key) > 0)
        return (int)GetPrivateProfileIntA(section, key, fallback,
                                          global_iniPath);
    char value[32];
    if (!defaultSettingValue(section, key, value, sizeof(value)))
        return fallback;
    char* end = nullptr;
    const long byDefault = strtol(value, &end, 10);
    return end != value ? (int)byDefault : fallback;
}

static void settingText(const char* section, const char* key,
                        const char* fallback, char* out, DWORD room) {
    GetPrivateProfileStringA(section, key, missingSettingMark, out, room,
                             global_iniPath);
    if (strcmp(out, missingSettingMark) != 0) return;
    if (!defaultSettingValue(section, key, out, room))
        strcpy_s(out, room, fallback);
}

static const int sectionBands = 0;
static const int sectionMultipliers = 1;
static const int sectionCarryLimits = 2;
static const int sectionMagazines = 3;
static const int sectionKinds = 4;

static const char* const partOneSections[sectionKinds] = {
    "bands", "multipliers", "carryLimits", "magazines"
};
static const char* const ellieSections[sectionKinds] = {
    "ellieBands", "ellieMultipliers", "ellieCarryLimits", "ellieMagazines"
};
static const char* const abbySections[sectionKinds] = {
    "abbyBands", "abbyMultipliers", "abbyCarryLimits", "abbyMagazines"
};
static const char* const noReturnSections[sectionKinds] = {
    "noReturnBands", "noReturnMultipliers", "noReturnCarryLimits",
    "noReturnMagazines"
};

static int global_side = sideEllie;

static volatile LONG global_noReturn = 0;

static volatile LONG global_dailyRun = 0;

static int dailyCapped(int value, int game) {
    return global_dailyRun && value > game ? game : value;
}

static double dailyCappedMultiplier(double by) {
    return global_dailyRun && by > 1 ? 1 : by;
}

static int global_santaBarbara = 0;

static const char* sectionOf(int kind, int owner) {
    if (!global_partTwo) return partOneSections[kind];
    if (global_noReturn) return noReturnSections[kind];
    const int side = owner == bothSides ? global_side : owner;
    return side == sideAbby ? abbySections[kind] : ellieSections[kind];
}

static const char* keyPrefixOf(const char* section) {
    for (int kind = 0; kind < sectionKinds; ++kind) {
        if (strcmp(section, ellieSections[kind]) == 0) return "ellie-";
        if (strcmp(section, abbySections[kind]) == 0) return "abby-";
        if (strcmp(section, noReturnSections[kind]) == 0) return "no-return-";
    }
    return "";
}

static void settingKey(char* key, size_t room, const char* format, ...) {
    char spelled[128];
    va_list values;
    va_start(values, format);
    vsprintf_s(spelled, format, values);
    va_end(values);
    size_t at = 0;
    int capital = 0;
    for (const char* from = spelled; *from && at + 1 < room; ++from) {
        if (*from == '-') {
            capital = 1;
            continue;
        }
        key[at++] = capital && *from >= 'a' && *from <= 'z'
                  ? (char)(*from - 'a' + 'A') : *from;
        capital = 0;
    }
    key[at] = 0;
}

static const char* const earlierSections[][2] = {
    { "bands",                  "bands" },
    { "multipliers",            "multipliers" },
    { "carry limits",           "carryLimits" },
    { "magazines",              "magazines" },
    { "ellie-bands",            "ellieBands" },
    { "ellie-multipliers",      "ellieMultipliers" },
    { "ellie-carry-limits",     "ellieCarryLimits" },
    { "ellie-magazines",        "ellieMagazines" },
    { "abby-bands",             "abbyBands" },
    { "abby-multipliers",       "abbyMultipliers" },
    { "abby-carry-limits",      "abbyCarryLimits" },
    { "abby-magazines",         "abbyMagazines" },
    { "no-return-bands",        "noReturnBands" },
    { "no-return-multipliers",  "noReturnMultipliers" },
    { "no-return-carry-limits", "noReturnCarryLimits" },
    { "no-return-magazines",    "noReturnMagazines" }
};

static int pooledSettingsHold(const PooledSetting* settings, size_t count,
                              const char* section, const char* key) {
    const size_t sectionLength = strlen(section);
    const size_t keyLength = strlen(key);
    for (size_t index = 0; index < count; ++index)
        if (settings[index].keyLength == keyLength
            && settings[index].sectionLength == sectionLength
            && _stricmp(settings[index].key, key) == 0
            && _stricmp(settings[index].section, section) == 0)
            return 1;
    return 0;
}

static void removeRenamedSettings(const char* path) {
    if (!path || !path[0]) return;
    const HANDLE file = CreateFileA(path, GENERIC_READ,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE
                                        | FILE_SHARE_DELETE,
                                    nullptr, OPEN_EXISTING,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        if (error != ERROR_FILE_NOT_FOUND)
            writeLog("SETTINGS %s could not be read (Windows error %lu), so "
                     "the settings earlier builds named were not removed "
                     "from it", path, error);
        return;
    }
    BY_HANDLE_FILE_INFORMATION asRead = {};
    char* text = nullptr;
    DWORD length = 0;
    DWORD error = ERROR_SUCCESS;
    if (!GetFileInformationByHandle(file, &asRead)) {
        error = GetLastError();
    } else if (asRead.nFileSizeHigh
               || asRead.nFileSizeLow > LYING_SETTINGS_FILE_MOST_BYTES) {
        error = ERROR_FILE_TOO_LARGE;
    } else if (asRead.nFileSizeLow) {
        text = (char*)malloc((size_t)asRead.nFileSizeLow * 2);
        if (!text) error = ERROR_NOT_ENOUGH_MEMORY;
        else if (!ReadFile(file, text, asRead.nFileSizeLow, &length, nullptr))
            error = GetLastError();
    }
    CloseHandle(file);
    if (error != ERROR_SUCCESS) {
        free(text);
        writeLog("SETTINGS %s could not be read (Windows error %lu), so the "
                 "settings earlier builds named were not removed from it",
                 path, error);
        return;
    }
    if (!length || (length >= 3 && memcmp(text, utf8ByteOrderMark, 3) == 0)) {
        free(text);
        return;
    }

    const char* const end = text + length;
    char* const kept = text + asRead.nFileSizeLow;
    size_t used = 0;
    int removed = 0;
    const char* section = nullptr;
    int headerAlone = 0;
    size_t headerAt = 0, headerLength = 0;
    DWORD defaultsLength = 0;
    const char* const defaults = defaultSettingsText((HMODULE)&__ImageBase,
                                                     &defaultsLength);
    PooledSetting* pooled = nullptr;
    size_t pooledCount = 0;
    const int defaultsPooled = !defaults
        || poolDefaultSettings(defaults, defaultsLength, &pooled, &pooledCount);
    const int plain = plainSettingsText(text, length);
    const char* lookedUp = nullptr;
    int sectionFound = 0;
    const char* sectionFirst = nullptr;
    const char* sectionEnd = nullptr;
    for (const char* line = text; line < end;) {
        const char* last = line;
        while (last < end && *last != '\r' && *last != '\n') ++last;
        const char* next = last;
        if (next < end && *next == '\r') ++next;
        if (next < end && *next == '\n') ++next;

        const char* first = line;
        while (first < last && (*first == ' ' || *first == '\t')) ++first;
        int keep = 1;
        if (first < last && *first == '[') {
            if (headerAlone) {
                memmove(kept + headerAt, kept + headerAt + headerLength,
                        used - headerAt - headerLength);
                used -= headerLength;
                removed = 1;
            }
            headerAlone = 0;
            section = nullptr;
            char name[256];
            const char* close = (const char*)memchr(first, ']',
                                                    (size_t)(last - first));
            if (close && copyTrimmed(name, sizeof(name), first + 1, close)) {
                for (const auto& earlier : earlierSections) {
                    if (_stricmp(name, earlier[0]) != 0) continue;
                    section = earlier[1];
                    headerAlone = strcmp(earlier[0], earlier[1]) != 0;
                    break;
                }
            }
            headerAt = used;
            headerLength = (size_t)(next - line);
        } else if (first < last && *first != ';') {
            const char* equals = (const char*)memchr(first, '=',
                                                     (size_t)(last - first));
            char earlierKey[128], key[128];
            char value[sizeof(DefaultSetting::value)];
            if (section && equals
                && copyTrimmed(earlierKey, sizeof(earlierKey), first, equals)
                && strchr(earlierKey, '-')) {
                settingKey(key, sizeof(key), "%s", earlierKey);
                const int byDefault = defaultsPooled
                    ? pooledSettingsHold(pooled, pooledCount, section, key)
                    : defaultSettingValue(section, key, value, sizeof(value))
                          != nullptr;
                int held = 0;
                if (byDefault && plain) {
                    if (section != lookedUp) {
                        lookedUp = section;
                        sectionFound = findSettingsSection(text, end, section,
                                                           &sectionFirst,
                                                           &sectionEnd);
                    }
                    held = sectionFound
                        && sectionHoldsKey(sectionFirst, sectionEnd, key);
                } else if (byDefault) {
                    held = settingIsPresent(path, section, key) > 0;
                }
                keep = !held;
            }
            if (keep) headerAlone = 0;
        }
        if (keep) {
            memcpy(kept + used, line, (size_t)(next - line));
            used += (size_t)(next - line);
        } else {
            removed = 1;
        }
        line = next;
    }
    free(pooled);
    if (headerAlone) {
        memmove(kept + headerAt, kept + headerAt + headerLength,
                used - headerAt - headerLength);
        used -= headerLength;
        removed = 1;
    }
    if (!removed) {
        free(text);
        return;
    }

    const int replaced = replaceSettingsFile(path, kept, used, &asRead,
                                             &error);
    free(text);
    if (replaced) return;
    if (error == ERROR_FILENAME_EXCED_RANGE) {
        writeLog("SETTINGS %s is too long a path to write beside it, so the "
                 "settings earlier builds named were not removed from it",
                 path);
        return;
    }
    if (error == ERROR_SUCCESS) {
        writeLog("SETTINGS %s was written while the settings earlier "
                 "builds named were being removed from it, so they were "
                 "left in it", path);
        return;
    }
    writeLog("SETTINGS the settings earlier builds named could not be removed "
             "from %s (Windows error %lu), so it holds them beside the "
             "settings that stand for them now", path, error);
}

static double multiplierSetting(const char* section, const char* key) {
    char text[64];
    settingText(section, key, "1", text, (DWORD)sizeof(text));
    const double by = atof(text);
    return by > 0 && by <= 1000 ? by : 1;
}

static void readSettings() {
    char text[64], key[128];
    const char* const bands = sectionOf(sectionBands, bothSides);
    const char* const multipliers = sectionOf(sectionMultipliers, bothSides);
    const char* const carryLimits = sectionOf(sectionCarryLimits, bothSides);

    static const int sizeFallback[LYING_GROUP_COUNT][LYING_MAX_BANDS - 1] = {
        { 1, 2, 3, 4, 5, 6, 7, 8, 9 },
        { 1, 2, 3, 4, 5, 6, 7, 8, 9 },
        { 1, 2, 3, 4, 5, 6, 7, 8, 9 },
        { 1, 2, 3, 4, 5, 6, 7, 8, 9 }
    };
    for (int g = 0; g < LYING_GROUP_COUNT; ++g) {
        settingKey(key, sizeof(key), "%scount-%s", keyPrefixOf(bands),
                   groupName[g]);
        int count = settingInt(bands, key, LYING_BAND_COUNT_DEFAULT);
        if (count < 1 || count > LYING_MAX_BANDS) count = LYING_BAND_COUNT_DEFAULT;

        const int unit = groupQuartered[g] ? 4 : 1;
        for (int b = 0; b < count - 1; ++b) {
            settingKey(key, sizeof(key), "%sband%d-size-%s", keyPrefixOf(bands),
                       b + 1, groupName[g]);
            settingText(bands, key, "", text, (DWORD)sizeof(text));
            const double size = text[0] ? atof(text) * unit : 0;
            global_bandEnd[g][b] = size >= 1 && size <= 100000
                                 ? (int)(size + 0.5) : sizeFallback[g][b];
        }
        global_bandCount[g] = count;
    }

    for (int g = 0; g < LYING_GROUP_COUNT; ++g) {
        settingKey(key, sizeof(key), "%srandomise-%s", keyPrefixOf(multipliers),
                   groupName[g]);
        global_randomise[g] = settingInt(multipliers, key, 0) != 0;
    }

    if (global_partTwo) {
        const char* const noReturn = noReturnSections[sectionMultipliers];
        global_runBonusPartsMultiplier =
            multiplierSetting(noReturn, runBonusPartsKey);
        global_tradingPostMultiplier = multiplierSetting(noReturn, tradingPostKey);
        global_startingKitMultiplier = multiplierSetting(noReturn, startingKitKey);
    }

    static const int groupLimitFallback[LYING_GROUP_COUNT] = { 3, 100, 3, 9999 };

    int    groupOn[LYING_GROUP_COUNT], groupLimitOn[LYING_GROUP_COUNT];
    int    groupLimit[LYING_GROUP_COUNT];
    double groupBand[LYING_GROUP_COUNT][LYING_MAX_BANDS];
    for (int g = 0; g < LYING_GROUP_COUNT; ++g) {
        settingKey(key, sizeof(key), "%smultiply-all-%s",
                   keyPrefixOf(multipliers), groupName[g]);
        groupOn[g] = settingInt(multipliers, key, 0);
        for (int b = 0; b < LYING_MAX_BANDS; ++b) {
            groupBand[g][b] = 1;
            if (b >= global_bandCount[g]) continue;
            settingKey(key, sizeof(key), "%sband%d-all-%s",
                       keyPrefixOf(multipliers), b + 1, groupName[g]);
            settingText(multipliers, key, "1", text, (DWORD)sizeof(text));
            groupBand[g][b] = atof(text);
            if (groupBand[g][b] <= 0 || groupBand[g][b] > 1000)
                groupBand[g][b] = 1;
        }
        settingKey(key, sizeof(key), "%slimit-all-%s", keyPrefixOf(carryLimits),
                   groupName[g]);
        groupLimitOn[g] = settingInt(carryLimits, key, 0);
        settingKey(key, sizeof(key), "%slimit-amount-all-%s",
                   keyPrefixOf(carryLimits), groupName[g]);
        groupLimit[g] = settingInt(carryLimits, key, groupLimitFallback[g]);
        if (groupLimit[g] < 1 || groupLimit[g] > 9999) groupLimitOn[g] = 0;
    }

    for (int i = 0; i < global_itemCount; ++i) {
        ItemSetting* s = &global_setting[i];
        const int g = global_items[i].group;
        const int inSantaBarbara = global_partTwo && !global_noReturn
            && global_side == sideAbby && global_santaBarbara
            && global_items[i].santaBarbara;
        const int owner = inSantaBarbara ? sideAbby : global_items[i].owner;
        const char* const ownMultipliers = sectionOf(sectionMultipliers, owner);
        const char* const ownCarryLimits = sectionOf(sectionCarryLimits, owner);
        const char* const settingsName = inSantaBarbara
                                       ? global_items[i].santaBarbara
                                       : global_items[i].settingsOf
                                       ? global_items[i].settingsOf
                                       : global_items[i].plain;
        s->id = idOfName(global_items[i].gameName);

        if (global_partTwo && !global_noReturn
            && global_items[i].owner == noReturnOnly) {
            s->on = 0;
            for (int b = 0; b < LYING_MAX_BANDS; ++b) s->band[b] = 1;
            s->limit = global_items[i].vanilla;
            s->limitFromGroup = 0;
            if (global_items[i].upgrade)
                s->upgradeId = idOfName(global_items[i].upgrade);
            s->bonus = global_items[i].vanillaBonus;
            continue;
        }

        if (groupOn[g]) {
            s->on = 1;
            for (int b = 0; b < LYING_MAX_BANDS; ++b)
                s->band[b] = dailyCappedMultiplier(groupBand[g][b]);
        } else {
            settingKey(key, sizeof(key), "%smultiply-%s",
                       keyPrefixOf(ownMultipliers), settingsName);
            s->on = settingInt(ownMultipliers, key, 0);

            for (int b = 0; b < LYING_MAX_BANDS; ++b) {
                double by = 1;
                if (b < global_bandCount[g]) {
                    settingKey(key, sizeof(key), "%sband%d-%s",
                               keyPrefixOf(ownMultipliers), b + 1,
                               settingsName);
                    settingText(ownMultipliers, key, "1", text,
                                (DWORD)sizeof(text));
                    by = atof(text);
                    if (by <= 0 || by > 1000) by = 1;
                }
                s->band[b] = dailyCappedMultiplier(by);
            }
        }

        int fromGroup = groupLimitOn[g] && !global_items[i].keepsGameLimit;
        const int groupAboveGame = fromGroup && global_dailyRun
            && groupLimit[g] > global_items[i].vanilla;
        if (groupAboveGame) fromGroup = 0;
        int limit = fromGroup ? groupLimit[g] : global_items[i].vanilla;
        if (!fromGroup && !groupAboveGame && !global_items[i].keepsGameLimit) {
            settingKey(key, sizeof(key), "%slimit-%s",
                       keyPrefixOf(ownCarryLimits), settingsName);
            limit = settingInt(ownCarryLimits, key, global_items[i].vanilla);
            if (limit < 1 || limit > 9999) limit = global_items[i].vanilla;
            limit = dailyCapped(limit, global_items[i].vanilla);
        }
        if (global_items[i].quartered && limit > mostQuarteredLimit)
            limit = mostQuarteredLimit;
        s->limit = limit;
        s->limitFromGroup = fromGroup;

        int bonus = global_items[i].vanillaBonus;
        if (global_items[i].upgrade)
            s->upgradeId = idOfName(global_items[i].upgrade);
        if (global_items[i].upgrade && !groupAboveGame
            && (!global_items[i].noReturnBonus || global_noReturn)) {
            settingKey(key, sizeof(key), "%sbonus-%s",
                       keyPrefixOf(ownCarryLimits), global_items[i].plain);
            bonus = settingInt(ownCarryLimits, key,
                               global_items[i].vanillaBonus);
            if (bonus < 0 || bonus > 9999)
                bonus = global_items[i].vanillaBonus;
            bonus = dailyCapped(bonus, global_items[i].vanillaBonus);
        }
        s->bonus = bonus;
    }
}

#define LYING_SETTINGS_LOOK_EVERY_MS 250u

static FILETIME global_iniReadAt;
static FILETIME global_iniSettlingAt;
static int      global_iniSettling = 0;
static DWORD    global_lastLookAt = 0;

static int iniWrittenAt(FILETIME* out) {
    WIN32_FILE_ATTRIBUTE_DATA about;
    if (!GetFileAttributesExA(global_iniPath, GetFileExInfoStandard, &about))
        return 0;
    *out = about.ftLastWriteTime;
    return 1;
}

static int sameTime(const FILETIME* a, const FILETIME* b) {
    return a->dwLowDateTime  == b->dwLowDateTime
        && a->dwHighDateTime == b->dwHighDateTime;
}

static int settingsRereadIfChanged() {
    const DWORD now = GetTickCount();
    if (now - global_lastLookAt < LYING_SETTINGS_LOOK_EVERY_MS) return 0;
    global_lastLookAt = now;

    FILETIME written;
    if (!iniWrittenAt(&written)) return 0;
    if (sameTime(&written, &global_iniReadAt)) {
        global_iniSettling = 0;
        return 0;
    }
    if (!global_iniSettling || !sameTime(&written, &global_iniSettlingAt)) {
        global_iniSettlingAt = written;
        global_iniSettling = 1;
        return 0;
    }

    global_iniReadAt = written;
    global_iniSettling = 0;
    readSettings();
    return 1;
}

static int itemOfId(uint64_t id) {
    for (int i = 0; i < global_itemCount; ++i)
        if (global_setting[i].id == id) return i;
    return -1;
}

static const int mostMultipliedAmount = 32767;


static int amountWanted(uint64_t id, int amount, double random, int most,
                        int* bandOut, double* byOut) {
    *bandOut = 0;
    *byOut = 1;
    if (amount <= 0) return amount;
    const int i = itemOfId(id);
    if (i < 0 || !global_setting[i].on) return amount;

    const int group = global_items[i].group;
    const int* end = global_bandEnd[group];
    const int count = global_bandCount[group];
    int band = count - 1;
    for (int b = 0; b < count - 1; ++b)
        if (amount <= end[b]) { band = b; break; }

    double by = global_setting[i].band[band];
    if (global_randomise[group]) by = 1 + (by - 1) * random;
    *bandOut = band + 1;
    *byOut = by;
    if (by == 1) return amount;

    double made = (double)amount * by + 0.5;
    if (made < 1) made = 1;
    if (made > most) made = most;
    return (int)made;
}

static int multipliedAmount(int amount, double by) {
    if (amount <= 0 || by == 1) return amount;
    double made = (double)amount * by + 0.5;
    if (made < 1) made = 1;
    if (made > mostMultipliedAmount) made = mostMultipliedAmount;
    return (int)made;
}


static int global_amountAt = 0;
static int global_itemAt = 0;
static int global_roundsShownFlagAt = 0;














static int global_processRecordAt = 0x70;
static int global_processIdAt = 0x98;
static int global_recordObjectAt = 0x08;

static const uint8_t spawnRecordAnchor[] = {
    0x49,0x89,0x74,0x24,0x08,
    0x4C,0x89,0x66,0x70
};
static const uint8_t handleResolveAnchor[] = {
    0x8B,0x51,0x08,
    0x85,0xD2,
    0x0F,0x84,0x1F,0x20,0x22,0xFF,
    0x49,0x8B,0x48,0x08,
    0x48,0x85,0xC9,
    0x0F,0x84,0x12,0x20,0x22,0xFF,
    0x39,0x91,0x98,0x00,0x00,0x00,
    0x48,0x0F,0x44,0xC1,
    0xC3
};

static const char* const partTwoSpawnRecordPattern =
    "49 89 7F 08 4C 89 BF ?? ?? ?? ??";
static const char* const partTwoPlayerHandlePattern =
    "48 8B 0D ?? ?? ?? ?? 33 C0 48 85 C9 74 ?? 8B 15 ?? ?? ?? ?? 85 D2 74 ?? "
    "48 8B 49 08 48 85 C9 74 ?? 39 91 ?? ?? ?? ?? 75 ?? 90 48 8B C1 C6 41 ?? "
    "01 90";

static const int spawnRecordObjectAt = 3;
static const int spawnProcessRecordAt = 7;
static const int playerRecordObjectAt = 27;
static const int playerProcessIdAt = 35;

static int global_handlesKnown = 0;

static uint64_t global_playerReadAt = 0;

static int readPartTwoHandleLayout(uint64_t spawn, uint64_t player) {
    int8_t objectAt = 0, objectAgain = 0;
    int32_t recordAt = 0, idAt = 0;
    LYING_GUARD_TRY {
        objectAt = *(const int8_t*)(spawn + spawnRecordObjectAt);
        objectAgain = *(const int8_t*)(player + playerRecordObjectAt);
    } LYING_GUARD_EXCEPT { return 0; }
    if (!readInt32(spawn + spawnProcessRecordAt, &recordAt)
        || !readInt32(player + playerProcessIdAt, &idAt))
        return 0;
    if (objectAt != objectAgain || objectAt < 0 || recordAt <= 0
        || recordAt > 0xFFFF || idAt <= 0 || idAt > 0xFFFF
        || recordAt == idAt)
        return 0;
    global_recordObjectAt = objectAt;
    global_processRecordAt = recordAt;
    global_processIdAt = idAt;
    return 1;
}

static int findHandleLayout() {
    uint64_t spawn = 0, resolve = 0;
    int agree = 1;
    if (!global_partTwo) {
        spawn = onlyPlaceOf(spawnRecordAnchor, sizeof(spawnRecordAnchor));
        resolve = onlyPlaceOf(handleResolveAnchor, sizeof(handleResolveAnchor));
    } else {
        spawn = onlyPlaceIn(partTwoSpawnRecordPattern);
        resolve = onlyPlaceIn(partTwoPlayerHandlePattern);
        global_playerReadAt = resolve;
        if (spawn && resolve) agree = readPartTwoHandleLayout(spawn, resolve);
    }
    global_handlesKnown = spawn && resolve && agree;
    if (!spawn || !resolve)
        writeLog("PROCESS %s not found where expected, so no process is "
                 "followed once it is set up",
                 !spawn && !resolve
                     ? (global_partTwo ? "the game's spawn and its reading of "
                                         "the player's handle were"
                                       : "the game's spawn and its handle "
                                         "resolve were")
                 : !spawn ? "the game's spawn was"
                 : global_partTwo ? "the game's reading of the player's "
                                    "handle was"
                                  : "the game's handle resolve was");
    else if (!agree)
        writeLog("PROCESS the game's spawn and its reading of the player's "
                 "handle do not agree on where a process keeps its place, so "
                 "no process is followed once it is set up");
    return global_handlesKnown;
}

static uint64_t processOf(uint64_t record, uint32_t id) {
    if (!global_handlesKnown || !id
        || record < LYING_SMALLEST_POINTER || record > LYING_LARGEST_POINTER) return 0;
    uint64_t object = 0;
    LYING_GUARD_TRY {
        object = *(volatile uint64_t*)(record + global_recordObjectAt);
        if (object < LYING_SMALLEST_POINTER || object > LYING_LARGEST_POINTER
            || *(volatile uint32_t*)(object + global_processIdAt) != id)
            object = 0;
    } LYING_GUARD_EXCEPT { object = 0; }
    return object;
}

static int handleOf(uint64_t object, uint64_t* recordOut, uint32_t* idOut) {
    *recordOut = 0;
    *idOut = 0;
    if (!global_handlesKnown
        || object < LYING_SMALLEST_POINTER || object > LYING_LARGEST_POINTER) return 0;
    uint64_t record = 0;
    uint32_t id = 0;
    LYING_GUARD_TRY {
        record = *(volatile uint64_t*)(object + global_processRecordAt);
        id = *(volatile uint32_t*)(object + global_processIdAt);
    } LYING_GUARD_EXCEPT { record = 0; id = 0; }
    if (processOf(record, id) != object) return 0;
    *recordOut = record;
    *idOut = id;
    return 1;
}

static uint64_t processOfHandle(uint64_t address) {
    uint64_t record = 0, idWord = 0;
    if (!address || !readQword(address, &record)
        || !readQword(address + 8, &idWord)) return 0;
    return processOf(record, (uint32_t)idWord);
}

static uint64_t partTwoPlayerHandle() {
    if (!global_handlesKnown || !global_playerReadAt) return 0;
    const uint64_t handle = ripTarget(global_playerReadAt, 3, 7);
    return ripTarget(global_playerReadAt + 14, 2, 6) == handle + 8 ? handle : 0;
}


#define LYING_MAX_LIVE_PICKUPS 2048
struct LivePickup {
    volatile uint64_t record;
    uint32_t          id;
    uint64_t          item;
    int               vanilla;
    int               wanted;
    int               made;
    int               taken;
    double            random;
};
static LivePickup global_live[LYING_MAX_LIVE_PICKUPS];
static volatile LONG global_liveCount = 0;
static volatile LONG global_liveLock = 0;
static volatile LONG global_liveFull = 0;
static volatile LONG global_noHandle = 0;
static volatile LONG global_liveRefreshes = 0;

static uint64_t pickupNow(const LivePickup* one) {
    const uint64_t record = one->record;
    if (!record || !global_itemAt) return 0;
    const uint64_t object = processOf(record, one->id);
    if (!object) return 0;
    uint64_t item = 0;
    LYING_GUARD_TRY { item = *(volatile uint64_t*)(object + global_itemAt); }
    LYING_GUARD_EXCEPT { item = 0; }
    return item == one->item ? object : 0;
}

static LivePickup* freeLiveEntry() {
    const LONG count = global_liveCount;
    for (LONG i = 0; i < count; ++i)
        if (!processOf(global_live[i].record, global_live[i].id))
            return &global_live[i];
    if (count >= LYING_MAX_LIVE_PICKUPS) return nullptr;
    return &global_live[InterlockedIncrement(&global_liveCount) - 1];
}

static void rememberPickup(uint64_t object, uint64_t item, int vanilla,
                           int made, double random) {
    uint64_t record = 0;
    uint32_t id = 0;
    if (!handleOf(object, &record, &id)) {
        InterlockedIncrement(&global_noHandle);
        return;
    }
    for (int spins = 0;
         InterlockedCompareExchange(&global_liveLock, 1, 0) != 0; ++spins) {
        if (spins > 100000) {
            InterlockedIncrement(&global_liveFull);
            return;
        }
        YieldProcessor();
    }
    LivePickup* one = freeLiveEntry();
    if (one) {
        InterlockedExchange64((volatile LONG64*)&one->record, 0);
        one->id = id;
        one->item = item;
        one->vanilla = vanilla;
        one->wanted = made;
        one->made = made;
        one->taken = 0;
        one->random = random;
        InterlockedExchange64((volatile LONG64*)&one->record, (LONG64)record);
    } else {
        InterlockedIncrement(&global_liveFull);
    }
    InterlockedExchange(&global_liveLock, 0);
}

static int pickupHolds(uint64_t object) {
    int holds = -1;
    LYING_GUARD_TRY { holds = *(volatile int*)(object + global_amountAt); }
    LYING_GUARD_EXCEPT { holds = -1; }
    return holds;
}

static void setPickupAmount(uint64_t object, int amount) {
    LYING_GUARD_TRY {
        volatile int* holds = (volatile int*)(object + global_amountAt);
        if (*holds != amount) {
            *holds = amount;
            *(volatile uint8_t*)(object + global_roundsShownFlagAt) = 0;
        }
    } LYING_GUARD_EXCEPT { }
}

static void refreshLivePickups() {
    if (!global_amountAt || !global_itemAt || !global_roundsShownFlagAt
        || !global_handlesKnown) return;
    const LONG count = global_liveCount;
    for (LONG i = 0; i < count; ++i) {
        LivePickup* one = &global_live[i];
        if (!one->record) continue;
        const uint64_t object = pickupNow(one);
        if (!object) continue;
        const int holds = pickupHolds(object);
        if (holds < 0) continue;
        if (holds < one->made) {
            one->taken += one->made - holds;
            one->made = holds;
        }
        int band = 0;
        double by = 1;
        const int wanted = amountWanted(one->item, one->vanilla, one->random,
                                        mostMultipliedAmount, &band, &by);
        if (wanted == one->wanted) continue;
        int wants = wanted - one->taken;
        if (wants < 1) wants = 1;
        setPickupAmount(object, wants);
        one->wanted = wanted;
        one->made = wants;
    }
    InterlockedIncrement(&global_liveRefreshes);
}









struct PickupSite {
    const char* settle;
    int         hookAt;
    int         amountAt;
    int         itemAt;
    int         amountRegister;
    int         itemRegister;
    int         pickupRegister;
    const char* setter;
    int         setterAmountAt;
    int         flagAt;
    const char* animation;
    int         animationAt;
};

static const PickupSite partOneSite = {
    "41 89 8C 24 50 07 00 00 48 8D 8C 24 60 02 00 00 4D 89 B4 24 48 07 00 00",
    0, 4, 20, LOADER_REGISTER_RCX, LOADER_REGISTER_R14, LOADER_REGISTER_R12,
    "41 89 86 50 07 00 00 3B C8 74 07 41 88 9E D0 06 00 00",
    3, 14,
    "40 38 79 4C 0F 94 C0 41 88 84 24 ?? ?? ?? ?? 48 8B 81 98 00 00 00 "
    "49 89 84 24 ?? ?? ?? ?? E9",
    26
};

static const PickupSite partTwoSite = {
    "49 89 9F ?? ?? ?? ?? 41 89 97 ?? ?? ?? ?? 8B 44 24 ?? 41 89 87 ?? ?? ?? ??",
    7, 10, 3, LOADER_REGISTER_RDX, LOADER_REGISTER_RBX, LOADER_REGISTER_R15,
    "89 87 ?? ?? ?? ?? 3B C8 74 06 88 9F ?? ?? ?? ??",
    2, 12,
    "41 38 7D 4C 0F 94 C0 41 88 87 ?? ?? ?? ?? 49 8B 85 98 00 00 00 "
    "49 89 87 ?? ?? ?? ?? E9",
    24
};

static const char* const collectAnimationName = "collect";
static int global_animationAt = 0;

static const PickupSite* global_site = &partOneSite;

static int findAmountOffsets(uint64_t settle) {
    int32_t amountAt = 0, itemAt = 0;
    if (!readInt32(settle + global_site->amountAt, &amountAt)
        || !readInt32(settle + global_site->itemAt, &itemAt)) {
        amountAt = 0;
        itemAt = 0;
    }
    global_amountAt = amountAt;
    global_itemAt = itemAt;

    const uint64_t setter = onlyPlaceIn(global_site->setter);
    if (setter) {
        int32_t amountAgain = 0, flagAt = 0;
        if (!readInt32(setter + global_site->setterAmountAt, &amountAgain)
            || !readInt32(setter + global_site->flagAt, &flagAt)) {
            global_roundsShownFlagAt = 0;
        } else {
            global_roundsShownFlagAt = flagAt;
            if (amountAgain != global_amountAt) {
                writeLog("PICKUP the two places the game writes what a pickup "
                         "holds do not agree, so a standing pickup is left "
                         "alone");
                global_roundsShownFlagAt = 0;
            }
        }
    } else {
        writeLog("PICKUP the game's own way of setting a pickup's amount was "
                 "not found, so a standing pickup is left alone");
    }

    const uint64_t animation = onlyPlaceIn(global_site->animation);
    int32_t animationAt = 0;
    if (!animation
        || !readInt32(animation + global_site->animationAt, &animationAt)
        || animationAt <= 0 || animationAt > 0xFFFF)
        animationAt = 0;
    global_animationAt = animationAt;
    if (!animationAt)
        writeLog("PICKUP the place the game marks the pickup it shows in the "
                 "player's hand while a pickup is taken was not found, so that "
                 "pickup is multiplied like any other");
    return global_amountAt != 0 && global_itemAt != 0;
}

static int shownInHand(uint64_t object) {
    if (!global_animationAt) return 0;
    uint64_t animation = 0;
    LYING_GUARD_TRY { animation = *(volatile uint64_t*)(object + global_animationAt); }
    LYING_GUARD_EXCEPT { animation = 0; }
    return animation != 0 && animation == idOfName(collectAnimationName);
}

static volatile LONG global_pickupsSeen = 0;

static const char* plainNameOfId(uint64_t id) {
    const int i = itemOfId(id);
    return i >= 0 ? global_items[i].plain : "an item";
}

static void pickupSpawnAmount(void* registers, void* user) {
    (void)user;
    LYING_GUARD_TRY {
        const PickupSite* site = global_site;
        const uint64_t item = loaderHookRegister(registers, site->itemRegister);
        const int vanilla = (int)(int32_t)(uint32_t)loaderHookRegister(
            registers, site->amountRegister);
        const uint64_t object = loaderHookRegister(registers,
                                                   site->pickupRegister);
        InterlockedIncrement(&global_pickupsSeen);
        if (shownInHand(object)) return;

        const double random = normalFraction(pickupUniform(object, item));
        int band = 0;
        double by = 1;
        const int became = amountWanted(item, vanilla, random,
                                        mostMultipliedAmount, &band, &by);
        if (became != vanilla)
            loaderHookSetRegister(registers, site->amountRegister,
                                  (uint64_t)(uint32_t)(int32_t)became);

        rememberPickup(object, item, vanilla, became, random);
    } LYING_GUARD_EXCEPT { }
}






#define LYING_ITEM_MAP_COUNT    0x00
#define LYING_ITEM_MAP_IDS      0x08
#define LYING_ITEM_MAP_RECORDS  0x10
#define LYING_ITEM_ID           0x00
#define LYING_ITEM_NAME_TEXT    0x08
#define LYING_ITEM_CARRY_LIMIT  0x88
#define LYING_ITEM_SHOWS_COUNT  0x8E
#define LYING_ITEM_NO_COUNT     0x90
#define LYING_MAX_ITEMS         4096

#define LYING_ITEM_MAP_SYMBOL           0xA26521A3BC083B01ull
#define LYING_ITEM_MAP_MODULE           "t1x-player-inventory"
#define LYING_PART_TWO_ITEM_MAP_SYMBOL  0xB335765097974614ull
#define LYING_PART_TWO_ITEM_MAP_MODULE  "player-inventory"

static uint64_t    global_itemMapSymbol = LYING_ITEM_MAP_SYMBOL;
static const char* global_itemMapModule = LYING_ITEM_MAP_MODULE;

typedef const void* (*LookupInModuleFn)(uint64_t symbol, uint64_t module);
static LookupInModuleFn global_lookupInModule = nullptr;

static int readItemRecord(uint64_t key, uint64_t record,
                          char* nameOut, size_t nameSize) {
    uint64_t idInRecord = 0, nameText = 0;
    nameOut[0] = 0;
    if (record < LYING_SMALLEST_POINTER) return 0;
    if (!readQword(record + LYING_ITEM_ID, &idInRecord) || idInRecord != key) return 0;
    if (!readQword(record + LYING_ITEM_NAME_TEXT, &nameText)) return 0;
    copyText(nameOut, nameSize, nameText);
    if (!nameOut[0]) return 0;
    return idOfName(nameOut) == key;
}

static int readItemMap(uint64_t data, uint64_t* countOut,
                       uint64_t* idsOut, uint64_t* recordsOut) {
    uint64_t count = 0, ids = 0, records = 0;
    if (!readQword(data + LYING_ITEM_MAP_COUNT, &count)) return 0;
    if (!readQword(data + LYING_ITEM_MAP_IDS, &ids)) return 0;
    if (!readQword(data + LYING_ITEM_MAP_RECORDS, &records)) return 0;
    if (count == 0 || count > LYING_MAX_ITEMS) return 0;
    if (ids < LYING_SMALLEST_POINTER || records < LYING_SMALLEST_POINTER) return 0;

    for (uint64_t i = 0; i < count; ++i) {
        uint64_t key = 0, record = 0;
        char itemName[128];
        if (!readQword(ids + i * 8, &key)) return 0;
        if (!readQword(records + i * 8, &record)) return 0;
        if (!readItemRecord(key, record, itemName, sizeof(itemName))) return 0;
    }
    *countOut = count;
    *idsOut = ids;
    *recordsOut = records;
    return 1;
}




static uint64_t global_gameMapVariable = 0;
static int      global_gameMapLooked = 0;
static int      global_wroteIntoGameMap = 0;
static DWORD    global_lastMapTry = 0;

static uint64_t gameItemMapVariable() {
    if (global_gameMapLooked) return global_gameMapVariable;
    global_gameMapLooked = 1;

    uint8_t pattern[13];
    pattern[0] = 0x48;
    pattern[1] = 0xBA;
    for (int i = 0; i < 8; ++i)
        pattern[2 + i] = (uint8_t)((global_itemMapSymbol >> (i * 8)) & 0xFF);
    pattern[10] = 0x48;
    pattern[11] = 0x8D;
    pattern[12] = 0x0D;

    const uint64_t site = onlyPlaceOf(pattern, sizeof(pattern));
    if (!site) {
        writeLog("ITEMMAP the symbol, followed by the load of the game's "
                 "variable, does not stand exactly once in the game's code, so "
                 "the game's own item map variable was not found");
        return 0;
    }
    global_gameMapVariable = ripTarget(site + 10, 3, 7);
    if (!global_gameMapVariable)
        writeLog("ITEMMAP the load of the game's item map variable could not "
                 "be read, so the game's own variable was not found");
    return global_gameMapVariable;
}

static uint64_t itemMapNow(int* throughGame) {
    *throughGame = 0;
    uint64_t data = 0;
    const uint64_t variable = gameItemMapVariable();
    if (variable && readQword(variable, &data) && data >= LYING_SMALLEST_POINTER) {
        *throughGame = 1;
        return data;
    }
    if (!global_lookupInModule) return 0;
    const void* value = nullptr;
    LYING_GUARD_TRY {
        value = global_lookupInModule(global_itemMapSymbol,
                                      idOfName(global_itemMapModule));
    } LYING_GUARD_EXCEPT { value = nullptr; }
    data = 0;
    if (value) readQword((uint64_t)value, &data);
    return data >= LYING_SMALLEST_POINTER ? data : 0;
}
















#define LYING_INVENTORY_COUNT  0x00
#define LYING_INVENTORY_LIST   0x08
#define LYING_ENTRY_SIZE       0x38
#define LYING_ENTRY_ITEM       0x00
#define LYING_ENTRY_LIMIT      0x18
#define LYING_MAX_ENTRIES      72

static const uint8_t findEntryAnchor[] = {
    0x45,0x33,0xC0, 0x48,0x85,0xD2, 0x74,0x21,
    0x44,0x8B,0x09, 0x45,0x85,0xC9, 0x74,0x19,
    0x4C,0x8B,0x51,0x08, 0x41,0x8B,0xC0, 0x48,0x6B,0xC8,0x38,
    0x4A,0x39,0x14,0x11, 0x74,0x0C, 0x41,0xFF,0xC0, 0x45,0x3B,0xC1,
    0x72,0xEB, 0x83,0xC8,0xFF, 0xC3, 0x41,0x8B,0xC0, 0xC3
};
static const uint8_t entryLimitAnchor[] = {
    0x48,0x89,0x5C,0x24,0x08, 0x48,0x89,0x74,0x24,0x10, 0x57,
    0x48,0x83,0xEC,0x20, 0x8B,0x72,0x18, 0x48,0x8B,0xDA,
    0x48,0x8B,0x12, 0x48,0x8B,0xF9
};
static const uint8_t outerResolveAnchor[] = {
    0x48,0x83,0xEC,0x28, 0xE8,0x13,0x00,0x00,0x00, 0x48,0x85,0xC0,
    0x75,0x05, 0x48,0x83,0xC4,0x28, 0xC3,
    0x90, 0xC6,0x40,0x42,0x01, 0x90, 0xEB,0xF3
};
static const uint8_t inventoryOfAnchor[] = {
    0x48,0x83,0xEC,0x28, 0x48,0x8B,0x89,0xF8,0x2F,0x00,0x00,
    0x33,0xC0, 0x48,0x85,0xC9, 0x74,0x09, 0x48,0x8B,0x01,
    0xFF,0x90,0xD0,0x01,0x00,0x00, 0x48,0x83,0xC4,0x28, 0xC3
};

typedef void* (*InventoryOfFn)(void* player);
static InventoryOfFn global_inventoryOf = nullptr;
static uint64_t      global_playerHandle = 0;

static int findPlayerInventory() {
    if (!global_handlesKnown) return 0;
    const uint64_t findEntry = onlyPlaceOf(findEntryAnchor,
                                           sizeof(findEntryAnchor));
    const uint64_t entryLimit = onlyPlaceOf(entryLimitAnchor,
                                            sizeof(entryLimitAnchor));
    const uint64_t resolve = onlyPlaceOf(outerResolveAnchor,
                                         sizeof(outerResolveAnchor));
    if (!findEntry || !entryLimit || !resolve) {
        writeLog("INVENTORY the game's %s not found where expected, so a "
                 "changed carry limit reaches the items the player holds only "
                 "when a save is loaded",
                 !findEntry ? "search of the inventory was"
                 : !entryLimit ? "reading of an entry's carry limit was"
                               : "handle resolve was");
        return 0;
    }

    uint64_t handle = 0, inventoryOf = 0;
    int sites = 0, disagree = 0;
    if (global_textSize < 20) return 0;
    LYING_GUARD_TRY {
        const uint8_t* text = (const uint8_t*)global_textBase;
        const uint64_t last = global_textSize - 20;
        for (uint64_t at = 0; at <= last; ++at) {
            if (text[at] != 0x48 || text[at + 1] != 0x8D || text[at + 2] != 0x0D
                || text[at + 7] != 0xE8 || text[at + 12] != 0x48
                || text[at + 13] != 0x8B || text[at + 14] != 0xC8
                || text[at + 15] != 0xE8) continue;
            int32_t d1 = 0, d2 = 0, d3 = 0;
            memcpy(&d1, text + at + 3, 4);
            memcpy(&d2, text + at + 8, 4);
            memcpy(&d3, text + at + 16, 4);
            const uint64_t here = global_textBase + at;
            if (here + 12 + (int64_t)d2 != resolve) continue;
            const uint64_t called = here + 20 + (int64_t)d3;
            if (called < global_textBase
                || called + sizeof(inventoryOfAnchor)
                       > global_textBase + global_textSize
                || memcmp((const void*)called, inventoryOfAnchor,
                          sizeof(inventoryOfAnchor)) != 0) continue;
            const uint64_t variable = here + 7 + (int64_t)d1;
            if (!sites) { handle = variable; inventoryOf = called; }
            else if (variable != handle) ++disagree;
            ++sites;
        }
    } LYING_GUARD_EXCEPT { sites = 0; }

    if (!sites || disagree) {
        writeLog("INVENTORY %s, so a changed carry limit reaches the items "
                 "the player holds only when a save is loaded",
                 !sites ? "no place in the game's code reads the player's "
                          "handle the way expected"
                        : "the places that read the player's handle do not "
                          "agree on where it is");
        return 0;
    }
    global_playerHandle = handle;
    global_inventoryOf = (InventoryOfFn)inventoryOf;
    return 1;
}




static const uint8_t countShownAnchor[] = {
    0x45,0x33,0xD2, 0x44,0x8A,0x4C,0x24,0x61, 0x45,0x8A,0xC5,
    0x41,0x8B,0xD2, 0x48,0x8B,0xCD, 0xE8
};
#define LYING_COUNT_SHOWN_HOOK  3
#define LYING_ENTRY_HELD        0x10

static const char* const setItemCountSignature =
    "void __cdecl Hud2::HealthAndAmmo::SetItemCount(int,bool,bool)";

typedef int (*EntryLimitFn)(void* inventory, void* entry);
static EntryLimitFn global_entryLimit = nullptr;

static void countShown(void* registers, void* user) {
    (void)user;
    const int at = itemOfId(loaderHookRegister(registers, LOADER_REGISTER_RBX));
    if (at < 0 || global_items[at].quartered || !global_entryLimit) return;
    const uint64_t item = global_setting[at].id;
    const uint64_t inventory = loaderHookRegister(registers, LOADER_REGISTER_R15);
    if (inventory < LYING_SMALLEST_POINTER || inventory > LYING_LARGEST_POINTER) return;
    LYING_GUARD_TRY {
        const uint32_t count = *(volatile uint32_t*)(inventory + LYING_INVENTORY_COUNT);
        const uint64_t list = *(volatile uint64_t*)(inventory + LYING_INVENTORY_LIST);
        if (count > LYING_MAX_ENTRIES || list < LYING_SMALLEST_POINTER
            || list > LYING_LARGEST_POINTER) return;
        for (uint32_t i = 0; i < count; ++i) {
            const uint64_t entry = list + (uint64_t)i * LYING_ENTRY_SIZE;
            if (*(volatile uint64_t*)(entry + LYING_ENTRY_ITEM) != item) continue;
            const int limit = global_entryLimit((void*)inventory, (void*)entry);
            const uint32_t held = *(volatile uint32_t*)(entry + LYING_ENTRY_HELD);
            loaderHookSetRegister(registers, LOADER_REGISTER_R10,
                                  limit > 1 ? (uint64_t)held : 0);
            return;
        }
    } LYING_GUARD_EXCEPT { }
}

static void showCountsByLimit() {
    const uint64_t anchor = onlyPlaceOf(countShownAnchor,
                                        sizeof(countShownAnchor));
    const uint64_t entryLimit = onlyPlaceOf(entryLimitAnchor,
                                            sizeof(entryLimitAnchor));
    const uint64_t setItemCount = loaderFindFunction(
        "Hud2::HealthAndAmmo::SetItemCount", setItemCountSignature);
    if (!anchor || !entryLimit || !setItemCount) {
        writeLog("COUNT the %s not found where expected, so the HUD shows "
                 "counts the way the game decides",
                 !anchor ? "place the HUD chooses the count shown was"
                 : !entryLimit ? "reading of an entry's carry limit was"
                               : "HUD's SetItemCount was");
        return;
    }
    int32_t offset = 0;
    memcpy(&offset, (const void*)(anchor + sizeof(countShownAnchor)), 4);
    const uint64_t called = anchor + sizeof(countShownAnchor) + 4
                          + (int64_t)offset;
    if (called != setItemCount) {
        writeLog("COUNT the call where the HUD chooses the count shown is not "
                 "to the HUD's SetItemCount, so the HUD shows counts the way "
                 "the game decides");
        return;
    }
    global_entryLimit = (EntryLimitFn)entryLimit;
    if (!loaderHookAddress("hud_item_count", anchor + LYING_COUNT_SHOWN_HOOK,
                           countShown, nullptr))
        writeLog("COUNT the count the HUD shows could not be hooked");
}

static uint64_t playerInventory() {
    if (!global_inventoryOf || !global_playerHandle) return 0;
    const uint64_t player = processOfHandle(global_playerHandle);
    if (!player) return 0;

    uint64_t inventory = 0;
    LYING_GUARD_TRY { inventory = (uint64_t)global_inventoryOf((void*)player); }
    LYING_GUARD_EXCEPT { inventory = 0; }
    if (inventory < LYING_SMALLEST_POINTER || inventory > LYING_LARGEST_POINTER) return 0;
    return inventory;
}

static uint64_t      global_limitRecord[mostItems];
static int           global_originalLimit[mostItems];
static int           global_originalKnown[mostItems];
static volatile LONG global_limitChanged[mostItems];
static volatile LONG global_limitWithBonus[mostItems];

static int leftToGame(int i) {
    const ItemSetting* s = &global_setting[i];
    return !s->limitFromGroup && s->limit == global_items[i].vanilla
        && s->bonus == global_items[i].vanillaBonus;
}

static void writeHeldLimits(const int* toWrite, const uint32_t* wanted) {
    const uint64_t inventory = playerInventory();
    if (!inventory) return;

    uint32_t count = 0;
    uint64_t list = 0;
    LYING_GUARD_TRY {
        count = *(volatile uint32_t*)(inventory + LYING_INVENTORY_COUNT);
        list = *(volatile uint64_t*)(inventory + LYING_INVENTORY_LIST);
    } LYING_GUARD_EXCEPT { count = 0; list = 0; }
    if (!count || count > LYING_MAX_ENTRIES
        || list < LYING_SMALLEST_POINTER || list > LYING_LARGEST_POINTER) return;

    for (uint32_t i = 0; i < count; ++i) {
        const uint64_t entry = list + (uint64_t)i * LYING_ENTRY_SIZE;
        LYING_GUARD_TRY {
            const uint64_t id = *(volatile uint64_t*)(entry + LYING_ENTRY_ITEM);
            const int at = itemOfId(id);
            if (at >= 0 && toWrite[at]) {
                volatile uint32_t* where =
                    (volatile uint32_t*)(entry + LYING_ENTRY_LIMIT);
                if (*where != wanted[at]) *where = wanted[at];
            }
        } LYING_GUARD_EXCEPT {
            writeLog("LIMIT entry %u of the player's inventory could not be "
                     "written", i);
            break;
        }
    }
}

static int writeRecordLimit(uint64_t record, uint32_t limit) {
    int ok = 0;
    LYING_GUARD_TRY {
        uint32_t* where = (uint32_t*)(record + LYING_ITEM_CARRY_LIMIT);
        if (*where == limit) {
            ok = 1;
        } else {
            DWORD was = 0;
            if (VirtualProtect(where, 4, PAGE_READWRITE, &was)) {
                *where = limit;
                VirtualProtect(where, 4, was, &was);
                ok = 1;
            }
        }
    } LYING_GUARD_EXCEPT { ok = 0; }
    return ok;
}

static int global_limitsDone = 0;

static int setCarryLimits() {
    if (global_limitsDone) return 1;
    if (!global_lookupInModule) return 0;

    int throughGame = 0;
    const uint64_t data = itemMapNow(&throughGame);
    if (!data) return 0;

    uint64_t count = 0, ids = 0, records = 0;
    if (!readItemMap(data, &count, &ids, &records)) return 0;

    int      toWrite[mostItems] = {};
    uint32_t wanted[mostItems] = {};
    for (uint64_t i = 0; i < count; ++i) {
        uint64_t key = 0, record = 0;
        if (!readQword(ids + i * 8, &key)) break;
        if (!readQword(records + i * 8, &record)) break;
        const int at = itemOfId(key);
        if (at < 0) continue;

        if (record != global_limitRecord[at]) {
            int32_t limit = 0;
            if (!readInt32(record + LYING_ITEM_CARRY_LIMIT, &limit)) continue;
            const int moved = global_limitChanged[at]
                           && limit == global_limitWithBonus[at];
            global_limitRecord[at] = record;
            if (!moved) global_originalLimit[at] = limit;
            global_originalKnown[at] = 1;
        }

        const int giveBack = leftToGame(at);
        if (giveBack) {
            if (!global_limitChanged[at]) continue;
            wanted[at] = (uint32_t)global_originalLimit[at];
        } else {
            const int whole = global_setting[at].limit;
            wanted[at] = global_items[at].quartered
                       ? (uint32_t)(whole * 4) : (uint32_t)whole;
        }
        if (!writeRecordLimit(record, wanted[at])) {
            writeLog("LIMIT %s could not be written", global_items[at].plain);
            continue;
        }
        toWrite[at] = 1;
        InterlockedExchange(&global_limitWithBonus[at],
                            giveBack ? 0 : (LONG)wanted[at]);
        InterlockedExchange(&global_limitChanged[at], giveBack ? 0 : 1);
    }
    writeHeldLimits(toWrite, wanted);
    if (throughGame) global_wroteIntoGameMap = 1;
    global_limitsDone = 1;
    return 1;
}















static const char* const newEntryPattern =
    "48 85 C0 0F 84 ?? ?? ?? ?? 8B 80 88 00 00 00 ?? ?? ?? ?? ?? ?? ?? 48 85 "
    "F6 0F 84 ?? ?? ?? ?? E9";
static const int newEntryHookAt = 0x0F;
static const char* const newEntryStore = "89 84 24 ?? ?? 00 00";
static const char* const newEntryHooked = "E9 ?? ?? ?? ?? 90 90";
static const char* const giveItemOpeningPattern =
    "48 89 74 24 20 57 41 54 41 55 41 56 41 57 48 81 EC 80 02 00 00 C5 F8 29 "
    "B4 24 70 02 00 00 48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 84 24 60 02 00 00 "
    "49 8B F9 41 8B C0 89 44 24 44 48 8B DA 4C 8B F9";
static const uint64_t giveItemFarthest = 0x1000;
static const char* const partTwoEntryLimitPattern =
    "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 8B 7A 18 48 8B C1 48 8B 1A "
    "33 F6 8B CE 4C 8B 40 10 4D 85 C0 74 1A 8B 50 18 85 D2 74 13 49 8B 40 08 "
    "48 85 C0 74 0A 39 90 94 00 00 00 48 0F 44 C8 E8";
static const char* const partTwoFindEntryPattern =
    "48 85 D2 74 21 44 8B 09 33 C0 45 85 C9 74 17 4C 8B 51 08 8B C8 4C 6B C1 "
    "38 4B 39 14 10 74 0C FF C0 41 3B C1 72 ED B8 FF FF FF FF C3";
static const char* const partTwoInventoryOfPattern =
    "48 8B 89 C8 2E 00 00 48 85 C9 74 0A 48 8B 01 48 FF A0 D0 01 00 00 33 C0 "
    "C3";
static const char* const upgradePurchasedPattern =
    "33 C0 4C 8D 0D ?? ?? ?? ?? 84 D2 49 BA 74 A5 A8 BD 44 0B F1 43 4C 8B C1 "
    "49 8B D2 4C 0F 45 C8 48 8D 0D ?? ?? ?? ?? E9";

static const DWORD limitsCheckMilliseconds = 100u;

typedef unsigned char (*UpgradePurchasedFn)(uint64_t upgrade,
                                            unsigned char purchasedOnly);
static UpgradePurchasedFn global_upgradePurchased = nullptr;

static volatile LONG global_partTwoLimitsFound = 0;


static uint64_t      global_partTwoItemMap = 0;
static int           global_limitWriteFailed[mostItems];
static DWORD         global_lastPartTwoLimitsAt = 0;

static int baseFor(int i, uint64_t inventory, int* base, int* gameBonus) {
    const ItemSetting* s = &global_setting[i];
    const int fromGroup = s->limitFromGroup;
    const uint64_t upgrade = s->upgradeId;
    int purchased = 0, bonus = 0;
    LYING_GUARD_TRY {
        if (upgrade && !fromGroup)
            purchased = (global_upgradePurchased(upgrade, 1) & 1) != 0;
        if (inventory) {
            uint64_t probe[LYING_ENTRY_SIZE / 8] = {};
            probe[LYING_ENTRY_ITEM / 8] = s->id;
            bonus = global_entryLimit((void*)inventory, probe);
        }
    } LYING_GUARD_EXCEPT { return 0; }
    int whole = s->limit + (purchased ? s->bonus : 0);
    const int most = global_items[i].quartered ? mostQuarteredLimit : 9999;
    if (whole > most) whole = most;
    int wanted = (global_items[i].quartered ? whole * 4 : whole) - bonus;
    if (wanted < 1) wanted = 1;
    *base = wanted;
    *gameBonus = bonus;
    return 1;
}

static uint64_t entryOfItem(uint64_t list, uint32_t count, uint64_t id) {
    for (uint32_t k = 0; k < count; ++k) {
        const uint64_t entry = list + (uint64_t)k * LYING_ENTRY_SIZE;
        uint64_t item = 0;
        if (!readQword(entry + LYING_ENTRY_ITEM, &item)) return 0;
        if (item == id) return entry;
    }
    return 0;
}

static int writeEntryLimit(uint64_t entry, uint32_t limit) {
    int ok = 0;
    LYING_GUARD_TRY {
        volatile uint32_t* where = (volatile uint32_t*)(entry + LYING_ENTRY_LIMIT);
        if (*where != limit) *where = limit;
        ok = 1;
    } LYING_GUARD_EXCEPT { ok = 0; }
    return ok;
}

static void newEntryLimit(void* registers, void* user) {
    (void)user;
    const int i = itemOfId(loaderHookRegister(registers, LOADER_REGISTER_RBX));
    if (i < 0) return;
    int base = 0, bonus = 0;
    if (leftToGame(i)) {
        if (!global_limitChanged[i] || !global_originalKnown[i]) return;
        base = global_originalLimit[i];
    } else {
        const uint64_t inventory = loaderHookRegister(registers, LOADER_REGISTER_R15);
        if (inventory < LYING_SMALLEST_POINTER || inventory > LYING_LARGEST_POINTER
            || !baseFor(i, inventory, &base, &bonus)) return;
        InterlockedExchange(&global_limitChanged[i], 1);
    }
    loaderHookSetRegister(registers, LOADER_REGISTER_RAX, (uint64_t)(uint32_t)base);
}

static void setPartTwoLimits(int now) {
    const DWORD tick = GetTickCount();
    if (!now && tick - global_lastPartTwoLimitsAt < limitsCheckMilliseconds)
        return;
    global_lastPartTwoLimitsAt = tick;

    int any = 0;
    for (int i = 0; i < global_itemCount && !any; ++i)
        any = !leftToGame(i) || global_limitChanged[i];
    if (!any) return;

    int throughGame = 0;
    const uint64_t data = itemMapNow(&throughGame);
    if (!data) return;
    if (data != global_partTwoItemMap) {
        uint64_t count = 0, ids = 0, records = 0;
        if (!readItemMap(data, &count, &ids, &records)) return;
        for (int i = 0; i < global_itemCount; ++i) global_limitRecord[i] = 0;
        for (uint64_t k = 0; k < count; ++k) {
            uint64_t key = 0, record = 0;
            int32_t limit = 0;
            if (!readQword(ids + k * 8, &key)
                || !readQword(records + k * 8, &record)) break;
            const int at = itemOfId(key);
            if (at < 0 || !readInt32(record + LYING_ITEM_CARRY_LIMIT, &limit))
                continue;
            global_limitRecord[at] = record;
            if (!global_originalKnown[at] || !global_limitChanged[at]) {
                global_originalLimit[at] = limit;
                global_originalKnown[at] = 1;
            }
        }
        global_partTwoItemMap = data;
    }

    const uint64_t inventory = playerInventory();
    uint32_t count = 0;
    uint64_t list = 0;
    if (inventory) {
        LYING_GUARD_TRY {
            count = *(volatile uint32_t*)(inventory + LYING_INVENTORY_COUNT);
            list = *(volatile uint64_t*)(inventory + LYING_INVENTORY_LIST);
        } LYING_GUARD_EXCEPT { count = 0; list = 0; }
        if (count > LYING_MAX_ENTRIES || list < LYING_SMALLEST_POINTER
            || list > LYING_LARGEST_POINTER) count = 0;
    }

    for (int i = 0; i < global_itemCount; ++i) {
        const uint64_t record = global_limitRecord[i];
        uint64_t named = 0;
        if (!record || !readQword(record + LYING_ITEM_ID, &named)
            || named != global_setting[i].id) continue;

        const int giveBack = leftToGame(i);
        int base = 0, bonus = 0;
        if (giveBack) {
            if (!global_limitChanged[i] || !global_originalKnown[i]) continue;
            base = global_originalLimit[i];
        } else if (!baseFor(i, inventory, &base, &bonus)) {
            continue;
        }

        const uint64_t entry = entryOfItem(list, count, global_setting[i].id);
        if (!writeRecordLimit(record, (uint32_t)base)
            || (entry && !writeEntryLimit(entry, (uint32_t)base))) {
            if (!global_limitWriteFailed[i]) {
                global_limitWriteFailed[i] = 1;
                writeLog("LIMIT the carry limit of %s could not be written",
                         global_items[i].plain);
            }
            continue;
        }
        InterlockedExchange(&global_limitWithBonus[i],
                            giveBack ? 0 : (LONG)(base + bonus));
        if (!giveBack)
            InterlockedExchange(&global_limitChanged[i], 1);
        else if (inventory)
            InterlockedExchange(&global_limitChanged[i], 0);
    }
}

static void findPartTwoLimits() {
    const uint64_t handle = partTwoPlayerHandle();
    int inventoryOfPlaces = 0;
    const uint64_t inventoryOf = firstPlaceIn(partTwoInventoryOfPattern,
                                              &inventoryOfPlaces);
    const uint64_t findEntry = onlyPlaceIn(partTwoFindEntryPattern);
    const uint64_t entryLimit = onlyPlaceIn(partTwoEntryLimitPattern);
    const uint64_t purchased = onlyPlaceIn(upgradePurchasedPattern);
    const uint64_t opening = onlyPlaceIn(giveItemOpeningPattern);
    const uint64_t found = onlyPlaceIn(newEntryPattern);
    const uint64_t site = found ? found + newEntryHookAt : 0;
    const int mapFound = gameItemMapVariable() != 0
                      || global_lookupInModule != nullptr;

    const char* missing =
        !handle ? "reading of the player's handle was"
        : !inventoryOf || inventoryOfPlaces > 2
            ? "function that answers the player's inventory was"
        : !findEntry ? "search of the inventory was"
        : !entryLimit ? "reading of an entry's carry limit was"
        : !purchased ? "test of an upgrade was"
        : !opening || !site || site <= opening
          || site - opening > giveItemFarthest
          || (!codeHolds(site, newEntryStore)
              && !codeHolds(site, newEntryHooked))
            ? "place a new entry's carry limit is set was"
        : !mapFound ? "item map was"
        : nullptr;
    if (missing) {
        writeLog("LIMIT the game's %s not found where expected, so the carry "
                 "limits are left as the game has them", missing);
        return;
    }
    global_playerHandle = handle;
    global_inventoryOf = (InventoryOfFn)inventoryOf;
    global_entryLimit = (EntryLimitFn)entryLimit;
    global_upgradePurchased = (UpgradePurchasedFn)purchased;
    if (!loaderHookAddress("new_entry_carry_limit", site, newEntryLimit,
                           nullptr)) {
        writeLog("LIMIT the place a new entry's carry limit is set could not "
                 "be hooked, so the carry limits are left as the game has "
                 "them");
        return;
    }
    InterlockedExchange(&global_partTwoLimitsFound, 1);
}























struct IngredientPromptSite {
    const char* gate;
    int         gateHookAt;
    int         gateCountAt;
    int         gateRecordAt;
    int         gateShowAt;
    int         gateFullAt;
    const char* ring;
    int         ringCountAt;
    const char* ringLookup;
    int         ringLookupHandleAt;
    int         ringLookupIdAt;
    int         ringLookupKindAt;
    const char* textLookup;
    int         textLookupHandleAt;
    int         textLookupIdAt;
    const char* recordLookup;
    int         recordLookupItemAt;
    int         recordLookupRecordAt;
    const char* targetLookup;
    int         targetLookupHandleAt;
    int         targetLookupIdAt;
    const char* numberFormat;
    int         numberFormatIconAt;
    int         numberFormatCountAt;
    int         numberFormatHookAt;
    int         numberFormatCallAt;
    int         numberFormatIdFirst;
    const char* document;
};

static const IngredientPromptSite partOnePromptSite = {
    "48 8B 45 ?? 48 8B 4D 18 48 85 C9 0F 84 ?? ?? ?? ?? 44 39 93 ?? ?? ?? ?? "
    "0F 8C ?? ?? ?? ?? 44 38 93 ?? ?? ?? ?? 0F 84 ?? ?? ?? ?? 48 85 C0 74 ?? "
    "83 B8 88 00 00 00 01 0F 8E ?? ?? ?? ?? 44 38 55 ?? 0F 85 ?? ?? ?? ?? "
    "48 85 C0 74 ?? 83 B8 90 00 00 00 01 0F 84",
    17, 20, 3, 33, 64,
    "48 8B 8D C0 00 00 00 48 85 C9 74 ?? 48 8B 01 41 B1 0C C5 F8 57 C0 "
    "C5 FA 2A 83 ?? ?? ?? ?? C5 FA 59 0D",
    26,
    "48 8D 8B ?? ?? ?? ?? 48 89 45 70 E8 ?? ?? ?? ?? 8B 8B ?? ?? ?? ?? "
    "48 89 85 C0 00 00 00",
    3, 0, 18,
    "83 F9 03 74 ?? 44 38 5D 01 75 ?? 4C 89 5D 18 EB ?? 48 8D 8B ?? ?? ?? ?? "
    "E8 ?? ?? ?? ?? 48 89 45 18",
    20, 0,
    "48 8B 8B ?? ?? ?? ?? 33 D2 E8 ?? ?? ?? ?? 45 33 D2 48 89 45 ?? 48 85 C0 "
    "0F 84 ?? ?? ?? ?? 83 B8 90 00 00 00 01",
    3, 20,
    "41 BA 08 00 00 00 4C 8D 8B ?? ?? ?? ?? 48 8D 95 E0 00 00 00 49 8B C9 "
    "C5 F8 77 E8",
    9, 0,
    "48 8B 5D ?? 33 C0 45 33 C9 89 44 24 20 45 33 C0 8B 93 ?? ?? ?? ?? E8",
    3, 18, 16, 22, 1,
    "PICKUP_INGREDIENT_DOCUMENT"
};

static const IngredientPromptSite partTwoPromptSite = {
    "48 8B 45 ?? 48 8B 4D 08 48 85 C9 0F 84 ?? ?? ?? ?? 83 BB ?? ?? ?? ?? 00 "
    "0F 8C ?? ?? ?? ?? 80 BB ?? ?? ?? ?? 00 0F 84 ?? ?? ?? ?? 48 85 C0 74 ?? "
    "83 B8 88 00 00 00 01 0F 8E ?? ?? ?? ?? 80 7D ?? 00 0F 85 ?? ?? ?? ?? "
    "48 85 C0 74 ?? 83 B8 90 00 00 00 01 74",
    17, 19, 3, 32, 63,
    "48 8B 85 C0 00 00 00 48 85 C0 74 ?? 48 8B 00 48 8B 98 C8 03 00 00 "
    "48 8B 45 28 8B 88 ?? ?? ?? ?? E8",
    28,
    "48 8B 83 ?? ?? ?? ?? 48 85 C0 74 ?? 8B 8B ?? ?? ?? ?? 85 C9 74 ?? "
    "48 8B 40 08 48 85 C0 74 ?? 39 88 94 00 00 00 75 ?? 48 89 85 C0 00 00 00 "
    "90 C6 40 32 01 90 8B 83 ?? ?? ?? ?? 85 C0 75",
    3, 14, 54,
    "83 F8 03 74 ?? 44 38 4D 00 75 ?? 4C 89 4D 08 EB ?? 4C 89 4D 08 "
    "48 8B 83 ?? ?? ?? ?? 48 85 C0 74 ?? 8B 8B ?? ?? ?? ?? 85 C9 74 ?? "
    "48 8B 40 08 48 85 C0 74 ?? 39 88 94 00 00 00 75 ?? 90 C6 40 32 01 90 "
    "48 89 45 08",
    24, 35,
    "33 D2 48 8B 8B ?? ?? ?? ?? C5 F8 77 E8 ?? ?? ?? ?? 48 89 45 ?? 48 85 C0 "
    "74 ?? 83 B8 90 00 00 00 01",
    5, 20,
    "4C 8B 83 ?? ?? ?? ?? 4C 8D 1D ?? ?? ?? ?? 49 8B CB 4C 8D 15 ?? ?? ?? ?? "
    "4D 85 C0 74 ?? 8B 93 ?? ?? ?? ?? 85 D2 74 ?? 49 8B 40 08 48 85 C0 74 ?? "
    "39 90 94 00 00 00",
    3, 31,
    "48 8B 5D 08 C6 44 24 28 01 33 C0 89 44 24 20 45 33 C9 45 33 C0 "
    "48 8B 45 ?? 8B 90 ?? ?? ?? ?? 48 B9 6F D9 76 7E 16 38 07 EF E8",
    24, 27, 25, 41, 0,
    "PART_TWO_PICKUP_INGREDIENT_DOCUMENT"
};

static const IngredientPromptSite* global_promptSite = &partOnePromptSite;

static uint64_t global_promptGate = 0;

static const char* const partTwoGateCompare = "83 BB ?? ?? ?? ?? 00";

static const int resourceKind = 3;

static const int handleIdAt = 8;

static const int requestKindBeforeCount = 0x60;
static const int requestTargetBeforeCount = 0x58;
static const int requestItemBeforeCount = 8;

static const char* const ingredientPromptName =
    "hud-interactable/pickup-ingredient";

static int global_promptCountAt = 0;
static int global_promptShowAt = 0;
static int global_promptKindAt = 0;
static int global_promptTargetAt = 0;
static int global_promptItemAt = 0;
static int global_promptCountTextAt = 0;
static int global_promptRingAt = 0;
static int global_promptIconFrameAt = 0;
static int global_promptRecordAt = 0;
static int global_promptFullAt = 0;

static const char* const singleNumberName = "SINGLE_NUMBER";
static const char* const numberPlusDecimalName = "NUMBER_PLUS_DECIMAL";

static const int quarterHundredths = 25;

static int withoutTrailingZeros(int hundredths) {
    while (hundredths && hundredths % 10 == 0) hundredths /= 10;
    return hundredths;
}

static int numberShown(int quarters, int numbered, int* ringQuarters,
                       int* decimals) {
    *ringQuarters = quarters;
    *decimals = 0;
    if (!numbered || quarters <= 4) return -1;
    *ringQuarters = quarters - 4 * ((quarters - 1) / 4);
    *decimals = withoutTrailingZeros((quarters % 4) * quarterHundredths);
    return quarters / 4;
}

static int pickupChanged(uint64_t record, uint32_t id, uint64_t item) {
    if (!record || !id) return 0;
    const LONG count = global_liveCount;
    for (LONG i = 0; i < count; ++i) {
        const LivePickup* one = &global_live[i];
        if (one->record != record || one->id != id || one->item != item)
            continue;
        return one->wanted != one->vanilla;
    }
    return 0;
}

static uint64_t widgetOfHandle(uint64_t address) {
    uint64_t record = 0;
    uint32_t id = 0;
    LYING_GUARD_TRY {
        record = *(volatile uint64_t*)address;
        id = *(volatile uint32_t*)(address + handleIdAt);
    } LYING_GUARD_EXCEPT { return 0; }
    return processOf(record, id);
}

static volatile LONG global_promptDocumentGiven = 0;



struct PendingRing {
    volatile LONG64 icon;
    volatile LONG   quarters;
    volatile LONG   decimals;
};
static const int mostPendingRings = 64;
static PendingRing global_pendingRings[mostPendingRings];

static PendingRing* pendingRingFor(uint64_t icon) {
    for (int i = 0; i < mostPendingRings; ++i)
        if ((uint64_t)global_pendingRings[i].icon == icon)
            return &global_pendingRings[i];
    for (int i = 0; i < mostPendingRings; ++i)
        if (InterlockedCompareExchange64(&global_pendingRings[i].icon,
                                         (LONG64)icon, 0) == 0)
            return &global_pendingRings[i];
    return nullptr;
}

static LONG pendingDecimalsOf(uint64_t icon) {
    if (!icon) return 0;
    for (int i = 0; i < mostPendingRings; ++i)
        if ((uint64_t)global_pendingRings[i].icon == icon)
            return global_pendingRings[i].decimals;
    return 0;
}

static void wholeItemsAtGate(void* registers, void* user) {
    (void)user;
    if (!global_promptDocumentGiven) return;
    const uint64_t frame = loaderHookRegister(registers, LOADER_REGISTER_RBP);
    LYING_GUARD_TRY {
        const uint64_t icon =
            *(volatile uint64_t*)(frame + global_promptIconFrameAt);
        if (icon < LYING_SMALLEST_POINTER || icon > LYING_LARGEST_POINTER
            || icon != loaderHookRegister(registers, LOADER_REGISTER_RBX))
            return;
        if (!widgetOfHandle(icon + global_promptRingAt)
            || !widgetOfHandle(icon + global_promptCountTextAt))
            return;

        volatile int32_t* count = (volatile int32_t*)(icon + global_promptCountAt);
        const int quarters = *count;
        const uint64_t record = *(volatile uint64_t*)(frame + global_promptRecordAt);
        const int gateShows =
            *(volatile uint8_t*)(icon + global_promptShowAt) != 0
            && !*(volatile uint8_t*)(frame + global_promptFullAt)
            && (!record
                || (*(volatile int32_t*)(record + LYING_ITEM_CARRY_LIMIT) > 1
                    && *(volatile int32_t*)(record + LYING_ITEM_NO_COUNT) != 1));
        const uint64_t item = *(volatile uint64_t*)(icon + global_promptItemAt);
        const int at = itemOfId(item);
        const uint64_t target = icon + global_promptTargetAt;
        const int numbered =
            gateShows && at >= 0 && global_items[at].quartered
            && *(volatile int32_t*)(icon + global_promptKindAt) == resourceKind
            && pickupChanged(*(volatile uint64_t*)target,
                             *(volatile uint32_t*)(target + handleIdAt), item);
        int ringQuarters = quarters, decimals = 0;
        const int whole = numberShown(quarters, numbered, &ringQuarters,
                                      &decimals);
        PendingRing* pending = pendingRingFor(icon);
        if (!pending) {
            *count = -1;
            return;
        }
        pending->quarters = ringQuarters;
        pending->decimals = decimals;
        *count = whole;
    } LYING_GUARD_EXCEPT { }
}

static uint64_t global_singleNumberId = 0;
static uint64_t global_numberPlusDecimalId = 0;

static thread_local LONG global_decimalsForCall = 0;

static void writeDecimals(void* registers, LONG decimals) {
    if (loaderHookRegister(registers, LOADER_REGISTER_RCX) != global_singleNumberId)
        return;
    loaderHookSetRegister(registers, LOADER_REGISTER_RCX, global_numberPlusDecimalId);
    loaderHookSetRegister(registers, LOADER_REGISTER_R8, (uint64_t)(uint32_t)decimals);
}

static void decimalsAtNumber(void* registers, void* user) {
    (void)user;
    if (!global_promptDocumentGiven) return;
    const uint64_t frame = loaderHookRegister(registers, LOADER_REGISTER_RBP);
    LONG decimals = 0;
    LYING_GUARD_TRY {
        decimals = pendingDecimalsOf(
            *(volatile uint64_t*)(frame + global_promptIconFrameAt));
    } LYING_GUARD_EXCEPT { decimals = 0; }
    if (decimals <= 0) return;
    if (global_promptSite->numberFormatIdFirst)
        writeDecimals(registers, decimals);
    else
        global_decimalsForCall = decimals;
}

static void decimalsAtFormatter(void* registers, void* user) {
    (void)user;
    const LONG decimals = global_decimalsForCall;
    if (decimals <= 0) return;
    global_decimalsForCall = 0;
    writeDecimals(registers, decimals);
}

static void quartersAtRing(void* registers, void* user) {
    (void)user;
    if (!global_promptDocumentGiven) return;
    const uint64_t frame = loaderHookRegister(registers, LOADER_REGISTER_RBP);
    LYING_GUARD_TRY {
        const uint64_t icon =
            *(volatile uint64_t*)(frame + global_promptIconFrameAt);
        if (!icon) return;
        for (int i = 0; i < mostPendingRings; ++i) {
            PendingRing* pending = &global_pendingRings[i];
            if ((uint64_t)pending->icon != icon) continue;
            const LONG quarters = pending->quarters;
            if (InterlockedCompareExchange64(&pending->icon, 0, (LONG64)icon)
                == (LONG64)icon)
                *(volatile int32_t*)(icon + global_promptCountAt) = quarters;
            return;
        }
    } LYING_GUARD_EXCEPT { }
}




static const char* const parseDataSignature =
    "class jdom::Static::ValuePtr __cdecl jdom::ParseData(const char *,"
    "unsigned __int64,class HeapAllocator *)";
static const char* const loadAnimationsSignature =
    "void __cdecl Gui2::WidgetFile::LoadAnimations(class jdom::Static::ValuePtr)";

typedef void (*ParseDataFn)(void* slot, const char* text, uint64_t length,
                            void* allocator);

static const uint64_t readerSearchBack = 0x8000;

static int callSitesOf(uint64_t target, uint64_t* sites, int room) {
    if (!global_textBase || global_textSize < 5 || !target) return 0;
    const uint8_t* text = (const uint8_t*)global_textBase;
    int count = 0;
    LYING_GUARD_TRY {
        for (uint64_t i = 0; i + 5 <= global_textSize && count < room; ++i) {
            if (text[i] != 0xE8) continue;
            int32_t relative = 0;
            memcpy(&relative, text + i + 1, 4);
            const uint64_t site = global_textBase + i;
            if ((uint64_t)((int64_t)site + 5 + relative) != target) continue;
            sites[count++] = site;
        }
    } LYING_GUARD_EXCEPT { count = 0; }
    return count;
}

static uint64_t soleCallSite(uint64_t target) {
    uint64_t sites[2];
    return callSitesOf(target, sites, 2) == 1 ? sites[0] : 0;
}

static uint64_t functionStartBefore(uint64_t site) {
    uint64_t start = 0;
    LYING_GUARD_TRY {
        for (uint64_t at = site; at >= global_textBase + 2
                                 && site - at < readerSearchBack; --at) {
            if (*(const uint8_t*)(at - 1) == 0xCC
                && *(const uint8_t*)(at - 2) == 0xCC) {
                start = at;
                break;
            }
        }
    } LYING_GUARD_EXCEPT { start = 0; }
    return start;
}

static uint64_t findWidgetFileReader() {
    const uint64_t animations = loaderFindFunction(
        "Gui2::WidgetFile::LoadAnimations", loadAnimationsSignature);
    const uint64_t site = animations ? soleCallSite(animations) : 0;
    return site ? functionStartBefore(site) : 0;
}

static uint64_t engineMemoryScope() {
    const uint64_t block = __readgsqword(0x20);
    uint64_t first = 0, scope = 0;
    if (!readQword(block, &first) || !readQword(first + 0x38, &scope)) return 0;
    return scope;
}


struct UnnamedKey {
    uint64_t value;
    uint64_t written;
};

static const int mostUnnamedKeys = 8;
static UnnamedKey global_unnamedKeys[mostUnnamedKeys];
static int global_unnamedKeyCount = 0;

static void readUnnamedKeys(const char* text, uint32_t length) {
    global_unnamedKeyCount = 0;
    for (uint32_t i = 0; i + 18 <= length; ++i) {
        if (text[i] != '"' || text[i + 17] != '"') continue;
        uint32_t after = i + 18;
        while (after < length && text[after] == ' ') ++after;
        if (after >= length || text[after] != ':') continue;
        char digits[17];
        int hexadecimal = 1;
        for (int k = 0; k < 16; ++k) {
            const char c = text[i + 1 + k];
            hexadecimal &= (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
            digits[k] = c;
        }
        digits[16] = 0;
        if (!hexadecimal) continue;
        const uint64_t value = _strtoui64(digits, nullptr, 16);
        int known = 0;
        for (int k = 0; k < global_unnamedKeyCount; ++k)
            known |= global_unnamedKeys[k].value == value;
        if (known || global_unnamedKeyCount >= mostUnnamedKeys) continue;
        global_unnamedKeys[global_unnamedKeyCount].value = value;
        global_unnamedKeys[global_unnamedKeyCount].written = idOfName(digits);
        ++global_unnamedKeyCount;
    }
}


static const uint8_t jdomArray = 5;
static const uint8_t jdomObject = 6;

static void restoreUnnamedKeys(uint64_t collection, int depth) {
    if (depth > 64 || collection < LYING_SMALLEST_POINTER
        || collection > LYING_LARGEST_POINTER) return;
    const uint32_t count = *(const uint32_t*)(collection + 0x04);
    const uint64_t values = *(const uint64_t*)(collection + 0x08);
    const uint64_t types = *(const uint64_t*)(collection + 0x10);
    const uint64_t keys = *(const uint64_t*)(collection + 0x18);
    if (count > 65536) return;
    for (uint32_t i = 0; i < count; ++i) {
        if (keys >= LYING_SMALLEST_POINTER) {
            uint64_t* key = (uint64_t*)(keys + 8ull * i);
            for (int k = 0; k < global_unnamedKeyCount; ++k)
                if (*key == global_unnamedKeys[k].written)
                    *key = global_unnamedKeys[k].value;
        }
        const uint8_t type = *(const uint8_t*)(types + i);
        if (type == jdomArray || type == jdomObject)
            restoreUnnamedKeys(*(const uint64_t*)(values + 8ull * i), depth + 1);
    }
}

static char*    global_promptDocument = nullptr;
static uint32_t global_promptDocumentLength = 0;
static uint64_t global_promptParseData = 0;
static uint64_t global_promptParseSlot[16];

static volatile LONG global_promptDocumentTried = 0;
static volatile LONG global_promptFailure = 0;
static DWORD global_promptHookedAt = 0;

static const LONG promptNoMemoryScope = 1;
static const LONG promptNotParsed = 2;

static void ingredientDocumentAtReader(void* registers, void* user) {
    (void)user;
    if (global_promptDocumentTried) return;
    char name[128];
    copyText(name, sizeof(name), loaderHookRegister(registers, LOADER_REGISTER_R8));
    char* extension = strrchr(name, '.');
    if (extension && _stricmp(extension, ".widget") == 0) *extension = 0;
    if (_stricmp(name, ingredientPromptName) != 0) return;
    if (InterlockedCompareExchange(&global_promptDocumentTried, 1, 0) != 0)
        return;

    if (!engineMemoryScope()) {
        InterlockedExchange(&global_promptFailure, promptNoMemoryScope);
        return;
    }
    memset(global_promptParseSlot, 0, sizeof(global_promptParseSlot));
    uint64_t document = 0;
    LYING_GUARD_TRY {
        ((ParseDataFn)global_promptParseData)(global_promptParseSlot,
                                              global_promptDocument,
                                              global_promptDocumentLength,
                                              nullptr);
        document = global_promptParseSlot[0];
        if (document) restoreUnnamedKeys(document, 0);
    } LYING_GUARD_EXCEPT { document = 0; }
    if (!document) {
        InterlockedExchange(&global_promptFailure, promptNotParsed);
        return;
    }
    loaderHookSetRegister(registers, LOADER_REGISTER_R9, document);
    InterlockedExchange(&global_promptDocumentGiven, 1);
}

static int readPromptDocument(const char* name) {
    const HMODULE module = (HMODULE)&__ImageBase;
    const HRSRC found = FindResourceA(module, name, (LPCSTR)RT_RCDATA);
    const HGLOBAL loaded = found ? LoadResource(module, found) : nullptr;
    const char* text = loaded ? (const char*)LockResource(loaded) : nullptr;
    DWORD size = text ? SizeofResource(module, found) : 0;
    if (size >= 3 && memcmp(text, utf8ByteOrderMark, 3) == 0) {
        text += 3;
        size -= 3;
    }
    if (!size) return 0;
    global_promptDocument = (char*)malloc((size_t)size + 1);
    if (!global_promptDocument) return 0;
    memcpy(global_promptDocument, text, size);
    global_promptDocument[size] = 0;
    global_promptDocumentLength = (uint32_t)size;
    readUnnamedKeys(global_promptDocument, global_promptDocumentLength);
    return 1;
}

static int readPromptOffsets(const IngredientPromptSite* site, uint64_t gate,
                             uint64_t ring, uint64_t ringLookup,
                             uint64_t textLookup, uint64_t recordLookup,
                             uint64_t targetLookup, uint64_t numberFormat) {
    int32_t count = 0, countAtRing = 0, countFormatted = 0, show = 0;
    int32_t ringAt = 0, kind = 0, text = 0, item = 0, target = 0;
    int read = readInt32(gate + site->gateCountAt, &count)
            && readInt32(gate + site->gateShowAt, &show)
            && readInt32(ring + site->ringCountAt, &countAtRing)
            && readInt32(ringLookup + site->ringLookupHandleAt, &ringAt)
            && readInt32(ringLookup + site->ringLookupKindAt, &kind)
            && readInt32(textLookup + site->textLookupHandleAt, &text)
            && readInt32(recordLookup + site->recordLookupItemAt, &item)
            && readInt32(targetLookup + site->targetLookupHandleAt, &target)
            && readInt32(numberFormat + site->numberFormatCountAt,
                         &countFormatted);
    int32_t ringId = ringAt + handleIdAt, textId = text + handleIdAt;
    int32_t targetId = target + handleIdAt;
    if (site->ringLookupIdAt)
        read = read && readInt32(ringLookup + site->ringLookupIdAt, &ringId);
    if (site->textLookupIdAt)
        read = read && readInt32(textLookup + site->textLookupIdAt, &textId);
    if (site->targetLookupIdAt)
        read = read && readInt32(targetLookup + site->targetLookupIdAt,
                                 &targetId);
    int8_t record = 0, recordLookedUp = 0, full = 0, icon = 0;
    LYING_GUARD_TRY {
        record = *(const int8_t*)(gate + site->gateRecordAt);
        full = *(const int8_t*)(gate + site->gateFullAt);
        recordLookedUp = *(const int8_t*)(recordLookup
                                          + site->recordLookupRecordAt);
        icon = *(const int8_t*)(numberFormat + site->numberFormatIconAt);
    } LYING_GUARD_EXCEPT { read = 0; }
    if (!read || count <= requestKindBeforeCount || count > 0xFFFF
        || countAtRing != count || countFormatted != count
        || show <= 0 || show > 0xFFFF
        || kind != count - requestKindBeforeCount
        || target != count - requestTargetBeforeCount
        || item != count - requestItemBeforeCount
        || ringAt <= 0 || ringAt > 0xFFFF || text <= 0 || text > 0xFFFF
        || ringAt == text || ringId != ringAt + handleIdAt
        || textId != text + handleIdAt || targetId != target + handleIdAt
        || record <= 0 || recordLookedUp != record || full <= 0 || icon <= 0)
        return 0;
    global_promptCountAt = count;
    global_promptShowAt = show;
    global_promptKindAt = kind;
    global_promptTargetAt = target;
    global_promptItemAt = item;
    global_promptCountTextAt = text;
    global_promptRingAt = ringAt;
    global_promptIconFrameAt = icon;
    global_promptRecordAt = record;
    global_promptFullAt = full;
    return 1;
}

static void installCraftingNumbers() {
    const IngredientPromptSite* site = global_promptSite;
    if (!readPromptDocument(site->document)) {
        writeLog("PROMPT the crafting materials' prompt with a number is not "
                 "built into this DLL, so crafting pickups show no number");
        return;
    }
    const uint64_t gate = global_promptGate;
    const uint64_t ring = onlyPlaceIn(site->ring);
    const uint64_t ringLookup = onlyPlaceIn(site->ringLookup);
    const uint64_t textLookup = onlyPlaceIn(site->textLookup);
    const uint64_t recordLookup = onlyPlaceIn(site->recordLookup);
    const uint64_t targetLookup = onlyPlaceIn(site->targetLookup);
    const uint64_t numberFormat = onlyPlaceIn(site->numberFormat);
    const char* missing =
        !gate           ? "decides whether to show its number"
        : !ring         ? "gives its ring the count"
        : !ringLookup   ? "finds its ring"
        : !textLookup   ? "finds the text of its number"
        : !recordLookup ? "finds its item's record"
        : !targetLookup ? "finds its pickup"
        : !numberFormat ? "writes its number"
                        : nullptr;
    if (missing) {
        writeLog("PROMPT the place the crafting materials' prompt %s was not "
                 "found where expected, so crafting pickups show no number",
                 missing);
        return;
    }
    if (!readPromptOffsets(site, gate, ring, ringLookup, textLookup,
                           recordLookup, targetLookup, numberFormat)) {
        writeLog("PROMPT the places the crafting materials' prompt keeps its "
                 "count, its item, its pickup, its ring and its number, and "
                 "what decides whether the number is shown, are not as "
                 "expected in the game's code, so crafting pickups show no "
                 "number");
        return;
    }

    global_promptParseData = loaderFindFunction("jdom::ParseData",
                                                parseDataSignature);
    const uint64_t reader = global_promptParseData ? findWidgetFileReader() : 0;
    if (!reader) {
        writeLog("PROMPT %s, so crafting pickups show no number",
                 !global_promptParseData
                     ? "the game's document parser was not found"
                     : "the game's widget file reader was not found");
        return;
    }
    uint64_t formatter = 0;
    if (!site->numberFormatIdFirst) {
        const uint64_t call = numberFormat + site->numberFormatCallAt;
        int32_t offset = 0;
        if (readInt32(call + 1, &offset)) formatter = call + 5 + (int64_t)offset;
        if (formatter < global_textBase
            || formatter >= global_textBase + global_textSize) {
            writeLog("PROMPT the call where the crafting materials' prompt "
                     "writes its number does not go into the game's code, so "
                     "crafting pickups show no number");
            return;
        }
    }
    global_singleNumberId = idOfName(singleNumberName);
    global_numberPlusDecimalId = idOfName(numberPlusDecimalName);
    if (!loaderHookAddress("crafting_number_gate", gate + site->gateHookAt,
                           wholeItemsAtGate, nullptr)
        || !loaderHookAddress("crafting_number_ring", ring, quartersAtRing,
                              nullptr)
        || (formatter
            && !loaderHookAddress("crafting_number_formatter", formatter,
                                  decimalsAtFormatter, nullptr))
        || !loaderHookAddress("crafting_number_decimals",
                              numberFormat + site->numberFormatHookAt,
                              decimalsAtNumber, nullptr)) {
        writeLog("PROMPT the crafting materials' prompt could not be hooked, so "
                 "crafting pickups show no number");
        return;
    }
    if (!loaderHookAddress("WidgetFile_Read", reader,
                           ingredientDocumentAtReader, nullptr)) {
        writeLog("PROMPT the game's widget file reader could not be hooked, so "
                 "crafting pickups show no number");
        return;
    }
    global_promptHookedAt = GetTickCount();
}








struct NoticeSite {
    const char* decimalPath;
    int         nameLoadAt;
    int         quarterAt;
    int         hundredAt;
    int         jumpAt;
    int         joinedBack;
    const char* joined;
    const char* joinedHooked;
    int         callAt;
    int         idRegister;
    int         atFormatter;
};

static const NoticeSite partOneNoticeSite = {
    "45 8D 41 13 48 8D 0D ?? ?? ?? ?? 48 0F BE 01 48 FF C1 48 33 F0 "
    "49 0F AF F3 49 83 E8 01 75 EC C5 F8 57 C0 C5 FB 2A C2 "
    "C5 FB 59 0D ?? ?? ?? ?? C5 F3 59 15 ?? ?? ?? ?? C4 61 FB 2C C2 "
    "41 8B D2 E9",
    4, 0x27, 0x2F, 0x3F,
    0, "48 8B CE 44 89 4C 24 20 E8", "E9 ?? ?? ?? ?? 90 90 90 E8", 8,
    LOADER_REGISTER_RSI, 0
};

static const NoticeSite partTwoNoticeSite = {
    "48 B9 C5 0F BB DE 35 42 47 34 C5 F8 57 C0 C5 FB 2A C0 "
    "C5 FB 59 0D ?? ?? ?? ?? C5 F3 59 15 ?? ?? ?? ?? C4 61 FB 2C C2 "
    "41 8B D2 E9",
    -1, 0x12, 0x1A, 0x2A,
    3, "45 33 C0 E8", "45 33 C0 E8", 0,
    LOADER_REGISTER_RCX, 1
};

static const NoticeSite* global_noticeSite = &partOneNoticeSite;

static const char* const formatterOpening = "48 83 EC 48 0F B6 44 24 78";

static const double quarterOfItem = 0.25;
static const double hundredthsInItem = 100.0;

static uint64_t global_noticeReturn = 0;

static void decimalsInNotice(void* registers, void* user) {
    (void)user;
    if (loaderHookRegister(registers, global_noticeSite->idRegister)
        != global_numberPlusDecimalId)
        return;
    if (global_noticeSite->atFormatter) {
        uint64_t caller = 0;
        if (!readQword((uint64_t)registers + 8ull * LOADER_REGISTER_COUNT, &caller)
            || caller != global_noticeReturn)
            return;
    }
    const uint64_t hundredths = loaderHookRegister(registers, LOADER_REGISTER_R8);
    if (hundredths == 0 || hundredths >= 100) return;
    const int decimals = withoutTrailingZeros((int)hundredths);
    if ((uint64_t)decimals != hundredths)
        loaderHookSetRegister(registers, LOADER_REGISTER_R8, (uint64_t)decimals);
}

static void installNoticeDecimals() {
    const NoticeSite* site = global_noticeSite;
    const uint64_t path = onlyPlaceIn(site->decimalPath);
    char name[32];
    name[0] = 0;
    if (path && site->nameLoadAt >= 0)
        copyText(name, sizeof(name),
                 ripTarget(path + (uint64_t)site->nameLoadAt, 3, 7));
    double quarter = 0, hundred = 0;
    if (path) {
        LYING_GUARD_TRY {
            quarter = *(const volatile double*)ripTarget(
                path + (uint64_t)site->quarterAt, 4, 8);
            hundred = *(const volatile double*)ripTarget(
                path + (uint64_t)site->hundredAt, 4, 8);
        } LYING_GUARD_EXCEPT { quarter = hundred = 0; }
    }
    const uint64_t joined =
        path ? ripTarget(path + (uint64_t)site->jumpAt, 1, 5) : 0;
    const int joinedHolds = joined
        && (codeHolds(joined - (uint64_t)site->joinedBack, site->joined)
            || codeHolds(joined - (uint64_t)site->joinedBack,
                         site->joinedHooked));
    const uint64_t call = joined + (uint64_t)site->callAt;
    const uint64_t formatter = joinedHolds ? ripTarget(call, 1, 5) : 0;
    const int formatterHolds =
        formatter >= global_textBase
        && formatter < global_textBase + global_textSize
        && (!site->atFormatter || codeHolds(formatter, formatterOpening)
            || codeHolds(formatter, loaderJumpNine));
    const char* missing =
        !path ? "place it makes the decimals of a crafting material was"
        : (site->nameLoadAt >= 0 && strcmp(name, numberPlusDecimalName) != 0)
            ? "text it writes the decimals with was"
        : (quarter != quarterOfItem || hundred != hundredthsInItem)
            ? "making of the decimals was"
        : !joinedHolds ? "call that writes the decimals was"
        : !formatterHolds ? "number formatter was"
        : nullptr;
    if (missing) {
        writeLog("NOTICE the pickup notice's %s not found where expected, so "
                 "the notice writes half a crafting material as the game "
                 "does (1.50)", missing);
        return;
    }
    global_numberPlusDecimalId = idOfName(numberPlusDecimalName);
    global_noticeReturn = site->atFormatter ? call + 5 : 0;
    if (!loaderHookAddress("pickup_notice_decimals",
                           site->atFormatter ? formatter : joined,
                           decimalsInNotice, nullptr))
        writeLog("NOTICE the pickup notice's call that writes the decimals "
                 "could not be hooked, so the notice writes half a crafting "
                 "material as the game does (1.50)");
}






static const char* const requestCountShownPattern =
    "40 38 B7 8E 00 00 00 74 0D 83 BF 88 00 00 00 01 7E 04 B0 01 EB 02 32 C0 "
    "41 88 86 ?? ?? ?? ?? 0F B6 C0 83 C0 02 41 89 46 ??";
static const int requestCountShownHookAt = 24;

static int countHiddenByRecord(uint64_t record) {
    if (record < LYING_SMALLEST_POINTER || record > LYING_LARGEST_POINTER) return 0;
    int hidden = 0;
    LYING_GUARD_TRY {
        const int i = itemOfId(*(volatile uint64_t*)(record + LYING_ITEM_ID));
        hidden = i >= 0 && global_limitRecord[i] == record
              && global_limitWithBonus[i] > 1
              && *(volatile int32_t*)(record + LYING_ITEM_CARRY_LIMIT) <= 1;
    } LYING_GUARD_EXCEPT { hidden = 0; }
    return hidden;
}

static void countShownAtRequest(void* registers, void* user) {
    (void)user;
    const uint64_t answer = loaderHookRegister(registers, LOADER_REGISTER_RAX);
    if (answer & 0xFF) return;
    const uint64_t record = loaderHookRegister(registers, LOADER_REGISTER_RDI);
    if (!countHiddenByRecord(record)) return;
    int shows = 0;
    LYING_GUARD_TRY {
        shows = *(volatile uint8_t*)(record + LYING_ITEM_SHOWS_COUNT) != 0;
    } LYING_GUARD_EXCEPT { shows = 0; }
    if (shows)
        loaderHookSetRegister(registers, LOADER_REGISTER_RAX,
                              (answer & ~(uint64_t)0xFF) | 1);
}

static void recordTestsAtGate(void* registers, void* user) {
    (void)user;
    const uint64_t record = loaderHookRegister(registers, LOADER_REGISTER_RAX);
    if (!countHiddenByRecord(record)) return;
    int noCount = 1;
    LYING_GUARD_TRY {
        noCount = *(volatile int32_t*)(record + LYING_ITEM_NO_COUNT) == 1;
    } LYING_GUARD_EXCEPT { noCount = 1; }
    if (!noCount) loaderHookSetRegister(registers, LOADER_REGISTER_RAX, 0);
}

static void hookPromptCountTests() {
    const uint64_t gate = global_promptGate;
    const uint64_t compare = gate ? gate + partTwoPromptSite.gateHookAt : 0;
    const int gateFound = gate
        && (codeHolds(compare, partTwoGateCompare)
            || codeHolds(compare, loaderJumpSeven));
    const uint64_t request = onlyPlaceIn(requestCountShownPattern);
    if (!gateFound || !request) {
        writeLog("LIMIT the place a pickup's prompt %s was not found where "
                 "expected, so an item whose carry limit, less the game's "
                 "bonus, comes to 1 shows no count on its pickup prompt",
                 !gateFound ? "decides whether to show its count"
                            : "is asked to show its count");
        return;
    }
    if (!loaderHookAddress("prompt_count_record_tests", compare,
                           recordTestsAtGate, nullptr)
        || !loaderHookAddress("prompt_count_request",
                              request + requestCountShownHookAt,
                              countShownAtRequest, nullptr))
        writeLog("LIMIT a pickup prompt's tests of the carry limit could not "
                 "be hooked, so an item whose carry limit, less the game's "
                 "bonus, comes to 1 shows no count on its pickup prompt");
}










static const char* const saveFolderPrefix = "SAVEFILE";
static const size_t saveFolderPrefixLength = 8;
static const wchar_t* const recordFileName = L"dataIdentifiers.ini";
static const wchar_t* const recordNewFileName = L"dataIdentifiers.ini.new";
static const char* const recordComment =
    "; It Was All Just Lying There: the playthrough this save belongs to. "
    "The game does not read this file.";

static const int saveFolderRoom = 40;
static const int savedataRoom = 1024;
static const int pathRoom = 1200;

static const DWORD mostRecordBytes = 65536;

static const int mostSaveFolders = 128;

struct Playthrough {
    volatile LONG references;
    uint64_t      seed;
    size_t        length;
    char          text[1];
};

static Playthrough* playthroughOf(const char* text, size_t length,
                                  uint64_t seed) {
    Playthrough* made = (Playthrough*)malloc(sizeof(Playthrough) + length);
    if (!made) return nullptr;
    made->references = 1;
    made->seed = seed;
    made->length = length;
    memcpy(made->text, text, length);
    return made;
}

static Playthrough* playthroughKept(Playthrough* playthrough) {
    if (playthrough) InterlockedIncrement(&playthrough->references);
    return playthrough;
}

static void playthroughDropped(Playthrough* playthrough) {
    if (playthrough && InterlockedDecrement(&playthrough->references) == 0)
        free(playthrough);
}

static void timeText(char* out, size_t room, const SYSTEMTIME* when) {
    formatInto(out, room, "%04u-%02u-%02u %02u:%02u:%02u", when->wYear,
               when->wMonth, when->wDay, when->wHour, when->wMinute,
               when->wSecond);
}

static Playthrough* newPlaythrough(uint64_t seed, const char* beganBy) {
    SYSTEMTIME now;
    GetLocalTime(&now);
    char began[24], text[256];
    timeText(began, sizeof(began), &now);
    if (!formatInto(text, sizeof(text),
                    "[playthrough]\r\nseed = %llu\r\nbegan = %s\r\n"
                    "beganBy = %s\r\n",
                    (unsigned long long)seed, began, beganBy))
        return nullptr;
    return playthroughOf(text, strlen(text), seed);
}

static uint64_t newSeed() {
    unsigned int low = 0, high = 0;
    if (rand_s(&low) == 0 && rand_s(&high) == 0)
        return ((uint64_t)high << 32) | low;
    uint64_t both = 0;
    if (BCRYPT_SUCCESS(BCryptGenRandom(nullptr, (PUCHAR)&both,
                                       (ULONG)sizeof(both),
                                       BCRYPT_USE_SYSTEM_PREFERRED_RNG)))
        return both;
    return mixBits((uint64_t)InterlockedAdd64(&global_randomState,
                                              (LONG64)randomStep));
}

static int isSaveFolder(const char* text) {
    if (_strnicmp(text, saveFolderPrefix, saveFolderPrefixLength) != 0)
        return 0;
    const char* slot = text + saveFolderPrefixLength;
    const size_t length = strlen(slot);
    if (length < 1 || length > 3) return 0;
    for (size_t i = 0; i < length; ++i) {
        const char c = slot[i];
        if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z')
              || (c >= 'a' && c <= 'z')))
            return 0;
    }
    return 1;
}

static int isProfileFolder(const char* text) {
    const size_t length = strlen(text);
    return length >= 2 && _stricmp(text + length - 2, "0P") == 0;
}

static int copyGameText(char* out, size_t room, uint64_t address) {
    out[0] = 0;
    if (address < LYING_SMALLEST_POINTER || address > LYING_LARGEST_POINTER || !room)
        return 0;
    size_t i = 0;
    int whole = 0;
    LYING_GUARD_TRY {
        const volatile char* text = (const volatile char*)address;
        while (i + 1 < room && text[i] && (unsigned char)text[i] >= 0x20) {
            out[i] = text[i];
            ++i;
        }
        whole = text[i] == 0;
    } LYING_GUARD_EXCEPT { whole = 0; }
    out[whole ? i : 0] = 0;
    return whole;
}


static const int seedFromNothing = 0;
static const int seedBeingDecided = 1;
static const int seedFromNewPlaythrough = 2;
static const int seedFromOwnRecord = 3;
static const int seedFromOtherRecord = 4;
static const int seedFromTimePlaying = 5;

static const int recordNone = 0;
static const int recordQueued = 1;
static const int recordWritten = 2;
static const int recordFailed = 3;
static const int recordGone = 4;
static const int recordDropped = 5;

static const int originNone = 0;
static const int originRecord = 1;
static const int originRead = 2;

static SRWLOCK global_recordLock = SRWLOCK_INIT;

static Playthrough* global_playthrough = nullptr;
static int      global_seedSource = seedFromNothing;
static char     global_seedBeganBy[32];
static char     global_seedFolder[saveFolderRoom];
static char     global_seedOtherFolder[saveFolderRoom];
static uint32_t global_seedMilliseconds = 0;
static LONG     global_seedChanges = 0;

static int          global_serialised = 0;
static uint32_t     global_serialisedMilliseconds = 0;
static Playthrough* global_serialisedPlaythrough = nullptr;

static int          global_origin = originNone;
static Playthrough* global_originPlaythrough = nullptr;
static int          global_originTimeKnown = 0;
static uint32_t     global_originMilliseconds = 0;
static LONG         global_originReadNumber = 0;

static int  global_pendingRead = 0;
static char global_pendingReadFolder[saveFolderRoom];
static LONG global_pendingReadNumber = 0;
static LONG global_readsSeen = 0;

static char global_savedata[savedataRoom];

static LONG     global_recordsQueued = 0;
static LONG     global_lastRecordNumber = 0;
static char     global_lastRecordFolder[saveFolderRoom];
static int      global_lastRecordTimeKnown = 0;
static uint32_t global_lastRecordMilliseconds = 0;
static int      global_lastRecordState = recordNone;
static DWORD    global_lastRecordError = 0;

struct SaveRecord {
    char         folder[saveFolderRoom];
    int          timeKnown;
    uint32_t     milliseconds;
    Playthrough* playthrough;
};

struct SaveRecords {
    LONG       readNumber;
    char       folder[saveFolderRoom];
    int        secondsKnown;
    uint32_t   seconds;
    int        count;
    SaveRecord record[mostSaveFolders];
};

static SaveRecords  global_saveRecords[2];
static SaveRecords* global_records = nullptr;

static const int jobWrite = 0;
static const int jobRead = 1;
static const int jobDecide = 2;

struct RecordJob {
    int          kind;
    LONG         number;
    char         folder[saveFolderRoom];
    Playthrough* playthrough;
    int          timeKnown;
    uint32_t     milliseconds;
    int          writtenKnown;
    SYSTEMTIME   written;
    LONG         readNumber;
    LONG         seedChanges;
};

static const int recordJobs = 64;
static RecordJob     global_jobs[recordJobs];
static int           global_jobFirst = 0;
static int           global_jobCount = 0;
static volatile LONG global_jobsDropped = 0;

static HANDLE global_recordWork = nullptr;

static const SaveRecord* recordOfFolder(const SaveRecords* records,
                                        const char* folder) {
    if (!records) return nullptr;
    for (int i = 0; i < records->count; ++i)
        if (_stricmp(records->record[i].folder, folder) == 0)
            return &records->record[i];
    return nullptr;
}

static void makeSeedCurrent(Playthrough* playthrough, uint64_t seed,
                            int source, const char* beganBy,
                            const char* folder, const char* otherFolder,
                            uint32_t milliseconds) {
    Playthrough* was = global_playthrough;
    global_playthrough = playthroughKept(playthrough);
    playthroughDropped(was);
    InterlockedExchange64(&global_seed, (LONG64)seed);
    InterlockedExchange(&global_seedKnown, 1);
    ++global_seedChanges;
    global_seedSource = source;
    strncpy_s(global_seedBeganBy, sizeof(global_seedBeganBy), beganBy,
              _TRUNCATE);
    strncpy_s(global_seedFolder, sizeof(global_seedFolder), folder,
              _TRUNCATE);
    strncpy_s(global_seedOtherFolder, sizeof(global_seedOtherFolder),
              otherFolder, _TRUNCATE);
    global_seedMilliseconds = milliseconds;
}

static void seedUndecided(const char* folder) {
    InterlockedExchange(&global_seedKnown, 0);
    Playthrough* was = global_playthrough;
    global_playthrough = nullptr;
    playthroughDropped(was);
    ++global_seedChanges;
    global_seedSource = seedBeingDecided;
    global_seedBeganBy[0] = 0;
    strncpy_s(global_seedFolder, sizeof(global_seedFolder), folder,
              _TRUNCATE);
    global_seedOtherFolder[0] = 0;
    global_seedMilliseconds = 0;
}

static void originCleared() {
    Playthrough* was = global_originPlaythrough;
    global_origin = originNone;
    global_originPlaythrough = nullptr;
    global_originTimeKnown = 0;
    global_originMilliseconds = 0;
    playthroughDropped(was);
}

static void originIsRecord(Playthrough* playthrough, int timeKnown,
                           uint32_t milliseconds) {
    Playthrough* kept = playthroughKept(playthrough);
    originCleared();
    global_origin = originRecord;
    global_originPlaythrough = kept;
    global_originTimeKnown = timeKnown;
    global_originMilliseconds = milliseconds;
}

static void keepSavedata(const char* savedata) {
    if (strcmp(global_savedata, savedata) != 0)
        strncpy_s(global_savedata, sizeof(global_savedata), savedata,
                  _TRUNCATE);
}

static void queueJob(const RecordJob* job) {
    if (global_jobCount == recordJobs) {
        int drop = -1;
        for (int i = 0; i < global_jobCount && drop < 0; ++i)
            if (global_jobs[(global_jobFirst + i) % recordJobs].kind
                == jobWrite)
                drop = i;
        InterlockedIncrement(&global_jobsDropped);
        if (drop < 0) {
            if (job->kind == jobWrite
                && job->number == global_lastRecordNumber)
                global_lastRecordState = recordDropped;
            playthroughDropped(job->playthrough);
            return;
        }
        RecordJob* dropped = &global_jobs[(global_jobFirst + drop)
                                          % recordJobs];
        if (dropped->number == global_lastRecordNumber)
            global_lastRecordState = recordDropped;
        playthroughDropped(dropped->playthrough);
        for (int i = drop; i + 1 < global_jobCount; ++i)
            global_jobs[(global_jobFirst + i) % recordJobs] =
                global_jobs[(global_jobFirst + i + 1) % recordJobs];
        --global_jobCount;
    }
    global_jobs[(global_jobFirst + global_jobCount) % recordJobs] = *job;
    ++global_jobCount;
}

static void queueRecord(const char* folder, Playthrough* playthrough,
                        int timeKnown, uint32_t milliseconds,
                        const SYSTEMTIME* written) {
    RecordJob job;
    memset(&job, 0, sizeof(job));
    job.kind = jobWrite;
    job.number = ++global_recordsQueued;
    strncpy_s(job.folder, sizeof(job.folder), folder, _TRUNCATE);
    job.playthrough = playthroughKept(playthrough);
    job.timeKnown = timeKnown;
    job.milliseconds = milliseconds;
    if (written) {
        job.writtenKnown = 1;
        job.written = *written;
    }
    global_lastRecordNumber = job.number;
    strncpy_s(global_lastRecordFolder, sizeof(global_lastRecordFolder),
              folder, _TRUNCATE);
    global_lastRecordTimeKnown = timeKnown;
    global_lastRecordMilliseconds = milliseconds;
    global_lastRecordState = recordQueued;
    global_lastRecordError = 0;
    queueJob(&job);
}

static void settleSeed(const char* folder, uint32_t milliseconds,
                       const SaveRecords* records, int makeCurrent,
                       int becomesOrigin) {
    const SaveRecord* own = recordOfFolder(records, folder);
    if (own && own->playthrough && own->timeKnown
        && own->milliseconds == milliseconds) {
        if (makeCurrent)
            makeSeedCurrent(own->playthrough, own->playthrough->seed,
                            seedFromOwnRecord, "", folder, "", milliseconds);
        if (becomesOrigin) originIsRecord(own->playthrough, 1, milliseconds);
        return;
    }
    const SaveRecord* other = nullptr;
    for (int i = 0; records && milliseconds && !other && i < records->count;
         ++i) {
        const SaveRecord* one = &records->record[i];
        if (one != own && one->playthrough && one->timeKnown
            && one->milliseconds == milliseconds)
            other = one;
    }
    const uint64_t seed = other ? other->playthrough->seed
                                : splitMix64(milliseconds ^ randomStep);
    Playthrough* chosen = other
        ? playthroughKept(other->playthrough)
        : newPlaythrough(seed, "a save without a record");
    if (makeCurrent)
        makeSeedCurrent(chosen, seed,
                        other ? seedFromOtherRecord : seedFromTimePlaying, "",
                        folder, other ? other->folder : "", milliseconds);
    if (becomesOrigin) originIsRecord(chosen, 1, milliseconds);
    if (chosen && records && _stricmp(records->folder, folder) == 0
        && (!records->secondsKnown
            || records->seconds == milliseconds / 1000u))
        queueRecord(folder, chosen, 1, milliseconds, nullptr);
    playthroughDropped(chosen);
}


static uint64_t global_playthroughStartsAt = 0;
static uint64_t global_timeSerialisedAt = 0;
static uint64_t global_saveWrittenAt = 0;
static uint64_t global_saveStagedAt = 0;
static uint64_t global_saveReadAt = 0;
static uint64_t global_timeAppliedAt = 0;
static int      global_writtenPathAt = 0;
static int      global_appliedTimeAt = 0;
static int      global_serialisedRegister = LOADER_REGISTER_RDX;

struct GameFunction {
    uint64_t begin;
    uint64_t end;
    uint64_t bodyAt;
    uint64_t frame;
};

static GameFunction global_saveMachineUpdate = {};
static GameFunction global_saveMachineRun = {};
static uint64_t     global_saveJobReturn = 0;

static const int partTwoPlaythroughCalls = 3;
static uint64_t global_playthroughCallers[partTwoPlaythroughCalls];

static uint64_t global_encounterMenuReturn = 0;

static volatile LONG global_recordsFailed = 0;

static const char* const applyCallBytes = "85 F6 74 0E E8";
static const int applyCallBack = 9;

static const char* createTypeName(uint32_t type) {
    return type == 1 ? "new game"
         : type == 2 ? "new game plus"
         : type == 3 ? "chapter select"
         : "a new playthrough";
}

static void beginPlaythrough(const char* beganBy) {
    const uint64_t seed = newSeed();
    Playthrough* made = newPlaythrough(seed, beganBy);
    AcquireSRWLockExclusive(&global_recordLock);
    makeSeedCurrent(made, seed, seedFromNewPlaythrough, beganBy, "", "", 0);
    ReleaseSRWLockExclusive(&global_recordLock);
    playthroughDropped(made);
}

static void playthroughStarts(void* registers, void* user) {
    (void)user;
    if (!global_recordsOn) return;
    const char* beganBy = "a new playthrough";
    uint64_t caller = 0;
    const int callerRead =
        readQword((uint64_t)registers + 8ull * LOADER_REGISTER_COUNT, &caller);
    if (global_partTwo) {
        int fromApplication = 0;
        for (const uint64_t one : global_playthroughCallers)
            fromApplication |= callerRead && one && caller == one;
        if (!fromApplication) return;
        beganBy = createTypeName(
            (uint32_t)loaderHookRegister(registers, LOADER_REGISTER_RDI));
    } else if (callerRead
               && caller >= global_textBase + (uint64_t)applyCallBack
               && caller < global_textBase + global_textSize) {
        beganBy = codeHolds(caller - (uint64_t)applyCallBack, applyCallBytes)
                ? createTypeName(
                      (uint32_t)loaderHookRegister(registers, LOADER_REGISTER_RSI))
                : "chapter list";
    }
    beginPlaythrough(beganBy);
}

static void encounterStarts(void* registers, void* user) {
    (void)user;
    if (!global_recordsOn) return;
    uint64_t caller = 0;
    const int fromMenu =
        readQword((uint64_t)registers + 8ull * LOADER_REGISTER_COUNT, &caller)
        && caller == global_encounterMenuReturn;
    beginPlaythrough(fromMenu ? "encounter select"
                              : "encounter next, replay or restart");
}

static void timeSerialised(void* registers, void* user) {
    (void)user;
    if (!global_recordsOn) return;
    const uint32_t milliseconds =
        (uint32_t)loaderHookRegister(registers, global_serialisedRegister);
    AcquireSRWLockExclusive(&global_recordLock);
    Playthrough* was = global_serialisedPlaythrough;
    global_serialisedPlaythrough = playthroughKept(global_playthrough);
    global_serialisedMilliseconds = milliseconds;
    global_serialised = 1;
    ReleaseSRWLockExclusive(&global_recordLock);
    playthroughDropped(was);
}

static void serialisedCleared() {
    Playthrough* was = global_serialisedPlaythrough;
    global_serialisedPlaythrough = nullptr;
    global_serialised = 0;
    global_serialisedMilliseconds = 0;
    playthroughDropped(was);
}

struct StagedRecord {
    char         folder[saveFolderRoom];
    Playthrough* playthrough;
    int          timeKnown;
    uint32_t     milliseconds;
};

static const int mostStagedRecords = 64;
static StagedRecord global_stagedRecords[mostStagedRecords];
static int          global_stagedCount = 0;

static int takeStagedRecord(const char* folder, StagedRecord* out) {
    for (int i = 0; i < global_stagedCount; ++i) {
        if (_stricmp(global_stagedRecords[i].folder, folder) != 0) continue;
        *out = global_stagedRecords[i];
        for (int k = i; k + 1 < global_stagedCount; ++k)
            global_stagedRecords[k] = global_stagedRecords[k + 1];
        --global_stagedCount;
        return 1;
    }
    return 0;
}

static void keepStagedRecord(const char* folder, Playthrough* playthrough,
                             int timeKnown, uint32_t milliseconds) {
    StagedRecord was;
    if (takeStagedRecord(folder, &was)) playthroughDropped(was.playthrough);
    if (global_stagedCount == mostStagedRecords) {
        playthroughDropped(global_stagedRecords[0].playthrough);
        for (int k = 0; k + 1 < global_stagedCount; ++k)
            global_stagedRecords[k] = global_stagedRecords[k + 1];
        --global_stagedCount;
    }
    StagedRecord* made = &global_stagedRecords[global_stagedCount++];
    strncpy_s(made->folder, sizeof(made->folder), folder, _TRUNCATE);
    made->playthrough = playthroughKept(playthrough);
    made->timeKnown = timeKnown;
    made->milliseconds = milliseconds;
}

static void saveJobDone(const char* folder, int staged,
                        const SYSTEMTIME* when) {
    Playthrough* playthrough = nullptr;
    int timeKnown = 0;
    uint32_t milliseconds = 0;
    if (global_serialised) {
        playthrough = global_serialisedPlaythrough;
        global_serialisedPlaythrough = nullptr;
        global_serialised = 0;
        timeKnown = 1;
        milliseconds = global_serialisedMilliseconds;
    } else if (global_origin == originRecord) {
        playthrough = playthroughKept(global_originPlaythrough);
        timeKnown = global_originTimeKnown;
        milliseconds = global_originMilliseconds;
    } else if (global_origin == originRead && global_records
               && global_records->readNumber == global_originReadNumber) {
        const SaveRecord* read =
            recordOfFolder(global_records, global_records->folder);
        if (read) {
            playthrough = playthroughKept(read->playthrough);
            timeKnown = read->timeKnown;
            milliseconds = read->milliseconds;
        }
    }
    if (staged) {
        keepStagedRecord(folder, playthrough, timeKnown, milliseconds);
    } else {
        StagedRecord was;
        if (takeStagedRecord(folder, &was)) playthroughDropped(was.playthrough);
    }
    if (global_savedata[0])
        queueRecord(folder, playthrough, timeKnown, milliseconds, when);
    originIsRecord(playthrough, timeKnown, milliseconds);
    playthroughDropped(playthrough);
}

static const int32_t workerSaves = 1;

static const uint64_t workerFolderAt = 0x18;

static const int writerUnknown = 0;
static const int writerSave = 1;
static const int writerLoadOrSync = 2;

static int followsCallOf(uint64_t returnAddress, uint64_t function) {
    return returnAddress >= global_textBase + 5
        && returnAddress <= global_textBase + global_textSize
        && codeHolds(returnAddress - 5, "E8")
        && ripTarget(returnAddress - 5, 1, 5) == function;
}

static int folderWriter(void* registers) {
    const uint64_t stack =
        (uint64_t)registers + 8ull * LOADER_REGISTER_COUNT;
    const uint64_t intoRunAt = stack + global_saveMachineUpdate.frame;
    uint64_t intoRun = 0, intoJob = 0;
    if (!readQword(intoRunAt, &intoRun)
        || intoRun < global_saveMachineRun.bodyAt + 5
        || intoRun > global_saveMachineRun.end
        || !followsCallOf(intoRun, global_saveMachineUpdate.begin)
        || !readQword(intoRunAt + 8 + global_saveMachineRun.frame, &intoJob)
        || !followsCallOf(intoJob, global_saveMachineRun.begin))
        return writerUnknown;
    return intoJob == global_saveJobReturn ? writerSave : writerLoadOrSync;
}

static void saveWritten(void* registers, void* user) {
    (void)user;
    if (!global_recordsOn) return;
    char path[savedataRoom + 64];
    const uint64_t frame = loaderHookRegister(registers, LOADER_REGISTER_RBP);
    if (!copyGameText(path, sizeof(path),
                      frame + (uint64_t)(int64_t)global_writtenPathAt))
        return;
    char* name = strrchr(path, '/');
    if (!name || strcmp(name + 1, "USR-DATA") != 0) return;
    *name = 0;
    char* folder = strrchr(path, '/');
    if (!folder || !isSaveFolder(folder + 1)) return;
    *folder++ = 0;
    const int writer = folderWriter(registers);
    SYSTEMTIME now;
    GetLocalTime(&now);

    AcquireSRWLockExclusive(&global_recordLock);
    keepSavedata(path);
    const int profile = isProfileFolder(folder);
    if (profile || writer == writerLoadOrSync) serialisedCleared();
    if (!profile) {
        StagedRecord kept;
        if (writer == writerSave || global_serialised) {
            saveJobDone(folder, 0, &now);
        } else if (takeStagedRecord(folder, &kept)) {
            queueRecord(folder, kept.playthrough, kept.timeKnown,
                        kept.milliseconds, &now);
            playthroughDropped(kept.playthrough);
        }
    }
    ReleaseSRWLockExclusive(&global_recordLock);
    if (!profile) SetEvent(global_recordWork);
}

static int global_stagedErrorAt = 0;

static void saveStaged(void* registers, void* user) {
    (void)user;
    if (!global_recordsOn) return;
    const uint64_t worker = loaderHookRegister(registers, LOADER_REGISTER_RBX);
    int32_t job = 0, error = 1;
    if (!readInt32(worker, &job) || job != workerSaves
        || !readInt32(worker + (uint64_t)global_stagedErrorAt, &error))
        return;
    const int staged =
        (uint8_t)loaderHookRegister(registers, LOADER_REGISTER_RAX) != 0;
    if (error == 0 && !staged) return;
    char folder[saveFolderRoom];
    const int saveOfFolder = error == 0
        && copyGameText(folder, 33, worker + workerFolderAt)
        && isSaveFolder(folder) && !isProfileFolder(folder);
    SYSTEMTIME now;
    GetLocalTime(&now);
    AcquireSRWLockExclusive(&global_recordLock);
    if (saveOfFolder) {
        saveJobDone(folder, 1, &now);
    } else {
        serialisedCleared();
    }
    ReleaseSRWLockExclusive(&global_recordLock);
    if (saveOfFolder) SetEvent(global_recordWork);
}

static void saveRead(void* registers, void* user) {
    (void)user;
    if (!global_recordsOn) return;
    char savedata[savedataRoom], folder[saveFolderRoom];
    const int named =
        copyGameText(savedata, sizeof(savedata),
                     loaderHookRegister(registers, LOADER_REGISTER_R9))
        && copyGameText(folder, 33,
                        loaderHookRegister(registers, LOADER_REGISTER_RAX))
        && isSaveFolder(folder);

    AcquireSRWLockExclusive(&global_recordLock);
    serialisedCleared();
    if (named) keepSavedata(savedata);
    if (!named || isProfileFolder(folder)) {
        ReleaseSRWLockExclusive(&global_recordLock);
        return;
    }
    const LONG number = ++global_readsSeen;
    global_pendingRead = 1;
    global_pendingReadNumber = number;
    strncpy_s(global_pendingReadFolder, sizeof(global_pendingReadFolder),
              folder, _TRUNCATE);
    originCleared();
    global_origin = originRead;
    global_originReadNumber = number;
    RecordJob job;
    memset(&job, 0, sizeof(job));
    job.kind = jobRead;
    job.readNumber = number;
    strncpy_s(job.folder, sizeof(job.folder), folder, _TRUNCATE);
    queueJob(&job);
    ReleaseSRWLockExclusive(&global_recordLock);
    SetEvent(global_recordWork);
}

static void timeApplied(void* registers, void* user) {
    (void)user;
    if (!global_recordsOn) return;
    int32_t restored = 0;
    const uint64_t frame = loaderHookRegister(registers, LOADER_REGISTER_RBP);
    if (!readInt32(frame + (uint64_t)(int64_t)global_appliedTimeAt,
                   &restored))
        return;
    const uint32_t milliseconds = (uint32_t)restored;

    AcquireSRWLockExclusive(&global_recordLock);
    if (!global_pendingRead) {
        ReleaseSRWLockExclusive(&global_recordLock);
        return;
    }
    global_pendingRead = 0;
    const int becomesOrigin = global_origin == originRead
                           && global_originReadNumber
                                  == global_pendingReadNumber;
    if (global_records
        && global_records->readNumber == global_pendingReadNumber) {
        settleSeed(global_pendingReadFolder, milliseconds, global_records, 1,
                   becomesOrigin);
    } else {
        seedUndecided(global_pendingReadFolder);
        RecordJob job;
        memset(&job, 0, sizeof(job));
        job.kind = jobDecide;
        strncpy_s(job.folder, sizeof(job.folder), global_pendingReadFolder,
                  _TRUNCATE);
        job.milliseconds = milliseconds;
        job.readNumber = global_pendingReadNumber;
        job.seedChanges = global_seedChanges;
        queueJob(&job);
    }
    ReleaseSRWLockExclusive(&global_recordLock);
    SetEvent(global_recordWork);
}


static int widePathOf(const char* text, wchar_t* out, size_t room) {
    size_t n = 0;
    for (const unsigned char* at = (const unsigned char*)text; *at; ) {
        unsigned unit = 0;
        if (at[0] < 0x80) {
            unit = at[0];
            at += 1;
        } else if ((at[0] & 0xE0) == 0xC0 && (at[1] & 0xC0) == 0x80) {
            unit = ((at[0] & 0x1Fu) << 6) | (at[1] & 0x3Fu);
            at += 2;
        } else if ((at[0] & 0xF0) == 0xE0 && (at[1] & 0xC0) == 0x80
                   && (at[2] & 0xC0) == 0x80) {
            unit = ((at[0] & 0x0Fu) << 12) | ((at[1] & 0x3Fu) << 6)
                 | (at[2] & 0x3Fu);
            at += 3;
        } else {
            return 0;
        }
        if (n + 1 >= room) return 0;
        out[n++] = unit == '/' ? L'\\' : (wchar_t)unit;
    }
    out[n] = 0;
    return n > 0;
}

static int savePath(const char* savedata, const char* folder,
                    const wchar_t* name, wchar_t* out) {
    wchar_t plain[pathRoom];
    if (!widePathOf(savedata, plain, (size_t)pathRoom)) return 0;
    size_t n = wcslen(plain);
    const size_t more = 1 + strlen(folder) + (name ? 1 + wcslen(name) : 0);
    if (n + more + 5 >= (size_t)pathRoom) return 0;
    plain[n++] = L'\\';
    for (const char* c = folder; *c; ++c)
        plain[n++] = (wchar_t)(unsigned char)*c;
    if (name) {
        plain[n++] = L'\\';
        for (const wchar_t* c = name; *c; ++c) plain[n++] = *c;
    }
    plain[n] = 0;
    const int onDrive = n >= 3 && plain[1] == L':' && plain[2] == L'\\';
    out[0] = 0;
    if (onDrive && n >= MAX_PATH - 1) wcscpy_s(out, pathRoom, L"\\\\?\\");
    wcscat_s(out, pathRoom, plain);
    return 1;
}

static char* fileText(const wchar_t* path, DWORD* length, DWORD* error) {
    *length = 0;
    *error = ERROR_SUCCESS;
    const HANDLE file = CreateFileW(path, GENERIC_READ,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE
                                        | FILE_SHARE_DELETE,
                                    nullptr, OPEN_EXISTING,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        *error = GetLastError();
        return nullptr;
    }
    LARGE_INTEGER size = {};
    char* text = nullptr;
    if (!GetFileSizeEx(file, &size)) {
        *error = GetLastError();
    } else if (size.QuadPart > (LONGLONG)mostRecordBytes) {
        *error = ERROR_FILE_TOO_LARGE;
    } else {
        text = (char*)malloc((size_t)size.QuadPart + 1);
        DWORD got = 0;
        if (!text) {
            *error = ERROR_NOT_ENOUGH_MEMORY;
        } else if (!ReadFile(file, text, (DWORD)size.QuadPart, &got,
                             nullptr)) {
            *error = GetLastError();
            free(text);
            text = nullptr;
        } else {
            text[got] = 0;
            *length = got;
        }
    }
    CloseHandle(file);
    return text;
}

static int fileWrittenAt(const wchar_t* path, SYSTEMTIME* out,
                         DWORD* error) {
    WIN32_FILE_ATTRIBUTE_DATA about;
    if (!GetFileAttributesExW(path, GetFileExInfoStandard, &about)) {
        *error = GetLastError();
        return 0;
    }
    SYSTEMTIME written;
    FileTimeToSystemTime(&about.ftLastWriteTime, &written);
    if (!SystemTimeToTzSpecificLocalTime(nullptr, &written, out)) {
        FILETIME local;
        FileTimeToLocalFileTime(&about.ftLastWriteTime, &local);
        FileTimeToSystemTime(&local, out);
    }
    *error = ERROR_SUCCESS;
    return 1;
}

static int hexDigit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

static int hexNumber(const char* text, int count, uint32_t* out) {
    uint32_t value = 0;
    for (int i = 0; i < count; ++i) {
        const int digit = hexDigit(text[i]);
        if (digit < 0) return 0;
        value = (value << 4) | (uint32_t)digit;
    }
    *out = value;
    return 1;
}

static int putUtf8(char* out, size_t room, size_t* n, unsigned code) {
    char bytes[4];
    size_t count = 0;
    if (code < 0x80) {
        bytes[count++] = (char)code;
    } else if (code < 0x800) {
        bytes[count++] = (char)(0xC0 | (code >> 6));
        bytes[count++] = (char)(0x80 | (code & 0x3F));
    } else if (code < 0x10000) {
        bytes[count++] = (char)(0xE0 | (code >> 12));
        bytes[count++] = (char)(0x80 | ((code >> 6) & 0x3F));
        bytes[count++] = (char)(0x80 | (code & 0x3F));
    } else {
        bytes[count++] = (char)(0xF0 | (code >> 18));
        bytes[count++] = (char)(0x80 | ((code >> 12) & 0x3F));
        bytes[count++] = (char)(0x80 | ((code >> 6) & 0x3F));
        bytes[count++] = (char)(0x80 | (code & 0x3F));
    }
    if (*n + count + 1 > room) return 0;
    memcpy(out + *n, bytes, count);
    *n += count;
    return 1;
}

static int jsonString(const char* text, const char* key, char* out,
                      size_t room) {
    out[0] = 0;
    char quoted[64];
    if (!formatInto(quoted, sizeof(quoted), "\"%s\"", key)) return 0;
    const char* at = strstr(text, quoted);
    if (!at) return 0;
    at += strlen(quoted);
    while (*at == ' ' || *at == '\t' || *at == '\r' || *at == '\n') ++at;
    if (*at != ':') return 0;
    ++at;
    while (*at == ' ' || *at == '\t' || *at == '\r' || *at == '\n') ++at;
    if (*at != '"') return 0;
    ++at;
    size_t n = 0;
    while (*at && *at != '"') {
        if (*at != '\\') {
            size_t count = 1;
            const unsigned char lead = (unsigned char)*at;
            if (lead >= 0xF0) count = 4;
            else if (lead >= 0xE0) count = 3;
            else if (lead >= 0xC0) count = 2;
            size_t have = 0;
            while (have < count && at[have]) ++have;
            if (have < count || n + count + 1 > room) break;
            memcpy(out + n, at, count);
            n += count;
            at += count;
            continue;
        }
        const char escaped = at[1];
        if (!escaped) break;
        at += 2;
        unsigned code = (unsigned char)escaped;
        if (escaped == 'n') code = '\n';
        else if (escaped == 'r') code = '\r';
        else if (escaped == 't') code = '\t';
        else if (escaped == 'b') code = '\b';
        else if (escaped == 'f') code = '\f';
        else if (escaped == 'u') {
            uint32_t unit = 0;
            if (!hexNumber(at, 4, &unit)) break;
            at += 4;
            code = unit;
            uint32_t low = 0;
            if (unit >= 0xD800 && unit < 0xDC00 && at[0] == '\\'
                && at[1] == 'u' && hexNumber(at + 2, 4, &low)
                && low >= 0xDC00 && low < 0xE000) {
                code = 0x10000 + ((unit - 0xD800) << 10) + (low - 0xDC00);
                at += 6;
            } else if (unit >= 0xD800 && unit < 0xE000) {
                code = '?';
            }
        }
        if (!putUtf8(out, room, &n, code)) break;
    }
    out[n] = 0;
    return 1;
}

static void plainLine(char* out, size_t room, const char* text) {
    size_t n = 0;
    const char* at = text;
    for (; *at && *at != '\n' && *at != '\r' && n + 1 < room; ++at)
        out[n++] = (unsigned char)*at < 0x20 ? ' ' : *at;
    if (*at && *at != '\n' && *at != '\r') {
        while (n > 0 && ((unsigned char)out[n - 1] & 0xC0) == 0x80) --n;
        if (n > 0 && (unsigned char)out[n - 1] >= 0xC0) --n;
    }
    while (n > 0 && out[n - 1] == ' ') --n;
    out[n] = 0;
    size_t first = 0;
    while (out[first] == ' ') ++first;
    if (first) memmove(out, out + first, n - first + 1);
}

struct SaveParams {
    char     subtitle[128];
    char     chapter[256];
    int      secondsKnown;
    uint32_t seconds;
};

static void readSaveParams(const wchar_t* path, SaveParams* params) {
    memset(params, 0, sizeof(*params));
    DWORD length = 0, error = 0;
    char* text = fileText(path, &length, &error);
    if (!text) return;
    char value[1024];
    if (jsonString(text, "subTitle", value, sizeof(value)))
        plainLine(params->subtitle, sizeof(params->subtitle), value);
    if (jsonString(text, "detail", value, sizeof(value))) {
        const char* code = strrchr(value, '[');
        if (code && strlen(code) >= 26 && code[25] == ']') {
            uint32_t ignored = 0;
            params->secondsKnown = hexNumber(code + 1, 8, &ignored)
                                && hexNumber(code + 9, 8, &ignored)
                                && hexNumber(code + 17, 8, &params->seconds);
        }
        plainLine(params->chapter, sizeof(params->chapter), value);
    }
    free(text);
}

static int decimalNumber(const char* text, uint64_t largest, uint64_t* out) {
    if (!*text) return 0;
    uint64_t value = 0;
    for (const char* at = text; *at; ++at) {
        if (*at < '0' || *at > '9') return 0;
        const uint64_t digit = (uint64_t)(*at - '0');
        if (value > (largest - digit) / 10) return 0;
        value = value * 10 + digit;
    }
    *out = value;
    return 1;
}

static void readRecordText(const char* text, size_t length, SaveRecord* one) {
    one->timeKnown = 0;
    one->milliseconds = 0;
    one->playthrough = nullptr;
    const char* end = text + length;
    int section = 0;
    int playthroughSeen = 0, saveSeen = 0, seedFound = 0;
    uint64_t seed = 0;
    const char* sectionFirst = nullptr;
    const char* sectionLast = nullptr;
    for (const char* at = text; at < end; ) {
        const char* first = at;
        const char* last = first;
        while (last < end && *last != '\r' && *last != '\n') ++last;
        at = last;
        if (at < end && *at == '\r') ++at;
        if (at < end && *at == '\n') ++at;
        const char* word = first;
        while (word < last && (*word == ' ' || *word == '\t')) ++word;
        if (word < last && *word == '[') {
            const char* close =
                (const char*)memchr(word, ']', (size_t)(last - word));
            char name[32];
            section = 0;
            if (!close || !copyTrimmed(name, sizeof(name), word + 1, close))
                continue;
            if (_stricmp(name, "playthrough") == 0 && !playthroughSeen) {
                section = 1;
                playthroughSeen = 1;
                sectionFirst = first;
                sectionLast = last;
            } else if (_stricmp(name, "save") == 0 && !saveSeen) {
                section = 2;
                saveSeen = 1;
            }
            continue;
        }
        if (section == 1 && word < last) sectionLast = last;
        if (!section || word == last || *word == ';') continue;
        const char* equals =
            (const char*)memchr(word, '=', (size_t)(last - word));
        char key[64], value[64];
        if (!equals || !copyTrimmed(key, sizeof(key), word, equals)
            || !copyTrimmed(value, sizeof(value), equals + 1, last))
            continue;
        uint64_t number = 0;
        if (section == 1 && _stricmp(key, "seed") == 0) {
            seedFound = decimalNumber(value, UINT64_MAX, &number);
            seed = number;
        } else if (section == 2
                   && _stricmp(key, "timePlayingMilliseconds") == 0) {
            one->timeKnown = decimalNumber(value, UINT32_MAX, &number);
            one->milliseconds = (uint32_t)number;
        }
    }
    if (!playthroughSeen || !seedFound) return;

    const size_t most = 2 * (size_t)(sectionLast - sectionFirst) + 2;
    char* lines = (char*)malloc(most);
    if (!lines) return;
    size_t n = 0;
    for (const char* at = sectionFirst; at < sectionLast; ) {
        const char* last = at;
        while (last < sectionLast && *last != '\r' && *last != '\n') ++last;
        memcpy(lines + n, at, (size_t)(last - at));
        n += (size_t)(last - at);
        lines[n++] = '\r';
        lines[n++] = '\n';
        at = last;
        if (at < sectionLast && *at == '\r') ++at;
        if (at < sectionLast && *at == '\n') ++at;
    }
    one->playthrough = playthroughOf(lines, n, seed);
    free(lines);
}

static int plainFolderName(const wchar_t* name, char* out, size_t room) {
    size_t n = 0;
    for (; name[n]; ++n) {
        if (n + 1 >= room || name[n] < 0x20 || name[n] > 0x7E) return 0;
        out[n] = (char)name[n];
    }
    out[n] = 0;
    return 1;
}

static void readRecords(const RecordJob* job, const char* savedata) {
    AcquireSRWLockExclusive(&global_recordLock);
    SaveRecords* made = global_records == &global_saveRecords[0]
                      ? &global_saveRecords[1] : &global_saveRecords[0];
    ReleaseSRWLockExclusive(&global_recordLock);

    for (int i = 0; i < made->count; ++i)
        playthroughDropped(made->record[i].playthrough);
    memset(made, 0, sizeof(*made));
    made->readNumber = job->readNumber;
    strncpy_s(made->folder, sizeof(made->folder), job->folder, _TRUNCATE);

    wchar_t path[pathRoom], file[pathRoom];
    if (savePath(savedata, job->folder, L"params.json", file)) {
        SaveParams params;
        readSaveParams(file, &params);
        made->secondsKnown = params.secondsKnown;
        made->seconds = params.seconds;
    }
    if (savePath(savedata, "SAVEFILE*", nullptr, path)) {
        WIN32_FIND_DATAW found;
        const HANDLE search = FindFirstFileExW(
            path, FindExInfoBasic, &found, FindExSearchLimitToDirectories,
            nullptr, FIND_FIRST_EX_LARGE_FETCH);
        if (search != INVALID_HANDLE_VALUE) {
            do {
                char name[saveFolderRoom];
                if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                    || made->count >= mostSaveFolders
                    || !plainFolderName(found.cFileName, name, sizeof(name))
                    || !isSaveFolder(name) || isProfileFolder(name)
                    || !savePath(savedata, name, recordFileName, file))
                    continue;
                DWORD length = 0, error = 0;
                char* text = fileText(file, &length, &error);
                if (!text) continue;
                SaveRecord* one = &made->record[made->count++];
                strncpy_s(one->folder, sizeof(one->folder), name, _TRUNCATE);
                readRecordText(text, length, one);
                free(text);
            } while (FindNextFileW(search, &found));
            FindClose(search);
        }
    }

    AcquireSRWLockExclusive(&global_recordLock);
    global_records = made;
    ReleaseSRWLockExclusive(&global_recordLock);
}

static void decideLater(const RecordJob* job) {
    AcquireSRWLockExclusive(&global_recordLock);
    const SaveRecords* records =
        global_records && global_records->readNumber == job->readNumber
            ? global_records : nullptr;
    settleSeed(job->folder, job->milliseconds, records,
               global_seedChanges == job->seedChanges,
               global_origin == originRead
                   && global_originReadNumber == job->readNumber);
    ReleaseSRWLockExclusive(&global_recordLock);
}

static void recordFinished(LONG number, int state, DWORD error) {
    AcquireSRWLockExclusive(&global_recordLock);
    if (number == global_lastRecordNumber) {
        global_lastRecordState = state;
        global_lastRecordError = error;
    }
    ReleaseSRWLockExclusive(&global_recordLock);
}

static int addText(char* out, size_t room, size_t* n, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    const int written = _vsnprintf_s(out + *n, room - *n, _TRUNCATE, fmt, ap);
    va_end(ap);
    if (written < 0) return 0;
    *n += (size_t)written;
    return 1;
}

static void writeRecord(const RecordJob* job, const char* savedata) {
    char shown[savedataRoom + saveFolderRoom + 2];
    formatInto(shown, sizeof(shown), "%s/%s", savedata, job->folder);
    for (char* c = shown; *c; ++c)
        if (*c == '/') *c = '\\';

    wchar_t target[pathRoom], temporary[pathRoom], params[pathRoom],
            save[pathRoom];
    if (isProfileFolder(job->folder)) return;
    if (!savePath(savedata, job->folder, recordFileName, target)
        || !savePath(savedata, job->folder, recordNewFileName, temporary)
        || !savePath(savedata, job->folder, L"params.json", params)
        || !savePath(savedata, job->folder, L"USR-DATA", save)) {
        writeLog("RECORD the record of save folder %s could not be written: "
                 "its path could not be made; the save itself is not "
                 "affected", shown);
        recordFinished(job->number, recordFailed, 0);
        return;
    }

    SYSTEMTIME written = job->written;
    int writtenKnown = job->writtenKnown;
    if (!writtenKnown) {
        DWORD error = 0;
        writtenKnown = fileWrittenAt(save, &written, &error);
        if (!writtenKnown
            && (error == ERROR_FILE_NOT_FOUND
                || error == ERROR_PATH_NOT_FOUND)) {
            recordFinished(job->number, recordGone, error);
            return;
        }
    }
    SaveParams details;
    readSaveParams(params, &details);

    const size_t room =
        (job->playthrough ? job->playthrough->length : 0) + 2048;
    char* text = (char*)malloc(room);
    if (!text) {
        writeLog("RECORD the record of save folder %s could not be written: "
                 "no memory; the save itself is not affected", shown);
        recordFinished(job->number, recordFailed, ERROR_NOT_ENOUGH_MEMORY);
        return;
    }
    size_t n = 0;
    char when[24];
    timeText(when, sizeof(when), &written);
    int fits = addText(text, room, &n, "%s\r\n", recordComment);
    if (fits && job->playthrough) {
        memcpy(text + n, job->playthrough->text, job->playthrough->length);
        n += job->playthrough->length;
    }
    fits = fits && addText(text, room, &n, "[save]\r\nfolder = %s\r\n",
                           job->folder);
    if (fits && writtenKnown)
        fits = addText(text, room, &n, "written = %s\r\n", when);
    if (fits && job->timeKnown)
        fits = addText(text, room, &n, "timePlayingMilliseconds = %lu\r\n",
                       (unsigned long)job->milliseconds);
    if (fits && details.subtitle[0])
        fits = addText(text, room, &n, "gameSubtitle = %s\r\n",
                       details.subtitle);
    if (fits && details.chapter[0])
        fits = addText(text, room, &n, "chapter = %s\r\n", details.chapter);

    DWORD error = fits ? ERROR_SUCCESS : ERROR_INSUFFICIENT_BUFFER;
    int made = 0;
    if (error == ERROR_SUCCESS) {
        const HANDLE out = CreateFileW(temporary, GENERIC_WRITE, 0, nullptr,
                                       CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL,
                                       nullptr);
        if (out == INVALID_HANDLE_VALUE) {
            error = GetLastError();
        } else {
            made = 1;
            DWORD wrote = 0;
            if (!WriteFile(out, text, (DWORD)n, &wrote, nullptr))
                error = GetLastError();
            else if (wrote != (DWORD)n) error = ERROR_WRITE_FAULT;
            else if (!FlushFileBuffers(out)) error = GetLastError();
            if (!CloseHandle(out) && error == ERROR_SUCCESS)
                error = GetLastError();
        }
    }
    free(text);
    for (int tries = 0; made && error == ERROR_SUCCESS; ++tries) {
        if (MoveFileExW(temporary, target,
                        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            break;
        error = GetLastError();
        if (tries >= 2 || (error != ERROR_SHARING_VIOLATION
                           && error != ERROR_ACCESS_DENIED))
            break;
        error = ERROR_SUCCESS;
        Sleep(100);
    }
    if (error == ERROR_SUCCESS) {
        recordFinished(job->number, recordWritten, 0);
        return;
    }
    if (made) DeleteFileW(temporary);
    if (error == ERROR_PATH_NOT_FOUND
        || (made && error == ERROR_FILE_NOT_FOUND)) {
        recordFinished(job->number, recordGone, error);
        return;
    }
    writeLog("RECORD the record of save folder %s could not be written "
             "(Windows error %lu); the save itself is not affected", shown,
             error);
    recordFinished(job->number, recordFailed, error);
}

static int takeRecordJob(RecordJob* job, char* savedata, size_t room) {
    AcquireSRWLockExclusive(&global_recordLock);
    const int any = global_jobCount > 0;
    if (any) {
        *job = global_jobs[global_jobFirst];
        global_jobFirst = (global_jobFirst + 1) % recordJobs;
        --global_jobCount;
        strncpy_s(savedata, room, global_savedata, _TRUNCATE);
    }
    ReleaseSRWLockExclusive(&global_recordLock);
    return any;
}

static DWORD WINAPI recordWriter(LPVOID) {
    LONG droppedReported = 0;
    char savedata[savedataRoom];
    for (;;) {
        WaitForSingleObject(global_recordWork, INFINITE);
        RecordJob job;
        while (takeRecordJob(&job, savedata, sizeof(savedata))) {
            if (job.kind == jobWrite) writeRecord(&job, savedata);
            else if (job.kind == jobRead) readRecords(&job, savedata);
            else decideLater(&job);
            playthroughDropped(job.playthrough);
        }
        const LONG dropped = global_jobsDropped;
        if (dropped != droppedReported) {
            writeLog("RECORD %ld record(s) were not written because %d were "
                     "already waiting, so their save folders keep the record "
                     "they had", (long)(dropped - droppedReported),
                     recordJobs);
            droppedReported = dropped;
        }
    }
}

static void describeSeed(char* out, size_t room) {
    size_t n = 0;
    out[0] = 0;
    const unsigned long long seed = (unsigned long long)global_seed;
    const unsigned long milliseconds = (unsigned long)global_seedMilliseconds;
    if (global_seedSource == seedFromNothing)
        addText(out, room, &n, "No seed yet: no playthrough was begun and no "
                "save loaded since the game started, so each pickup takes "
                "its own random amount");
    else if (global_seedSource == seedBeingDecided)
        addText(out, room, &n, "No seed yet: the records for save folder %s "
                "are still being read, so a pickup set up now takes its own "
                "random amount", global_seedFolder);
    else if (global_seedSource == seedFromNewPlaythrough)
        addText(out, room, &n, "Seed %llu, from a new playthrough (%s)", seed,
                global_seedBeganBy);
    else if (global_seedSource == seedFromOwnRecord)
        addText(out, room, &n, "Seed %llu, from the record of save folder %s "
                "(playing time %lu milliseconds)", seed, global_seedFolder,
                milliseconds);
    else if (global_seedSource == seedFromOtherRecord)
        addText(out, room, &n, "Seed %llu, from the record of another save "
                "folder, %s, with the same playing time (%lu milliseconds), "
                "for save folder %s", seed, global_seedOtherFolder,
                milliseconds, global_seedFolder);
    else
        addText(out, room, &n, "Seed %llu, derived from the save's playing "
                "time (%lu milliseconds) for save folder %s, which had no "
                "matching record", seed, milliseconds, global_seedFolder);

    if (global_lastRecordState == recordNone) {
        addText(out, room, &n, "; last record: none yet");
        return;
    }
    char playing[64];
    if (global_lastRecordTimeKnown)
        formatInto(playing, sizeof(playing), "playing time %lu milliseconds",
                   (unsigned long)global_lastRecordMilliseconds);
    else
        formatInto(playing, sizeof(playing), "playing time not known");
    addText(out, room, &n, "; last record: save folder %s, %s, ",
            global_lastRecordFolder, playing);
    if (global_lastRecordState == recordQueued)
        addText(out, room, &n, "queued");
    else if (global_lastRecordState == recordWritten)
        addText(out, room, &n, "written");
    else if (global_lastRecordState == recordGone)
        addText(out, room, &n, "not written, its save folder is gone");
    else if (global_lastRecordState == recordDropped)
        addText(out, room, &n, "not written, too many records were waiting");
    else if (global_lastRecordError)
        addText(out, room, &n, "failed (Windows error %lu)",
                (unsigned long)global_lastRecordError);
    else
        addText(out, room, &n, "failed");
}





















struct RecordSites {
    const char* names;
    int         fullNameLoadAt;
    int         fullNameStoreAt;
    int         otherNameAt[3];
    const char* serialised;
    int         serialisedHookAt;
    const char* serialisedSite;
    int         serialisedRegister;
    int         getterCallAt;
    int         writtenFormatBack;
    int         writtenPathMadeBack;
    int         writtenRenamedBack;
    const char* read;
    int         readHookAt;
    const char* applied;
    int         appliedHookAt;
    int         appliedFrameAt;
    int         applierCallAt;
    const char* staged;
    int         stagedHookAt;
    const char* stagedSite;
    int         stagedErrorAt;
    int         stagedRunCallAt;
};

static const RecordSites partOneRecordSites = {
    "49 8B 96 ?? ?? ?? ?? 49 89 9E ?? ?? ?? ?? 49 89 B6 ?? ?? ?? ?? "
    "4D 89 A6 ?? ?? ?? ?? 49 89 BE ?? ?? ?? ??",
    3, 10, { 17, 24, 31 },
    "C5 FB 10 85 58 49 00 00 C5 FB 59 05 ?? ?? ?? ?? C4 E1 FB 2C D0 "
    "?? ?? ?? ?? ?? E8",
    21, "8B D2 48 8B CE", LOADER_REGISTER_RDX, 0,
    0xD1, 0xC5, 0x47,
    "C5 FC 10 41 18 48 8D 44 24 70 BA 00 04 00 00 C5 FC 11 44 24 70 "
    "?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? "
    "48 8D 4D D0 C5 F8 77 E8",
    33,
    "8B 45 ?? BA 30 00 00 00 C5 F8 57 C0 C4 E1 FB 2A C0 C5 FB 5E 05 ?? ?? ?? "
    "?? C4 C1 7B 11 86 58 49 00 00 8B C7 C5 F0 57 C9 C4 E1 F3 2A C8 C5 F3 5E "
    "05 ?? ?? ?? ?? C4 C1 7B 11 86 60 49 00 00",
    62, 2, 0,
    "8B 53 14 89 4C 24 20 48 8B CB 89 44 24 44 E8 ?? ?? ?? ?? "
    "?? ?? ?? ?? ?? ?? ?? 75 ?? 84 C0 75 ?? 48 8B CB E8",
    19, "44 39 B3 C0 00 00 00", 0xC0, 35
};

static const RecordSites partTwoRecordSites = {
    "49 8B 96 ?? ?? ?? ?? 4C 8B C7 49 8B 06 49 8B CE 49 89 B6 ?? ?? ?? ?? "
    "49 89 9E ?? ?? ?? ?? 49 89 BE ?? ?? ?? ??",
    3, 33, { 19, 26, 0 },
    "48 BA 7F 2C D5 D6 FA B3 39 77 48 8B CF E8 ?? ?? ?? ?? 49 8B CF E8 "
    "?? ?? ?? ?? ?? ?? ?? ?? ?? E8",
    26, "8B D0 48 8B CF", LOADER_REGISTER_RAX, 21,
    0xF8, 0xEC, 0x64,
    "C4 C1 7C 10 40 18 48 8D 45 D0 BA 00 04 00 00 C5 FC 11 45 D0 "
    "?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? "
    "48 8D 4D 30 C5 F8 77 E8",
    32,
    "4C 8B 7D ?? 49 8B CE 8B 55 ?? 45 8B C7 E8 ?? ?? ?? ??",
    18, 9, 13,
    "4C 8B 4B 40 4C 8D 44 24 44 8B 53 14 48 8B CB E8 ?? ?? ?? ?? "
    "?? ?? ?? ?? ?? ?? ?? 0F 85 ?? ?? ?? ?? 84 C0 75 ?? 48 8B CB E8",
    20, "44 39 BB D8 00 00 00", 0xD8, 40
};

static const RecordSites* global_recordSites = &partOneRecordSites;

static const char* const playthroughStartsBody =
    "48 89 6C 24 18 48 89 74 24 20 57 41 56 41 57 48 83 EC 30 48 8B 3D ?? ?? "
    "?? ?? 33 ED 8B 87 A0 40 00 00 44 8D 75 01 89 87 9C 40 00 00";
static const char* const playthroughStartsOpening = "48 89 5C 24 10";

static const char* const chapterSelectClears =
    "83 FF 03 75 ?? 48 8B CE E8 ?? ?? ?? ?? 48 8B CE E8 ?? ?? ?? ?? 8D 4F FF";
static const int firstClearCallAt = 8;
static const int secondClearCallAt = 16;
static const char* const partTwoClearOpening = "48 C7 81 ?? ?? ?? ?? 00 00 00 00";
static const int partTwoClearLength = 11;
static const int secondClearAfter = 16;
static const char* const clearCallFollows = "48 8B CE E8";

static const char* const encounterStartBody =
    "57 48 83 EC 40 8B 05 ?? ?? ?? ?? 48 8D 4C 24 50 89 44 24 50 "
    "E8 ?? ?? ?? ?? 48 63 0D ?? ?? ?? ?? 48 6B D9 68 48 03 58 08 "
    "8B 05 ?? ?? ?? ?? 83 F8 FF 74 11 83 F8 06 7D 0C "
    "48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? "
    "BA 01 00 00 00 48 8D 0D ?? ?? ?? ?? E8";
static const char* const encounterStartOpening = "48 89 5C 24 10";
static const int selectionModeCallAt = 80;
static const char* const selectionModeSetter =
    "40 53 48 83 EC 20 8B 81 ?? ?? ?? ?? 48 8B D9 89 81 ?? ?? ?? ?? "
    "C7 81 ?? ?? ?? ?? FF FF FF FF 89 91";
static const char* const encounterMenuCall =
    "83 F8 01 75 ?? E8 ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B 5C 24 48 "
    "C6 87 ?? ?? ?? ?? 00";
static const int encounterMenuStartCallAt = 10;

static const char* const timePlayingGetter = "C5 FB 10 81 ?? ?? ?? ?? C5 FB 59 0D";
static const int getterTimeAt = 4;
static const char* const timePlayingApplier =
    "C5 F8 57 C0 8B C2 C4 E1 FB 2A C0 C5 FB 5E 05 ?? ?? ?? ?? 41 8B C0 "
    "C5 F0 57 C9 C4 E1 F3 2A C8 C5 FB 11 81 ?? ?? ?? ?? C5 F3 5E 05 ?? ?? ?? "
    "?? C5 FB 11 81 ?? ?? ?? ?? C3";
static const int applierTimeAt = 35;
static const int applierChapterAt = 51;

static const char* const saveWrittenPattern =
    "E8 ?? ?? ?? ?? C5 FA 10 0D ?? ?? ?? ?? 48 8B C8 E8 ?? ?? ?? ?? "
    "?? ?? ?? ?? ?? ?? ?? E9 ?? ?? ?? ?? 48 85 D2 75 ?? B2 01 48 8B CB E8";
static const int saveWrittenHookAt = 21;
static const char* const saveWrittenSite = "C7 43 10 02 00 00 00";
static const char* const writtenPathMade = "48 8D 8D ?? ?? ?? ??";
static const char* const writtenPathRenamed = "4C 8D 8D ?? ?? ?? ??";
static const int savedataLoadBack = 7;
static const char* const savedataLoad = "4C 8D 0D ?? ?? ?? ??";
static const int folderPassedBack = 12;
static const char* const folderPassed = "48 89 44 24 20";
static const char* const timeAppliedSite = "48 8B 0D ?? ?? ?? ??";

static const char* const savePathFormatLoad = "4C 8D 05 ?? ?? ?? ??";
static const char* const savePathFormat = "%s/%s/USR-DATA";

static int loadsSavePathFormat(uint64_t at) {
    if (!codeHolds(at, savePathFormatLoad)) return 0;
    char text[32];
    copyText(text, sizeof(text), ripTarget(at, 3, 7));
    return strcmp(text, savePathFormat) == 0;
}

static uint64_t calledFunction(uint64_t call, const char* pattern) {
    if (!codeHolds(call, "E8")) return 0;
    const uint64_t target = ripTarget(call, 1, 5);
    if (target < global_textBase || target >= global_textBase + global_textSize
        || !codeHolds(target, pattern))
        return 0;
    return target;
}

static int gameFunctionAt(uint64_t at, GameFunction* function) {
    DWORD64 imageBase = 0;
    const PRUNTIME_FUNCTION entry =
        RtlLookupFunctionEntry((DWORD64)at, &imageBase, nullptr);
    if (!entry || (entry->UnwindData & 1u)) return 0;
    uint64_t frame = 0;
    uint8_t prologue = 0;
    int ok = 0;
    LYING_GUARD_TRY {
        const uint8_t* info = (const uint8_t*)(imageBase + entry->UnwindData);
        const uint16_t* codes = (const uint16_t*)(info + 4);
        const int count = info[2];
        prologue = info[1];
        ok = (info[0] & 7) == 1 && ((info[0] >> 3) & UNW_FLAG_CHAININFO) == 0
          && (info[3] & 0x0F) == 0;
        for (int i = 0; ok && i < count; ) {
            const int operation = (codes[i] >> 8) & 0x0F;
            const int detail = (codes[i] >> 12) & 0x0F;
            if (operation == 0) {
                frame += 8;
                i += 1;
            } else if (operation == 1 && detail == 0 && i + 1 < count) {
                frame += 8ull * codes[i + 1];
                i += 2;
            } else if (operation == 1 && detail == 1 && i + 2 < count) {
                frame += (uint64_t)codes[i + 1] | ((uint64_t)codes[i + 2] << 16);
                i += 3;
            } else if (operation == 2) {
                frame += 8ull * (uint64_t)detail + 8;
                i += 1;
            } else if (operation == 4 || operation == 8) {
                i += 2;
            } else if (operation == 5 || operation == 9) {
                i += 3;
            } else {
                ok = 0;
            }
        }
    } LYING_GUARD_EXCEPT { ok = 0; }
    if (!ok) return 0;
    function->begin = imageBase + entry->BeginAddress;
    function->end = imageBase + entry->EndAddress;
    function->bodyAt = function->begin + prologue;
    function->frame = frame;
    return 1;
}

static int fieldAgrees(uint64_t at, int32_t* field) {
    int32_t value = 0;
    if (!readInt32(at, &value) || value <= 0 || value > 0xFFFF) return 0;
    if (!*field) *field = value;
    return value == *field;
}

static int isClear(uint64_t at, int32_t* field) {
    if (at < global_textBase || at >= global_textBase + global_textSize
        || !codeHolds(at + (uint64_t)partTwoClearLength, "C3"))
        return 0;
    if (codeHolds(at, loaderJumpEleven)) return 1;
    return codeHolds(at, partTwoClearOpening) && fieldAgrees(at + 3, field);
}

static uint64_t findPartTwoPlaythroughStarts(int32_t* timeField,
                                             int32_t* chapterField) {
    *timeField = 0;
    *chapterField = 0;
    const uint64_t chapterSelect = onlyPlaceIn(chapterSelectClears);
    if (!chapterSelect) return 0;
    const uint64_t clear =
        ripTarget(chapterSelect + (uint64_t)firstClearCallAt, 1, 5);
    const uint64_t second =
        ripTarget(chapterSelect + (uint64_t)secondClearCallAt, 1, 5);
    if (second != clear + (uint64_t)secondClearAfter
        || !isClear(clear, timeField) || !isClear(second, chapterField))
        return 0;

    uint64_t calls[partTwoPlaythroughCalls + 1];
    if (callSitesOf(clear, calls, partTwoPlaythroughCalls + 1)
        != partTwoPlaythroughCalls)
        return 0;
    uint64_t callers[partTwoPlaythroughCalls];
    for (int i = 0; i < partTwoPlaythroughCalls; ++i) {
        callers[i] = calls[i] + 5;
        if (!codeHolds(callers[i], clearCallFollows)
            || ripTarget(callers[i] + 3, 1, 5) != second)
            return 0;
    }
    for (int i = 0; i < partTwoPlaythroughCalls; ++i)
        global_playthroughCallers[i] = callers[i];
    return clear;
}

static uint64_t findEncounterSelect() {
    const uint64_t body = onlyPlaceIn(encounterStartBody);
    const uint64_t start = body ? body - 5 : 0;
    if (!start
        || !(codeHolds(start, encounterStartOpening)
             || codeHolds(start, loaderJumpFive))
        || !calledFunction(body + (uint64_t)selectionModeCallAt,
                           selectionModeSetter))
        return 0;
    const uint64_t menu = onlyPlaceIn(encounterMenuCall);
    if (!menu
        || ripTarget(menu + (uint64_t)encounterMenuStartCallAt, 1, 5) != start)
        return 0;
    global_encounterMenuReturn =
        menu + (uint64_t)encounterMenuStartCallAt + 5;
    return start;
}

static const char* findRecordPlaces() {
    const RecordSites* site = global_recordSites;

    const uint64_t names = onlyPlaceIn(site->names);
    int32_t fullLoad = 0, full = 0;
    int namesRead = names && readInt32(names + site->fullNameLoadAt, &fullLoad)
                 && readInt32(names + site->fullNameStoreAt, &full)
                 && fullLoad == full && full > 0 && full <= 0xFFFF;
    for (const int at : site->otherNameAt) {
        int32_t other = 0;
        if (namesRead && at)
            namesRead = readInt32(names + at, &other) && other != full;
    }
    if (!namesRead) return "place a process keeps its full name";
    global_fullNameAt = full;

    int32_t timeField = 0, chapterField = 0;
    uint64_t starts = 0;
    if (global_partTwo) {
        starts = findPartTwoPlaythroughStarts(&timeField, &chapterField);
    } else {
        const uint64_t body = onlyPlaceIn(playthroughStartsBody);
        if (body && (codeHolds(body - 5, playthroughStartsOpening)
                     || codeHolds(body - 5, loaderJumpFive)))
            starts = body - 5;
    }
    if (!starts) return "beginning of a new playthrough";
    global_playthroughStartsAt = starts;

    const uint64_t serialised = onlyPlaceIn(site->serialised);
    const uint64_t serialisedAt =
        serialised ? serialised + (uint64_t)site->serialisedHookAt : 0;
    const uint64_t getter = serialised && site->getterCallAt
        ? calledFunction(serialised + site->getterCallAt, timePlayingGetter)
        : 0;
    if (!serialised
        || !(codeHolds(serialisedAt, site->serialisedSite)
             || codeHolds(serialisedAt, loaderJumpFive))
        || (site->getterCallAt
            && (!getter || !fieldAgrees(getter + getterTimeAt, &timeField))))
        return "making of a save's time playing into milliseconds";
    global_timeSerialisedAt = serialisedAt;
    global_serialisedRegister = site->serialisedRegister;

    const uint64_t written = onlyPlaceIn(saveWrittenPattern);
    const uint64_t writtenAt =
        written ? written + (uint64_t)saveWrittenHookAt : 0;
    int32_t made = 0, renamed = 0;
    GameFunction update = {};
    if (!written
        || !gameFunctionAt(writtenAt, &update) || writtenAt < update.bodyAt
        || !(codeHolds(writtenAt, saveWrittenSite)
             || codeHolds(writtenAt, loaderJumpSeven))
        || !loadsSavePathFormat(writtenAt - (uint64_t)site->writtenFormatBack)
        || !codeHolds(writtenAt - (uint64_t)site->writtenPathMadeBack,
                      writtenPathMade)
        || !readInt32(writtenAt - (uint64_t)site->writtenPathMadeBack + 3,
                      &made)
        || !codeHolds(writtenAt - (uint64_t)site->writtenRenamedBack,
                      writtenPathRenamed)
        || !readInt32(writtenAt - (uint64_t)site->writtenRenamedBack + 3,
                      &renamed)
        || made != renamed)
        return "place a save is written";
    global_saveWrittenAt = writtenAt;
    global_writtenPathAt = made;
    global_saveMachineUpdate = update;

    const uint64_t read = onlyPlaceIn(site->read);
    const uint64_t readAt = read ? read + (uint64_t)site->readHookAt : 0;
    if (!read
        || !(loadsSavePathFormat(readAt) || codeHolds(readAt, loaderJumpSeven))
        || !(codeHolds(readAt - (uint64_t)savedataLoadBack, savedataLoad)
             || codeHolds(readAt - (uint64_t)savedataLoadBack,
                          loaderJumpSeven))
        || !(codeHolds(readAt - (uint64_t)folderPassedBack, folderPassed)
             || codeHolds(readAt - (uint64_t)folderPassedBack,
                          loaderJumpFive)))
        return "place a save is read";
    global_saveReadAt = readAt;

    const uint64_t applied = onlyPlaceIn(site->applied);
    const uint64_t appliedAt =
        applied ? applied + (uint64_t)site->appliedHookAt : 0;
    const uint64_t applier = applied && site->applierCallAt
        ? calledFunction(applied + site->applierCallAt, timePlayingApplier)
        : 0;
    int8_t frame = 0;
    int frameRead = 0;
    if (applied) {
        LYING_GUARD_TRY {
            frame = *(const volatile int8_t*)(applied + site->appliedFrameAt);
            frameRead = 1;
        } LYING_GUARD_EXCEPT { frameRead = 0; }
    }
    if (!applied || !frameRead
        || !(codeHolds(appliedAt, timeAppliedSite)
             || codeHolds(appliedAt, loaderJumpSeven))
        || (site->applierCallAt
            && (!applier || !fieldAgrees(applier + applierTimeAt, &timeField)
                || !fieldAgrees(applier + applierChapterAt, &chapterField))))
        return "place a save's time playing is restored";
    global_timeAppliedAt = appliedAt;
    global_appliedTimeAt = frame;

    const uint64_t staged = onlyPlaceIn(site->staged);
    const uint64_t stagedAt =
        staged ? staged + (uint64_t)site->stagedHookAt : 0;
    const uint64_t runCall =
        staged ? staged + (uint64_t)site->stagedRunCallAt : 0;
    const uint64_t runAt = staged ? ripTarget(runCall, 1, 5) : 0;
    GameFunction run = {};
    if (!staged
        || !(codeHolds(stagedAt, site->stagedSite)
             || codeHolds(stagedAt, loaderJumpSeven))
        || !codeHolds(runCall, "E8") || !gameFunctionAt(runAt, &run)
        || run.begin != runAt)
        return "place a save's copy is staged";
    global_saveStagedAt = stagedAt;
    global_stagedErrorAt = site->stagedErrorAt;
    global_saveMachineRun = run;
    global_saveJobReturn = runCall + 5;
    return nullptr;
}

static void installRecords() {
    const char* missing = findRecordPlaces();
    if (missing) {
        InterlockedExchange(&global_recordsFailed, 1);
        writeLog("RECORD the game's %s was not found where expected, so "
                 "Randomise Pickup Sizes gives each pickup a new random "
                 "amount every time it is set up, and no save is given a "
                 "record", missing);
        return;
    }
    global_recordWork = CreateEventA(nullptr, FALSE, FALSE, nullptr);
    const HANDLE writer = global_recordWork
        ? CreateThread(nullptr, 0, recordWriter, nullptr, 0, nullptr)
        : nullptr;
    if (!writer) {
        InterlockedExchange(&global_recordsFailed, 1);
        writeLog("RECORD the thread that writes the records could not be "
                 "started (Windows error %lu), so Randomise Pickup Sizes "
                 "gives each pickup a new random amount every time it is set "
                 "up, and no save is given a record", GetLastError());
        return;
    }
    CloseHandle(writer);

    struct RecordHook {
        const char*        name;
        uint64_t           at;
        LoaderHookCallback callback;
        const char*        what;
    };
    const RecordHook hooks[] = {
        { "lying_playthrough_starts", global_playthroughStartsAt,
          playthroughStarts, "beginning of a new playthrough" },
        { "lying_time_serialised", global_timeSerialisedAt,
          timeSerialised, "making of a save's time playing into "
                          "milliseconds" },
        { "lying_save_written", global_saveWrittenAt, saveWritten,
          "place a save is written" },
        { "lying_save_read", global_saveReadAt, saveRead,
          "place a save is read" },
        { "lying_time_applied", global_timeAppliedAt, timeApplied,
          "place a save's time playing is restored" },
        { "lying_save_staged", global_saveStagedAt, saveStaged,
          "place a save's copy is staged" },
    };
    for (const RecordHook& hook : hooks) {
        if (loaderHookAddress(hook.name, hook.at, hook.callback, nullptr))
            continue;
        InterlockedExchange(&global_recordsFailed, 1);
        writeLog("RECORD the game's %s could not be hooked, so Randomise "
                 "Pickup Sizes gives each pickup a new random amount every "
                 "time it is set up, and no save is given a record",
                 hook.what);
        return;
    }
    if (global_partTwo) {
        const uint64_t encounter = findEncounterSelect();
        if (!encounter
            || !loaderHookAddress("lying_encounter_starts", encounter,
                                  encounterStarts, nullptr))
            writeLog("RECORD the game's start of an encounter was %s, so "
                     "encounter select, Next, Replay and Restart Encounter "
                     "keep the playthrough that was current",
                     encounter ? "not hooked" : "not found where expected");
    }
    InterlockedExchange(&global_recordsOn, 1);
}


static volatile LONG global_installed = 0;

static const DWORD promptWaitMilliseconds = 120000u;

static DWORD WINAPI reporting(LPVOID) {
    LONG noHandleReported = 0;
    int fullReported = 0;
    int promptReported = 0;
    for (;;) {
        Sleep(1000);
        if (!promptReported && global_promptFailure) {
            promptReported = 1;
            writeLog(global_promptFailure == promptNoMemoryScope
                         ? "PROMPT the game's memory for documents was not open "
                           "when it read the crafting materials' prompt, so "
                           "crafting pickups show no number"
                         : "PROMPT the game's parser could not read the crafting "
                           "materials' prompt with a number, so crafting pickups "
                           "show no number");
        }
        if (!promptReported && global_promptHookedAt
            && !global_promptDocumentTried
            && GetTickCount() - global_promptHookedAt
                   > promptWaitMilliseconds) {
            promptReported = 1;
            writeLog("PROMPT the game did not read the crafting materials' "
                     "prompt in the two minutes after this plugin hooked its "
                     "reader, so crafting pickups show no number");
        }
        if (global_noHandle != noHandleReported) {
            noHandleReported = global_noHandle;
            writeLog("PICKUP %ld pickup(s) had no handle when set up, so a "
                     "change to the multipliers reaches them only when the "
                     "level is loaded again", noHandleReported);
        }
        if (global_liveFull && !fullReported) {
            fullReported = 1;
            writeLog("PICKUP there is room to remember %d standing pickup(s) "
                     "and the level has more, so the ones past that keep what "
                     "they were given until the level is loaded again",
                     LYING_MAX_LIVE_PICKUPS);
        }
    }
}






static const char* const scriptLookupSignature =
    "const struct ScriptValue *__cdecl ScriptManager::Lookup(class StringId64)";
typedef const uint64_t* (*ScriptLookupFn)(uint64_t symbol);

struct MagazineWeapon {
    const char* name;
    int         base;
    int         add;
    int         owner;
    int         inNoReturn;
};

static const MagazineWeapon partOneMagazines[] = {
    { "t1x-pistol-9mm",              6,   2 },
    { "t1x-pistol-revolver",         6,   0 },
    { "t1x-pistol-uber",             1,   1 },
    { "t1x-pistol-shotgun",          2,   1 },
    { "t1x-shotgun-pump",            4,   1 },
    { "t1x-rifle-bolt",              1,   1 },
    { "t1x-rifle-bolt-m24",          3,   0 },
    { "t1x-assault-rifle-automatic", 30,  0 },
    { "t1x-flamethrower",            100, 0 },
};

static const MagazineWeapon partTwoMagazines[] = {
    { "pistol-beretta",                     6,   4, sideEllie,    1 },
    { "pistol-glock",                       6,   4, sideAbby,     1 },
    { "pistol-revolver-taurus",             6,   0, sideEllie,    1 },
    { "pistol-xcaliber",                    1,   0, sideAbby,     1 },
    { "rifle-remington-bolt",               3,   3, sideEllie,    1 },
    { "rifle-vepr",                         9,   3, sideAbby,     1 },
    { "rifle-mpx5",                         20,  0, sideEllie,    1 },
    { "shotgun-remington-pump",             4,   2, sideEllie,    1 },
    { "shotgun-baserri-over-under",         2,   0, sideAbby,     1 },
    { "shotgun-dbl-barrel-abby",            2,   0, sideAbby,     0 },
    { "pistol-revolver-owen-player",        6,   0, sideAbby,     0 },
    { "crossbow",                           1,   4, sideAbby,     1 },
    { "flamethrower",                       100, 0, sideAbby,     1 },
    { "pistol-revolver-joel-player",        12,  0, noReturnOnly, 1 },
    { "rifle-tommy-abby-player",            2,   0, noReturnOnly, 1 },
    { "rifle-assault-firefly-ellie-player", 30,  0, noReturnOnly, 1 },
    { "shotgun-remington-pump-bill",        6,   0, noReturnOnly, 1 },
};

#define LYING_MAGAZINE_WEAPONS 24
#define LYING_MAGAZINE_LEVELS  16
#define LYING_MAGAZINE_CHECK_MS 1000u

static const int mostMagazine = 16384;

static_assert(sizeof(partOneMagazines) / sizeof(partOneMagazines[0])
                  <= LYING_MAGAZINE_WEAPONS,
              "LYING_MAGAZINE_WEAPONS must hold every weapon of partOneMagazines");
static_assert(sizeof(partTwoMagazines) / sizeof(partTwoMagazines[0])
                  <= LYING_MAGAZINE_WEAPONS,
              "LYING_MAGAZINE_WEAPONS must hold every weapon of partTwoMagazines");

static const size_t weaponRecordBytes = 0x90;
static const size_t partOneFirearmBytes = 0x398;
static const size_t partTwoFirearmBytes = 0x2E0;

struct MagazineCopy {
    uint64_t setType;
    uint8_t  set[16];
    uint64_t levelsType;
    uint8_t  levels[LYING_MAGAZINE_LEVELS * 0x18];
};

struct RecordCopy {
    uint64_t weaponType;
    uint8_t  weapon[weaponRecordBytes];
    uint64_t firearmType;
    uint8_t  firearm[partOneFirearmBytes > partTwoFirearmBytes
                     ? partOneFirearmBytes : partTwoFirearmBytes];
};

struct MagazineState {
    int      on;
    int      base, add;
    uint64_t defSlot;
    uint64_t record;
    int      shared;
    int      ownRecord;
    int      copyFailed;
    uint64_t firearm;
    unsigned gameBase;
    uint64_t slot;
    uint64_t set;
    uint64_t levelsAt;
    unsigned levels;
    unsigned gameLevel[LYING_MAGAZINE_LEVELS];
    int      copied;
    MagazineCopy copy;
    RecordCopy   recordCopy;
};

static const MagazineWeapon* global_magazineWeapons = partOneMagazines;
static int global_magazineWeaponCount = 0;
static MagazineState global_magazine[LYING_MAGAZINE_WEAPONS];
static int global_magazinesOn = 0;
static int global_magazinesRead = 0;
static int global_magazinesChanged = 0;
static uint64_t global_scriptLookup = 0;
static DWORD global_magazinesCheckedAt = 0;
static int global_magazinesFailed = 0;

static void readMagazineSettings() {
    char key[128];
    int anyOn = 0;
    for (int w = 0; w < global_magazineWeaponCount; ++w) {
        const MagazineWeapon* g = &global_magazineWeapons[w];
        MagazineState* m = &global_magazine[w];
        const int inForce = !global_partTwo
            || (global_noReturn ? g->inNoReturn : g->owner != noReturnOnly);
        if (!inForce) {
            m->on = 0;
            m->base = g->base;
            m->add = g->add;
            continue;
        }
        const char* const section = sectionOf(sectionMagazines, g->owner);
        settingKey(key, sizeof(key), "%schange-magazines",
                   keyPrefixOf(section));
        m->on = settingInt(section, key, 0) != 0;
        anyOn |= m->on;
        settingKey(key, sizeof(key), "%smagazine-%s", keyPrefixOf(section),
                   g->name);
        m->base = settingInt(section, key, g->base);
        if (m->base < 1 || m->base > 9999) m->base = g->base;
        m->base = dailyCapped(m->base, g->base);
        settingKey(key, sizeof(key), "%smagazine-add-%s", keyPrefixOf(section),
                   g->name);
        m->add = settingInt(section, key, g->add);
        if (m->add < 0 || m->add > 999) m->add = g->add;
        m->add = dailyCapped(m->add, g->add);
    }
    global_magazinesOn = anyOn;
    global_magazinesRead = 1;
}

static int writeGameDword(uint64_t address, unsigned value) {
    if (address < LYING_SMALLEST_POINTER
        || address > LYING_LARGEST_POINTER)
        return 0;
    int ok = 0;
    LYING_GUARD_TRY { *(volatile unsigned*)address = value; ok = 1; }
    LYING_GUARD_EXCEPT { ok = 0; }
    return ok;
}

static int writeGameQword(uint64_t address, uint64_t value) {
    if (address < LYING_SMALLEST_POINTER
        || address > LYING_LARGEST_POINTER)
        return 0;
    int ok = 0;
    LYING_GUARD_TRY { *(volatile uint64_t*)address = value; ok = 1; }
    LYING_GUARD_EXCEPT { ok = 0; }
    return ok;
}

static int readGameDword(uint64_t address, unsigned* out) {
    uint64_t word = 0;
    if (!readQword(address & ~7ull, &word)) return 0;
    *out = (unsigned)(word >> (8 * (address & 7)));
    return 1;
}

static int gameMap(const char* symbol, unsigned* count, uint64_t* ids,
                   uint64_t* records) {
    const uint64_t* value = nullptr;
    LYING_GUARD_TRY { value = ((ScriptLookupFn)global_scriptLookup)(idOfName(symbol)); }
    LYING_GUARD_EXCEPT { value = nullptr; }
    uint64_t map = 0;
    return value && readQword((uint64_t)value, &map) && map
        && readGameDword(map, count) && *count && *count <= 4096
        && readQword(map + 8, ids) && readQword(map + 16, records)
        && *ids >= LYING_SMALLEST_POINTER && *records >= LYING_SMALLEST_POINTER;
}

static uint64_t gameMapSlot(unsigned count, uint64_t ids, uint64_t records,
                            uint64_t id) {
    for (unsigned i = 0; i < count; ++i) {
        uint64_t key = 0;
        if (!readQword(ids + 8ull * i, &key)) return 0;
        if (key == id) return records + 8ull * i;
    }
    return 0;
}

static uint64_t firearmOf(uint64_t record) {
    uint64_t firearm = 0, type = 0;
    return record >= LYING_SMALLEST_POINTER && readQword(record + 0x10, &firearm)
        && firearm >= LYING_SMALLEST_POINTER && readQword(firearm - 8, &type)
        && type == idOfName("firearm-gameplay-def") ? firearm : 0;
}

static int recordShared(unsigned count, uint64_t records, uint64_t slot,
                        uint64_t record) {
    for (unsigned i = 0; i < count; ++i) {
        const uint64_t other = records + 8ull * i;
        uint64_t pointsAt = 0;
        if (other != slot && readQword(other, &pointsAt) && pointsAt == record)
            return 1;
    }
    return 0;
}

static uint64_t gameClipSlot(unsigned count, uint64_t ids, uint64_t records,
                             const char* name) {
    const uint64_t slot = gameMapSlot(count, ids, records, idOfName(name));
    uint64_t upgrades = 0, upIds = 0, upRecords = 0;
    unsigned upCount = 0;
    if (!slot || !readQword(slot, &upgrades) || upgrades < LYING_SMALLEST_POINTER
        || !readGameDword(upgrades, &upCount) || !upCount || upCount > 64
        || !readQword(upgrades + 8, &upIds) || !readQword(upgrades + 16, &upRecords))
        return 0;
    return gameMapSlot(upCount, upIds, upRecords, idOfName("clip-capacity"));
}

static void keepGameMagazine(int w, uint64_t defSlot, uint64_t record,
                             uint64_t firearm, uint64_t slot,
                             uint64_t magazineAt) {
    MagazineState* m = &global_magazine[w];
    m->defSlot = defSlot;
    m->record = record;
    m->ownRecord = 0;
    m->firearm = firearm;
    readGameDword(firearm + magazineAt, &m->gameBase);
    m->slot = slot;
    m->set = 0;
    m->levelsAt = 0;
    m->levels = 0;
    m->copied = 0;
    uint64_t set = 0, at = 0;
    unsigned levels = 0;
    if (!slot || !readQword(slot, &set) || set < LYING_SMALLEST_POINTER
        || !readGameDword(set + 4, &levels) || !levels
        || levels > LYING_MAGAZINE_LEVELS || !readQword(set + 8, &at)
        || at < LYING_SMALLEST_POINTER)
        return;
    for (unsigned k = 0; k < levels; ++k)
        if (!readGameDword(at + 0x18ull * k, &m->gameLevel[k])) return;
    m->set = set;
    m->levelsAt = at;
    m->levels = levels;
}

static int copyClipRecord(int w) {
    MagazineState* m = &global_magazine[w];
    MagazineCopy* c = &m->copy;
    int ok = readQword(m->set - 8, &c->setType)
          && readQword(m->levelsAt - 8, &c->levelsType);
    LYING_GUARD_TRY {
        if (ok) {
            memcpy(c->set, (const void*)m->set, sizeof(c->set));
            memcpy(c->levels, (const void*)m->levelsAt, 0x18ull * m->levels);
        }
    } LYING_GUARD_EXCEPT { ok = 0; }
    if (!ok) return 0;
    const uint64_t levels = (uint64_t)(uintptr_t)c->levels;
    memcpy(c->set + 8, &levels, sizeof(levels));
    if (!writeGameQword(m->slot, (uint64_t)(uintptr_t)c->set)) return 0;
    m->copied = 1;
    return 1;
}

static int copyWeaponRecord(int w) {
    MagazineState* m = &global_magazine[w];
    RecordCopy* c = &m->recordCopy;
    const size_t firearmBytes = global_partTwo ? partTwoFirearmBytes
                                               : partOneFirearmBytes;
    int ok = readQword(m->record - 8, &c->weaponType)
          && readQword(m->firearm - 8, &c->firearmType);
    LYING_GUARD_TRY {
        if (ok) {
            memcpy(c->weapon, (const void*)m->record, sizeof(c->weapon));
            memcpy(c->firearm, (const void*)m->firearm, firearmBytes);
        }
    } LYING_GUARD_EXCEPT { ok = 0; }
    if (!ok) return 0;
    const uint64_t firearm = (uint64_t)(uintptr_t)c->firearm;
    memcpy(c->weapon + 0x10, &firearm, sizeof(firearm));
    if (!writeGameQword(m->defSlot, (uint64_t)(uintptr_t)c->weapon)) return 0;
    m->ownRecord = 1;
    return 1;
}

static void magazinesOnGameThread(int now) {
    if (!global_scriptLookup || global_magazinesFailed) return;
    if (!global_magazinesRead || now) readMagazineSettings();
    const DWORD tick = GetTickCount();
    if (!now && tick - global_magazinesCheckedAt < LYING_MAGAZINE_CHECK_MS) return;
    global_magazinesCheckedAt = tick;
    if (!global_magazinesOn && !global_magazinesChanged) return;

    unsigned defCount = 0, upCount = 0;
    uint64_t defIds = 0, defRecords = 0, upIds = 0, upRecords = 0;
    if (!gameMap("*weapon-gameplay-defs*", &defCount, &defIds, &defRecords)
        || !gameMap("*weapon-upgrades*", &upCount, &upIds, &upRecords))
        return;
    const uint64_t magazineAt = global_partTwo ? 0x98 : 0xF8;

    uint64_t firearms[LYING_MAGAZINE_WEAPONS] = {};
    for (int w = 0; w < global_magazineWeaponCount; ++w) {
        MagazineState* m = &global_magazine[w];
        const char* name = global_magazineWeapons[w].name;
        const uint64_t defSlot = gameMapSlot(defCount, defIds, defRecords,
                                             idOfName(name));
        uint64_t pointsAt = 0;
        if (!defSlot || !readQword(defSlot, &pointsAt)) continue;
        const int own = m->ownRecord && defSlot == m->defSlot
            && pointsAt == (uint64_t)(uintptr_t)m->recordCopy.weapon;
        const uint64_t record = own ? m->record : pointsAt;
        const uint64_t firearm = firearmOf(record);
        if (!firearm) continue;
        const uint64_t slot = gameClipSlot(upCount, upIds, upRecords, name);
        uint64_t clipAt = 0;
        if (slot) readQword(slot, &clipAt);
        if (defSlot != m->defSlot || record != m->record
            || firearm != m->firearm || slot != m->slot
            || (m->ownRecord && !own)
            || (m->copied && clipAt != (uint64_t)(uintptr_t)m->copy.set))
            keepGameMagazine(w, defSlot, record, firearm, slot, magazineAt);
        m->shared = recordShared(defCount, defRecords, defSlot, record);
        firearms[w] = firearm;
    }

    for (int w = 0; w < global_magazineWeaponCount; ++w) {
        MagazineState* m = &global_magazine[w];
        const uint64_t firearm = firearms[w];
        if (!firearm) continue;

        if (!m->on) {
            if (m->ownRecord) writeGameQword(m->defSlot, m->record);
            m->ownRecord = 0;
            writeGameDword(firearm + magazineAt, m->gameBase);
            if (m->copied && m->slot) writeGameQword(m->slot, m->set);
            for (unsigned k = 0; k < m->levels; ++k)
                writeGameDword(m->levelsAt + 0x18ull * k, m->gameLevel[k]);
            m->record = 0;
            continue;
        }

        uint64_t target = firearm;
        if (m->shared) {
            if (!m->ownRecord && !copyWeaponRecord(w)) {
                if (!m->copyFailed) {
                    m->copyFailed = 1;
                    writeLog("MAGAZINE the game's record of %s could not be "
                             "copied, so its magazine is left as the game "
                             "has it", global_magazineWeapons[w].name);
                }
                continue;
            }
            target = (uint64_t)(uintptr_t)m->recordCopy.firearm;
        }

        int ownLevels = 1;
        if (m->levels && !m->copied)
            for (int other = 0; other < global_magazineWeaponCount; ++other)
                if (other != w && global_magazine[other].levels
                    && (global_magazine[other].set == m->set
                        || global_magazine[other].levelsAt == m->levelsAt)) {
                    ownLevels = copyClipRecord(w);
                    break;
                }
        unsigned held = 0;
        if (readGameDword(target + magazineAt, &held) && held != (unsigned)m->base)
            writeGameDword(target + magazineAt, (unsigned)m->base);
        if (!ownLevels) continue;
        const uint64_t levels = m->copied ? (uint64_t)(uintptr_t)m->copy.levels
                                          : m->levelsAt;
        for (unsigned k = 0; k < m->levels; ++k) {
            const int level = m->base + m->add * (int)(k + 1);
            const unsigned size = (unsigned)(level > mostMagazine
                                             ? mostMagazine : level);
            if (readGameDword(levels + 0x18ull * k, &held) && held != size)
                writeGameDword(levels + 0x18ull * k, size);
        }
    }
    global_magazinesChanged = global_magazinesOn;
}

static void installMagazines() {
    global_magazineWeapons = global_partTwo ? partTwoMagazines : partOneMagazines;
    global_magazineWeaponCount = global_partTwo
        ? (int)(sizeof(partTwoMagazines) / sizeof(partTwoMagazines[0]))
        : (int)(sizeof(partOneMagazines) / sizeof(partOneMagazines[0]));
    global_scriptLookup = loaderFindFunction("ScriptManager::Lookup",
                                             scriptLookupSignature);
    if (!global_scriptLookup)
        writeLog("MAGAZINE ScriptManager::Lookup was not found, so magazines "
                 "are left as the game has them");
}






static const char* const isPlayerJoelName = "is-player-joel?";
static const char* const nativeCallsPattern =
    "48 8D 4C 24 ?? E8 ?? ?? ?? ?? 48 8B C8 E8 ?? ?? ?? ?? 48 85 C0 74 ?? "
    "48 8B C8 E8 ?? ?? ?? ?? 33 C9 84 C0 0F 95 C1";
static const int nativeCallsMostBytes = 0x100;
static const int isPlayerCallAt = 13;
static const int isJoelCallAt = 26;
static const char* const isPlayerOpenings[] = {
    "33 C0 48 85 C9 74 ?? 44 8B 0D ?? ?? ?? ?? 48 8B 51 40",
    "33 C0 4C 8B C9 48 85 C9 74 ?? 44 8B 05 ?? ?? ?? ?? 49 8B 51 40",
};
static const char* const isJoelPattern =
    "48 83 EC ?? 80 B9 ?? ?? ?? ?? 00 75 ?? 48 8B 01 48 8D 54 24 ?? "
    "FF 90 ?? ?? ?? ?? 48 B9 ?? ?? ?? ?? ?? ?? ?? ?? 48 39 08 75 ?? B0 01";
static const int isJoelSkipAt = 6;
static const int isJoelVirtualAt = 23;
static const int isJoelIdAt = 29;

static const char* const ellieSkeletons[] = {
    "ellie-skel", "ellie-14-skel", "ellie-14-player-skel", "ellie-museum-skel",
    "dina-skel", "dina-player-skel", "lev-skel", "lev-player-skel",
    "lev-player-abby-jacket-skel", "lev-player-santa-barbara-skel",
    "yara-skel", "yara-player-skel", "mel-skel", "mel-player-skel",
    "marlene-skel", "marlene-player-skel", "marlene-sweater-player-skel",
};
static const char* const abbySkeletons[] = {
    "abby-skel", "abby-prisoner-skel", "jesse-skel", "jesse-player-skel",
    "tommy-skel", "tommy-player-skel", "manny-skel", "manny-player-skel",
    "bill-player-skel", "bill-default-player-skel", "joel-skel",
    "joel-player-skel", "joel-t1x-skel", "joel-guitar-player-skel",
};

typedef uint64_t (*IsPlayerFn)(uint64_t object);
typedef const uint64_t* (*SkeletonNameFn)(uint64_t player, uint64_t* buffer);

static const DWORD sideCheckMilliseconds = 1000u;
static const int sideLookupTries = 30;
static const int mostUnknownSkeletons = 16;

static uint64_t   global_sidePlayerHandle = 0;
static IsPlayerFn global_isPlayer = nullptr;
static int        global_skeletonSkipAt = 0;
static int        global_skeletonVirtualAt = 0;
static int        global_sideFound = 0;
static int        global_sideFailed = 0;
static int        global_sideLookups = 0;
static DWORD      global_sideCheckedAt = 0;
static uint64_t   global_unknownSkeleton[mostUnknownSkeletons];
static int        global_unknownSkeletonCount = 0;

static int inTheCode(uint64_t at) {
    return at >= global_textBase && at < global_textBase + global_textSize;
}

static void sideFailed(const char* why) {
    global_sideFailed = 1;
    writeLog("SIDE %s, so the Ellie side's settings are used whichever side "
             "is played", why);
}

static int findSkeletonName() {
    if (!global_scriptLookup) {
        sideFailed("ScriptManager::Lookup was not found");
        return 0;
    }
    global_sidePlayerHandle = partTwoPlayerHandle();
    if (!global_sidePlayerHandle) {
        sideFailed("the game's reading of the player's handle was not found "
                   "where expected");
        return 0;
    }
    const uint64_t* value = nullptr;
    LYING_GUARD_TRY {
        value = ((ScriptLookupFn)global_scriptLookup)(idOfName(isPlayerJoelName));
    } LYING_GUARD_EXCEPT { value = nullptr; }
    uint64_t native = 0, code = 0;
    if (!value || !readQword((uint64_t)value, &native) || !native) {
        if (++global_sideLookups >= sideLookupTries)
            sideFailed("the game's is-player-joel? was not found");
        return 0;
    }

    uint64_t calls = 0;
    if (readQword(native + 8, &code) && inTheCode(code))
        for (int o = 0; !calls && o < nativeCallsMostBytes; ++o)
            if (codeHolds(code + o, nativeCallsPattern)) calls = code + o;
    const uint64_t isPlayer = calls ? ripTarget(calls + isPlayerCallAt, 1, 5) : 0;
    const uint64_t isJoel = calls ? ripTarget(calls + isJoelCallAt, 1, 5) : 0;
    int playerTest = 0;
    for (const char* opening : isPlayerOpenings)
        if (inTheCode(isPlayer) && codeHolds(isPlayer, opening)) playerTest = 1;
    int32_t skipAt = 0, virtualAt = 0;
    uint64_t joel = 0;
    if (!playerTest || !inTheCode(isJoel) || !codeHolds(isJoel, isJoelPattern)
        || !readInt32(isJoel + isJoelSkipAt, &skipAt)
        || !readInt32(isJoel + isJoelVirtualAt, &virtualAt)
        || !readQword(isJoel + isJoelIdAt, &joel)
        || joel != idOfName("joel-skel")
        || skipAt <= 0 || skipAt > 0xFFFF
        || virtualAt <= 0 || virtualAt > 0xFFFF || (virtualAt & 7)) {
        sideFailed("the code of the game's is-player-joel? is not as expected");
        return 0;
    }
    global_isPlayer = (IsPlayerFn)isPlayer;
    global_skeletonSkipAt = skipAt;
    global_skeletonVirtualAt = virtualAt;
    global_sideFound = 1;
    return 1;
}

static int playerSkeleton(uint64_t* id) {
    const uint64_t player = processOfHandle(global_sidePlayerHandle);
    if (!player) return 0;
    int read = -1;
    LYING_GUARD_TRY {
        if (!global_isPlayer(player)
            || *(volatile uint8_t*)(player + (uint64_t)global_skeletonSkipAt)) {
            read = 0;
        } else {
            const uint64_t table = *(volatile uint64_t*)player;
            const uint64_t function = *(volatile uint64_t*)(
                table + (uint64_t)global_skeletonVirtualAt);
            uint64_t buffer[4] = {};
            const uint64_t* named = inTheCode(function)
                ? ((SkeletonNameFn)function)(player, buffer) : nullptr;
            if (named && readQword((uint64_t)(uintptr_t)named, id)) read = 1;
        }
    } LYING_GUARD_EXCEPT { read = -1; }
    return read;
}

static int sideOfSkeleton(uint64_t id) {
    for (const char* name : ellieSkeletons)
        if (idOfName(name) == id) return sideEllie;
    for (const char* name : abbySkeletons)
        if (idOfName(name) == id) return sideAbby;
    return 0;
}

static void unknownSkeleton(uint64_t id) {
    for (int k = 0; k < global_unknownSkeletonCount; ++k)
        if (global_unknownSkeleton[k] == id) return;
    if (global_unknownSkeletonCount >= mostUnknownSkeletons) return;
    global_unknownSkeleton[global_unknownSkeletonCount++] = id;
    writeLog("SIDE the player's skeleton is on neither side's list, so the "
             "%s side's settings, the side last decided, stay in use while "
             "it is played", global_side == sideAbby ? "Abby" : "Ellie");
}

static int sideChangedOnGameThread() {
    if (!global_partTwo || global_sideFailed) return 0;
    const DWORD tick = GetTickCount();
    if (tick - global_sideCheckedAt < sideCheckMilliseconds) return 0;
    global_sideCheckedAt = tick;
    if (!global_sideFound && !findSkeletonName()) return 0;

    uint64_t skeleton = 0;
    const int read = playerSkeleton(&skeleton);
    if (read < 0) {
        sideFailed("the player's skeleton could not be read");
        if (global_side == sideEllie) return 0;
        global_side = sideEllie;
        return 1;
    }
    if (!read) return 0;
    const int side = sideOfSkeleton(skeleton);
    if (!side) {
        unknownSkeleton(skeleton);
        return 0;
    }
    if (side == global_side) return 0;
    global_side = side;
    return 1;
}






static const char* const isRogueModeName = "is-rogue-mode?";
static const char* const isRogueModePattern =
    "33 C0 38 05 ?? ?? ?? ?? 0F 95 C0 48 89 01 48 8B C1 C3";
static const int isRogueModeCompareAt = 2;
static const char* const overallModeName = "rogue-get-overall-mode";
static const char* const overallModePattern =
    "48 63 05 ?? ?? ?? ?? 48 89 01 48 8B C1 C3";
static const int overallModeLoadAt = 0;
static const int32_t dailyRunKind = 2;

static uint64_t global_noReturnByte = 0;
static int      global_noReturnFailed = 0;
static int      global_noReturnLookups = 0;
static DWORD    global_noReturnLookedAt = 0;
static uint64_t global_runKindAt = 0;
static int      global_runKindFailed = 0;

static void noReturnFailed(const char* why) {
    global_noReturnFailed = 1;
    writeLog("NORETURN %s, so the story's settings are used in No Return "
             "too", why);
}

static void runKindFailed(const char* why) {
    global_runKindFailed = 1;
    writeLog("NORETURN %s, so every No Return run is taken for a daily run, "
             "in which no setting gives more than the game's own", why);
}

static void findRunKind() {
    const uint64_t* value = nullptr;
    LYING_GUARD_TRY {
        value = ((ScriptLookupFn)global_scriptLookup)(idOfName(overallModeName));
    } LYING_GUARD_EXCEPT { value = nullptr; }
    uint64_t native = 0, code = 0;
    const uint64_t kind = value && readQword((uint64_t)value, &native) && native
                          && readQword(native + 8, &code) && inTheCode(code)
                          && codeHolds(code, overallModePattern)
                        ? ripTarget(code + overallModeLoadAt, 3, 7) : 0;
    uint64_t readable = 0;
    if (!kind || !readQword(kind & ~7ull, &readable)) {
        runKindFailed("the game's rogue-get-overall-mode was not found as "
                      "expected");
        return;
    }
    global_runKindAt = kind;
}

static int runKindDaily(int* read) {
    *read = 1;
    if (global_runKindFailed) return 1;
    const uint64_t at = global_runKindAt;
    int32_t kind = 0;
    int done = 0;
    if (at) {
        LYING_GUARD_TRY { kind = *(volatile int32_t*)at; done = 1; }
        LYING_GUARD_EXCEPT { done = 0; }
    }
    if (!done) {
        *read = 0;
        return 1;
    }
    return kind == dailyRunKind;
}

static int findNoReturnByte() {
    const DWORD tick = GetTickCount();
    if (tick - global_noReturnLookedAt < sideCheckMilliseconds) return 0;
    global_noReturnLookedAt = tick;
    if (!global_scriptLookup) {
        noReturnFailed("ScriptManager::Lookup was not found");
        return 0;
    }
    const uint64_t* value = nullptr;
    LYING_GUARD_TRY {
        value = ((ScriptLookupFn)global_scriptLookup)(idOfName(isRogueModeName));
    } LYING_GUARD_EXCEPT { value = nullptr; }
    uint64_t native = 0, code = 0;
    if (!value || !readQword((uint64_t)value, &native) || !native) {
        if (++global_noReturnLookups >= sideLookupTries)
            noReturnFailed("the game's is-rogue-mode? was not found");
        return 0;
    }
    const uint64_t byte = readQword(native + 8, &code) && inTheCode(code)
                          && codeHolds(code, isRogueModePattern)
                        ? ripTarget(code + isRogueModeCompareAt, 2, 6) : 0;
    uint64_t readable = 0;
    if (!byte || !readQword(byte & ~7ull, &readable)) {
        noReturnFailed("the code of the game's is-rogue-mode? is not as "
                       "expected");
        return 0;
    }
    findRunKind();
    global_noReturnByte = byte;
    return 1;
}

static int noReturnChangedOnGameThread() {
    if (!global_partTwo || global_noReturnFailed) return 0;
    if (!global_noReturnByte && !findNoReturnByte()) return 0;
    int read = 1;
    uint8_t byte = 0;
    LYING_GUARD_TRY { byte = *(volatile uint8_t*)global_noReturnByte; }
    LYING_GUARD_EXCEPT { read = 0; }
    LONG run = byte != 0;
    if (!read) {
        noReturnFailed("the byte the game's is-rogue-mode? reads could not be "
                       "read");
        run = 0;
    }
    LONG daily = 0;
    if (run) {
        int kindRead = 1;
        daily = runKindDaily(&kindRead);
        if (!kindRead && !global_runKindFailed)
            runKindFailed("the run kind the game's rogue-get-overall-mode "
                          "reads could not be read");
    }
    if (run == global_noReturn && daily == global_dailyRun) return 0;
    InterlockedExchange(&global_dailyRun, daily);
    InterlockedExchange(&global_noReturn, run);
    return 1;
}

static int noReturnRunNow() {
    if (global_noReturnFailed) return 0;
    const uint64_t byte = global_noReturnByte;
    if (!byte) return global_noReturn != 0;
    uint8_t value = 0;
    int read = 0;
    LYING_GUARD_TRY { value = *(volatile uint8_t*)byte; read = 1; }
    LYING_GUARD_EXCEPT { read = 0; }
    return read ? value != 0 : global_noReturn != 0;
}

static int dailyRunNow() {
    if (!noReturnRunNow()) return 0;
    if (!global_runKindAt && !global_runKindFailed)
        return global_dailyRun != 0;
    int read = 1;
    return runKindDaily(&read);
}





static const char* const santaBarbaraChapter = "santa-barbara";
static const char* const currentTaskOpening = "48 89 5C 24 08";
static const char* const currentTaskBody =
    "48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 20 80 3D ?? ?? ?? ?? 00 41 0F "
    "B6 F0 0F B6 EA 48 8B F9 75 43 4C 8D 89 B0 00 00 00 49 8B 01 49 3B C1 74 "
    "34";
static const int currentTaskBodyAt = 5;
static const int taskManagerCompareAt = 0x0F;
static const uint64_t chapterTasksAt = 0x20;
static const uint64_t taskFullNameAt = 0x28;
static const unsigned mostMapEntries = 4096;

typedef uint64_t (*CurrentTaskFn)(uint64_t manager, unsigned char,
                                  unsigned char);

static CurrentTaskFn global_currentTask = nullptr;
static uint64_t      global_taskManager = 0;
static int           global_chapterFailed = 0;
static int           global_taskGraphUnread = 0;
static DWORD         global_chapterCheckedAt = 0;
static uint64_t      global_chapterTaskWas = 0;

static void chapterFailed(const char* why) {
    global_chapterFailed = 1;
    writeLog("CHAPTER %s, so in the Santa Barbara chapter the ammunition of "
             "Abby's double barrel shotgun and revolver takes its usual "
             "settings", why);
}

static void findCurrentTask() {
    const uint64_t body = onlyPlaceIn(currentTaskBody);
    const uint64_t function = body ? body - (uint64_t)currentTaskBodyAt : 0;
    const uint64_t manager =
        body ? ripTarget(body + (uint64_t)taskManagerCompareAt, 2, 7) : 0;
    uint64_t readable = 0;
    if (!body
        || (!codeHolds(function, currentTaskOpening)
            && !codeHolds(function, loaderJumpFive))
        || !manager || !readQword(manager & ~7ull, &readable)) {
        chapterFailed("the game's current task function was not found where "
                      "expected");
        return;
    }
    global_currentTask = (CurrentTaskFn)function;
    global_taskManager = manager;
}

static int recordIsA(uint64_t record, const char* type) {
    uint64_t id = 0;
    return record >= LYING_SMALLEST_POINTER + 8 && readQword(record - 8, &id)
        && id == idOfName(type);
}

static int readMap(uint64_t map, unsigned* count, uint64_t* keys,
                   uint64_t* records) {
    return recordIsA(map, "map") && readGameDword(map, count) && *count
        && *count <= mostMapEntries && readQword(map + 8, keys)
        && readQword(map + 16, records) && *keys >= LYING_SMALLEST_POINTER
        && *records >= LYING_SMALLEST_POINTER;
}

static int taskInSantaBarbara(uint64_t fullName) {
    const uint64_t* value = nullptr;
    LYING_GUARD_TRY {
        value = ((ScriptLookupFn)global_scriptLookup)(idOfName("*task-graph*"));
    } LYING_GUARD_EXCEPT { value = nullptr; }
    uint64_t graph = 0, chapters = 0, keys = 0, records = 0;
    unsigned count = 0;
    if (!value || !readQword((uint64_t)value, &graph)
        || !recordIsA(graph, "game-task-graph") || !readQword(graph, &chapters)
        || !readMap(chapters, &count, &keys, &records))
        return -1;
    const uint64_t named = idOfName(santaBarbaraChapter);
    for (unsigned c = 0; c < count; ++c) {
        uint64_t key = 0;
        if (!readQword(keys + 8ull * c, &key)) return -1;
        if (key != named) continue;
        uint64_t chapter = 0, nameText = 0, tasks = 0, taskKeys = 0,
                 taskRecords = 0;
        unsigned taskCount = 0;
        char name[32];
        if (!readQword(records + 8ull * c, &chapter)
            || !recordIsA(chapter, "game-task-node")
            || !readQword(chapter, &nameText))
            return -1;
        copyText(name, sizeof(name), nameText);
        if (strcmp(name, santaBarbaraChapter) != 0
            || !readQword(chapter + chapterTasksAt, &tasks)
            || !readMap(tasks, &taskCount, &taskKeys, &taskRecords))
            return -1;
        for (unsigned t = 0; t < taskCount; ++t) {
            uint64_t task = 0, full = 0;
            if (readQword(taskRecords + 8ull * t, &task)
                && readQword(task + taskFullNameAt, &full) && full == fullName)
                return 1;
        }
        return 0;
    }
    return -2;
}

static int santaBarbaraChangedOnGameThread() {
    if (!global_partTwo || global_chapterFailed || !global_currentTask)
        return 0;
    const DWORD tick = GetTickCount();
    if (tick - global_chapterCheckedAt < sideCheckMilliseconds) return 0;
    global_chapterCheckedAt = tick;
    if (!global_scriptLookup) {
        chapterFailed("ScriptManager::Lookup was not found");
        return 0;
    }

    uint64_t task = 0;
    int asked = 0;
    LYING_GUARD_TRY {
        task = global_currentTask(global_taskManager, 0, 0);
        asked = 1;
    } LYING_GUARD_EXCEPT { asked = 0; }
    int now = 0;
    uint64_t fullName = 0;
    if (!asked) {
        chapterFailed("the game's current task function faulted");
    } else {
        if (!task || !readQword(task + taskFullNameAt, &fullName) || !fullName
            || fullName == global_chapterTaskWas)
            return 0;
        const int placed = taskInSantaBarbara(fullName);
        if (placed == -2) {
            chapterFailed("the game's *task-graph* has no chapter "
                          "santa-barbara");
        } else if (placed < 0) {
            if (++global_taskGraphUnread < sideLookupTries) return 0;
            chapterFailed("the game's *task-graph* could not be read");
        } else {
            global_taskGraphUnread = 0;
            global_chapterTaskWas = fullName;
            now = placed;
        }
    }
    if (now == global_santaBarbara) return 0;
    global_santaBarbara = now;
    return global_side == sideAbby && !global_noReturn;
}













struct AwardNative {
    const char* name;
    const char* opening;
    const char* openingJump;
    int         bodyAt;
    const char* body;
    int         hookAt;
    const char* site;
    const char* siteJump;
};

static const AwardNative setSvarValueNative = {
    "set-svar-value",
    "48 89 5C 24 08", loaderJumpFive,
    5,
    "57 48 83 EC 20 32 C0 49 8B F8 48 8B D9 83 FA 02 75 1C 33 D2 8D 4A 09 "
    "E8 ?? ?? ?? ?? 4C 8B 07 48 8B C8 8B 57 08",
    0x2A, "45 33 C9 48 8B 00 FF 50 20", "E9 ?? ?? ?? ?? 90 FF 50 20"
};

static const AwardNative statValueNative = {
    "stat-value?",
    "48 89 5C 24 10", loaderJumpFive,
    5,
    "48 89 7C 24 18 41 56 48 83 EC 20 33 FF 4D 8B F0 48 8B D9 83 FA 01 75 ?? "
    "33 D2 48 89 74 24 30 8D 4F 09 E8 ?? ?? ?? ?? 49 8B 16",
    0, nullptr, nullptr
};

static const AwardNative setInt32Native = {
    "set-int32",
    "40 53 56 57 48 81 EC 80 00 00 00", loaderJumpEleven,
    11,
    "48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 44 24 70 48 8B D9 C5 F9 EF C0 33 C0 "
    "C5 FC 11 44 24 38 C5 F8 11 44 24 58 48 89 44 24 68 C7 44 24 20 02 00 00 "
    "00 48 8D 4C 24 38 C5 F8 77 E8 ?? ?? ?? ?? 90 44 8B 05 ?? ?? ?? ?? "
    "48 8D 54 24 30 48 8D 4C 24 38 E8 ?? ?? ?? ?? 8B 15 ?? ?? ?? ?? "
    "48 8D 4C 24 38 E8 ?? ?? ?? ?? 8B F0 44 8B 05 ?? ?? ?? ?? 8B 15 ?? ?? ?? ?? "
    "48 8D 4C 24 38 E8 ?? ?? ?? ?? 48 8B F8 48 85 C0 74 ??",
    0x91, "44 8B C6 48 8B 54 24 30 48 8B C8 E8",
    "E9 ?? ?? ?? ?? 90 90 90 48 8B C8 E8"
};

static const AwardNative nextRandomNative = {
    "rogue-get-next-random-number-for-category",
    "40 53 48 81 EC 80 00 00 00", loaderJumpNine,
    9,
    "48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 44 24 70 48 8B D9 C5 F9 EF C0 33 C0 "
    "C5 FC 11 44 24 38 C5 F8 11 44 24 58 48 89 44 24 68 C7 44 24 20 02 00 00 "
    "00 48 8D 4C 24 38 C5 F8 77 E8 ?? ?? ?? ?? 90 44 8B 05 ?? ?? ?? ?? "
    "48 8D 54 24 30 48 8D 4C 24 38 E8 ?? ?? ?? ?? 8B 15 ?? ?? ?? ?? "
    "48 8D 4C 24 38 E8 ?? ?? ?? ?? 44 0F B6 C0 48 8B 54 24 30 "
    "48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ??",
    0x83, "8B C8 48 89 0B", loaderJumpFive
};

static const uint64_t awardNameAt = 0x30;

static const int nativeSetupMostBytes = 0x200;

typedef uint64_t* (*NativeFn)(uint64_t* answer, int count,
                              const uint64_t* arguments);

static uint64_t global_statValue = 0;

static uint64_t nativeObject(const char* name, uint64_t* registration) {
    *registration = 0;
    if (!global_textBase || global_textSize < 64) return 0;
    uint8_t named[10] = { 0x49, 0xB8 };
    const uint64_t id = idOfName(name);
    memcpy(named + 2, &id, sizeof(id));
    uint64_t object = 0, place = 0;
    int registrations = 0;
    LYING_GUARD_TRY {
        const uint8_t* text = (const uint8_t*)global_textBase;
        const uint8_t* last = text + global_textSize - sizeof(named);
        for (const uint8_t* at = text + 7; at <= last; ) {
            const uint8_t* hit = (const uint8_t*)memchr(
                at, named[0], (size_t)(last - at) + 1);
            if (!hit) break;
            if (memcmp(hit, named, sizeof(named)) == 0 && hit[-7] == 0x48
                && hit[-6] == 0x8D && hit[-5] == 0x05) {
                int32_t offset = 0;
                memcpy(&offset, hit - 4, sizeof(offset));
                object = (uint64_t)hit + (uint64_t)(int64_t)offset;
                place = (uint64_t)hit;
                ++registrations;
            }
            at = hit + 1;
        }
    } LYING_GUARD_EXCEPT { registrations = 0; }
    if (registrations != 1) return 0;
    *registration = place;
    return object;
}

static uint64_t nativeCode(const char* name) {
    uint64_t registration = 0;
    const uint64_t object = nativeObject(name, &registration);
    if (!object) return 0;

    const uint64_t first = registration - (uint64_t)nativeSetupMostBytes;
    const uint64_t from = first > global_textBase ? first : global_textBase;
    const uint64_t end = global_textBase + global_textSize - 14;
    const uint64_t farthest = registration + (uint64_t)nativeSetupMostBytes;
    const uint64_t to = farthest < end ? farthest : end;
    uint64_t code = 0;
    int setups = 0;
    LYING_GUARD_TRY {
        for (uint64_t at = from; at <= to; ++at) {
            const uint8_t* b = (const uint8_t*)at;
            if (b[0] != 0x48 || b[1] != 0x8D || b[2] != 0x15 || b[7] != 0x48
                || b[8] != 0x8D || b[9] != 0x0D) continue;
            int32_t toCode = 0, toObject = 0;
            memcpy(&toCode, b + 3, sizeof(toCode));
            memcpy(&toObject, b + 10, sizeof(toObject));
            if (at + 14 + (uint64_t)(int64_t)toObject != object) continue;
            code = at + 7 + (uint64_t)(int64_t)toCode;
            ++setups;
        }
    } LYING_GUARD_EXCEPT { setups = 0; }
    return setups == 1 && inTheCode(code) ? code : 0;
}

static uint64_t awardNativeCode(const AwardNative* native) {
    const uint64_t code = nativeCode(native->name);
    if (!code
        || (!codeHolds(code, native->opening)
            && !codeHolds(code, native->openingJump))
        || !codeHolds(code + (uint64_t)native->bodyAt, native->body))
        return 0;
    if (native->site
        && !codeHolds(code + (uint64_t)native->hookAt, native->site)
        && !codeHolds(code + (uint64_t)native->hookAt, native->siteJump))
        return 0;
    return code;
}

static int awardedAmount(const char* gameName, int amount, int most) {
    if (!global_noReturn || amount <= 0) return amount;
    int band = 0;
    double by = 1;
    return amountWanted(idOfName(gameName), amount,
                        normalFraction(randomFraction()), most, &band, &by);
}

static void awardedCurrency(void* registers, void* user) {
    (void)user;
    if (!global_noReturn) return;
    const uint64_t name = loaderHookRegister(registers, LOADER_REGISTER_R8);
    if (name != idOfName("vendor-currency")) return;
    const int value = (int)(int32_t)(uint32_t)loaderHookRegister(
        registers, LOADER_REGISTER_RDX);
    uint64_t answer = 0;
    const uint64_t arguments[1] = { name };
    int read = 0;
    LYING_GUARD_TRY {
        ((NativeFn)global_statValue)(&answer, 1, arguments);
        read = 1;
    } LYING_GUARD_EXCEPT { read = 0; }
    const int held = (int)(int64_t)answer;
    if (!read || value <= held) return;
    long long made = (long long)held
                   + awardedAmount("vendor-currency", value - held, INT_MAX);
    if (made > INT_MAX) made = INT_MAX;
    if (made != value)
        loaderHookSetRegister(registers, LOADER_REGISTER_RDX,
                              (uint64_t)(uint32_t)(int32_t)made);
}

static void encounterRewardCounted(void* registers, void* user) {
    (void)user;
    if (!global_noReturn) return;
    uint64_t name = 0;
    if (!readQword((uint64_t)registers + 8ull * LOADER_REGISTER_COUNT + awardNameAt,
                   &name))
        return;
    const char* const item =
        name == idOfName("hud-parts-count") ? "parts"
        : name == idOfName("hud-supplements-count")
            ? "player-upgrade-supplements"
        : nullptr;
    if (!item) return;
    const int value = (int)(int32_t)(uint32_t)loaderHookRegister(
        registers, LOADER_REGISTER_RSI);
    const int made = awardedAmount(item, value, mostMultipliedAmount);
    if (made != value)
        loaderHookSetRegister(registers, LOADER_REGISTER_RSI,
                              (uint64_t)(uint32_t)(int32_t)made);
}

static void safeRewardDrawn(void* registers, void* user) {
    (void)user;
    if (!global_noReturn) return;
    uint64_t category = 0;
    if (!readQword((uint64_t)registers + 8ull * LOADER_REGISTER_COUNT + awardNameAt,
                   &category))
        return;
    const char* const item =
        category == idOfName("siege-safe-reward-parts") ? "parts"
        : category == idOfName("siege-safe-reward-supp")
            ? "player-upgrade-supplements"
        : nullptr;
    if (!item) return;
    const int value = (int)(int32_t)(uint32_t)loaderHookRegister(
        registers, LOADER_REGISTER_RAX);
    const int made = awardedAmount(item, value, mostMultipliedAmount);
    if (made != value)
        loaderHookSetRegister(registers, LOADER_REGISTER_RAX,
                              (uint64_t)(uint32_t)(int32_t)made);
}

static uint64_t hookAwardNative(const AwardNative* native,
                                const char* hookName,
                                LoaderHookCallback callback,
                                const char* what) {
    const uint64_t code = awardNativeCode(native);
    const uint64_t site = code + (uint64_t)native->hookAt;
    if (!code)
        writeLog("AWARD the game's %s was not found where expected, so %s is "
                 "not multiplied", native->name, what);
    else if (!loaderHookAddress(hookName, site, callback, nullptr))
        writeLog("AWARD the game's %s could not be hooked, so %s is not "
                 "multiplied", native->name, what);
    else
        return site;
    return 0;
}

static void installAwards() {
    global_statValue = awardNativeCode(&statValueNative);
    if (!global_statValue)
        writeLog("AWARD the game's %s was not found where expected, so the "
                 "currency awarded in No Return is not multiplied",
                 statValueNative.name);
    else
        hookAwardNative(&setSvarValueNative, "award_currency",
                        awardedCurrency,
                        "the currency awarded in No Return");
    hookAwardNative(&setInt32Native, "award_encounter_reward",
                    encounterRewardCounted,
                    "what No Return's encounter rewards give in parts and "
                    "supplements");
    hookAwardNative(&nextRandomNative, "award_safe_reward", safeRewardDrawn,
                    "what No Return's capture safes give in parts and "
                    "supplements");
}












static const char* const frameMachineOpeningPattern =
    "49 8B 46 08 48 8B 58 08 48 89 5C 24 50 48 8B 08 48 89 4C 24 40 49 8D 7E "
    "18 4D 8D 86 20 02 00 00 4C 89 44 24 48";
static const char* const frameMachineCallPattern =
    "48 89 46 08 44 89 7E 04 33 C9 89 0E 48 89 9E 28 04 00 00 48 89 8E 30 04 "
    "00 00 4C 8B F6 48 8B 58 08 48 89 5C 24 50 48 8B 08 48 89 4C 24 40 48 8D "
    "7E 18 48 8D 86 20 02 00 00 48 89 44 24 48";
static const char* const frameMachineReturnPattern =
    "4C 8B F0 0F 84 ?? ?? ?? ?? 48 8B 40 08 48 8B 58 08 48 89 5C 24 50 48 8B "
    "08 48 89 4C 24 40 49 8D 7E 18 49 8D 86 20 02 00 00 48 89 44 24 48";
static const char* const frameMachineCopyPattern =
    "48 8D 97 88 01 00 00 48 8D 8C 24 88 00 00 00 41 B8 10 00 00 00";
static const int frameMachineCallAt = 0x66;
static const char* const frameMachineNativeCall =
    "48 8D 94 24 88 00 00 00 48 8B CE 41 FF D2";
static const char* const frameMachineNativeCallJumped =
    "E9 ?? ?? ?? ?? 90 90 90 48 8B CE 41 FF D2";
static const uint64_t frameScriptAt = 0x08;
static const uint64_t frameTagsAt = 0x220;
static const uint64_t frameCodeBefore = 0x48;
static const uint64_t frameTagsBefore = 0x40;
static const uint64_t frameStaticsBefore = 0x38;

static const char* const scriptFramePattern =
    "48 8D A8 98 FB FF FF 48 81 EC 30 05 00 00 C5 F8 29 70 B8 C5 F8 29 78 A8 "
    "48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 85 08 04 00 00 "
    "4D 8B F1 4C 89 4C 24 50 48 89 4C 24 40 48 8B B5 ?? ?? ?? ?? 48 8D 45 C8 "
    "C5 F9 EF C0 45 33 C9 41 8D 49 04 66 90 C5 FC 11 00 C5 FC 11 40 20 C5 FC "
    "11 40 40 C5 F8 11 40 60 48 8D 80 80 00 00 00 C5 F8 11 40 F0 48 83 E9 01 "
    "75 DB 4C 89 08 45 33 E4 44 89 65 B0 8B BD ?? ?? ?? ?? 89 7D B4 4C 89 75 "
    "B8 48 89 55 C0 49 8B 46 20";
static const int stackMachineEntryAt = 0x12;
static const char* const stackMachineEntry =
    "48 8B C4 48 89 58 18 55 56 57 41 54 41 55 41 56 41 57";
static const char* const stackMachineEntryJumped =
    "E9 ?? ?? ?? ?? 90 90 55 56 57 41 54 41 55 41 56 41 57";
static const char* const stackMachineCodePattern =
    "C4 C1 7C 10 16 C4 E3 F9 16 D0 01 C4 E1 F9 7E D1 48 89 4C 24 30 48 2B C1 "
    "48 03 C1 48 89 44 24 38";
static const char* const scriptNativeCallPattern =
    "4C 8B 11 4C 8D 4D C8 4D 8D 0C F1 48 89 4C 24 20 44 8B C7 48 8D 95 50 01 "
    "00 00 41 FF 12";
static const char* const scriptNativeCallJumped =
    "4C 8B 11 4C 8D 4D C8 4D 8D 0C F1 48 89 4C 24 20 44 8B C7 E9 ?? ?? ?? ?? "
    "90 90 41 FF 12";
static const uint64_t stackScriptBefore = 0x198;
static const uint64_t stackScriptCopyBefore = 0x200;
static const uint64_t stackCodeBefore = 0x220;
static const uint64_t stackStaticsBefore = 0x218;

static const uint64_t machineMostBytes = 0x1000;

static const uint64_t scriptCodeAt = 0x00;
static const uint64_t scriptStaticsAt = 0x08;
static const uint64_t scriptMarkAt = 0x28;
static const uint64_t scriptMark = 0xDEADBEEF1337F00Dull;
static const uint64_t scriptWordsAt = 0x34;
static const int32_t mostScriptWords = 0x10000;
static const unsigned lookUpStatic = 0x15;
static const unsigned loadStatic = 0x4A;

static const char* const addItemName = "player-inventory-add-item-quantity";
static const char* const typedCallerOpening = "40 53 56 57 41 56";
static const char* const typedCallerBody =
    "48 83 EC 68 48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 44 24 58 4D 8B F1 41 8B "
    "F0 48 8B DA 48 8B F9 48 C7 44 24 38 00 00 00 00 48 8D 4C 24 38 E8 ?? ?? "
    "?? ?? 90 C5 F9 EF C0 C5 F8 11 44 24 48 4C 8B 47 48 4C 89 44 24 48 C6 44 "
    "24 50 00 83 FE 02 7D 1F 89 74 24 20 41 B9 02 00 00 00 48 8D 15 ?? ?? ?? "
    "?? 48 8D 4C 24 48 E8 ?? ?? ?? ?? 32 DB EB 31 8B 4B 08 48 8B 03 89 4C 24 "
    "30 48 89 44 24 40 48 8B 4F 40 48 85 C9 74 3D 48 8B 01 4C 8D 44 24 30 48 "
    "8D 54 24 40 FF 50 10";
static const int typedCallerBodyAt = 6;
static const char* const typedHolderEntryPattern =
    "48 8B C2 4C 8B C9 41 8B 10 48 8B 08 49 FF 61 08";
static const char* const addItemOpening = "48 89 5C 24 08";
static const char* const addItemBody =
    "57 48 81 EC 80 00 00 00 8B FA 48 8B D9 E8 ?? ?? ?? ?? 48 85 C0 74 ?? 48 "
    "8B 88 C8 2E 00 00";
static const int addItemBodyAt = 5;
static const uint64_t typedHolderAt = 0x08;
static const uint64_t typedHolderPointerAt = 0x40;
static const uint64_t typedHolderEntryAt = 0x10;
static const uint64_t typedHolderCodeAt = 0x08;

static const AwardNative lambdaEvalNative = {
    "lambda-eval",
    "40 53 56 57 48 83 EC 70", loaderJumpEight,
    8,
    "48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 44 24 68 49 8B F8 8B DA 48 8B F1 C5 "
    "F9 EF C0 33 C0 C5 FC 11 44 24 30 C5 F8 11 44 24 50 48 89 44 24 60 C7 44 "
    "24 20 09 00 00 00 48 8D 4C 24 30 C5 F8 77 E8 ?? ?? ?? ?? 90 8B 15 ?? ?? "
    "?? ?? 48 8D 4C 24 30 E8 ?? ?? ?? ?? 4C 8D 4F 08 44 8D 43 FF 48 8B D0 48 "
    "8B CE E8",
    0, nullptr, nullptr
};

static const AwardNative givePlayerWeaponNative = {
    "give-player-weapon",
    "40 55 53 56 57", loaderJumpFive,
    5,
    "41 56 41 57 48 8D AC 24 A8 FE FF FF 48 81 EC 58 02 00 00 48 8B 05 ?? ?? "
    "?? ?? 48 33 C4 48 89 85 40 01 00 00 48 8B D9 C5 F9 EF C0 33 C0 C5 FC 11 "
    "45 B8 C5 F8 11 45 D8 48 89 45 E8 C7 44 24 20 03 00 00 00 48 8D 4D B8 C5 "
    "F8 77 E8 ?? ?? ?? ?? 90 44 8B 05 ?? ?? ?? ?? 48 8D 55 B0 48 8D 4D B8 E8 "
    "?? ?? ?? ?? 8B 15 ?? ?? ?? ?? 48 8D 4D B8 E8 ?? ?? ?? ?? 8B F0",
    0, nullptr, nullptr
};

static const AwardNative defaultAmmoNative = {
    "weapon-get-default-ammo-id",
    "40 53 48 81 EC 80 00 00 00", loaderJumpNine,
    9,
    "48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 44 24 78 48 8B D9 C5 F9 EF C0 33 C0 "
    "C5 FC 11 44 24 40 C5 F8 11 44 24 60 48 89 44 24 70 C7 44 24 20 01 00 00 "
    "00 48 8D 4C 24 40 C5 F8 77 E8 ?? ?? ?? ?? 90 44 8B 05 ?? ?? ?? ?? 48 8D "
    "54 24 30 48 8D 4C 24 40 E8 ?? ?? ?? ?? 48 8B 54 24 30 48 8D 4C 24 38 E8 "
    "?? ?? ?? ?? 48 8B 4C 24 38 48 89 0B",
    0, nullptr, nullptr
};

static int               global_stackMachineKnown = 0;
static int               global_frameMachineKnown = 0;
static volatile uint64_t global_tradingPostScript = 0;
static uint64_t          global_defaultAmmoOf = 0;

static const uint64_t scriptModuleAt = 0x40;

static const int callingScriptFrameUnknown = 1;
static const int callingScriptSlotUnread = 2;
static const int callingScriptMarkWrong = 3;

static const int machineNone = 0;
static const int machineStack = 1;
static const int machineFrame = 2;

static const int scriptLoadsHeaderWrong = 1;
static const int scriptLoadsFaulted = 2;
static const int scriptLoadsNameAbsent = 3;

static int alignedPointer(uint64_t value) {
    return value >= LYING_SMALLEST_POINTER && value <= LYING_LARGEST_POINTER
        && (value & 7) == 0;
}

static int scriptHolds(uint64_t script, uint64_t code, uint64_t statics) {
    uint64_t mark = 0, held = 0;
    return alignedPointer(script) && alignedPointer(code)
        && alignedPointer(statics)
        && readQword(script + scriptMarkAt, &mark) && mark == scriptMark
        && readQword(script + scriptCodeAt, &held) && held == code
        && readQword(script + scriptStaticsAt, &held) && held == statics;
}

static uint64_t callingScript(uint64_t arguments, int* failed, int* machine) {
    *machine = machineNone;
    *failed = callingScriptFrameUnknown;
    if (!global_frameMachineKnown && !global_stackMachineKnown) return 0;
    int read = 0;
    if (global_frameMachineKnown) {
        uint64_t code = 0, tags = 0, statics = 0, script = 0;
        if (readQword(arguments - frameCodeBefore, &code)
            && readQword(arguments - frameTagsBefore, &tags)
            && readQword(arguments - frameStaticsBefore, &statics)) {
            read = 1;
            if (alignedPointer(tags)
                && readQword(tags - frameTagsAt + frameScriptAt, &script)
                && scriptHolds(script, code, statics)) {
                *machine = machineFrame;
                *failed = 0;
                return script;
            }
        }
    }
    if (global_stackMachineKnown) {
        uint64_t script = 0, copy = 0, code = 0, statics = 0;
        if (readQword(arguments - stackScriptBefore, &script)
            && readQword(arguments - stackScriptCopyBefore, &copy)
            && readQword(arguments - stackCodeBefore, &code)
            && readQword(arguments - stackStaticsBefore, &statics)) {
            read = 1;
            if (script == copy && scriptHolds(script, code, statics)) {
                *machine = machineStack;
                *failed = 0;
                return script;
            }
        }
    }
    *failed = read ? callingScriptMarkWrong : callingScriptSlotUnread;
    return 0;
}

static int scriptLoads(uint64_t script, uint64_t id, int* failed) {
    uint64_t code = 0, statics = 0;
    int32_t words = 0;
    *failed = scriptLoadsHeaderWrong;
    if (!readQword(script + scriptCodeAt, &code)
        || !readQword(script + scriptStaticsAt, &statics)
        || !readInt32(script + scriptWordsAt, &words) || words <= 0
        || words > mostScriptWords || code < LYING_SMALLEST_POINTER
        || statics < LYING_SMALLEST_POINTER)
        return 0;
    int loads = 0, faulted = 0;
    LYING_GUARD_TRY {
        const volatile uint64_t* word = (const volatile uint64_t*)code;
        const volatile uint64_t* names = (const volatile uint64_t*)statics;
        for (int32_t k = 0; k < words && !loads; ++k) {
            const uint64_t instruction = word[k];
            const unsigned operation = (unsigned)(instruction & 0x7F);
            if (operation != lookUpStatic && operation != loadStatic) continue;
            loads = names[(instruction >> 16) & 0xFF] == id;
        }
    } LYING_GUARD_EXCEPT { loads = 0; faulted = 1; }
    *failed = loads ? 0 : faulted ? scriptLoadsFaulted : scriptLoadsNameAbsent;
    return loads;
}

static const int hookItemGiven = 0;
static const int hookScriptEvaluated = 1;
static const int hookWeaponGiven = 2;
static const int watchedHooks = 3;

enum GiveTest {
    itemAllOne, itemNoRun, itemCountNotPositive, itemFirstNotItem,
    itemSecondNotCount, itemFrameUnknown, itemSlotUnread, itemMarkWrong,
    itemNotParts, itemRunBonusOne, itemRunBonusHeader, itemRunBonusFaulted,
    itemRunBonusNotLoaded, itemRunBonusApplied, itemNotPartsOrSupplements,
    itemNotBoughtEntry, itemTradingPostApplied, itemStartingKitOne,
    itemNotInTable, itemStartingKitHeader, itemStartingKitFaulted,
    itemStartingKitNotLoaded, itemStartingKitApplied, itemNoMultiplier,
    itemSameCount, itemNotWritten, itemMultiplied,

    evaluatedTradingPostOne, evaluatedNoRun, evaluatedFrameUnknown,
    evaluatedSlotUnread, evaluatedMarkWrong, evaluatedHeader,
    evaluatedFaulted, evaluatedNotLoaded, evaluatedScriptUnread,
    evaluatedKept,

    weaponStartingKitOne, weaponNoDefaultAmmo, weaponNoRun,
    weaponFewArguments, weaponArgumentsUnread, weaponAmmoNotPositive,
    weaponFrameUnknown, weaponSlotUnread, weaponMarkWrong, weaponHeader,
    weaponFaulted, weaponNotLoaded, weaponDefaultAmmoFaulted, weaponNotAmmo,
    weaponSameAmmo, weaponWriteFaulted, weaponMultiplied,

    giveTests
};

struct GiveTestText {
    int         hook;
    const char* text;
};

static const GiveTestText giveTestText[giveTests] = {
    { hookItemGiven, "stopped: the three No Return multipliers are 1, as "
                     "set or in a daily run" },
    { hookItemGiven, "stopped: no No Return run" },
    { hookItemGiven, "stopped: the count is 0 or less" },
    { hookItemGiven, "stopped: the first argument could not be read or is "
                     "not the item" },
    { hookItemGiven, "stopped: the second argument could not be read or is "
                     "not the count" },
    { hookItemGiven, "stopped: no calling script: neither script machine "
                     "was found" },
    { hookItemGiven, "stopped: no calling script: the places before the "
                     "arguments could not be read" },
    { hookItemGiven, "stopped: no calling script: neither machine's places "
                     "hold a script carrying the mark with that machine's "
                     "code and statics" },
    { hookItemGiven, "run bonus not applied: the item is not parts" },
    { hookItemGiven, "run bonus not applied: its multiplier is 1, as set or "
                     "in a daily run" },
    { hookItemGiven, "run bonus not applied: the script's code, statics or "
                     "instruction count are not as expected" },
    { hookItemGiven, "run bonus not applied: reading the script's code "
                     "faulted" },
    { hookItemGiven, "run bonus not applied: the script does not load "
                     "crafted-item-extra" },
    { hookItemGiven, "run bonus applied" },
    { hookItemGiven, "trading post not applied: the item is neither parts "
                     "nor supplements" },
    { hookItemGiven, "trading post not applied: the script is not the one "
                     "the purchase step last ran" },
    { hookItemGiven, "trading post applied" },
    { hookItemGiven, "starting kit not applied: its multiplier is 1, as set "
                     "or in a daily run" },
    { hookItemGiven, "starting kit not applied: the item is not in It Was "
                     "All Just Lying There's table" },
    { hookItemGiven, "starting kit not applied: the script's code, statics "
                     "or instruction count are not as expected" },
    { hookItemGiven, "starting kit not applied: reading the script's code "
                     "faulted" },
    { hookItemGiven, "starting kit not applied: the script does not load "
                     "player-loadout-initialized" },
    { hookItemGiven, "starting kit applied" },
    { hookItemGiven, "ended: no multiplier applies" },
    { hookItemGiven, "ended: the multiplied count is the count asked" },
    { hookItemGiven, "ended: the loader did not take the new count" },
    { hookItemGiven, "ended: multiplied" },

    { hookScriptEvaluated, "stopped: the trading-post multiplier is 1, as "
                           "set or in a daily run" },
    { hookScriptEvaluated, "stopped: no No Return run" },
    { hookScriptEvaluated, "stopped: no calling script: neither script "
                           "machine was found" },
    { hookScriptEvaluated, "stopped: no calling script: the places before "
                           "the arguments could not be read" },
    { hookScriptEvaluated, "stopped: no calling script: neither machine's "
                           "places hold a script carrying the mark with that "
                           "machine's code and statics" },
    { hookScriptEvaluated, "stopped: the calling script's code, statics or "
                           "instruction count are not as expected" },
    { hookScriptEvaluated, "stopped: reading the calling script's code "
                           "faulted" },
    { hookScriptEvaluated, "stopped: the calling script does not load "
                           "vendor-currency" },
    { hookScriptEvaluated, "stopped: the script to run could not be read" },
    { hookScriptEvaluated, "ended: the script to run is kept as the one the "
                           "purchase step last ran" },

    { hookWeaponGiven, "stopped: the starting-kit multiplier is 1, as set or "
                       "in a daily run" },
    { hookWeaponGiven, "stopped: weapon-get-default-ammo-id was not found" },
    { hookWeaponGiven, "stopped: no No Return run" },
    { hookWeaponGiven, "stopped: fewer than two arguments" },
    { hookWeaponGiven, "stopped: the weapon or the ammo could not be read" },
    { hookWeaponGiven, "stopped: the ammo is 0 or less" },
    { hookWeaponGiven, "stopped: no calling script: neither script machine "
                       "was found" },
    { hookWeaponGiven, "stopped: no calling script: the places before the "
                       "arguments could not be read" },
    { hookWeaponGiven, "stopped: no calling script: neither machine's places "
                       "hold a script carrying the mark with that machine's "
                       "code and statics" },
    { hookWeaponGiven, "stopped: the script's code, statics or instruction "
                       "count are not as expected" },
    { hookWeaponGiven, "stopped: reading the script's code faulted" },
    { hookWeaponGiven, "stopped: the script does not load "
                       "player-loadout-initialized" },
    { hookWeaponGiven, "stopped: weapon-get-default-ammo-id faulted" },
    { hookWeaponGiven, "stopped: the weapon's default ammo is not ammo of "
                       "It Was All Just Lying There's table" },
    { hookWeaponGiven, "stopped: the multiplied ammo is the ammo asked" },
    { hookWeaponGiven, "stopped: writing the ammo faulted" },
    { hookWeaponGiven, "ended: multiplied" },
};

static const int lastCallsKept = 16;
static const int mostTestsFailed = 4;

static const int scriptNotLookedFor = 0;
static const int scriptNoneFound = 1;
static const int scriptFound = 2;

struct GiveCall {
    LONG     number;
    DWORD    thread;
    LONGLONG at;
    int      hook;
    uint64_t thing;
    uint64_t ammo;
    int      asked;
    int      after;
    int      scriptRead;
    int      words;
    int      module;
    int      machine;
    int      failed[mostTestsFailed];
    int      failedCount;
    int      ended;
};

struct GiveCallSlot {
    volatile LONG number;
    GiveCall      call;
};

static volatile LONG global_hookCalls[watchedHooks];
static volatile LONG global_giveTestCount[giveTests];
static GiveCallSlot  global_lastCalls[watchedHooks][lastCallsKept];

static uint64_t global_hookedAt[watchedHooks];

static const int patternNotSearched = 0;
static const int patternFound = 1;
static const int patternNotFound = 2;

static int global_stackMachineState = patternNotSearched;
static int global_frameMachineState = patternNotSearched;
static volatile LONG global_givenAmountsInstalled = 0;

static void callStarts(GiveCall* call, int hook) {
    memset(call, 0, sizeof(*call));
    call->hook = hook;
    call->number = InterlockedIncrement(&global_hookCalls[hook]);
    call->thread = GetCurrentThreadId();
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    call->at = now.QuadPart;
    call->words = -1;
    call->module = -1;
}

static void callEnded(GiveCall* call, int test) {
    InterlockedIncrement(&global_giveTestCount[test]);
    call->ended = test;
    GiveCallSlot* slot = &global_lastCalls[call->hook]
                             [(unsigned long)(call->number - 1) % lastCallsKept];
    InterlockedExchange(&slot->number, 0);
    slot->call = *call;
    InterlockedExchange(&slot->number, call->number);
}

static int stopsAt(GiveCall* call, int test, int condition) {
    if (condition) callEnded(call, test);
    return condition;
}

static int passes(GiveCall* call, int test, int condition) {
    if (condition) return 1;
    InterlockedIncrement(&global_giveTestCount[test]);
    if (call->failedCount < mostTestsFailed)
        call->failed[call->failedCount++] = test;
    return 0;
}

static void countApplied(int test) {
    InterlockedIncrement(&global_giveTestCount[test]);
}

static void scriptSeen(GiveCall* call, uint64_t script, int machine) {
    int32_t words = 0;
    uint64_t module = 0;
    call->scriptRead = scriptFound;
    call->machine = machine;
    call->words = readInt32(script + scriptWordsAt, &words) ? words : -1;
    call->module = !readQword(script + scriptModuleAt, &module) ? -1
                 : module == idOfName("global") ? 1 : 0;
}

static int loadsCounted(GiveCall* call, int header, uint64_t script,
                        uint64_t id) {
    int failed = 0;
    const int loads = scriptLoads(script, id, &failed);
    if (!loads) passes(call, header + failed - 1, 0);
    return loads;
}

static uint64_t addItemCode() {
    uint64_t registration = 0, table = 0, caller = 0, holder = 0;
    uint64_t holderTable = 0, entry = 0, code = 0;
    const uint64_t object = nativeObject(addItemName, &registration);
    if (!object || !readQword(object, &table) || !readQword(table, &caller)
        || !readQword(object + typedHolderPointerAt, &holder)
        || holder != object + typedHolderAt
        || !readQword(holder, &holderTable)
        || !readQword(holderTable + typedHolderEntryAt, &entry)
        || !readQword(holder + typedHolderCodeAt, &code))
        return 0;
    const int callerStands = inTheCode(caller)
        && (codeHolds(caller, typedCallerOpening)
            || codeHolds(caller, loaderJumpSix))
        && codeHolds(caller + typedCallerBodyAt, typedCallerBody);
    const int entryStands = inTheCode(entry)
        && codeHolds(entry, typedHolderEntryPattern);
    const int codeStands = inTheCode(code)
        && (codeHolds(code, addItemOpening) || codeHolds(code, loaderJumpFive))
        && codeHolds(code + addItemBodyAt, addItemBody);
    return callerStands && entryStands && codeStands ? code : 0;
}

static double noReturnMultiplierNow(double by) {
    return by > 1 && dailyRunNow() ? 1 : by;
}

static void itemGivenByScript(void* registers, void* user) {
    (void)user;
    GiveCall call;
    callStarts(&call, hookItemGiven);
    const uint64_t item = loaderHookRegister(registers, LOADER_REGISTER_RCX);
    const int count = (int)(int32_t)(uint32_t)loaderHookRegister(
        registers, LOADER_REGISTER_RDX);
    call.thing = item;
    call.asked = call.after = count;
    const double runBonus = noReturnMultiplierNow(global_runBonusPartsMultiplier);
    const double tradingPost = noReturnMultiplierNow(global_tradingPostMultiplier);
    const double startingKit = noReturnMultiplierNow(global_startingKitMultiplier);
    if (stopsAt(&call, itemAllOne,
                runBonus == 1 && tradingPost == 1 && startingKit == 1)
        || stopsAt(&call, itemNoRun, !noReturnRunNow()))
        return;
    const uint64_t arguments = loaderHookRegister(registers, LOADER_REGISTER_RBX);
    uint64_t first = 0, second = 0;
    if (stopsAt(&call, itemCountNotPositive, count <= 0)
        || stopsAt(&call, itemFirstNotItem,
                   !readQword(arguments, &first) || first != item)
        || stopsAt(&call, itemSecondNotCount,
                   !readQword(arguments + 8, &second)
                   || (int)(int32_t)(uint32_t)second != count))
        return;
    int failed = 0, machine = machineNone;
    const uint64_t script = callingScript(arguments, &failed, &machine);
    if (!script) {
        call.scriptRead = scriptNoneFound;
        callEnded(&call, itemFrameUnknown + failed - 1);
        return;
    }
    scriptSeen(&call, script, machine);

    const uint64_t parts = idOfName("parts");
    const uint64_t supplements = idOfName("player-upgrade-supplements");
    double by = 1;
    int branch = -1;
    if (passes(&call, itemNotParts, item == parts)
        && passes(&call, itemRunBonusOne, runBonus != 1)
        && loadsCounted(&call, itemRunBonusHeader, script,
                        idOfName("crafted-item-extra"))) {
        by = runBonus;
        branch = itemRunBonusApplied;
    } else if (passes(&call, itemNotPartsOrSupplements,
                      item == parts || item == supplements)
               && passes(&call, itemNotBoughtEntry,
                         script == global_tradingPostScript)) {
        by = tradingPost;
        branch = itemTradingPostApplied;
    } else if (passes(&call, itemStartingKitOne, startingKit != 1)
               && passes(&call, itemNotInTable, itemOfId(item) >= 0)
               && loadsCounted(&call, itemStartingKitHeader, script,
                               idOfName("player-loadout-initialized"))) {
        by = startingKit;
        branch = itemStartingKitApplied;
    }
    if (branch >= 0) countApplied(branch);
    const int made = multipliedAmount(count, by);
    if (made != count)
        loaderHookSetRegister(registers, LOADER_REGISTER_RDX,
                              (uint64_t)(uint32_t)made);
    call.after = (int)(int32_t)(uint32_t)loaderHookRegister(
        registers, LOADER_REGISTER_RDX);
    callEnded(&call, branch < 0 ? itemNoMultiplier
                   : made == count ? itemSameCount
                   : call.after == made ? itemMultiplied : itemNotWritten);
}

static void scriptEvaluated(void* registers, void* user) {
    (void)user;
    GiveCall call;
    callStarts(&call, hookScriptEvaluated);
    if (stopsAt(&call, evaluatedTradingPostOne,
                noReturnMultiplierNow(global_tradingPostMultiplier) == 1)
        || stopsAt(&call, evaluatedNoRun, !noReturnRunNow()))
        return;
    const uint64_t arguments = loaderHookRegister(registers, LOADER_REGISTER_R8);
    int failed = 0, machine = machineNone;
    const uint64_t caller = callingScript(arguments, &failed, &machine);
    if (!caller) {
        call.scriptRead = scriptNoneFound;
        callEnded(&call, evaluatedFrameUnknown + failed - 1);
        return;
    }
    scriptSeen(&call, caller, machine);
    uint64_t evaluated = 0;
    if (!scriptLoads(caller, idOfName("vendor-currency"), &failed)) {
        callEnded(&call, evaluatedHeader + failed - 1);
        return;
    }
    if (stopsAt(&call, evaluatedScriptUnread,
                !readQword(arguments, &evaluated)))
        return;
    global_tradingPostScript = evaluated;
    callEnded(&call, evaluatedKept);
}

static void weaponGivenByScript(void* registers, void* user) {
    (void)user;
    GiveCall call;
    callStarts(&call, hookWeaponGiven);
    const int count = (int)(int32_t)(uint32_t)loaderHookRegister(
        registers, LOADER_REGISTER_RDX);
    const uint64_t arguments = loaderHookRegister(registers, LOADER_REGISTER_R8);
    uint64_t weapon = 0, ammo = 0;
    const int argumentsRead = count >= 2 && readQword(arguments, &weapon)
                           && readQword(arguments + 8, &ammo);
    const int amount = (int)(int32_t)(uint32_t)ammo;
    call.thing = weapon;
    call.asked = call.after = amount;
    const double by = noReturnMultiplierNow(global_startingKitMultiplier);
    if (stopsAt(&call, weaponStartingKitOne, by == 1)
        || stopsAt(&call, weaponNoDefaultAmmo, !global_defaultAmmoOf)
        || stopsAt(&call, weaponNoRun, !noReturnRunNow())
        || stopsAt(&call, weaponFewArguments, count < 2)
        || stopsAt(&call, weaponArgumentsUnread, !argumentsRead)
        || stopsAt(&call, weaponAmmoNotPositive, amount <= 0))
        return;
    int failed = 0, machine = machineNone;
    const uint64_t script = callingScript(arguments, &failed, &machine);
    if (!script) {
        call.scriptRead = scriptNoneFound;
        callEnded(&call, weaponFrameUnknown + failed - 1);
        return;
    }
    scriptSeen(&call, script, machine);
    if (!scriptLoads(script, idOfName("player-loadout-initialized"),
                     &failed)) {
        callEnded(&call, weaponHeader + failed - 1);
        return;
    }

    uint64_t ammoItem = 0;
    int read = 0;
    LYING_GUARD_TRY {
        ((NativeFn)global_defaultAmmoOf)(&ammoItem, 1, &weapon);
        read = 1;
    } LYING_GUARD_EXCEPT { read = 0; }
    if (stopsAt(&call, weaponDefaultAmmoFaulted, !read)) return;
    call.ammo = ammoItem;
    const int at = itemOfId(ammoItem);
    if (stopsAt(&call, weaponNotAmmo,
                at < 0 || global_items[at].group != LYING_GROUP_AMMO))
        return;
    const int made = multipliedAmount(amount, by);
    if (stopsAt(&call, weaponSameAmmo, made == amount)) return;
    int wrote = 0;
    LYING_GUARD_TRY {
        *(volatile int64_t*)(arguments + 8) = (int64_t)made;
        wrote = 1;
    } LYING_GUARD_EXCEPT { wrote = 0; }
    uint64_t now = 0;
    if (wrote && readQword(arguments + 8, &now))
        call.after = (int)(int32_t)(uint32_t)now;
    callEnded(&call, wrote ? weaponMultiplied : weaponWriteFaulted);
}

static uint64_t machinePlace(uint64_t from, const char* pattern,
                             const char* jumped) {
    uint64_t at = onlyPlaceIn(pattern);
    if (!at && jumped) at = onlyPlaceIn(jumped);
    return at > from && at - from < machineMostBytes ? at : 0;
}

static int frameMachineFound() {
    const uint64_t opening = onlyPlaceIn(frameMachineOpeningPattern);
    if (!opening) return 0;
    const uint64_t copy = machinePlace(opening, frameMachineCopyPattern,
                                       nullptr);
    return machinePlace(opening, frameMachineCallPattern, nullptr)
        && machinePlace(opening, frameMachineReturnPattern, nullptr) && copy
        && (codeHolds(copy + frameMachineCallAt, frameMachineNativeCall)
            || codeHolds(copy + frameMachineCallAt,
                         frameMachineNativeCallJumped));
}

static int stackMachineFound() {
    const uint64_t opening = onlyPlaceIn(scriptFramePattern);
    if (!opening) return 0;
    const uint64_t entry = opening - (uint64_t)stackMachineEntryAt;
    return (codeHolds(entry, stackMachineEntry)
            || codeHolds(entry, stackMachineEntryJumped))
        && machinePlace(opening, stackMachineCodePattern, nullptr)
        && machinePlace(opening, scriptNativeCallPattern,
                        scriptNativeCallJumped);
}

static void installGivenAmounts() {
    global_frameMachineState = frameMachineFound() ? patternFound
                                                   : patternNotFound;
    global_stackMachineState = stackMachineFound() ? patternFound
                                                   : patternNotFound;
    global_stackMachineKnown = global_stackMachineState == patternFound;
    if (global_frameMachineState != patternFound) {
        writeLog("AWARD the game's script machine of state scripts was not "
                 "found where expected, so run bonus parts, trading-post "
                 "purchases and starting kits are not multiplied");
        InterlockedExchange(&global_givenAmountsInstalled, 1);
        return;
    }
    if (!global_stackMachineKnown)
        writeLog("AWARD the game's script machine of evaluated scripts was not "
                 "found where expected, so trading-post purchases are not "
                 "multiplied");
    global_frameMachineKnown = 1;

    const uint64_t addItem = addItemCode();
    if (!addItem)
        writeLog("AWARD the game's %s was not found where expected, so run "
                 "bonus parts, trading-post purchases and the items of "
                 "starting kits are not multiplied", addItemName);
    else if (!loaderHookAddress("no_return_item_given", addItem,
                                itemGivenByScript, nullptr))
        writeLog("AWARD the game's %s could not be hooked, so run bonus "
                 "parts, trading-post purchases and the items of starting "
                 "kits are not multiplied", addItemName);
    else
        global_hookedAt[hookItemGiven] = addItem;
    if (global_stackMachineKnown)
        global_hookedAt[hookScriptEvaluated] =
            hookAwardNative(&lambdaEvalNative, "no_return_script_evaluated",
                            scriptEvaluated,
                            "what the trading post sells in parts and "
                            "supplements");

    global_defaultAmmoOf = awardNativeCode(&defaultAmmoNative);
    if (!global_defaultAmmoOf)
        writeLog("AWARD the game's %s was not found where expected, so the "
                 "ammo starting kits give with their weapons is not "
                 "multiplied", defaultAmmoNative.name);
    else
        global_hookedAt[hookWeaponGiven] =
            hookAwardNative(&givePlayerWeaponNative, "no_return_weapon_given",
                            weaponGivenByScript,
                            "the ammo starting kits give with their weapons");
    InterlockedExchange(&global_givenAmountsInstalled, 1);
}


typedef int (*SetOpeningTabFn)(const char* configurationFile,
                               const char* tabTitle);

static const char* const menuConfigurationFile =
    "It Was All Just Lying There\\it_was_all_just_lying_there.ini";

static SetOpeningTabFn global_setOpeningTab = nullptr;
static const char*     global_openingTabStored = nullptr;
static int             global_openingTabMissing = 0;
static int             global_openingTabRefused = 0;
static DWORD           global_openingTabTriedAt = 0;

static void openingTabOnGameThread() {
    if (!global_partTwo || global_openingTabMissing) return;
    const char* const title = global_noReturn ? "NO RETURN"
                            : global_side == sideAbby ? "ABBY" : "ELLIE";
    if (title == global_openingTabStored) return;
    const DWORD tick = GetTickCount();
    if ((!global_setOpeningTab || global_openingTabRefused)
        && tick - global_openingTabTriedAt < sideCheckMilliseconds)
        return;
    global_openingTabTriedAt = tick;
    if (!global_setOpeningTab) {
        const HMODULE framework = GetModuleHandleA("mod_menu_framework.dll");
        if (!framework) return;
        global_setOpeningTab = (SetOpeningTabFn)GetProcAddress(
            framework, "ModMenuSetOpeningTab");
        if (!global_setOpeningTab) {
            global_openingTabMissing = 1;
            return;
        }
    }
    int stored = 0;
    LYING_GUARD_TRY { stored = global_setOpeningTab(menuConfigurationFile, title); }
    LYING_GUARD_EXCEPT { stored = 0; }
    global_openingTabRefused = stored != 1;
    if (stored == 1) global_openingTabStored = title;
}





static const char* const findTextOpening =
    "4C 8B DC 49 89 5B 18 49 89 6B 20 48 89 54 24 10 "
    "56 57 41 56 48 83 EC 60";
static const char* const findTextEnds = "48 8B 4C 24 50 48 33 CC";
static const char* const findTextEndsHooked = "E9 ?? ?? ?? ?? 48 33 CC";
static const int findTextMostBytes = 0x300;
static const uint64_t findTextIdAt = 0x88;
static const uint64_t pipeBombsTextId = 0x31AF0D4A2EDAEA6Full;

typedef const char* (*FindTextFn)(void* database, uint64_t id);

#define LYING_CRAFT_TEXT_BYTES 768

struct CraftText {
    uint64_t    id;
    const char* item;
    int         addLine;
    int         at;
    char        buffer[2][LYING_CRAFT_TEXT_BYTES];
    int         next;
    const char* answer;
    uint64_t    madeFrom;
};

static CraftText global_craftTexts[] = {
    { 0x31AF0D4A2EDAEA6Full, "pipe-bomb",                   0 },
    { 0x49DCFDC50F494EFCull, "smoke-bomb",                  0 },
    { 0x7697EDF44E2C2D6Dull, "ammo-arrow-explosive",        0 },
    { 0x9917117C4AC81439ull, "trap-bomb",                   0 },
    { 0x9AC646C4963C7559ull, "ammo-shotgun-dragons-breath", 0 },
    { 0x971A62269F3C8BEEull, "health-kit",                  0 },
    { 0x26CFFCBE3B0B4456ull, "shiv",                        0 },
    { 0x0FCA64EB60683751ull, "shiv",                        0 },
    { 0x261837A5D95D7E8Bull, "ammo-arrow",                  1 },
    { 0xA89CA5982299AFF1ull, "ammo-xcaliber",               1 },
};
static const int craftTextCount =
    (int)(sizeof(global_craftTexts) / sizeof(global_craftTexts[0]));

static SRWLOCK         global_craftTextLock = SRWLOCK_INIT;
static uint64_t        global_findText = 0;
static volatile uint64_t global_craftTextDatabase = 0;
static int             global_craftTextAsks = 0;
static DWORD           global_craftTextAskedAt = 0;

static char   global_capacityLine[256];
static size_t global_capacitySplit[4];
static volatile LONG global_capacityLineReady = 0;

static CraftText* craftTextOf(uint64_t id) {
    for (int k = 0; k < craftTextCount; ++k)
        if (global_craftTexts[k].id == id) return &global_craftTexts[k];
    return nullptr;
}

static int copyGameTextWhole(char* out, size_t room, uint64_t address) {
    if (address < LYING_SMALLEST_POINTER || address > LYING_LARGEST_POINTER || !room)
        return -1;
    size_t i = 0;
    int whole = 0;
    LYING_GUARD_TRY {
        const volatile char* text = (const volatile char*)address;
        while (i + 1 < room && text[i]) { out[i] = text[i]; ++i; }
        whole = text[i] == 0;
    } LYING_GUARD_EXCEPT { whole = 0; }
    out[i] = 0;
    return whole ? (int)i : -1;
}

static int splitCapacityLine(const char* text, const char** line,
                             size_t split[4]) {
    const char* newline = strrchr(text, '\n');
    if (!newline) return 0;
    const char* start = newline + 1;
    const char* arrow = strstr(start, "|arrow|");
    if (!arrow) return 0;
    const char* a = start;
    while (a < arrow && !(*a >= '0' && *a <= '9')) ++a;
    const char* aEnd = a;
    while (aEnd < arrow && *aEnd >= '0' && *aEnd <= '9') ++aEnd;
    const char* b = arrow + 7;
    while (*b && !(*b >= '0' && *b <= '9')) ++b;
    const char* bEnd = b;
    while (*bEnd >= '0' && *bEnd <= '9') ++bEnd;
    if (a == aEnd || b == bEnd) return 0;
    *line = start;
    split[0] = (size_t)(a - start);
    split[1] = (size_t)(aEnd - start);
    split[2] = (size_t)(b - start);
    split[3] = (size_t)(bEnd - start);
    return 1;
}

static int appendCapacityLine(char* out, size_t room, size_t* used,
                              const char* line, const size_t split[4],
                              int before, int after) {
    const int wrote = _snprintf_s(
        out + *used, room - *used, _TRUNCATE, "%.*s%d%.*s%d%s",
        (int)split[0], line, before, (int)(split[2] - split[1]),
        line + split[1], after, line + split[3]);
    if (wrote < 0) return 0;
    *used += (size_t)wrote;
    return 1;
}

static uint64_t hashOfText(uint64_t hash, const char* text, size_t length) {
    for (size_t i = 0; i < length; ++i)
        hash = (hash ^ (uint8_t)text[i]) * 0x100000001B3ull;
    return hash;
}

static const char* craftTextAnswer(CraftText* t, const char* game,
                                   size_t length) {
    const ItemSetting* s = &global_setting[t->at];
    const int fromGroup = s->limitFromGroup;
    const int before = s->limit;
    const int most = global_items[t->at].quartered ? mostQuarteredLimit : 9999;
    const int after = s->limit + s->bonus > most ? most : s->limit + s->bonus;
    if (t->addLine && (fromGroup || !global_capacityLineReady)) return nullptr;

    uint64_t key = hashOfText(0xCBF29CE484222325ull, game, length);
    const int numbers[3] = { fromGroup, before, after };
    key = hashOfText(key, (const char*)numbers, sizeof(numbers));
    if (t->answer && t->madeFrom == key) return t->answer;

    char* out = t->buffer[t->next];
    const size_t room = sizeof(t->buffer[0]);
    size_t used = 0;
    const char* line = nullptr;
    size_t split[4];
    if (t->addLine) {
        if (length + 1 >= room) return nullptr;
        memcpy(out, game, length);
        out[length] = '\n';
        used = length + 1;
        if (!appendCapacityLine(out, room, &used, global_capacityLine,
                                global_capacitySplit, before, after))
            return nullptr;
    } else {
        if (!splitCapacityLine(game, &line, split)) return nullptr;
        used = (size_t)(line - game);
        if (used >= room) return nullptr;
        memcpy(out, game, used);
        if (fromGroup) {
            if (used) --used;
            out[used] = 0;
        } else if (!appendCapacityLine(out, room, &used, line, split, before,
                                       after)) {
            return nullptr;
        }
    }
    t->answer = out;
    t->madeFrom = key;
    t->next ^= 1;
    return out;
}

static void keepCapacityLine(const char* game) {
    const char* line = nullptr;
    size_t split[4];
    if (!splitCapacityLine(game, &line, split)
        || strlen(line) >= sizeof(global_capacityLine))
        return;
    strcpy_s(global_capacityLine, line);
    memcpy(global_capacitySplit, split, sizeof(split));
    InterlockedExchange(&global_capacityLineReady, 1);
}

static void findTextEnded(void* registers, void* user) {
    (void)user;
    uint64_t id = 0;
    if (!readQword((uint64_t)registers + 8ull * LOADER_REGISTER_COUNT + findTextIdAt,
                   &id))
        return;
    CraftText* t = craftTextOf(id);
    if (!t || t->at < 0) return;
    global_craftTextDatabase = loaderHookRegister(registers, LOADER_REGISTER_RDI);
    char game[LYING_CRAFT_TEXT_BYTES];
    const int length = copyGameTextWhole(
        game, sizeof(game), loaderHookRegister(registers, LOADER_REGISTER_RAX));
    if (length < 0) return;
    AcquireSRWLockExclusive(&global_craftTextLock);
    if (id == pipeBombsTextId) keepCapacityLine(game);
    const char* answer = craftTextAnswer(t, game, (size_t)length);
    ReleaseSRWLockExclusive(&global_craftTextLock);
    if (answer)
        loaderHookSetRegister(registers, LOADER_REGISTER_RAX,
                              (uint64_t)(uintptr_t)answer);
}

static void craftTextsOnGameThread() {
    if (global_capacityLineReady || !global_findText
        || global_craftTextAsks >= 10)
        return;
    const uint64_t database = global_craftTextDatabase;
    if (!database || GetTickCount() - global_craftTextAskedAt < 1000u) return;
    global_craftTextAskedAt = GetTickCount();
    ++global_craftTextAsks;
    LYING_GUARD_TRY { ((FindTextFn)global_findText)((void*)database, pipeBombsTextId); }
    LYING_GUARD_EXCEPT {}
}

static void installCraftTexts() {
    for (int k = 0; k < craftTextCount; ++k) {
        global_craftTexts[k].at = -1;
        for (int i = 0; i < global_itemCount; ++i)
            if (!strcmp(global_items[i].gameName, global_craftTexts[k].item))
                global_craftTexts[k].at = i;
    }
    const uint64_t start = onlyPlaceIn(findTextOpening);
    uint64_t end = 0;
    for (int o = 0; start && !end && o < findTextMostBytes; ++o)
        if (codeHolds(start + o, findTextEnds)
            || codeHolds(start + o, findTextEndsHooked))
            end = start + o;
    if (!end) {
        writeLog("TEXT the game's text lookup was not found where expected, so "
                 "the craft-more upgrades show the game's own capacities");
        return;
    }
    global_findText = start;
    if (!loaderHookAddress("lying_craft_text", end, findTextEnded, nullptr))
        writeLog("TEXT the loader refused the hook where the game's text lookup "
                 "ends, so the craft-more upgrades show the game's own "
                 "capacities");
}

static void applySettingsOnGameThread(void* registers, void* user) {
    (void)registers; (void)user;
    const int sideChanged = sideChangedOnGameThread();
    const int runChanged = noReturnChangedOnGameThread();
    const int chapterChanged = santaBarbaraChangedOnGameThread();
    int changed = settingsRereadIfChanged();
    if ((sideChanged || runChanged || chapterChanged) && !changed) {
        readSettings();
        changed = 1;
    }
    if (changed) {
        global_limitsDone = 0;
        refreshLivePickups();
    }
    magazinesOnGameThread(changed);
    if (global_partTwo) {
        if (global_partTwoLimitsFound) setPartTwoLimits(changed);
        craftTextsOnGameThread();
        openingTabOnGameThread();
        return;
    }
    if (!global_wroteIntoGameMap
        && (DWORD)(GetTickCount() - global_lastMapTry) >= 250u) {
        global_lastMapTry = GetTickCount();
        global_limitsDone = 0;
    }
    setCarryLimits();
}

static DWORD WINAPI install(LPVOID) {
    if (InterlockedCompareExchange(&global_installed, 1, 0) != 0) return 0;

    iniWrittenAt(&global_iniReadAt);
    readSettings();
    seedRandomNumbers();

    if (!findTheCode()) {
        writeLog("the game's code could not be found; nothing is installed");
        return 0;
    }

    findHandleLayout();
    global_promptGate = onlyPlaceIn(global_promptSite->gate);
    if (!global_partTwo) {
        findPlayerInventory();
        showCountsByLimit();
    }

    {
        const uint64_t settle = onlyPlaceIn(global_site->settle);
        if (!settle) {
            writeLog("the place a pickup's amount is settled was not found; "
                     "amounts are left alone");
        } else {
            findAmountOffsets(settle);
            if (!loaderHookAddress("pickup_spawn_amount",
                                   settle + global_site->hookAt,
                                   pickupSpawnAmount, nullptr))
                writeLog("the amount could not be hooked");
            else if (global_handlesKnown)
                installCraftingNumbers();
        }
    }

    installNoticeDecimals();

    installRecords();
    installMagazines();
    if (global_partTwo) {
        installAwards();
        installGivenAmounts();
        findCurrentTask();
    }

    {
        static const char* const lookupSignature =
            "const struct ScriptValue *__cdecl ScriptManager::LookupInModule"
            "(class StringId64,class StringId64)";
        const uint64_t found = loaderFindFunction(
            "ScriptManager::LookupInModule", lookupSignature);
        if (found)
            global_lookupInModule = (LookupInModuleFn)found;
        else if (!global_partTwo)
            writeLog("the symbol lookup was not found; carry limits are left "
                     "alone");
    }

    {
        static const char* const listenerSignature =
            "void __cdecl ScriptManager::ListenerUpdate(void)";
        if (!loaderHookFunction("ScriptManager::ListenerUpdate",
                                listenerSignature, applySettingsOnGameThread,
                                nullptr))
            writeLog(global_partTwo
                         ? "the script update could not be hooked, so a change "
                           "to the settings takes effect only when the game "
                           "is started again, the carry limits are left as "
                           "the game has them, and the Ellie side's settings "
                           "are used whichever side is played, in No Return "
                           "too"
                         : "the script update could not be hooked, so the "
                           "carry limits are left as the game has them");
        else if (global_partTwo) {
            findPartTwoLimits();
            if (global_partTwoLimitsFound) hookPromptCountTests();
            installCraftTexts();
        }
    }

    CloseHandle(CreateThread(nullptr, 0, reporting, nullptr, 0, nullptr));
    return 0;
}




extern "C" TLOU_PLUGIN_EXPORT int DescribePickup(int at, char* out,
                                                 unsigned room) {
    if (!out || !room) return 0;
    out[0] = 0;
    if (at < 0 || at >= (int)global_liveCount) return 0;
    const LivePickup* one = &global_live[at];
    const uint64_t record = one->record;

    char line[512];
    if (!record) {
        sprintf_s(line, "%d: nothing remembered here", at);
    } else {
        const uint64_t object = pickupNow(one);
        int holds = 0, readable = 0;
        if (object) {
            LYING_GUARD_TRY {
                holds = *(volatile int*)(object + global_amountAt);
                readable = 1;
            } LYING_GUARD_EXCEPT { readable = 0; }
        }
        if (!object)
            sprintf_s(line, "%d: %s, heap record %016llX id %u, is no longer "
                            "in the level; born holding %d, made %d", at,
                      plainNameOfId(one->item), (unsigned long long)record,
                      one->id, one->vanilla, one->made);
        else if (!readable)
            sprintf_s(line, "%d: %s, heap record %016llX id %u, is at %016llX "
                            "and cannot be read", at,
                      plainNameOfId(one->item), (unsigned long long)record,
                      one->id, (unsigned long long)object);
        else
            sprintf_s(line, "%d: %s, heap record %016llX id %u, is at %016llX; "
                            "born holding %d, made %d, holds %d, %d taken "
                            "before the last change to the settings", at,
                      plainNameOfId(one->item), (unsigned long long)record,
                      one->id, (unsigned long long)object, one->vanilla,
                      one->made, holds, one->taken);
    }
    unsigned n = 0;
    while (line[n] && n + 1 < room) { out[n] = line[n]; ++n; }
    out[n] = 0;
    return 1;
}

extern "C" TLOU_PLUGIN_EXPORT int PickupsRemembered(void) {
    return (int)global_liveCount;
}

extern "C" TLOU_PLUGIN_EXPORT unsigned PickupChanges(void) {
    return (unsigned)global_pickupsSeen + (unsigned)global_liveRefreshes;
}

extern "C" TLOU_PLUGIN_EXPORT unsigned PickupsWithoutHandle(void) {
    return (unsigned)global_noHandle;
}



extern "C" __declspec(dllexport) int ItWasAllJustLyingThereSeedState(char* text, int size) {
    if (!text || size <= 0) return 0;
    char line[768];
    line[0] = 0;
    if (!global_recordsOn) {
        formatInto(line, sizeof(line), global_recordsFailed
                       ? "No seed: the game's code the records need was not "
                         "found or could not be hooked (see the plugin's "
                         "log), so each pickup takes its own random amount "
                         "when it is set up, and no save is given a record"
                       : "No seed: the records are not running yet");
    } else {
        AcquireSRWLockShared(&global_recordLock);
        describeSeed(line, sizeof(line));
        ReleaseSRWLockShared(&global_recordLock);
    }
    const size_t length = strlen(line);
    if (length + 1 > (size_t)size) {
        text[0] = 0;
        return 0;
    }
    memcpy(text, line, length + 1);
    return (int)length;
}

static const char* const startingKitNames[] = {
    "bow-ellie", "pistol-beretta", "pistol-glock",
    "pistol-revolver-joel-player", "pistol-revolver-taurus",
    "pistol-xcaliber", "rifle-assault-firefly-ellie-player",
    "rifle-tommy-abby-player", "rifle-vepr", "two-by-four",
    "hammer-modern", "machete", "silencer", "silencer-durability",
    "recipe-ammo-arrow", "recipe-ammo-rifle-vepr", "recipe-health-kit",
    "recipe-melee-upgrade", "recipe-molotov", "recipe-pipe-bomb",
    "recipe-shiv", "recipe-silencer", "recipe-stun-bomb", "recipe-trap-bomb"
};

static const char* const watchedHookName[watchedHooks] = {
    "player-inventory-add-item-quantity", "lambda-eval", "give-player-weapon"
};

static const char* giveNameOf(uint64_t id) {
    if (!id) return "none read";
    const int i = itemOfId(id);
    if (i >= 0) return global_items[i].plain;
    for (const char* const name : startingKitNames)
        if (idOfName(name) == id) return name;
    return "one It Was All Just Lying There has no name for";
}

static void appendText(char* text, int size, int* used, const char* fmt, ...) {
    if (*used < 0) return;
    va_list ap;
    va_start(ap, fmt);
    const int written = _vsnprintf_s(text + *used, (size_t)(size - *used),
                                     _TRUNCATE, fmt, ap);
    va_end(ap);
    *used = written < 0 ? -1 : *used + written;
}

static void startLine(char* text, int size, int* used) {
    if (*used > 0) appendText(text, size, used, "\n");
}

static void appendItemMultiplier(char* text, int size, int* used,
                                 const char* gameName) {
    const int i = itemOfId(idOfName(gameName));
    if (i < 0) {
        appendText(text, size, used,
                   "not in It Was All Just Lying There's table");
        return;
    }
    const ItemSetting* s = &global_setting[i];
    const int group = global_items[i].group;
    const int count = global_bandCount[group];
    const int* end = global_bandEnd[group];
    appendText(text, size, used, "%s", s->on ? "on" : "off");
    if (count <= 1)
        appendText(text, size, used, ", one band x%g", s->band[0]);
    for (int b = 0; count > 1 && b < count; ++b) {
        if (b == 0)
            appendText(text, size, used, ", up to %d x%g", end[0], s->band[0]);
        else if (b == count - 1)
            appendText(text, size, used, ", above %d x%g", end[b - 1],
                       s->band[b]);
        else
            appendText(text, size, used, ", above %d up to %d x%g",
                       end[b - 1], end[b], s->band[b]);
    }
    appendText(text, size, used, ", %s",
               global_randomise[group] ? "randomised" : "not randomised");
}

static void appendGiveCall(char* text, int size, int* used,
                           const GiveCall* one, ULONGLONG nowUnits,
                           LONGLONG counterNow, LONGLONG frequency) {
    LONGLONG ticks = counterNow - one->at;
    if (ticks < 0 || frequency <= 0) ticks = 0;
    const ULONGLONG ago = frequency <= 0 ? 0
        : (ULONGLONG)(ticks / frequency) * 10000000ull
          + (ULONGLONG)(ticks % frequency) * 10000000ull
            / (ULONGLONG)frequency;
    ULARGE_INTEGER then;
    then.QuadPart = nowUnits > ago ? nowUnits - ago : 0;
    FILETIME thenFile;
    thenFile.dwLowDateTime = then.LowPart;
    thenFile.dwHighDateTime = then.HighPart;
    SYSTEMTIME t = {};
    FileTimeToSystemTime(&thenFile, &t);
    appendText(text, size, used,
               "%s call %ld, %04u-%02u-%02u %02u:%02u:%02u.%03u, thread %lu: ",
               watchedHookName[one->hook], one->number, t.wYear, t.wMonth,
               t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds,
               one->thread);
    if (one->hook == hookItemGiven)
        appendText(text, size, used, "%s, %d asked, %d after; ",
                   giveNameOf(one->thing), one->asked, one->after);
    else if (one->hook == hookWeaponGiven) {
        appendText(text, size, used, "%s", giveNameOf(one->thing));
        if (one->ammo)
            appendText(text, size, used, " (default ammo %s)",
                       giveNameOf(one->ammo));
        appendText(text, size, used, ", ammo %d asked, %d after; ",
                   one->asked, one->after);
    }
    appendText(text, size, used, "calling script ");
    if (one->scriptRead == scriptNotLookedFor)
        appendText(text, size, used, "not looked for");
    else if (one->scriptRead == scriptNoneFound)
        appendText(text, size, used, "none");
    else {
        if (one->words >= 0)
            appendText(text, size, used, "of %d instructions", one->words);
        else
            appendText(text, size, used, "whose instruction count could not "
                                         "be read");
        appendText(text, size, used, ", module %s",
                   one->module == 1 ? "global"
                   : one->module == 0 ? "not global" : "unreadable");
        appendText(text, size, used, ", run by the script machine of %s",
                   one->machine == machineFrame ? "state scripts"
                   : "evaluated scripts");
    }
    for (int k = 0; k < one->failedCount && k < mostTestsFailed; ++k)
        appendText(text, size, used, "; %s", giveTestText[one->failed[k]].text);
    appendText(text, size, used, "; %s", giveTestText[one->ended].text);
}



extern "C" __declspec(dllexport) int ItWasAllJustLyingThereGiveState(char* text, int size) {
    if (!text || size <= 0) return 0;
    text[0] = 0;
    int used = 0;
    if (!global_partTwo) {
        appendText(text, size, &used, "Part I has no No Return, so no gives "
                                      "are watched");
        if (used < 0) {
            text[0] = 0;
            return 0;
        }
        return used;
    }

    appendText(text, size, &used,
               "No Return run: %s now, %s as It Was All Just Lying There's "
               "tick last saw it; the byte is-rogue-mode? reads %s",
               noReturnRunNow() ? "on" : "off", global_noReturn ? "on" : "off",
               global_noReturnFailed ? "could not be read (see the plugin's "
                                       "log)"
               : global_noReturnByte ? "was found" : "is not found yet");
    startLine(text, size, &used);
    appendText(text, size, &used,
               "daily run: %s now, %s as It Was All Just Lying There's tick "
               "last saw it; the run kind rogue-get-overall-mode reads %s",
               dailyRunNow() ? "yes" : "no", global_dailyRun ? "yes" : "no",
               global_runKindFailed ? "was not found or could not be read, "
                                      "so every No Return run is taken for a "
                                      "daily run (see the plugin's log)"
               : global_runKindAt ? "was found" : "is not found yet");
    startLine(text, size, &used);
    appendText(text, size, &used,
               "No Return multipliers in memory: starting kits x%g, run bonus "
               "parts x%g, trading-post purchases x%g; as they apply now: "
               "x%g, x%g, x%g",
               (double)global_startingKitMultiplier,
               (double)global_runBonusPartsMultiplier,
               (double)global_tradingPostMultiplier,
               noReturnMultiplierNow(global_startingKitMultiplier),
               noReturnMultiplierNow(global_runBonusPartsMultiplier),
               noReturnMultiplierNow(global_tradingPostMultiplier));
    startLine(text, size, &used);
    appendText(text, size, &used, "parts in memory: ");
    appendItemMultiplier(text, size, &used, "parts");
    startLine(text, size, &used);
    appendText(text, size, &used, "currency in memory: ");
    appendItemMultiplier(text, size, &used, "vendor-currency");

    const char* const patternText[] = { "not searched yet", "found",
                                        "not found" };
    startLine(text, size, &used);
    appendText(text, size, &used,
               "the script machine of state scripts: %s; the script machine "
               "of evaluated scripts: %s",
               patternText[global_frameMachineState],
               patternText[global_stackMachineState]);
    const int installed = global_givenAmountsInstalled != 0;
    for (int h = 0; h < watchedHooks; ++h) {
        startLine(text, size, &used);
        if (global_hookedAt[h])
            appendText(text, size, &used, "%s: hooked at %08llX",
                       watchedHookName[h],
                       (unsigned long long)(global_hookedAt[h]
                                            - global_moduleBase));
        else
            appendText(text, size, &used, "%s: %s", watchedHookName[h],
                       installed ? "not hooked (see the plugin's log)"
                                 : "not hooked yet");
    }
    startLine(text, size, &used);
    if (global_defaultAmmoOf)
        appendText(text, size, &used, "weapon-get-default-ammo-id: found at "
                   "%08llX (called, not hooked)",
                   (unsigned long long)(global_defaultAmmoOf
                                        - global_moduleBase));
    else
        appendText(text, size, &used, "weapon-get-default-ammo-id: %s",
                   !installed ? "not looked for yet"
                   : global_frameMachineKnown
                       ? "not found"
                       : "not looked for, as the script machine of state "
                         "scripts was not found");

    for (int h = 0; h < watchedHooks; ++h) {
        startLine(text, size, &used);
        appendText(text, size, &used, "%s: %ld calls", watchedHookName[h],
                   (long)global_hookCalls[h]);
        for (int test = 0; test < giveTests; ++test) {
            if (giveTestText[test].hook != h) continue;
            startLine(text, size, &used);
            appendText(text, size, &used, "%s: %ld %s", watchedHookName[h],
                       (long)global_giveTestCount[test],
                       giveTestText[test].text);
        }
    }

    SYSTEMTIME localNow;
    GetLocalTime(&localNow);
    FILETIME fileNow;
    SystemTimeToFileTime(&localNow, &fileNow);
    ULARGE_INTEGER unitsNow;
    unitsNow.LowPart = fileNow.dwLowDateTime;
    unitsNow.HighPart = fileNow.dwHighDateTime;
    LARGE_INTEGER counterNow, frequency;
    QueryPerformanceCounter(&counterNow);
    QueryPerformanceFrequency(&frequency);
    for (int h = 0; h < watchedHooks; ++h) {
        GiveCall kept[lastCallsKept];
        int keptCount = 0;
        for (int k = 0; k < lastCallsKept; ++k) {
            GiveCallSlot* slot = &global_lastCalls[h][k];
            const LONG before = InterlockedCompareExchange(&slot->number, 0, 0);
            if (!before) continue;
            const GiveCall copy = slot->call;
            if (InterlockedCompareExchange(&slot->number, 0, 0) != before
                || copy.number != before)
                continue;
            int at = keptCount++;
            while (at > 0 && kept[at - 1].number > copy.number) {
                kept[at] = kept[at - 1];
                --at;
            }
            kept[at] = copy;
        }
        for (int k = 0; k < keptCount; ++k) {
            startLine(text, size, &used);
            appendGiveCall(text, size, &used, &kept[k], unitsNow.QuadPart,
                           counterNow.QuadPart, frequency.QuadPart);
        }
    }

    if (used < 0) {
        text[0] = 0;
        return 0;
    }
    return used;
}

extern "C" TLOU_PLUGIN_EXPORT const char* PluginName(void)
    { return "It Was All Just Lying There"; }
extern "C" TLOU_PLUGIN_EXPORT const char* PluginVersion(void) { return "v1.1.0"; }
extern "C" TLOU_PLUGIN_EXPORT const char* PluginAuthor(void)  { return "mwith77"; }

extern "C" TLOU_PLUGIN_EXPORT int SupportsGame(LoaderHandle) { return 1; }

static volatile LONG global_initCalled = 0;

static DWORD WINAPI standalone(LPVOID) {
    Sleep(2000);
    if (!global_initCalled)
        writeLog("no loader present; nothing can be hooked");
    return 0;
}

static void settingsPathFrom(const char* modFolder) {
    formatInto(global_iniPath, sizeof(global_iniPath), "%s\\%s.ini", modFolder,
               modBaseName);
}

static const uint32_t partOneBuildStamp = 0x685BEBE1u;
static const uint32_t partTwoBuildStamps[] = { 0x687DF976u, 0x687DFAA4u };

static void chooseGame() {
    const uint32_t stamp = loaderGameTimeDateStamp();
    int partTwo = 0;
    for (const uint32_t partTwoStamp : partTwoBuildStamps)
        if (stamp == partTwoStamp) partTwo = 1;
    if (!partTwo && stamp != partOneBuildStamp) {
        const char* exe = loaderGameExeName();
        partTwo = exe && (_stricmp(exe, "tlou-ii.exe") == 0
                          || _stricmp(exe, "tlou-ii-l.exe") == 0);
    }
    global_partTwo = partTwo;
    global_items = partTwo ? partTwoItems : partOneItems;
    global_itemCount = partTwo ? partTwoItemCount : partOneItemCount;
    global_site = partTwo ? &partTwoSite : &partOneSite;
    global_promptSite = partTwo ? &partTwoPromptSite : &partOnePromptSite;
    global_noticeSite = partTwo ? &partTwoNoticeSite : &partOneNoticeSite;
    global_recordSites = partTwo ? &partTwoRecordSites : &partOneRecordSites;
    global_itemMapSymbol = partTwo ? LYING_PART_TWO_ITEM_MAP_SYMBOL : LYING_ITEM_MAP_SYMBOL;
    global_itemMapModule = partTwo ? LYING_PART_TWO_ITEM_MAP_MODULE : LYING_ITEM_MAP_MODULE;
}

extern "C" TLOU_PLUGIN_EXPORT int Init(LoaderHandle loader) {
    InterlockedExchange(&global_initCalled, 1);
    loaderBind(loader);
    loaderWatchBadArguments(PluginName());
    chooseGame();

    const char* folder = loaderModFolder();
    if (folder && *folder) {
        settingsPathFrom(folder);
        formatInto(global_logPath, sizeof(global_logPath), "%s\\%s.log",
                   folder, modBaseName);
    }

    writeDefaultSettings((HMODULE)&__ImageBase, global_iniPath);
    removeRenamedSettings(global_iniPath);

    CloseHandle(CreateThread(nullptr, 0, install, nullptr, 0, nullptr));
    return 1;
}

BOOL APIENTRY DllMain(HMODULE self, DWORD reason, LPVOID) {
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(self);

    char folder[MAX_PATH];
    const DWORD length = GetModuleFileNameA(self, folder, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) return TRUE;
    char* slash = strrchr(folder, '\\');
    if (slash) *slash = 0;
    settingsPathFrom(folder);

    formatInto(global_logPath, sizeof(global_logPath), "%s\\%s.log", folder,
               modBaseName);

    CloseHandle(CreateThread(nullptr, 0, standalone, nullptr, 0, nullptr));
    return TRUE;
}
