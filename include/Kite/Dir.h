// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "Containers.h"
#include "Environment.h"
#include "FileInfo.h"
#include "String.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <utility>

namespace Kite
{
    /// @brief Cross-platform directory manipulation and listing using normalized '/' separators.
    ///
    /// @code
    /// Dir logs("logs/2026");
    /// logs.mkpath(".");
    /// StringList files = logs.entryList({"*.log"}, Dir::Files, Dir::Name);
    /// @endcode
    class Dir
    {
    public:
        enum Filter : unsigned int
        {
            NoFilter = 0x00,
            Dirs = 0x01,
            Files = 0x02,
            AllEntries = Dirs | Files,
            NoDotAndDotDot = 0x04,
            Hidden = 0x08
        };

        enum SortFlag : unsigned int
        {
            Name = 0x00,
            Time = 0x01,
            Size = 0x02,
            Type = 0x03,
            Unsorted = 0x04,
            NoSort = Unsorted,
            DirsFirst = 0x10,
            DirsLast = 0x20,
            Reversed = 0x40,
            IgnoreCase = 0x80
        };

        Dir() : currentDir(".") {}

        explicit Dir(std::filesystem::path path)
            : currentDir(path.empty() ? std::filesystem::path(".") : std::move(path))
        {
        }

        explicit Dir(const char* path)
            : currentDir((!path || *path == '\0') ? std::filesystem::path(".") : std::filesystem::path(path))
        {
        }

        explicit Dir(const String& path)
            : currentDir(path.isEmpty() ? std::filesystem::path(".") : std::filesystem::path(path.toStdStringView()))
        {
        }

        explicit Dir(StringView path)
            : currentDir(path.isEmpty() ? std::filesystem::path(".") : std::filesystem::path(path.toStdStringView()))
        {
        }

        static Dir current()
        {
            std::error_code error;
            auto cwd = std::filesystem::current_path(error);
            return error ? Dir(".") : Dir(std::move(cwd));
        }

        static String currentPath()
        {
            return current().absolutePath();
        }

        static Dir temp()
        {
            std::error_code error;
            auto tmp = std::filesystem::temp_directory_path(error);
            return error ? Dir(".") : Dir(std::move(tmp));
        }

        static String tempPath()
        {
            return temp().absolutePath();
        }

        static String homePath()
        {
#ifdef _WIN32
            const String home = Env::get("USERPROFILE");
#else
            const String home = Env::get("HOME");
#endif
            return !home.isEmpty() ? String(std::filesystem::path(home.toStdStringView()).generic_string()) : currentPath();
        }

        static Dir home()
        {
            return Dir(homePath());
        }

        static String rootPath()
        {
#ifdef _WIN32
            const String sysDrive = Env::get("SystemDrive");
            if (!sysDrive.isEmpty())
            {
                String drive = fromNativeSeparators(sysDrive);
                if (!drive.endsWith('/'))
                    drive.append('/');
                return drive;
            }
            const auto rootP = std::filesystem::current_path().root_path().generic_string();
            if (!rootP.empty())
                return String(rootP);
            return String("C:/");
#else
            return String("/");
#endif
        }

        static Dir root()
        {
            return Dir(rootPath());
        }

        static constexpr char separator() noexcept
        {
#ifdef _WIN32
            return '\\';
#else
            return '/';
#endif
        }

        static constexpr char listSeparator() noexcept
        {
#ifdef _WIN32
            return ';';
#else
            return ':';
#endif
        }

        static bool isRelativePath(StringView path)
        {
            if (path.isEmpty())
                return true;
            return std::filesystem::path(path.toStdStringView()).is_relative();
        }

        static bool isAbsolutePath(StringView path)
        {
            return !isRelativePath(path);
        }

        static bool match(StringView filter, StringView fileName) noexcept
        {
            if (filter.isEmpty())
                return false;
            return fileName.matchesWildcard(filter, CaseInsensitive);
        }

        static bool match(const StringList& filters, StringView fileName) noexcept
        {
            for (const auto& pat : filters)
            {
                if (!pat.isEmpty() && fileName.matchesWildcard(pat.view(), CaseInsensitive))
                    return true;
            }
            return false;
        }

        static String fromNativeSeparators(StringView path)
        {
            String result(path);
            result.replace("\\", "/");
            return result;
        }

        static String toNativeSeparators(StringView path)
        {
            String result(path);
#ifdef _WIN32
            result.replace("/", "\\");
#endif
            return result;
        }

        static String cleanPath(StringView path)
        {
            if (path.isEmpty())
                return {};
            const String unified = fromNativeSeparators(path);
            String normalized(std::filesystem::path(unified.toStdStringView()).lexically_normal().generic_string());
            while (normalized.size() > 1 && normalized.endsWith('/'))
            {
#ifdef _WIN32
                if (normalized.size() == 3 && normalized[1] == ':')
                    break;
#endif
                normalized.chop(1);
            }
            return normalized;
        }

        static bool makePath(StringView dirPath)
        {
            if (dirPath.isEmpty())
                return false;
            const std::filesystem::path p(dirPath.toStdStringView());
            if (p.is_absolute())
            {
                std::error_code error;
                auto target = p.lexically_normal();
                if (!target.has_filename() && target.has_parent_path())
                    target = target.parent_path();
                if (std::filesystem::is_directory(target, error) && !error)
                    return true;
                return std::filesystem::create_directories(target, error) && !error;
            }
            return Dir(".").mkpath(dirPath);
        }

        static bool removeRecursively(StringView dirPath)
        {
            if (dirPath.isEmpty())
                return false;
            return Dir(dirPath).removeRecursively();
        }

        static StringList
        entryList(StringView dirPath, unsigned int filters = AllEntries, unsigned int sortFlags = Name)
        {
            return Dir(dirPath).entryList(filters, sortFlags);
        }

        static StringList entryList(
            StringView dirPath,
            const StringList& nameFiltersList,
            unsigned int filters = AllEntries,
            unsigned int sortFlags = Name
        )
        {
            return Dir(dirPath).entryList(nameFiltersList, filters, sortFlags);
        }

        void setPath(std::filesystem::path path)
        {
            currentDir = path.empty() ? std::filesystem::path(".") : std::move(path);
        }

        void setPath(const char* path)
        {
            setPath((!path || *path == '\0') ? std::filesystem::path(".") : std::filesystem::path(path));
        }

        void setPath(const String& path)
        {
            setPath(std::filesystem::path(path.toStdStringView()));
        }

        void setPath(StringView path)
        {
            setPath(std::filesystem::path(path.toStdStringView()));
        }

        String path() const
        {
            return String(currentDir.generic_string());
        }

        const std::filesystem::path& toStdPath() const noexcept
        {
            return currentDir;
        }

        String absolutePath() const
        {
            std::error_code error;
            const auto abs = std::filesystem::weakly_canonical(currentDir, error);
            if (!error)
                return String(abs.generic_string());

            const auto fallback = std::filesystem::absolute(currentDir, error);
            return error ? path() : String(fallback.generic_string());
        }

        String canonicalPath() const
        {
            if (hasInvalidNul(currentDir))
                return {};
            std::error_code error;
            const auto can = std::filesystem::canonical(currentDir, error);
            return error ? String{} : String(can.generic_string());
        }

        bool makeAbsolute()
        {
            if (hasInvalidNul(currentDir))
                return false;
            std::error_code error;
            const auto abs = std::filesystem::weakly_canonical(currentDir, error);
            if (!error)
            {
                currentDir = abs;
                return true;
            }
            const auto fallback = std::filesystem::absolute(currentDir, error);
            if (error)
                return false;
            currentDir = fallback;
            return true;
        }

        static bool setCurrent(StringView path)
        {
            if (path.isEmpty() || path.contains('\0'))
                return false;
            std::error_code error;
            std::filesystem::current_path(std::filesystem::path(path.toStdStringView()), error);
            return !error;
        }

        String dirName() const
        {
            std::error_code error;
            const auto abs = std::filesystem::weakly_canonical(currentDir, error);
            const auto& target = error ? currentDir : abs;
            return String(target.filename().generic_string());
        }

        bool exists() const noexcept
        {
            if (hasInvalidNul(currentDir))
                return false;
            std::error_code error;
            return std::filesystem::is_directory(currentDir, error) && !error;
        }

        static bool dirExists(StringView dirPath) noexcept
        {
            if (dirPath.isEmpty() || dirPath.contains('\0'))
                return false;
            std::error_code error;
            return std::filesystem::is_directory(std::filesystem::path(dirPath.toStdStringView()), error) && !error;
        }

        bool isEmpty() const noexcept
        {
            if (hasInvalidNul(currentDir))
                return true;
            std::error_code error;
            if (!std::filesystem::is_directory(currentDir, error) || error)
                return true;
            auto it = std::filesystem::directory_iterator(currentDir, error);
            return error || it == std::filesystem::directory_iterator();
        }

        sizetype count() const
        {
            return entryList().size();
        }

        bool isRoot() const
        {
            return FileInfo(absolutePath()).isRoot();
        }

        bool isReadable() const
        {
            if (hasInvalidNul(currentDir))
                return false;
            const FileInfo info(currentDir);
            return info.isDir() && info.isReadable();
        }

        String relativeFilePath(StringView fileName) const
        {
            if (fileName.isEmpty())
                return {};
            const std::filesystem::path target(fileName.toStdStringView());
            const std::filesystem::path base = currentDir.empty() ? std::filesystem::path(".") : currentDir;
            std::error_code error;
            const auto rel = std::filesystem::relative(target.is_absolute() ? target : (base / target), base, error);
            if (!error && !rel.empty())
                return String(rel.generic_string());
            return String(target.generic_string());
        }

        bool exists(StringView name) const noexcept
        {
            if (name.isEmpty() || hasInvalidNul(currentDir) || name.contains('\0'))
                return false;

            std::error_code error;
            return std::filesystem::exists(currentDir / std::filesystem::path(name.toStdStringView()), error) && !error;
        }

        String filePath(StringView fileName) const
        {
            return String((currentDir / std::filesystem::path(fileName.toStdStringView())).generic_string());
        }

        String operator/(StringView fileName) const
        {
            return filePath(fileName);
        }

        String absoluteFilePath(StringView fileName) const
        {
            std::error_code error;
            const auto combined = currentDir / std::filesystem::path(fileName.toStdStringView());
            const auto abs = std::filesystem::weakly_canonical(combined, error);
            if (!error)
                return String(abs.generic_string());

            const auto fallback = std::filesystem::absolute(combined, error);
            return error ? String(combined.generic_string()) : String(fallback.generic_string());
        }

        bool cd(StringView dirName)
        {
            if (dirName.isEmpty() || hasInvalidNul(currentDir) || dirName.contains('\0'))
                return false;

            const auto target = currentDir / std::filesystem::path(dirName.toStdStringView());
            std::error_code error;
            if (!std::filesystem::is_directory(target, error) || error)
                return false;

            const auto normalized = std::filesystem::weakly_canonical(target, error);
            currentDir = error ? target : normalized;
            return true;
        }

        bool cdUp()
        {
            std::error_code error;
            const auto abs = std::filesystem::weakly_canonical(currentDir, error);
            const auto base = error ? currentDir : abs;
            const auto parent = base.parent_path();

            if (parent.empty() || parent == base)
                return false;

            if (!std::filesystem::is_directory(parent, error) || error)
                return false;

            currentDir = parent;
            return true;
        }

        bool mkdir(StringView dirName) const
        {
            if (dirName.isEmpty() || hasInvalidNul(currentDir) || dirName.contains('\0'))
                return false;

            std::error_code error;
            return std::filesystem::create_directory(currentDir / std::filesystem::path(dirName.toStdStringView()), error) &&
                   !error;
        }

        static bool createSymlink(StringView targetDir, StringView linkPath)
        {
            if (targetDir.isEmpty() || linkPath.isEmpty() || targetDir.contains('\0') || linkPath.contains('\0'))
                return false;

            std::error_code error;
            std::filesystem::create_directory_symlink(
                std::filesystem::path(targetDir.toStdStringView()), std::filesystem::path(linkPath.toStdStringView()), error
            );
            return !error;
        }

        bool mkpath(StringView dirPath) const
        {
            if (dirPath.isEmpty() || hasInvalidNul(currentDir) || dirPath.contains('\0'))
                return false;

            auto target = (currentDir / std::filesystem::path(dirPath.toStdStringView())).lexically_normal();
            if (!target.has_filename() && target.has_parent_path())
                target = target.parent_path();
            std::error_code error;
            if (std::filesystem::is_directory(target, error) && !error)
                return true;

            return std::filesystem::create_directories(target, error) && !error;
        }

        bool rmdir(StringView dirName) const
        {
            if (dirName.isEmpty() || hasInvalidNul(currentDir) || dirName.contains('\0'))
                return false;

            const auto target = currentDir / std::filesystem::path(dirName.toStdStringView());
            std::error_code error;
            if (!std::filesystem::is_directory(target, error) || error)
                return false;

            return std::filesystem::remove(target, error) && !error;
        }

        bool rmpath(StringView dirPath) const
        {
            if (dirPath.isEmpty() || hasInvalidNul(currentDir) || dirPath.contains('\0'))
                return false;

            const std::filesystem::path relPath(dirPath.toStdStringView());
            auto target = (currentDir / relPath).lexically_normal();
            if (!target.has_filename() && target.has_parent_path())
                target = target.parent_path();

            std::error_code error;
            if (!std::filesystem::is_directory(target, error) || error)
                return false;

            if (!std::filesystem::remove(target, error) || error)
                return false;

            const auto stopAt = relPath.is_absolute() ? target.root_path() : currentDir.lexically_normal();
            auto parent = target.parent_path();
            while (!parent.empty() && parent != stopAt && parent != parent.parent_path())
            {
                std::error_code rmErr;
                if (!std::filesystem::remove(parent, rmErr) || rmErr)
                    break;
                parent = parent.parent_path();
            }
            return true;
        }

        bool remove(StringView fileName) const
        {
            if (fileName.isEmpty() || hasInvalidNul(currentDir) || fileName.contains('\0'))
                return false;

            const auto target = currentDir / std::filesystem::path(fileName.toStdStringView());
            std::error_code error;
            if (std::filesystem::is_directory(target, error))
                return false;

            return std::filesystem::remove(target, error) && !error;
        }

        bool removeRecursively() const
        {
            if (hasInvalidNul(currentDir))
                return false;
            std::error_code error;
            if (!std::filesystem::exists(currentDir, error) || error)
                return false;

            std::filesystem::remove_all(currentDir, error);
            return !error;
        }

        bool rename(StringView oldName, StringView newName) const
        {
            if (oldName.isEmpty() || newName.isEmpty() || hasInvalidNul(currentDir) || oldName.contains('\0') ||
                newName.contains('\0'))
                return false;

            std::error_code error;
            std::filesystem::rename(
                currentDir / std::filesystem::path(oldName.toStdStringView()),
                currentDir / std::filesystem::path(newName.toStdStringView()),
                error
            );
            return !error;
        }

        void setFilter(unsigned int filters) noexcept
        {
            currentFilters = filters;
        }

        unsigned int filter() const noexcept
        {
            return currentFilters;
        }

        void setSorting(unsigned int sort) noexcept
        {
            currentSorting = sort;
        }

        unsigned int sorting() const noexcept
        {
            return currentSorting;
        }

        void setNameFilters(StringList filters)
        {
            currentNameFilters = std::move(filters);
        }

        const StringList& nameFilters() const noexcept
        {
            return currentNameFilters;
        }

        StringList entryList() const
        {
            return entryList(currentNameFilters, currentFilters, currentSorting);
        }

        StringList entryList(unsigned int filters, unsigned int sortFlags = NoSort) const
        {
            const unsigned int effectiveSort = (sortFlags == NoSort && currentSorting != NoSort) ? currentSorting
                                                                                                 : sortFlags;
            return entryList(currentNameFilters, filters, effectiveSort);
        }

        StringList entryList(
            const StringList& nameFiltersList, unsigned int filters = AllEntries, unsigned int sortFlags = Name
        ) const
        {
            StringList result;
            const auto infos = entryInfoList(nameFiltersList, filters, sortFlags);
            result.reserve(infos.size());
            for (const auto& info : infos)
                result.append(info.fileName());
            return result;
        }

        List<FileInfo> entryInfoList() const
        {
            return entryInfoList(currentNameFilters, currentFilters, currentSorting);
        }

        List<FileInfo> entryInfoList(unsigned int filters, unsigned int sortFlags = NoSort) const
        {
            const unsigned int effectiveSort = (sortFlags == NoSort && currentSorting != NoSort) ? currentSorting
                                                                                                 : sortFlags;
            return entryInfoList(currentNameFilters, filters, effectiveSort);
        }

        List<FileInfo> entryInfoList(
            const StringList& nameFiltersList, unsigned int filters = AllEntries, unsigned int sortFlags = Name
        ) const
        {
            List<FileInfo> result;
            std::error_code error;

            if (!std::filesystem::is_directory(currentDir, error) || error)
                return result;

            const unsigned int effectiveFilters = (filters == NoFilter) ? AllEntries : filters;
            const unsigned int typeMask = effectiveFilters & AllEntries;
            const bool includeDirs = (typeMask == 0) || ((effectiveFilters & Dirs) != 0);
            const bool includeFiles = (typeMask == 0) || ((effectiveFilters & Files) != 0);
            const bool includeHidden = (effectiveFilters & Hidden) != 0;

            const bool hasNameFilters = std::any_of(
                nameFiltersList.begin(),
                nameFiltersList.end(),
                [](const String& pat) noexcept { return !pat.isEmpty(); }
            );

            for (const auto& entry : std::filesystem::directory_iterator(currentDir, error))
            {
                if (error)
                    break;

                const String fname(entry.path().filename().generic_string());
                if (!includeHidden && fname.startsWith("."))
                    continue;

                std::error_code itemError;
                const bool isDirectory = entry.is_directory(itemError);
                if (itemError)
                    continue;

                if (isDirectory && !includeDirs)
                    continue;

                if (!isDirectory && !includeFiles)
                    continue;

                if (hasNameFilters && !isDirectory)
                {
                    const bool matched = std::any_of(
                        nameFiltersList.begin(),
                        nameFiltersList.end(),
                        [&fname](const String& pat) noexcept {
                            return !pat.isEmpty() && fname.matchesWildcard(pat.view(), CaseInsensitive);
                        }
                    );
                    if (!matched)
                        continue;
                }

                result.emplace_back(entry.path());
            }

            const unsigned int mode = sortFlags & 0x0F;
            const bool dirsFirst = (sortFlags & DirsFirst) != 0;
            const bool dirsLast = (sortFlags & DirsLast) != 0;
            const bool reversed = (sortFlags & Reversed) != 0;
            const bool ignoreCase = (sortFlags & IgnoreCase) != 0;

            if (mode != Unsorted || dirsFirst || dirsLast || reversed)
            {
                std::sort(
                    result.begin(),
                    result.end(),
                    [&](const FileInfo& a, const FileInfo& b)
                    {
                        if (dirsFirst && a.isDir() != b.isDir())
                            return a.isDir();
                        if (dirsLast && a.isDir() != b.isDir())
                            return !a.isDir();

                        int cmp = 0;
                        if (mode == Size)
                        {
                            if (a.size() != b.size())
                                cmp = (a.size() < b.size()) ? -1 : 1;
                        }
                        else if (mode == Time)
                        {
                            const auto ta = a.lastModified();
                            const auto tb = b.lastModified();
                            if (ta != tb)
                                cmp = (ta < tb) ? -1 : 1;
                        }
                        else if (mode == Type)
                        {
                            const String sa = ignoreCase ? a.suffix().toLower() : a.suffix();
                            const String sb = ignoreCase ? b.suffix().toLower() : b.suffix();
                            if (sa != sb)
                                cmp = (sa < sb) ? -1 : 1;
                        }

                        if (cmp == 0 && mode != Unsorted)
                        {
                            const String na = ignoreCase ? a.fileName().toLower() : a.fileName();
                            const String nb = ignoreCase ? b.fileName().toLower() : b.fileName();
                            if (na != nb)
                                cmp = (na < nb) ? -1 : 1;
                        }

                        return reversed ? (cmp > 0) : (cmp < 0);
                    }
                );
            }

            return result;
        }

        bool operator==(const Dir& other) const noexcept
        {
            return currentDir == other.currentDir;
        }

        struct DiskSpace
        {
            int64 bytesTotal = -1;
            int64 bytesFree = -1;
            int64 bytesAvailable = -1;
            bool valid = false;
        };

        static DiskSpace diskSpace(StringView path)
        {
            DiskSpace out;
            if (path.isEmpty())
                return out;

            std::error_code ec;
            const auto sp = std::filesystem::space(std::filesystem::path(path.toStdStringView()), ec);
            if (ec)
                return out;

            out.valid = true;
            out.bytesTotal = static_cast<int64>(sp.capacity);
            out.bytesFree = static_cast<int64>(sp.free);
            out.bytesAvailable = static_cast<int64>(sp.available);
            return out;
        }

        bool operator!=(const Dir& other) const noexcept
        {
            return !(*this == other);
        }

        StringList files(const StringList& nameFilters = {}, unsigned int sortFlags = NoSort) const
        {
            return entryList(nameFilters, Files, sortFlags);
        }

        StringList subDirs(const StringList& nameFilters = {}, unsigned int sortFlags = NoSort) const
        {
            return entryList(nameFilters, Dirs | NoDotAndDotDot, sortFlags);
        }

        auto entries(const StringList& nameFilters = {}, unsigned int filters = AllEntries) const;
        auto walk(const StringList& nameFilters = {}, unsigned int filters = AllEntries, unsigned int flags = 0x02) const;

    private:
        static bool hasInvalidNul(const std::filesystem::path& p) noexcept
        {
            return p.native().find(static_cast<std::filesystem::path::value_type>(0)) !=
                   std::filesystem::path::string_type::npos;
        }

    public:
        std::filesystem::path currentDir;
        unsigned int currentFilters = AllEntries;
        unsigned int currentSorting = Name;
        StringList currentNameFilters;
    };

    inline Dir FileInfo::dir() const
    {
        return Dir(dirPath());
    }

    /// @brief Forward directory iterator supporting recursive traversal and wildcard filters.
    ///
    /// @code
    /// DirIterator it("src", {"*.h", "*.cpp"}, Dir::Files, DirIterator::Subdirectories);
    /// while (it.hasNext())
    ///     println("{}", it.next());
    /// @endcode
    class DirIterator
    {
    public:
        enum IteratorFlag : unsigned int
        {
            NoIteratorFlags = 0x00,
            FollowSymlinks = 0x01,
            Subdirectories = 0x02
        };

        using IteratorFlags = IteratorFlag;

        friend constexpr IteratorFlag operator|(IteratorFlag lhs, IteratorFlag rhs) noexcept
        {
            return static_cast<IteratorFlag>(static_cast<unsigned int>(lhs) | static_cast<unsigned int>(rhs));
        }

        friend constexpr IteratorFlag operator&(IteratorFlag lhs, IteratorFlag rhs) noexcept
        {
            return static_cast<IteratorFlag>(static_cast<unsigned int>(lhs) & static_cast<unsigned int>(rhs));
        }

        friend constexpr IteratorFlag& operator|=(IteratorFlag& lhs, IteratorFlag rhs) noexcept
        {
            lhs = lhs | rhs;
            return lhs;
        }

        explicit DirIterator(const Dir& dir, IteratorFlag flags = NoIteratorFlags)
            : DirIterator(dir.toStdPath(), dir.nameFilters(), dir.filter(), flags)
        {
        }

        explicit DirIterator(std::filesystem::path path, IteratorFlag flags = NoIteratorFlags)
            : DirIterator(std::move(path), StringList{}, Dir::NoFilter, flags)
        {
        }

        explicit DirIterator(const String& path, IteratorFlag flags = NoIteratorFlags)
            : DirIterator(
                  path.isEmpty() ? std::filesystem::path() : std::filesystem::path(path.toStdStringView()),
                  StringList{},
                  Dir::NoFilter,
                  flags
              )
        {
        }

        explicit DirIterator(StringView path, IteratorFlag flags = NoIteratorFlags)
            : DirIterator(
                  path.isEmpty() ? std::filesystem::path() : std::filesystem::path(path.toStdStringView()),
                  StringList{},
                  Dir::NoFilter,
                  flags
              )
        {
        }

        explicit DirIterator(const char* path, IteratorFlag flags = NoIteratorFlags)
            : DirIterator(
                  (!path || *path == '\0') ? std::filesystem::path() : std::filesystem::path(path),
                  StringList{},
                  Dir::NoFilter,
                  flags
              )
        {
        }

        DirIterator(const String& path, unsigned int filters, IteratorFlag flags = NoIteratorFlags)
            : DirIterator(
                  path.isEmpty() ? std::filesystem::path() : std::filesystem::path(path.toStdStringView()),
                  StringList{},
                  filters,
                  flags
              )
        {
        }

        DirIterator(StringView path, unsigned int filters, IteratorFlag flags = NoIteratorFlags)
            : DirIterator(
                  path.isEmpty() ? std::filesystem::path() : std::filesystem::path(path.toStdStringView()),
                  StringList{},
                  filters,
                  flags
              )
        {
        }

        DirIterator(const char* path, unsigned int filters, IteratorFlag flags = NoIteratorFlags)
            : DirIterator(
                  (!path || *path == '\0') ? std::filesystem::path() : std::filesystem::path(path),
                  StringList{},
                  filters,
                  flags
              )
        {
        }

        DirIterator(std::filesystem::path path, unsigned int filters, IteratorFlag flags = NoIteratorFlags)
            : DirIterator(std::move(path), StringList{}, filters, flags)
        {
        }

        DirIterator(
            const String& path,
            StringList nameFilters,
            unsigned int filters = Dir::NoFilter,
            IteratorFlag flags = NoIteratorFlags
        )
            : DirIterator(
                  path.isEmpty() ? std::filesystem::path() : std::filesystem::path(path.toStdStringView()),
                  std::move(nameFilters),
                  filters,
                  flags
              )
        {
        }

        DirIterator(
            StringView path,
            StringList nameFilters,
            unsigned int filters = Dir::NoFilter,
            IteratorFlag flags = NoIteratorFlags
        )
            : DirIterator(
                  path.isEmpty() ? std::filesystem::path() : std::filesystem::path(path.toStdStringView()),
                  std::move(nameFilters),
                  filters,
                  flags
              )
        {
        }

        DirIterator(
            const char* path,
            StringList nameFilters,
            unsigned int filters = Dir::NoFilter,
            IteratorFlag flags = NoIteratorFlags
        )
            : DirIterator(
                  (!path || *path == '\0') ? std::filesystem::path() : std::filesystem::path(path),
                  std::move(nameFilters),
                  filters,
                  flags
              )
        {
        }

        DirIterator(
            std::filesystem::path path,
            StringList nameFilters,
            unsigned int filters = Dir::NoFilter,
            IteratorFlag flags = NoIteratorFlags
        )
            : basePath(std::move(path))
            , currentNameFilters(std::move(nameFilters))
            , currentFilters(filters)
            , currentFlags(flags)
        {
            hasActiveNameFilters = std::any_of(
                currentNameFilters.begin(),
                currentNameFilters.end(),
                [](const String& pat) noexcept { return !pat.isEmpty(); }
            );

            if (!basePath.empty() && !hasInvalidNul(basePath))
                pushDirectory(basePath);
        }

        struct EndSentinel {};

        class RangeIterator
        {
        public:
            using value_type = FileInfo;
            using difference_type = int64;

            RangeIterator() = default;
            explicit RangeIterator(DirIterator* owner) : it(owner)
            {
                advance();
            }

            FileInfo operator*() const { return current; }
            RangeIterator& operator++() { advance(); return *this; }
            void operator++(int) { ++(*this); }
            bool operator==(EndSentinel) const noexcept { return done; }
            bool operator!=(EndSentinel) const noexcept { return !done; }

        private:
            void advance()
            {
                if (!it || !it->hasNext())
                {
                    done = true;
                    return;
                }
                it->next();
                current = it->fileInfo();
                done = false;
            }

            DirIterator* it = nullptr;
            FileInfo current{};
            bool done = true;
        };

        RangeIterator begin() { return RangeIterator(this); }
        EndSentinel end() const noexcept { return {}; }

        bool hasNext() const;
        String next();
        FileInfo fileInfo() const;
        String filePath() const;
        String fileName() const;
        String path() const;

    private:
        static bool hasInvalidNul(const std::filesystem::path& p) noexcept;
        void pushDirectory(const std::filesystem::path& dirPath) const;
        bool matchesNameFilters(const String& fname) const noexcept;
        bool advanceToNext() const;

        std::filesystem::path basePath;
        StringList currentNameFilters;
        unsigned int currentFilters = Dir::NoFilter;
        IteratorFlags currentFlags = NoIteratorFlags;
        bool hasActiveNameFilters = false;

        mutable List<std::filesystem::directory_iterator> dirStack;
        mutable Set<String> visitedCanonicalDirs;
        mutable std::filesystem::path pendingEntryPath;
        mutable bool hasPendingEntry = false;

        std::filesystem::path currentEntryPath;
        bool hasCurrentEntry = false;
    };

    inline bool DirIterator::hasNext() const
    {
        return hasPendingEntry || advanceToNext();
    }

    inline String DirIterator::next()
    {
        if (!hasNext())
        {
            currentEntryPath.clear();
            hasCurrentEntry = false;
            return String();
        }

        currentEntryPath = std::move(pendingEntryPath);
        hasCurrentEntry = true;
        hasPendingEntry = false;
        return filePath();
    }

    inline FileInfo DirIterator::fileInfo() const
    {
        return hasCurrentEntry ? FileInfo(currentEntryPath) : FileInfo();
    }

    inline String DirIterator::filePath() const
    {
        return hasCurrentEntry ? String(currentEntryPath.generic_string()) : String();
    }

    inline String DirIterator::fileName() const
    {
        return hasCurrentEntry ? String(currentEntryPath.filename().generic_string()) : String();
    }

    inline String DirIterator::path() const
    {
        return basePath.empty() ? String() : String(basePath.generic_string());
    }

    inline bool DirIterator::hasInvalidNul(const std::filesystem::path& p) noexcept
    {
        return p.native().find(static_cast<std::filesystem::path::value_type>(0)) !=
               std::filesystem::path::string_type::npos;
    }

    inline void DirIterator::pushDirectory(const std::filesystem::path& dirPath) const
    {
        std::error_code ec;
        if (!std::filesystem::is_directory(dirPath, ec) || ec)
            return;

        if ((currentFlags & FollowSymlinks) != 0)
        {
            std::error_code canonEc;
            const auto canonPath = std::filesystem::weakly_canonical(dirPath, canonEc);
            const String key(canonEc ? dirPath.generic_string() : canonPath.generic_string());
            if (visitedCanonicalDirs.contains(key))
                return;
            visitedCanonicalDirs.insert(key);
        }

        std::error_code iterEc;
        std::filesystem::directory_iterator it(
            dirPath, std::filesystem::directory_options::skip_permission_denied, iterEc
        );
        if (!iterEc && it != std::filesystem::directory_iterator())
            dirStack.append(std::move(it));
    }

    inline bool DirIterator::matchesNameFilters(const String& fname) const noexcept
    {
        if (!hasActiveNameFilters)
            return true;

        return std::any_of(
            currentNameFilters.begin(),
            currentNameFilters.end(),
            [&fname](const String& pat) noexcept {
                return !pat.isEmpty() && fname.matchesWildcard(pat.view(), CaseInsensitive);
            }
        );
    }

    inline bool DirIterator::advanceToNext() const
    {
        const unsigned int effectiveFilters = (currentFilters == Dir::NoFilter) ? Dir::AllEntries : currentFilters;
        const unsigned int typeMask = effectiveFilters & Dir::AllEntries;
        const bool includeDirs = (typeMask == 0) || ((effectiveFilters & Dir::Dirs) != 0);
        const bool includeFiles = (typeMask == 0) || ((effectiveFilters & Dir::Files) != 0);
        const bool includeHidden = (effectiveFilters & Dir::Hidden) != 0;
        const bool recurseSubdirs = (currentFlags & Subdirectories) != 0;
        const bool followSymlinks = (currentFlags & FollowSymlinks) != 0;

        while (!dirStack.isEmpty())
        {
            auto& topIt = dirStack.last();
            if (topIt == std::filesystem::directory_iterator())
            {
                dirStack.removeLast();
                continue;
            }

            const std::filesystem::directory_entry entry = *topIt;

            std::error_code incEc;
            topIt.increment(incEc);
            if (incEc || topIt == std::filesystem::directory_iterator())
                dirStack.removeLast();

            const std::filesystem::path entryPath = entry.path();
            const String fname(entryPath.filename().generic_string());

            if (!includeHidden && fname.startsWith("."))
                continue;

            std::error_code symEc;
            const bool isSymLink = entry.is_symlink(symEc);

            std::error_code dirEc;
            const bool isDirectory = entry.is_directory(dirEc);
            if (dirEc && !isSymLink)
                continue;

            if (recurseSubdirs && isDirectory && (!isSymLink || followSymlinks))
                pushDirectory(entryPath);

            if (isDirectory && !includeDirs)
                continue;

            if (!isDirectory && !includeFiles)
                continue;

            if (!isDirectory && !matchesNameFilters(fname))
                continue;

            pendingEntryPath = entryPath;
            hasPendingEntry = true;
            return true;
        }

        return false;
    }

    struct NoSkipFilePred {};
    struct ArchiveResult;

    struct Overwrite
    {
        bool enabled = true;
        explicit constexpr Overwrite(bool allowOverwrite = true) noexcept : enabled(allowOverwrite) {}
    };

    struct DirBatchResult
    {
        bool ok = false;
        bool canceled = false;
        sizetype count = 0;
        uint64 totalBytes = 0;
        String errorString;

        explicit constexpr operator bool() const noexcept { return ok; }
    };

    namespace DirDetail
    {
        template <typename T>
        concept CancelTokenLike = requires(const T& tok) {
            { tok.isCanceled() } -> std::convertible_to<bool>;
        };

        struct BatchOptions
        {
            bool overwrite = true;
            const void* tokenPtr = nullptr;
            bool (*isCanceledFn)(const void*) noexcept = nullptr;

            bool isCanceled() const noexcept
            {
                return isCanceledFn != nullptr && isCanceledFn(tokenPtr);
            }
        };

        inline void applyBatchOption(BatchOptions& opts, Overwrite ov) noexcept
        {
            opts.overwrite = ov.enabled;
        }

        template <CancelTokenLike Token>
        inline void applyBatchOption(BatchOptions& opts, const Token& tok) noexcept
        {
            opts.tokenPtr = &tok;
            opts.isCanceledFn = [](const void* p) noexcept -> bool {
                return static_cast<const Token*>(p)->isCanceled();
            };
        }
    } // namespace DirDetail

    template <typename Pred = Detail::AllTextPassPred, typename StopPred = Detail::AllTextPassPred, typename SkipPred = NoSkipFilePred>
    class DirEntryRange
    {
    public:
        struct EndSentinel {};

        class Iterator
        {
        public:
            using value_type = FileInfo;
            using difference_type = int64;

            Iterator() = default;
            Iterator(std::shared_ptr<DirIterator> iter, const Pred* p, const StopPred* sp, const SkipPred* skp, sizetype maxN, sizetype skipN)
                : dirIt(std::move(iter)), pred(p), stopPred(sp), skipPred(skp), toSkip(skipN), remaining(maxN)
            {
                satisfy();
            }

            const FileInfo& operator*() const noexcept { return current; }
            const FileInfo* operator->() const noexcept { return &current; }
            Iterator& operator++() { if (remaining > 0) --remaining; satisfy(); return *this; }
            void operator++(int) { ++(*this); }
            bool operator==(EndSentinel) const noexcept { return done; }
            bool operator!=(EndSentinel) const noexcept { return !done; }

        private:
            void satisfy()
            {
                if (remaining == 0 || !dirIt) { done = true; return; }
                while (dirIt->hasNext())
                {
                    dirIt->next();
                    FileInfo info = dirIt->fileInfo();
                    if constexpr (!std::is_same_v<Pred, Detail::AllTextPassPred>)
                        if (!(*pred)(info)) continue;
                    if constexpr (!std::is_same_v<SkipPred, NoSkipFilePred>)
                    {
                        if (skippingWhile) { if ((*skipPred)(info)) continue; skippingWhile = false; }
                    }
                    if constexpr (!std::is_same_v<StopPred, Detail::AllTextPassPred>)
                        if (!(*stopPred)(info)) { done = true; return; }
                    if (toSkip > 0) { --toSkip; continue; }
                    current = std::move(info);
                    done = false;
                    return;
                }
                done = true;
            }

            std::shared_ptr<DirIterator> dirIt;
            const Pred* pred = nullptr;
            const StopPred* stopPred = nullptr;
            const SkipPred* skipPred = nullptr;
            FileInfo current{};
            sizetype toSkip = 0;
            sizetype remaining = static_cast<sizetype>(-1);
            bool skippingWhile = true;
            bool done = true;
        };

        DirEntryRange(std::filesystem::path r, StringList f, unsigned int df, DirIterator::IteratorFlags fl,
                      Pred p = {}, StopPred sp = {}, SkipPred skp = {}, sizetype maxN = static_cast<sizetype>(-1), sizetype skipN = 0)
            : rootPath(std::move(r)), nameFilters(std::move(f)), entryFilters(df), iterFlags(fl),
              pred(std::move(p)), stopPred(std::move(sp)), skipPred(std::move(skp)), limitCount(maxN), skipCount(skipN) {}

        Iterator begin() const
        {
            auto it = std::make_shared<DirIterator>(rootPath, nameFilters, entryFilters, iterFlags);
            return Iterator(std::move(it), &pred, &stopPred, &skipPred, limitCount, skipCount);
        }
        EndSentinel end() const noexcept { return {}; }

        template <typename NextPred> requires std::predicate<NextPred, const FileInfo&>
        auto where(NextPred nextPred) const
        {
            auto nextP = [&]() {
                if constexpr (std::is_same_v<Pred, Detail::AllTextPassPred>) return std::move(nextPred);
                else return [prev = pred, next = std::move(nextPred)](const FileInfo& f) { return prev(f) && next(f); };
            }();
            return DirEntryRange<decltype(nextP), StopPred, SkipPred>(rootPath, nameFilters, entryFilters, iterFlags, std::move(nextP), stopPred, skipPred, limitCount, skipCount);
        }

        template <typename NextStop> requires std::predicate<NextStop, const FileInfo&>
        auto takeWhile(NextStop nextStop) const
        {
            auto nextS = [&]() {
                if constexpr (std::is_same_v<StopPred, Detail::AllTextPassPred>) return std::move(nextStop);
                else return [prev = stopPred, next = std::move(nextStop)](const FileInfo& f) { return prev(f) && next(f); };
            }();
            return DirEntryRange<Pred, decltype(nextS), SkipPred>(rootPath, nameFilters, entryFilters, iterFlags, pred, std::move(nextS), skipPred, limitCount, skipCount);
        }

        template <typename NextSkip> requires std::predicate<NextSkip, const FileInfo&>
        auto skipWhile(NextSkip nextSkip) const
        {
            auto nextK = [&]() {
                if constexpr (std::is_same_v<SkipPred, NoSkipFilePred>) return std::move(nextSkip);
                else return [prev = skipPred, next = std::move(nextSkip)](const FileInfo& f) { return prev(f) || next(f); };
            }();
            return DirEntryRange<Pred, StopPred, decltype(nextK)>(rootPath, nameFilters, entryFilters, iterFlags, pred, stopPred, std::move(nextK), limitCount, skipCount);
        }

        auto skip(sizetype n) const { return DirEntryRange<Pred, StopPred, SkipPred>(rootPath, nameFilters, entryFilters, iterFlags, pred, stopPred, skipPred, limitCount, skipCount + n); }
        auto limit(sizetype n) const { return DirEntryRange<Pred, StopPred, SkipPred>(rootPath, nameFilters, entryFilters, iterFlags, pred, stopPred, skipPred, n < limitCount ? n : limitCount, skipCount); }
        auto first(sizetype n) const { return limit(n); }
        auto skipFirst(sizetype n) const { return skip(n); }

        template <typename Fn> auto inspect(Fn fn) const
        {
            return where(
                [f = std::move(fn)](const FileInfo& info)
                {
                    f(info);
                    return true;
                }
            );
        }

        template <typename... Args>
        auto log(StringView fmt, Args&&... args) const
        {
            auto seqIdx = std::make_shared<std::size_t>(0);
            return where(
                [fmtStr = String(fmt),
                 tup = makeTuple(std::forward<Args>(args)...),
                 seqIdx](const FileInfo& info)
                {
                    Detail::QueryIndexScope idxScope((*seqIdx)++);
                    std::apply(
                        [&](const auto&... unpacked)
                        {
                            println(fmtStr.toStdStringView(), Detail::evalQueryArg(unpacked, info)...);
                        },
                        tup
                    );
                    return true;
                }
            );
        }

        template <typename... Opts>
        ArchiveResult packTo(StringView archivePath, Opts&&... opts) const;

        template <typename... Opts>
        DirBatchResult copyTo(StringView destinationDir, Opts&&... opts) const
        {
            DirDetail::BatchOptions parsed;
            (DirDetail::applyBatchOption(parsed, std::forward<Opts>(opts)), ...);

            DirBatchResult res;
            if (parsed.isCanceled())
            {
                res.canceled = true;
                res.errorString = "Directory copy canceled";
                return res;
            }

            if (destinationDir.isEmpty())
            {
                res.errorString = "Destination directory cannot be empty";
                return res;
            }

            if (!Dir::makePath(destinationDir))
            {
                res.errorString = "Failed to create destination directory";
                return res;
            }

            std::error_code ecBase;
            std::filesystem::path absBase = std::filesystem::weakly_canonical(rootPath, ecBase);
            if (ecBase)
                absBase = rootPath.lexically_normal();

            const std::filesystem::path dstBase(destinationDir.toStdStringView());
            const auto copyOpts = parsed.overwrite
                                      ? std::filesystem::copy_options::overwrite_existing
                                      : std::filesystem::copy_options::skip_existing;

            for (const FileInfo& entry : *this)
            {
                if (parsed.isCanceled())
                {
                    res.canceled = true;
                    res.errorString = "Directory copy canceled";
                    return res;
                }

                std::error_code ecItem;
                const std::filesystem::path itemStdPath(entry.filePath().toStdStringView());
                std::filesystem::path absItem = std::filesystem::weakly_canonical(itemStdPath, ecItem);
                if (ecItem)
                    absItem = itemStdPath.lexically_normal();

                std::filesystem::path relStd = absItem.lexically_relative(absBase);
                String relPath(relStd.generic_string());
                if (relPath.isEmpty() || relPath == ".")
                    relPath = entry.fileName();
                if (relPath.startsWith("..") || relPath.contains("/../"))
                {
                    res.errorString = "Unsafe relative path rejected during copyTo";
                    return res;
                }

                const std::filesystem::path targetPath = dstBase / std::filesystem::path(relPath.toStdStringView());
                std::error_code ecOp;
                if (entry.isDir())
                {
                    std::filesystem::create_directories(targetPath, ecOp);
                    if (ecOp)
                    {
                        res.errorString = String("Failed to create directory: ") + relPath;
                        return res;
                    }
                    ++res.count;
                }
                else if (entry.isFile())
                {
                    if (targetPath.has_parent_path())
                    {
                        std::filesystem::create_directories(targetPath.parent_path(), ecOp);
                        if (ecOp)
                        {
                            res.errorString = String("Failed to create parent directory for: ") + relPath;
                            return res;
                        }
                    }
                    const bool existedBefore = std::filesystem::exists(targetPath, ecOp);
                    ecOp.clear();
                    const bool copied = std::filesystem::copy_file(itemStdPath, targetPath, copyOpts, ecOp);
                    if (ecOp)
                    {
                        res.errorString = String("Failed to copy file: ") + relPath;
                        return res;
                    }
                    if (copied || !existedBefore)
                    {
                        ++res.count;
                        res.totalBytes += static_cast<uint64>(entry.size());
                    }
                }
            }

            if (parsed.isCanceled())
            {
                res.canceled = true;
                res.errorString = "Directory copy canceled";
                return res;
            }

            res.ok = true;
            return res;
        }

        template <typename... Opts>
        DirBatchResult removeAll(Opts&&... opts) const
        {
            DirDetail::BatchOptions parsed;
            (DirDetail::applyBatchOption(parsed, std::forward<Opts>(opts)), ...);

            DirBatchResult res;
            if (parsed.isCanceled())
            {
                res.canceled = true;
                res.errorString = "Directory cleanup canceled";
                return res;
            }

            List<std::filesystem::path> dirsToRemove;
            for (const FileInfo& entry : *this)
            {
                if (parsed.isCanceled())
                {
                    res.canceled = true;
                    res.errorString = "Directory cleanup canceled";
                    return res;
                }

                const std::filesystem::path itemStdPath(entry.filePath().toStdStringView());
                if (entry.isDir())
                {
                    dirsToRemove.append(itemStdPath);
                }
                else
                {
                    const uint64 sz = static_cast<uint64>(entry.size());
                    std::error_code ecRm;
                    if (!std::filesystem::remove(itemStdPath, ecRm) || ecRm)
                    {
                        res.errorString = String("Failed to remove file: ") + entry.filePath();
                        return res;
                    }
                    ++res.count;
                    res.totalBytes += sz;
                }
            }

            std::sort(
                dirsToRemove.begin(),
                dirsToRemove.end(),
                [](const std::filesystem::path& a, const std::filesystem::path& b) {
                    return a.generic_string().size() > b.generic_string().size();
                }
            );

            for (const auto& dirPath : dirsToRemove)
            {
                if (parsed.isCanceled())
                {
                    res.canceled = true;
                    res.errorString = "Directory cleanup canceled";
                    return res;
                }
                std::error_code ecRm;
                if (std::filesystem::remove(dirPath, ecRm) && !ecRm)
                    ++res.count;
            }

            res.ok = true;
            return res;
        }

        FileInfo first() const { auto it = begin(); return (it != end()) ? *it : FileInfo{}; }
        bool any() const { return begin() != end(); }
        sizetype count() const { sizetype c = 0; for ([[maybe_unused]] const FileInfo& f : *this) ++c; return c; }
        uint64 totalSize() const
        {
            uint64 total = 0;
            for (const FileInfo& f : *this)
            {
                if (f.isFile())
                {
                    const int64 sz = f.size();
                    if (sz > 0)
                        total += static_cast<uint64>(sz);
                }
            }
            return total;
        }
        List<FileInfo> toList() const { List<FileInfo> out; for (const FileInfo& f : *this) out.append(f); return out; }

    private:
        std::filesystem::path rootPath;
        StringList nameFilters;
        unsigned int entryFilters = Dir::AllEntries;
        DirIterator::IteratorFlags iterFlags = DirIterator::NoIteratorFlags;
        Pred pred;
        StopPred stopPred;
        [[no_unique_address]] SkipPred skipPred{};
        sizetype limitCount = static_cast<sizetype>(-1);
        sizetype skipCount = 0;
    };

    inline auto Dir::entries(const StringList& nameFilters, unsigned int filters) const
    {
        return DirEntryRange<>(currentDir, nameFilters, filters, DirIterator::NoIteratorFlags);
    }

    inline auto Dir::walk(const StringList& nameFilters, unsigned int filters, unsigned int flags) const
    {
        return DirEntryRange<>(currentDir, nameFilters, filters, static_cast<DirIterator::IteratorFlags>(flags | DirIterator::Subdirectories));
    }
} // namespace Kite
