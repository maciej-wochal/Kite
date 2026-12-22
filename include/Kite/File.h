// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "String.h"
#include "ByteArray.h"
#include "Thread.h"
#include "Timer.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <memory>
#include <string>
#include <system_error>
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
#include <cerrno>
#include <csignal>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#endif

#define KITE_FILE_DEFINED

namespace Kite
{
    class DateTime;
    class TextStream;

    /// @brief Cross-platform file I/O class with one-liner read/write helpers and lazy line ranges.
    ///
    /// @code
    /// File::writeText("config.txt", "mode=auto\n");
    /// for (StringView line : File::lines("config.txt"))
    ///     println("{}", line);
    /// @endcode
    class File
    {
    public:
        enum OpenMode : unsigned int
        {
            ReadOnly,
            WriteOnly,
            ReadWrite,
            Append
        };

        enum Permission : unsigned int
        {
            ReadOwner = 0x4000,
            WriteOwner = 0x2000,
            ExeOwner = 0x1000,
            ReadUser = 0x0400,
            WriteUser = 0x0200,
            ExeUser = 0x0100,
            ReadGroup = 0x0040,
            WriteGroup = 0x0020,
            ExeGroup = 0x0010,
            ReadOther = 0x0004,
            WriteOther = 0x0002,
            ExeOther = 0x0001
        };

        using Permissions = unsigned int;

        File() = default;

        explicit File(std::filesystem::path path) : filePath(std::move(path)) {}

        explicit File(const char* path) : filePath(path ? path : "") {}

        explicit File(const String& path) : filePath(path.toStdString()) {}

        explicit File(StringView path) : filePath(path.toStdStringView()) {}

        File(const char* path, OpenMode mode) : filePath(path ? path : "")
        {
            open(mode);
        }

        File(const String& path, OpenMode mode) : filePath(path.toStdString())
        {
            open(mode);
        }

        File(StringView path, OpenMode mode) : filePath(path.toStdStringView())
        {
            open(mode);
        }

        File(const std::filesystem::path& path, OpenMode mode) : filePath(path)
        {
            open(mode);
        }

        File(const File&) = delete;
        File& operator=(const File&) = delete;

        File(File&& other) noexcept
            : filePath(std::move(other.filePath)), stream(std::move(other.stream)), lastErr(std::move(other.lastErr)),
              canRead(std::exchange(other.canRead, false)), canWrite(std::exchange(other.canWrite, false))
        {
        }

        File& operator=(File&& other) noexcept
        {
            if (this != &other)
            {
                close();
                filePath = std::move(other.filePath);
                stream = std::move(other.stream);
                lastErr = std::move(other.lastErr);
                canRead = std::exchange(other.canRead, false);
                canWrite = std::exchange(other.canWrite, false);
            }

            return *this;
        }

        ~File()
        {
            close();
        }

        String errorString() const
        {
            return lastErr;
        }

        bool open(const char* path, OpenMode mode)
        {
            setFileName(path);
            return open(mode);
        }

        bool open(const String& path, OpenMode mode)
        {
            setFileName(path);
            return open(mode);
        }

        bool open(StringView path, OpenMode mode)
        {
            setFileName(path);
            return open(mode);
        }

        bool open(const std::filesystem::path& path, OpenMode mode)
        {
            setFileName(path);
            return open(mode);
        }

        bool open(OpenMode mode)
        {
            close();
            lastErr.clear();

            if (filePath.empty())
            {
                lastErr = "File path is empty";
                return false;
            }
            if (filePath.native().find(static_cast<std::filesystem::path::value_type>(0)) !=
                std::filesystem::path::string_type::npos)
            {
                lastErr = "File path contains invalid NUL byte";
                return false;
            }

            std::ios::openmode flags = std::ios::binary;

            switch (mode)
            {
                case ReadOnly: flags |= std::ios::in; break;

                case WriteOnly: flags |= std::ios::out | std::ios::trunc; break;

                case ReadWrite: flags |= std::ios::in | std::ios::out; break;

                case Append: flags |= std::ios::out | std::ios::app; break;

                default: return false;
            }

            stream.open(filePath, flags);

            if (!stream.is_open() && mode == ReadWrite)
            {
                stream.clear();

                std::ofstream create(filePath, std::ios::binary);
                if (!create)
                    return false;

                create.close();
                stream.open(filePath, flags);
            }

            if (stream.is_open())
            {
                canRead = (mode == ReadOnly || mode == ReadWrite);
                canWrite = (mode == WriteOnly || mode == ReadWrite || mode == Append);
                return true;
            }

            lastErr = "Cannot open file: " + String(filePath.string());
            return false;
        }

        void close() noexcept
        {
            if (stream.is_open())
                stream.close();

            canRead = false;
            canWrite = false;
        }

        bool isOpen() const noexcept
        {
            return stream.is_open();
        }

        explicit operator bool() const noexcept
        {
            return isOpen();
        }

        static File openRead(StringView path)
        {
            File f(path);
            f.open(ReadOnly);
            return f;
        }

        static File openWrite(StringView path)
        {
            File f(path);
            f.open(WriteOnly);
            return f;
        }

        static File openAppend(StringView path)
        {
            File f(path);
            f.open(Append);
            return f;
        }

        bool flush()
        {
            if (!isOpen())
                return false;

            stream.flush();
            return stream.good();
        }

        String readAll()
        {
            String result;
            readAll(result);
            return result;
        }

        bool readAll(String& result)
        {
            result.clear();

            if (!isOpen() || !canRead)
                return false;

            const std::streampos curPos = stream.tellg();
            if (curPos != std::streampos(-1))
            {
                stream.seekg(0, std::ios::end);
                const std::streampos endPos = stream.tellg();
                if (endPos != std::streampos(-1) && endPos >= curPos)
                    result.reserve(static_cast<sizetype>(endPos - curPos));
                stream.clear();
                stream.seekg(curPos);
            }

            char chunk[16384];
            while (stream)
            {
                stream.read(chunk, static_cast<std::streamsize>(sizeof(chunk)));
                const std::streamsize count = stream.gcount();
                if (count > 0)
                    result.append(StringView(chunk, static_cast<sizetype>(count)));
            }

            if (stream.bad())
            {
                result.clear();
                return false;
            }

            stream.clear();
            return true;
        }

        String read(sizetype maxSize)
        {
            if (!isOpen() || !canRead || maxSize == 0)
                return {};

            String buffer(maxSize, '\0');
            stream.read(buffer.data(), static_cast<std::streamsize>(maxSize));
            const auto bytesRead = stream.gcount();
            if (bytesRead <= 0)
                return {};

            buffer.resize(static_cast<sizetype>(bytesRead));
            return buffer;
        }

        TextLine readLine()
        {
            if (!isOpen() || !canRead)
                return {};

            String line;
            if (!Kite::getline(stream, line))
                return {};

            return TextLine(std::move(line), true);
        }

        StringList readAllLines()
        {
            StringList lines;
            if (!isOpen() || !canRead)
                return lines;

            String line;
            while (Kite::getline(stream, line))
                lines.append(std::move(line));

            return lines;
        }

        ByteArray readBytes()
        {
            ByteArray result;
            if (!isOpen() || !canRead)
                return result;

            const std::streampos curPos = stream.tellg();
            if (curPos != std::streampos(-1))
            {
                stream.seekg(0, std::ios::end);
                const std::streampos endPos = stream.tellg();
                stream.clear();
                stream.seekg(curPos);

                if (endPos != std::streampos(-1) && endPos >= curPos)
                {
                    const auto remaining = static_cast<sizetype>(endPos - curPos);
                    if (remaining > 0)
                    {
                        result.resizeUninitialized(remaining);
                        stream.read(reinterpret_cast<char*>(result.data()), static_cast<std::streamsize>(remaining));
                        const std::streamsize count = stream.gcount();
                        if (stream.bad())
                        {
                            result.clear();
                            return result;
                        }
                        if (count <= 0)
                        {
                            result.clear();
                            stream.clear();
                            return result;
                        }
                        result.resizeUninitialized(static_cast<sizetype>(count));
                        if (static_cast<sizetype>(count) < remaining)
                        {
                            stream.clear();
                            return result;
                        }
                    }
                }
            }

            char chunk[16384];
            while (stream)
            {
                stream.read(chunk, static_cast<std::streamsize>(sizeof(chunk)));
                const std::streamsize count = stream.gcount();
                if (count > 0)
                    result.append(chunk, static_cast<sizetype>(count));
            }

            if (stream.bad())
                result.clear();
            else
                stream.clear();

            return result;
        }

        ByteArray readBytes(sizetype maxSize)
        {
            ByteArray result;
            if (!isOpen() || !canRead || maxSize == 0)
                return result;

            result.resizeUninitialized(maxSize);
            stream.read(reinterpret_cast<char*>(result.data()), static_cast<std::streamsize>(maxSize));
            const std::streamsize bytesRead = stream.gcount();
            if (bytesRead > 0)
                result.resizeUninitialized(static_cast<sizetype>(bytesRead));
            else
                result.clear();

            return result;
        }

        bool writeBytes(ByteArrayView data)
        {
            if (data.isEmpty())
                return isOpen() && canWrite && stream.good();

            return write(StringView(data.data(), data.size()));
        }

        std::uintmax_t pos()
        {
            if (!isOpen())
                return 0;

            const auto position = canRead ? stream.tellg() : stream.tellp();
            return position < 0 ? 0 : static_cast<std::uintmax_t>(position);
        }

        bool seek(std::uintmax_t offset)
        {
            if (!isOpen())
                return false;

            if (offset > static_cast<std::uintmax_t>(std::numeric_limits<std::streamoff>::max()))
                return false;

            stream.clear();
            const auto off = static_cast<std::streamoff>(offset);
            if (canRead)
                stream.seekg(off, std::ios::beg);
            if (canWrite)
                stream.seekp(off, std::ios::beg);

            return stream.good();
        }

        bool atEnd()
        {
            if (!isOpen() || !canRead)
                return true;

            return stream.peek() == std::fstream::traits_type::eof();
        }

        bool copy(const std::filesystem::path& targetPath, bool overwrite = false) const
        {
            std::error_code error;
            const auto options = overwrite ? std::filesystem::copy_options::overwrite_existing
                                           : std::filesystem::copy_options::none;

            return std::filesystem::copy_file(filePath, targetPath, options, error) && !error;
        }

        bool copy(const String& targetPath, bool overwrite = false) const
        {
            return copy(std::filesystem::path(targetPath.toStdString()), overwrite);
        }

        bool copy(StringView targetPath, bool overwrite = false) const
        {
            return copy(std::filesystem::path(targetPath.toStdStringView()), overwrite);
        }

        bool copy(const char* targetPath, bool overwrite = false) const
        {
            return copy(std::filesystem::path(targetPath ? targetPath : ""), overwrite);
        }

        bool rename(const std::filesystem::path& newPath)
        {
            close();
            std::error_code error;
            std::filesystem::rename(filePath, newPath, error);
            if (error)
                return false;

            filePath = newPath;
            return true;
        }

        bool rename(const String& newPath)
        {
            return rename(std::filesystem::path(newPath.toStdString()));
        }

        bool rename(StringView newPath)
        {
            return rename(std::filesystem::path(newPath.toStdStringView()));
        }

        bool rename(const char* newPath)
        {
            return rename(std::filesystem::path(newPath ? newPath : ""));
        }

        static bool rename(const String& oldName, const String& newName)
        {
            return File(oldName).rename(newName);
        }

        bool write(StringView data)
        {
            if (!isOpen() || !canWrite || !stream.good())
                return false;

            if (data.size() > static_cast<std::uintmax_t>(std::numeric_limits<std::streamsize>::max()))
            {
                return false;
            }

            if (!data.isEmpty())
            {
                stream.write(data.data(), static_cast<std::streamsize>(data.size()));
            }

            return stream.good();
        }

        bool writeLine(StringView line)
        {
            return write(line) && write("\n");
        }

        bool exists() const
        {
            std::error_code error;
            const bool result = std::filesystem::exists(filePath, error);
            return result && !error;
        }

        static bool exists(StringView fileName)
        {
            if (fileName.isEmpty() || fileName.contains('\0'))
                return false;
            std::error_code error;
            const bool result = std::filesystem::exists(std::filesystem::path(fileName.toStdStringView()), error);
            return result && !error;
        }

        bool remove()
        {
            close();

            std::error_code error;
            return std::filesystem::remove(filePath, error) && !error;
        }

        static bool remove(StringView fileName)
        {
            return File(fileName).remove();
        }

        bool createSymlink(StringView linkName) const
        {
            if (filePath.empty() || linkName.isEmpty() || linkName.contains('\0'))
                return false;

            std::error_code error;
            std::filesystem::create_symlink(filePath, std::filesystem::path(linkName.toStdStringView()), error);
            return !error;
        }

        static bool createSymlink(StringView targetName, StringView linkName)
        {
            return File(targetName).createSymlink(linkName);
        }

        bool link(StringView linkName) const
        {
            return createSymlink(linkName);
        }

        static bool link(StringView targetName, StringView linkName)
        {
            return createSymlink(targetName, linkName);
        }

        String symLinkTarget() const
        {
            std::error_code error;
            const auto target = std::filesystem::read_symlink(filePath, error);
            if (error)
                return {};
            return String(target.generic_string());
        }

        static String symLinkTarget(StringView fileName)
        {
            return File(fileName).symLinkTarget();
        }

        String readLink() const
        {
            return symLinkTarget();
        }

        static String readLink(StringView fileName)
        {
            return symLinkTarget(fileName);
        }

        bool resize(int64 sz)
        {
            if (sz < 0 || filePath.empty())
                return false;

            if (isOpen())
                stream.flush();

            std::error_code error;
            std::filesystem::resize_file(filePath, static_cast<std::uintmax_t>(sz), error);
            return !error;
        }

        static bool resize(StringView fileName, int64 sz)
        {
            return File(fileName).resize(sz);
        }

        Permissions permissions() const
        {
            if (filePath.empty())
                return 0;

            std::error_code error;
            const auto st = std::filesystem::status(filePath, error);
            if (error)
                return 0;

            const auto p = st.permissions();
            Permissions out = 0;
            if ((p & std::filesystem::perms::owner_read) != std::filesystem::perms::none)
                out |= ReadOwner | ReadUser;
            if ((p & std::filesystem::perms::owner_write) != std::filesystem::perms::none)
                out |= WriteOwner | WriteUser;
            if ((p & std::filesystem::perms::owner_exec) != std::filesystem::perms::none)
                out |= ExeOwner | ExeUser;
            if ((p & std::filesystem::perms::group_read) != std::filesystem::perms::none)
                out |= ReadGroup;
            if ((p & std::filesystem::perms::group_write) != std::filesystem::perms::none)
                out |= WriteGroup;
            if ((p & std::filesystem::perms::group_exec) != std::filesystem::perms::none)
                out |= ExeGroup;
            if ((p & std::filesystem::perms::others_read) != std::filesystem::perms::none)
                out |= ReadOther;
            if ((p & std::filesystem::perms::others_write) != std::filesystem::perms::none)
                out |= WriteOther;
            if ((p & std::filesystem::perms::others_exec) != std::filesystem::perms::none)
                out |= ExeOther;
            return out;
        }

        static Permissions permissions(StringView fileName)
        {
            return File(fileName).permissions();
        }

        bool setPermissions(Permissions permissionSpec)
        {
            if (filePath.empty())
                return false;

            auto p = std::filesystem::perms::none;
            if ((permissionSpec & (ReadOwner | ReadUser)) != 0)
                p |= std::filesystem::perms::owner_read;
            if ((permissionSpec & (WriteOwner | WriteUser)) != 0)
                p |= std::filesystem::perms::owner_write;
            if ((permissionSpec & (ExeOwner | ExeUser)) != 0)
                p |= std::filesystem::perms::owner_exec;
            if ((permissionSpec & ReadGroup) != 0)
                p |= std::filesystem::perms::group_read;
            if ((permissionSpec & WriteGroup) != 0)
                p |= std::filesystem::perms::group_write;
            if ((permissionSpec & ExeGroup) != 0)
                p |= std::filesystem::perms::group_exec;
            if ((permissionSpec & ReadOther) != 0)
                p |= std::filesystem::perms::others_read;
            if ((permissionSpec & WriteOther) != 0)
                p |= std::filesystem::perms::others_write;
            if ((permissionSpec & ExeOther) != 0)
                p |= std::filesystem::perms::others_exec;

            std::error_code error;
            std::filesystem::permissions(filePath, p, std::filesystem::perm_options::replace, error);
            return !error;
        }

        static bool setPermissions(StringView fileName, Permissions permissionSpec)
        {
            return File(fileName).setPermissions(permissionSpec);
        }

        std::uintmax_t size() const
        {
            std::error_code error;
            const auto result = std::filesystem::file_size(filePath, error);

            return error ? 0 : result;
        }

        inline DateTime lastModified() const;
        inline DateTime birthTime() const;
        inline DateTime lastRead() const;
        inline DateTime metadataChangeTime() const;

        String fileName() const
        {
            return String(filePath.generic_string());
        }

        const std::filesystem::path& toStdPath() const noexcept
        {
            return filePath;
        }

        void setFileName(std::filesystem::path path)
        {
            close();
            filePath = std::move(path);
        }

        void setFileName(const char* path)
        {
            close();
            filePath = path ? path : "";
        }

        void setFileName(const String& path)
        {
            close();
            filePath = path.toStdString();
        }

        void setFileName(StringView path)
        {
            close();
            filePath = path.toStdStringView();
        }

        ByteArray readAllBytes()
        {
            return readBytes();
        }

        static String readText(StringView path, bool* ok = nullptr)
        {
            File f(path);
            if (!f.open(ReadOnly))
            {
                if (ok)
                    *ok = false;
                return {};
            }
            if (ok)
                *ok = true;
            return f.readAll();
        }

        static bool writeText(StringView path, StringView text)
        {
            File f(path);
            if (!f.open(WriteOnly))
                return false;
            return f.write(text) && f.flush();
        }

        static ByteArray readBytes(StringView path, bool* ok = nullptr)
        {
            File f(path);
            if (!f.open(ReadOnly))
            {
                if (ok)
                    *ok = false;
                return {};
            }
            if (ok)
                *ok = true;
            return f.readBytes();
        }

        static bool writeBytes(StringView path, ByteArrayView data)
        {
            File f(path);
            if (!f.open(WriteOnly))
                return false;
            return f.writeBytes(data) && f.flush();
        }

        static ByteArray readFile(StringView path, bool* ok = nullptr)
        {
            return readBytes(path, ok);
        }

        static bool writeFile(StringView path, ByteArrayView data)
        {
            return writeBytes(path, data);
        }

        static bool write(StringView path, StringView text)
        {
            return writeText(path, text);
        }

        static bool write(StringView path, const String& text)
        {
            return writeText(path, text.view());
        }

        static bool write(StringView path, const char* text)
        {
            return writeText(path, StringView(text));
        }

        static bool write(StringView path, ByteArrayView data)
        {
            return writeFile(path, data);
        }

        static bool write(StringView path, const ByteArray& data)
        {
            return writeFile(path, data.view());
        }

        static bool append(StringView path, StringView text)
        {
            File f(path);
            if (!f.open(Append))
                return false;
            return f.write(text) && f.flush();
        }

        static bool append(StringView path, const String& text)
        {
            return append(path, text.view());
        }

        static bool append(StringView path, const char* text)
        {
            return append(path, StringView(text));
        }

        static bool append(StringView path, ByteArrayView data)
        {
            File f(path);
            if (!f.open(Append))
                return false;
            return f.writeBytes(data) && f.flush();
        }

        static bool append(StringView path, const ByteArray& data)
        {
            return append(path, data.view());
        }

        static bool appendLine(StringView path, StringView line = {})
        {
            File f(path);
            if (!f.open(Append))
                return false;
            return f.writeLine(line) && f.flush();
        }

        static StringList readLines(StringView path, bool* ok = nullptr)
        {
            File f(path);
            if (!f.open(ReadOnly))
            {
                if (ok)
                    *ok = false;
                return {};
            }
            if (ok)
                *ok = true;
            return f.readAllLines();
        }

        static TextStream readStream(StringView path);
        static TextStream writeStream(StringView path);
        static TextStream appendStream(StringView path);

        class LineRange
        {
        public:
            struct EndSentinel
            {
            };

            class Iterator
            {
            public:
                using value_type = String;
                using difference_type = int64;

                Iterator() = default;

                explicit Iterator(std::shared_ptr<File> filePtr) : file(std::move(filePtr))
                {
                    advance();
                }

                const String& operator*() const noexcept
                {
                    return currentLine;
                }

                const String* operator->() const noexcept
                {
                    return &currentLine;
                }

                Iterator& operator++()
                {
                    advance();
                    return *this;
                }

                void operator++(int)
                {
                    ++(*this);
                }

                bool operator==(EndSentinel) const noexcept
                {
                    return !hasLine;
                }

                bool operator!=(EndSentinel) const noexcept
                {
                    return hasLine;
                }

            private:
                void advance()
                {
                    if (!file || !file->isOpen())
                    {
                        hasLine = false;
                        return;
                    }
                    currentLine.clear();
                    char ch = '\0';
                    bool gotAny = false;
                    while (file->stream.get(ch))
                    {
                        gotAny = true;
                        if (ch == '\n')
                            break;
                        currentLine.append(ch);
                    }
                    if (gotAny)
                    {
                        if (currentLine.endsWith('\r'))
                            currentLine.chop(1);
                        hasLine = true;
                    }
                    else
                    {
                        hasLine = false;
                        file->close();
                    }
                }

                std::shared_ptr<File> file;
                String currentLine;
                bool hasLine = false;
            };

            explicit LineRange(StringView path)
            {
                auto f = std::make_shared<File>(path);
                if (f->open(ReadOnly))
                    file = std::move(f);
            }

            explicit LineRange(const String& path) : LineRange(path.view()) {}

            Iterator begin() const
            {
                return Iterator(file);
            }

            EndSentinel end() const noexcept
            {
                return {};
            }

            String first() const
            {
                auto it = begin();
                return (it != end()) ? *it : String{};
            }

            auto reversed() const;

        private:
            std::shared_ptr<File> file;
        };

        static LineRange lines(StringView path)
        {
            return LineRange(path);
        }

        static LineRange lines(const String& path)
        {
            return LineRange(path.view());
        }

        static LineRange lines(const char* path)
        {
            return LineRange(StringView(path));
        }

        class LineViewRange
        {
        public:
            using OwnsLineBuffer = void;
            struct EndSentinel
            {
            };

            class Iterator
            {
            public:
                using value_type = StringView;
                using difference_type = int64;

                Iterator() = default;

                explicit Iterator(std::shared_ptr<File> filePtr, File* rawPtr = nullptr)
                    : ownedFile(std::move(filePtr)), rawFile(ownedFile ? ownedFile.get() : rawPtr)
                {
                    advance();
                }

                StringView operator*() const noexcept
                {
                    return currentLine.view();
                }

                Iterator& operator++()
                {
                    advance();
                    return *this;
                }

                void operator++(int)
                {
                    ++(*this);
                }

                bool operator==(EndSentinel) const noexcept
                {
                    return !hasLine;
                }

                bool operator!=(EndSentinel) const noexcept
                {
                    return hasLine;
                }

            private:
                void advance()
                {
                    if (!rawFile || !rawFile->isOpen())
                    {
                        hasLine = false;
                        return;
                    }
                    currentLine.clear();
                    char ch = '\0';
                    bool gotAny = false;
                    while (rawFile->stream.get(ch))
                    {
                        gotAny = true;
                        if (ch == '\n')
                            break;
                        currentLine.append(ch);
                    }
                    if (gotAny)
                    {
                        if (currentLine.endsWith('\r'))
                            currentLine.chop(1);
                        hasLine = true;
                    }
                    else
                    {
                        hasLine = false;
                        if (ownedFile)
                            ownedFile->close();
                    }
                }

                std::shared_ptr<File> ownedFile;
                File* rawFile = nullptr;
                String currentLine;
                bool hasLine = false;
            };

            explicit LineViewRange(StringView path)
            {
                auto f = std::make_shared<File>(path);
                if (f->open(ReadOnly))
                    ownedFile = std::move(f);
            }

            explicit LineViewRange(const String& path) : LineViewRange(path.view()) {}

            explicit LineViewRange(File* raw) noexcept : rawFile(raw) {}

            Iterator begin() const
            {
                return Iterator(ownedFile, rawFile);
            }

            EndSentinel end() const noexcept
            {
                return {};
            }

            template <typename Pred>
                requires std::predicate<Pred, StringView>
            auto where(Pred pred) const
            {
                return Detail::makeTextViewPipe(*this, std::move(pred));
            }

            auto trimmed() const
            {
                return Detail::TextViewPipe<LineViewRange, Detail::AllTextPassPred, true>(*this, Detail::AllTextPassPred{});
            }

            auto skip(sizetype countToSkip) const
            {
                return Detail::TextViewPipe<LineViewRange, Detail::AllTextPassPred, false>(
                    *this, Detail::AllTextPassPred{}, static_cast<sizetype>(-1), countToSkip
                );
            }

            auto limit(sizetype maxCount) const
            {
                return Detail::TextViewPipe<LineViewRange, Detail::AllTextPassPred, false>(
                    *this, Detail::AllTextPassPred{}, maxCount
                );
            }

            template <typename WhilePred>
                requires std::predicate<WhilePred, StringView>
            auto takeWhile(WhilePred whilePred) const
            {
                return Detail::makeTakeWhilePipe(*this, std::move(whilePred));
            }

            template <typename SkipPred>
                requires std::predicate<SkipPred, StringView>
            auto skipWhile(SkipPred skipPred) const
            {
                return Detail::makeSkipWhilePipe(*this, std::move(skipPred));
            }

            template <typename InspectFn>
                requires std::invocable<InspectFn, StringView>
            auto inspect(InspectFn fn) const
            {
                return Detail::makeTextViewPipe(*this, Detail::AllTextPassPred{}).inspect(std::move(fn));
            }

            auto inspect(StringView tag = {}) const
            {
                return Detail::makeTextViewPipe(*this, Detail::AllTextPassPred{}).inspect(tag);
            }

            auto reversed() const;

            template <typename... Projs>
                requires(sizeof...(Projs) >= 1)
            auto select(Projs... projs) const
            {
                return Detail::makeProjectedViewPipe(*this, std::move(projs)...);
            }

            StringView first() const
            {
                auto it = begin();
                return (it != end()) ? *it : StringView{};
            }

            StringList toList() const
            {
                StringList out;
                for (StringView sv : *this)
                    out.append(String(sv));
                return out;
            }

            /// @brief Zero-allocation non-owning view of a delimited row with header-name lookup (`row["X"]`).
            /// @note Valid only while the parent iterator stays on the current line; copy via `.toList()` or `String(...)` to retain.
            class RowView
            {
            public:
                using HeaderMap = FlatHashMap<String, sizetype>;

                constexpr RowView() noexcept = default;

                constexpr RowView(StringView lineView, char separator, const HeaderMap* headerMap) noexcept
                    : m_line(lineView), m_singleSep(separator), m_hasMultiSep(false), m_headers(headerMap)
                {
                }

                constexpr RowView(StringView lineView, StringView separator, const HeaderMap* headerMap) noexcept
                    : m_line(lineView), m_multiSep(separator), m_hasMultiSep(true), m_headers(headerMap)
                {
                }

                constexpr StringView line() const noexcept
                {
                    return m_line;
                }

                StringView operator[](StringView columnName) const noexcept
                {
                    if (!m_headers)
                        return {};
                    const auto it = m_headers->find(columnName);
                    if (it == m_headers->end())
                        return {};
                    return m_hasMultiSep
                        ? Detail::splitTokenAt(m_line, m_multiSep, it->second, String::KeepEmptyParts)
                        : Detail::splitTokenAt(m_line, m_singleSep, it->second, String::KeepEmptyParts);
                }

                StringView operator[](sizetype columnIndex) const noexcept
                {
                    return m_hasMultiSep
                        ? Detail::splitTokenAt(m_line, m_multiSep, columnIndex, String::KeepEmptyParts)
                        : Detail::splitTokenAt(m_line, m_singleSep, columnIndex, String::KeepEmptyParts);
                }

                sizetype columnCount() const noexcept
                {
                    return m_hasMultiSep
                        ? Detail::splitTokenCount(m_line, m_multiSep, String::KeepEmptyParts)
                        : Detail::splitTokenCount(m_line, m_singleSep, String::KeepEmptyParts);
                }

            private:
                StringView m_line{};
                char m_singleSep = ',';
                StringView m_multiSep{};
                bool m_hasMultiSep = false;
                const HeaderMap* m_headers = nullptr;
            };

            template <typename Pred = Detail::AllTextPassPred>
            class HeaderRowRange;

            /// @brief Streams header-mapped rows lazily line-by-line without allocating per-row buffers.
            /// @note Pipeline order matters: filter with `.where(...)` BEFORE projecting with `.select(...)`,
            /// because `.select(...)` narrows each row to the chosen column values or tuple.
            /// @code
            /// for (auto [name, x] : File::lineViews("data.csv")
            ///          .rows(",")
            ///          .where(Item["X"].toDouble() > 2.0)
            ///          .skip(1)
            ///          .limit(10)
            ///          .select(Item["name"], Item["X"].toDouble()))
            ///     println("{} -> {}", name, x);
            /// @endcode
            auto rows(char separator = ',') const;
            /// @overload
            auto rows(StringView separator) const;

        private:
            std::shared_ptr<File> ownedFile;
            File* rawFile = nullptr;
        };

        class ReversedLineViewRange
        {
        public:
            using OwnsLineBuffer = void;
            struct EndSentinel {};

            class Iterator
            {
            public:
                using value_type = StringView;
                using difference_type = int64;

                Iterator() = default;

                explicit Iterator(std::shared_ptr<File> filePtr, File* rawPtr = nullptr)
                    : ownedFile(std::move(filePtr)), rawFile(ownedFile ? ownedFile.get() : rawPtr)
                {
                    if (rawFile && rawFile->isOpen())
                    {
                        rawFile->stream.clear();
                        rawFile->stream.seekg(0, std::ios::end);
                        const std::streampos endPos = rawFile->stream.tellg();
                        if (endPos != std::streampos(-1) && endPos > 0)
                        {
                            remainingBytes = static_cast<std::uintmax_t>(endPos);
                            initialized = true;
                            advance();
                        }
                        else if (ownedFile)
                        {
                            ownedFile->close();
                        }
                    }
                }

                StringView operator*() const noexcept { return currentLine.view(); }
                Iterator& operator++() { advance(); return *this; }
                void operator++(int) { ++(*this); }
                bool operator==(EndSentinel) const noexcept { return !hasLine; }
                bool operator!=(EndSentinel) const noexcept { return hasLine; }

            private:
                void advance()
                {
                    if (!initialized || !rawFile || !rawFile->isOpen())
                    {
                        hasLine = false;
                        return;
                    }

                    while (true)
                    {
                        if (!carry.isEmpty())
                        {
                            const sizetype nlPos = carry.lastIndexOf('\n');
                            if (nlPos != String::npos)
                            {
                                String line = carry.mid(nlPos + 1);
                                carry.truncate(nlPos);
                                if (line.endsWith('\r'))
                                    line.chop(1);
                                currentLine = std::move(line);
                                hasLine = true;
                                return;
                            }
                        }

                        if (remainingBytes == 0)
                        {
                            if (!carry.isEmpty())
                            {
                                String line = std::move(carry);
                                carry.clear();
                                if (line.endsWith('\r'))
                                    line.chop(1);
                                currentLine = std::move(line);
                                hasLine = true;
                            }
                            else
                            {
                                hasLine = false;
                                if (ownedFile)
                                    ownedFile->close();
                            }
                            return;
                        }

                        constexpr std::uintmax_t kChunkSize = 16384;
                        const std::uintmax_t toRead = remainingBytes < kChunkSize ? remainingBytes : kChunkSize;
                        const std::uintmax_t readOffset = remainingBytes - toRead;

                        String chunk(static_cast<sizetype>(toRead), '\0');
                        rawFile->stream.clear();
                        rawFile->stream.seekg(static_cast<std::streamoff>(readOffset), std::ios::beg);
                        rawFile->stream.read(chunk.data(), static_cast<std::streamsize>(toRead));
                        const std::streamsize got = rawFile->stream.gcount();
                        if (got <= 0)
                        {
                            remainingBytes = 0;
                            continue;
                        }
                        chunk.resize(static_cast<sizetype>(got));
                        remainingBytes = readOffset;

                        if (firstChunk && chunk.endsWith('\n'))
                        {
                            chunk.chop(1);
                            if (chunk.endsWith('\r'))
                                chunk.chop(1);
                        }
                        firstChunk = false;

                        carry.prepend(chunk.view());
                    }
                }

                std::shared_ptr<File> ownedFile;
                File* rawFile = nullptr;
                String carry;
                String currentLine;
                std::uintmax_t remainingBytes = 0;
                bool initialized = false;
                bool firstChunk = true;
                bool hasLine = false;
            };

            explicit ReversedLineViewRange(StringView path)
            {
                auto f = std::make_shared<File>(path);
                if (f->open(ReadOnly))
                    ownedFile = std::move(f);
            }

            explicit ReversedLineViewRange(std::shared_ptr<File> filePtr, File* rawPtr = nullptr) noexcept
                : ownedFile(std::move(filePtr)), rawFile(rawPtr)
            {
            }

            explicit ReversedLineViewRange(File* raw) noexcept : rawFile(raw) {}

            Iterator begin() const { return Iterator(ownedFile, rawFile); }
            EndSentinel end() const noexcept { return {}; }

            template <typename Pred>
                requires std::predicate<Pred, StringView>
            auto where(Pred pred) const { return Detail::makeTextViewPipe(*this, std::move(pred)); }
            auto trimmed() const { return Detail::TextViewPipe<ReversedLineViewRange, Detail::AllTextPassPred, true>(*this, Detail::AllTextPassPred{}); }
            auto skip(sizetype countToSkip) const { return Detail::TextViewPipe<ReversedLineViewRange, Detail::AllTextPassPred, false>(*this, Detail::AllTextPassPred{}, static_cast<sizetype>(-1), countToSkip); }
            auto limit(sizetype maxCount) const { return Detail::TextViewPipe<ReversedLineViewRange, Detail::AllTextPassPred, false>(*this, Detail::AllTextPassPred{}, maxCount); }
            template <typename WhilePred>
                requires std::predicate<WhilePred, StringView>
            auto takeWhile(WhilePred whilePred) const { return Detail::makeTakeWhilePipe(*this, std::move(whilePred)); }
            template <typename SkipPred>
                requires std::predicate<SkipPred, StringView>
            auto skipWhile(SkipPred skipPred) const { return Detail::makeSkipWhilePipe(*this, std::move(skipPred)); }
            template <typename InspectFn>
                requires std::invocable<InspectFn, StringView>
            auto inspect(InspectFn fn) const { return Detail::makeTextViewPipe(*this, Detail::AllTextPassPred{}).inspect(std::move(fn)); }
            auto inspect(StringView tag = {}) const { return Detail::makeTextViewPipe(*this, Detail::AllTextPassPred{}).inspect(tag); }
            template <typename... Projs>
                requires(sizeof...(Projs) >= 1)
            auto select(Projs... projs) const { return Detail::makeProjectedViewPipe(*this, std::move(projs)...); }
            StringView first() const { auto it = begin(); return (it != end()) ? *it : StringView{}; }
            StringList toList() const
            {
                StringList out;
                for (StringView sv : *this)
                    out.append(String(sv));
                return out;
            }

        private:
            std::shared_ptr<File> ownedFile;
            File* rawFile = nullptr;
        };

        static LineViewRange lineViews(StringView path)
        {
            return LineViewRange(path);
        }

        static LineViewRange lineViews(const String& path)
        {
            return LineViewRange(path.view());
        }

        static LineViewRange lineViews(const char* path)
        {
            return LineViewRange(StringView(path));
        }

        LineViewRange lineViews() noexcept
        {
            return LineViewRange(this);
        }

    private:
        std::filesystem::path filePath;
        std::fstream stream;
        String lastErr;
        bool canRead = false;
        bool canWrite = false;
    };

    template <typename Pred>
    class File::LineViewRange::HeaderRowRange
    {
    public:
        struct EndSentinel {};

        class Iterator
        {
        public:
            using value_type = RowView;
            using difference_type = int64;
            using BaseIt = typename LineViewRange::Iterator;
            using BaseEnd = typename LineViewRange::EndSentinel;

            Iterator() = default;
            Iterator(BaseIt firstIt, BaseEnd lastIt, StringView separator, const Pred* predPtr, sizetype maxItems)
                : it(std::move(firstIt)), endIt(lastIt), sep(separator), pred(predPtr),
                  remaining(maxItems), headers(std::make_shared<RowView::HeaderMap>())
            {
                if (it != endIt)
                {
                    sizetype colIdx = 0;
                    for (StringView colName : (*it).splitView(sep))
                    {
                        const StringView cleanName = colName.trimmed();
                        if (!cleanName.isEmpty())
                            headers->insert(String(cleanName), colIdx);
                        ++colIdx;
                    }
                    ++it;
                }
                satisfy();
            }

            RowView operator*() const noexcept { return RowView(*it, sep, headers.get()); }
            Iterator& operator++() { if (remaining > 0) --remaining; ++it; ++rowIndex; satisfy(); return *this; }
            void operator++(int) { ++(*this); }
            bool operator==(EndSentinel) const noexcept { return done; }
            bool operator!=(EndSentinel) const noexcept { return !done; }

        private:
            void satisfy()
            {
                if (remaining == 0) { done = true; return; }
                Detail::QueryIndexScope idxScope(rowIndex);
                while (it != endIt)
                {
                    Detail::currentQueryIndexSlot() = rowIndex;
                    const RowView candidate(*it, sep, headers.get());
                    if constexpr (std::is_same_v<Pred, Detail::AllTextPassPred>)
                    {
                        done = false;
                        return;
                    }
                    else
                    {
                        if ((*pred)(candidate))
                        {
                            done = false;
                            return;
                        }
                        ++it;
                        ++rowIndex;
                    }
                }
                done = true;
            }

            BaseIt it{};
            BaseEnd endIt{};
            StringView sep{","};
            const Pred* pred = nullptr;
            sizetype rowIndex = 0;
            sizetype remaining = static_cast<sizetype>(-1);
            std::shared_ptr<RowView::HeaderMap> headers;
            bool done = true;
        };

        HeaderRowRange(LineViewRange src, char separator, Pred p, sizetype maxItems = static_cast<sizetype>(-1))
            : range(std::move(src)), singleSep(separator), hasMultiSep(false), pred(std::move(p)), limitCount(maxItems) {}

        HeaderRowRange(LineViewRange src, StringView separator, Pred p, sizetype maxItems = static_cast<sizetype>(-1))
            : range(std::move(src)), multiSep(separator), hasMultiSep(true), pred(std::move(p)), limitCount(maxItems) {}

        Iterator begin() const
        {
            const StringView activeSep = hasMultiSep ? multiSep : StringView(&singleSep, 1);
            return Iterator(range.begin(), range.end(), activeSep, &pred, limitCount);
        }
        EndSentinel end() const noexcept { return {}; }

        template <typename NextPred>
            requires std::predicate<NextPred, RowView>
        auto where(NextPred nextPred) const
        {
            if constexpr (std::is_same_v<Pred, Detail::AllTextPassPred>)
                return hasMultiSep
                    ? HeaderRowRange<NextPred>(range, multiSep, std::move(nextPred), limitCount)
                    : HeaderRowRange<NextPred>(range, singleSep, std::move(nextPred), limitCount);
            else
            {
                auto combined = [prev = pred, next = std::move(nextPred)](RowView row) -> bool { return prev(row) && next(row); };
                return hasMultiSep
                    ? HeaderRowRange<decltype(combined)>(range, multiSep, std::move(combined), limitCount)
                    : HeaderRowRange<decltype(combined)>(range, singleSep, std::move(combined), limitCount);
            }
        }

        struct IdentityRowFn
        {
            constexpr RowView operator()(const RowView& r) const noexcept { return r; }
        };

        auto skip(sizetype countToSkip) const
        {
            return Detail::ProjectedViewPipe<HeaderRowRange<Pred>, IdentityRowFn>(
                *this, IdentityRowFn{}, static_cast<sizetype>(-1), countToSkip
            );
        }

        auto limit(sizetype maxCount) const
        {
            const sizetype nextLimit = maxCount < limitCount ? maxCount : limitCount;
            return hasMultiSep
                ? HeaderRowRange<Pred>(range, multiSep, pred, nextLimit)
                : HeaderRowRange<Pred>(range, singleSep, pred, nextLimit);
        }

        template <typename WhilePred>
            requires std::predicate<WhilePred, RowView>
        auto takeWhile(WhilePred whilePred) const
        {
            struct TakeWhileRowRange
            {
                struct EndSentinel {};
                struct Iterator
                {
                    using BaseIt = decltype(std::declval<HeaderRowRange<Pred>&>().begin());
                    using BaseEnd = decltype(std::declval<HeaderRowRange<Pred>&>().end());

                    BaseIt it{};
                    BaseEnd endIt{};
                    const WhilePred* wp = nullptr;
                    bool done = true;

                    Iterator() = default;
                    Iterator(BaseIt first, BaseEnd last, const WhilePred* p)
                        : it(std::move(first)), endIt(std::move(last)), wp(p)
                    {
                        check();
                    }

                    RowView operator*() const noexcept { return *it; }
                    Iterator& operator++() { ++it; check(); return *this; }
                    void operator++(int) { ++(*this); }
                    bool operator==(EndSentinel) const noexcept { return done; }
                    bool operator!=(EndSentinel) const noexcept { return !done; }

                    void check()
                    {
                        done = (it == endIt) || !(*wp)(*it);
                    }
                };

                HeaderRowRange<Pred> src;
                WhilePred wp;

                Iterator begin() const { return Iterator(src.begin(), src.end(), &wp); }
                EndSentinel end() const noexcept { return {}; }
                List<RowView> toList() const
                {
                    List<RowView> out;
                    for (RowView r : *this)
                        out.append(r);
                    return out;
                }
            };
            return TakeWhileRowRange{*this, std::move(whilePred)};
        }

        template <typename SkipPred>
            requires std::predicate<SkipPred, RowView>
        auto skipWhile(SkipPred skipPred) const
        {
            struct SkipWhileRowRange
            {
                struct EndSentinel {};
                struct Iterator
                {
                    using BaseIt = decltype(std::declval<HeaderRowRange<Pred>&>().begin());
                    using BaseEnd = decltype(std::declval<HeaderRowRange<Pred>&>().end());

                    BaseIt it{};
                    BaseEnd endIt{};
                    const SkipPred* sp = nullptr;
                    bool done = true;

                    Iterator() = default;
                    Iterator(BaseIt first, BaseEnd last, const SkipPred* p)
                        : it(std::move(first)), endIt(std::move(last)), sp(p)
                    {
                        while (it != endIt && (*sp)(*it))
                            ++it;
                        done = (it == endIt);
                    }

                    RowView operator*() const noexcept { return *it; }
                    Iterator& operator++() { ++it; done = (it == endIt); return *this; }
                    void operator++(int) { ++(*this); }
                    bool operator==(EndSentinel) const noexcept { return done; }
                    bool operator!=(EndSentinel) const noexcept { return !done; }
                };

                HeaderRowRange<Pred> src;
                SkipPred sp;

                Iterator begin() const { return Iterator(src.begin(), src.end(), &sp); }
                EndSentinel end() const noexcept { return {}; }
                List<RowView> toList() const
                {
                    List<RowView> out;
                    for (RowView r : *this)
                        out.append(r);
                    return out;
                }
            };
            return SkipWhileRowRange{*this, std::move(skipPred)};
        }

        sizetype count() const
        {
            sizetype total = 0;
            for ([[maybe_unused]] RowView row : *this)
                ++total;
            return total;
        }

        bool any() const
        {
            return begin() != end();
        }

        template <typename CheckPred>
            requires std::predicate<CheckPred, RowView>
        bool any(CheckPred checkPred) const
        {
            for (RowView row : *this)
            {
                if (checkPred(row))
                    return true;
            }
            return false;
        }

        template <typename CheckPred>
            requires std::predicate<CheckPred, RowView>
        bool all(CheckPred checkPred) const
        {
            for (RowView row : *this)
            {
                if (!checkPred(row))
                    return false;
            }
            return true;
        }

        template <typename... Projs>
            requires(sizeof...(Projs) >= 1)
        auto select(Projs... projs) const
        {
            return Detail::makeProjectedViewPipe(*this, std::move(projs)...);
        }

        StringList toList() const
        {
            StringList out;
            for (RowView row : *this)
                out.append(String(row.line()));
            return out;
        }

    private:
        LineViewRange range;
        char singleSep = ',';
        StringView multiSep{};
        bool hasMultiSep = false;
        Pred pred;
        sizetype limitCount = static_cast<sizetype>(-1);
    };

    inline auto File::LineRange::reversed() const
    {
        return ReversedLineViewRange(file, file.get());
    }

    inline auto File::LineViewRange::reversed() const
    {
        return ReversedLineViewRange(ownedFile, rawFile);
    }

    inline auto File::LineViewRange::rows(char separator) const
    {
        return HeaderRowRange<Detail::AllTextPassPred>(*this, separator, Detail::AllTextPassPred{});
    }

    inline auto File::LineViewRange::rows(StringView separator) const
    {
        return HeaderRowRange<Detail::AllTextPassPred>(*this, separator, Detail::AllTextPassPred{});
    }

    namespace Detail
    {
        inline int64 currentProcessId() noexcept
        {
#ifdef _WIN32
            return static_cast<int64>(::GetCurrentProcessId());
#else
            return static_cast<int64>(::getpid());
#endif
        }

        inline bool isProcessAlive(int64 pid) noexcept
        {
            if (pid <= 0)
                return false;
            if (pid == currentProcessId())
                return true;
#ifdef _WIN32
            HANDLE handle = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid));
            if (!handle)
                return ::GetLastError() == ERROR_ACCESS_DENIED;
            DWORD exitCode = 0;
            const BOOL ok = ::GetExitCodeProcess(handle, &exitCode);
            ::CloseHandle(handle);
            return ok != 0 && exitCode == STILL_ACTIVE;
#else
            const int rc = ::kill(static_cast<pid_t>(pid), 0);
            return rc == 0 || errno == EPERM;
#endif
        }

        inline String currentHostName()
        {
#ifdef _WIN32
            char buf[256] = {};
            DWORD size = static_cast<DWORD>(sizeof(buf));
            if (::GetComputerNameA(buf, &size) != 0 && size > 0)
                return String(buf, static_cast<sizetype>(size));
#else
            char buf[256] = {};
            if (::gethostname(buf, sizeof(buf) - 1) == 0)
            {
                buf[sizeof(buf) - 1] = '\0';
                return String(buf);
            }
#endif
            return String("localhost");
        }

        inline String currentAppName()
        {
#ifdef _WIN32
            wchar_t buf[MAX_PATH] = {};
            const DWORD len = ::GetModuleFileNameW(nullptr, buf, MAX_PATH);
            if (len > 0 && len < MAX_PATH)
                return String(std::filesystem::path(std::wstring(buf, len)).filename().string());
#elif defined(__linux__)
            std::error_code ec;
            const auto exe = std::filesystem::read_symlink("/proc/self/exe", ec);
            if (!ec && !exe.empty())
                return String(exe.filename().string());
#endif
            return String("kite-app");
        }

        inline bool hasEmbeddedNul(const std::filesystem::path& path) noexcept
        {
            return path.native().find(static_cast<std::filesystem::path::value_type>(0)) !=
                   std::filesystem::path::string_type::npos;
        }
    } // namespace Detail

    /// @brief Transactional file writer that commits changes atomically via temporary file rename.
    ///
    /// @code
    /// SaveFile out("state.json");
    /// if (out.open(File::WriteOnly))
    /// {
    ///     out.write("{\"ready\":true}");
    ///     out.commit(); // Atomically replaces state.json
    /// }
    /// @endcode
    class SaveFile
    {
    public:
        SaveFile() = default;
        explicit SaveFile(std::filesystem::path path) : targetPath(std::move(path)) {}
        explicit SaveFile(const char* path) : targetPath(path ? path : "") {}
        explicit SaveFile(const String& path) : targetPath(path.toStdString()) {}
        explicit SaveFile(StringView path) : targetPath(path.toStdStringView()) {}

        SaveFile(const SaveFile&) = delete;
        SaveFile& operator=(const SaveFile&) = delete;

        SaveFile(SaveFile&& other) noexcept
            : targetPath(std::move(other.targetPath)), tempPath(std::move(other.tempPath)),
              stream(std::move(other.stream)), lastErr(std::move(other.lastErr)),
              opened(std::exchange(other.opened, false)), writeFailed(std::exchange(other.writeFailed, false)),
              directWrite(std::exchange(other.directWrite, false)),
              directFallback(std::exchange(other.directFallback, false))
        {
        }

        SaveFile& operator=(SaveFile&& other) noexcept
        {
            if (this != &other)
            {
                cancelWriting();
                targetPath = std::move(other.targetPath);
                tempPath = std::move(other.tempPath);
                stream = std::move(other.stream);
                lastErr = std::move(other.lastErr);
                opened = std::exchange(other.opened, false);
                writeFailed = std::exchange(other.writeFailed, false);
                directWrite = std::exchange(other.directWrite, false);
                directFallback = std::exchange(other.directFallback, false);
            }
            return *this;
        }

        ~SaveFile() { cancelWriting(); }

        String fileName() const { return String(targetPath.generic_string()); }
        const std::filesystem::path& toStdPath() const noexcept { return targetPath; }

        void setFileName(std::filesystem::path path) { cancelWriting(); targetPath = std::move(path); }
        void setFileName(const char* path) { cancelWriting(); targetPath = path ? path : ""; }
        void setFileName(const String& path) { cancelWriting(); targetPath = path.toStdString(); }
        void setFileName(StringView path) { cancelWriting(); targetPath = path.toStdStringView(); }

        bool directWriteFallback() const noexcept { return directFallback; }
        void setDirectWriteFallback(bool enabled) noexcept { directFallback = enabled; }
        bool isOpen() const noexcept { return opened && stream.is_open(); }
        String errorString() const { return lastErr; }

        bool open(File::OpenMode mode = File::WriteOnly)
        {
            cancelWriting();
            lastErr.clear();

            if (targetPath.empty())
            {
                lastErr = "File path is empty";
                return false;
            }
            if (Detail::hasEmbeddedNul(targetPath))
            {
                lastErr = "File path contains invalid NUL byte";
                return false;
            }
            if (mode != File::WriteOnly && mode != File::ReadWrite)
            {
                lastErr = "SaveFile requires WriteOnly or ReadWrite mode";
                return false;
            }

            std::error_code ec;
            if (std::filesystem::is_directory(targetPath, ec) && !ec)
            {
                lastErr = "Target path is a directory: " + String(targetPath.string());
                return false;
            }

            const std::filesystem::path parentDir =
                targetPath.has_parent_path() ? targetPath.parent_path() : std::filesystem::path(".");
            if (!std::filesystem::exists(parentDir, ec) || ec)
            {
                lastErr = "Parent directory does not exist: " + String(parentDir.string());
                return false;
            }

            static AtomicInt counter{0};
            const int64 pid = Detail::currentProcessId();
            const std::filesystem::path baseName = targetPath.filename();

            bool createdTemp = false;
            for (int attempt = 0; attempt < 64; ++attempt)
            {
                const int seq = counter.fetch_add(1, std::memory_order_relaxed) + 1;
                std::filesystem::path candidate = parentDir /
                    ("." + baseName.string() + ".tmp." + std::to_string(pid) + "." + std::to_string(seq));
                if (createExclusiveFile(candidate))
                {
                    tempPath = std::move(candidate);
                    createdTemp = true;
                    break;
                }
            }

            if (!createdTemp)
            {
                if (directFallback)
                {
                    tempPath = targetPath;
                    directWrite = true;
                }
                else
                {
                    lastErr = "Cannot create temporary file next to: " + String(targetPath.string());
                    return false;
                }
            }

            stream.open(tempPath, std::ios::binary | std::ios::out | std::ios::trunc);
            if (!stream.is_open())
            {
                if (!directWrite && !tempPath.empty())
                {
                    std::filesystem::remove(tempPath, ec);
                    tempPath.clear();
                }
                directWrite = false;
                lastErr = "Cannot open temporary file for writing: " + String(targetPath.string());
                return false;
            }

            opened = true;
            writeFailed = false;
            return true;
        }

        bool write(StringView data)
        {
            if (!isOpen() || !stream.good())
            {
                writeFailed = true;
                return false;
            }
            if (data.size() > static_cast<std::uintmax_t>(std::numeric_limits<std::streamsize>::max()))
            {
                writeFailed = true;
                lastErr = "Write size exceeds stream limit";
                return false;
            }
            if (!data.isEmpty())
            {
                stream.write(data.data(), static_cast<std::streamsize>(data.size()));
            }
            if (!stream.good())
            {
                writeFailed = true;
                lastErr = "Failed writing to temporary file";
                return false;
            }
            return true;
        }

        bool write(const char* data) { return write(StringView(data)); }
        bool write(const String& data) { return write(data.view()); }

        bool writeBytes(ByteArrayView data)
        {
            if (data.isEmpty())
            {
                const bool ok = isOpen() && stream.good();
                if (!ok)
                    writeFailed = true;
                return ok;
            }
            return write(StringView(data.data(), data.size()));
        }

        bool writeBytes(const ByteArray& data) { return writeBytes(data.view()); }
        bool writeLine(StringView line = {}) { return write(line) && write("\n"); }

        bool flush()
        {
            if (!isOpen())
                return false;
            stream.flush();
            if (!stream.good())
            {
                writeFailed = true;
                lastErr = "Failed flushing temporary file";
                return false;
            }
            return true;
        }

        std::uintmax_t pos()
        {
            if (!isOpen())
                return 0;
            const auto position = stream.tellp();
            return position < 0 ? 0 : static_cast<std::uintmax_t>(position);
        }

        bool seek(std::uintmax_t offset)
        {
            if (!isOpen())
                return false;
            if (offset > static_cast<std::uintmax_t>(std::numeric_limits<std::streamoff>::max()))
                return false;
            stream.clear();
            stream.seekp(static_cast<std::streamoff>(offset), std::ios::beg);
            return stream.good();
        }

        bool commit()
        {
            if (!isOpen())
            {
                if (lastErr.isEmpty())
                    lastErr = "SaveFile is not open";
                return false;
            }
            if (writeFailed)
            {
                if (lastErr.isEmpty())
                    lastErr = "Aborting commit due to previous write error";
                cancelWriting();
                return false;
            }

            stream.flush();
            const bool flushOk = stream.good();
            stream.close();
            opened = false;

            if (!flushOk)
            {
                if (!directWrite && !tempPath.empty())
                {
                    std::error_code ec;
                    std::filesystem::remove(tempPath, ec);
                }
                tempPath.clear();
                directWrite = false;
                writeFailed = false;
                lastErr = "Failed to flush temporary file before commit";
                return false;
            }

            if (directWrite)
            {
                tempPath.clear();
                directWrite = false;
                writeFailed = false;
                return true;
            }

            std::error_code permEc;
            const auto existingStatus = std::filesystem::symlink_status(targetPath, permEc);
            const bool hadTarget = !permEc && std::filesystem::exists(existingStatus) &&
                                   !std::filesystem::is_symlink(existingStatus);
            const auto oldPerms = hadTarget ? existingStatus.permissions() : std::filesystem::perms::none;

            if (!atomicReplace(tempPath, targetPath))
            {
                std::error_code rmEc;
                std::filesystem::remove(tempPath, rmEc);
                tempPath.clear();
                writeFailed = false;
                return false;
            }

            if (hadTarget)
            {
                std::filesystem::permissions(targetPath, oldPerms, std::filesystem::perm_options::replace, permEc);
            }

            tempPath.clear();
            writeFailed = false;
            return true;
        }

        void cancelWriting() noexcept
        {
            if (stream.is_open())
                stream.close();
            if (!directWrite && !tempPath.empty())
            {
                std::error_code ec;
                std::filesystem::remove(tempPath, ec);
            }
            tempPath.clear();
            opened = false;
            writeFailed = false;
            directWrite = false;
        }

        static bool writeText(StringView path, StringView text, String* errorOut = nullptr)
        {
            SaveFile sf(path);
            if (!sf.open())
            {
                if (errorOut)
                    *errorOut = sf.errorString();
                return false;
            }
            if (!sf.write(text) || !sf.commit())
            {
                if (errorOut)
                    *errorOut = sf.errorString();
                return false;
            }
            return true;
        }

        static bool writeBytes(StringView path, ByteArrayView data, String* errorOut = nullptr)
        {
            SaveFile sf(path);
            if (!sf.open())
            {
                if (errorOut)
                    *errorOut = sf.errorString();
                return false;
            }
            if (!sf.writeBytes(data) || !sf.commit())
            {
                if (errorOut)
                    *errorOut = sf.errorString();
                return false;
            }
            return true;
        }

        static bool write(StringView path, StringView text, String* errorOut = nullptr)
        {
            return writeText(path, text, errorOut);
        }

        static bool write(StringView path, const String& text, String* errorOut = nullptr)
        {
            return writeText(path, text.view(), errorOut);
        }

        static bool write(StringView path, const char* text, String* errorOut = nullptr)
        {
            return writeText(path, StringView(text), errorOut);
        }

        static bool write(StringView path, ByteArrayView data, String* errorOut = nullptr)
        {
            return writeBytes(path, data, errorOut);
        }

        static bool write(StringView path, const ByteArray& data, String* errorOut = nullptr)
        {
            return writeBytes(path, data.view(), errorOut);
        }

    private:
        static bool createExclusiveFile(const std::filesystem::path& path) noexcept
        {
#ifdef _WIN32
            const std::wstring wpath = path.wstring();
#ifdef _MSC_VER
#pragma warning(suppress : 4996)
#endif
            std::FILE* fp = ::_wfopen(wpath.c_str(), L"wbx");
#else
            std::FILE* fp = std::fopen(path.c_str(), "wbx");
#endif
            if (!fp)
                return false;
            std::fclose(fp);
            return true;
        }

        bool atomicReplace(const std::filesystem::path& src, const std::filesystem::path& dst)
        {
#ifdef _WIN32
            const std::wstring wsrc = src.wstring();
            const std::wstring wdst = dst.wstring();
            if (::MoveFileExW(wsrc.c_str(), wdst.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0)
                return true;
            lastErr = "Atomic rename failed (error " + String::number(static_cast<int64>(::GetLastError())) + ")";
            return false;
#else
            if (::rename(src.c_str(), dst.c_str()) == 0)
                return true;
            lastErr = "Atomic rename failed (errno " + String::number(static_cast<int64>(errno)) + ")";
            return false;
#endif
        }

        std::filesystem::path targetPath;
        std::filesystem::path tempPath;
        std::ofstream stream;
        String lastErr;
        bool opened = false;
        bool writeFailed = false;
        bool directWrite = false;
        bool directFallback = false;
    };

    /// @brief Cross-process advisory lock file with stale-lock detection and PID metadata.
    ///
    /// @code
    /// LockFile lock("/tmp/worker.lock");
    /// if (lock.tryLock(500))
    ///     println("Acquired exclusive lock");
    /// @endcode
    class LockFile
    {
    public:
        enum LockError
        {
            NoError = 0,
            LockFailedError = 1,
            PermissionError = 2,
            UnknownError = 3
        };

        explicit LockFile(std::filesystem::path path) : lockPath(std::move(path)) {}
        explicit LockFile(const char* path) : lockPath(path ? path : "") {}
        explicit LockFile(const String& path) : lockPath(path.toStdString()) {}
        explicit LockFile(StringView path) : lockPath(path.toStdStringView()) {}

        LockFile(const LockFile&) = delete;
        LockFile& operator=(const LockFile&) = delete;

        LockFile(LockFile&& other) noexcept
            : lockPath(std::move(other.lockPath)), lastErr(std::move(other.lastErr)),
              staleTimeMs(other.staleTimeMs), locked(std::exchange(other.locked, false)),
              errCode(std::exchange(other.errCode, NoError))
        {
        }

        LockFile& operator=(LockFile&& other) noexcept
        {
            if (this != &other)
            {
                unlock();
                lockPath = std::move(other.lockPath);
                lastErr = std::move(other.lastErr);
                staleTimeMs = other.staleTimeMs;
                locked = std::exchange(other.locked, false);
                errCode = std::exchange(other.errCode, NoError);
            }
            return *this;
        }

        ~LockFile() { unlock(); }

        String fileName() const { return String(lockPath.generic_string()); }
        const std::filesystem::path& toStdPath() const noexcept { return lockPath; }

        void setStaleLockTime(int staleLockTimeMs) noexcept
        {
            staleTimeMs = staleLockTimeMs < 0 ? 0 : staleLockTimeMs;
        }

        int staleLockTime() const noexcept { return staleTimeMs; }
        bool isLocked() const noexcept { return locked; }
        LockError error() const noexcept { return errCode; }
        String errorString() const { return lastErr; }

        bool lock() { return tryLock(-1); }

        bool tryLock(int timeoutMs = 0)
        {
            lastErr.clear();

            if (locked)
            {
                errCode = LockFailedError;
                lastErr = "LockFile is already locked by this instance";
                return false;
            }
            if (lockPath.empty())
            {
                errCode = UnknownError;
                lastErr = "Lock file path is empty";
                return false;
            }
            if (Detail::hasEmbeddedNul(lockPath))
            {
                errCode = UnknownError;
                lastErr = "Lock file path contains invalid NUL byte";
                return false;
            }

            ElapsedTimer waitTimer;
            if (timeoutMs > 0)
                waitTimer.start();

            while (true)
            {
                const int createStatus = tryCreateLockFile();
                if (createStatus == 1)
                {
                    locked = true;
                    errCode = NoError;
                    lastErr.clear();
                    return true;
                }
                if (createStatus < 0)
                    return false;

                if (isLockFileStale() && removeStaleLockFile())
                    continue;

                if (timeoutMs == 0)
                {
                    errCode = LockFailedError;
                    lastErr = "Lock file is already held by another owner: " + String(lockPath.string());
                    return false;
                }
                if (timeoutMs > 0 && waitTimer.elapsed() >= static_cast<int64>(timeoutMs))
                {
                    errCode = LockFailedError;
                    lastErr = "Timed out waiting for lock file: " + String(lockPath.string());
                    return false;
                }

                Thread::msleep(5);
            }
        }

        void unlock() noexcept
        {
            if (!locked)
                return;
            std::error_code ec;
            std::filesystem::remove(lockPath, ec);
            locked = false;
            errCode = NoError;
            lastErr.clear();
        }

        bool removeStaleLockFile()
        {
            if (locked)
            {
                errCode = LockFailedError;
                lastErr = "Cannot remove lock held by this instance";
                return false;
            }
            std::error_code ec;
            if (!std::filesystem::exists(lockPath, ec))
            {
                errCode = NoError;
                return true;
            }
            if (!isLockFileStale())
            {
                errCode = LockFailedError;
                lastErr = "Lock file is still active";
                return false;
            }
            if (std::filesystem::remove(lockPath, ec) && !ec)
            {
                errCode = NoError;
                lastErr.clear();
                return true;
            }
            errCode = PermissionError;
            lastErr = "Failed to remove stale lock file: " + String(lockPath.string());
            return false;
        }

        bool getLockInfo(int64* pid, String* hostname = nullptr, String* appname = nullptr) const
        {
            File file(lockPath);
            if (!file.open(File::ReadOnly))
                return false;

            const StringList lines = file.readAllLines();
            if (lines.isEmpty())
                return false;

            const String pidLine = lines[0].trimmed();
            bool ok = false;
            const int64 parsedPid = pidLine.toLongLong(&ok);
            if (!ok)
                return false;

            if (pid)
                *pid = parsedPid;
            if (appname)
                *appname = (lines.size() > 1) ? lines[1] : String();
            if (hostname)
                *hostname = (lines.size() > 2) ? lines[2] : String();
            return true;
        }

    private:
        int tryCreateLockFile()
        {
            const String payload = String::number(Detail::currentProcessId()) + "\n" +
                                   Detail::currentAppName() + "\n" +
                                   Detail::currentHostName() + "\n";
#ifdef _WIN32
            const std::wstring wpath = lockPath.wstring();
            errno = 0;
#ifdef _MSC_VER
#pragma warning(suppress : 4996)
#endif
            std::FILE* fp = ::_wfopen(wpath.c_str(), L"wbx");
#else
            errno = 0;
            std::FILE* fp = std::fopen(lockPath.c_str(), "wbx");
#endif
            if (!fp)
            {
                const int err = errno;
                if (err == EEXIST)
                    return 0;
                errCode = (err == EACCES || err == EPERM || err == EROFS) ? PermissionError : UnknownError;
                lastErr = "Failed to create lock file (errno " + String::number(static_cast<int64>(err)) + ")";
                return -1;
            }
            const std::size_t written = std::fwrite(payload.data(), 1, payload.size(), fp);
            const int flushRc = std::fflush(fp);
            std::fclose(fp);
            if (written != payload.size() || flushRc != 0)
            {
                std::error_code ec;
                std::filesystem::remove(lockPath, ec);
                errCode = UnknownError;
                lastErr = "Failed to write lock file metadata";
                return -1;
            }
            return 1;
        }

        bool isLockFileStale() const
        {
            std::error_code ec;
            if (!std::filesystem::exists(lockPath, ec) || ec)
                return false;

            int64 ownerPid = 0;
            if (getLockInfo(&ownerPid, nullptr, nullptr))
            {
                if (ownerPid <= 0 || !Detail::isProcessAlive(ownerPid))
                    return true;
            }

            if (staleTimeMs > 0)
            {
                const auto ftime = std::filesystem::last_write_time(lockPath, ec);
                if (!ec)
                {
                    const auto now = decltype(ftime)::clock::now();
                    if (now > ftime)
                    {
                        const auto age = std::chrono::duration_cast<std::chrono::milliseconds>(now - ftime);
                        if (age.count() >= staleTimeMs)
                            return true;
                    }
                }
            }
            return false;
        }

        std::filesystem::path lockPath;
        String lastErr;
        int staleTimeMs = 30000;
        bool locked = false;
        LockError errCode = NoError;
    };
} // namespace Kite

#ifdef KITE_DATETIME_DEFINED
#include "FileInfo.h"
#endif
