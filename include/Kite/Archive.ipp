// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "Archive.h"

#ifdef KITE_ENABLE_LIBARCHIVE
#    include <archive.h>
#    include <archive_entry.h>

namespace Kite
{
    KITE_INLINE bool Archive::parseWithLibArchive(const ByteArray& rawBytes)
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
} // namespace Kite
#endif
