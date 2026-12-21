#include <Kite/Core.h>

#include <filesystem>

using Kite::DirIterator;

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            cCritical() << "Test failed at line" << __LINE__ << ":" << #condition;                                     \
            return __LINE__;                                                                                           \
        }                                                                                                              \
    } while (false)

static int testFileInfoComprehensive()
{
    // 1. Empty FileInfo and constructors (const char*, String, StringView, std::filesystem::path)
    {
        FileInfo emptyFi;
        CHECK(emptyFi.filePath().isEmpty());
        CHECK(emptyFi.absoluteFilePath().isEmpty());
        CHECK(emptyFi.absolutePath().isEmpty());
        CHECK(emptyFi.fileName().isEmpty());
        CHECK(emptyFi.baseName().isEmpty());
        CHECK(emptyFi.completeBaseName().isEmpty());
        CHECK(emptyFi.suffix().isEmpty());
        CHECK(emptyFi.completeSuffix().isEmpty());
        CHECK(emptyFi.dirPath() == ".");
        CHECK(emptyFi.path() == ".");
        CHECK(!emptyFi.exists());
        CHECK(!emptyFi.isFile());
        CHECK(!emptyFi.isDir());
        CHECK(!emptyFi.isSymLink());
        CHECK(emptyFi.symLinkTarget().isEmpty());
        CHECK(!emptyFi.isReadable());
        CHECK(!emptyFi.isWritable());
        CHECK(!emptyFi.isExecutable());
        CHECK(!emptyFi.isHidden());
        CHECK(!emptyFi.isRoot());
        CHECK(emptyFi.size() == 0);
        CHECK(emptyFi.lastModifiedTimestampNs() == 0);
        CHECK(!emptyFi.lastModified().isValid());
        CHECK(!emptyFi.birthTime().isValid());
        CHECK(!emptyFi.lastRead().isValid());
        CHECK(!emptyFi.metadataChangeTime().isValid());

        const char* nullCPath = nullptr;
        FileInfo fromNull(nullCPath);
        CHECK(fromNull == emptyFi);

        FileInfo fromStdPath(std::filesystem::path("a/b.txt"));
        FileInfo fromStr(String("a/b.txt"));
        FileInfo fromView(StringView("a/b.txt"));
        CHECK(fromStdPath == fromStr);
        CHECK(fromStr == fromView);
        CHECK(fromStr != emptyFi);

        fromStdPath.setFile(std::filesystem::path("c/d.log"));
        CHECK(fromStdPath.fileName() == "d.log");
        fromStdPath.setFile(String("e/f.bin"));
        CHECK(fromStdPath.fileName() == "f.bin");
        fromStdPath.setFile(StringView("g/h.dat"));
        CHECK(fromStdPath.fileName() == "h.dat");
        CHECK(!fromStdPath.toStdPath().empty());
    }

    // 2. Name, extension, and path parsing (fileName, baseName, completeBaseName, suffix, completeSuffix, path, dir)
    {
        FileInfo archive("folder/sub/archive.tar.gz");
        CHECK(archive.filePath() == "folder/sub/archive.tar.gz");
        CHECK(archive.fileName() == "archive.tar.gz");
        CHECK(archive.baseName() == "archive");
        CHECK(archive.completeBaseName() == "archive.tar");
        CHECK(archive.suffix() == "gz");
        CHECK(archive.completeSuffix() == "tar.gz");
        CHECK(archive.dirPath() == "folder/sub");
        CHECK(archive.path() == "folder/sub");
        CHECK(archive.isRelative());
        CHECK(!archive.isAbsolute());

        FileInfo noExt("folder/README");
        CHECK(noExt.baseName() == "README");
        CHECK(noExt.completeBaseName() == "README");
        CHECK(noExt.suffix().isEmpty());
        CHECK(noExt.completeSuffix().isEmpty());

        FileInfo trailingDot("folder/weird.");
        CHECK(trailingDot.baseName() == "weird");
        CHECK(trailingDot.completeBaseName() == "weird");
        CHECK(trailingDot.suffix().isEmpty());
        CHECK(trailingDot.completeSuffix().isEmpty());

        FileInfo dotEntry(".");
        CHECK(dotEntry.baseName() == ".");
        CHECK(dotEntry.completeBaseName() == ".");
        CHECK(dotEntry.suffix().isEmpty());
        CHECK(dotEntry.completeSuffix().isEmpty());
        CHECK(!dotEntry.isHidden());

        FileInfo dotDotEntry("..");
        CHECK(dotDotEntry.baseName() == "..");
        CHECK(dotDotEntry.completeBaseName() == "..");
        CHECK(dotDotEntry.suffix().isEmpty());
        CHECK(dotDotEntry.completeSuffix().isEmpty());
        CHECK(!dotDotEntry.isHidden());

        CHECK(FileInfo("plik.txt").path() == ".");
        CHECK(FileInfo(Dir::rootPath()).isRoot());
        CHECK(!FileInfo(Dir::rootPath()).rootPath().isEmpty());
    }

    // 3. Real files, directories, permissions (isReadable, isWritable, isExecutable, isHidden), symlinks, timestamps, and refresh
    const String sandbox = Dir::tempPath() + "/KiteFileInfoComprehensive";
    Dir::removeRecursively(sandbox);
    CHECK(Dir::makePath(sandbox + "/sub"));

#ifdef _WIN32
    const String regularPath = sandbox + "/script.bat";
    CHECK(File::write(regularPath, "@echo off\r\necho ok"));
#else
    const String regularPath = sandbox + "/script.sh";
    CHECK(File::write(regularPath, "#!/bin/sh\necho ok\n"));
#endif
    {
        std::error_code ec;
        std::filesystem::permissions(
            regularPath.toStdStringView(),
            std::filesystem::perms::owner_read | std::filesystem::perms::owner_write |
                std::filesystem::perms::owner_exec | std::filesystem::perms::group_read |
                std::filesystem::perms::others_read,
            std::filesystem::perm_options::replace,
            ec
        );
        CHECK(!ec);
    }

    FileInfo fi(regularPath);
    fi.refresh();
    CHECK(fi.exists());
    CHECK(fi.isFile());
    CHECK(!fi.isDir());
    CHECK(!fi.isSymLink());
    CHECK(fi.symLinkTarget().isEmpty());
    CHECK(fi.isAbsolute());
    CHECK(!fi.isRelative());
    CHECK(fi.isReadable());
    CHECK(fi.isWritable());
    CHECK(fi.isExecutable());
    CHECK(!fi.isHidden());
    CHECK(!fi.isRoot());
    CHECK(fi.size() == 18);
    CHECK(fi.dir().absolutePath() == Dir(sandbox).absolutePath());
    CHECK(fi.absolutePath() == Dir(sandbox).absolutePath());
#ifdef _WIN32
    CHECK(fi.absoluteFilePath().endsWith("/script.bat"));
#else
    CHECK(fi.absoluteFilePath().endsWith("/script.sh"));
#endif
    CHECK(fi.lastModifiedTimestampNs() != 0);
    CHECK(fi.lastModified().isValid());
    (void)fi.birthTime();
    CHECK(fi.lastRead().isValid());
    CHECK(fi.metadataChangeTime().isValid());

    // Verify read-only file permissions (isWritable == false, isExecutable == false)
    {
        std::error_code ec;
        std::filesystem::permissions(
            regularPath.toStdStringView(),
            std::filesystem::perms::owner_read | std::filesystem::perms::group_read |
                std::filesystem::perms::others_read,
            std::filesystem::perm_options::replace,
            ec
        );
        CHECK(!ec);
    }
    fi.refresh();
    CHECK(fi.isReadable());
    CHECK(!fi.isWritable());
#ifdef _WIN32
    const String nonExecTxt = sandbox + "/non_exec_readme.txt";
    CHECK(File::write(nonExecTxt, "plain"));
    CHECK(!FileInfo(nonExecTxt).isExecutable());
#else
    CHECK(!fi.isExecutable());
#endif
    // Restore write permissions before directory cleanup
    {
        std::error_code ec;
        std::filesystem::permissions(
            regularPath.toStdStringView(),
            std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
            std::filesystem::perm_options::replace,
            ec
        );
        CHECK(!ec);
    }

    // Hidden file and directory
    const String hiddenPath = sandbox + "/.secret_cfg";
    CHECK(File::write(hiddenPath, "top_secret"));
    FileInfo hiddenFi(hiddenPath);
    CHECK(hiddenFi.exists());
    CHECK(hiddenFi.isHidden());

    FileInfo subDirFi(sandbox + "/sub");
    CHECK(subDirFi.exists());
    CHECK(subDirFi.isDir());
    CHECK(!subDirFi.isFile());

    // File symlink and directory symlink (symLinkTarget / isSymLink)
#ifdef _WIN32
    const String targetScriptName = "script.bat";
    const String fileLink = sandbox + "/script_link.bat";
#else
    const String targetScriptName = "script.sh";
    const String fileLink = sandbox + "/script_link.sh";
#endif
    if (File::createSymlink(targetScriptName, fileLink))
    {
        FileInfo linkFi(fileLink);
        CHECK(linkFi.isSymLink());
        CHECK(linkFi.symLinkTarget() == targetScriptName);
        CHECK(linkFi.exists());
        CHECK(linkFi.isFile());
    }

    const String dirLink = sandbox + "/sub_link";
    if (Dir::createSymlink("sub", dirLink))
    {
        FileInfo dirLinkFi(dirLink);
        CHECK(dirLinkFi.isSymLink());
        CHECK(dirLinkFi.symLinkTarget() == "sub");
        CHECK(dirLinkFi.isDir());
    }

    CHECK(Dir::removeRecursively(sandbox));
    CHECK(!Dir(sandbox).exists());
    return 0;
}
static int testDirFilteringSortingAndCleanup()
{
    const String base = Dir::tempPath() + "/KiteDirFilterSortSandbox";
    Dir::removeRecursively(base);
    CHECK(Dir::makePath(base));

    Dir d(base);
    CHECK(d.mkdir("zDir"));
    CHECK(d.mkdir("aDir"));
    CHECK(File::write(d.filePath("small.txt"), "1"));
    CHECK(File::write(d.filePath("Medium.BIN"), "12345"));
    CHECK(File::write(d.filePath("large.aaa"), "1234567890"));
    CHECK(File::write(d.filePath(".secret.txt"), "hidden"));

    // By default without hidden files: 2 directories + 3 files = 5
    CHECK(d.count() == 5);

    // With Dir::Hidden flag: 6 entries
    const StringList withHidden = d.entryList(Dir::AllEntries | Dir::Hidden, Dir::Name);
    CHECK(withHidden.size() == 6);
    CHECK(withHidden.contains(".secret.txt"));

    // Name pattern filtering (*.txt + Hidden)
    const StringList hiddenTxt = d.entryList(StringList{"*.txt"}, Dir::Files | Dir::Hidden, Dir::Name);
    CHECK(hiddenTxt == (StringList{".secret.txt", "small.txt"}));

    // Sorting files by size (Size)
    const StringList bySize = d.entryList(Dir::Files, Dir::Size);
    CHECK(bySize == (StringList{"small.txt", "Medium.BIN", "large.aaa"}));

    // Sorting by type / extension (Type | IgnoreCase)
    const StringList byType = d.entryList(Dir::Files, Dir::Type | Dir::IgnoreCase);
    CHECK(byType == (StringList{"large.aaa", "Medium.BIN", "small.txt"}));

    // Sorting with DirsFirst and DirsLast
    const auto infosDirsFirst = d.entryInfoList(Dir::AllEntries, Dir::Name | Dir::DirsFirst | Dir::IgnoreCase);
    CHECK(infosDirsFirst.size() == 5);
    CHECK(infosDirsFirst[0].fileName() == "aDir");
    CHECK(infosDirsFirst[1].fileName() == "zDir");

    const auto infosDirsLast = d.entryInfoList(Dir::AllEntries, Dir::Name | Dir::DirsLast | Dir::IgnoreCase);
    CHECK(infosDirsLast.size() == 5);
    CHECK(infosDirsLast[3].fileName() == "aDir");
    CHECK(infosDirsLast[4].fileName() == "zDir");

    // Sorting by modification time (Time)
    const auto infosByTime = d.entryInfoList(Dir::Files, Dir::Time);
    CHECK(infosByTime.size() == 3);

    // Verify filter(), sorting(), nameFilters() getters and Dir::entryList with wildcard pattern
    d.setFilter(Dir::Files);
    d.setSorting(Dir::Size | Dir::Reversed);
    d.setNameFilters({"*.txt", "*.aaa"});
    CHECK(d.filter() == Dir::Files);
    CHECK(d.sorting() == (Dir::Size | Dir::Reversed));
    CHECK(d.nameFilters().size() == 2);
    CHECK(d.entryList() == (StringList{"large.aaa", "small.txt"}));

    CHECK(Dir::entryList(base, StringList{"*.BIN"}, Dir::Files, Dir::Name) == (StringList{"Medium.BIN"}));

    // Attempt to remove a directory via remove() (must return false), rename and remove a file
    CHECK(!d.remove("aDir"));
    CHECK(d.rename("small.txt", "renamed.txt"));
    CHECK(d.remove("renamed.txt"));
    CHECK(!d.exists("renamed.txt"));

    CHECK(Dir::removeRecursively(base));
    CHECK(!Dir(base).exists());
    return 0;
}

static int testDirOperationsAndPaths();
static int testDirIterator();

int main()
{
    int rc = testFileInfoComprehensive();
    if (rc != 0)
        return rc;

    rc = testDirOperationsAndPaths();
    if (rc != 0)
        return rc;

    rc = testDirFilteringSortingAndCleanup();
    if (rc != 0)
        return rc;

    rc = testDirIterator();
    if (rc != 0)
        return rc;

    return 0;
}
static int testDirOperationsAndPaths()
{
    // 1. Dir constructors, setPath, separators, cleanPath, system paths, and diskSpace
    {
        Dir defDir;
        CHECK(defDir.path() == ".");
        CHECK(!defDir.toStdPath().empty());

        Dir fromNull(static_cast<const char*>(nullptr));
        CHECK(fromNull.path() == ".");
        Dir fromEmptyStr(String(""));
        CHECK(fromEmptyStr.path() == ".");
        Dir fromEmptyView(StringView(""));
        CHECK(fromEmptyView.path() == ".");

        Dir d1(String("foo/bar"));
        Dir d2(StringView("foo/bar"));
        Dir d3(std::filesystem::path("foo/bar"));
        CHECK(d1 == d2);
        CHECK(d2 == d3);

        d1.setPath(String("alpha/beta"));
        CHECK(d1.path() == "alpha/beta");
        d1.setPath(StringView("gamma/delta"));
        CHECK(d1.path() == "gamma/delta");
        d1.setPath("epsilon");
        CHECK(d1.path() == "epsilon");
        d1.setPath(std::filesystem::path("zeta"));
        CHECK(d1.path() == "zeta");

        CHECK(Dir::current().exists());
        CHECK(!Dir::currentPath().isEmpty());
        CHECK(Dir::temp().exists());
        CHECK(!Dir::tempPath().isEmpty());
        CHECK(Dir::home().exists());
        CHECK(!Dir::homePath().isEmpty());
        CHECK(Dir::root().isRoot());
        CHECK(!Dir::rootPath().isEmpty());

        CHECK(Dir::fromNativeSeparators("a\\b\\c.txt") == "a/b/c.txt");
#ifdef _WIN32
        CHECK(Dir::toNativeSeparators("a/b/c.txt") == "a\\b\\c.txt");
#else
        CHECK(Dir::toNativeSeparators("a/b/c.txt") == "a/b/c.txt");
#endif
        CHECK(Dir::cleanPath("").isEmpty());
        CHECK(Dir::cleanPath("a/b/../c/./d///") == "a/c/d");
        CHECK(Dir::cleanPath("a\\b\\..\\c\\.\\d") == "a/c/d");

        const auto dsOk = Dir::diskSpace(Dir::tempPath());
        CHECK(dsOk.valid);
        CHECK(dsOk.bytesTotal > 0);
        CHECK(dsOk.bytesFree >= 0);
        CHECK(dsOk.bytesAvailable >= 0);

        const auto dsBad = Dir::diskSpace("");
        CHECK(!dsBad.valid);
    }

    // 2. Directory creation (mkdir, mkpath, makePath), navigation (cd, cdUp), relativeFilePath, rename, remove, rmdir
    const String base = Dir::tempPath() + "/KiteDirOpsSandbox";
    Dir::removeRecursively(base);
    CHECK(!Dir(base).exists());
    CHECK(Dir(base).isEmpty());
    CHECK(!Dir(base).isReadable());

    CHECK(Dir::makePath(base + "/level1/level2/level3"));
    Dir d(base);
    CHECK(d.exists());
    CHECK(d.dirName() == "KiteDirOpsSandbox");
    CHECK(d.isReadable());
    CHECK(!d.isEmpty());
    CHECK(!d.isRoot());

    // mkpath(".") and mkpath with trailing slash
    CHECK(Dir(base + "/dot_dir/inner").mkpath("."));
    CHECK(Dir(base + "/dot_dir/inner").exists());
    CHECK(d.mkpath("trailing_slash/sub/"));
    CHECK(d.exists("trailing_slash/sub"));

    // mkdir for existing directory -> false, for new -> true
    CHECK(!d.mkdir("level1"));
    CHECK(d.mkdir("singleDir"));
    CHECK(d.exists("singleDir"));

    // cd / cdUp and refusal to enter a nonexistent directory
    Dir nav = d;
    CHECK(!nav.cd("non_existent_dir_xyz"));
    CHECK(nav.cd("level1/level2"));
    CHECK(nav.dirName() == "level2");
    CHECK(nav.cdUp());
    CHECK(nav.dirName() == "level1");
    CHECK(nav.cdUp());
    CHECK(nav.dirName() == "KiteDirOpsSandbox");

    // relativeFilePath for relative, absolute, and empty paths
    CHECK(d.relativeFilePath("").isEmpty());
    CHECK(d.relativeFilePath("level1/file.txt") == "level1/file.txt");
    CHECK(d.relativeFilePath(d.absoluteFilePath("level1/file.txt")) == "level1/file.txt");

    // rename, remove, rmdir (niepusty katalog -> false, pusty -> true)
    CHECK(File::write(d.filePath("old_name.txt"), "payload"));
    CHECK(d.exists("old_name.txt"));
    CHECK(d.rename("old_name.txt", "new_name.txt"));
    CHECK(!d.exists("old_name.txt"));
    CHECK(d.exists("new_name.txt"));
    CHECK(!d.rmdir("new_name.txt")); // plik to nie katalog
    CHECK(!d.remove("level1"));      // directories cannot be removed via remove()
    CHECK(!d.rmdir("level1"));       // niepusty katalog -> false
    CHECK(d.remove("new_name.txt"));
    CHECK(!d.exists("new_name.txt"));

    CHECK(d.rmdir("level1/level2/level3"));
    CHECK(d.rmdir("level1/level2"));
    CHECK(d.rmdir("level1"));
    CHECK(!d.exists("level1"));

    // Protection against NUL character in paths
    const String nulPath("bad\0path", 8);
    CHECK(!Dir(nulPath).exists());
    CHECK(Dir(nulPath).isEmpty());
    CHECK(!Dir(nulPath).isReadable());
    CHECK(!d.exists(nulPath));
    CHECK(!d.mkdir(nulPath));
    CHECK(!d.mkpath(nulPath));
    CHECK(!d.rmdir(nulPath));
    CHECK(!d.remove(nulPath));
    CHECK(!d.rename(nulPath, "x"));
    CHECK(!d.cd(nulPath));
    CHECK(!Dir::createSymlink(nulPath, "y"));
    CHECK(!Dir::removeRecursively(""));

    // Wildcard filtering in Dir::entryList (zero-allocation matchesWildcard, CaseInsensitive)
    {
        CHECK(File::write(d.filePath("Cam01_XZ1234A.JPG"), "jpg"));
        CHECK(File::write(d.filePath("cam02_xz9999b.jpg"), "jpg"));
        CHECK(File::write(d.filePath("notes.txt"), "txt"));

        const StringList jpgFiles = d.entryList(StringList{"*.jpg"}, Dir::Files, Dir::Name | Dir::IgnoreCase);
        CHECK(jpgFiles.size() == 2);
        CHECK(jpgFiles[0] == "Cam01_XZ1234A.JPG");
        CHECK(jpgFiles[1] == "cam02_xz9999b.jpg");

        const StringList specificPlate = d.entryList(StringList{"cam??_xz*a.jpg"}, Dir::Files);
        CHECK(specificPlate.size() == 1 && specificPlate[0] == "Cam01_XZ1234A.JPG");

        const StringList emptyPatternList = d.entryList(StringList{""}, Dir::Files);
        CHECK(emptyPatternList.size() == 3);
    }

    // 3. Tests for new methods: Dir (canonicalPath, makeAbsolute, setCurrent, rmpath)
    // and FileInfo (canonicalFilePath, canonicalPath, makeAbsolute, isSymbolicLink, readLink)
    {
        CHECK(d.mkpath("rm_chain/a/b/c"));
        CHECK(d.exists("rm_chain/a/b/c"));
        CHECK(d.rmpath("rm_chain/a/b/c"));
        CHECK(!d.exists("rm_chain"));
        CHECK(!d.rmpath("non_existent_rmpath"));

        const String origCwd = Dir::currentPath();
        CHECK(Dir::setCurrent(base));
        Dir relDir(".");
        CHECK(relDir.makeAbsolute());
        CHECK(relDir.canonicalPath() == d.canonicalPath());
        CHECK(!relDir.canonicalPath().isEmpty());
        CHECK(Dir("non_existent_dir_abc").canonicalPath().isEmpty());

        const String sampleFile = d.filePath("canon_sample.txt");
        CHECK(File::write(sampleFile, "abc"));
        FileInfo relFi("canon_sample.txt");
        CHECK(relFi.isRelative());
        CHECK(relFi.makeAbsolute());
        CHECK(relFi.isAbsolute());
        CHECK(relFi.canonicalFilePath() == FileInfo(sampleFile).canonicalFilePath());
        CHECK(relFi.canonicalPath() == d.canonicalPath());

        const FileInfo missingFi(d.filePath("missing_canon.txt"));
        CHECK(missingFi.canonicalFilePath().isEmpty());
        CHECK(missingFi.canonicalPath() == d.canonicalPath());

        const String symLink = d.filePath("canon_link.txt");
        File::remove(symLink);
        if (File::createSymlink(sampleFile, symLink))
        {
            const FileInfo linkFi(symLink);
            CHECK(linkFi.isSymLink());
            CHECK(linkFi.isSymbolicLink());
            CHECK(linkFi.readLink() == linkFi.symLinkTarget());
            CHECK(!linkFi.readLink().isEmpty());
            File::remove(symLink);
        }

        CHECK(Dir::setCurrent(origCwd));
        CHECK(Dir::currentPath() == origCwd);
    }

    CHECK(Dir::removeRecursively(base));
    CHECK(!Dir(base).exists());
    return 0;
}

static int testDirIterator()
{
    // 1. Edge cases: empty path, nonexistent directory, NUL in path
    {
        DirIterator emptyIt("");
        CHECK(emptyIt.path().isEmpty());
        CHECK(!emptyIt.hasNext());
        CHECK(emptyIt.filePath().isEmpty());
        CHECK(emptyIt.fileName().isEmpty());
        CHECK(emptyIt.fileInfo().filePath().isEmpty());
        CHECK(emptyIt.next().isEmpty());

        DirIterator missingIt(Dir::tempPath() + "/KiteNonExistentDirIterator_xyz");
        CHECK(!missingIt.hasNext());
        CHECK(missingIt.next().isEmpty());

        const String nulPath("bad\0iter", 8);
        DirIterator nulIt(nulPath, DirIterator::Subdirectories);
        CHECK(!nulIt.hasNext());
        CHECK(nulIt.next().isEmpty());
    }

    const String base = Dir::tempPath() + "/KiteDirIteratorSandbox";
    Dir::removeRecursively(base);
    CHECK(Dir::makePath(base + "/subA/nested"));
    CHECK(Dir::makePath(base + "/subB"));
    CHECK(Dir::makePath(base + "/.hiddenDir"));

    CHECK(File::write(base + "/root.txt", "root"));
    CHECK(File::write(base + "/root.cpp", "int main() {}"));
    CHECK(File::write(base + "/.hidden_root.txt", "secret"));
    CHECK(File::write(base + "/subA/alpha.txt", "alpha"));
    CHECK(File::write(base + "/subA/nested/deep.txt", "deep"));
    CHECK(File::write(base + "/subA/nested/deep.log", "log"));
    CHECK(File::write(base + "/subB/beta.cpp", "void f() {}"));
    CHECK(File::write(base + "/.hiddenDir/inside_hidden.txt", "hidden"));

    // 2. Flat iteration (NoIteratorFlags) - without subdirectories or hidden entries
    {
        DirIterator it(base);
        CHECK(it.path() == Dir::fromNativeSeparators(base));
        CHECK(it.filePath().isEmpty());
        CHECK(it.fileName().isEmpty());
        CHECK(it.fileInfo().filePath().isEmpty());

        StringList names;
        while (it.hasNext())
        {
            const String nextPath = it.next();
            CHECK(!nextPath.isEmpty());
            CHECK(nextPath == it.filePath());
            CHECK(it.fileInfo().filePath() == nextPath);
            CHECK(it.fileInfo().fileName() == it.fileName());
            names.append(it.fileName());
        }

        // Once exhausted, next() returns an empty String and resets the current entry
        CHECK(!it.hasNext());
        CHECK(it.next().isEmpty());
        CHECK(it.filePath().isEmpty());
        CHECK(it.fileName().isEmpty());

        CHECK(names.size() == 4);
        CHECK(names.contains("root.txt"));
        CHECK(names.contains("root.cpp"));
        CHECK(names.contains("subA"));
        CHECK(names.contains("subB"));
        CHECK(!names.contains(".hidden_root.txt"));
        CHECK(!names.contains(".hiddenDir"));
        CHECK(!names.contains("alpha.txt"));
    }

    // 3. Recursive iteration (Subdirectories) with name and type filters
    {
        DirIterator txtIt(base, StringList{"*.txt"}, Dir::Files, DirIterator::Subdirectories);
        StringList txtNames;
        while (txtIt.hasNext())
        {
            const String p = txtIt.next();
            CHECK(txtIt.fileInfo().isFile());
            CHECK(p.endsWith(".txt"));
            txtNames.append(txtIt.fileName());
        }
        CHECK(txtNames.size() == 3);
        CHECK(txtNames.contains("root.txt"));
        CHECK(txtNames.contains("alpha.txt"));
        CHECK(txtNames.contains("deep.txt"));
        CHECK(!txtNames.contains(".hidden_root.txt"));
        CHECK(!txtNames.contains("inside_hidden.txt"));

        // Directories only, recursively
        DirIterator dirOnlyIt(base, Dir::Dirs, DirIterator::Subdirectories);
        StringList dirNames;
        while (dirOnlyIt.hasNext())
        {
            dirOnlyIt.next();
            CHECK(dirOnlyIt.fileInfo().isDir());
            dirNames.append(dirOnlyIt.fileName());
        }
        CHECK(dirNames.size() == 3);
        CHECK(dirNames.contains("subA"));
        CHECK(dirNames.contains("nested"));
        CHECK(dirNames.contains("subB"));

        // Include hidden files and directories (Dir::Hidden)
        DirIterator hiddenIt(base, StringList{"*.txt"}, Dir::Files | Dir::Hidden, DirIterator::Subdirectories);
        StringList allTxtNames;
        while (hiddenIt.hasNext())
        {
            hiddenIt.next();
            allTxtNames.append(hiddenIt.fileName());
        }
        CHECK(allTxtNames.size() == 5);
        CHECK(allTxtNames.contains(".hidden_root.txt"));
        CHECK(allTxtNames.contains("inside_hidden.txt"));
    }

    // 4. Constructor accepting a Kite::Dir object inheriting its filters
    {
        Dir configuredDir(base);
        configuredDir.setFilter(Dir::Files);
        configuredDir.setNameFilters({"*.cpp"});

        DirIterator fromDirIt(configuredDir, DirIterator::Subdirectories);
        StringList cppFiles;
        while (fromDirIt.hasNext())
        {
            fromDirIt.next();
            cppFiles.append(fromDirIt.fileName());
        }
        CHECK(cppFiles.size() == 2);
        CHECK(cppFiles.contains("root.cpp"));
        CHECK(cppFiles.contains("beta.cpp"));
    }

    // 5. Directory symlinks: without FollowSymlinks vs FollowSymlinks + cycle protection
    {
        const String symTargetDir = base + "/external_target";
        CHECK(Dir::makePath(symTargetDir));
        CHECK(File::write(symTargetDir + "/linked_file.txt", "via_symlink"));

        const String linkInSubB = base + "/subB/link_to_ext";
        const String cycleLink = base + "/subA/nested/cycle_to_base";
        if (Dir::createSymlink(symTargetDir, linkInSubB) && Dir::createSymlink(base, cycleLink))
        {
            // Without FollowSymlinks, does not enter link_to_ext or follow the cycle
            DirIterator noFollowIt(base + "/subB", StringList{"*.txt"}, Dir::Files, DirIterator::Subdirectories);
            StringList noFollowFiles;
            while (noFollowIt.hasNext())
            {
                noFollowIt.next();
                noFollowFiles.append(noFollowIt.fileName());
            }
            CHECK(!noFollowFiles.contains("linked_file.txt"));

            // With FollowSymlinks, visits link_to_ext and safely breaks the cycle_to_base loop
            DirIterator followIt(
                base,
                StringList{"*.txt"},
                Dir::Files,
                DirIterator::Subdirectories | DirIterator::FollowSymlinks
            );
            StringList followFiles;
            int guardCounter = 0;
            while (followIt.hasNext())
            {
                followIt.next();
                followFiles.append(followIt.fileName());
                ++guardCounter;
                CHECK(guardCounter < 100);
            }
            CHECK(followFiles.contains("linked_file.txt"));
            CHECK(followFiles.contains("deep.txt"));
        }
    }

    // New Dir convenience helpers: operator/, files(), subDirs(), dirExists(), DirIterator range-for, and entries() / walk()
    {
        const String extRoot = base + "/modern_api";
        CHECK(Dir::makePath(extRoot + "/sub1"));
        CHECK(Dir::makePath(extRoot + "/sub2"));
        CHECK(Dir::dirExists(extRoot));

        const Dir rootDir(extRoot);
        CHECK(File::writeText(rootDir / "a.log", "hello"));
        CHECK(File::writeText(rootDir / "b.txt", "world!"));
        CHECK(File::writeText(Dir(rootDir / "sub1") / "nested.log", "deep"));

        CHECK(rootDir.files({"*.log"}) == (StringList{"a.log"}));
        CHECK(rootDir.subDirs({}, Dir::Name) == (StringList{"sub1", "sub2"}));

        int iterRangeCount = 0;
        for (const FileInfo& info : DirIterator(extRoot, {"*.log"}, Dir::Files, DirIterator::Subdirectories))
        {
            CHECK(info.suffix() == "log");
            ++iterRangeCount;
        }
        CHECK(iterRangeCount == 2);

        using Kite::Item;
        const auto walkedLogs = rootDir.walk({"*.log"}, Dir::Files)
            .where(Item.isFile() && Item.suffix() == "log")
            .toList();
        CHECK(walkedLogs.size() == 2);

        // Deklaratywne copyTo() oraz removeAll() z filtrowaniem i CancelToken
        const String copyDst = base + "/copied_logs";
        const auto copyRes = rootDir.walk()
            .where(Item.isFile() && Item.suffix() == "log")
            .copyTo(copyDst);
        CHECK(copyRes.ok);
        CHECK(copyRes.count == 2);
        CHECK(copyRes.totalBytes == 9);
        CHECK(File::exists(copyDst + "/a.log"));
        CHECK(File::exists(copyDst + "/sub1/nested.log"));
        CHECK(!File::exists(copyDst + "/b.txt"));

        // Overwrite{false} skips existing files
        CHECK(File::writeText(copyDst + "/a.log", "modified"));
        const auto skipCopyRes = rootDir.walk()
            .where(Item.isFile() && Item.suffix() == "log")
            .copyTo(copyDst, Kite::Overwrite{false});
        CHECK(skipCopyRes.ok);
        CHECK(skipCopyRes.count == 0);
        CHECK(File::readText(copyDst + "/a.log") == "modified");

        // Cancellation via expired CancelToken(0ms)
        const auto canceledCopy = rootDir.walk()
            .where(Item.isFile())
            .copyTo(base + "/canceled_copy", Kite::CancelToken(std::chrono::milliseconds(0)));
        CHECK(!canceledCopy.ok);
        CHECK(canceledCopy.canceled);

        // Selektywne usuwanie przez removeAll()
        const auto cleanRes = Dir(copyDst).walk()
            .where(Item.isFile() && Item.name() == "nested.log")
            .removeAll();
        CHECK(cleanRes.ok);
        CHECK(cleanRes.count == 1);
        CHECK(cleanRes.totalBytes == 4);
        CHECK(!File::exists(copyDst + "/sub1/nested.log"));
        CHECK(File::exists(copyDst + "/a.log"));
    }

    CHECK(Dir::removeRecursively(base));
    CHECK(!Dir::dirExists(base));

    // Static Qt-parity helpers: separator, listSeparator, isRelativePath, isAbsolutePath, match
#ifdef _WIN32
    CHECK(Dir::separator() == '\\');
    CHECK(Dir::listSeparator() == ';');
    CHECK(Dir::isAbsolutePath("C:/Windows/System32"));
#else
    CHECK(Dir::separator() == '/');
    CHECK(Dir::listSeparator() == ':');
    CHECK(Dir::isAbsolutePath("/usr/local/bin"));
#endif
    CHECK(Dir::isRelativePath("relative/sub/file.txt"));
    CHECK(!Dir::isAbsolutePath("relative/sub/file.txt"));
    CHECK(Dir::match("*.cpp", "MainWindow.CPP"));
    CHECK(!Dir::match("*.cpp", "MainWindow.h"));
    CHECK(Dir::match(StringList{"*.h", "*.cpp"}, "WebServer.H"));

    return 0;
}
