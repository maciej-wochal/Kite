// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "Containers.h"

#include "ByteArray.h"
#include "Dir.h"
#include "File.h"
#include "FileInfo.h"
#include "String.h"
#include "Variant.h"

#include <cctype>
#include <cstdlib>
#include <cstring>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <cwchar>
#include <windows.h>
#ifdef max
#undef max
#endif
#ifdef min
#undef min
#endif
#ifdef _MSC_VER
#pragma comment(lib, "advapi32.lib")
#endif
#endif

namespace Kite
{
    /// @brief Persistent application settings supporting INI, JSON, TOML, YAML, and Windows Registry.
    ///
    /// @code
    /// Settings cfg("app.toml", Settings::TomlFormat);
    /// cfg.setValue("network/port", 8080);
    /// int port = cfg.value("network/port", 80).toInt();
    /// @endcode
    class Settings
    {
    public:
        enum Format
        {
            AutoFormat,
            NativeFormat,
            IniFormat,
            RegistryFormat,
            YamlFormat,
            TomlFormat
        };

        enum Scope
        {
            UserScope,
            SystemScope
        };

        enum Platform
        {
            LinuxPlatform,
            MacOSPlatform,
            WindowsPlatform,
            CurrentPlatform
        };

        enum Status
        {
            NoError = 0,
            AccessError = 1,
            FormatError = 2
        };

        Status status() const noexcept
        {
            return currentStatus;
        }

        explicit Settings(
            StringView organization, StringView application = {}, Scope scope = UserScope, Format format = NativeFormat
        )
            : activeFormat(resolveFormat(format)), activeScope(scope),
              storagePath(
                  activeFormat == RegistryFormat
                      ? resolveDefaultRegistryPath(organization, application, scope)
                      : resolveDefaultFilePath(organization, application, scope, CurrentPlatform)
              )
        {
            load();
        }

        Settings(Format format, Scope scope, StringView organization, StringView application = {})
            : Settings(organization, application, scope, format)
        {
        }

        explicit Settings(const String& pathOrKey, Format format = AutoFormat)
            : activeFormat(resolveFormat(format, pathOrKey)),
              activeScope(activeFormat == RegistryFormat ? detectRegistryScope(pathOrKey) : UserScope),
              storagePath(activeFormat == RegistryFormat ? normalizeRegistryPath(pathOrKey) : pathOrKey)
        {
            load();
        }

        explicit Settings(const char* pathOrKey, Format format = AutoFormat) : Settings(String(pathOrKey), format) {}

        explicit Settings(StringView pathOrKey, Format format = AutoFormat) : Settings(pathOrKey.toString(), format) {}

        explicit Settings(const File& file, Format format = AutoFormat) : Settings(file.fileName(), format) {}

        ~Settings()
        {
            if (dirty)
                sync();
        }

        static String
        resolveDefaultRegistryPath(StringView organization, StringView application = {}, Scope scope = UserScope)
        {
            const String orgName = sanitizeSegment(organization.isEmpty() ? StringView("CoreApp") : organization);
            const String appName = sanitizeSegment(application.isEmpty() ? StringView(orgName) : application);

            const String hive = (scope == SystemScope) ? String("HKEY_LOCAL_MACHINE") : String("HKEY_CURRENT_USER");

            String fullPath = hive + "/Software/" + orgName;
            if (!application.isEmpty() && appName != orgName)
                fullPath += "/" + appName;

            return fullPath;
        }

        static String resolveDefaultFilePath(
            StringView organization,
            StringView application = {},
            Scope scope = UserScope,
            Platform platform = CurrentPlatform,
            StringView customBaseDir = {}
        )
        {
            const Platform targetPlatform = (platform == CurrentPlatform) ? detectPlatform() : platform;

            const String orgName = sanitizeSegment(organization.isEmpty() ? StringView("CoreApp") : organization);
            const String appName = sanitizeSegment(application.isEmpty() ? StringView(orgName) : application);

            String baseDir;

            if (!customBaseDir.isEmpty())
            {
                baseDir = customBaseDir.toString();
            }
            else if (targetPlatform == WindowsPlatform)
            {
                if (scope == SystemScope)
                {
                    baseDir = Env::get("ProgramData", "C:/ProgramData");
                    if (baseDir.isEmpty())
                        baseDir = "C:/ProgramData";
                }
                else
                {
                    baseDir = Env::get("APPDATA");
                    if (baseDir.isEmpty())
                    {
                        const String userProfile = Env::get("USERPROFILE");
                        baseDir = !userProfile.isEmpty()
                                      ? (userProfile + "/AppData/Roaming")
                                      : String("C:/Windows/System32/config/systemprofile/AppData/Roaming");
                    }
                }
            }
            else if (targetPlatform == MacOSPlatform)
            {
                if (scope == SystemScope)
                {
                    baseDir = "/Library/Application Support";
                }
                else
                {
                    const String home = Env::get("HOME");
                    baseDir = !home.isEmpty() ? (home + "/Library/Application Support")
                                              : String("/Library/Application Support");
                }
            }
            else
            {
                if (scope == SystemScope)
                {
                    baseDir = "/etc";
                }
                else
                {
                    baseDir = Env::get("XDG_CONFIG_HOME");
                    if (baseDir.isEmpty())
                    {
                        const String home = Env::get("HOME");
                        baseDir = !home.isEmpty() ? (home + "/.config") : String("/etc");
                    }
                }
            }

            String fullPath = Dir::cleanPath(baseDir) + "/" + orgName;
            if (!application.isEmpty() && appName != orgName)
                fullPath += "/" + appName;

            fullPath += "/" + appName + ".ini";
            return Dir::cleanPath(fullPath);
        }

        Format format() const noexcept
        {
            return activeFormat;
        }

        Scope scope() const noexcept
        {
            return activeScope;
        }

        String fileName() const
        {
            if (activeFormat == RegistryFormat)
                return storagePath;
            return FileInfo(storagePath).filePath();
        }

        void beginGroup(StringView prefix)
        {
            const String clean = trimSlashes(prefix);
            if (clean.isEmpty())
                return;

            groupStack.append(clean);
        }

        void endGroup()
        {
            if (!groupStack.isEmpty())
                groupStack.removeLast();
        }

        String group() const
        {
            if (groupStack.isEmpty())
                return {};

            return groupStack.join("/");
        }

        void setValue(StringView key, const Variant& value)
        {
            const String fullKey = makeFullKey(key);
            if (fullKey.isEmpty())
                return;

            listValues.remove(fullKey);
            values.insert(fullKey, value);
            dirty = true;
        }

        void setValue(StringView key, const StringList& list)
        {
            const String fullKey = makeFullKey(key);
            if (fullKey.isEmpty())
                return;

            listValues.insert(fullKey, list);
            values.insert(fullKey, Variant(list.join(", ")));
            dirty = true;
        }

        Variant value(StringView key, const Variant& defaultValue = {}) const
        {
            if (groupStack.isEmpty())
            {
                const StringView cleanKey = trimSlashesView(key);
                if (cleanKey.isEmpty())
                    return defaultValue;
                if (const auto it = values.find(cleanKey); it != values.end())
                    return it->second;
                return defaultValue;
            }
            const String fullKey = makeFullKey(key);
            return values.value(fullKey, defaultValue);
        }

        StringList valueStringList(StringView key, const StringList& defaultValue = {}) const
        {
            const String fullKey = makeFullKey(key);
            if (listValues.contains(fullKey))
                return listValues.value(fullKey);
            if (!values.contains(fullKey))
                return defaultValue;
            const String raw = values.value(fullKey).toString().trimmed();
            if (raw.isEmpty())
                return {};
            StringList out;
            for (const auto& part : raw.split(','))
                out.append(part.trimmed());
            return out;
        }

        bool contains(StringView key) const
        {
            if (groupStack.isEmpty())
            {
                const StringView cleanKey = trimSlashesView(key);
                return !cleanKey.isEmpty() && values.find(cleanKey) != values.end();
            }
            const String fullKey = makeFullKey(key);
            return values.contains(fullKey);
        }

        void remove(StringView key)
        {
            const String fullKey = makeFullKey(key);
            if (fullKey.isEmpty())
                return;

            if (values.remove(fullKey))
                dirty = true;
            listValues.remove(fullKey);

            const String prefix = fullKey + "/";
            for (auto it = values.begin(); it != values.end();)
            {
                if (it->first.startsWith(prefix))
                {
                    listValues.remove(it->first);
                    it = values.erase(it);
                    dirty = true;
                }
                else
                {
                    ++it;
                }
            }
        }

        void clear()
        {
            if (!values.isEmpty())
            {
                values.clear();
                dirty = true;
            }
        }

        StringList allKeys() const
        {
            StringList result;
            const String prefix = currentPrefixWithSlash();

            for (const auto& [k, v] : values)
            {
                (void)v;
                if (prefix.isEmpty())
                {
                    result.append(k);
                }
                else if (k.size() > prefix.size() && k.startsWith(prefix))
                {
                    result.append(k.mid(prefix.size()));
                }
            }

            return result;
        }

        StringList childKeys() const
        {
            StringList result;
            const String prefix = currentPrefixWithSlash();

            for (const auto& [k, v] : values)
            {
                (void)v;
                if (prefix.isEmpty())
                {
                    if (!k.contains('/'))
                        result.append(k);
                }
                else if (k.size() > prefix.size() && k.startsWith(prefix))
                {
                    const StringView rest(k.data() + prefix.size(), k.size() - prefix.size());
                    if (!rest.contains('/'))
                        result.append(rest.toString());
                }
            }

            return result;
        }

        StringList childGroups() const
        {
            StringList result;
            const String prefix = currentPrefixWithSlash();

            for (const auto& [k, v] : values)
            {
                (void)v;
                StringView rest;
                if (prefix.isEmpty())
                {
                    rest = k;
                }
                else if (k.size() > prefix.size() && k.startsWith(prefix))
                {
                    rest = StringView(k.data() + prefix.size(), k.size() - prefix.size());
                }
                else
                {
                    continue;
                }

                const auto slash = rest.indexOf('/');
                if (slash != StringView::npos && slash > 0)
                {
                    String groupName = rest.left(slash).toString();
                    if (!result.contains(groupName))
                        result.append(groupName);
                }
            }

            return result;
        }

        bool sync()
        {
            if (storagePath.isEmpty())
            {
                currentStatus = AccessError;
                return false;
            }

            if (activeFormat == RegistryFormat)
            {
                const bool ok = syncRegistry();
                currentStatus = ok ? NoError : AccessError;
                return ok;
            }

            const String parent = FileInfo(storagePath).dirPath();
            if (!parent.isEmpty() && parent != ".")
            {
                Dir parentDir(parent);
                if (!parentDir.exists() && !parentDir.mkpath("."))
                {
                    currentStatus = AccessError;
                    return false;
                }
            }

            Map<String, List<Pair<String, Variant>>> sections;

            for (const auto& [fullKey, val] : values)
            {
                const auto slash = fullKey.lastIndexOf('/');
                if (slash == String::npos)
                {
                    sections[String()].emplace_back(fullKey, val);
                }
                else
                {
                    sections[fullKey.left(slash)].emplace_back(fullKey.mid(slash + 1), val);
                }
            }

            String serialized;
            if (activeFormat == TomlFormat)
            {
                serialized = serializeToml(sections, listValues);
            }
            else if (activeFormat == YamlFormat)
            {
                serialized = serializeYaml(sections, listValues);
            }
            else
            {
                bool firstSection = true;
                for (const auto& [sectionName, entries] : sections)
                {
                    if (!firstSection)
                        serialized.append('\n');
                    firstSection = false;

                    if (!sectionName.isEmpty())
                    {
                        serialized.append('[');
                        serialized.append(escapeIni(sectionName));
                        serialized.append("]\n");
                    }

                    for (const auto& [entryKey, entryVal] : entries)
                    {
                        serialized.append(escapeIni(entryKey));
                        serialized.append('=');
                        serialized.append(encodeVariant(entryVal));
                        serialized.append('\n');
                    }
                }
            }

            const String tempPath = storagePath + ".tmp";

            File outFile(tempPath);
            if (!outFile.open(File::WriteOnly))
            {
                currentStatus = AccessError;
                return false;
            }

            if (!outFile.write(serialized) || !outFile.flush())
            {
                outFile.close();
                outFile.remove();
                currentStatus = AccessError;
                return false;
            }
            outFile.close();

            if (!File::rename(tempPath, storagePath))
            {
                File::remove(storagePath);
                if (!File::rename(tempPath, storagePath))
                {
                    File::remove(tempPath);
                    return false;
                }
            }

            dirty = false;
            currentStatus = NoError;
            return true;
        }

        void reload()
        {
            values.clear();
            listValues.clear();
            dirty = false;
            load();
        }

    private:
        static Format detectFormatFromContent(StringView filePath)
        {
            if (filePath.isEmpty())
                return IniFormat;

            File file(filePath.toString());
            if (!file.exists() || !file.open(File::ReadOnly))
                return IniFormat;

            const StringList lines = file.readAllLines();
            file.close();

            int yamlScore = 0;
            int tomlScore = 0;
            int inspected = 0;

            for (const auto& rawLine : lines)
            {
                const String line = stripInlineComment(rawLine);
                if (line.isEmpty())
                    continue;

                if (++inspected > 32)
                    break;

                if (line == "---" || line.startsWith("- "))
                {
                    yamlScore += 3;
                    continue;
                }

                if (line.startsWith("[[") && line.endsWith("]]"))
                {
                    tomlScore += 3;
                    continue;
                }

                const sizetype eqPos = findTopLevelChar(line, '=');
                const sizetype colonPos = findTopLevelChar(line, ':');

                if (eqPos != String::npos && eqPos > 0)
                {
                    const String rhs = line.mid(eqPos + 1).trimmed();
                    if ((rhs.startsWith('"') && rhs.endsWith('"')) || (rhs.startsWith('\'') && rhs.endsWith('\'')) ||
                        (rhs.startsWith('[') && rhs.endsWith(']')))
                    {
                        tomlScore += 2;
                    }
                }
                else if (colonPos != String::npos && colonPos > 0)
                {
                    yamlScore += 2;
                }
            }

            if (yamlScore > tomlScore && yamlScore > 0)
                return YamlFormat;
            if (tomlScore > yamlScore && tomlScore > 0)
                return TomlFormat;
            return IniFormat;
        }

        static Format resolveFormat(Format format, StringView pathOrKey = {})
        {
            if (format == AutoFormat)
            {
                const StringView trimmed = pathOrKey.trimmed();
                if (trimmed.startsWith("HKEY_", CaseInsensitive) || trimmed.startsWith("HKCU", CaseInsensitive) ||
                    trimmed.startsWith("HKLM", CaseInsensitive) || trimmed.startsWith("HKCR", CaseInsensitive) ||
                    trimmed.startsWith("HKU", CaseInsensitive))
                {
                    return RegistryFormat;
                }
                if (trimmed.endsWith(".yaml", CaseInsensitive) || trimmed.endsWith(".yml", CaseInsensitive))
                    return YamlFormat;
                if (trimmed.endsWith(".toml", CaseInsensitive))
                    return TomlFormat;
                if (trimmed.endsWith(".ini", CaseInsensitive))
                    return IniFormat;
                return detectFormatFromContent(trimmed);
            }
            if (format == NativeFormat)
                return IniFormat;
            return format;
        }

        static Scope detectRegistryScope(StringView path)
        {
            const String norm = normalizeRegistryPath(path);
            if (norm.startsWith("HKEY_LOCAL_MACHINE"))
                return SystemScope;
            return UserScope;
        }

        static String normalizeRegistryPath(StringView rawPath)
        {
            String clean = rawPath.toString();
            clean.replace('\\', '/');
            while (clean.endsWith('/'))
                clean.chop(1);

            const auto slashCut = clean.view().splitOnce('/');
            const StringView root = slashCut.first;

            StringView canonicalRoot = root;
            if (root == "HKCU" || root == "HKEY_CURRENT_USER")
                canonicalRoot = "HKEY_CURRENT_USER";
            else if (root == "HKLM" || root == "HKEY_LOCAL_MACHINE")
                canonicalRoot = "HKEY_LOCAL_MACHINE";
            else if (root == "HKCR" || root == "HKEY_CLASSES_ROOT")
                canonicalRoot = "HKEY_CLASSES_ROOT";
            else if (root == "HKU" || root == "HKEY_USERS")
                canonicalRoot = "HKEY_USERS";
            else if (root == "HKCC" || root == "HKEY_CURRENT_CONFIG")
                canonicalRoot = "HKEY_CURRENT_CONFIG";

            return slashCut ? (String(canonicalRoot) + "/" + slashCut.second) : canonicalRoot.toString();
        }

        static constexpr Platform detectPlatform() noexcept
        {
#ifdef _WIN32
            return WindowsPlatform;
#elif defined(__APPLE__)
            return MacOSPlatform;
#else
            return LinuxPlatform;
#endif
        }

        static String sanitizeSegment(StringView input)
        {
            String out;
            out.reserve(input.size());
            for (unsigned char c : input)
            {
                if (c < 0x20u || c == 0x7Fu || c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' ||
                    c == '<' || c == '>' || c == '|')
                {
                    out.append('_');
                }
                else
                {
                    out.append(static_cast<char>(c));
                }
            }
            while (!out.isEmpty() && (out.last() == ' ' || out.last() == '.'))
                out.chop(1);
            if (out.isEmpty() || out == "." || out == "..")
                return String("CoreApp");
            return out;
        }

        static StringView trimSlashesView(StringView text) noexcept
        {
            size_t start = 0;
            size_t end = text.size();
            while (start < end && (text[start] == '/' || text[start] == ' ' || text[start] == '\t' ||
                                   text[start] == '\r' || text[start] == '\n'))
            {
                ++start;
            }
            while (end > start && (text[end - 1] == '/' || text[end - 1] == ' ' || text[end - 1] == '\t' ||
                                   text[end - 1] == '\r' || text[end - 1] == '\n'))
            {
                --end;
            }
            return text.sliced(start, end - start);
        }

        static String trimSlashes(StringView text)
        {
            return trimSlashesView(text).toString();
        }

        String currentPrefixWithSlash() const
        {
            if (groupStack.isEmpty())
                return {};

            String prefix;
            for (const auto& g : groupStack)
            {
                prefix.append(g);
                prefix.append('/');
            }
            return prefix;
        }

        String makeFullKey(StringView key) const
        {
            const String cleanKey = trimSlashes(key);
            if (cleanKey.isEmpty())
                return {};

            const String prefix = currentPrefixWithSlash();
            return prefix + cleanKey;
        }

        static String escapeIni(StringView text)
        {
            String out;
            out.reserve(text.size());
            for (char c : text)
            {
                switch (c)
                {
                    case '\\': out.append("\\\\"); break;
                    case '\n': out.append("\\n"); break;
                    case '\r': out.append("\\r"); break;
                    case '\t': out.append("\\t"); break;
                    case '\0': out.append("\\0"); break;
                    case '=': out.append("\\="); break;
                    case '"': out.append("\\\""); break;
                    default: out.append(c); break;
                }
            }
            return out;
        }

        static String unescapeIni(StringView text)
        {
            if (!text.contains('\\'))
                return text.toString();
            String out;
            out.reserve(text.size());
            for (size_t i = 0; i < text.size(); ++i)
            {
                if (text[i] == '\\' && i + 1 < text.size())
                {
                    ++i;
                    switch (text[i])
                    {
                        case '\\': out.append('\\'); break;
                        case 'n': out.append('\n'); break;
                        case 'r': out.append('\r'); break;
                        case 't': out.append('\t'); break;
                        case '0': out.append('\0'); break;
                        case '=': out.append('='); break;
                        case '"': out.append('"'); break;
                        default: out.append(text[i]); break;
                    }
                }
                else
                {
                    out.append(text[i]);
                }
            }
            return out;
        }

        static String encodeVariant(const Variant& value)
        {
            if (value.isNull())
                return "@Invalid()";
            if (value.isBool())
                return value.toBool() ? "true" : "false";
            if (value.isInt() || value.isUInt() || value.isDouble())
                return value.toString();

            const String raw = value.toString();
            const String escaped = escapeIni(raw);

            bool needsQuotes = false;
            if (escaped.isEmpty() || std::isspace(static_cast<unsigned char>(escaped.first())) ||
                std::isspace(static_cast<unsigned char>(escaped.last())) || escaped == "true" || escaped == "false" ||
                escaped == "@Invalid()")
            {
                needsQuotes = true;
            }
            else if (escaped.isNumber())
            {
                needsQuotes = true;
            }

            if (needsQuotes)
                return "\"" + escaped + "\"";

            return escaped;
        }

        static Variant decodeVariant(StringView raw)
        {
            const StringView text = raw.trimmed();

            if (text == "@Invalid()")
                return Variant();

            if (text.size() >= 2 && text.first() == '"' && text.last() == '"')
            {
                return Variant(unescapeIni(text.sliced(1, text.size() - 2)));
            }

            if (text == "true")
                return Variant(true);
            if (text == "false")
                return Variant(false);

            bool okInt = false;
            const int intVal = text.toInt(&okInt);
            if (okInt)
                return Variant(intVal);

            bool okDouble = false;
            const double dblVal = text.toDouble(&okDouble);
            if (okDouble)
                return Variant(dblVal);

            return Variant(unescapeIni(text));
        }

#ifdef _WIN32
        static bool parseWinRegistryRoot(StringView normalizedPath, HKEY& rootHive, String& subKeyPath)
        {
            const String clean = normalizeRegistryPath(normalizedPath);
            const auto [root, subKeyView] = clean.view().splitOnce('/');
            subKeyPath = subKeyView.toString();
            subKeyPath.replace('/', '\\');

            if (root == "HKEY_CURRENT_USER")
                rootHive = HKEY_CURRENT_USER;
            else if (root == "HKEY_LOCAL_MACHINE")
                rootHive = HKEY_LOCAL_MACHINE;
            else if (root == "HKEY_CLASSES_ROOT")
                rootHive = HKEY_CLASSES_ROOT;
            else if (root == "HKEY_USERS")
                rootHive = HKEY_USERS;
            else if (root == "HKEY_CURRENT_CONFIG")
                rootHive = HKEY_CURRENT_CONFIG;
            else
                return false;

            return !subKeyPath.isEmpty();
        }

        static std::wstring toWide(StringView utf8)
        {
            if (utf8.isEmpty())
                return {};
            const int needed = ::MultiByteToWideChar(
                CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0
            );
            if (needed <= 0)
                return {};
            std::wstring wide(static_cast<size_t>(needed), L'\0');
            ::MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), wide.data(), needed);
            return wide;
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

#ifdef _WIN32
        void loadRegistryKeyRecursive(HKEY hKey, const String& prefix)
        {
            DWORD valueCount = 0;
            DWORD maxValueNameLen = 0;
            DWORD maxValueDataLen = 0;
            DWORD subKeyCount = 0;
            DWORD maxSubKeyLen = 0;

            if (::RegQueryInfoKeyW(
                    hKey,
                    nullptr,
                    nullptr,
                    nullptr,
                    &subKeyCount,
                    &maxSubKeyLen,
                    nullptr,
                    &valueCount,
                    &maxValueNameLen,
                    &maxValueDataLen,
                    nullptr,
                    nullptr
                ) != ERROR_SUCCESS)
            {
                return;
            }

            List<wchar_t> nameBuf(static_cast<size_t>(maxValueNameLen) + 2, L'\0');
            ByteArray dataBuf(static_cast<size_t>(maxValueDataLen) + 4, '\0');

            for (DWORD i = 0; i < valueCount; ++i)
            {
                DWORD nameLen = maxValueNameLen + 1;
                DWORD dataLen = maxValueDataLen + 2;
                DWORD type = REG_NONE;

                const LONG rc = ::RegEnumValueW(
                    hKey,
                    i,
                    nameBuf.data(),
                    &nameLen,
                    nullptr,
                    &type,
                    reinterpret_cast<LPBYTE>(dataBuf.data()),
                    &dataLen
                );
                if (rc != ERROR_SUCCESS)
                    continue;

                const String valName = (nameLen == 0) ? String("Default")
                                                      : fromWide(nameBuf.data(), static_cast<int>(nameLen));
                const String fullKey = prefix.isEmpty() ? valName : (prefix + "/" + valName);

                if (type == REG_DWORD && dataLen >= sizeof(DWORD))
                {
                    DWORD v = 0;
                    std::memcpy(&v, dataBuf.data(), sizeof(DWORD));
                    values[fullKey] = Variant(static_cast<int64>(v));
                }
                else if (type == REG_QWORD && dataLen >= sizeof(uint64))
                {
                    uint64 v = 0;
                    std::memcpy(&v, dataBuf.data(), sizeof(uint64));
                    values[fullKey] = Variant(static_cast<int64>(v));
                }
                else if (type == REG_BINARY)
                {
                    values[fullKey] = Variant(ByteArray(dataBuf.data(), static_cast<size_t>(dataLen)));
                }
                else if (type == REG_SZ || type == REG_EXPAND_SZ)
                {
                    const int wcharCount = static_cast<int>(dataLen / sizeof(wchar_t));
                    String s = fromWide(reinterpret_cast<const wchar_t*>(dataBuf.data()), wcharCount);
                    while (!s.isEmpty() && s.last() == '\0')
                        s.chop(1);
                    values[fullKey] = decodeVariant(s);
                }
                else if (type == REG_MULTI_SZ)
                {
                    const wchar_t* ptr = reinterpret_cast<const wchar_t*>(dataBuf.data());
                    const size_t totalWchars = dataLen / sizeof(wchar_t);
                    StringList list;
                    size_t pos = 0;
                    while (pos < totalWchars && ptr[pos] != L'\0')
                    {
                        const size_t itemLen = std::wcslen(ptr + pos);
                        list.append(fromWide(ptr + pos, static_cast<int>(itemLen)));
                        pos += itemLen + 1;
                    }
                    values[fullKey] = Variant(list.join(", "));
                }
            }

            List<wchar_t> subKeyBuf(static_cast<size_t>(maxSubKeyLen) + 2, L'\0');
            for (DWORD i = 0; i < subKeyCount; ++i)
            {
                DWORD subLen = maxSubKeyLen + 1;
                if (::RegEnumKeyExW(hKey, i, subKeyBuf.data(), &subLen, nullptr, nullptr, nullptr, nullptr) !=
                    ERROR_SUCCESS)
                {
                    continue;
                }

                const String subName = fromWide(subKeyBuf.data(), static_cast<int>(subLen));
                HKEY childKey = nullptr;
                if (::RegOpenKeyExW(hKey, subKeyBuf.data(), 0, KEY_READ, &childKey) == ERROR_SUCCESS)
                {
                    const String childPrefix = prefix.isEmpty() ? subName : (prefix + "/" + subName);
                    loadRegistryKeyRecursive(childKey, childPrefix);
                    ::RegCloseKey(childKey);
                }
            }
        }
#endif

        void loadRegistry()
        {
#ifdef _WIN32
            HKEY rootHive = nullptr;
            String baseSubKey;
            if (!parseWinRegistryRoot(storagePath, rootHive, baseSubKey))
                return;

            HKEY hKey = nullptr;
            const std::wstring wideBase = toWide(baseSubKey);
            if (::RegOpenKeyExW(rootHive, wideBase.c_str(), 0, KEY_READ, &hKey) != ERROR_SUCCESS)
                return;

            loadRegistryKeyRecursive(hKey, String());
            ::RegCloseKey(hKey);
#endif
        }

        bool syncRegistry()
        {
#ifdef _WIN32
            HKEY rootHive = nullptr;
            String baseSubKey;
            if (!parseWinRegistryRoot(storagePath, rootHive, baseSubKey))
                return false;

            const std::wstring wideBase = toWide(baseSubKey);
            ::RegDeleteTreeW(rootHive, wideBase.c_str());

            HKEY baseKey = nullptr;
            if (::RegCreateKeyExW(
                    rootHive,
                    wideBase.c_str(),
                    0,
                    nullptr,
                    REG_OPTION_NON_VOLATILE,
                    KEY_WRITE,
                    nullptr,
                    &baseKey,
                    nullptr
                ) != ERROR_SUCCESS)
            {
                return false;
            }

            bool ok = true;
            for (const auto& [fullKey, val] : values)
            {
                const auto slash = fullKey.lastIndexOf('/');
                HKEY targetKey = baseKey;
                bool closeTarget = false;
                String valueName = fullKey;

                if (slash != String::npos)
                {
                    String relSubKey = fullKey.left(slash);
                    relSubKey.replace('/', '\\');
                    valueName = fullKey.mid(slash + 1);

                    const std::wstring wideSub = toWide(relSubKey);
                    if (::RegCreateKeyExW(
                            baseKey,
                            wideSub.c_str(),
                            0,
                            nullptr,
                            REG_OPTION_NON_VOLATILE,
                            KEY_WRITE,
                            nullptr,
                            &targetKey,
                            nullptr
                        ) != ERROR_SUCCESS)
                    {
                        ok = false;
                        break;
                    }
                    closeTarget = true;
                }

                const std::wstring wideValName = (valueName == "Default") ? std::wstring() : toWide(valueName);

                LONG writeRc = ERROR_SUCCESS;
                if (val.isBool())
                {
                    const DWORD dw = val.toBool() ? 1u : 0u;
                    writeRc = ::RegSetValueExW(
                        targetKey, wideValName.c_str(), 0, REG_DWORD, reinterpret_cast<const BYTE*>(&dw), sizeof(DWORD)
                    );
                }
                else if (val.isInt() || val.isUInt())
                {
                    const int64 num = val.toLongLong();
                    if (num >= 0 && num <= 0xFFFFFFFFLL)
                    {
                        const DWORD dw = static_cast<DWORD>(num);
                        writeRc = ::RegSetValueExW(
                            targetKey,
                            wideValName.c_str(),
                            0,
                            REG_DWORD,
                            reinterpret_cast<const BYTE*>(&dw),
                            sizeof(DWORD)
                        );
                    }
                    else
                    {
                        const uint64 qw = static_cast<uint64>(num);
                        writeRc = ::RegSetValueExW(
                            targetKey,
                            wideValName.c_str(),
                            0,
                            REG_QWORD,
                            reinterpret_cast<const BYTE*>(&qw),
                            sizeof(uint64)
                        );
                    }
                }
                else if (val.isByteArray())
                {
                    const ByteArray bytes = val.toByteArray();
                    writeRc = ::RegSetValueExW(
                        targetKey,
                        wideValName.c_str(),
                        0,
                        REG_BINARY,
                        reinterpret_cast<const BYTE*>(bytes.constData()),
                        static_cast<DWORD>(bytes.size())
                    );
                }
                else
                {
                    const String encoded = encodeVariant(val);
                    std::wstring wideData = toWide(encoded);
                    wideData.push_back(L'\0');
                    writeRc = ::RegSetValueExW(
                        targetKey,
                        wideValName.c_str(),
                        0,
                        REG_SZ,
                        reinterpret_cast<const BYTE*>(wideData.data()),
                        static_cast<DWORD>(wideData.size() * sizeof(wchar_t))
                    );
                }

                if (closeTarget)
                    ::RegCloseKey(targetKey);

                if (writeRc != ERROR_SUCCESS)
                {
                    ok = false;
                    break;
                }
            }

            ::RegCloseKey(baseKey);
            if (ok)
                dirty = false;
            return ok;
#else
            dirty = false;
            return true;
#endif
        }

        void load()
        {
            currentStatus = NoError;
            if (storagePath.isEmpty())
            {
                currentStatus = AccessError;
                return;
            }

            if (activeFormat == RegistryFormat)
            {
                loadRegistry();
                return;
            }

            File inFile(storagePath);
            if (!inFile.exists())
                return;
            if (!inFile.open(File::ReadOnly))
            {
                currentStatus = AccessError;
                return;
            }

            if (activeFormat == TomlFormat || activeFormat == YamlFormat)
            {
                const StringList lines = inFile.readAllLines();
                inFile.close();
                if (activeFormat == TomlFormat)
                    loadToml(lines);
                else
                    loadYaml(lines);
                return;
            }

            const String raw = inFile.readAll();
            inFile.close();
            if (raw.isEmpty())
                return;

            const StringView content = raw.view();
            String currentSection;
            String keyBuf;

            for (StringView rawLine : content.lineViews())
            {
                const StringView line = rawLine.trimmed();
                if (line.isEmpty())
                    continue;

                if (line.first() == ';' || line.first() == '#')
                    continue;

                if (line.first() == '[' && line.last() == ']')
                {
                    const StringView inner(line.data() + 1, line.size() - 2);
                    if (!inner.contains('\\'))
                        currentSection = trimSlashesView(inner).toString();
                    else
                        currentSection = trimSlashes(unescapeIni(inner));
                    continue;
                }

                size_t eqPos = StringView::npos;
                for (size_t idx = 0; idx < line.size(); ++idx)
                {
                    if (line[idx] == '\\' && idx + 1 < line.size())
                    {
                        ++idx;
                        continue;
                    }
                    if (line[idx] == '=')
                    {
                        eqPos = idx;
                        break;
                    }
                }
                if (eqPos == StringView::npos || eqPos == 0)
                    continue;

                const StringView rawKey = StringView(line.data(), eqPos).trimmed();
                if (rawKey.isEmpty())
                    continue;

                const StringView valPart(line.data() + eqPos + 1, line.size() - eqPos - 1);
                if (!rawKey.contains('\\'))
                {
                    const StringView cleanKey = trimSlashesView(rawKey);
                    if (cleanKey.isEmpty())
                        continue;

                    if (currentSection.isEmpty())
                    {
                        values[cleanKey.toString()] = decodeVariant(valPart);
                    }
                    else
                    {
                        keyBuf.clear();
                        keyBuf.reserve(currentSection.size() + 1 + cleanKey.size());
                        keyBuf.append(currentSection);
                        keyBuf.append('/');
                        keyBuf.append(cleanKey);
                        values[keyBuf] = decodeVariant(valPart);
                    }
                }
                else
                {
                    const String keyPart = trimSlashes(unescapeIni(rawKey));
                    if (keyPart.isEmpty())
                        continue;
                    const String fullKey = currentSection.isEmpty() ? keyPart : (currentSection + "/" + keyPart);
                    values[fullKey] = decodeVariant(valPart);
                }
            }
        }

        static String stripQuotes(StringView raw)
        {
            const StringView s = raw.trimmed();
            if (s.size() >= 2 && s.first() == '"' && s.last() == '"')
                return unescapeIni(s.sliced(1, s.size() - 2));
            if (s.size() >= 2 && s.first() == '\'' && s.last() == '\'')
                return s.sliced(1, s.size() - 2).toString();
            return s.toString();
        }

        static String stripInlineComment(StringView line)
        {
            bool inSingle = false;
            bool inDouble = false;
            for (sizetype i = 0; i < line.size(); ++i)
            {
                const char c = line[i];
                if (c == '\\' && inDouble && i + 1 < line.size())
                {
                    ++i;
                    continue;
                }
                if (c == '"' && !inSingle)
                    inDouble = !inDouble;
                else if (c == '\'' && !inDouble)
                    inSingle = !inSingle;
                else if (!inSingle && !inDouble && c == '#')
                    return line.left(i).trimmed().toString();
            }
            return line.trimmed().toString();
        }

        static sizetype findTopLevelChar(StringView text, char target) noexcept
        {
            bool inSingle = false;
            bool inDouble = false;
            int bracketDepth = 0;
            for (sizetype i = 0; i < text.size(); ++i)
            {
                const char c = text[i];
                if (c == '\\' && inDouble && i + 1 < text.size())
                {
                    ++i;
                    continue;
                }
                if (c == '"' && !inSingle)
                    inDouble = !inDouble;
                else if (c == '\'' && !inDouble)
                    inSingle = !inSingle;
                else if (!inSingle && !inDouble)
                {
                    if (c == '[')
                        ++bracketDepth;
                    else if (c == ']' && bracketDepth > 0)
                        --bracketDepth;
                    else if (bracketDepth == 0 && c == target)
                        return i;
                }
            }
            return String::npos;
        }

        static Variant parseStructuredScalar(StringView raw)
        {
            const String text = raw.trimmed().toString();
            if (text.isEmpty() || text == "null" || text == "~" || text == "@Invalid()")
                return Variant();

            if (text.size() >= 2 &&
                ((text.first() == '"' && text.last() == '"') || (text.first() == '\'' && text.last() == '\'')))
            {
                return Variant(stripQuotes(text));
            }

            if (text.size() >= 2 && text.first() == '[' && text.last() == ']')
                return Variant(parseInlineStringList(text).join(", "));

            const String lower = text.toLower();
            if (lower == "true")
                return Variant(true);
            if (lower == "false")
                return Variant(false);

            bool okInt = false;
            const int64 iVal = text.toLongLong(&okInt);
            if (okInt)
                return Variant(iVal);

            bool okDouble = false;
            const double dVal = text.toDouble(&okDouble);
            if (okDouble)
                return Variant(dVal);

            return Variant(text);
        }

        static String formatStructuredKey(StringView key)
        {
            bool simple = !key.isEmpty();
            for (char c : key)
            {
                const unsigned char uc = static_cast<unsigned char>(c);
                if (!std::isalnum(uc) && c != '_' && c != '-')
                {
                    simple = false;
                    break;
                }
            }
            if (simple)
                return key.toString();
            return "\"" + escapeIni(key) + "\"";
        }

        static StringList parseInlineStringList(StringView text)
        {
            const String inner = text.mid(1, text.size() - 2).trimmed();
            StringList list;
            if (!inner.isEmpty())
            {
                sizetype start = 0;
                while (start <= inner.size())
                {
                    const StringView rem(inner.data() + start, inner.size() - start);
                    const sizetype comma = findTopLevelChar(rem, ',');
                    const StringView itemView = (comma == String::npos) ? rem : rem.left(comma);
                    const String item = stripQuotes(itemView);
                    if (!item.isEmpty())
                        list.append(item);
                    if (comma == String::npos)
                        break;
                    start += comma + 1;
                }
            }
            return list;
        }

        static String formatTomlList(const StringList& items)
        {
            String out = "[";
            for (sizetype i = 0; i < items.size(); ++i)
            {
                if (i > 0)
                    out.append(", ");
                out.append('"');
                out.append(escapeIni(items[i]));
                out.append('"');
            }
            out.append(']');
            return out;
        }

        static String formatTomlValue(const Variant& value)
        {
            if (value.isBool())
                return value.toBool() ? "true" : "false";
            if (value.isInt() || value.isUInt() || value.isDouble())
                return value.toString();
            return "\"" + escapeIni(value.toString()) + "\"";
        }

        static String formatYamlValue(const Variant& value)
        {
            if (value.isNull())
                return "null";
            if (value.isBool())
                return value.toBool() ? "true" : "false";
            if (value.isInt() || value.isUInt() || value.isDouble())
                return value.toString();
            const String raw = value.toString();
            const String lower = raw.toLower();
            bool needsQuotes = raw.isEmpty() || lower == "true" || lower == "false" || lower == "null" ||
                               lower == "~" || raw.isNumber() || raw.contains(':') || raw.contains('#') ||
                               std::isspace(static_cast<unsigned char>(raw.first())) ||
                               std::isspace(static_cast<unsigned char>(raw.last()));
            if (needsQuotes)
                return "\"" + escapeIni(raw) + "\"";
            return raw;
        }

        static String
        serializeToml(const Map<String, List<Pair<String, Variant>>>& sections, const Map<String, StringList>& lists)
        {
            String out;
            bool firstSection = true;
            for (const auto& [sectionName, entries] : sections)
            {
                if (!firstSection)
                    out.append('\n');
                firstSection = false;

                if (!sectionName.isEmpty())
                {
                    String dotted = sectionName;
                    dotted.replace('/', '.');
                    out.append('[');
                    out.append(dotted);
                    out.append("]\n");
                }

                for (const auto& [entryKey, entryVal] : entries)
                {
                    const String fullKey = sectionName.isEmpty() ? entryKey : (sectionName + "/" + entryKey);
                    out.append(formatStructuredKey(entryKey));
                    out.append(" = ");
                    if (lists.contains(fullKey))
                        out.append(formatTomlList(lists.value(fullKey)));
                    else
                        out.append(formatTomlValue(entryVal));
                    out.append('\n');
                }
            }
            return out;
        }

        static String
        serializeYaml(const Map<String, List<Pair<String, Variant>>>& sections, const Map<String, StringList>& lists)
        {
            String out;
            bool firstSection = true;
            for (const auto& [sectionName, entries] : sections)
            {
                if (!firstSection)
                    out.append('\n');
                firstSection = false;

                String indent;
                if (!sectionName.isEmpty())
                {
                    const StringList parts = sectionName.split('/');
                    for (sizetype i = 0; i < parts.size(); ++i)
                    {
                        out.append(indent);
                        out.append(formatStructuredKey(parts[i]));
                        out.append(":\n");
                        indent.append("  ");
                    }
                }

                for (const auto& [entryKey, entryVal] : entries)
                {
                    const String fullKey = sectionName.isEmpty() ? entryKey : (sectionName + "/" + entryKey);
                    if (lists.contains(fullKey))
                    {
                        out.append(indent);
                        out.append(formatStructuredKey(entryKey));
                        out.append(":\n");
                        for (const auto& item : lists.value(fullKey))
                        {
                            out.append(indent);
                            out.append("  - ");
                            out.append(formatYamlValue(Variant(item)));
                            out.append('\n');
                        }
                    }
                    else
                    {
                        out.append(indent);
                        out.append(formatStructuredKey(entryKey));
                        out.append(": ");
                        out.append(formatYamlValue(entryVal));
                        out.append('\n');
                    }
                }
            }
            return out;
        }

        void loadToml(const StringList& lines)
        {
            String currentSection;
            for (const auto& rawLine : lines)
            {
                const String line = stripInlineComment(rawLine);
                if (line.isEmpty())
                    continue;

                if (line.startsWith('[') && line.endsWith(']') && !line.startsWith("[["))
                {
                    String sec = line.mid(1, line.size() - 2).trimmed();
                    sec.replace('.', '/');
                    currentSection = trimSlashes(sec);
                    continue;
                }

                const sizetype eqPos = findTopLevelChar(line, '=');
                if (eqPos == String::npos || eqPos == 0)
                    continue;

                const String keyPart = trimSlashes(stripQuotes(line.left(eqPos)));
                if (keyPart.isEmpty())
                    continue;

                const StringView valPart(line.data() + eqPos + 1, line.size() - eqPos - 1);
                const String fullKey = currentSection.isEmpty() ? keyPart : (currentSection + "/" + keyPart);
                const String trimmedVal = valPart.trimmed().toString();
                if (trimmedVal.size() >= 2 && trimmedVal.first() == '[' && trimmedVal.last() == ']')
                {
                    const StringList parsedList = parseInlineStringList(trimmedVal);
                    listValues[fullKey] = parsedList;
                    values[fullKey] = Variant(parsedList.join(", "));
                }
                else
                {
                    values[fullKey] = parseStructuredScalar(valPart);
                }
            }
        }

        void loadYaml(const StringList& lines)
        {
            List<Pair<int, String>> indentStack;
            String activeListKey;
            StringList activeListItems;

            auto flushList = [&]()
            {
                if (!activeListKey.isEmpty())
                {
                    listValues[activeListKey] = activeListItems;
                    values[activeListKey] = Variant(activeListItems.join(", "));
                    activeListKey.clear();
                    activeListItems.clear();
                }
            };

            for (const auto& rawLine : lines)
            {
                int indent = 0;
                while (indent < static_cast<int>(rawLine.size()) && (rawLine[indent] == ' ' || rawLine[indent] == '\t'))
                {
                    ++indent;
                }

                const String line = stripInlineComment(rawLine);
                if (line.isEmpty() || line == "---" || line == "...")
                    continue;

                if (line.startsWith("- ") || line == "-")
                {
                    if (!activeListKey.isEmpty())
                    {
                        const String itemRaw = (line.size() > 2) ? line.mid(2).trimmed() : String();
                        activeListItems.append(stripQuotes(itemRaw));
                    }
                    continue;
                }

                flushList();

                while (!indentStack.isEmpty() && indent <= indentStack.back().first)
                    indentStack.pop_back();

                const sizetype colonPos = findTopLevelChar(line, ':');
                if (colonPos == String::npos || colonPos == 0)
                    continue;

                const String keyPart = trimSlashes(stripQuotes(line.left(colonPos)));
                if (keyPart.isEmpty())
                    continue;

                const String valPart = line.mid(colonPos + 1).trimmed();

                String prefix;
                for (const auto& item : indentStack)
                {
                    prefix.append(item.second);
                    prefix.append('/');
                }
                const String fullKey = prefix + keyPart;

                if (valPart.isEmpty())
                {
                    indentStack.emplace_back(indent, keyPart);
                    activeListKey = fullKey;
                }
                else
                {
                    values[fullKey] = parseStructuredScalar(valPart);
                }
            }
            flushList();
        }

        Format activeFormat = IniFormat;
        Scope activeScope = UserScope;
        String storagePath;
        StringList groupStack;
        Map<String, Variant> values;
        Map<String, StringList> listValues;
        bool dirty = false;
        Status currentStatus = NoError;
    };

    inline bool LoggingCategory::loadFilterRules(const Settings& settings, StringView group, bool replaceExisting)
    {
        if (settings.status() != Settings::NoError)
            return false;

        String cleanGroup = group.trimmed().toString();
        while (cleanGroup.startsWith('/'))
            cleanGroup = cleanGroup.mid(1);
        while (cleanGroup.endsWith('/'))
            cleanGroup.chop(1);

        const String prefix = cleanGroup.isEmpty() ? String() : (cleanGroup + "/");
        String serializedRules;

        for (const auto& fullKey : settings.allKeys())
        {
            if (!prefix.isEmpty() && !fullKey.startsWith(prefix))
                continue;

            const String subKey = prefix.isEmpty() ? fullKey : fullKey.mid(prefix.size());
            if (subKey.isEmpty() || subKey.contains('/'))
                continue;

            const String valStr = settings.value(fullKey).toString().trimmed();
            if (valStr.isEmpty())
                continue;

            serializedRules.append(subKey);
            serializedRules.append('=');
            serializedRules.append(valStr);
            serializedRules.append('\n');
        }

        if (replaceExisting)
            setFilterRules(serializedRules);
        else
            addFilterRules(serializedRules);
        return true;
    }
} // namespace Kite
