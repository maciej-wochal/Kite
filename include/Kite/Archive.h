// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "Core.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>

#ifdef KITE_ENABLE_LIBARCHIVE
#include <archive.h>
#include <archive_entry.h>
#endif

namespace Kite
{
    struct ArchiveEntryInfo
    {
        String filePath;
        uint64 uncompressedSize = 0;
        uint64 compressedSize = 0;
        uint32 crc32 = 0;
        uint32 mode = 0644u;
        bool isDir = false;
        DateTime lastModified;
    };

    struct ArchiveResult;
    class Archive;

    /// @brief Lightweight non-owning view over a single archive entry for zero-allocation queries and selective extraction.
    class ArchiveEntryView
    {
    public:
        ArchiveEntryView() = default;
        ArchiveEntryView(const Archive* archive, std::size_t index) noexcept : m_archive(archive), m_index(index) {}

        bool isValid() const noexcept;
        explicit operator bool() const noexcept { return isValid(); }

        StringView path() const noexcept;
        StringView name() const noexcept;
        uint64 size() const noexcept;
        uint64 compressedSize() const noexcept;
        uint32 crc32() const noexcept;
        uint32 mode() const noexcept;
        bool isDir() const noexcept;
        bool isFile() const noexcept { return isValid() && !isDir(); }
        DateTime lastModified() const;

        ByteArray read() const;
        ByteArray readAll() const { return read(); }
        bool extractTo(StringView destinationDir) const;

    private:
        const Archive* m_archive = nullptr;
        std::size_t m_index = 0;
    };

    namespace ArchiveDetail
    {
        struct NoSkipEntryPred
        {
        };
    } // namespace ArchiveDetail

    template <
        typename Pred = Detail::AllTextPassPred,
        typename StopPred = Detail::AllTextPassPred,
        typename SkipPred = ArchiveDetail::NoSkipEntryPred>
    class ArchiveEntryRange
    {
    public:
        struct EndSentinel
        {
        };

        class Iterator
        {
        public:
            using value_type = ArchiveEntryView;
            using difference_type = int64;

            Iterator() = default;
            Iterator(
                const Archive* arc,
                std::size_t totalCount,
                const Pred* p,
                const StopPred* sp,
                const SkipPred* skp,
                sizetype maxN,
                sizetype skipN
            ) noexcept
                : m_archive(arc),
                  m_total(totalCount),
                  m_pred(p),
                  m_stopPred(sp),
                  m_skipPred(skp),
                  m_toSkip(skipN),
                  m_remaining(maxN)
            {
                satisfy();
            }

            const ArchiveEntryView& operator*() const noexcept { return m_current; }
            const ArchiveEntryView* operator->() const noexcept { return &m_current; }

            Iterator& operator++()
            {
                if (m_remaining > 0)
                    --m_remaining;
                ++m_pos;
                satisfy();
                return *this;
            }

            void operator++(int) { ++(*this); }
            bool operator==(EndSentinel) const noexcept { return m_done; }
            bool operator!=(EndSentinel) const noexcept { return !m_done; }

        private:
            void satisfy()
            {
                if (m_remaining == 0 || !m_archive)
                {
                    m_done = true;
                    return;
                }
                while (m_pos < m_total)
                {
                    ArchiveEntryView view(m_archive, m_pos);
                    if constexpr (!std::is_same_v<Pred, Detail::AllTextPassPred>)
                    {
                        if (!(*m_pred)(view))
                        {
                            ++m_pos;
                            continue;
                        }
                    }
                    if constexpr (!std::is_same_v<SkipPred, ArchiveDetail::NoSkipEntryPred>)
                    {
                        if (m_skippingWhile)
                        {
                            if ((*m_skipPred)(view))
                            {
                                ++m_pos;
                                continue;
                            }
                            m_skippingWhile = false;
                        }
                    }
                    if constexpr (!std::is_same_v<StopPred, Detail::AllTextPassPred>)
                    {
                        if (!(*m_stopPred)(view))
                        {
                            m_done = true;
                            return;
                        }
                    }
                    if (m_toSkip > 0)
                    {
                        --m_toSkip;
                        ++m_pos;
                        continue;
                    }
                    m_current = view;
                    m_done = false;
                    return;
                }
                m_done = true;
            }

            const Archive* m_archive = nullptr;
            std::size_t m_pos = 0;
            std::size_t m_total = 0;
            const Pred* m_pred = nullptr;
            const StopPred* m_stopPred = nullptr;
            const SkipPred* m_skipPred = nullptr;
            ArchiveEntryView m_current{};
            sizetype m_toSkip = 0;
            sizetype m_remaining = static_cast<sizetype>(-1);
            bool m_skippingWhile = true;
            bool m_done = true;
        };

        ArchiveEntryRange(
            const Archive* arc,
            std::size_t totalCount,
            Pred p = {},
            StopPred sp = {},
            SkipPred skp = {},
            sizetype maxN = static_cast<sizetype>(-1),
            sizetype skipN = 0,
            std::shared_ptr<const Archive> ownedArc = nullptr
        )
            : m_archive(arc),
              m_ownedArchive(std::move(ownedArc)),
              m_total(totalCount),
              m_pred(std::move(p)),
              m_stopPred(std::move(sp)),
              m_skipPred(std::move(skp)),
              m_limitCount(maxN),
              m_skipCount(skipN)
        {
        }

        Iterator begin() const noexcept
        {
            return Iterator(m_archive, m_total, &m_pred, &m_stopPred, &m_skipPred, m_limitCount, m_skipCount);
        }

        EndSentinel end() const noexcept { return {}; }

        template <typename NextPred>
            requires std::predicate<NextPred, const ArchiveEntryView&>
        auto where(NextPred nextPred) const
        {
            auto nextP = [&]()
            {
                if constexpr (std::is_same_v<Pred, Detail::AllTextPassPred>)
                    return std::move(nextPred);
                else
                    return [prev = m_pred, next = std::move(nextPred)](const ArchiveEntryView& v)
                    { return prev(v) && next(v); };
            }();
            return ArchiveEntryRange<decltype(nextP), StopPred, SkipPred>(
                m_archive, m_total, std::move(nextP), m_stopPred, m_skipPred, m_limitCount, m_skipCount, m_ownedArchive
            );
        }

        template <typename NextStop>
            requires std::predicate<NextStop, const ArchiveEntryView&>
        auto takeWhile(NextStop nextStop) const
        {
            auto nextS = [&]()
            {
                if constexpr (std::is_same_v<StopPred, Detail::AllTextPassPred>)
                    return std::move(nextStop);
                else
                    return [prev = m_stopPred, next = std::move(nextStop)](const ArchiveEntryView& v)
                    { return prev(v) && next(v); };
            }();
            return ArchiveEntryRange<Pred, decltype(nextS), SkipPred>(
                m_archive, m_total, m_pred, std::move(nextS), m_skipPred, m_limitCount, m_skipCount, m_ownedArchive
            );
        }

        template <typename NextSkip>
            requires std::predicate<NextSkip, const ArchiveEntryView&>
        auto skipWhile(NextSkip nextSkip) const
        {
            auto nextSk = [&]()
            {
                if constexpr (std::is_same_v<SkipPred, ArchiveDetail::NoSkipEntryPred>)
                    return std::move(nextSkip);
                else
                    return [prev = m_skipPred, next = std::move(nextSkip)](const ArchiveEntryView& v)
                    { return prev(v) || next(v); };
            }();
            return ArchiveEntryRange<Pred, StopPred, decltype(nextSk)>(
                m_archive, m_total, m_pred, m_stopPred, std::move(nextSk), m_limitCount, m_skipCount, m_ownedArchive
            );
        }

        ArchiveEntryRange limit(sizetype maxItems) const
        {
            const sizetype newLimit = std::min(m_limitCount, maxItems);
            return ArchiveEntryRange(
                m_archive, m_total, m_pred, m_stopPred, m_skipPred, newLimit, m_skipCount, m_ownedArchive
            );
        }

        ArchiveEntryRange skip(sizetype countToSkip) const
        {
            return ArchiveEntryRange(
                m_archive, m_total, m_pred, m_stopPred, m_skipPred, m_limitCount, m_skipCount + countToSkip, m_ownedArchive
            );
        }

        template <typename Fn> auto inspect(Fn fn) const
        {
            return where(
                [f = std::move(fn)](const ArchiveEntryView& v)
                {
                    f(v);
                    return true;
                }
            );
        }

        template <typename... Args>
        auto log(StringView fmt, Args&&... args) const
        {
            const std::size_t totalItems = m_total;
            auto seqIdx = std::make_shared<std::size_t>(0);
            return where(
                [fmtStr = String(fmt),
                 tup = makeTuple(std::forward<Args>(args)...),
                 totalItems,
                 seqIdx](const ArchiveEntryView& v)
                {
                    Detail::QueryIndexScope idxScope((*seqIdx)++);
                    Detail::QueryTotalScope totalScope(totalItems);
                    std::apply(
                        [&](const auto&... unpacked)
                        {
                            println(fmtStr.toStdStringView(), Detail::evalQueryArg(unpacked, v)...);
                        },
                        tup
                    );
                    return true;
                }
            );
        }

        template <typename Proj> auto select(Proj proj) const
        {
            using OutT = std::decay_t<std::invoke_result_t<Proj, const ArchiveEntryView&>>;
            List<OutT> out;
            for (const auto& item : *this)
                out.append(std::invoke(proj, item));
            return out;
        }

        List<ArchiveEntryView> toList() const
        {
            List<ArchiveEntryView> out;
            for (const auto& item : *this)
                out.append(item);
            return out;
        }

        ArchiveEntryView first() const
        {
            auto it = begin();
            return (it != end()) ? *it : ArchiveEntryView{};
        }

        ArchiveEntryView last() const
        {
            ArchiveEntryView found;
            for (const auto& item : *this)
                found = item;
            return found;
        }

        ArchiveEntryView at(sizetype index) const
        {
            sizetype idx = 0;
            for (const auto& item : *this)
            {
                if (idx == index)
                    return item;
                ++idx;
            }
            return {};
        }

        sizetype count() const
        {
            sizetype total = 0;
            for (auto it = begin(); it != end(); ++it)
                ++total;
            return total;
        }

        template <typename SubPred>
            requires std::predicate<SubPred, const ArchiveEntryView&>
        sizetype count(SubPred subPred) const
        {
            sizetype total = 0;
            for (const auto& item : *this)
            {
                if (subPred(item))
                    ++total;
            }
            return total;
        }

        template <typename SubPred>
            requires std::predicate<SubPred, const ArchiveEntryView&>
        bool any(SubPred subPred) const
        {
            for (const auto& item : *this)
            {
                if (subPred(item))
                    return true;
            }
            return false;
        }

        template <typename SubPred>
            requires std::predicate<SubPred, const ArchiveEntryView&>
        bool all(SubPred subPred) const
        {
            for (const auto& item : *this)
            {
                if (!subPred(item))
                    return false;
            }
            return true;
        }

        template <typename... Opts>
        ArchiveResult extractTo(StringView destinationDir, Opts&&... opts) const;

    private:
        const Archive* m_archive = nullptr;
        std::shared_ptr<const Archive> m_ownedArchive;
        std::size_t m_total = 0;
        Pred m_pred{};
        StopPred m_stopPred{};
        SkipPred m_skipPred{};
        sizetype m_limitCount = static_cast<sizetype>(-1);
        sizetype m_skipCount = 0;
    };

    class Archive
    {
        friend class ArchiveEntryView;
        template <typename, typename, typename> friend class ArchiveEntryRange;

    public:
        enum class Format
        {
            Auto,
            Zip,
            Tar,
            TarGz,
            Tgz = TarGz
        };

        enum class OpenMode
        {
            Read,
            Write
        };

        static constexpr Format Auto = Format::Auto;
        static constexpr Format Zip = Format::Zip;
        static constexpr Format Tar = Format::Tar;
        static constexpr Format TarGz = Format::TarGz;
        static constexpr Format Tgz = Format::Tgz;

        static constexpr OpenMode Read = OpenMode::Read;
        static constexpr OpenMode Write = OpenMode::Write;

        Archive() = default;

        explicit Archive(String filePath) : m_filePath(std::move(filePath)) {}

        Archive(StringView filePath, OpenMode mode, Format format = Format::Auto)
        {
            open(filePath, mode, format);
        }

        static Archive fromFile(StringView filePath, Format format = Format::Auto)
        {
            Archive arc;
            arc.open(filePath, OpenMode::Read, format);
            return arc;
        }

        explicit Archive(const ByteArray& archiveData, Format format = Format::Auto)
        {
            open(archiveData, format);
        }

        explicit Archive(Format format)
        {
            open(format);
        }

        Archive(const Archive&) = delete;
        Archive& operator=(const Archive&) = delete;

        Archive(Archive&& other) noexcept
        {
            *this = std::move(other);
        }

        Archive& operator=(Archive&& other) noexcept
        {
            if (this != &other)
            {
                if (m_open && m_mode == OpenMode::Write)
                    close();
                m_open = other.m_open;
                m_mode = other.m_mode;
                m_format = other.m_format;
                m_filePath = std::move(other.m_filePath);
                m_errorString = std::move(other.m_errorString);
                m_writeEntries = std::move(other.m_writeEntries);
                m_readEntries = std::move(other.m_readEntries);
                m_readStorage = std::move(other.m_readStorage);
                m_readOffsets = std::move(other.m_readOffsets);
                m_readCompSizes = std::move(other.m_readCompSizes);
                m_readMethods = std::move(other.m_readMethods);
                m_usedLibArchive = other.m_usedLibArchive;
                other.m_open = false;
            }
            return *this;
        }

        ~Archive()
        {
            if (m_open && m_mode == OpenMode::Write)
                close();
        }

        static Format formatFromName(StringView formatOrExt)
        {
            String s = String(formatOrExt.trimmed()).toLower();
            if (s.startsWith('.'))
                s = s.mid(1);
            if (s == "zip")
                return Format::Zip;
            if (s == "tar")
                return Format::Tar;
            if (s == "tar.gz" || s == "tgz")
                return Format::TarGz;
            return Format::Auto;
        }

        static String lastError()
        {
            return lastErrorStorage();
        }

        static bool pack(StringView archivePath, StringView sourcePath, Format format = Format::Auto)
        {
            lastErrorStorage().clear();
            const FileInfo srcInfo(sourcePath);
            if (!srcInfo.exists())
            {
                lastErrorStorage() = "Source path does not exist: " + String(sourcePath);
                return false;
            }

            Archive arc(archivePath, OpenMode::Write, format);
            if (!arc.isOpen())
            {
                lastErrorStorage() = arc.errorString();
                return false;
            }

            const bool ok = srcInfo.isDir() ? arc.addDirectory(String(), sourcePath, true)
                                            : arc.addFile(srcInfo.fileName(), sourcePath);

            if (!ok)
            {
                lastErrorStorage() = arc.errorString();
                arc.m_open = false;
                return false;
            }

            if (!arc.close())
            {
                lastErrorStorage() = arc.errorString();
                return false;
            }
            return true;
        }

        static bool pack(StringView archivePath, StringView sourcePath, StringView formatName)
        {
            const Format fmt = formatFromName(formatName);
            const String fmtNorm = String(formatName.trimmed()).toLower();
            if (fmt == Format::Auto && !fmtNorm.isEmpty() && fmtNorm != "auto")
            {
                lastErrorStorage() = "Unsupported archive format: " + String(formatName);
                return false;
            }
            return pack(archivePath, sourcePath, fmt);
        }

        static bool unpack(StringView archivePath, StringView destinationDir, Format format = Format::Auto)
        {
            lastErrorStorage().clear();
            Archive arc(archivePath, OpenMode::Read, format);
            if (!arc.isOpen())
            {
                lastErrorStorage() = arc.errorString();
                return false;
            }
            if (!arc.extractAll(destinationDir))
            {
                lastErrorStorage() = arc.errorString();
                return false;
            }
            return true;
        }

        static bool unpack(StringView archivePath, StringView destinationDir, StringView formatName)
        {
            const Format fmt = formatFromName(formatName);
            const String fmtNorm = String(formatName.trimmed()).toLower();
            if (fmt == Format::Auto && !fmtNorm.isEmpty() && fmtNorm != "auto")
            {
                lastErrorStorage() = "Unsupported archive format: " + String(formatName);
                return false;
            }
            return unpack(archivePath, destinationDir, fmt);
        }

        void setFileName(String filePath)
        {
            if (m_open)
                close();
            m_filePath = std::move(filePath);
        }

        String fileName() const
        {
            return m_filePath;
        }

        bool open(OpenMode mode, Format format = Format::Auto)
        {
            if (m_filePath.isEmpty())
            {
                if (mode == OpenMode::Write)
                {
                    const Format effective = (format == Format::Auto) ? m_format : format;
                    return open(effective);
                }
                m_errorString = "Archive file path is empty";
                return false;
            }
            const String pathCopy = m_filePath;
            return open(pathCopy, mode, format);
        }

        bool open(StringView filePath, OpenMode mode = OpenMode::Read, Format format = Format::Auto)
        {
            resetState();
            m_filePath = String(filePath);
            m_mode = mode;

            if (mode == OpenMode::Write)
            {
                Format effective = (format == Format::Auto) ? detectFormatFromPath(m_filePath) : format;
                if (effective == Format::Auto)
                    effective = Format::Zip;
                m_format = effective;
                m_open = true;
                return true;
            }

            File f(m_filePath);
            if (!f.open(File::ReadOnly))
            {
                m_errorString = "Cannot open archive file: " + m_filePath;
                return false;
            }
            const ByteArray rawBytes = f.readBytes();
            f.close();

            if (rawBytes.isEmpty())
            {
                m_errorString = "Archive file is empty: " + m_filePath;
                return false;
            }

            return openFromBytes(rawBytes, format, m_filePath);
        }

        bool open(const ByteArray& archiveData, Format format = Format::Auto)
        {
            resetState();
            m_mode = OpenMode::Read;
            if (archiveData.isEmpty())
            {
                m_errorString = "Archive data is empty";
                return false;
            }
            return openFromBytes(archiveData, format, String());
        }

        bool open(Format format)
        {
            resetState();
            m_mode = OpenMode::Write;
            m_format = (format == Format::Auto) ? Format::Zip : format;
            m_open = true;
            return true;
        }

        bool isOpen() const noexcept
        {
            return m_open;
        }

        Format format() const noexcept
        {
            return m_format;
        }

        String errorString() const
        {
            return m_errorString;
        }

        static constexpr uint64 kDefaultMaxUnpackedSize = 256ULL * 1024ULL * 1024ULL;

        static void setDefaultMaxUnpackedSize(uint64 maxBytes) noexcept
        {
            defaultMaxUnpackedSizeStorage().store(maxBytes, std::memory_order_relaxed);
        }

        static uint64 defaultMaxUnpackedSize() noexcept
        {
            return defaultMaxUnpackedSizeStorage().load(std::memory_order_relaxed);
        }

        void setMaxUnpackedSize(uint64 maxBytes) noexcept
        {
            m_maxUnpackedSize = maxBytes;
        }

        uint64 maxUnpackedSize() const noexcept
        {
            return m_maxUnpackedSize;
        }

        void setCancelToken(CancelToken token) noexcept
        {
            m_cancelToken = std::move(token);
        }

        CancelToken cancelToken() const noexcept
        {
            return m_cancelToken;
        }

        bool isCanceled() const noexcept
        {
            return m_wasCanceled || m_cancelToken.isCanceled();
        }

        bool close()
        {
            if (!m_open)
                return true;

            bool ok = true;
            if (m_mode == OpenMode::Write && m_cancelToken.isCanceled())
            {
                m_wasCanceled = true;
                m_errorString = "Archive write canceled";
                ok = false;
            }
            else if (m_mode == OpenMode::Write && !m_filePath.isEmpty())
            {
                const ByteArray serialized = toByteArray();
                File outFile(m_filePath);
                if (!outFile.open(File::WriteOnly) || !outFile.writeBytes(serialized))
                {
                    m_errorString = "Failed to write archive to: " + m_filePath;
                    ok = false;
                }
                else
                {
                    outFile.close();
                }
            }

            m_open = false;
            m_writeEntries.clear();
            m_readEntries.clear();
            m_readStorage.clear();
            m_readOffsets.clear();
            m_readCompSizes.clear();
            m_readMethods.clear();
            m_usedLibArchive = false;
            return ok;
        }

        bool addData(StringView entryName, ByteArray data, const DateTime& modified = DateTime::now())
        {
            if (!m_open || m_mode != OpenMode::Write)
            {
                m_errorString = "Archive is not open for writing";
                return false;
            }
            const String clean = normalizePath(entryName, false);
            if (clean.isEmpty())
            {
                m_errorString = "Entry name cannot be empty";
                return false;
            }
            if (!isSafeRelativePath(clean))
            {
                m_errorString = "Unsafe entry path: " + String(entryName);
                return false;
            }

            WriteEntry e;
            e.filePath = clean;
            e.data = std::move(data);
            e.mode = 0644u;
            e.isDir = false;
            e.lastModified = modified.isValid() ? modified : DateTime::now();
            m_writeEntries.push_back(std::move(e));
            return true;
        }

        bool addFile(StringView sourceFilePath)
        {
            const FileInfo info(sourceFilePath);
            return addFile(info.fileName(), sourceFilePath);
        }

        bool addFile(StringView entryName, StringView sourceFilePath)
        {
            if (!m_open || m_mode != OpenMode::Write)
            {
                m_errorString = "Archive is not open for writing";
                return false;
            }
            const FileInfo info(sourceFilePath);
            if (!info.exists() || !info.isFile())
            {
                m_errorString = "Source file not found: " + String(sourceFilePath);
                return false;
            }
            File f(sourceFilePath);
            if (!f.open(File::ReadOnly))
            {
                m_errorString = "Cannot read source file: " + String(sourceFilePath);
                return false;
            }
            ByteArray content = f.readBytes();
            f.close();
            return addData(entryName, std::move(content), info.lastModified());
        }

        bool addDirectory(StringView dirName, const DateTime& modified = DateTime::now())
        {
            if (!m_open || m_mode != OpenMode::Write)
            {
                m_errorString = "Archive is not open for writing";
                return false;
            }
            const String clean = normalizePath(dirName, true);
            if (clean.isEmpty())
            {
                m_errorString = "Directory entry name cannot be empty";
                return false;
            }

            WriteEntry e;
            e.filePath = clean;
            e.mode = 0755u;
            e.isDir = true;
            e.lastModified = modified.isValid() ? modified : DateTime::now();
            m_writeEntries.push_back(std::move(e));
            return true;
        }

        bool addDirectory(StringView entryPrefix, StringView sourceDirPath, bool includeHidden = true)
        {
            if (!m_open || m_mode != OpenMode::Write)
            {
                m_errorString = "Archive is not open for writing";
                return false;
            }
            const FileInfo rootInfo(sourceDirPath);
            if (!rootInfo.exists() || !rootInfo.isDir())
            {
                m_errorString = "Source directory not found: " + String(sourceDirPath);
                return false;
            }

            String basePrefix = normalizePath(entryPrefix, false);
            while (basePrefix.endsWith('/'))
                basePrefix.chop(1);

            if (!basePrefix.isEmpty())
                addDirectory(basePrefix, rootInfo.lastModified());

            return addDirectoryRecursive(basePrefix, String(sourceDirPath), includeHidden);
        }

        ByteArray toByteArray() const
        {
            if (m_mode != OpenMode::Write)
                return {};
            if (m_format == Format::Tar)
                return buildTarBytes();
            if (m_format == Format::TarGz)
                return buildTarBytes().compressed(CompressionFormat::Gzip);
            return buildZipBytes();
        }

        sizetype count() const noexcept
        {
            return m_readEntries.size();
        }

        sizetype entryCount() const noexcept
        {
            return m_mode == OpenMode::Write ? m_writeEntries.size() : m_readEntries.size();
        }

        StringList entryList() const
        {
            StringList names;
            for (const auto& entry : m_readEntries)
                names.append(entry.filePath);
            return names;
        }

        List<ArchiveEntryInfo> entryInfoList() const
        {
            return m_readEntries;
        }

        ArchiveEntryRange<> entryViews() const & noexcept
        {
            if (!m_open || m_mode != OpenMode::Read)
                return ArchiveEntryRange<>(nullptr, 0);
            return ArchiveEntryRange<>(this, m_readEntries.size());
        }

        ArchiveEntryRange<> entryViews() &&
        {
            auto owned = std::make_shared<Archive>(std::move(*this));
            const Archive* rawPtr = owned.get();
            const std::size_t count = (rawPtr->m_open && rawPtr->m_mode == OpenMode::Read)
                                          ? rawPtr->m_readEntries.size()
                                          : 0u;
            return ArchiveEntryRange<>(
                rawPtr,
                count,
                Detail::AllTextPassPred{},
                Detail::AllTextPassPred{},
                ArchiveDetail::NoSkipEntryPred{},
                static_cast<sizetype>(-1),
                0,
                std::move(owned)
            );
        }

        bool contains(StringView entryPath) const
        {
            return findEntryIndex(entryPath) >= 0;
        }

        ByteArray read(StringView entryPath) const
        {
            const int idx = findEntryIndex(entryPath);
            if (idx < 0)
                return {};
            const auto i = static_cast<std::size_t>(idx);
            if (m_readEntries[i].isDir)
                return {};

            if (m_usedLibArchive || m_format == Format::Tar || m_format == Format::TarGz)
            {
                return ByteArray(m_readStorage.constData() + m_readOffsets[i], m_readEntries[i].uncompressedSize);
            }
            return extractZipEntryBytes(i);
        }

        ByteArray fileData(StringView entryPath) const
        {
            return read(entryPath);
        }

        bool extract(StringView entryPath, StringView destinationDir) const
        {
            if (!m_open || m_mode != OpenMode::Read)
                return false;
            const int idx = findEntryIndex(entryPath);
            if (idx < 0)
                return false;
            const String destRoot = destinationDir.isEmpty() ? String(".") : String(destinationDir);
            if (!Dir().mkpath(destRoot))
                return false;
            return extractEntryByIndex(static_cast<std::size_t>(idx), destRoot);
        }

        bool extractAll(StringView destinationDir) const
        {
            if (!m_open || m_mode != OpenMode::Read)
                return false;
            const String destRoot = destinationDir.isEmpty() ? String(".") : String(destinationDir);
            if (!Dir().mkpath(destRoot))
                return false;
            uint64 totalExtracted = 0;
            for (std::size_t i = 0; i < m_readEntries.size(); ++i)
            {
                if (m_cancelToken.isCanceled())
                {
                    const_cast<Archive*>(this)->m_wasCanceled = true;
                    const_cast<Archive*>(this)->m_errorString = "Archive extraction canceled";
                    return false;
                }
                if (m_maxUnpackedSize > 0 && (m_readEntries[i].uncompressedSize > m_maxUnpackedSize ||
                                              totalExtracted > m_maxUnpackedSize - m_readEntries[i].uncompressedSize))
                {
                    return false;
                }
                if (!extractEntryByIndex(i, destRoot))
                    return false;
                totalExtracted += m_readEntries[i].uncompressedSize;
            }
            return true;
        }

    private:
        struct WriteEntry
        {
            String filePath;
            ByteArray data;
            uint32 mode = 0644u;
            bool isDir = false;
            DateTime lastModified;
        };

        static String& lastErrorStorage()
        {
            thread_local String err;
            return err;
        }

        void resetState()
        {
            m_open = false;
            m_mode = OpenMode::Read;
            m_format = Format::Auto;
            m_filePath.clear();
            m_errorString.clear();
            m_writeEntries.clear();
            m_readEntries.clear();
            m_readStorage.clear();
            m_readOffsets.clear();
            m_readCompSizes.clear();
            m_readMethods.clear();
            m_usedLibArchive = false;
        }

        static String normalizePath(StringView rawPath, bool forceTrailingSlash)
        {
            String p(rawPath);
            p.replace("\\", "/");
            while (p.startsWith('/'))
                p = p.mid(1);
            if (forceTrailingSlash && !p.isEmpty() && !p.endsWith('/'))
                p += "/";
            return p;
        }

        static bool isSafeRelativePath(StringView entryPath)
        {
            if (entryPath.isEmpty() || entryPath.startsWith('/') || entryPath.startsWith('\\'))
                return false;
            if (entryPath.contains('\0'))
                return false;
            if (entryPath.size() >= 2 && entryPath[1] == ':')
                return false;

            String normalized(entryPath);
            normalized.replace("\\", "/");
            const StringList parts = normalized.split('/', String::SkipEmptyParts);
            for (const auto& part : parts)
            {
                if (part == "..")
                    return false;
            }
            return true;
        }

        static Format detectFormatFromPath(const String& filePath)
        {
            const String lower = filePath.toLower();
            if (lower.endsWith(".zip"))
                return Format::Zip;
            if (lower.endsWith(".tar.gz") || lower.endsWith(".tgz"))
                return Format::TarGz;
            if (lower.endsWith(".tar"))
                return Format::Tar;
            return Format::Auto;
        }

        static Format detectFormatFromData(ByteArrayView data) noexcept
        {
            const uint8* bytes = data.bytesData();
            if (!bytes)
                return Format::Auto;

            if (data.size() >= 4)
            {
                const uint8 b0 = bytes[0];
                const uint8 b1 = bytes[1];
                const uint8 b2 = bytes[2];
                const uint8 b3 = bytes[3];
                if (b0 == 0x50u && b1 == 0x4Bu &&
                    ((b2 == 0x03u && b3 == 0x04u) || (b2 == 0x05u && b3 == 0x06u) || (b2 == 0x07u && b3 == 0x08u)))
                {
                    return Format::Zip;
                }
                if (b0 == 0x1Fu && b1 == 0x8Bu)
                    return Format::TarGz;
            }
            if (data.size() >= 512)
            {
                if (std::memcmp(bytes + 257, "ustar", 5) == 0)
                    return Format::Tar;

                uint32 expectedSum = 0;
                for (std::size_t i = 148; i < 156; ++i)
                {
                    const char c = data[i];
                    if (c >= '0' && c <= '7')
                        expectedSum = (expectedSum << 3u) | static_cast<uint32>(c - '0');
                }
                if (expectedSum > 0)
                {
                    uint32 actualSum = 0;
                    for (std::size_t i = 0; i < 512; ++i)
                    {
                        actualSum += (i >= 148 && i < 156) ? static_cast<unsigned char>(' ') : bytes[i];
                    }
                    if (actualSum == expectedSum)
                        return Format::Tar;
                }

                bool allZero = true;
                for (std::size_t i = 0; i < 512; ++i)
                {
                    if (bytes[i] != 0u)
                    {
                        allZero = false;
                        break;
                    }
                }
                if (allZero)
                    return Format::Tar;
            }
            return Format::Auto;
        }

        int findEntryIndex(StringView entryPath) const
        {
            const String target = normalizePath(entryPath, false);
            for (std::size_t i = 0; i < m_readEntries.size(); ++i)
            {
                if (m_readEntries[i].filePath == target || m_readEntries[i].filePath == entryPath)
                    return static_cast<int>(i);
            }
            return -1;
        }

        static bool isSubPathOf(const String& child, const String& root)
        {
            std::error_code ecRoot;
            std::error_code ecChild;
            const auto weakRoot = std::filesystem::weakly_canonical(std::filesystem::path(root.toStdStringView()), ecRoot);
            const auto weakChild = std::filesystem::weakly_canonical(std::filesystem::path(child.toStdStringView()), ecChild);
            const String canonRoot = !ecRoot ? String(weakRoot.generic_string()) : FileInfo(root).absoluteFilePath();
            const String canonChild = !ecChild ? String(weakChild.generic_string())
                                               : FileInfo(child).absoluteFilePath();
            if (canonRoot.isEmpty() || canonChild.isEmpty())
                return false;
            if (canonChild == canonRoot)
                return true;
            const String prefix = canonRoot.endsWith('/') ? canonRoot : (canonRoot + "/");
            return canonChild.startsWith(prefix.toStdStringView());
        }

        bool extractEntryByIndex(std::size_t idx, const String& destRoot) const
        {
            const auto& entry = m_readEntries[idx];
            if (!isSafeRelativePath(entry.filePath))
                return false;

            String fullOutPath = destRoot;
            if (!fullOutPath.endsWith('/') && !fullOutPath.endsWith('\\'))
                fullOutPath += "/";
            fullOutPath += entry.filePath;

            if (!isSubPathOf(fullOutPath, destRoot))
                return false;

            if (entry.isDir)
            {
                if (!Dir().mkpath(fullOutPath))
                    return false;
                return isSubPathOf(fullOutPath, destRoot);
            }

            const FileInfo outInfo(fullOutPath);
            const String parentDir = outInfo.dirPath();
            if (!parentDir.isEmpty())
            {
                if (!isSubPathOf(parentDir, destRoot))
                    return false;
                if (!Dir().mkpath(parentDir))
                    return false;
                if (!isSubPathOf(parentDir, destRoot))
                    return false;
            }

            if (outInfo.isSymLink())
                return false;

            const ByteArray content = read(entry.filePath);
            if (entry.uncompressedSize > 0 && content.size() != entry.uncompressedSize)
                return false;

            File outFile(fullOutPath);
            if (!outFile.open(File::WriteOnly))
                return false;
            if (!outFile.writeBytes(content))
                return false;
            outFile.close();
            return true;
        }

        bool addDirectoryRecursive(const String& currentPrefix, const String& currentDiskDir, bool includeHidden)
        {
            Dir dir(currentDiskDir);
            int filters = Dir::Files | Dir::Dirs | Dir::NoDotAndDotDot;
            if (includeHidden)
                filters |= Dir::Hidden;
            dir.setFilter(filters);
            dir.setSorting(Dir::Name | Dir::DirsFirst);

            const auto items = dir.entryInfoList();
            for (const auto& item : items)
            {
                if (m_cancelToken.isCanceled())
                {
                    m_wasCanceled = true;
                    m_errorString = "Archive creation canceled";
                    return false;
                }
                const String name = item.fileName();
                const String archiveChildPath = currentPrefix.isEmpty() ? name : (currentPrefix + "/" + name);
                if (item.isDir())
                {
                    addDirectory(archiveChildPath, item.lastModified());
                    if (!addDirectoryRecursive(archiveChildPath, item.filePath(), includeHidden))
                        return false;
                }
                else if (item.isFile())
                {
                    if (!addFile(archiveChildPath, item.filePath()))
                        return false;
                }
            }
            return true;
        }

        bool openFromBytes(const ByteArray& rawBytes, Format requestedFormat, const String& pathHint)
        {
            Format effective = requestedFormat;
            if (effective == Format::Auto)
                effective = detectFormatFromData(rawBytes);
            if (effective == Format::Auto && !pathHint.isEmpty())
                effective = detectFormatFromPath(pathHint);

#ifdef KITE_ENABLE_LIBARCHIVE
            if (effective == Format::Auto)
            {
                if (parseWithLibArchive(rawBytes))
                {
                    m_open = true;
                    return true;
                }
                if (!m_errorString.isEmpty())
                    return false;
            }
#endif

            if (effective == Format::Zip && parseZipBytes(rawBytes))
            {
                m_format = Format::Zip;
                m_open = true;
                return true;
            }
            if (effective == Format::Tar && parseTarBytes(rawBytes))
            {
                m_format = Format::Tar;
                m_open = true;
                return true;
            }
            if (effective == Format::TarGz)
            {
                const std::size_t inflateLimit = (m_maxUnpackedSize > 0)
                                                     ? static_cast<std::size_t>(std::min<uint64>(
                                                           m_maxUnpackedSize, std::numeric_limits<std::size_t>::max()
                                                       ))
                                                     : CompressionDetail::kDefaultMaxUncompressedSize;
                const ByteArray tarRaw = rawBytes.uncompressed(CompressionFormat::Gzip, inflateLimit);
                if (m_maxUnpackedSize > 0 && tarRaw.size() > m_maxUnpackedSize)
                {
                    m_errorString = "Decompressed TAR.GZ archive exceeds maxUnpackedSize limit";
                    return false;
                }
                if (!tarRaw.isEmpty() && parseTarBytes(tarRaw))
                {
                    m_format = Format::TarGz;
                    m_open = true;
                    return true;
                }
            }

#ifdef KITE_ENABLE_LIBARCHIVE
            if (requestedFormat == Format::Auto && parseWithLibArchive(rawBytes))
            {
                m_open = true;
                return true;
            }
#endif

            if (m_errorString.isEmpty())
                m_errorString = "Unrecognized or corrupted archive format";
            return false;
        }
#ifdef KITE_ENABLE_LIBARCHIVE
        bool parseWithLibArchive(const ByteArray& rawBytes)
        {
            struct archive* a = archive_read_new();
            if (!a)
                return false;

            archive_read_support_filter_all(a);
            archive_read_support_format_all(a);

            if (archive_read_open_memory(a, rawBytes.constData(), rawBytes.size()) != ARCHIVE_OK)
            {
                archive_read_free(a);
                return false;
            }

            List<ArchiveEntryInfo> entries;
            List<std::size_t> offsets;
            ByteArray flatStorage;

            struct archive_entry* entry = nullptr;
            while (archive_read_next_header(a, &entry) == ARCHIVE_OK)
            {
                const char* rawName = archive_entry_pathname(entry);
                if (!rawName || *rawName == '\0')
                {
                    archive_read_data_skip(a);
                    continue;
                }

                const String rawPathStr(rawName);
                if (!isSafeRelativePath(rawPathStr))
                {
                    archive_read_free(a);
                    m_errorString = "Unsafe or absolute entry path rejected: " + rawPathStr;
                    return false;
                }

                const mode_t fileType = archive_entry_filetype(entry);
                if (fileType == AE_IFLNK || archive_entry_hardlink(entry) != nullptr ||
                    (fileType != AE_IFDIR && fileType != AE_IFREG && fileType != 0))
                {
                    archive_read_data_skip(a);
                    continue;
                }

                const bool isDir = (fileType == AE_IFDIR);
                String cleanPath = normalizePath(rawPathStr, isDir);
                if (cleanPath.isEmpty())
                {
                    archive_read_data_skip(a);
                    continue;
                }

                ArchiveEntryInfo info;
                info.filePath = std::move(cleanPath);
                info.isDir = isDir;
                info.mode = static_cast<uint32>(archive_entry_perm(entry));
                if (archive_entry_mtime_is_set(entry))
                    info.lastModified = DateTime::fromUnixTimestamp(static_cast<int64>(archive_entry_mtime(entry)));

                const std::size_t startOffset = flatStorage.size();
                if (!isDir)
                {
                    Array<char, 16384> buf{};
                    while (true)
                    {
                        const la_ssize_t r = archive_read_data(a, buf.data(), buf.size());
                        if (r < 0)
                        {
                            archive_read_free(a);
                            return false;
                        }
                        if (r == 0)
                            break;
                        if (m_maxUnpackedSize > 0 &&
                            flatStorage.size() + static_cast<std::size_t>(r) > m_maxUnpackedSize)
                        {
                            archive_read_free(a);
                            m_errorString = "Unpacked archive size exceeds maxUnpackedSize limit";
                            return false;
                        }
                        flatStorage.append(buf.data(), static_cast<std::size_t>(r));
                    }
                }
                else
                {
                    archive_read_data_skip(a);
                }

                info.uncompressedSize = flatStorage.size() - startOffset;
                info.compressedSize = info.uncompressedSize;
                entries.append(std::move(info));
                offsets.append(startOffset);
            }

            archive_read_free(a);
            if (entries.isEmpty())
                return false;

            m_readEntries = std::move(entries);
            m_readOffsets = std::move(offsets);
            m_readStorage = std::move(flatStorage);
            m_usedLibArchive = true;
            return true;
        }
#endif

        static void putU16(List<uint8>& out, uint16 v)
        {
            out.append(static_cast<uint8>(v & 0xFFu));
            out.append(static_cast<uint8>((v >> 8) & 0xFFu));
        }

        static void putU32(List<uint8>& out, uint32 v)
        {
            out.append(static_cast<uint8>(v & 0xFFu));
            out.append(static_cast<uint8>((v >> 8) & 0xFFu));
            out.append(static_cast<uint8>((v >> 16) & 0xFFu));
            out.append(static_cast<uint8>((v >> 24) & 0xFFu));
        }

        static uint16 getU16(Span<const uint8> s, std::size_t off) noexcept
        {
            return static_cast<uint16>(s[off] | (s[off + 1] << 8));
        }

        static uint32 getU32(Span<const uint8> s, std::size_t off) noexcept
        {
            return static_cast<uint32>(s[off]) | (static_cast<uint32>(s[off + 1]) << 8) |
                   (static_cast<uint32>(s[off + 2]) << 16) | (static_cast<uint32>(s[off + 3]) << 24);
        }

        static void encodeDosDateTime(const DateTime& dt, uint16& dosTime, uint16& dosDate) noexcept
        {
            const DateTime t = dt.isValid() ? dt : DateTime::now();
            const int y = std::max(1980, t.year()) - 1980;
            dosDate = static_cast<uint16>(((y & 0x7F) << 9) | ((t.month() & 0x0F) << 5) | (t.day() & 0x1F));
            dosTime = static_cast<uint16>(
                ((t.hour() & 0x1F) << 11) | ((t.minute() & 0x3F) << 5) | ((t.second() / 2) & 0x1F)
            );
        }

        static DateTime decodeDosDateTime(uint16 dosTime, uint16 dosDate)
        {
            const int year = ((dosDate >> 9) & 0x7F) + 1980;
            const int month = std::max(1, (dosDate >> 5) & 0x0F);
            const int day = std::max(1, dosDate & 0x1F);
            const int hour = (dosTime >> 11) & 0x1F;
            const int min = (dosTime >> 5) & 0x3F;
            const int sec = (dosTime & 0x1F) * 2;
            return DateTime::fromComponents(year, month, day, hour, min, sec);
        }

        ByteArray buildZipBytes() const
        {
            struct CentralRecord
            {
                String name;
                uint32 crc32 = 0;
                uint32 compSize = 0;
                uint32 uncompSize = 0;
                uint16 method = 0;
                uint16 dosTime = 0;
                uint16 dosDate = 0;
                uint32 extAttr = 0;
                uint32 localOffset = 0;
            };

            List<uint8> out;
            List<CentralRecord> records;
            records.reserve(m_writeEntries.size());

            for (const auto& e : m_writeEntries)
            {
                CentralRecord rec;
                rec.name = e.filePath;
                rec.uncompSize = static_cast<uint32>(e.data.size());
                encodeDosDateTime(e.lastModified, rec.dosTime, rec.dosDate);
                rec.extAttr = e.isDir ? 0x10u : 0x20u;
                rec.localOffset = static_cast<uint32>(out.size());

                ByteArray payload;
                if (!e.isDir && !e.data.isEmpty())
                {
                    Span<const uint8> rawSpan(e.data.constData(), e.data.size());
                    rec.crc32 = CompressionDetail::crc32(rawSpan);

                    const ByteArray deflated = e.data.compressed(CompressionFormat::Deflate);
                    if (!deflated.isEmpty() && deflated.size() < e.data.size())
                    {
                        rec.method = 8u;
                        payload = deflated;
                    }
                    else
                    {
                        rec.method = 0u;
                        payload = e.data;
                    }
                }
                rec.compSize = static_cast<uint32>(payload.size());

                putU32(out, 0x04034B50u);
                putU16(out, 20u);
                putU16(out, 0x0800u);
                putU16(out, rec.method);
                putU16(out, rec.dosTime);
                putU16(out, rec.dosDate);
                putU32(out, rec.crc32);
                putU32(out, rec.compSize);
                putU32(out, rec.uncompSize);
                putU16(out, static_cast<uint16>(rec.name.size()));
                putU16(out, 0u);
                const StringView nameView(rec.name);
                out.insert(out.end(), nameView.begin(), nameView.end());
                if (!payload.isEmpty())
                {
                    const auto* p = payload.constData();
                    out.insert(out.end(), p, p + payload.size());
                }

                records.append(std::move(rec));
            }

            const auto cdOffset = static_cast<uint32>(out.size());
            for (const auto& rec : records)
            {
                putU32(out, 0x02014B50u);
                putU16(out, 20u);
                putU16(out, 20u);
                putU16(out, 0x0800u);
                putU16(out, rec.method);
                putU16(out, rec.dosTime);
                putU16(out, rec.dosDate);
                putU32(out, rec.crc32);
                putU32(out, rec.compSize);
                putU32(out, rec.uncompSize);
                putU16(out, static_cast<uint16>(rec.name.size()));
                putU16(out, 0u);
                putU16(out, 0u);
                putU16(out, 0u);
                putU16(out, 0u);
                putU32(out, rec.extAttr);
                putU32(out, rec.localOffset);
                const StringView nameView(rec.name);
                out.insert(out.end(), nameView.begin(), nameView.end());
            }

            const auto cdSize = static_cast<uint32>(out.size()) - cdOffset;
            putU32(out, 0x06054B50u);
            putU16(out, 0u);
            putU16(out, 0u);
            putU16(out, static_cast<uint16>(records.size()));
            putU16(out, static_cast<uint16>(records.size()));
            putU32(out, cdSize);
            putU32(out, cdOffset);
            putU16(out, 0u);

            return ByteArray(out.data(), out.size());
        }

        bool parseZipBytes(const ByteArray& zipData)
        {
            if (zipData.size() < 22)
                return false;

            Span<const uint8> s(zipData.constData(), zipData.size());

            const std::size_t minSearch = (s.size() > 65557) ? (s.size() - 65557) : 0;
            std::size_t eocdPos = StringView::npos;
            for (std::size_t i = s.size() - 22 + 1; i > minSearch; --i)
            {
                const std::size_t pos = i - 1;
                if (getU32(s, pos) == 0x06054B50u)
                {
                    eocdPos = pos;
                    break;
                }
            }
            if (eocdPos == StringView::npos)
                return false;

            const uint16 totalEntries = getU16(s, eocdPos + 10);
            const uint32 cdSize = getU32(s, eocdPos + 12);
            const uint32 cdOffset = getU32(s, eocdPos + 16);
            if (static_cast<std::size_t>(cdOffset) + static_cast<std::size_t>(cdSize) > eocdPos)
                return false;

            m_readStorage = zipData;
            std::size_t pos = cdOffset;
            for (uint16 idx = 0; idx < totalEntries; ++idx)
            {
                if (pos + 46 > s.size() || getU32(s, pos) != 0x02014B50u)
                    return false;

                ArchiveEntryInfo info;
                const uint16 method = getU16(s, pos + 10);
                const uint16 dosTime = getU16(s, pos + 12);
                const uint16 dosDate = getU16(s, pos + 14);
                info.lastModified = decodeDosDateTime(dosTime, dosDate);
                info.crc32 = getU32(s, pos + 16);
                info.compressedSize = getU32(s, pos + 20);
                info.uncompressedSize = getU32(s, pos + 24);
                const uint16 nameLen = getU16(s, pos + 28);
                const uint16 extraLen = getU16(s, pos + 30);
                const uint16 commentLen = getU16(s, pos + 32);
                const uint32 extAttr = getU32(s, pos + 38);
                const uint32 localOffset = getU32(s, pos + 42);

                if (pos + 46 + nameLen + extraLen + commentLen > s.size())
                    return false;

                info.filePath = String(reinterpret_cast<const char*>(s.data() + pos + 46), nameLen);
                info.isDir = info.filePath.endsWith('/') || ((extAttr & 0x10u) != 0u);

                m_readEntries.append(std::move(info));
                m_readOffsets.append(localOffset);
                m_readCompSizes.append(m_readEntries.last().compressedSize);
                m_readMethods.append(method);
                pos += 46 + nameLen + extraLen + commentLen;
            }
            return true;
        }

        ByteArray extractZipEntryBytes(std::size_t i) const
        {
            const auto& info = m_readEntries[i];
            Span<const uint8> s(m_readStorage.constData(), m_readStorage.size());

            const std::size_t localOff = m_readOffsets[i];
            if (localOff + 30 > s.size() || getU32(s, localOff) != 0x04034B50u)
                return {};

            const uint16 localNameLen = getU16(s, localOff + 26);
            const uint16 localExtraLen = getU16(s, localOff + 28);
            const std::size_t dataStart = localOff + 30 + localNameLen + localExtraLen;
            const std::size_t compSize = m_readCompSizes[i];
            if (dataStart + compSize > s.size())
                return {};

            if (m_maxUnpackedSize > 0 && info.uncompressedSize > m_maxUnpackedSize)
                return {};

            const ByteArray compSlice(s.data() + dataStart, compSize);

            const std::size_t inflateLimit = (m_maxUnpackedSize > 0)
                                                 ? static_cast<std::size_t>(std::min<uint64>(
                                                       m_maxUnpackedSize, std::numeric_limits<std::size_t>::max()
                                                   ))
                                                 : CompressionDetail::kDefaultMaxUncompressedSize;
            ByteArray result;
            if (m_readMethods[i] == 0u)
                result = compSlice;
            else if (m_readMethods[i] == 8u)
                result = compSlice.uncompressed(CompressionFormat::Deflate, inflateLimit);
            else
                return {};

            if (result.size() != info.uncompressedSize)
                return {};

            Span<const uint8> resSpan(result.constData(), result.size());
            if (CompressionDetail::crc32(resSpan) != info.crc32)
                return {};

            return result;
        }

        static void writeOctal(char* dst, std::size_t fieldLen, uint64 value) noexcept
        {
            std::memset(dst, 0, fieldLen);
            if (fieldLen <= 1)
                return;
            const std::size_t digits = fieldLen - 1;
            for (std::size_t i = digits; i > 0; --i)
            {
                dst[i - 1] = static_cast<char>('0' + (value & 7u));
                value >>= 3u;
            }
            dst[digits] = '\0';
        }

        static uint64 parseOctal(const char* src, std::size_t fieldLen) noexcept
        {
            uint64 result = 0;
            std::size_t i = 0;
            while (i < fieldLen && (src[i] == ' ' || src[i] == '\0'))
                ++i;
            while (i < fieldLen && src[i] >= '0' && src[i] <= '7')
            {
                result = (result << 3u) | static_cast<uint64>(src[i] - '0');
                ++i;
            }
            return result;
        }

        static bool splitUstarPath(const String& fullPath, StringView& outName, StringView& outPrefix) noexcept
        {
            const StringView sv(fullPath);
            if (sv.size() <= 100)
            {
                outPrefix = {};
                outName = sv;
                return true;
            }
            if (sv.size() > 256)
                return false;

            const std::size_t minSlashPos = sv.size() - 101;
            const std::size_t maxSlashPos = std::min<std::size_t>(155, sv.size() - 2);
            for (std::size_t pos = maxSlashPos + 1; pos > minSlashPos; --pos)
            {
                const std::size_t slash = pos - 1;
                if (sv[slash] == '/')
                {
                    const StringView prefix = sv.sliced(0, slash);
                    const StringView name = sv.sliced(slash + 1);
                    if (prefix.size() <= 155 && !name.isEmpty() && name.size() <= 100)
                    {
                        outPrefix = prefix;
                        outName = name;
                        return true;
                    }
                }
            }
            return false;
        }

        static void writeTarHeaderBlock(uint8* dst, const WriteEntry& entry)
        {
            char* hdr = reinterpret_cast<char*>(dst);
            std::memset(hdr, 0, 512u);

            StringView namePart;
            StringView prefixPart;
            if (!splitUstarPath(entry.filePath, namePart, prefixPart))
            {
                prefixPart = {};
                namePart = StringView(entry.filePath).sliced(0, 100);
            }

            std::memcpy(hdr + 0, namePart.data(), namePart.size());
            writeOctal(hdr + 100, 8, entry.isDir ? 0755u : (entry.mode & 07777u));
            writeOctal(hdr + 108, 8, 0u);
            writeOctal(hdr + 116, 8, 0u);
            writeOctal(hdr + 124, 12, entry.isDir ? 0u : entry.data.size());
            const DateTime dt = entry.lastModified.isValid() ? entry.lastModified : DateTime::now();
            const int64 unixTs = std::max<int64>(0, dt.toUnixTimestamp());
            writeOctal(hdr + 136, 12, static_cast<uint64>(unixTs));
            std::memset(hdr + 148, ' ', 8);
            hdr[156] = entry.isDir ? '5' : '0';
            std::memcpy(hdr + 257, "ustar", 5);
            hdr[262] = '\0';
            hdr[263] = '0';
            hdr[264] = '0';
            if (!prefixPart.isEmpty())
                std::memcpy(hdr + 345, prefixPart.data(), prefixPart.size());

            uint32 checksum = 0;
            for (std::size_t idx = 0; idx < 512u; ++idx)
                checksum += dst[idx];

            std::snprintf(hdr + 148, 7, "%06o", checksum);
            hdr[154] = '\0';
            hdr[155] = ' ';
        }

        ByteArray buildTarBytes() const
        {
            std::size_t totalSize = 1024u;
            for (const auto& entry : m_writeEntries)
            {
                totalSize += 512u;
                if (!entry.isDir && !entry.data.isEmpty())
                {
                    const std::size_t rem = entry.data.size() % 512u;
                    totalSize += entry.data.size() + (rem != 0 ? (512u - rem) : 0u);
                }
            }

            ByteArray out;
            out.resizeUninitialized(totalSize);
            uint8* cursor = out.data();

            for (const auto& entry : m_writeEntries)
            {
                writeTarHeaderBlock(cursor, entry);
                cursor += 512u;
                if (!entry.isDir && !entry.data.isEmpty())
                {
                    std::memcpy(cursor, entry.data.constData(), entry.data.size());
                    cursor += entry.data.size();
                    const std::size_t rem = entry.data.size() % 512u;
                    if (rem != 0)
                    {
                        const std::size_t pad = 512u - rem;
                        std::memset(cursor, 0, pad);
                        cursor += pad;
                    }
                }
            }
            std::memset(cursor, 0, 1024u);
            return out;
        }

        bool parseTarBytes(const ByteArray& tarBytes)
        {
            if (tarBytes.size() < 512 || (tarBytes.size() % 512u) != 0)
                return false;

            const char* raw = ByteArrayView(tarBytes).data();
            const std::size_t totalSize = tarBytes.size();
            std::size_t pos = 0;

            while (pos + 512 <= totalSize)
            {
                const char* hdr = raw + pos;
                bool allZero = true;
                for (std::size_t i = 0; i < 512; ++i)
                {
                    if (hdr[i] != '\0')
                    {
                        allZero = false;
                        break;
                    }
                }
                if (allZero)
                    break;

                const uint32 expectedSum = static_cast<uint32>(parseOctal(hdr + 148, 8));
                uint32 actualSum = 0;
                for (std::size_t i = 0; i < 512; ++i)
                {
                    actualSum += (i >= 148 && i < 156) ? static_cast<unsigned char>(' ')
                                                       : static_cast<unsigned char>(hdr[i]);
                }
                if (actualSum != expectedSum)
                    return false;

                std::size_t nameLen = 0;
                while (nameLen < 100 && hdr[nameLen] != '\0')
                    ++nameLen;

                std::size_t prefixLen = 0;
                if (std::memcmp(hdr + 257, "ustar", 5) == 0)
                {
                    while (prefixLen < 155 && hdr[345 + prefixLen] != '\0')
                        ++prefixLen;
                }

                String fullPath;
                if (prefixLen > 0)
                {
                    fullPath = String(hdr + 345, prefixLen) + "/" + String(hdr, nameLen);
                }
                else
                {
                    fullPath = String(hdr, nameLen);
                }

                const uint32 mode = static_cast<uint32>(parseOctal(hdr + 100, 8));
                const uint64 size = parseOctal(hdr + 124, 12);
                const uint64 mtime = parseOctal(hdr + 136, 12);
                const char typeFlag = hdr[156];

                const std::size_t dataOffset = pos + 512;
                if (size > totalSize - dataOffset)
                    return false;
                const std::size_t paddedSize = ((size + 511u) / 512u) * 512u;
                if (paddedSize > totalSize - dataOffset)
                    return false;

                if (typeFlag == '0' || typeFlag == '\0' || typeFlag == '5')
                {
                    ArchiveEntryInfo info;
                    info.filePath = std::move(fullPath);
                    info.uncompressedSize = (typeFlag == '5') ? 0u : size;
                    info.compressedSize = info.uncompressedSize;
                    info.mode = mode;
                    info.isDir = (typeFlag == '5') || info.filePath.endsWith('/');
                    info.lastModified = DateTime::fromUnixTimestamp(static_cast<int64>(mtime));
                    m_readEntries.push_back(std::move(info));
                    m_readOffsets.push_back(dataOffset);
                }
                pos = dataOffset + paddedSize;
            }

            m_readStorage = tarBytes;
            return true;
        }

        bool m_open = false;
        OpenMode m_mode = OpenMode::Read;
        Format m_format = Format::Auto;
        String m_filePath;
        String m_errorString;

        List<WriteEntry> m_writeEntries;

        List<ArchiveEntryInfo> m_readEntries;
        ByteArray m_readStorage;
        List<std::size_t> m_readOffsets;
        List<std::size_t> m_readCompSizes;
        List<uint16> m_readMethods;
        bool m_usedLibArchive = false;
        static AtomicUInt64& defaultMaxUnpackedSizeStorage() noexcept
        {
            static AtomicUInt64 limit{kDefaultMaxUnpackedSize};
            return limit;
        }

        uint64 m_maxUnpackedSize = defaultMaxUnpackedSize();
        CancelToken m_cancelToken = CancelToken::none();
        bool m_wasCanceled = false;
    };

    struct Source
    {
        String path;
        String archivePrefix;

        explicit Source(String p, String prefix = {}) : path(std::move(p)), archivePrefix(std::move(prefix)) {}

        explicit Source(const char* p, const char* prefix = nullptr)
            : path(p ? p : ""), archivePrefix(prefix ? prefix : "")
        {
        }
    };

    struct Destination
    {
        String path;

        explicit Destination(String p) : path(std::move(p)) {}

        explicit Destination(const char* p) : path(p ? p : "") {}
    };

    struct Exclude
    {
        StringList patterns;
        Exclude() = default;

        explicit Exclude(String pattern)
        {
            patterns.append(std::move(pattern));
        }

        explicit Exclude(const char* pattern)
        {
            if (pattern && *pattern)
                patterns.append(pattern);
        }

        explicit Exclude(StringList list) : patterns(std::move(list)) {}

        Exclude(std::initializer_list<String> list) : patterns(list) {}
    };

    struct IncludeHidden
    {
        bool value = true;

        explicit constexpr IncludeHidden(bool include = true) noexcept : value(include) {}
    };

    struct MaxUnpackedSize
    {
        uint64 bytes = Archive::defaultMaxUnpackedSize();

        explicit MaxUnpackedSize(uint64 maxBytes) noexcept : bytes(maxBytes) {}
    };

    struct Prefix
    {
        String path;
    };

    struct ArchiveResult
    {
        bool ok = false;
        bool canceled = false;
        sizetype entryCount = 0;
        String errorString;

        explicit operator bool() const noexcept
        {
            return ok;
        }
    };

    namespace ArchiveDetail
    {
        struct PackOptions
        {
            List<Source> sources;
            StringList excludePatterns;
            String archivePrefix;
            bool includeHidden = true;
            Archive::Format format = Archive::Format::Auto;
            CancelToken cancelToken = CancelToken::none();
        };

        struct UnpackOptions
        {
            String destinationDir;
            Archive::Format format = Archive::Format::Auto;
            uint64 maxUnpackedSize = Archive::defaultMaxUnpackedSize();
            CancelToken cancelToken = CancelToken::none();
        };

        inline void applyPackOption(PackOptions& opts, Source&& v)
        {
            opts.sources.append(std::move(v));
        }

        inline void applyPackOption(PackOptions& opts, const Source& v)
        {
            opts.sources.append(v);
        }

        inline void applyPackOption(PackOptions& opts, const StringList& paths)
        {
            for (const auto& p : paths)
                opts.sources.append(Source{p});
        }

        inline void applyPackOption(PackOptions& opts, StringView path)
        {
            opts.sources.append(Source{path.toString()});
        }

        inline void applyPackOption(PackOptions& opts, const Exclude& v)
        {
            for (const auto& p : v.patterns)
                opts.excludePatterns.append(p);
        }

        inline void applyPackOption(PackOptions& opts, IncludeHidden v) noexcept
        {
            opts.includeHidden = v.value;
        }

        inline void applyPackOption(PackOptions& opts, Archive::Format fmt) noexcept
        {
            opts.format = fmt;
        }

        inline void applyPackOption(PackOptions& opts, const CancelToken& token) noexcept
        {
            opts.cancelToken = token;
        }

        inline void applyPackOption(PackOptions& opts, Prefix&& v)
        {
            opts.archivePrefix = std::move(v.path);
        }

        inline void applyPackOption(PackOptions& opts, const Prefix& v)
        {
            opts.archivePrefix = v.path;
        }

        inline void applyUnpackOption(UnpackOptions& opts, Destination&& v)
        {
            opts.destinationDir = std::move(v.path);
        }

        inline void applyUnpackOption(UnpackOptions& opts, const Destination& v)
        {
            opts.destinationDir = v.path;
        }

        inline void applyUnpackOption(UnpackOptions& opts, Archive::Format fmt) noexcept
        {
            opts.format = fmt;
        }

        inline void applyUnpackOption(UnpackOptions& opts, MaxUnpackedSize v) noexcept
        {
            opts.maxUnpackedSize = v.bytes;
        }

        inline void applyUnpackOption(UnpackOptions& opts, const CancelToken& token) noexcept
        {
            opts.cancelToken = token;
        }

        inline bool
        matchesExclude(const String& fileName, const String& relPath, const StringList& excludePatterns) noexcept
        {
            for (const auto& pat : excludePatterns)
            {
                if (pat.isEmpty())
                    continue;
                const StringView patView = pat.view();
                if (fileName.matchesWildcard(patView, CaseInsensitive) || relPath.matchesWildcard(patView, CaseInsensitive))
                    return true;
            }
            return false;
        }

        inline bool addFilteredDirectory(
            Archive& arc,
            const String& currentPrefix,
            const String& currentDiskDir,
            bool includeHidden,
            const StringList& excludePatterns,
            const CancelToken& cancelToken
        )
        {
            Dir dir(currentDiskDir);
            int filters = Dir::Files | Dir::Dirs | Dir::NoDotAndDotDot;
            if (includeHidden)
                filters |= Dir::Hidden;
            dir.setFilter(filters);
            dir.setSorting(Dir::Name | Dir::DirsFirst);

            for (const auto& item : dir.entryInfoList())
            {
                if (cancelToken.isCanceled())
                    return false;

                const String name = item.fileName();
                const String childPath = currentPrefix.isEmpty() ? name : (currentPrefix + "/" + name);
                if (matchesExclude(name, childPath, excludePatterns))
                    continue;

                if (item.isDir())
                {
                    arc.addDirectory(childPath, item.lastModified());
                    if (!addFilteredDirectory(
                            arc, childPath, item.filePath(), includeHidden, excludePatterns, cancelToken
                        ))
                        return false;
                }
                else if (item.isFile())
                {
                    if (!arc.addFile(childPath, item.filePath()))
                        return false;
                }
            }
            return true;
        }
    } // namespace ArchiveDetail

    /// @brief Declaratively packs files or directories into a ZIP, TAR, or TAR.GZ archive.
    ///
    /// @code
    /// auto res = Pack("backup.zip", Source{"data/"}, IncludeHidden{false});
    /// @endcode
    template <typename... Opts> inline ArchiveResult Pack(StringView archivePath, Opts&&... opts)
    {
        ArchiveDetail::PackOptions parsed;
        (ArchiveDetail::applyPackOption(parsed, std::forward<Opts>(opts)), ...);

        ArchiveResult res;
        if (parsed.cancelToken.isCanceled())
        {
            res.canceled = true;
            res.errorString = "Archive packing canceled";
            return res;
        }

        if (parsed.sources.isEmpty())
        {
            res.errorString = "No Source specified for Pack()";
            return res;
        }

        Archive arc(archivePath, Archive::OpenMode::Write, parsed.format);
        if (!arc.isOpen())
        {
            res.errorString = arc.errorString();
            return res;
        }
        arc.setCancelToken(parsed.cancelToken);

        for (const auto& src : parsed.sources)
        {
            if (parsed.cancelToken.isCanceled())
            {
                res.canceled = true;
                res.errorString = "Archive packing canceled";
                File::remove(archivePath);
                return res;
            }
            const FileInfo info(src.path);
            if (!info.exists())
            {
                res.errorString = "Source path does not exist: " + src.path;
                return res;
            }
            if (info.isDir())
            {
                if (!src.archivePrefix.isEmpty())
                    arc.addDirectory(src.archivePrefix, info.lastModified());
                if (!ArchiveDetail::addFilteredDirectory(
                        arc,
                        src.archivePrefix,
                        src.path,
                        parsed.includeHidden,
                        parsed.excludePatterns,
                        parsed.cancelToken
                    ))
                {
                    if (parsed.cancelToken.isCanceled())
                    {
                        res.canceled = true;
                        res.errorString = "Archive packing canceled";
                        File::remove(archivePath);
                    }
                    else
                    {
                        res.errorString = arc.errorString();
                    }
                    return res;
                }
            }
            else
            {
                const String entryName = src.archivePrefix.isEmpty() ? info.fileName() : src.archivePrefix;
                if (!ArchiveDetail::matchesExclude(info.fileName(), entryName, parsed.excludePatterns))
                {
                    if (!arc.addFile(entryName, src.path))
                    {
                        res.errorString = arc.errorString();
                        return res;
                    }
                }
            }
        }

        if (parsed.cancelToken.isCanceled())
        {
            res.canceled = true;
            res.errorString = "Archive packing canceled";
            File::remove(archivePath);
            return res;
        }

        const sizetype count = arc.entryCount();
        if (!arc.close())
        {
            res.errorString = arc.errorString();
            return res;
        }

        res.ok = true;
        res.entryCount = count;
        return res;
    }

    inline bool ArchiveEntryView::isValid() const noexcept
    {
        return m_archive != nullptr && m_archive->m_open && m_archive->m_mode == Archive::OpenMode::Read &&
               m_index < m_archive->m_readEntries.size();
    }

    inline StringView ArchiveEntryView::path() const noexcept
    {
        return isValid() ? StringView(m_archive->m_readEntries[m_index].filePath) : StringView{};
    }

    inline StringView ArchiveEntryView::name() const noexcept
    {
        StringView p = path();
        while (p.endsWith('/'))
            p.chop(1);
        const sizetype slash = p.lastIndexOf('/');
        return (slash == StringView::npos) ? p : p.sliced(slash + 1);
    }

    inline uint64 ArchiveEntryView::size() const noexcept
    {
        return isValid() ? m_archive->m_readEntries[m_index].uncompressedSize : 0u;
    }

    inline uint64 ArchiveEntryView::compressedSize() const noexcept
    {
        return isValid() ? m_archive->m_readEntries[m_index].compressedSize : 0u;
    }

    inline uint32 ArchiveEntryView::crc32() const noexcept
    {
        return isValid() ? m_archive->m_readEntries[m_index].crc32 : 0u;
    }

    inline uint32 ArchiveEntryView::mode() const noexcept
    {
        return isValid() ? m_archive->m_readEntries[m_index].mode : 0u;
    }

    inline bool ArchiveEntryView::isDir() const noexcept
    {
        return isValid() ? m_archive->m_readEntries[m_index].isDir : false;
    }

    inline DateTime ArchiveEntryView::lastModified() const
    {
        return isValid() ? m_archive->m_readEntries[m_index].lastModified : DateTime{};
    }

    inline ByteArray ArchiveEntryView::read() const
    {
        if (!isValid() || isDir())
            return {};
        if (m_archive->m_usedLibArchive || m_archive->m_format == Archive::Format::Tar ||
            m_archive->m_format == Archive::Format::TarGz)
        {
            return ByteArray(
                m_archive->m_readStorage.constData() + m_archive->m_readOffsets[m_index],
                m_archive->m_readEntries[m_index].uncompressedSize
            );
        }
        return m_archive->extractZipEntryBytes(m_index);
    }

    inline bool ArchiveEntryView::extractTo(StringView destinationDir) const
    {
        if (!isValid())
            return false;
        const String destRoot = destinationDir.isEmpty() ? String(".") : String(destinationDir);
        if (!Dir().mkpath(destRoot))
            return false;
        return m_archive->extractEntryByIndex(m_index, destRoot);
    }

    template <typename Pred, typename StopPred, typename SkipPred>
    template <typename... Opts>
    inline ArchiveResult ArchiveEntryRange<Pred, StopPred, SkipPred>::extractTo(
        StringView destinationDir, Opts&&... opts
    ) const
    {
        ArchiveResult res;
        if (!m_archive || !m_archive->m_open || m_archive->m_mode != Archive::OpenMode::Read)
        {
            res.errorString = m_archive && !m_archive->m_errorString.isEmpty()
                                  ? m_archive->m_errorString
                                  : String("Archive is not open for reading");
            return res;
        }

        ArchiveDetail::UnpackOptions unpackOpts;
        (ArchiveDetail::applyUnpackOption(unpackOpts, std::forward<Opts>(opts)), ...);
        const uint64 effectiveMaxBytes =
            unpackOpts.maxUnpackedSize > 0 ? unpackOpts.maxUnpackedSize : m_archive->m_maxUnpackedSize;

        const String destRoot = destinationDir.isEmpty() ? String(".") : String(destinationDir);
        if (!Dir().mkpath(destRoot))
        {
            res.errorString = "Cannot create destination directory: " + destRoot;
            return res;
        }

        uint64 totalExtracted = 0;
        sizetype extractedCount = 0;
        for (const auto& view : *this)
        {
            if (m_archive->m_cancelToken.isCanceled() || unpackOpts.cancelToken.isCanceled())
            {
                res.canceled = true;
                res.errorString = "Archive extraction canceled";
                return res;
            }
            const uint64 entrySize = view.size();
            if (effectiveMaxBytes > 0 &&
                (entrySize > effectiveMaxBytes || totalExtracted > effectiveMaxBytes - entrySize))
            {
                res.errorString = "Maximum unpacked size exceeded";
                return res;
            }
            if (!view.extractTo(destRoot))
            {
                res.errorString = "Failed to extract entry: " + String(view.path());
                return res;
            }
            totalExtracted += entrySize;
            ++extractedCount;
        }

        res.ok = true;
        res.entryCount = extractedCount;
        return res;
    }

    template <typename... Opts> inline ArchiveResult Unpack(StringView archivePath, Opts&&... opts)
    {
        ArchiveDetail::UnpackOptions parsed;
        (ArchiveDetail::applyUnpackOption(parsed, std::forward<Opts>(opts)), ...);

        ArchiveResult res;
        if (parsed.cancelToken.isCanceled())
        {
            res.canceled = true;
            res.errorString = "Archive extraction canceled";
            return res;
        }

        if (parsed.destinationDir.isEmpty())
        {
            res.errorString = "No Destination specified for Unpack()";
            return res;
        }

        Archive arc;
        arc.setMaxUnpackedSize(parsed.maxUnpackedSize);
        arc.setCancelToken(parsed.cancelToken);
        if (!arc.open(archivePath, Archive::OpenMode::Read, parsed.format))
        {
            res.errorString = arc.errorString();
            return res;
        }

        if (!arc.extractAll(parsed.destinationDir))
        {
            if (arc.isCanceled() || parsed.cancelToken.isCanceled())
            {
                res.canceled = true;
                res.errorString = "Archive extraction canceled";
            }
            else
            {
                res.errorString = arc.errorString();
            }
            return res;
        }

        res.ok = true;
        res.entryCount = arc.entryCount();
        return res;
    }

    template <typename Pred, typename StopPred, typename SkipPred>
    template <typename... Opts>
    inline ArchiveResult DirEntryRange<Pred, StopPred, SkipPred>::packTo(
        StringView archivePath, Opts&&... opts
    ) const
    {
        ArchiveDetail::PackOptions parsed;
        (ArchiveDetail::applyPackOption(parsed, std::forward<Opts>(opts)), ...);

        ArchiveResult res;
        if (parsed.cancelToken.isCanceled())
        {
            res.canceled = true;
            res.errorString = "Archive packing canceled";
            return res;
        }

        Archive arc;
        arc.setCancelToken(parsed.cancelToken);
        if (!arc.open(archivePath, Archive::OpenMode::Write, parsed.format))
        {
            res.errorString = arc.errorString();
            return res;
        }

        String normPrefix = parsed.archivePrefix;
        normPrefix.replace("\\", "/");
        while (normPrefix.startsWith('/'))
            normPrefix = normPrefix.mid(1);
        while (normPrefix.endsWith('/'))
            normPrefix.chop(1);

        std::error_code ecBase;
        std::filesystem::path absBase = std::filesystem::weakly_canonical(rootPath, ecBase);
        if (ecBase)
            absBase = rootPath.lexically_normal();

        for (const FileInfo& entry : *this)
        {
            if (parsed.cancelToken.isCanceled())
            {
                res.canceled = true;
                res.errorString = "Archive packing canceled";
                arc.close();
                File::remove(archivePath);
                return res;
            }

            std::error_code ecItem;
            const std::filesystem::path itemStdPath(entry.filePath().toStdStringView());
            std::filesystem::path absItem = std::filesystem::weakly_canonical(itemStdPath, ecItem);
            if (ecItem)
                absItem = itemStdPath.lexically_normal();

            std::filesystem::path relStd = absItem.lexically_relative(absBase);
            String relPath(relStd.generic_string());
            if (relPath.isEmpty() || relPath == "." || relPath.startsWith(".."))
                relPath = entry.fileName();

            if (!parsed.includeHidden && entry.fileName().startsWith('.'))
                continue;

            const String archiveEntryPath =
                normPrefix.isEmpty() ? relPath : (normPrefix + "/" + relPath);

            if (ArchiveDetail::matchesExclude(entry.fileName(), archiveEntryPath, parsed.excludePatterns))
                continue;

            if (entry.isDir() && !arc.addDirectory(archiveEntryPath, entry.lastModified()))
            {
                res.errorString = arc.errorString();
                arc.close();
                File::remove(archivePath);
                return res;
            }
            if (entry.isFile() && !arc.addFile(archiveEntryPath, entry.filePath()))
            {
                res.errorString = arc.errorString();
                arc.close();
                File::remove(archivePath);
                return res;
            }
        }

        if (parsed.cancelToken.isCanceled())
        {
            res.canceled = true;
            res.errorString = "Archive packing canceled";
            arc.close();
            File::remove(archivePath);
            return res;
        }

        const sizetype count = arc.entryCount();
        if (!arc.close())
        {
            res.errorString = arc.errorString();
            return res;
        }

        res.ok = true;
        res.entryCount = count;
        return res;
    }
} // namespace Kite
