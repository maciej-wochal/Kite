// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "ByteArray.h"
#include "Dir.h"
#include "File.h"
#include "FileInfo.h"
#include "String.h"

#include <cstdint>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#ifdef max
#undef max
#endif
#ifdef min
#undef min
#endif
#elif defined(__APPLE__)
#include <sys/mount.h>
#include <sys/param.h>
#else
#include <sys/statvfs.h>
#endif

namespace Kite
{
    class StorageInfo
    {
    public:
        StorageInfo() = default;

        explicit StorageInfo(StringView path)
        {
            setPath(path);
        }

        explicit StorageInfo(const Dir& dir)
        {
            setPath(dir.absolutePath());
        }

        void setPath(StringView path)
        {
            *this = StorageInfo();
            if (path.isEmpty())
                return;

            const FileInfo targetInfo(path);
            const String absTarget = targetInfo.absoluteFilePath();
            const String effectiveTarget = absTarget.isEmpty() ? Dir::cleanPath(path) : absTarget;

            const auto space = Dir::diskSpace(effectiveTarget);
            if (!space.valid)
                return;

            m_valid = true;
            m_ready = true;
            m_bytesTotal = space.bytesTotal;
            m_bytesFree = space.bytesFree;
            m_bytesAvailable = space.bytesAvailable;
            m_rootPath = effectiveTarget;

            const auto volumes = mountedVolumes();
            std::size_t bestLen = 0;
            for (const auto& vol : volumes)
            {
                const String rp = vol.rootPath();
                if (!rp.isEmpty() && m_rootPath.startsWith(rp.view()) && rp.size() >= bestLen)
                {
                    bestLen = rp.size();
                    m_rootPath = rp;
                    m_device = vol.device();
                    m_fsType = vol.fileSystemType();
                    m_name = vol.name();
                    m_readOnly = vol.isReadOnly();
                }
            }

            if (m_rootPath.isEmpty())
                m_rootPath = FileInfo(effectiveTarget).rootPath();
        }

        void refresh()
        {
            if (!m_rootPath.isEmpty())
                setPath(m_rootPath);
        }

        bool isValid() const noexcept
        {
            return m_valid;
        }

        bool isReady() const noexcept
        {
            return m_ready;
        }

        bool isReadOnly() const noexcept
        {
            return m_readOnly;
        }

        String rootPath() const
        {
            return m_rootPath;
        }

        ByteArray device() const
        {
            return m_device;
        }

        ByteArray fileSystemType() const
        {
            return m_fsType;
        }

        String name() const
        {
            return m_name;
        }

        String displayName() const
        {
            return m_name.isEmpty() ? m_rootPath : m_name;
        }

        int64 bytesTotal() const noexcept
        {
            return m_bytesTotal;
        }

        int64 bytesFree() const noexcept
        {
            return m_bytesFree;
        }

        int64 bytesAvailable() const noexcept
        {
            return m_bytesAvailable;
        }

        bool isRoot() const
        {
            return m_rootPath == root().rootPath();
        }

        static StorageInfo root()
        {
#ifdef _WIN32
            wchar_t sysDir[MAX_PATH]{};
            if (GetSystemDirectoryW(sysDir, MAX_PATH) > 0)
            {
                const String sysPath = wideToUtf8(sysDir);
                const String rootDrive = FileInfo(sysPath).rootPath();
                return StorageInfo(rootDrive.isEmpty() ? String("C:/") : rootDrive);
            }
            return StorageInfo("C:/");
#else
            return StorageInfo("/");
#endif
        }

        static List<StorageInfo> mountedVolumes()
        {
            List<StorageInfo> list;

#ifdef _WIN32
            wchar_t drives[512]{};
            const DWORD len = GetLogicalDriveStringsW(511, drives);
            const wchar_t* cur = drives;
            while (len > 0 && *cur != L'\0')
            {
                const String driveRoot = Dir::cleanPath(wideToUtf8(cur));
                const UINT dtype = GetDriveTypeW(cur);
                if (dtype != DRIVE_UNKNOWN && dtype != DRIVE_NO_ROOT_DIR)
                {
                    StorageInfo info;
                    info.m_rootPath = driveRoot;
                    info.m_device = info.m_rootPath.toByteArray();
                    info.m_valid = true;

                    wchar_t volName[MAX_PATH]{};
                    wchar_t fsName[MAX_PATH]{};
                    DWORD flags = 0;
                    if (GetVolumeInformationW(cur, volName, MAX_PATH, nullptr, nullptr, &flags, fsName, MAX_PATH))
                    {
                        info.m_name = wideToUtf8(volName);
                        info.m_fsType = wideToUtf8(fsName).toByteArray();
                        info.m_readOnly = (flags & FILE_READ_ONLY_VOLUME) != 0;
                    }

                    const auto sp = Dir::diskSpace(driveRoot);
                    if (sp.valid)
                    {
                        info.m_ready = true;
                        info.m_bytesTotal = sp.bytesTotal;
                        info.m_bytesFree = sp.bytesFree;
                        info.m_bytesAvailable = sp.bytesAvailable;
                    }
                    list.push_back(std::move(info));
                }
                cur += std::wcslen(cur) + 1;
            }
#elif defined(__APPLE__)
            struct statfs* mounts = nullptr;
            const int count = getmntinfo(&mounts, MNT_NOWAIT);
            for (int i = 0; i < count; ++i)
            {
                StorageInfo info;
                info.m_device = ByteArray(mounts[i].f_mntfromname);
                info.m_rootPath = String(mounts[i].f_mntonname);
                info.m_fsType = ByteArray(mounts[i].f_fstypename);
                info.m_readOnly = (mounts[i].f_flags & MNT_RDONLY) != 0;
                info.m_valid = true;

                const auto sp = Dir::diskSpace(info.m_rootPath);
                if (sp.valid)
                {
                    info.m_ready = true;
                    info.m_bytesTotal = sp.bytesTotal;
                    info.m_bytesFree = sp.bytesFree;
                    info.m_bytesAvailable = sp.bytesAvailable;
                }
                list.push_back(std::move(info));
            }
#else
            File mounts("/proc/mounts");
            if (!mounts.open(File::ReadOnly))
                return list;

            static const StringList virtualFs{
                "proc", "sysfs", "devpts", "cgroup", "cgroup2", "securityfs", "debugfs", "tracefs", "configfs"};

            for (const auto& line : mounts.readAll().split('\n', String::SkipEmptyParts))
            {
                const StringList cols = line.split(' ', String::SkipEmptyParts);
                if (cols.size() < 4)
                    continue;

                const String& dev = cols[0];
                const String& mnt = cols[1];
                const String& fstype = cols[2];
                const String& opts = cols[3];

                if (virtualFs.contains(fstype))
                    continue;

                StorageInfo info;
                info.m_device = dev.toByteArray();
                info.m_rootPath = mnt;
                info.m_fsType = fstype.toByteArray();
                info.m_readOnly = opts.split(',').contains("ro");
                info.m_valid = true;

                const auto sp = Dir::diskSpace(mnt);
                if (sp.valid)
                {
                    info.m_ready = true;
                    info.m_bytesTotal = sp.bytesTotal;
                    info.m_bytesFree = sp.bytesFree;
                    info.m_bytesAvailable = sp.bytesAvailable;
                }
                list.push_back(std::move(info));
            }
#endif
            return list;
        }

        bool operator==(const StorageInfo& other) const noexcept
        {
            return m_rootPath == other.m_rootPath && m_device == other.m_device;
        }

        bool operator!=(const StorageInfo& other) const noexcept
        {
            return !(*this == other);
        }

    private:
#ifdef _WIN32
        static String wideToUtf8(const wchar_t* wstr)
        {
            if (!wstr || *wstr == L'\0')
                return {};
            const int needed = WideCharToMultiByte(CP_UTF8, 0, wstr, -1, nullptr, 0, nullptr, nullptr);
            if (needed <= 1)
                return {};
            String utf8(static_cast<std::size_t>(needed - 1), '\0');
            WideCharToMultiByte(CP_UTF8, 0, wstr, -1, utf8.data(), needed, nullptr, nullptr);
            return utf8;
        }
#endif

        String m_rootPath;
        ByteArray m_device;
        ByteArray m_fsType;
        String m_name;
        int64 m_bytesTotal = -1;
        int64 m_bytesFree = -1;
        int64 m_bytesAvailable = -1;
        bool m_valid = false;
        bool m_ready = false;
        bool m_readOnly = false;
    };
} // namespace Kite
