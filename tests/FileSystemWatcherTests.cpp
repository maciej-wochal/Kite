#include <Kite/Core.h>

#include "TestAssert.h"

int main()
{
    const String baseDir = Dir::tempPath() + "/kite_fsw_test_" + Uuid::createUuid().toString(Uuid::Id128);
    Dir().mkpath(baseDir.view());

    const String watchedFile = baseDir + "/config.ini";
    {
        File f(watchedFile);
        assert(f.open(File::WriteOnly));
        assert(f.write("v1"));
        f.close();
    }

    FileSystemWatcher watcher;
    watcher.setPollInterval(30);

    AtomicInt fileEvents{0};
    AtomicInt dirEvents{0};
    watcher.onFileChanged(
        [&](const String& p)
        {
            if (p == watchedFile)
                ++fileEvents;
        }
    );
    watcher.onDirectoryChanged(
        [&](const String& p)
        {
            if (p == baseDir)
                ++dirEvents;
        }
    );

    assert(watcher.addPath(watchedFile));
    assert(watcher.addPath(baseDir));
    assert(watcher.files().size() == 1);
    assert(watcher.directories().size() == 1);

    // 1. Modifying the watched file
    Thread::msleep(40);
    {
        File f(watchedFile);
        assert(f.open(File::WriteOnly));
        assert(f.write("v2_updated"));
        f.close();
    }

    for (int i = 0; i < 30 && fileEvents.load() == 0; ++i)
        Thread::msleep(20);
    assert(fileEvents.load() >= 1);

    // 2. Adding a new file inside the watched directory
    const String extraFile = baseDir + "/new_item.txt";
    {
        File f(extraFile);
        assert(f.open(File::WriteOnly));
        assert(f.write("hello"));
        f.close();
    }

    for (int i = 0; i < 30 && dirEvents.load() == 0; ++i)
        Thread::msleep(20);
    assert(dirEvents.load() >= 1);

    // 3. Adding the same path multiple times (including unnormalized paths) and handling non-existent paths
    assert(watcher.addPath(watchedFile));
    assert(watcher.addPath(baseDir + "//config.ini"));
    assert(watcher.files().size() == 1);
    assert(watcher.addPath(baseDir));
    assert(watcher.addPath(baseDir + "/."));
    assert(watcher.directories().size() == 1);

    assert(!watcher.addPath(""));
    assert(!watcher.addPath(baseDir + "/does_not_exist_12345.txt"));
    assert(!watcher.removePath(""));
    assert(!watcher.removePath(baseDir + "/never_added.txt"));

    // 4. Modifying file contents inside a watched directory and deleting a file from the directory
    dirEvents.store(0);
    Thread::msleep(30);
    {
        File f(extraFile);
        assert(f.open(File::WriteOnly));
        assert(f.write("hello_modified_content"));
        f.close();
    }
    for (int i = 0; i < 40 && dirEvents.load() == 0; ++i)
        Thread::msleep(20);
    assert(dirEvents.load() >= 1);

    dirEvents.store(0);
    assert(File(extraFile).remove());
    for (int i = 0; i < 40 && dirEvents.load() == 0; ++i)
        Thread::msleep(20);
    assert(dirEvents.load() >= 1);

    // 5. Deleting a watched file — triggers onFileChanged and automatically removes from files()
    fileEvents.store(0);
    assert(File(watchedFile).remove());
    for (int i = 0; i < 40 && fileEvents.load() == 0; ++i)
        Thread::msleep(20);
    assert(fileEvents.load() >= 1);
    for (int i = 0; i < 20 && !watcher.files().isEmpty(); ++i)
        Thread::msleep(10);
    assert(watcher.files().isEmpty());

    // 6. Removing directory via removePath and restarting worker after clearing
    assert(watcher.removePath(baseDir));
    assert(watcher.files().isEmpty());
    assert(watcher.directories().isEmpty());

    {
        File f(watchedFile);
        assert(f.open(File::WriteOnly));
        assert(f.write("recreated"));
        f.close();
    }
    fileEvents.store(0);
    assert(watcher.addPath(watchedFile));
    assert(watcher.files().size() == 1);
    Thread::msleep(30);
    {
        File f(watchedFile);
        assert(f.open(File::WriteOnly));
        assert(f.write("recreated_v2"));
        f.close();
    }
    for (int i = 0; i < 40 && fileEvents.load() == 0; ++i)
        Thread::msleep(20);
    assert(fileEvents.load() >= 1);
    assert(watcher.removePath(watchedFile));
    assert(watcher.files().isEmpty());

    // 7. Tests for addPaths, removePaths, path-list constructor, and pollInterval clamping
    const String subDir = baseDir + "/subdir";
    const String fileA = baseDir + "/a.txt";
    const String fileB = subDir + "/b.txt";
    const String missingPath = baseDir + "/missing_file.txt";
    Dir().mkpath(subDir.view());
    {
        File fa(fileA);
        assert(fa.open(File::WriteOnly));
        assert(fa.write("A"));
        fa.close();

        File fb(fileB);
        assert(fb.open(File::WriteOnly));
        assert(fb.write("B"));
        fb.close();
    }

    FileSystemWatcher batchWatcher(StringList{fileA, subDir, missingPath, ""}, 5);
    assert(batchWatcher.pollInterval() == 10);
    batchWatcher.setPollInterval(25);
    assert(batchWatcher.pollInterval() == 25);
    assert(batchWatcher.files().size() == 1);
    assert(batchWatcher.directories().size() == 1);

    const StringList addFailed = batchWatcher.addPaths(StringList{fileA, fileB, baseDir, missingPath});
    assert(addFailed.size() == 1);
    assert(addFailed.first() == missingPath);
    assert(batchWatcher.files().size() == 2);
    assert(batchWatcher.directories().size() == 2);

    const StringList removeFailed = batchWatcher.removePaths(StringList{fileA, subDir, missingPath, ""});
    assert(removeFailed.size() == 2);
    assert(removeFailed.contains(missingPath));
    assert(batchWatcher.files().size() == 1);
    assert(batchWatcher.files().first() == fileB);
    assert(batchWatcher.directories().size() == 1);
    assert(batchWatcher.directories().first() == baseDir);

    assert(batchWatcher.removePaths(StringList{fileB, baseDir}).isEmpty());
    assert(batchWatcher.files().isEmpty());
    assert(batchWatcher.directories().isEmpty());

    // 8. Declarative Watch() with FileChange (Created / Modified / Removed) and NameFilters
    {
        AtomicInt createdJson{0};
        AtomicInt modifiedJson{0};
        AtomicInt removedJson{0};
        AtomicInt ignoredTxt{0};

        auto smartWatcher = Watch(
            baseDir,
            NameFilters{"*.json"},
            PollInterval(25),
            [&](const FileChange& ev)
            {
                if (ev.path.endsWith(".txt"))
                    ++ignoredTxt;
                if (ev.isCreated() && ev.path.endsWith("settings.json"))
                    ++createdJson;
                else if (ev.isModified() && ev.path.endsWith("settings.json"))
                    ++modifiedJson;
                else if (ev.isRemoved() && ev.path.endsWith("settings.json"))
                    ++removedJson;
            }
        );

        const String jsonFile = baseDir + "/settings.json";
        const String txtFile = baseDir + "/notes.txt";
        {
            File ft(txtFile);
            assert(ft.open(File::WriteOnly));
            assert(ft.write("ignored"));
            ft.close();

            File fj(jsonFile);
            assert(fj.open(File::WriteOnly));
            assert(fj.write(R"({"v":1})"));
            fj.close();
        }

        for (int i = 0; i < 40 && createdJson.load() == 0; ++i)
            Thread::msleep(20);
        assert(createdJson.load() >= 1);
        assert(ignoredTxt.load() == 0);

        Thread::msleep(30);
        {
            File fj(jsonFile);
            assert(fj.open(File::WriteOnly));
            assert(fj.write(R"({"v":2})"));
            fj.close();
        }
        for (int i = 0; i < 40 && modifiedJson.load() == 0; ++i)
            Thread::msleep(20);
        assert(modifiedJson.load() >= 1);

        assert(File(jsonFile).remove());
        for (int i = 0; i < 40 && removedJson.load() == 0; ++i)
            Thread::msleep(20);
        assert(removedJson.load() >= 1);

        smartWatcher->clear();
        assert(smartWatcher->directories().isEmpty());
        File(txtFile).remove();
    }

    // Clean up temporary files and directories
    File(fileB).remove();
    File(fileA).remove();
    File(watchedFile).remove();
    Dir().rmdir(subDir.view());
    Dir().rmdir(baseDir.view());
    return 0;
}
