// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "ByteArray.h"
#include "Containers.h"
#include "File.h"
#include "String.h"

namespace Kite
{
    class MimeType
    {
    public:
        MimeType() = default;

        MimeType(String name, String comment, StringList suffixes)
            : mimeName(std::move(name))
            , mimeComment(std::move(comment))
            , mimeSuffixes(std::move(suffixes))
        {
        }

        String name() const
        {
            return mimeName;
        }

        String preferredSuffix() const
        {
            return mimeSuffixes.isEmpty() ? String() : mimeSuffixes.first();
        }

        StringList suffixes() const
        {
            return mimeSuffixes;
        }

        String comment() const
        {
            return mimeComment;
        }

        bool isValid() const noexcept
        {
            return !mimeName.isEmpty();
        }

        bool isDefault() const noexcept
        {
            return mimeName == "application/octet-stream";
        }

        bool operator==(const MimeType& other) const noexcept
        {
            return mimeName == other.mimeName;
        }

        bool operator!=(const MimeType& other) const noexcept
        {
            return !(*this == other);
        }

    private:
        String mimeName;
        String mimeComment;
        StringList mimeSuffixes;
    };

    class MimeDatabase
    {
    public:
        enum MatchMode
        {
            MatchDefault = 0,
            MatchExtension = 1,
            MatchContent = 2
        };

        MimeDatabase() = default;

        MimeType mimeTypeForName(StringView nameOrAlias) const
        {
            const String normalized = normalizeMimeName(nameOrAlias);
            if (normalized.isEmpty())
                return MimeType();

            const List<MimeType> types = allMimeTypes();
            for (const auto& mt : types)
            {
                if (mt.name().compare(normalized.view(), CaseInsensitive) == 0)
                    return mt;
            }
            return MimeType();
        }

        MimeType mimeTypeForData(ByteArrayView data) const
        {
            if (data.isEmpty())
                return defaultMimeType();

            const MimeType byMagic = detectByMagicBytes(data);
            if (byMagic.isValid())
                return byMagic;

            const MimeType byMarkupOrJson = detectTextStructure(data);
            if (byMarkupOrJson.isValid())
                return byMarkupOrJson;

            if (isLikelyPlainText(data))
                return mimeTypeForName("text/plain");

            return defaultMimeType();
        }

        MimeType mimeTypeForFile(StringView fileNameOrPath, MatchMode mode = MatchDefault) const
        {
            if (fileNameOrPath.isEmpty())
                return defaultMimeType();

            if (mode == MatchExtension)
                return mimeTypeForExtensionOnly(fileNameOrPath);

            if (mode == MatchContent)
            {
                if (!File::exists(fileNameOrPath))
                    return defaultMimeType();

                ByteArray headerBytes;
                if (!readFileHeader(fileNameOrPath, headerBytes))
                    return defaultMimeType();

                return mimeTypeForData(headerBytes.view());
            }

            if (File::exists(fileNameOrPath))
            {
                ByteArray headerBytes;
                if (readFileHeader(fileNameOrPath, headerBytes))
                    return mimeTypeForFileNameAndData(fileNameOrPath, headerBytes.view());
            }

            return mimeTypeForExtensionOnly(fileNameOrPath);
        }

        MimeType mimeTypeForFileNameAndData(StringView fileName, ByteArrayView data) const
        {
            const MimeType byMagic = data.isEmpty() ? MimeType() : detectByMagicBytes(data);
            if (byMagic.isValid())
                return byMagic;

            const MimeType byStructure = data.isEmpty() ? MimeType() : detectTextStructure(data);
            const MimeType byExt = mimeTypeForExtensionOnly(fileName);

            if (byStructure.isValid())
            {
                if (!byExt.isDefault() && byExt.isValid())
                {
                    if (byExt.name() == "text/html" || byExt.name() == "application/xml" ||
                        byExt.name() == "application/json")
                    {
                        return byExt;
                    }
                }
                return byStructure;
            }

            if (!byExt.isDefault() && byExt.isValid())
                return byExt;

            if (!data.isEmpty() && isLikelyPlainText(data))
                return mimeTypeForName("text/plain");

            return defaultMimeType();
        }

        String suffixForFileName(StringView fileName) const
        {
            const String ext = extractLowerSuffix(fileName);
            if (ext.isEmpty())
                return String();

            const List<MimeType> types = allMimeTypes();
            for (const auto& mt : types)
            {
                const StringList sfxs = mt.suffixes();
                for (const auto& s : sfxs)
                {
                    if (s == ext)
                        return s;
                }
            }
            return String();
        }

        List<MimeType> allMimeTypes() const
        {
            List<MimeType> types;
            types.reserve(14);
            types.append(MimeType("image/png", "PNG image", StringList{"png"}));
            types.append(MimeType("image/jpeg", "JPEG image", StringList{"jpg", "jpeg", "jpe"}));
            types.append(MimeType("image/webp", "WebP image", StringList{"webp"}));
            types.append(MimeType("image/gif", "GIF image", StringList{"gif"}));
            types.append(MimeType("application/pdf", "PDF document", StringList{"pdf"}));
            types.append(MimeType("application/zip", "ZIP archive", StringList{"zip"}));
            types.append(MimeType("application/gzip", "Gzip archive", StringList{"gz", "gzip"}));
            types.append(
                MimeType("application/vnd.sqlite3", "SQLite database", StringList{"sqlite", "sqlite3", "db"})
            );
            types.append(MimeType("application/json", "JSON document", StringList{"json"}));
            types.append(MimeType("application/xml", "XML document", StringList{"xml"}));
            types.append(MimeType("text/html", "HTML document", StringList{"html", "htm"}));
            types.append(MimeType("text/csv", "CSV document", StringList{"csv"}));
            types.append(MimeType("text/plain", "Plain text document", StringList{"txt", "text", "log", "md"}));
            types.append(defaultMimeType());
            return types;
        }

    private:
        static MimeType defaultMimeType()
        {
            return MimeType("application/octet-stream", "Binary data", StringList{});
        }

        static String normalizeMimeName(StringView nameOrAlias)
        {
            const String trimmed = nameOrAlias.trimmed().toLower();
            if (trimmed.isEmpty())
                return String();

            if (trimmed == "application/x-sqlite3")
                return String("application/vnd.sqlite3");
            if (trimmed == "text/xml")
                return String("application/xml");
            if (trimmed == "application/x-gzip")
                return String("application/gzip");
            if (trimmed == "application/x-zip-compressed")
                return String("application/zip");
            if (trimmed == "text/comma-separated-values")
                return String("text/csv");

            return trimmed;
        }

        static bool hasPrefixAt(ByteArrayView data, int64 offset, Span<const uint8> sig) noexcept
        {
            const int64 total = static_cast<int64>(data.size());
            const int64 sigLen = static_cast<int64>(sig.size());
            if (offset < 0 || sigLen <= 0 || offset + sigLen > total)
                return false;

            const uint8* ptr = data.bytesData() + offset;
            for (int64 i = 0; i < sigLen; ++i)
            {
                if (ptr[i] != sig[static_cast<sizetype>(i)])
                    return false;
            }
            return true;
        }

        static bool startsWithAsciiCaseInsensitive(ByteArrayView data, int64 offset, StringView prefix) noexcept
        {
            const int64 total = static_cast<int64>(data.size());
            const int64 prefLen = static_cast<int64>(prefix.size());
            if (offset < 0 || prefLen <= 0 || offset + prefLen > total)
                return false;

            const uint8* ptr = data.bytesData() + offset;
            const char* pChars = prefix.data();
            for (int64 i = 0; i < prefLen; ++i)
            {
                uint8 a = ptr[i];
                uint8 b = static_cast<uint8>(pChars[i]);
                if (a >= 'A' && a <= 'Z')
                    a = static_cast<uint8>(a + ('a' - 'A'));
                if (b >= 'A' && b <= 'Z')
                    b = static_cast<uint8>(b + ('a' - 'A'));
                if (a != b)
                    return false;
            }
            return true;
        }

        static int64 skipBomAndWhitespace(ByteArrayView data) noexcept
        {
            const int64 total = static_cast<int64>(data.size());
            const uint8* ptr = data.bytesData();
            int64 pos = 0;

            if (total >= 3 && ptr[0] == 0xEFu && ptr[1] == 0xBBu && ptr[2] == 0xBFu)
                pos = 3;

            while (pos < total)
            {
                const uint8 ch = ptr[pos];
                if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n')
                    ++pos;
                else
                    break;
            }
            return pos;
        }

        MimeType detectByMagicBytes(ByteArrayView data) const
        {
            static constexpr uint8 kPngSig[8] = {0x89u, 0x50u, 0x4Eu, 0x47u, 0x0Du, 0x0Au, 0x1Au, 0x0Au};
            static constexpr uint8 kJpegSig[3] = {0xFFu, 0xD8u, 0xFFu};
            static constexpr uint8 kRiffSig[4] = {'R', 'I', 'F', 'F'};
            static constexpr uint8 kWebpSig[4] = {'W', 'E', 'B', 'P'};
            static constexpr uint8 kGif87Sig[6] = {'G', 'I', 'F', '8', '7', 'a'};
            static constexpr uint8 kGif89Sig[6] = {'G', 'I', 'F', '8', '9', 'a'};
            static constexpr uint8 kPdfSig[5] = {'%', 'P', 'D', 'F', '-'};
            static constexpr uint8 kZipLocalSig[4] = {'P', 'K', 0x03u, 0x04u};
            static constexpr uint8 kZipEmptySig[4] = {'P', 'K', 0x05u, 0x06u};
            static constexpr uint8 kZipSpannedSig[4] = {'P', 'K', 0x07u, 0x08u};
            static constexpr uint8 kGzipSig[2] = {0x1Fu, 0x8Bu};
            static constexpr uint8 kSqliteSig[16] = {
                'S', 'Q', 'L', 'i', 't', 'e', ' ', 'f', 'o', 'r', 'm', 'a', 't', ' ', '3', 0x00u
            };

            if (hasPrefixAt(data, 0, Span<const uint8>(kPngSig, 8)))
                return mimeTypeForName("image/png");

            if (hasPrefixAt(data, 0, Span<const uint8>(kJpegSig, 3)))
                return mimeTypeForName("image/jpeg");

            if (hasPrefixAt(data, 0, Span<const uint8>(kRiffSig, 4)) &&
                hasPrefixAt(data, 8, Span<const uint8>(kWebpSig, 4)))
            {
                return mimeTypeForName("image/webp");
            }

            if (hasPrefixAt(data, 0, Span<const uint8>(kGif87Sig, 6)) ||
                hasPrefixAt(data, 0, Span<const uint8>(kGif89Sig, 6)))
            {
                return mimeTypeForName("image/gif");
            }

            if (hasPrefixAt(data, 0, Span<const uint8>(kPdfSig, 5)))
                return mimeTypeForName("application/pdf");

            if (hasPrefixAt(data, 0, Span<const uint8>(kZipLocalSig, 4)) ||
                hasPrefixAt(data, 0, Span<const uint8>(kZipEmptySig, 4)) ||
                hasPrefixAt(data, 0, Span<const uint8>(kZipSpannedSig, 4)))
            {
                return mimeTypeForName("application/zip");
            }

            if (hasPrefixAt(data, 0, Span<const uint8>(kGzipSig, 2)))
                return mimeTypeForName("application/gzip");

            if (hasPrefixAt(data, 0, Span<const uint8>(kSqliteSig, 16)))
                return mimeTypeForName("application/vnd.sqlite3");

            return MimeType();
        }

        MimeType detectTextStructure(ByteArrayView data) const
        {
            const int64 start = skipBomAndWhitespace(data);
            const int64 total = static_cast<int64>(data.size());
            if (start >= total || !isLikelyPlainText(data))
                return MimeType();

            if (startsWithAsciiCaseInsensitive(data, start, "<!doctype html") ||
                startsWithAsciiCaseInsensitive(data, start, "<html"))
            {
                return mimeTypeForName("text/html");
            }

            if (startsWithAsciiCaseInsensitive(data, start, "<?xml"))
                return mimeTypeForName("application/xml");

            const uint8 firstChar = data.bytesData()[start];
            if (firstChar == '{' || firstChar == '[')
                return mimeTypeForName("application/json");

            return MimeType();
        }

        static bool isLikelyPlainText(ByteArrayView data) noexcept
        {
            const int64 total = static_cast<int64>(data.size());
            if (total <= 0)
                return false;

            const uint8* ptr = data.bytesData();
            int64 pos = 0;
            if (total >= 3 && ptr[0] == 0xEFu && ptr[1] == 0xBBu && ptr[2] == 0xBFu)
                pos = 3;

            const int64 sampleLimit = total < 4096 ? total : 4096;
            for (; pos < sampleLimit; ++pos)
            {
                const uint8 b = ptr[pos];
                if (b == 0x00u)
                    return false;
                if (b < 0x20u && b != '\t' && b != '\n' && b != '\r' && b != '\f' && b != '\v')
                    return false;
            }
            return true;
        }

        static String extractLowerSuffix(StringView fileNameOrPath)
        {
            if (fileNameOrPath.isEmpty())
                return String();

            const sizetype lastSlash = fileNameOrPath.lastIndexOf('/');
            const sizetype lastBackslash = fileNameOrPath.lastIndexOf('\\');
            sizetype baseStart = 0;
            if (lastSlash != StringView::npos && lastBackslash != StringView::npos)
                baseStart = (lastSlash > lastBackslash ? lastSlash : lastBackslash) + 1;
            else if (lastSlash != StringView::npos)
                baseStart = lastSlash + 1;
            else if (lastBackslash != StringView::npos)
                baseStart = lastBackslash + 1;

            const StringView baseName = fileNameOrPath.sliced(baseStart);
            const sizetype dotPos = baseName.lastIndexOf('.');
            if (dotPos == StringView::npos || dotPos == 0 || dotPos + 1 >= baseName.size())
                return String();

            return String(baseName.sliced(dotPos + 1)).toLower();
        }

        MimeType mimeTypeForExtensionOnly(StringView fileNameOrPath) const
        {
            const String ext = extractLowerSuffix(fileNameOrPath);
            if (ext.isEmpty())
                return defaultMimeType();

            const List<MimeType> types = allMimeTypes();
            for (const auto& mt : types)
            {
                const StringList sfxs = mt.suffixes();
                for (const auto& s : sfxs)
                {
                    if (s == ext)
                        return mt;
                }
            }
            return defaultMimeType();
        }

        static bool readFileHeader(StringView filePath, ByteArray& outHeader)
        {
            File file(filePath);
            if (!file.open(File::ReadOnly))
                return false;

            const String chunk = file.read(4096);
            outHeader = ByteArray(chunk.view());
            return true;
        }
    };
} // namespace Kite
