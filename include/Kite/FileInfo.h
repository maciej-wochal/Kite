// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "String.h"
#include "DateTime.h"
#include "File.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <utility>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifdef ERROR
#undef ERROR
#endif
#ifdef DELETE
#undef DELETE
#endif
#else
#include <fcntl.h>
#include <sys/stat.h>
#endif

namespace Kite
{
    namespace FileTimeDetail
    {
        enum class Kind
        {
            Modified,
            Birth,
            Accessed,
            MetadataChanged
        };

#ifdef _WIN32
        inline DateTime winFileTimeToDateTime(uint64 ticks100ns)
        {
            constexpr uint64 epochDiff = 116444736000000000ULL;
            if (ticks100ns < epochDiff)
                return {};
            const auto unixSecs = static_cast<int64>((ticks100ns - epochDiff) / 10000000ULL);
            return DateTime::fromUnixTimestamp(unixSecs);
        }
#endif

        inline DateTime queryFileTime(const std::filesystem::path& path, Kind kind)
        {
            if (path.empty())
                return {};

#ifdef _WIN32
            if (kind == Kind::MetadataChanged)
            {
                HANDLE h = ::CreateFileW(
                    path.c_str(),
                    FILE_READ_ATTRIBUTES,
                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    nullptr,
                    OPEN_EXISTING,
                    FILE_FLAG_BACKUP_SEMANTICS,
                    nullptr
                );
                if (h == INVALID_HANDLE_VALUE)
                    return {};

                FILE_BASIC_INFO info{};
                const BOOL ok = ::GetFileInformationByHandleEx(h, FileBasicInfo, &info, sizeof(info));
                ::CloseHandle(h);
                if (!ok || info.ChangeTime.QuadPart <= 0)
                    return {};

                return winFileTimeToDateTime(static_cast<uint64>(info.ChangeTime.QuadPart));
            }

            WIN32_FILE_ATTRIBUTE_DATA data{};
            if (!::GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data))
                return {};

            FILETIME ft{};
            switch (kind)
            {
                case Kind::Birth: ft = data.ftCreationTime; break;
                case Kind::Accessed: ft = data.ftLastAccessTime; break;
                case Kind::Modified:
                default: ft = data.ftLastWriteTime; break;
            }

            ULARGE_INTEGER ull{};
            ull.LowPart = ft.dwLowDateTime;
            ull.HighPart = ft.dwHighDateTime;
            return winFileTimeToDateTime(ull.QuadPart);
#else
#if defined(__linux__) && defined(STATX_BTIME)
            if (kind == Kind::Birth)
            {
                struct statx stx
                {
                };

                if (::statx(AT_FDCWD, path.c_str(), 0, STATX_BTIME, &stx) == 0 && (stx.stx_mask & STATX_BTIME))
                {
                    return stx.stx_btime.tv_sec > 0
                               ? DateTime::fromUnixTimestamp(static_cast<int64>(stx.stx_btime.tv_sec))
                               : DateTime{};
                }
            }
#endif
            struct stat st
            {
            };

            if (::stat(path.c_str(), &st) != 0)
                return {};

            std::time_t ts = 0;
            switch (kind)
            {
                case Kind::Birth:
#if defined(__APPLE__) || defined(__FreeBSD__)
                    ts = st.st_birthtimespec.tv_sec;
#else
                    ts = st.st_ctime;
#endif
                    break;
                case Kind::Accessed: ts = st.st_atime; break;
                case Kind::MetadataChanged: ts = st.st_ctime; break;
                case Kind::Modified:
                default: ts = st.st_mtime; break;
            }
            return ts > 0 ? DateTime::fromUnixTimestamp(static_cast<int64>(ts)) : DateTime{};
#endif
        }
    } // namespace FileTimeDetail

    class Dir;

    class FileInfo
    {
    public:
        FileInfo() = default;

        explicit FileInfo(std::filesystem::path path) : targetPath(std::move(path)) {}

        explicit FileInfo(const char* path) : targetPath(path ? path : "") {}

        explicit FileInfo(const String& path) : targetPath(path.toStdStringView()) {}

        explicit FileInfo(StringView path) : targetPath(path.toStdStringView()) {}

        void setFile(std::filesystem::path path)
        {
            targetPath = std::move(path);
        }

        void setFile(const String& path)
        {
            targetPath = path.toStdStringView();
        }

        void setFile(StringView path)
        {
            targetPath = path.toStdStringView();
        }

        String path() const
        {
            return dirPath();
        }

        String filePath() const
        {
            return String(targetPath.generic_string());
        }

        const std::filesystem::path& toStdPath() const noexcept
        {
            return targetPath;
        }

        String absoluteFilePath() const
        {
            if (targetPath.empty())
                return {};

            std::error_code error;
            const auto abs = std::filesystem::weakly_canonical(targetPath, error);
            if (!error)
                return String(abs.generic_string());

            const auto fallback = std::filesystem::absolute(targetPath, error);
            return error ? filePath() : String(fallback.generic_string());
        }

        String canonicalFilePath() const
        {
            if (targetPath.empty())
                return {};

            std::error_code error;
            const auto can = std::filesystem::canonical(targetPath, error);
            return error ? String{} : String(can.generic_string());
        }

        String canonicalPath() const
        {
            if (targetPath.empty())
                return {};

            const String canFile = canonicalFilePath();
            if (!canFile.isEmpty())
            {
                const auto parent = std::filesystem::path(canFile.toStdStringView()).parent_path();
                return parent.empty() ? String(".") : String(parent.generic_string());
            }

            const auto parent = targetPath.parent_path();
            if (parent.empty())
                return {};

            std::error_code error;
            const auto canParent = std::filesystem::canonical(parent, error);
            return error ? String{} : String(canParent.generic_string());
        }

        bool makeAbsolute()
        {
            if (targetPath.empty())
                return false;

            const String abs = absoluteFilePath();
            if (abs.isEmpty())
                return false;

            targetPath = std::filesystem::path(abs.toStdStringView());
            return true;
        }

        String dirPath() const
        {
            const auto parent = targetPath.parent_path();
            return parent.empty() ? String(".") : String(parent.generic_string());
        }

        Dir dir() const;

        String rootPath() const
        {
            return String(targetPath.root_path().generic_string());
        }

        String absolutePath() const
        {
            if (targetPath.empty())
                return {};

            const std::filesystem::path absFile(absoluteFilePath().toStdStringView());
            const auto parent = absFile.parent_path();
            return parent.empty() ? String(".") : String(parent.generic_string());
        }

        String fileName() const
        {
            return String(targetPath.filename().generic_string());
        }

        String name() const
        {
            return fileName();
        }

        String baseName() const
        {
            const String name(targetPath.filename().string());
            if (name.isEmpty() || name == "." || name == "..")
                return name;

            const auto dotPos = name.indexOf('.');
            if (dotPos == String::npos)
                return name;

            return name.left(dotPos);
        }

        String completeBaseName() const
        {
            const String name(targetPath.filename().string());
            if (name.isEmpty() || name == "." || name == "..")
                return name;

            const auto lastDot = name.lastIndexOf('.');
            if (lastDot == String::npos)
                return name;

            return name.left(lastDot);
        }

        String suffix() const
        {
            const String name(targetPath.filename().string());
            if (name.isEmpty() || name == "." || name == "..")
                return {};

            const auto lastDot = name.lastIndexOf('.');
            if (lastDot == String::npos || lastDot + 1 >= name.size())
                return {};

            return name.mid(lastDot + 1);
        }

        String completeSuffix() const
        {
            const String name(targetPath.filename().string());
            if (name.isEmpty() || name == "." || name == "..")
                return {};

            const auto dotPos = name.indexOf('.');
            if (dotPos == String::npos || dotPos + 1 >= name.size())
                return {};

            return name.mid(dotPos + 1);
        }

        bool exists() const noexcept
        {
            if (targetPath.empty())
                return false;

            std::error_code error;
            return std::filesystem::exists(targetPath, error) && !error;
        }

        bool isFile() const noexcept
        {
            if (targetPath.empty())
                return false;

            std::error_code error;
            return std::filesystem::is_regular_file(targetPath, error) && !error;
        }

        bool isDir() const noexcept
        {
            if (targetPath.empty())
                return false;

            std::error_code error;
            return std::filesystem::is_directory(targetPath, error) && !error;
        }

        bool isSymLink() const noexcept
        {
            if (targetPath.empty())
                return false;

            std::error_code error;
            return std::filesystem::is_symlink(targetPath, error) && !error;
        }

        bool isSymbolicLink() const noexcept
        {
            return isSymLink();
        }

        String symLinkTarget() const
        {
            if (targetPath.empty())
                return {};

            std::error_code error;
            const auto target = std::filesystem::read_symlink(targetPath, error);
            return error ? String{} : String(target.generic_string());
        }

        String readLink() const
        {
            return symLinkTarget();
        }

        bool isAbsolute() const noexcept
        {
            return targetPath.is_absolute();
        }

        bool isRelative() const noexcept
        {
            return targetPath.is_relative();
        }

        bool isReadable() const
        {
            if (targetPath.empty())
                return false;
#ifdef _WIN32
            const DWORD attrs = ::GetFileAttributesW(targetPath.c_str());
            return attrs != INVALID_FILE_ATTRIBUTES;
#else
            std::error_code error;
            const auto st = std::filesystem::status(targetPath, error);
            if (error || !std::filesystem::exists(st))
                return false;
            const auto perms = st.permissions();
            return (perms & (std::filesystem::perms::owner_read | std::filesystem::perms::group_read |
                             std::filesystem::perms::others_read)) != std::filesystem::perms::none;
#endif
        }

        bool isWritable() const
        {
            if (targetPath.empty())
                return false;
#ifdef _WIN32
            const DWORD attrs = ::GetFileAttributesW(targetPath.c_str());
            return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_READONLY) == 0;
#else
            std::error_code error;
            const auto st = std::filesystem::status(targetPath, error);
            if (error || !std::filesystem::exists(st))
                return false;
            const auto perms = st.permissions();
            return (perms & (std::filesystem::perms::owner_write | std::filesystem::perms::group_write |
                             std::filesystem::perms::others_write)) != std::filesystem::perms::none;
#endif
        }

        bool isExecutable() const
        {
            if (targetPath.empty())
                return false;
#ifdef _WIN32
            const DWORD attrs = ::GetFileAttributesW(targetPath.c_str());
            if (attrs == INVALID_FILE_ATTRIBUTES)
                return false;
            if ((attrs & FILE_ATTRIBUTE_DIRECTORY) != 0)
                return true;
            const String ext = suffix().toLower();
            return ext == "exe" || ext == "bat" || ext == "cmd" || ext == "com";
#else
            std::error_code error;
            const auto st = std::filesystem::status(targetPath, error);
            if (error || !std::filesystem::exists(st))
                return false;
            const auto perms = st.permissions();
            return (perms & (std::filesystem::perms::owner_exec | std::filesystem::perms::group_exec |
                             std::filesystem::perms::others_exec)) != std::filesystem::perms::none;
#endif
        }

        bool isHidden() const
        {
            if (targetPath.empty())
                return false;
            const String name = fileName();
            if (name == "." || name == "..")
                return false;
#ifdef _WIN32
            const DWORD attrs = ::GetFileAttributesW(targetPath.c_str());
            if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_HIDDEN) != 0)
                return true;
#endif
            return !name.isEmpty() && name.startsWith('.');
        }

        bool isRoot() const
        {
            if (targetPath.empty())
                return false;
            const auto norm = targetPath.lexically_normal();
            return norm.has_root_path() && norm.relative_path().empty();
        }

        void refresh() noexcept
        {
            // FileInfo queries filesystem metadata dynamically; kept for QFileInfo API parity.
        }

        std::uintmax_t size() const noexcept
        {
            if (targetPath.empty())
                return 0;

            std::error_code error;
            const auto result = std::filesystem::file_size(targetPath, error);
            return error ? 0 : result;
        }

        DateTime lastModified() const
        {
            return FileTimeDetail::queryFileTime(targetPath, FileTimeDetail::Kind::Modified);
        }

        int64 lastModifiedTimestampNs() const noexcept
        {
            if (targetPath.empty())
                return 0;

            std::error_code error;
            const auto ftime = std::filesystem::last_write_time(targetPath, error);
            if (error)
                return 0;
            return std::chrono::duration_cast<std::chrono::nanoseconds>(ftime.time_since_epoch()).count();
        }

        DateTime birthTime() const
        {
            return FileTimeDetail::queryFileTime(targetPath, FileTimeDetail::Kind::Birth);
        }

        DateTime lastRead() const
        {
            return FileTimeDetail::queryFileTime(targetPath, FileTimeDetail::Kind::Accessed);
        }

        DateTime metadataChangeTime() const
        {
            return FileTimeDetail::queryFileTime(targetPath, FileTimeDetail::Kind::MetadataChanged);
        }

        bool operator==(const FileInfo& other) const noexcept
        {
            return targetPath == other.targetPath;
        }

        bool operator!=(const FileInfo& other) const noexcept
        {
            return !(*this == other);
        }

    private:
        std::filesystem::path targetPath;
    };

    inline DateTime File::lastModified() const
    {
        return FileInfo(filePath).lastModified();
    }

    inline DateTime File::birthTime() const
    {
        return FileInfo(filePath).birthTime();
    }

    inline DateTime File::lastRead() const
    {
        return FileInfo(filePath).lastRead();
    }

    inline DateTime File::metadataChangeTime() const
    {
        return FileInfo(filePath).metadataChangeTime();
    }

    namespace Detail
    {
        template <typename Fn>
        struct FileInfoQueryProj
        {
            Fn fn;

            auto isFile() const
            {
                return makeQueryPred([fn = fn](const auto& item) -> bool { return fn(item).isFile(); });
            }

            auto isDir() const
            {
                return makeQueryPred([fn = fn](const auto& item) -> bool { return fn(item).isDir(); });
            }

            auto exists() const
            {
                return makeQueryPred([fn = fn](const auto& item) -> bool { return fn(item).exists(); });
            }

            auto suffix() const
            {
                return makeQueryProj([fn = fn](const auto& item) -> Kite::String { return fn(item).suffix(); });
            }

            auto fileName() const
            {
                return makeQueryProj([fn = fn](const auto& item) -> Kite::String { return fn(item).fileName(); });
            }

            auto size() const
            {
                return makeQueryProj([fn = fn](const auto& item) -> int64 { return fn(item).size(); });
            }
        };

    } // namespace Detail
} // namespace Kite
