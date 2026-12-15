#include <Kite/Core.h>

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            cCritical() << "Test failed at line" << __LINE__ << ":" << #condition;                                     \
            return __LINE__;                                                                                           \
        }                                                                                                              \
    } while (false)

int main()
{
    CoreApplication::setOrganizationName("KiteOrg");
    CoreApplication::setApplicationName("KiteApp");

    // 1. All display names 1:1 with Qt 6 and overview of all StandardLocation values
    CHECK(StandardPaths::displayName(StandardPaths::DesktopLocation) == "Desktop");
    CHECK(StandardPaths::displayName(StandardPaths::DocumentsLocation) == "Documents");
    CHECK(StandardPaths::displayName(StandardPaths::FontsLocation) == "Fonts");
    CHECK(StandardPaths::displayName(StandardPaths::ApplicationsLocation) == "Applications");
    CHECK(StandardPaths::displayName(StandardPaths::MusicLocation) == "Music");
    CHECK(StandardPaths::displayName(StandardPaths::MoviesLocation) == "Movies");
    CHECK(StandardPaths::displayName(StandardPaths::PicturesLocation) == "Pictures");
    CHECK(StandardPaths::displayName(StandardPaths::TempLocation) == "Temporary");
    CHECK(StandardPaths::displayName(StandardPaths::HomeLocation) == "Home");
    CHECK(StandardPaths::displayName(StandardPaths::AppDataLocation) == "AppData");
    CHECK(StandardPaths::displayName(StandardPaths::AppLocalDataLocation) == "AppLocalData");
    CHECK(StandardPaths::displayName(StandardPaths::DataLocation) == "AppLocalData");
    CHECK(StandardPaths::displayName(StandardPaths::CacheLocation) == "Cache");
    CHECK(StandardPaths::displayName(StandardPaths::GenericDataLocation) == "GenericData");
    CHECK(StandardPaths::displayName(StandardPaths::RuntimeLocation) == "Runtime");
    CHECK(StandardPaths::displayName(StandardPaths::ConfigLocation) == "Config");
    CHECK(StandardPaths::displayName(StandardPaths::DownloadLocation) == "Download");
    CHECK(StandardPaths::displayName(StandardPaths::GenericCacheLocation) == "GenericCache");
    CHECK(StandardPaths::displayName(StandardPaths::GenericConfigLocation) == "GenericConfig");
    CHECK(StandardPaths::displayName(StandardPaths::AppConfigLocation) == "AppConfig");
    CHECK(StandardPaths::displayName(StandardPaths::PublicShareLocation) == "PublicShare");
    CHECK(StandardPaths::displayName(StandardPaths::TemplatesLocation) == "Templates");
    CHECK(StandardPaths::displayName(StandardPaths::StateLocation) == "State");

    const StandardPaths::StandardLocation allLocations[] = {
        StandardPaths::DesktopLocation,       StandardPaths::DocumentsLocation,
        StandardPaths::FontsLocation,         StandardPaths::ApplicationsLocation,
        StandardPaths::MusicLocation,         StandardPaths::MoviesLocation,
        StandardPaths::PicturesLocation,      StandardPaths::TempLocation,
        StandardPaths::HomeLocation,          StandardPaths::AppLocalDataLocation,
        StandardPaths::CacheLocation,         StandardPaths::GenericDataLocation,
        StandardPaths::RuntimeLocation,       StandardPaths::ConfigLocation,
        StandardPaths::DownloadLocation,      StandardPaths::GenericCacheLocation,
        StandardPaths::GenericConfigLocation, StandardPaths::AppDataLocation,
        StandardPaths::AppConfigLocation,     StandardPaths::PublicShareLocation,
        StandardPaths::TemplatesLocation,     StandardPaths::StateLocation
    };
    for (StandardPaths::StandardLocation loc : allLocations)
    {
        CHECK(!StandardPaths::displayName(loc).isEmpty());
        const String w = StandardPaths::writableLocation(loc);
        const StringList all = StandardPaths::standardLocations(loc);
        if (!w.isEmpty())
            CHECK(!all.isEmpty());
    }

    // 2. Basic writable paths and standardLocations
    const String tempDir = StandardPaths::writableLocation(StandardPaths::TempLocation);
    CHECK(!tempDir.isEmpty());
    CHECK(tempDir == Dir::tempPath());

    const String appConfig = StandardPaths::writableLocation(StandardPaths::AppConfigLocation);
    CHECK(appConfig.endsWith("/KiteOrg/KiteApp"));

    const StringList configDirs = StandardPaths::standardLocations(StandardPaths::AppConfigLocation);
    CHECK(!configDirs.isEmpty());
    CHECK(configDirs.first() == appConfig);

    // 3. Test mode (setTestModeEnabled)
    CHECK(!StandardPaths::isTestModeEnabled());
    StandardPaths::setTestModeEnabled(true);
    CHECK(StandardPaths::isTestModeEnabled());
    for (StandardPaths::StandardLocation loc : allLocations)
    {
        (void)StandardPaths::writableLocation(loc);
        (void)StandardPaths::standardLocations(loc);
    }
    const String testAppData = StandardPaths::writableLocation(StandardPaths::AppDataLocation);
    CHECK(testAppData.contains("qttest"));
    CHECK(testAppData.endsWith("/KiteOrg/KiteApp"));
    StandardPaths::setTestModeEnabled(false);

    // 4. locate / locateAll and findExecutable
    const String sandboxPath = tempDir + "/KiteStandardPathsSandbox";
    Dir sandbox(sandboxPath);
    sandbox.removeRecursively();
    CHECK(sandbox.mkpath("sub"));

    const String dummyFile = sandboxPath + "/sample.cfg";
    CHECK(File::writeText(dummyFile, "ok"));

    const String foundFile = StandardPaths::locate(StandardPaths::TempLocation, "KiteStandardPathsSandbox/sample.cfg");
    CHECK(!foundFile.isEmpty());
    CHECK(FileInfo(foundFile).isFile());

    const StringList allFiles = StandardPaths::locateAll(
        StandardPaths::TempLocation, "KiteStandardPathsSandbox/sample.cfg"
    );
    CHECK(allFiles.size() == 1);
    CHECK(allFiles.first() == foundFile);

    const String foundDir = StandardPaths::locate(
        StandardPaths::TempLocation, "KiteStandardPathsSandbox/sub", StandardPaths::LocateDirectory
    );
    CHECK(!foundDir.isEmpty());
    CHECK(FileInfo(foundDir).isDir());

    CHECK(StandardPaths::locate(StandardPaths::TempLocation, "").isEmpty());
    CHECK(StandardPaths::locateAll(StandardPaths::TempLocation, "").isEmpty());
    CHECK(StandardPaths::locate(StandardPaths::TempLocation, "KiteStandardPathsSandbox/missing.txt").isEmpty());
    CHECK(StandardPaths::findExecutable("").isEmpty());

#ifdef _WIN32
    const String cmdFound = StandardPaths::findExecutable("cmd");
    CHECK(!cmdFound.isEmpty());
    CHECK(FileInfo(cmdFound).exists());
    CHECK(!StandardPaths::findExecutable(cmdFound).isEmpty());
    CHECK(!StandardPaths::findExecutable("cmd", {"C:/nonexistent_dir_xyz", FileInfo(cmdFound).absolutePath()}).isEmpty());
#else
    const String shFound = StandardPaths::findExecutable("sh");
    CHECK(!shFound.isEmpty());
    CHECK(FileInfo(shFound).exists());
    CHECK(!StandardPaths::findExecutable("/bin/sh").isEmpty());
    CHECK(!StandardPaths::findExecutable("sh", {"/nonexistent_dir_xyz", "/bin", "/usr/bin"}).isEmpty());
#endif
    CHECK(StandardPaths::findExecutable("definitely_non_existent_tool_12345").isEmpty());

    // Sanitization of special characters and ".." in organization and application names
    CoreApplication::setOrganizationName("Kite:Org/Test*");
    CoreApplication::setApplicationName("App?Name.");
    const String sanitizedPath = StandardPaths::writableLocation(StandardPaths::AppConfigLocation);
    CHECK(sanitizedPath.contains("Kite_Org_Test_"));
    CHECK(sanitizedPath.endsWith("/App_Name"));

    CoreApplication::setOrganizationName("..");
    CoreApplication::setApplicationName(".");
    const String dotSanitized = StandardPaths::writableLocation(StandardPaths::AppConfigLocation);
    CHECK(!dotSanitized.endsWith("/.."));

    CoreApplication::setOrganizationName("KiteOrg");
    CoreApplication::setApplicationName("KiteApp");

    // Non-existent path containing '/' and empty entry in search paths for findExecutable
    CHECK(StandardPaths::findExecutable("/nonexistent_dir_12345/missing_bin").isEmpty());
#ifndef _WIN32
    CHECK(!StandardPaths::findExecutable("sh", {"", "/bin", "/usr/bin"}).isEmpty());

    // XDG_* environment variables and user-dirs.dirs file ($HOME/, $HOME, ${HOME}/)
    const auto saveAndSetEnv = [](const char* key, const String& newVal) -> Kite::Pair<bool, String>
    {
        const bool had = Env::contains(key);
        const String old = Env::get(key);
        if (newVal.isEmpty())
            Env::unset(key);
        else
            Env::set(key, newVal);
        return {had, old};
    };
    const auto restoreEnv = [](const char* key, const Kite::Pair<bool, String>& prev)
    {
        if (prev.first)
            Env::set(key, prev.second);
        else
            Env::unset(key);
    };

    const String xdgCfgDir = sandboxPath + "/xdg_cfg";
    CHECK(sandbox.mkpath("xdg_cfg"));
    CHECK(File::writeText(
        xdgCfgDir + "/user-dirs.dirs",
        "# komentarz\n"
        "\n"
        "XDG_DESKTOP_DIR=\"$HOME/MyDesktop\"\n"
        "XDG_DOCUMENTS_DIR=\"$HOME\"\n"
        "XDG_MUSIC_DIR=\"${HOME}/MyMusic\"\n"
        "XDG_VIDEOS_DIR=\"/tmp/KiteCustomVideos\"\n"
    ));

    const auto prevCfgHome = saveAndSetEnv("XDG_CONFIG_HOME", xdgCfgDir);
    const auto prevDataHome = saveAndSetEnv("XDG_DATA_HOME", sandboxPath + "/xdg_data");
    const auto prevCacheHome = saveAndSetEnv("XDG_CACHE_HOME", sandboxPath + "/xdg_cache");
    const auto prevStateHome = saveAndSetEnv("XDG_STATE_HOME", sandboxPath + "/xdg_state");
    const auto prevPicsDir = saveAndSetEnv("XDG_PICTURES_DIR", "/tmp/KiteEnvPictures");
    const auto prevDataDirs = saveAndSetEnv("XDG_DATA_DIRS", "/tmp/kite_d1:/tmp/kite_d2");
    const auto prevCfgDirs = saveAndSetEnv("XDG_CONFIG_DIRS", "/tmp/kite_c1:/tmp/kite_c2");
    const auto prevRuntime = saveAndSetEnv("XDG_RUNTIME_DIR", "/nonexistent_kite_runtime_999");
    const auto prevUser = saveAndSetEnv("USER", "");
    const auto prevLogname = saveAndSetEnv("LOGNAME", "");

    const String homeDir = StandardPaths::writableLocation(StandardPaths::HomeLocation);
    CHECK(StandardPaths::writableLocation(StandardPaths::DesktopLocation) == homeDir + "/MyDesktop");
    CHECK(StandardPaths::writableLocation(StandardPaths::DocumentsLocation) == homeDir);
    CHECK(StandardPaths::writableLocation(StandardPaths::MusicLocation) == homeDir + "/MyMusic");
    CHECK(StandardPaths::writableLocation(StandardPaths::MoviesLocation) == "/tmp/KiteCustomVideos");
    CHECK(StandardPaths::writableLocation(StandardPaths::PicturesLocation) == "/tmp/KiteEnvPictures");
    CHECK(StandardPaths::writableLocation(StandardPaths::GenericDataLocation) == sandboxPath + "/xdg_data");
    CHECK(StandardPaths::writableLocation(StandardPaths::GenericCacheLocation) == sandboxPath + "/xdg_cache");
    CHECK(StandardPaths::writableLocation(StandardPaths::StateLocation) == sandboxPath + "/xdg_state/KiteOrg/KiteApp");
    CHECK(StandardPaths::writableLocation(StandardPaths::RuntimeLocation).contains("/runtime-"));

    const StringList customDataDirs = StandardPaths::standardLocations(StandardPaths::GenericDataLocation);
    CHECK(customDataDirs.contains("/tmp/kite_d1"));
    CHECK(customDataDirs.contains("/tmp/kite_d2"));

    const StringList customCfgDirs = StandardPaths::standardLocations(StandardPaths::ConfigLocation);
    CHECK(customCfgDirs.contains("/tmp/kite_c1"));
    CHECK(customCfgDirs.contains("/tmp/kite_c2"));

    restoreEnv("LOGNAME", prevLogname);
    restoreEnv("USER", prevUser);
    restoreEnv("XDG_RUNTIME_DIR", prevRuntime);
    restoreEnv("XDG_CONFIG_DIRS", prevCfgDirs);
    restoreEnv("XDG_DATA_DIRS", prevDataDirs);
    restoreEnv("XDG_PICTURES_DIR", prevPicsDir);
    restoreEnv("XDG_STATE_HOME", prevStateHome);
    restoreEnv("XDG_CACHE_HOME", prevCacheHome);
    restoreEnv("XDG_DATA_HOME", prevDataHome);
    restoreEnv("XDG_CONFIG_HOME", prevCfgHome);
#else
    CHECK(!StandardPaths::findExecutable("cmd", {"", FileInfo(cmdFound).absolutePath()}).isEmpty());

    const String winGenericData = StandardPaths::writableLocation(StandardPaths::GenericDataLocation);
    const String winAppData = StandardPaths::writableLocation(StandardPaths::AppDataLocation);
    const String winAppLocalData = StandardPaths::writableLocation(StandardPaths::AppLocalDataLocation);
    const String winAppConfig = StandardPaths::writableLocation(StandardPaths::AppConfigLocation);
    const String winState = StandardPaths::writableLocation(StandardPaths::StateLocation);
    const String winGenericCache = StandardPaths::writableLocation(StandardPaths::GenericCacheLocation);
    const String winCache = StandardPaths::writableLocation(StandardPaths::CacheLocation);

    CHECK(!winGenericData.isEmpty());
    CHECK(StandardPaths::writableLocation(StandardPaths::ConfigLocation) == winGenericData);
    CHECK(StandardPaths::writableLocation(StandardPaths::RuntimeLocation) == winGenericData);
    CHECK(winAppData.endsWith("/KiteOrg/KiteApp"));
    CHECK(winAppLocalData == winGenericData + "/KiteOrg/KiteApp");
    CHECK(winAppConfig == winGenericData + "/KiteOrg/KiteApp");
    CHECK(winState == winGenericData + "/KiteOrg/KiteApp");
    CHECK(winGenericCache == winGenericData + "/cache");
    CHECK(winCache == winGenericData + "/KiteOrg/KiteApp/cache");
#endif

    CHECK(sandbox.removeRecursively());
    return 0;
}
