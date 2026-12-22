// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "Thread.h"

#include "Containers.h"
#include "Dir.h"
#include "FileInfo.h"
#include "String.h"

#include <cstdint>
#include <functional>
#include <initializer_list>
#include <memory>
#include <type_traits>
#include <utility>

namespace Kite
{
    struct FileChange
    {
        enum class Type
        {
            Created,
            Modified,
            Removed
        };

        Type type = Type::Modified;
        String path;
        String rootPath;
        bool isDirectory = false;

        bool isCreated() const noexcept { return type == Type::Created; }
        bool isModified() const noexcept { return type == Type::Modified; }
        bool isRemoved() const noexcept { return type == Type::Removed; }
    };

    struct PollInterval
    {
        int milliseconds = 150;
        constexpr explicit PollInterval(int ms) noexcept : milliseconds(ms) {}
    };

    struct NameFilters
    {
        StringList patterns;
        NameFilters() = default;
        explicit NameFilters(StringList list) : patterns(std::move(list)) {}
        NameFilters(std::initializer_list<String> list) : patterns(list) {}
    };

    class FileSystemWatcher
    {
    public:
        using Ptr = std::unique_ptr<FileSystemWatcher>;
        using PathCallback = std::function<void(const String&)>;
        using ChangeCallback = std::function<void(const FileChange&)>;

        FileSystemWatcher() = default;

        explicit FileSystemWatcher(const StringList& paths, int pollIntervalMs = 150)
            : m_pollIntervalMs(pollIntervalMs > 10 ? pollIntervalMs : 10)
        {
            addPaths(paths);
        }

        ~FileSystemWatcher()
        {
            stopWorker();
        }

        FileSystemWatcher(const FileSystemWatcher&) = delete;
        FileSystemWatcher& operator=(const FileSystemWatcher&) = delete;

        void setPollInterval(int milliseconds)
        {
            MutexLocker lock(m_mutex);
            m_pollIntervalMs = milliseconds > 10 ? milliseconds : 10;
            m_cv.wakeAll();
        }

        int pollInterval() const
        {
            MutexLocker lock(m_mutex);
            return m_pollIntervalMs;
        }

        void onFileChanged(PathCallback cb)
        {
            MutexLocker lock(m_mutex);
            m_fileCallback = std::move(cb);
        }

        void onDirectoryChanged(PathCallback cb)
        {
            MutexLocker lock(m_mutex);
            m_dirCallback = std::move(cb);
        }

        void onChange(ChangeCallback cb)
        {
            MutexLocker lock(m_mutex);
            m_changeCallback = std::move(cb);
        }

        void setNameFilters(StringList filters)
        {
            MutexLocker lock(m_mutex);
            m_nameFilters = std::move(filters);
        }

        StringList nameFilters() const
        {
            MutexLocker lock(m_mutex);
            return m_nameFilters;
        }

        void clear()
        {
            {
                MutexLocker lock(m_mutex);
                m_files.clear();
                m_dirs.clear();
                m_running = false;
            }
            stopWorker();
        }

        void replacePaths(const StringList& paths)
        {
            Map<String, FileState> nextFiles;
            Map<String, DirState> nextDirs;
            for (const auto& path : paths)
            {
                if (path.isEmpty())
                    continue;
                const FileInfo info(path);
                if (!info.exists())
                    continue;
                const String key = Dir::cleanPath(path);
                if (info.isDir())
                {
                    if (!nextDirs.contains(key))
                    {
                        DirState state;
                        state.originalPath = path;
                        state.entries = snapshotDirectory(key);
                        nextDirs.insert(key, std::move(state));
                    }
                }
                else
                {
                    if (!nextFiles.contains(key))
                    {
                        FileState state;
                        state.originalPath = path;
                        state.meta = snapshotFile(key);
                        nextFiles.insert(key, std::move(state));
                    }
                }
            }

            bool shouldStart = false;
            bool shouldStop = false;
            {
                MutexLocker lock(m_mutex);
                m_files = std::move(nextFiles);
                m_dirs = std::move(nextDirs);
                if (m_files.isEmpty() && m_dirs.isEmpty())
                {
                    if (m_running)
                    {
                        m_running = false;
                        shouldStop = true;
                    }
                }
                else if (!m_running)
                {
                    m_running = true;
                    shouldStart = true;
                }
            }

            if (shouldStop)
            {
                stopWorker();
            }
            else if (shouldStart)
            {
                if (m_worker)
                    m_worker->stop();
                m_worker = Thread::create([this](Thread&) { workerLoop(); });
                m_worker->start();
            }
            else
            {
                m_cv.wakeAll();
            }
        }

        bool addPath(StringView path)
        {
            if (path.isEmpty())
                return false;

            const FileInfo info(path);
            if (!info.exists())
                return false;

            const String key = Dir::cleanPath(path);
            const bool isDir = info.isDir();

            bool shouldStart = false;
            {
                MutexLocker lock(m_mutex);
                if (isDir)
                {
                    if (m_dirs.contains(key))
                        return true;
                    DirState state;
                    state.originalPath = String(path);
                    state.entries = snapshotDirectory(key);
                    m_dirs.insert(key, std::move(state));
                }
                else
                {
                    if (m_files.contains(key))
                        return true;
                    FileState state;
                    state.originalPath = String(path);
                    state.meta = snapshotFile(key);
                    m_files.insert(key, std::move(state));
                }

                if (!m_running)
                {
                    m_running = true;
                    shouldStart = true;
                }
            }

            if (shouldStart)
            {
                if (m_worker)
                    m_worker->stop();
                m_worker = Thread::create([this](Thread&) { workerLoop(); });
                m_worker->start();
            }
            return true;
        }

        StringList addPaths(const StringList& paths)
        {
            StringList failed;
            for (const auto& p : paths)
            {
                if (!addPath(p))
                    failed.append(p);
            }
            return failed;
        }

        bool removePath(StringView path)
        {
            if (path.isEmpty())
                return false;

            const String key = Dir::cleanPath(path);
            bool shouldStop = false;
            bool removed = false;

            {
                MutexLocker lock(m_mutex);
                if (m_files.erase(key) > 0 || m_dirs.erase(key) > 0)
                {
                    removed = true;
                    if (m_files.isEmpty() && m_dirs.isEmpty() && m_running)
                    {
                        m_running = false;
                        shouldStop = true;
                    }
                }
            }

            if (shouldStop)
            {
                m_cv.wakeAll();
                if (m_worker)
                {
                    m_worker->stop();
                    m_worker.reset();
                }
            }
            return removed;
        }

        StringList removePaths(const StringList& paths)
        {
            StringList failed;
            for (const auto& p : paths)
            {
                if (!removePath(p))
                    failed.append(p);
            }
            return failed;
        }

        StringList files() const
        {
            MutexLocker lock(m_mutex);
            StringList list;
            for (const auto& [k, v] : m_files)
            {
                (void)k;
                list.append(v.originalPath);
            }
            return list;
        }

        StringList directories() const
        {
            MutexLocker lock(m_mutex);
            StringList list;
            for (const auto& [k, v] : m_dirs)
            {
                (void)k;
                list.append(v.originalPath);
            }
            return list;
        }

    private:
        struct FileMeta
        {
            bool exists = false;
            bool isDir = false;
            std::uintmax_t size = 0;
            int64 mtimeNs = 0;

            bool operator==(const FileMeta& other) const noexcept = default;
        };

        struct FileState
        {
            String originalPath;
            FileMeta meta;
        };

        struct DirState
        {
            String originalPath;
            Map<String, FileMeta> entries;
        };

        static FileMeta snapshotFile(StringView p)
        {
            FileMeta m;
            const FileInfo info(p);
            if (!info.exists())
                return m;

            m.exists = true;
            m.isDir = info.isDir();
            if (!m.isDir)
                m.size = static_cast<std::uintmax_t>(info.size());

            m.mtimeNs = info.lastModifiedTimestampNs();
            return m;
        }

        static bool matchWildcard(StringView pattern, StringView text) noexcept
        {
            sizetype p = 0;
            sizetype t = 0;
            sizetype starIdx = StringView::npos;
            sizetype matchIdx = 0;

            auto eq = [](char a, char b) noexcept -> bool
            {
                const unsigned char ca = static_cast<unsigned char>(a);
                const unsigned char cb = static_cast<unsigned char>(b);
                const unsigned char la = (ca >= 'A' && ca <= 'Z') ? static_cast<unsigned char>(ca + 32) : ca;
                const unsigned char lb = (cb >= 'A' && cb <= 'Z') ? static_cast<unsigned char>(cb + 32) : cb;
                return la == lb;
            };

            while (t < text.size())
            {
                if (p < pattern.size() && (pattern[p] == '?' || eq(pattern[p], text[t])))
                {
                    ++p;
                    ++t;
                }
                else if (p < pattern.size() && pattern[p] == '*')
                {
                    starIdx = p++;
                    matchIdx = t;
                }
                else if (starIdx != StringView::npos)
                {
                    p = starIdx + 1;
                    t = ++matchIdx;
                }
                else
                {
                    return false;
                }
            }
            while (p < pattern.size() && pattern[p] == '*')
                ++p;
            return p == pattern.size();
        }

        static bool matchesFilters(StringView fileName, const StringList& filters) noexcept
        {
            if (filters.isEmpty())
                return true;
            for (const auto& pat : filters)
            {
                if (!pat.isEmpty() && matchWildcard(pat.view(), fileName))
                    return true;
            }
            return false;
        }

        static Map<String, FileMeta> snapshotDirectory(StringView dirPath)
        {
            Map<String, FileMeta> snap;
            const Dir dir(dirPath);
            if (!dir.exists())
                return snap;

            for (const auto& name : dir.entryList(Dir::AllEntries | Dir::NoDotAndDotDot))
                snap.insert(name, snapshotFile(dir.filePath(name.view())));

            return snap;
        }

        void stopWorker()
        {
            {
                MutexLocker lock(m_mutex);
                m_running = false;
            }
            m_cv.wakeAll();
            if (m_worker)
            {
                m_worker->stop();
                m_worker.reset();
            }
        }

        void workerLoop()
        {
            while (true)
            {
                int waitMs = 150;
                List<Pair<String, String>> fileSnapshot;
                List<Pair<String, String>> dirSnapshot;

                {
                    MutexLocker lock(m_mutex);
                    if (!m_running)
                        return;
                    waitMs = m_pollIntervalMs;
                    m_cv.wait(m_mutex, static_cast<unsigned long>(waitMs), [this]() { return !m_running; });
                    if (!m_running)
                        return;

                    for (const auto& [k, v] : m_files)
                        fileSnapshot.emplace_back(k, v.originalPath);
                    for (const auto& [k, v] : m_dirs)
                        dirSnapshot.emplace_back(k, v.originalPath);
                }

                StringList filtersCopy;
                {
                    MutexLocker lock(m_mutex);
                    filtersCopy = m_nameFilters;
                }

                StringList changedFiles;
                StringList removedFiles;
                StringList changedDirs;
                List<FileChange> detailedChanges;

                for (const auto& [key, orig] : fileSnapshot)
                {
                    const FileMeta current = snapshotFile(key);
                    MutexLocker lock(m_mutex);
                    auto it = m_files.find(key);
                    if (it != m_files.end() && current != it->second.meta)
                    {
                        it->second.meta = current;
                        changedFiles.append(orig);
                        const auto evType = current.exists ? FileChange::Type::Modified : FileChange::Type::Removed;
                        detailedChanges.append(FileChange{evType, orig, orig, false});
                        if (!current.exists)
                            removedFiles.append(key);
                    }
                }

                for (const auto& [key, orig] : dirSnapshot)
                {
                    const auto currentEntries = snapshotDirectory(key);
                    MutexLocker lock(m_mutex);
                    auto it = m_dirs.find(key);
                    if (it != m_dirs.end() && currentEntries != it->second.entries)
                    {
                        const Dir baseDirObj(orig);
                        for (const auto& [name, curMeta] : currentEntries)
                        {
                            if (!matchesFilters(name.view(), filtersCopy))
                                continue;
                            auto prevIt = it->second.entries.find(name);
                            if (prevIt == it->second.entries.end())
                                detailedChanges.append(FileChange{FileChange::Type::Created, baseDirObj.filePath(name.view()), orig, curMeta.isDir});
                            else if (prevIt->second != curMeta)
                                detailedChanges.append(FileChange{FileChange::Type::Modified, baseDirObj.filePath(name.view()), orig, curMeta.isDir});
                        }
                        for (const auto& [name, prevMeta] : it->second.entries)
                        {
                            if (matchesFilters(name.view(), filtersCopy) && !currentEntries.contains(name))
                                detailedChanges.append(FileChange{FileChange::Type::Removed, baseDirObj.filePath(name.view()), orig, prevMeta.isDir});
                        }
                        it->second.entries = currentEntries;
                        changedDirs.append(orig);
                    }
                }

                PathCallback fileCb;
                PathCallback dirCb;
                ChangeCallback changeCb;
                {
                    MutexLocker lock(m_mutex);
                    for (const auto& rk : removedFiles)
                        m_files.erase(rk);
                    fileCb = m_fileCallback;
                    dirCb = m_dirCallback;
                    changeCb = m_changeCallback;
                }

                if (fileCb)
                {
                    for (const auto& p : changedFiles)
                        fileCb(p);
                }
                if (dirCb)
                {
                    for (const auto& p : changedDirs)
                        dirCb(p);
                }
                if (changeCb)
                {
                    for (const auto& ev : detailedChanges)
                        changeCb(ev);
                }
            }
        }

        mutable Mutex m_mutex;
        WaitCondition m_cv;
        Thread::Ptr m_worker;
        bool m_running = false;
        int m_pollIntervalMs = 150;
        StringList m_nameFilters;
        Map<String, FileState> m_files;
        Map<String, DirState> m_dirs;
        PathCallback m_fileCallback;
        PathCallback m_dirCallback;
        ChangeCallback m_changeCallback;
    };

    namespace WatcherDetail
    {
        struct WatchOptions
        {
            int pollIntervalMs = 150;
            StringList filters;
            FileSystemWatcher::ChangeCallback onChangeCb;
        };

        inline void applyWatchOption(WatchOptions& out, PollInterval p) noexcept { out.pollIntervalMs = p.milliseconds; }
        inline void applyWatchOption(WatchOptions& out, NameFilters f) { out.filters = std::move(f.patterns); }

        template <typename Fn>
        requires std::invocable<Fn, const FileChange&>
        inline void applyWatchOption(WatchOptions& out, Fn&& cb) { out.onChangeCb = std::forward<Fn>(cb); }
    } // namespace WatcherDetail

    template <typename... Opts>
    inline FileSystemWatcher::Ptr Watch(const StringList& paths, Opts&&... opts)
    {
        WatcherDetail::WatchOptions parsed;
        (WatcherDetail::applyWatchOption(parsed, std::forward<Opts>(opts)), ...);
        auto watcher = std::make_unique<FileSystemWatcher>();
        watcher->setPollInterval(parsed.pollIntervalMs);
        if (!parsed.filters.isEmpty())
            watcher->setNameFilters(std::move(parsed.filters));
        if (parsed.onChangeCb)
            watcher->onChange(std::move(parsed.onChangeCb));
        watcher->addPaths(paths);
        return watcher;
    }

    template <typename... Opts>
    inline FileSystemWatcher::Ptr Watch(StringView path, Opts&&... opts)
    {
        return Watch(StringList{String(path)}, std::forward<Opts>(opts)...);
    }
} // namespace Kite

#ifndef KITE_NO_GLOBAL_USING
using Kite::FileChange;
using Kite::NameFilters;
using Kite::PollInterval;
using Kite::Watch;
#endif
