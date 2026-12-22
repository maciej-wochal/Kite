#include <Kite/Core.h>

#include <limits>
#include <utility>

using namespace Kite;

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            cCritical() << "Test failed at line" << __LINE__ << ":" << #condition;                                     \
            return __LINE__;                                                                                           \
        }                                                                                                              \
    } while (false)

static int testConstructorsAndOpenModes()
{
    const String pathStr = "kite_file_ctor_modes.tmp";
    File::remove(pathStr);

    // 1. Default constructor and empty path / nullptr errors
    File defaultFile;
    CHECK(!defaultFile.isOpen());
    CHECK(defaultFile.fileName().isEmpty());
    CHECK(!defaultFile.open(File::ReadOnly));
    CHECK(defaultFile.errorString() == "File path is empty");

    File nullCstrFile(static_cast<const char*>(nullptr));
    CHECK(!nullCstrFile.open(File::WriteOnly));
    CHECK(nullCstrFile.errorString() == "File path is empty");

    File nullCstrOpenFile(static_cast<const char*>(nullptr), File::WriteOnly);
    CHECK(!nullCstrOpenFile.isOpen());
    CHECK(nullCstrOpenFile.errorString() == "File path is empty");

    // 2. Rejecting NUL byte in path (StringView and open)
    {
        File nulFile(StringView("kite_file_ctor_modes.tmp\0evil", 29));
        CHECK(!nulFile.open(File::WriteOnly));
        CHECK(nulFile.errorString().contains("NUL"));

        File nulDirect(StringView("kite_file_ctor_modes.tmp\0evil", 29), File::ReadOnly);
        CHECK(!nulDirect.isOpen());
        CHECK(nulDirect.errorString().contains("NUL"));
    }

    // 3. Non-existent file in ReadOnly, invalid OpenMode, and missing parent directory
    {
        File missing(pathStr, File::ReadOnly);
        CHECK(!missing.isOpen());
        CHECK(missing.errorString().startsWith("Cannot open file:"));
        CHECK(!missing.open(static_cast<File::OpenMode>(-1)));

        File badDir("non_existent_dir_xyz_98765/file.tmp");
        CHECK(!badDir.open(File::WriteOnly));
        CHECK(!badDir.errorString().isEmpty());
        CHECK(!badDir.open(File::ReadWrite));
    }

    // 4. Constructors (const char*, String, StringView, toStdPath()) and WriteOnly (trunc) mode
    {
        File fCstr("kite_file_ctor_modes.tmp");
        CHECK(fCstr.fileName() == pathStr);
        CHECK(fCstr.open(File::WriteOnly));
        CHECK(fCstr.isOpen());
        CHECK(fCstr.errorString().isEmpty());
        CHECK(fCstr.write("Initial text"));
        CHECK(fCstr.flush());
        fCstr.close();
        CHECK(!fCstr.isOpen());
    }

    {
        File fView(pathStr.view(), File::WriteOnly);
        CHECK(fView.isOpen());
        CHECK(fView.write("Overwritten"));
        fView.close();
    }

    {
        File fFromStdPath(File(pathStr).toStdPath(), File::ReadOnly);
        CHECK(fFromStdPath.isOpen());
        CHECK(fFromStdPath.readAll() == "Overwritten");
        fFromStdPath.close();
    }

    // 5. ReadWrite mode (creates non-existent file and opens existing without truncating)
    const String rwPath = "kite_file_rw_mode.tmp";
    File::remove(rwPath);
    {
        File rwCreate(rwPath, File::ReadWrite);
        CHECK(rwCreate.isOpen());
        CHECK(rwCreate.write("ABCDEF"));
        CHECK(rwCreate.seek(2));
        CHECK(rwCreate.write("xy"));
        CHECK(rwCreate.seek(0));
        CHECK(rwCreate.readAll() == "ABxyEF");
        rwCreate.close();

        File rwExisting;
        CHECK(rwExisting.open("kite_file_rw_mode.tmp", File::ReadWrite));
        CHECK(rwExisting.read(2) == "AB");
        rwExisting.close();

        File rwView;
        CHECK(rwView.open(rwPath.view(), File::ReadOnly));
        CHECK(rwView.readAll() == "ABxyEF");
        rwView.close();

        File rwStd;
        CHECK(rwStd.open(File(rwPath).toStdPath(), File::ReadOnly));
        CHECK(rwStd.readAll() == "ABxyEF");
        rwStd.close();
    }

    // 6. Append mode
    {
        File appFile(rwPath, File::Append);
        CHECK(appFile.isOpen());
        CHECK(appFile.readAll().isEmpty());
        CHECK(appFile.write("_END"));
        appFile.close();

        CHECK(File::readText(rwPath) == "ABxyEF_END");
    }

    File::remove(pathStr);
    File::remove(rwPath);
    return 0;
}

static int testStreamReadWriteAndSeek()
{
    const String path = "kite_file_stream_io.tmp";
    File::remove(path);

    // Stream writing: write, writeLine, writeBytes, flush, pos, seek, buffer resize
    File f(path);
    CHECK(f.open(File::WriteOnly));
    CHECK(f.pos() == 0);
    CHECK(f.write("Line1\r\n"));
    CHECK(f.writeLine("Line2"));
    CHECK(f.write(""));
    CHECK(f.writeBytes(ByteArrayView{}));
    const ByteArray tailBytes{0x45, 0x4E, 0x44};
    CHECK(f.writeBytes(tailBytes.view()));
    CHECK(f.pos() == 16);
    CHECK(f.flush());
    f.close();

    // Operations on a closed file
    String outStr = "dirty";
    CHECK(!f.readAll(outStr));
    CHECK(outStr.isEmpty());
    CHECK(f.readAll().isEmpty());
    CHECK(f.read(5).isEmpty());
    CHECK(f.readLine().isEmpty());
    CHECK(f.readAllLines().isEmpty());
    CHECK(f.readBytes().isEmpty());
    CHECK(f.readBytes(4).isEmpty());
    CHECK(!f.write("no"));
    CHECK(!f.writeBytes(tailBytes.view()));
    CHECK(!f.writeBytes(ByteArrayView{}));
    CHECK(f.pos() == 0);
    CHECK(!f.seek(0));
    CHECK(f.atEnd());
    CHECK(!f.flush());

    // Partial read(maxSize), readLine (CRLF and LF), seek, pos, atEnd
    CHECK(f.open(File::ReadOnly));
    CHECK(!f.write("blocked"));
    CHECK(!f.writeBytes(ByteArrayView{}));
    CHECK(!f.atEnd());
    CHECK(f.read(0).isEmpty());
    CHECK(f.read(5) == "Line1");
    CHECK(f.pos() == 5);
    CHECK(f.readLine() == "\r"); // consumes trailing "\r\n" after "Line1"
    CHECK(f.readLine() == "Line2");
    CHECK(f.read(3) == "END");
    CHECK(f.atEnd());
    CHECK(f.readLine().isEmpty());
    CHECK(f.read(10).isEmpty());

    // Seek beyond streamoff::max() and seek(0) + readAllLines
    const uint64 tooFar = static_cast<uint64>(std::numeric_limits<long long>::max()) + 1ULL;
    CHECK(!f.seek(tooFar));
    CHECK(f.seek(0));
    CHECK(f.pos() == 0);
    const StringList lines = f.readAllLines();
    CHECK(lines.size() == 2);
    CHECK(lines[0] == "Line1\r");
    CHECK(lines[1] == "Line2");
    f.close();

    // Binary readBytes(maxSize), readAllBytes, and file resize verification
    CHECK(f.open(File::ReadOnly));
    CHECK(f.readBytes(0).isEmpty());
    ByteArray part = f.readBytes(7);
    CHECK(part.size() == 7);
    part.resize(5);
    CHECK(part == ByteArray({'L', 'i', 'n', 'e', '1'}));
    const ByteArray rest = f.readBytes(100);
    CHECK(rest.size() == 9);
    CHECK(f.seek(0));
    CHECK(f.readAllBytes().size() == 16);
    f.close();

    // Truncate file size by reopening WriteOnly and writing a smaller payload
    CHECK(f.open(File::WriteOnly));
    String resizedText = "1234567890";
    resizedText.resize(4);
    CHECK(f.write(resizedText));
    f.close();
    CHECK(f.size() == 4);
    CHECK(File::readText(path) == "1234");

    // Empty file
    const String emptyPath = "kite_file_empty_io.tmp";
    CHECK(File::writeText(emptyPath, ""));
    CHECK(File::exists(emptyPath));
    CHECK(File(emptyPath).size() == 0);
    {
        File emptyFile(emptyPath, File::ReadOnly);
        String s = "nonempty";
        CHECK(emptyFile.readAll(s));
        CHECK(s.isEmpty());
        CHECK(emptyFile.atEnd());
    }

    File::remove(path);
    File::remove(emptyPath);
    return 0;
}
static int testMoveAndInstanceOps()
{
    const String pathA = "kite_file_move_a.tmp";
    const String pathB = "kite_file_move_b.tmp";
    const String copyPath1 = "kite_file_copy_1.tmp";
    const String copyPath2 = "kite_file_copy_2.tmp";
    const String copyPath3 = "kite_file_copy_3.tmp";
    const String copyPath4 = "kite_file_copy_4.tmp";
    const String renPath1 = "kite_file_ren_1.tmp";
    const String renPath2 = "kite_file_ren_2.tmp";
    const String renPath3 = "kite_file_ren_3.tmp";
    const String renPath4 = "kite_file_ren_4.tmp";

    const StringList allTmp{pathA, pathB, copyPath1, copyPath2, copyPath3, copyPath4, renPath1, renPath2, renPath3, renPath4};
    for (const auto& p : allTmp)
        File::remove(p);

    CHECK(File::writeText(pathA, "PayloadA"));
    CHECK(File::writeText(pathB, "PayloadB"));

    // 1. Move constructor
    {
        File src(pathA, File::ReadOnly);
        CHECK(src.isOpen());

        File dst(std::move(src));
        CHECK(!src.isOpen());
        CHECK(dst.isOpen());
        CHECK(dst.fileName() == pathA);
        CHECK(dst.readAll() == "PayloadA");
        dst.close();
    }

    // 2. Move assignment operator (including closing previous handle and self-move)
    {
        File dst(pathA, File::ReadOnly);
        CHECK(dst.isOpen());

        File src(pathB, File::ReadOnly);
        CHECK(src.isOpen());

        dst = std::move(src);
        CHECK(!src.isOpen());
        CHECK(dst.isOpen());
        CHECK(dst.fileName() == pathB);
        CHECK(dst.readAll() == "PayloadB");

        File* alias = &dst;
        dst = std::move(*alias);
        CHECK(dst.isOpen());
        dst.close();
    }

    // 3. setFileName (closes open handle and supports const char*, String, StringView, toStdPath)
    {
        File f(pathA, File::ReadOnly);
        CHECK(f.isOpen());
        f.setFileName(pathB);
        CHECK(!f.isOpen());
        CHECK(f.fileName() == pathB);

        f.setFileName(pathA.view());
        CHECK(f.fileName() == pathA);

        f.setFileName("kite_file_move_b.tmp");
        CHECK(f.fileName() == pathB);

        f.setFileName(static_cast<const char*>(nullptr));
        CHECK(f.fileName().isEmpty());

        f.setFileName(File(pathA).toStdPath());
        CHECK(f.fileName() == pathA);
    }

    // 4. Timestamp metadata (lastModified, birthTime, lastRead, metadataChangeTime)
    {
        File metaFile(pathA);
        CHECK(metaFile.exists());
        CHECK(metaFile.lastModified().isValid());
        CHECK(metaFile.lastRead().isValid());
        CHECK(metaFile.metadataChangeTime().isValid());
        (void)metaFile.birthTime();
    }

    // 5. copy (all 4 overloads, overwrite = false and overwrite = true)
    {
        File src(pathA);
        CHECK(src.copy(copyPath1, false));
        CHECK(!src.copy(copyPath1, false));
        CHECK(src.copy(copyPath1, true));
        CHECK(File::readText(copyPath1) == "PayloadA");

        CHECK(src.copy(copyPath2.view(), false));
        CHECK(src.copy("kite_file_copy_3.tmp", false));
        CHECK(src.copy(File(copyPath4).toStdPath(), false));
        CHECK(File::exists(copyPath2));
        CHECK(File::exists(copyPath3));
        CHECK(File::exists(copyPath4));
    }

    // 6. rename (4 instance overloads + static) and remove
    {
        File r1(copyPath1, File::ReadOnly);
        CHECK(r1.isOpen());
        CHECK(r1.rename(renPath1));
        CHECK(!r1.isOpen());
        CHECK(r1.fileName() == renPath1);
        CHECK(!File::exists(copyPath1));
        CHECK(File::exists(renPath1));

        File r2(copyPath2);
        CHECK(r2.rename(renPath2.view()));
        CHECK(r2.fileName() == renPath2);

        File r3(copyPath3);
        CHECK(r3.rename("kite_file_ren_3.tmp"));
        CHECK(r3.fileName() == renPath3);

        File r4(copyPath4);
        CHECK(r4.rename(File(renPath4).toStdPath()));
        CHECK(r4.fileName() == renPath4);

        CHECK(!r4.rename(static_cast<const char*>(nullptr)));
        CHECK(File::rename(renPath1, copyPath1));
        CHECK(!File::rename("nie_istnieje_rename_src.tmp", renPath1));

        CHECK(File::remove(copyPath1));
        CHECK(!File::remove(copyPath1));
    }

    for (const auto& p : allTmp)
        File::remove(p);
    return 0;
}
static int testStaticHelpersSymlinksAndLineRange()
{
    const String helperPath = "kite_file_static_helpers.tmp";
    File::remove(helperPath);

    // 1. Static method errors for non-existent / empty paths
    bool ok = true;
    CHECK(File::readText("nie_istnieje_12345.txt", &ok).isEmpty() && !ok);
    CHECK(File::readText("nie_istnieje_12345.txt").isEmpty());

    ok = true;
    CHECK(File::readFile("nie_istnieje_12345.bin", &ok).isEmpty() && !ok);
    CHECK(File::readFile("nie_istnieje_12345.bin").isEmpty());

    ok = true;
    CHECK(File::readLines("nie_istnieje_12345.txt", &ok).isEmpty() && !ok);
    CHECK(File::readLines("nie_istnieje_12345.txt").isEmpty());

    CHECK(!File::writeText("", "x"));
    CHECK(!File::writeFile("", ByteArrayView("x", 1)));
    CHECK(!File::append("", "x"));
    CHECK(!File::append("", ByteArrayView("x", 1)));
    CHECK(!File::appendLine("", "x"));

    // 2. File::write and File::append overloads (StringView, String, const char*, ByteArrayView, ByteArray)
    CHECK(File::writeText(helperPath, "Start"));
    ok = false;
    CHECK(File::readText(helperPath, &ok) == "Start" && ok);

    const String strVal = "StringVal";
    CHECK(File::write(helperPath, strVal));
    CHECK(File::append(helperPath, String("-AppStr")));
    CHECK(File::append(helperPath, StringView("-AppSv")));
    CHECK(File::append(helperPath, "-AppCstr"));
    CHECK(File::readText(helperPath) == "StringVal-AppStr-AppSv-AppCstr");

    CHECK(File::write(helperPath, "CstrWrite"));
    CHECK(File::readText(helperPath) == "CstrWrite");

    CHECK(File::write(helperPath, StringView("SvWrite")));
    CHECK(File::readText(helperPath) == "SvWrite");

    const ByteArray binA{0x10, 0x20, 0x30};
    const ByteArray binB{0x40, 0x50};
    CHECK(File::writeFile(helperPath, binA.view()));
    ok = false;
    CHECK(File::readFile(helperPath, &ok) == binA && ok);

    CHECK(File::write(helperPath, binA));
    CHECK(File::append(helperPath, binB));
    CHECK(File::readFile(helperPath) == (ByteArray{0x10, 0x20, 0x30, 0x40, 0x50}));

    CHECK(File::write(helperPath, binA.view().sliced(1, 2)));
    CHECK(File::append(helperPath, binB.view().right(1)));
    CHECK(File::readFile(helperPath) == (ByteArray{0x20, 0x30, 0x50}));

    File::remove(helperPath);

    // 3. appendLine (including default empty argument), readLines, and range iteration File::LineRange / File::lines
    const String linesPath = "kite_file_linerange.tmp";
    File::remove(linesPath);

    CHECK(File::appendLine(linesPath, "Pierwsza"));
    CHECK(File::append(linesPath, "Druga "));
    CHECK(File::appendLine(linesPath, "linia"));
    CHECK(File::appendLine(linesPath));
    CHECK(File::appendLine(linesPath, "Czwarta\r"));

    ok = false;
    const StringList allLines = File::readLines(linesPath, &ok);
    CHECK(ok && allLines.size() == 4);
    CHECK(allLines[0] == "Pierwsza");
    CHECK(allLines[1] == "Druga linia");
    CHECK(allLines[2].isEmpty());
    CHECK(allLines[3] == "Czwarta\r");

    StringList iterated;
    for (const auto& line : File::lines(linesPath))
        iterated.append(line);
    CHECK(iterated.size() == 4);
    CHECK(iterated[0] == "Pierwsza");
    CHECK(iterated[1] == "Druga linia");
    CHECK(iterated[2].isEmpty());
    CHECK(iterated[3] == "Czwarta");

    File::LineRange range = File::lines(linesPath);
    File::LineRange::Iterator defaultIt;
    CHECK(defaultIt == range.end());

    auto it = range.begin();
    CHECK(it != range.end());
    CHECK(*it == "Pierwsza");
    CHECK(it->size() == 8);
    ++it;
    CHECK(*it == "Druga linia");
    it++;
    CHECK(it->isEmpty());
    ++it;
    CHECK(*it == "Czwarta");
    ++it;
    CHECK(it == range.end());

    File::remove(linesPath);

    int countMissing = 0;
    for (const auto& line : File::lines(linesPath))
    {
        (void)line;
        ++countMissing;
    }
    CHECK(countMissing == 0);

    // 4. Symlinki: createSymlink, link, symLinkTarget (instancyjne i statyczne) oraz bezpieczne remove
    const String targetPath = "kite_symlink_target.tmp";
    const String linkPath1 = "kite_symlink_alias1.tmp";
    const String linkPath2 = "kite_symlink_alias2.tmp";
    const String linkPath3 = "kite_symlink_alias3.tmp";
    File::remove(linkPath1);
    File::remove(linkPath2);
    File::remove(linkPath3);
    File::remove(targetPath);

    CHECK(!File::createSymlink("", linkPath1));
    CHECK(!File::createSymlink(targetPath, ""));
    CHECK(!File::createSymlink(targetPath, StringView("bad\0link", 8)));
    CHECK(File::symLinkTarget(targetPath).isEmpty());

    CHECK(File::writeText(targetPath, "Oryginalna zawartosc"));
    CHECK(File(targetPath).symLinkTarget().isEmpty());

    if (File::createSymlink(targetPath, linkPath1))
    {
        CHECK(File::readText(linkPath1) == "Oryginalna zawartosc");
        CHECK(File::symLinkTarget(linkPath1) == targetPath);
        CHECK(File(linkPath1).symLinkTarget() == targetPath);
        CHECK(File::readLink(linkPath1) == targetPath);
        CHECK(File(linkPath1).readLink() == targetPath);

        if (File::link(targetPath, linkPath2))
        {
            CHECK(File::symLinkTarget(linkPath2) == targetPath);
            CHECK(File::remove(linkPath2));
        }

        File targetObj(targetPath);
        if (targetObj.link(linkPath3))
        {
            CHECK(File::symLinkTarget(linkPath3) == targetPath);
            CHECK(File::remove(linkPath3));
        }

        CHECK(File::remove(linkPath1));
        CHECK(!FileInfo(linkPath1).exists());
        CHECK(FileInfo(targetPath).exists());
        CHECK(File::readText(targetPath) == "Oryginalna zawartosc");
    }

    // 5. resize, permissions oraz setPermissions (instancyjne i statyczne)
    {
        File resizeFile(targetPath);
        CHECK(!resizeFile.resize(-1));
        CHECK(!File().resize(10));
        CHECK(resizeFile.resize(10));
        CHECK(resizeFile.size() == 10);
        CHECK(File::readText(targetPath) == "Oryginalna");

        CHECK(File::resize(targetPath, 15));
        CHECK(File(targetPath).size() == 15);

        const File::Permissions rwOwner = File::ReadOwner | File::WriteOwner | File::ReadUser | File::WriteUser;
        CHECK(resizeFile.setPermissions(rwOwner));
        const File::Permissions queried = resizeFile.permissions();
        CHECK((queried & File::ReadOwner) != 0);
        CHECK((queried & File::WriteOwner) != 0);
        CHECK(File::permissions(targetPath) == queried);

        CHECK(File::setPermissions(targetPath, rwOwner | File::ReadGroup | File::ReadOther));
        const File::Permissions updated = File::permissions(targetPath);
        CHECK((updated & File::ReadGroup) != 0);
        CHECK((updated & File::ReadOther) != 0);
        CHECK(File::setPermissions(targetPath, rwOwner));
    }

    File::remove(linkPath1);
    File::remove(linkPath2);
    File::remove(linkPath3);
    File::remove(targetPath);
    return 0;
}

static int testSaveFileAtomicCommitAndCancel()
{
    const String targetPath = "kite_savefile_atomic.tmp";
    File::remove(targetPath);

    // 1. Error validation (empty path, NUL byte, invalid mode, non-existent directory)
    {
        SaveFile emptySave;
        CHECK(!emptySave.isOpen());
        CHECK(!emptySave.open());
        CHECK(emptySave.errorString() == "File path is empty");
        CHECK(!emptySave.commit());

        SaveFile nulSave(StringView("kite_savefile_atomic.tmp\0bad", 28));
        CHECK(!nulSave.open());
        CHECK(nulSave.errorString().contains("NUL"));

        SaveFile badModeSave(targetPath);
        CHECK(!badModeSave.open(File::ReadOnly));
        CHECK(!badModeSave.errorString().isEmpty());

        SaveFile badDirSave("non_existent_savefile_dir_99887/out.txt");
        CHECK(!badDirSave.open());
        CHECK(!badDirSave.errorString().isEmpty());
    }

    // 2. Writing to a new file and atomic commit()
    {
        SaveFile sf(targetPath);
        CHECK(sf.fileName() == targetPath);
        CHECK(sf.open());
        CHECK(sf.isOpen());
        CHECK(sf.pos() == 0);
        CHECK(sf.write("Header\n"));
        CHECK(sf.writeLine("Line2"));
        const ByteArray extra{0x4F, 0x4B};
        CHECK(sf.writeBytes(extra));
        CHECK(sf.flush());
        CHECK(sf.pos() == 15);

        CHECK(!File::exists(targetPath));

        CHECK(sf.commit());
        CHECK(!sf.isOpen());
        CHECK(File::exists(targetPath));
        CHECK(File::readText(targetPath) == "Header\nLine2\nOK");
    }

    // 3. Canceling write (cancelWriting) and RAII destructor do not overwrite existing file
    {
        SaveFile sfCancel(targetPath);
        CHECK(sfCancel.open());
        CHECK(sfCancel.write("Corrupted partial content"));
        CHECK(sfCancel.flush());
        sfCancel.cancelWriting();
        CHECK(!sfCancel.isOpen());
        CHECK(File::readText(targetPath) == "Header\nLine2\nOK");

        {
            SaveFile sfScopeDrop(targetPath);
            CHECK(sfScopeDrop.open());
            CHECK(sfScopeDrop.write("Dropped without commit"));
        }
        CHECK(File::readText(targetPath) == "Header\nLine2\nOK");
    }

    // 4. Atomic replacement of existing file + preserving permissions + move semantics
    {
        CHECK(File::setPermissions(targetPath, File::ReadOwner | File::WriteOwner | File::ReadGroup));

        SaveFile sfSrc(targetPath);
        CHECK(sfSrc.open());
        CHECK(sfSrc.write("Atomically replaced!"));

        SaveFile sfMoved(std::move(sfSrc));
        CHECK(!sfSrc.isOpen());
        CHECK(sfMoved.isOpen());
        CHECK(sfMoved.seek(11));
        CHECK(sfMoved.write("UPDATED!!"));
        CHECK(sfMoved.commit());

        CHECK(File::readText(targetPath) == "Atomically UPDATED!!");
        const File::Permissions permsAfter = File::permissions(targetPath);
        CHECK((permsAfter & File::ReadOwner) != 0);
        CHECK((permsAfter & File::WriteOwner) != 0);
        CHECK((permsAfter & File::ReadGroup) != 0);
    }

    File::remove(targetPath);
    return 0;
}

static int testLockFileLifecycleAndStaleDetection()
{
    using Kite::LockFile;

    const String lockPath = "kite_lockfile_test.lock";
    File::remove(lockPath);

    // 1. Error validation (empty path, NUL byte)
    {
        LockFile emptyLock("");
        CHECK(!emptyLock.tryLock());
        CHECK(emptyLock.error() == LockFile::UnknownError);

        LockFile nulLock(StringView("kite_lockfile_test.lock\0bad", 27));
        CHECK(!nulLock.tryLock());
        CHECK(nulLock.error() == LockFile::UnknownError);
    }

    // 2. Basic locking, getLockInfo(), contention with second instance, timeout, and unlock()
    {
        LockFile lock1(lockPath);
        CHECK(lock1.fileName() == lockPath);
        CHECK(!lock1.isLocked());
        CHECK(lock1.staleLockTime() == 30000);

        CHECK(lock1.tryLock());
        CHECK(lock1.isLocked());
        CHECK(lock1.error() == LockFile::NoError);
        CHECK(File::exists(lockPath));

        CHECK(!lock1.tryLock());
        CHECK(lock1.error() == LockFile::LockFailedError);

        int64 ownerPid = 0;
        String ownerHost;
        String ownerApp;
        CHECK(lock1.getLockInfo(&ownerPid, &ownerHost, &ownerApp));
        CHECK(ownerPid == Detail::currentProcessId());
        CHECK(!ownerHost.isEmpty());
        CHECK(!ownerApp.isEmpty());

        LockFile lock2(lockPath);
        lock2.setStaleLockTime(0);
        CHECK(!lock2.tryLock(0));
        CHECK(lock2.error() == LockFile::LockFailedError);
        CHECK(!lock2.tryLock(25));
        CHECK(lock2.error() == LockFile::LockFailedError);

        lock1.unlock();
        CHECK(!lock1.isLocked());
        CHECK(!File::exists(lockPath));

        CHECK(lock2.tryLock(50));
        CHECK(lock2.isLocked());

        LockFile lockMoved(std::move(lock2));
        CHECK(!lock2.isLocked());
        CHECK(lockMoved.isLocked());
    }
    CHECK(!File::exists(lockPath));

    // 3. Detecting stale lock with non-existent (dead) process PID
    {
        CHECK(File::writeText(lockPath, "99999999\ndead_worker\nlocalhost\n"));
        CHECK(File::exists(lockPath));

        LockFile staleRecovery(lockPath);
        staleRecovery.setStaleLockTime(0);
        CHECK(staleRecovery.tryLock());
        CHECK(staleRecovery.isLocked());

        int64 newPid = 0;
        CHECK(staleRecovery.getLockInfo(&newPid));
        CHECK(newPid == Detail::currentProcessId());
        staleRecovery.unlock();
    }
    CHECK(!File::exists(lockPath));

    // 4. Detecting expired lock (staleLockTime) even when the owning PID is still alive
    {
        LockFile holder(lockPath);
        CHECK(holder.tryLock());
        CHECK(holder.isLocked());

        std::this_thread::sleep_for(std::chrono::milliseconds(30));

        LockFile thief(lockPath);
        thief.setStaleLockTime(10);
        CHECK(thief.tryLock());
        CHECK(thief.isLocked());
        thief.unlock();
    }
    CHECK(!File::exists(lockPath));

    return 0;
}

int main()
{
    int rc = testConstructorsAndOpenModes();
    if (rc != 0)
        return rc;

    rc = testStreamReadWriteAndSeek();
    if (rc != 0)
        return rc;

    rc = testMoveAndInstanceOps();
    if (rc != 0)
        return rc;

    rc = testStaticHelpersSymlinksAndLineRange();
    if (rc != 0)
        return rc;

    rc = testSaveFileAtomicCommitAndCancel();
    if (rc != 0)
        return rc;

    rc = testLockFileLifecycleAndStaleDetection();
    if (rc != 0)
        return rc;

    // 7. SaveFile::writeText/writeBytes, File::readBytes/writeBytes, reversed().takeWhile() + skipWhile() + inspect() + flat Item
    {
        const String logPath("kite_file_reversed_takewhile.tmp");
        File::remove(logPath);

        String saveErr;
        CHECK(SaveFile::writeText(
            logPath,
            "2026.11.30 old entry\n"
            "[Database]\n"
            "  host = localhost\n"
            "  # comment\n"
            "  port = 5432\n"
            "[Network]\n"
            "2026.12.01 entry A\n"
            "2026.12.02 entry B\n",
            &saveErr
        ));
        CHECK(saveErr.isEmpty());

        const ByteArray rawBytes = File::readBytes(logPath);
        CHECK(rawBytes.contains("2026.12.02 entry B"));

        using Kite::Item;

        // reversed().takeWhile() reads from the end and stops immediately on the first mismatch
        const StringList recent = File::lineViews(logPath)
            .reversed()
            .takeWhile(Item.startsWith("2026.12"))
            .toList();
        CHECK(recent == (StringList{"2026.12.02 entry B", "2026.12.01 entry A"}));

        // skipWhile + takeWhile + inspect + flat Item (and/or/not)
        int inspectedCount = 0;
        const StringList dbSection = File::lineViews(logPath)
            .skipWhile(Item.trimmed() != "[Database]")
            .skip(1)
            .takeWhile(!Item.trimmed().startsWith("["))
            .inspect([&inspectedCount](StringView) { ++inspectedCount; })
            .where(!Item.trimmed().isEmpty() && !Item.trimmed().startsWith("#"))
            .toList();
        CHECK(inspectedCount == 3);
        CHECK(dbSection == (StringList{"  host = localhost", "  port = 5432"}));

        // Multi-chunk file > 40 KB read in reverse (tests crossing the 16 KB buffer boundary)
        String bigLog;
        for (int i = 0; i < 1200; ++i)
            bigLog += "2026.11.01 older filler line number " + String::number(i) + "\r\n";
        bigLog += "2026.12.10 tail one\r\n2026.12.11 tail two\r\n";
        CHECK(SaveFile::writeBytes(logPath, ByteArrayView(bigLog.view()), &saveErr));

        const StringList bigTail = File::lineViews(logPath)
            .reversed()
            .takeWhile(Item.startsWith("2026.12"))
            .toList();
        CHECK(bigTail == (StringList{"2026.12.11 tail two", "2026.12.10 tail one"}));

        File::remove(logPath);
    }

    // Zero-copy View parity across File, String, StringList, ByteArray, SecureByteArray
    {
        const String manifestPath = "kite_view_manifest.tmp";
        const String targetPath = "kite_view_target.tmp";
        CHECK(File::writeText(targetPath, "payload"));
        CHECK(File::writeText(manifestPath, targetPath + "\nmissing_view_file.tmp\n"));

        int existingCount = 0;
        for (StringView line : File::lineViews(manifestPath))
        {
            if (File::exists(line))
            {
                ++existingCount;
                CHECK(String("Found: %1").arg(line) == "Found: kite_view_target.tmp");
            }
        }
        CHECK(existingCount == 1);

        const StringList items{"alpha", "beta", "alpha"};
        CHECK(items.count(StringView("alpha")) == 2);

        ByteArray buf("foo-bar-foo");
        buf.replace(ByteArrayView("foo"), ByteArrayView("baz"));
        CHECK(buf == "baz-bar-baz");
        buf.remove(ByteArrayView("-bar"));
        CHECK(buf == "baz-baz");

        ByteArrayList parts{ByteArray("a"), ByteArray("b"), ByteArray("c")};
        CHECK(parts.join(ByteArrayView("::")) == "a::b::c");

        SecureByteArray sec(ByteArrayView("secret-token"));
        CHECK(sec.size() == 12);

        CHECK(File::remove(targetPath.view()));
        CHECK(File::remove(manifestPath.view()));
    }

    return 0;
}
