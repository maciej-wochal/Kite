// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "Application.h"
#include "Containers.h"
#include "Dir.h"
#include "FileInfo.h"
#include "String.h"
#include "Thread.h"

#include <cstdlib>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <cwchar>
#include <knownfolders.h>
#include <objbase.h>
#include <shlobj.h>
#include <windows.h>
#ifdef _MSC_VER
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "advapi32.lib")
#endif
#else
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace Kite
{
    class StandardPaths
    {
    public:
        enum StandardLocation
        {
            DesktopLocation = 0,
            DocumentsLocation,
            FontsLocation,
            ApplicationsLocation,
            MusicLocation,
            MoviesLocation,
            PicturesLocation,
            TempLocation,
            HomeLocation,
            AppLocalDataLocation,
            DataLocation = AppLocalDataLocation,
            CacheLocation,
            GenericDataLocation,
            RuntimeLocation,
            ConfigLocation,
            DownloadLocation,
            GenericCacheLocation,
            GenericConfigLocation,
            AppDataLocation,
            AppConfigLocation,
            PublicShareLocation,
            TemplatesLocation,
            StateLocation
        };

        enum LocateOption
        {
            LocateFile = 0x0,
            LocateDirectory = 0x1
        };

        using LocateOptions = unsigned int;

        static void setTestModeEnabled(bool testMode) noexcept
        {
            testModeFlag().store(testMode);
        }

        static bool isTestModeEnabled() noexcept
        {
            return testModeFlag().load();
        }

        static String displayName(StandardLocation type)
        {
            switch (type)
            {
                case DesktopLocation: return "Desktop";
                case DocumentsLocation: return "Documents";
                case FontsLocation: return "Fonts";
                case ApplicationsLocation: return "Applications";
                case MusicLocation: return "Music";
                case MoviesLocation: return "Movies";
                case PicturesLocation: return "Pictures";
                case TempLocation: return "Temporary";
                case HomeLocation: return "Home";
                case AppLocalDataLocation: return "AppLocalData";
                case CacheLocation: return "Cache";
                case GenericDataLocation: return "GenericData";
                case RuntimeLocation: return "Runtime";
                case ConfigLocation: return "Config";
                case DownloadLocation: return "Download";
                case GenericCacheLocation: return "GenericCache";
                case GenericConfigLocation: return "GenericConfig";
                case AppDataLocation: return "AppData";
                case AppConfigLocation: return "AppConfig";
                case PublicShareLocation: return "PublicShare";
                case TemplatesLocation: return "Templates";
                case StateLocation: return "State";
            }
            return {};
        }

        static String writableLocation(StandardLocation type)
        {
            const bool testMode = isTestModeEnabled();

#ifdef _WIN32
            return writableLocationWindows(type, testMode);
#elif defined(__APPLE__)
            return writableLocationMacOS(type, testMode);
#else
            return writableLocationLinux(type, testMode);
#endif
        }

        static StringList standardLocations(StandardLocation type)
        {
            StringList locations;
            const String primary = writableLocation(type);
            if (!primary.isEmpty())
                locations.append(primary);

#ifdef _WIN32
            appendWindowsSystemLocations(type, locations);
#elif defined(__APPLE__)
            appendMacOSSystemLocations(type, locations);
#else
            appendLinuxSystemLocations(type, locations);
#endif
            return locations;
        }

        static String locate(StandardLocation type, StringView fileName, LocateOptions options = LocateFile)
        {
            if (fileName.isEmpty())
                return {};

            const StringList dirs = standardLocations(type);
            for (const auto& dir : dirs)
            {
                const String candidate = Dir::cleanPath(dir + "/" + fileName.toString());
                if (matchesLocateOption(candidate, options))
                    return candidate;
            }
            return {};
        }

        static StringList locateAll(StandardLocation type, StringView fileName, LocateOptions options = LocateFile)
        {
            StringList matches;
            if (fileName.isEmpty())
                return matches;

            const StringList dirs = standardLocations(type);
            for (const auto& dir : dirs)
            {
                const String candidate = Dir::cleanPath(dir + "/" + fileName.toString());
                if (matchesLocateOption(candidate, options) && !matches.contains(candidate))
                    matches.append(candidate);
            }
            return matches;
        }

        static String findExecutable(StringView executableName, const StringList& paths = {})
        {
            if (executableName.isEmpty())
                return {};

            const String rawName = executableName.toString();
            if (rawName.contains('/') || rawName.contains('\\'))
            {
                const String resolved = checkExecutableCandidate(rawName);
                if (!resolved.isEmpty())
                    return resolved;
                return {};
            }

            StringList searchDirs = paths;
            if (searchDirs.isEmpty())
                searchDirs = environmentPathList();

            for (const auto& dir : searchDirs)
            {
                if (dir.isEmpty())
                    continue;
                const String base = Dir::cleanPath(dir + "/" + rawName);
                const String found = checkExecutableCandidate(base);
                if (!found.isEmpty())
                    return found;
            }
            return {};
        }

    private:
        static AtomicBool& testModeFlag() noexcept
        {
            static AtomicBool flag{false};
            return flag;
        }

        static String envVar(const char* name)
        {
            return Env::get(name);
        }

        static String appendOrgAndApp(StringView basePath)
        {
            String result = Dir::cleanPath(basePath);
            if (result.isEmpty())
                return {};

            const String org = sanitizePathSegment(Application::organizationName());
            const String app = sanitizePathSegment(Application::applicationName());

            if (!org.isEmpty())
                result += "/" + org;
            if (!app.isEmpty())
                result += "/" + app;

            return Dir::cleanPath(result);
        }

        static String appendAppOnly(StringView basePath)
        {
            String result = Dir::cleanPath(basePath);
            if (result.isEmpty())
                return {};

            const String app = sanitizePathSegment(Application::applicationName());
            if (!app.isEmpty())
                result += "/" + app;

            return Dir::cleanPath(result);
        }

        static String sanitizePathSegment(StringView segment)
        {
            if (segment.isEmpty())
                return {};

            String out;
            out.reserve(segment.size());
            for (unsigned char c : segment)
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

            if (out == "." || out == "..")
                return {};
            return out;
        }

        static bool matchesLocateOption(const String& candidate, LocateOptions options)
        {
            const FileInfo info(candidate);
            if (!info.exists())
                return false;

            if ((options & LocateDirectory) != 0)
                return info.isDir();

            return info.isFile();
        }

        static StringList environmentPathList()
        {
            StringList dirs;
            const String pathEnv = envVar("PATH");
            if (pathEnv.isEmpty())
                return dirs;

#ifdef _WIN32
            const char sep = ';';
#else
            const char sep = ':';
#endif
            const StringList rawParts = pathEnv.split(sep, String::SkipEmptyParts);
            for (const auto& part : rawParts)
            {
                String trimmed = part.trimmed();
                if (trimmed.size() >= 2 && trimmed.first() == '"' && trimmed.last() == '"')
                    trimmed = trimmed.mid(1, trimmed.size() - 2);
                if (!trimmed.isEmpty())
                    dirs.append(Dir::cleanPath(trimmed));
            }
            return dirs;
        }

        static String checkExecutableCandidate(const String& basePath)
        {
#ifdef _WIN32
            const FileInfo directInfo(basePath);
            if (directInfo.exists() && directInfo.isFile())
                return Dir::cleanPath(basePath);

            String pathExtEnv = envVar("PATHEXT");
            if (pathExtEnv.isEmpty())
                pathExtEnv = ".COM;.EXE;.BAT;.CMD";

            const StringList exts = pathExtEnv.split(';', String::SkipEmptyParts);
            for (const auto& ext : exts)
            {
                const String withExt = basePath + ext.trimmed();
                const FileInfo extInfo(withExt);
                if (extInfo.exists() && extInfo.isFile())
                    return Dir::cleanPath(withExt);
            }
            return {};
#else
            const FileInfo info(basePath);
            if (info.exists() && info.isFile() && ::access(basePath.c_str(), X_OK) == 0)
                return Dir::cleanPath(basePath);
            return {};
#endif
        }

#ifdef _WIN32
        static String fromWide(const wchar_t* wide)
        {
            if (!wide || *wide == L'\0')
                return {};
            const int len = static_cast<int>(std::wcslen(wide));
            const int needed = ::WideCharToMultiByte(CP_UTF8, 0, wide, len, nullptr, 0, nullptr, nullptr);
            if (needed <= 0)
                return {};
            String out;
            out.resize(static_cast<size_t>(needed));
            ::WideCharToMultiByte(CP_UTF8, 0, wide, len, out.data(), needed, nullptr, nullptr);
            return Dir::cleanPath(out);
        }

        static String queryKnownFolder(REFKNOWNFOLDERID folderId)
        {
            PWSTR rawPath = nullptr;
            const HRESULT hr = ::SHGetKnownFolderPath(
                folderId, KF_FLAG_CREATE | KF_FLAG_DONT_VERIFY, nullptr, &rawPath
            );
            if (FAILED(hr) || !rawPath)
            {
                if (rawPath)
                    ::CoTaskMemFree(rawPath);
                return {};
            }
            const String result = fromWide(rawPath);
            ::CoTaskMemFree(rawPath);
            return result;
        }

        static String resolveWindowsProfileDir()
        {
            String profile = queryKnownFolder(FOLDERID_Profile);
            if (!profile.isEmpty())
                return profile;

            profile = envVar("USERPROFILE");
            if (!profile.isEmpty())
                return Dir::cleanPath(profile);

            // Fallback for Windows system service accounts (LocalSystem / LocalService / NetworkService)
            const String userName = envVar("USERNAME").toUpper();
            if (userName == "LOCAL SERVICE")
                return "C:/Windows/ServiceProfiles/LocalService";
            if (userName == "NETWORK SERVICE")
                return "C:/Windows/ServiceProfiles/NetworkService";

            return "C:/Windows/System32/config/systemprofile";
        }

        static String resolveWindowsRoamingAppData()
        {
            String roaming = queryKnownFolder(FOLDERID_RoamingAppData);
            if (!roaming.isEmpty())
                return roaming;

            roaming = envVar("APPDATA");
            if (!roaming.isEmpty())
                return Dir::cleanPath(roaming);

            return resolveWindowsProfileDir() + "/AppData/Roaming";
        }

        static String resolveWindowsLocalAppData()
        {
            String local = queryKnownFolder(FOLDERID_LocalAppData);
            if (!local.isEmpty())
                return local;

            local = envVar("LOCALAPPDATA");
            if (!local.isEmpty())
                return Dir::cleanPath(local);

            return resolveWindowsProfileDir() + "/AppData/Local";
        }

        static String resolveWindowsProgramData()
        {
            String progData = queryKnownFolder(FOLDERID_ProgramData);
            if (!progData.isEmpty())
                return progData;

            progData = envVar("ProgramData");
            if (!progData.isEmpty())
                return Dir::cleanPath(progData);

            return "C:/ProgramData";
        }

        static String writableLocationWindows(StandardLocation type, bool testMode)
        {
            if (testMode)
            {
                const String testBase = Dir::cleanPath(Dir::tempPath() + "/qttest");
                switch (type)
                {
                    case HomeLocation: return testBase;
                    case TempLocation: return Dir::tempPath();
                    case GenericDataLocation: return testBase + "/GenericDataLocation";
                    case AppDataLocation: return appendOrgAndApp(testBase + "/AppDataLocation");
                    case AppLocalDataLocation: return appendOrgAndApp(testBase + "/AppLocalDataLocation");
                    case GenericCacheLocation: return testBase + "/GenericCacheLocation";
                    case CacheLocation: return appendOrgAndApp(testBase + "/CacheLocation");
                    case GenericConfigLocation:
                    case ConfigLocation: return testBase + "/ConfigLocation";
                    case AppConfigLocation: return appendOrgAndApp(testBase + "/AppConfigLocation");
                    case StateLocation: return appendOrgAndApp(testBase + "/StateLocation");
                    default: break;
                }
            }

            const String profile = resolveWindowsProfileDir();
            switch (type)
            {
                case DesktopLocation:
                {
                    const String p = queryKnownFolder(FOLDERID_Desktop);
                    return p.isEmpty() ? (profile + "/Desktop") : p;
                }
                case DocumentsLocation:
                {
                    const String p = queryKnownFolder(FOLDERID_Documents);
                    return p.isEmpty() ? (profile + "/Documents") : p;
                }
                case FontsLocation:
                {
                    const String p = queryKnownFolder(FOLDERID_Fonts);
                    return p.isEmpty() ? String("C:/Windows/Fonts") : p;
                }
                case ApplicationsLocation:
                {
                    const String p = queryKnownFolder(FOLDERID_Programs);
                    return p.isEmpty() ? (resolveWindowsRoamingAppData() + "/Microsoft/Windows/Start Menu/Programs")
                                       : p;
                }
                case MusicLocation:
                {
                    const String p = queryKnownFolder(FOLDERID_Music);
                    return p.isEmpty() ? (profile + "/Music") : p;
                }
                case MoviesLocation:
                {
                    const String p = queryKnownFolder(FOLDERID_Videos);
                    return p.isEmpty() ? (profile + "/Videos") : p;
                }
                case PicturesLocation:
                {
                    const String p = queryKnownFolder(FOLDERID_Pictures);
                    return p.isEmpty() ? (profile + "/Pictures") : p;
                }
                case TempLocation: return Dir::tempPath();
                case HomeLocation: return profile;
                case GenericDataLocation:
                case GenericConfigLocation:
                case ConfigLocation: return resolveWindowsLocalAppData();
                case AppDataLocation: return appendOrgAndApp(resolveWindowsRoamingAppData());
                case AppLocalDataLocation:
                case AppConfigLocation:
                case StateLocation: return appendOrgAndApp(resolveWindowsLocalAppData());
                case GenericCacheLocation: return resolveWindowsLocalAppData() + "/cache";
                case CacheLocation: return appendOrgAndApp(resolveWindowsLocalAppData()) + "/cache";
                case RuntimeLocation: return resolveWindowsLocalAppData();
                case DownloadLocation:
                {
                    const String p = queryKnownFolder(FOLDERID_Downloads);
                    return p.isEmpty() ? (profile + "/Downloads") : p;
                }
                case PublicShareLocation:
                {
                    const String p = queryKnownFolder(FOLDERID_Public);
                    return p.isEmpty() ? String("C:/Users/Public") : p;
                }
                case TemplatesLocation:
                {
                    const String p = queryKnownFolder(FOLDERID_Templates);
                    return p.isEmpty() ? (resolveWindowsRoamingAppData() + "/Microsoft/Windows/Templates") : p;
                }
            }
            return {};
        }

        static void appendWindowsSystemLocations(StandardLocation type, StringList& out)
        {
            const String progData = resolveWindowsProgramData();
            switch (type)
            {
                case GenericDataLocation:
                case GenericConfigLocation:
                case ConfigLocation:
                    if (!out.contains(progData))
                        out.append(progData);
                    break;
                case AppDataLocation:
                case AppLocalDataLocation:
                case AppConfigLocation:
                {
                    const String sharedApp = appendOrgAndApp(progData);
                    if (!sharedApp.isEmpty() && !out.contains(sharedApp))
                        out.append(sharedApp);
                    const String exeDir = CoreApplication::applicationDirPath();
                    if (!exeDir.isEmpty() && !out.contains(exeDir))
                        out.append(exeDir);
                    break;
                }
                default: break;
            }
        }
#elif defined(__APPLE__)
        static String resolveMacHome()
        {
            const String home = envVar("HOME");
            return home.isEmpty() ? Dir::homePath() : Dir::cleanPath(home);
        }

        static String writableLocationMacOS(StandardLocation type, bool testMode)
        {
            const String home = testMode ? Dir::cleanPath(Dir::tempPath() + "/qttest") : resolveMacHome();

            switch (type)
            {
                case DesktopLocation: return home + "/Desktop";
                case DocumentsLocation: return home + "/Documents";
                case FontsLocation: return home + "/Library/Fonts";
                case ApplicationsLocation: return "/Applications";
                case MusicLocation: return home + "/Music";
                case MoviesLocation: return home + "/Movies";
                case PicturesLocation: return home + "/Pictures";
                case TempLocation: return Dir::tempPath();
                case HomeLocation: return home;
                case GenericDataLocation: return home + "/Library/Application Support";
                case AppDataLocation:
                case AppLocalDataLocation: return appendOrgAndApp(home + "/Library/Application Support");
                case GenericCacheLocation: return home + "/Library/Caches";
                case CacheLocation: return appendOrgAndApp(home + "/Library/Caches");
                case GenericConfigLocation:
                case ConfigLocation: return home + "/Library/Preferences";
                case AppConfigLocation: return appendOrgAndApp(home + "/Library/Preferences");
                case RuntimeLocation: return home + "/Library/Application Support";
                case DownloadLocation: return home + "/Downloads";
                case PublicShareLocation: return home + "/Public";
                case TemplatesLocation: return home + "/Templates";
                case StateLocation: return appendOrgAndApp(home + "/Library/Application Support");
            }
            return {};
        }

        static void appendMacOSSystemLocations(StandardLocation type, StringList& out)
        {
            switch (type)
            {
                case GenericDataLocation: out.append("/Library/Application Support"); break;
                case AppDataLocation:
                case AppLocalDataLocation: out.append(appendOrgAndApp("/Library/Application Support")); break;
                case GenericCacheLocation: out.append("/Library/Caches"); break;
                case CacheLocation: out.append(appendOrgAndApp("/Library/Caches")); break;
                case GenericConfigLocation:
                case ConfigLocation: out.append("/Library/Preferences"); break;
                case AppConfigLocation: out.append(appendOrgAndApp("/Library/Preferences")); break;
                default: break;
            }
        }
#else
        static String resolveLinuxHome()
        {
            const String home = envVar("HOME");
            return home.isEmpty() ? Dir::homePath() : Dir::cleanPath(home);
        }

        static String resolveXdgUserDir(const char* keyName, const String& home, const String& fallback)
        {
            const String envVal = envVar(keyName);
            if (!envVal.isEmpty() && envVal.startsWith('/'))
                return Dir::cleanPath(envVal);

            const String configHome = resolveXdgDir("XDG_CONFIG_HOME", home + "/.config");
            const String userDirsPath = configHome + "/user-dirs.dirs";
            File userDirsFile(userDirsPath);
            if (userDirsFile.exists() && userDirsFile.open(File::ReadOnly))
            {
                const StringList lines = userDirsFile.readAllLines();
                userDirsFile.close();

                const String prefix = String(keyName) + "=";
                for (const auto& rawLine : lines)
                {
                    const String line = rawLine.trimmed();
                    if (line.isEmpty() || line.startsWith('#') || !line.startsWith(prefix))
                        continue;

                    String val = line.mid(prefix.size()).trimmed();
                    if (val.size() >= 2 && val.first() == '"' && val.last() == '"')
                        val = val.mid(1, val.size() - 2);

                    if (val.startsWith("$HOME/"))
                        val = home + val.mid(5);
                    else if (val == "$HOME")
                        val = home;
                    else if (val.startsWith("${HOME}/"))
                        val = home + val.mid(7);

                    if (val.startsWith('/'))
                        return Dir::cleanPath(val);
                }
            }

            return fallback;
        }

        static String resolveXdgDir(const char* envName, const String& fallback)
        {
            const String val = envVar(envName);
            if (!val.isEmpty() && val.startsWith('/'))
                return Dir::cleanPath(val);
            return fallback;
        }

        static String writableLocationLinux(StandardLocation type, bool testMode)
        {
            const String home = resolveLinuxHome();
            const String dataHome = testMode ? (home + "/.qttest/share")
                                             : resolveXdgDir("XDG_DATA_HOME", home + "/.local/share");
            const String cacheHome = testMode ? (home + "/.qttest/cache")
                                              : resolveXdgDir("XDG_CACHE_HOME", home + "/.cache");
            const String configHome = testMode ? (home + "/.qttest/config")
                                               : resolveXdgDir("XDG_CONFIG_HOME", home + "/.config");
            const String stateHome = testMode ? (home + "/.qttest/state")
                                              : resolveXdgDir("XDG_STATE_HOME", home + "/.local/state");

            switch (type)
            {
                case DesktopLocation:
                    return testMode ? (home + "/Desktop")
                                    : resolveXdgUserDir("XDG_DESKTOP_DIR", home, home + "/Desktop");
                case DocumentsLocation:
                    return testMode ? (home + "/Documents")
                                    : resolveXdgUserDir("XDG_DOCUMENTS_DIR", home, home + "/Documents");
                case FontsLocation: return dataHome + "/fonts";
                case ApplicationsLocation: return dataHome + "/applications";
                case MusicLocation:
                    return testMode ? (home + "/Music") : resolveXdgUserDir("XDG_MUSIC_DIR", home, home + "/Music");
                case MoviesLocation:
                    return testMode ? (home + "/Videos") : resolveXdgUserDir("XDG_VIDEOS_DIR", home, home + "/Videos");
                case PicturesLocation:
                    return testMode ? (home + "/Pictures")
                                    : resolveXdgUserDir("XDG_PICTURES_DIR", home, home + "/Pictures");
                case TempLocation: return Dir::tempPath();
                case HomeLocation: return home;
                case GenericDataLocation: return dataHome;
                case AppDataLocation:
                case AppLocalDataLocation: return appendOrgAndApp(dataHome);
                case GenericCacheLocation: return cacheHome;
                case CacheLocation: return appendOrgAndApp(cacheHome);
                case GenericConfigLocation:
                case ConfigLocation: return configHome;
                case AppConfigLocation: return appendOrgAndApp(configHome);
                case RuntimeLocation:
                {
                    const String xdgRuntime = envVar("XDG_RUNTIME_DIR");
                    if (!xdgRuntime.isEmpty())
                    {
                        const String cleanRuntime = Dir::cleanPath(xdgRuntime);

                        struct stat st
                        {
                        };

                        if (::stat(cleanRuntime.c_str(), &st) == 0 && S_ISDIR(st.st_mode) && st.st_uid == ::geteuid())
                            return cleanRuntime;
                    }

                    String userName = envVar("USER");
                    if (userName.isEmpty())
                        userName = envVar("LOGNAME");
                    if (userName.isEmpty())
                    {
                        if (const struct passwd* pw = ::getpwuid(::geteuid()); pw && pw->pw_name)
                            userName = String(pw->pw_name);
                    }
                    if (userName.isEmpty())
                        userName = String::number(static_cast<int64>(::geteuid()));

                    return Dir::cleanPath(Dir::tempPath() + "/runtime-" + userName);
                }
                case DownloadLocation:
                    return testMode ? (home + "/Downloads")
                                    : resolveXdgUserDir("XDG_DOWNLOAD_DIR", home, home + "/Downloads");
                case PublicShareLocation:
                    return testMode ? (home + "/Public")
                                    : resolveXdgUserDir("XDG_PUBLICSHARE_DIR", home, home + "/Public");
                case TemplatesLocation:
                    return testMode ? (home + "/Templates")
                                    : resolveXdgUserDir("XDG_TEMPLATES_DIR", home, home + "/Templates");
                case StateLocation: return appendOrgAndApp(stateHome);
            }
            return {};
        }

        static void appendLinuxSystemLocations(StandardLocation type, StringList& out)
        {
            switch (type)
            {
                case GenericDataLocation:
                case AppDataLocation:
                case AppLocalDataLocation:
                case FontsLocation:
                case ApplicationsLocation:
                {
                    if (type == FontsLocation)
                    {
                        const String legacyFonts = resolveLinuxHome() + "/.fonts";
                        if (!out.contains(legacyFonts))
                            out.append(legacyFonts);
                    }

                    String xdgDataDirs = envVar("XDG_DATA_DIRS");
                    if (xdgDataDirs.isEmpty())
                        xdgDataDirs = "/usr/local/share:/usr/share";
                    const StringList bases = xdgDataDirs.split(':', String::SkipEmptyParts);
                    for (const auto& base : bases)
                    {
                        String path = Dir::cleanPath(base);
                        if (type == AppDataLocation || type == AppLocalDataLocation)
                            path = appendOrgAndApp(path);
                        else if (type == FontsLocation)
                            path += "/fonts";
                        else if (type == ApplicationsLocation)
                            path += "/applications";

                        if (!path.isEmpty() && !out.contains(path))
                            out.append(path);
                    }
                    break;
                }
                case GenericConfigLocation:
                case ConfigLocation:
                case AppConfigLocation:
                {
                    String xdgConfigDirs = envVar("XDG_CONFIG_DIRS");
                    if (xdgConfigDirs.isEmpty())
                        xdgConfigDirs = "/etc/xdg";
                    const StringList bases = xdgConfigDirs.split(':', String::SkipEmptyParts);
                    for (const auto& base : bases)
                    {
                        String path = Dir::cleanPath(base);
                        if (type == AppConfigLocation)
                            path = appendOrgAndApp(path);
                        if (!path.isEmpty() && !out.contains(path))
                            out.append(path);
                    }
                    break;
                }
                default: break;
            }
        }
#endif
    };
} // namespace Kite
