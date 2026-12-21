// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "Containers.h"
#include "File.h"
#include "String.h"
#include "Thread.h"

#include <cstdlib>
#include <cstring>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <cwchar>
#include <windows.h>
#else
#include <unistd.h>
extern "C" char** environ;
#endif

namespace Kite
{
    struct Env
    {
        Map<String, String> values;

        Env() = default;

        Env(Map<String, String> map) : values(std::move(map)) {}

        Env(std::initializer_list<Pair<const String, String>> list) : values(list) {}

        void insert(String key, String val)
        {
            values.insert(std::move(key), std::move(val));
        }

        bool containsKey(StringView key) const
        {
            return values.contains(key.toString());
        }

        String valueOf(StringView key, StringView defaultValue = {}) const
        {
            return values.value(key.toString(), defaultValue.toString());
        }

        static String get(StringView name, StringView defaultValue = {})
        {
            if (name.isEmpty())
                return defaultValue.toString();

            MutexLocker lock(envMutex());
#ifdef _WIN32
            const std::wstring wName = toWide(name);
            if (wName.empty())
                return defaultValue.toString();
            ::SetLastError(0);
            const DWORD needed = ::GetEnvironmentVariableW(wName.c_str(), nullptr, 0);
            if (needed == 0)
            {
                if (::GetLastError() == ERROR_ENVVAR_NOT_FOUND)
                    return defaultValue.toString();
                return {};
            }
            std::wstring buf(needed, L'\0');
            const DWORD written = ::GetEnvironmentVariableW(wName.c_str(), buf.data(), needed);
            if (written == 0 && ::GetLastError() == ERROR_ENVVAR_NOT_FOUND)
                return defaultValue.toString();
            buf.resize(written);
            return fromWide(buf.c_str());
#else
            const String key = name.toString();
            const char* val = std::getenv(key.c_str());
            if (!val)
                return defaultValue.toString();
            return String(val);
#endif
        }

        static String value(StringView name, StringView defaultValue = {})
        {
            return get(name, defaultValue);
        }

        static bool contains(StringView name)
        {
            if (name.isEmpty())
                return false;

            MutexLocker lock(envMutex());
#ifdef _WIN32
            const std::wstring wName = toWide(name);
            if (wName.empty())
                return false;
            ::SetLastError(0);
            const DWORD needed = ::GetEnvironmentVariableW(wName.c_str(), nullptr, 0);
            return needed > 0 || ::GetLastError() != ERROR_ENVVAR_NOT_FOUND;
#else
            const String key = name.toString();
            return std::getenv(key.c_str()) != nullptr;
#endif
        }

        static bool isSet(StringView name)
        {
            return contains(name);
        }

        static bool isEmpty(StringView name)
        {
            if (name.isEmpty())
                return true;

            MutexLocker lock(envMutex());
#ifdef _WIN32
            const std::wstring wName = toWide(name);
            if (wName.empty())
                return true;
            ::SetLastError(0);
            const DWORD needed = ::GetEnvironmentVariableW(wName.c_str(), nullptr, 0);
            return needed <= 1;
#else
            const String key = name.toString();
            const char* val = std::getenv(key.c_str());
            return !val || *val == '\0';
#endif
        }

        static int intValue(StringView name, int defaultValue = 0, bool* ok = nullptr)
        {
            if (!contains(name))
            {
                if (ok)
                    *ok = false;
                return defaultValue;
            }
            const String raw = get(name).trimmed();
            bool parsedOk = false;
            const int parsed = raw.toInt(&parsedOk);
            if (ok)
                *ok = parsedOk;
            return parsedOk ? parsed : defaultValue;
        }

        static bool set(StringView name, StringView val, bool overwrite = true)
        {
            if (name.isEmpty())
                return false;

            MutexLocker lock(envMutex());
#ifdef _WIN32
            const std::wstring wName = toWide(name);
            if (wName.empty())
                return false;
            ::SetLastError(0);
            const DWORD needed = ::GetEnvironmentVariableW(wName.c_str(), nullptr, 0);
            const bool exists = (needed > 0 || ::GetLastError() != ERROR_ENVVAR_NOT_FOUND);
            if (!overwrite && exists)
                return true;
            const std::wstring wVal = toWide(val);
            return ::SetEnvironmentVariableW(wName.c_str(), wVal.c_str()) != 0;
#else
            const String key = name.toString();
            if (!overwrite && std::getenv(key.c_str()) != nullptr)
                return true;
            const String v = val.toString();
            return ::setenv(key.c_str(), v.c_str(), 1) == 0;
#endif
        }

        static bool loadDotEnv(StringView filePath = ".env", bool overwrite = false, int* outLoadedCount = nullptr)
        {
            if (outLoadedCount)
                *outLoadedCount = 0;

            if (filePath.isEmpty())
                return false;

            File envFile(filePath);
            if (!envFile.open(File::ReadOnly))
                return false;

            const String content = envFile.readAll();
            envFile.close();

            StringView view = content.view();
            if (view.size() >= 3 &&
                static_cast<unsigned char>(view[0]) == 0xEF &&
                static_cast<unsigned char>(view[1]) == 0xBB &&
                static_cast<unsigned char>(view[2]) == 0xBF)
            {
                view = view.sliced(3);
            }

            int loaded = 0;
            sizetype pos = 0;
            const sizetype total = view.size();

            while (pos < total)
            {
                sizetype lineEnd = pos;
                while (lineEnd < total && view[lineEnd] != '\n' && view[lineEnd] != '\r')
                    ++lineEnd;

                StringView line = view.sliced(pos, lineEnd - pos);

                pos = lineEnd;
                if (pos < total && view[pos] == '\r')
                    ++pos;
                if (pos < total && view[pos] == '\n')
                    ++pos;

                sizetype i = 0;
                while (i < line.size() && (line[i] == ' ' || line[i] == '\t'))
                    ++i;
                line = line.sliced(i);

                if (line.isEmpty() || line[0] == '#')
                    continue;

                if (line.startsWith("export") && line.size() > 6 && (line[6] == ' ' || line[6] == '\t'))
                {
                    sizetype afterExport = 6;
                    while (afterExport < line.size() && (line[afterExport] == ' ' || line[afterExport] == '\t'))
                        ++afterExport;
                    line = line.sliced(afterExport);
                }

                const auto eqCut = line.splitOnce('=');
                if (!eqCut || eqCut.first.isEmpty())
                    continue;

                const String key = eqCut.first.trimmed().toString();
                if (key.isEmpty())
                    continue;

                StringView rawVal = eqCut.second;
                sizetype vStart = 0;
                while (vStart < rawVal.size() && (rawVal[vStart] == ' ' || rawVal[vStart] == '\t'))
                    ++vStart;
                rawVal = rawVal.sliced(vStart);

                String parsedValue;
                if (!rawVal.isEmpty() && rawVal[0] == '"')
                {
                    sizetype idx = 1;
                    while (idx < rawVal.size())
                    {
                        const char ch = rawVal[idx];
                        if (ch == '"')
                            break;
                        if (ch == '\\' && idx + 1 < rawVal.size())
                        {
                            const char next = rawVal[idx + 1];
                            switch (next)
                            {
                            case 'n':
                                parsedValue.append('\n');
                                break;
                            case 'r':
                                parsedValue.append('\r');
                                break;
                            case 't':
                                parsedValue.append('\t');
                                break;
                            case '"':
                                parsedValue.append('"');
                                break;
                            case '\\':
                                parsedValue.append('\\');
                                break;
                            default:
                                parsedValue.append(next);
                                break;
                            }
                            idx += 2;
                            continue;
                        }
                        parsedValue.append(ch);
                        ++idx;
                    }
                }
                else if (!rawVal.isEmpty() && rawVal[0] == '\'')
                {
                    sizetype idx = 1;
                    while (idx < rawVal.size() && rawVal[idx] != '\'')
                    {
                        parsedValue.append(rawVal[idx]);
                        ++idx;
                    }
                }
                else
                {
                    sizetype endIdx = rawVal.size();
                    for (sizetype idx = 0; idx < rawVal.size(); ++idx)
                    {
                        if (rawVal[idx] == '#' && (idx == 0 || rawVal[idx - 1] == ' ' || rawVal[idx - 1] == '\t'))
                        {
                            endIdx = idx;
                            break;
                        }
                    }
                    parsedValue = rawVal.sliced(0, endIdx).toString().trimmed();
                }

                if ((overwrite || !isSet(key)) && set(key, parsedValue, overwrite))
                    ++loaded;
            }

            if (outLoadedCount)
                *outLoadedCount = loaded;
            return true;
        }

        static bool loadDotEnv(StringView filePath, int* outLoadedCount)
        {
            return loadDotEnv(filePath, false, outLoadedCount);
        }

        static bool unset(StringView name)
        {
            if (name.isEmpty())
                return false;

            MutexLocker lock(envMutex());
#ifdef _WIN32
            const std::wstring wName = toWide(name);
            if (wName.empty())
                return false;
            ::SetLastError(0);
            if (::SetEnvironmentVariableW(wName.c_str(), nullptr) != 0)
                return true;
            return ::GetLastError() == ERROR_ENVVAR_NOT_FOUND;
#else
            const String key = name.toString();
            return ::unsetenv(key.c_str()) == 0;
#endif
        }

        static bool remove(StringView name)
        {
            return unset(name);
        }

        static Map<String, String> systemEnvironment()
        {
            Map<String, String> result;
            MutexLocker lock(envMutex());
#ifdef _WIN32
            LPWCH envBlock = ::GetEnvironmentStringsW();
            if (!envBlock)
                return result;

            const wchar_t* cursor = envBlock;
            while (*cursor != L'\0')
            {
                const size_t len = std::wcslen(cursor);
                const String entry = fromWide(cursor, static_cast<int>(len));
                const auto eqCut = entry.view().splitOnce('=');
                if (eqCut && !eqCut.first.isEmpty())
                    result.insert(eqCut.first.toString(), eqCut.second.toString());
                cursor += len + 1;
            }
            ::FreeEnvironmentStringsW(envBlock);
#else
            if (environ)
            {
                for (char** env = environ; *env != nullptr; ++env)
                {
                    const auto eqCut = StringView(*env).splitOnce('=');
                    if (eqCut && !eqCut.first.isEmpty())
                        result.insert(eqCut.first.toString(), eqCut.second.toString());
                }
            }
#endif
            return result;
        }

    private:
        static Mutex& envMutex()
        {
            static Mutex mtx;
            return mtx;
        }

#ifdef _WIN32
        static std::wstring toWide(StringView utf8)
        {
            if (utf8.isEmpty())
                return {};
            const int needed = ::MultiByteToWideChar(
                CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0
            );
            if (needed <= 0)
                return {};
            std::wstring out(static_cast<size_t>(needed), L'\0');
            ::MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), needed);
            return out;
        }

        static String fromWide(const wchar_t* wide, int len = -1)
        {
            if (!wide)
                return {};
            if (len < 0)
                len = static_cast<int>(std::wcslen(wide));
            if (len <= 0)
                return {};
            const int needed = ::WideCharToMultiByte(CP_UTF8, 0, wide, len, nullptr, 0, nullptr, nullptr);
            if (needed <= 0)
                return {};
            String out;
            out.resize(static_cast<size_t>(needed));
            ::WideCharToMultiByte(CP_UTF8, 0, wide, len, out.data(), needed, nullptr, nullptr);
            return out;
        }
#endif
    };

    inline String qEnvironmentVariable(StringView varName, StringView defaultValue = {})
    {
        return Env::get(varName, defaultValue);
    }

    inline bool qEnvironmentVariableIsSet(StringView varName)
    {
        return Env::isSet(varName);
    }

    inline bool qEnvironmentVariableIsEmpty(StringView varName)
    {
        return Env::isEmpty(varName);
    }

    inline int qEnvironmentVariableIntValue(StringView varName, bool* ok = nullptr)
    {
        return Env::intValue(varName, 0, ok);
    }

    inline bool qputenv(StringView varName, StringView value)
    {
        return Env::set(varName, value);
    }

    inline bool qunsetenv(StringView varName)
    {
        return Env::unset(varName);
    }
} // namespace Kite
