#include <Kite/Archive.h>
#include <Kite/Core.h>

#if defined(KITE_ENABLE_LIBARCHIVE)
#include <archive.h>
#include <archive_entry.h>
#endif

using Kite::Archive;
using Kite::ArchiveEntryInfo;
using Kite::ArchiveResult;
using Kite::ByteArray;
using Kite::CancelToken;
using Kite::Dir;
using Kite::File;
using Kite::FileInfo;
using Kite::List;
using Kite::String;
using Kite::StringList;

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            cCritical() << "Test failed at line" << __LINE__ << ":" << #condition;                                     \
            return __LINE__;                                                                                           \
        }                                                                                                              \
    } while (false)

namespace
{
    ByteArray makeBinaryPayload()
    {
        ByteArray bin;
        bin.reserve(512);
        for (int i = 0; i < 512; ++i)
            bin.append(static_cast<char>(i & 0xFF));
        return bin;
    }

    int testFormatDetectionAndLifecycle()
    {
        CHECK(Archive::formatFromName("zip") == Archive::Zip);
        CHECK(Archive::formatFromName(".ZIP") == Archive::Zip);
        CHECK(Archive::formatFromName("tar") == Archive::Tar);
        CHECK(Archive::formatFromName(".TAR") == Archive::Tar);
        CHECK(Archive::formatFromName("tar.gz") == Archive::TarGz);
        CHECK(Archive::formatFromName(".tgz") == Archive::TarGz);
        CHECK(Archive::formatFromName("unknown") == Archive::Auto);
        CHECK(Archive::formatFromName("") == Archive::Auto);

        Archive empty;
        CHECK(!empty.isOpen());
        CHECK(empty.fileName().isEmpty());
        CHECK(!empty.open(Archive::Read));
        CHECK(!empty.errorString().isEmpty());
        CHECK(empty.toByteArray().isEmpty());

        empty.setFileName("/tmp/sample_name.zip");
        CHECK(empty.fileName() == "/tmp/sample_name.zip");

        empty.setMaxUnpackedSize(4096);
        CHECK(empty.maxUnpackedSize() == 4096);

        CancelToken tok;
        empty.setCancelToken(tok);
        CHECK(!empty.isCanceled());
        tok.cancel();
        CHECK(empty.isCanceled());

        // Move constructor & move assignment
        Archive src(Archive::Zip);
        CHECK(src.isOpen());
        CHECK(src.addData("item.txt", ByteArray("moved_data")));

        Archive movedCtor(std::move(src));
        CHECK(!src.isOpen());
        CHECK(movedCtor.isOpen());
        CHECK(movedCtor.entryCount() == 1);

        Archive movedAssign;
        movedAssign = std::move(movedCtor);
        CHECK(!movedCtor.isOpen());
        CHECK(movedAssign.isOpen());
        const ByteArray packed = movedAssign.toByteArray();
        CHECK(!packed.isEmpty());

        Archive verify(packed);
        CHECK(verify.isOpen());
        CHECK(verify.read("item.txt") == ByteArray("moved_data"));

        return 0;
    }

    int testInMemoryZipTarAndTarGz()
    {
        String sampleText;
        for (int i = 0; i < 150; ++i)
            sampleText += "Kite Archive unified test line " + String::number(i % 10) + "\n";

        const ByteArray binaryBlob = makeBinaryPayload();
        const String longPath = "very/deeply/nested/directory/structure/for/posix/ustar/prefix/testing/archive/folder/"
                                "and_a_fairly_long_filename_inside_tar_archive_0123456789.txt";
        CHECK(longPath.size() > 100);

        for (Archive::Format fmt : {Archive::Zip, Archive::Tar, Archive::TarGz})
        {
            Archive writer(fmt);
            CHECK(writer.isOpen());
            CHECK(writer.format() == fmt);
            CHECK(writer.addDirectory("empty_folder"));
            CHECK(writer.addData("docs/readme.txt", ByteArray("Witaj w Kite::Archive!")));
            CHECK(writer.addData("logs/app.log", ByteArray(sampleText.view())));
            CHECK(writer.addData("bin/payload.dat", binaryBlob));
            if (fmt != Archive::Zip)
                CHECK(writer.addData(longPath, ByteArray("Long UStar entry content")));

            const sizetype expectedCount = (fmt == Archive::Zip) ? 4 : 5;
            CHECK(writer.entryCount() == expectedCount);

            const ByteArray archiveBytes = writer.toByteArray();
            CHECK(!archiveBytes.isEmpty());

            Archive reader;
            CHECK(!reader.isOpen());
            CHECK(reader.open(archiveBytes));
            CHECK(reader.isOpen());
            CHECK(reader.format() == fmt);
            CHECK(reader.count() == expectedCount);
            CHECK(reader.entryCount() == expectedCount);

            const StringList names = reader.entryList();
            CHECK(names.size() == expectedCount);
            CHECK(reader.contains("docs/readme.txt"));
            CHECK(reader.contains("logs/app.log"));
            CHECK(reader.contains("bin/payload.dat"));
            CHECK(!reader.contains("does_not_exist.txt"));

            const List<ArchiveEntryInfo> infos = reader.entryInfoList();
            CHECK(infos.size() == expectedCount);
            bool foundDir = false;
            bool foundBin = false;
            for (const auto& info : infos)
            {
                if (info.isDir && info.filePath.startsWith("empty_folder"))
                    foundDir = true;
                if (info.filePath == "bin/payload.dat")
                {
                    foundBin = true;
                    CHECK(!info.isDir);
                    CHECK(info.uncompressedSize == static_cast<Kite::uint64>(binaryBlob.size()));
                    CHECK(info.lastModified.isValid());
                }
            }
            CHECK(foundDir);
            CHECK(foundBin);

            CHECK(reader.read("docs/readme.txt") == ByteArray("Witaj w Kite::Archive!"));
            CHECK(reader.fileData("logs/app.log") == ByteArray(sampleText.view()));
            CHECK(reader.read("bin/payload.dat") == binaryBlob);
            CHECK(reader.read("empty_folder/").isEmpty());
            CHECK(reader.read("nonexistent_entry").isEmpty());

            if (fmt != Archive::Zip)
            {
                CHECK(reader.contains(longPath));
                CHECK(reader.read(longPath) == ByteArray("Long UStar entry content"));
            }

            // Attempting to write into an archive opened in Read mode
            CHECK(!reader.addData("illegal.txt", ByteArray("nope")));
            CHECK(!reader.addDirectory("illegal_dir"));

            reader.close();
            CHECK(!reader.isOpen());
        }

        return 0;
    }

    int testDiskPackUnpackAndExtract(const String& tmpDir)
    {
        const String srcProj = tmpDir + "/src_proj";
        CHECK(Dir::makePath(srcProj + "/sub"));
        CHECK(Dir::makePath(srcProj + "/empty_subdir"));

        CHECK(File::writeText(srcProj + "/main.cpp", "int main() { return 0; }\n"));
        CHECK(File::writeText(srcProj + "/sub/cfg.ini", "[core]\nversion=1\n"));
        const ByteArray binData = makeBinaryPayload();
        CHECK(File::writeFile(srcProj + "/sub/data.bin", binData));

        const String zipFile = tmpDir + "/manual.zip";
        {
            Archive writer(zipFile);
            CHECK(!writer.isOpen());
            CHECK(writer.open(Archive::Write));
            CHECK(writer.isOpen());
            CHECK(writer.addFile(srcProj + "/main.cpp"));
            CHECK(writer.addDirectory("project", srcProj));
            CHECK(writer.close());
            CHECK(!writer.isOpen());
        }

        {
            Archive reader(zipFile);
            CHECK(!reader.isOpen());
            CHECK(reader.open(Archive::Read));
            CHECK(reader.isOpen());
            CHECK(reader.contains("main.cpp"));
            CHECK(reader.contains("project/sub/cfg.ini"));
            CHECK(reader.contains("project/sub/data.bin"));

            const String singleOut = tmpDir + "/single_extract";
            CHECK(reader.extract("project/sub/cfg.ini", singleOut));
            CHECK(File::readText(singleOut + "/project/sub/cfg.ini") == "[core]\nversion=1\n");
            CHECK(!reader.extract("missing/file.txt", singleOut));
        }

        const String singleFileArc = tmpDir + "/single_file.tar";
        CHECK(Archive::pack(singleFileArc, srcProj + "/main.cpp", "tar"));
        CHECK(Archive::unpack(singleFileArc, tmpDir + "/out_single", "tar"));
        CHECK(File::readText(tmpDir + "/out_single/main.cpp") == "int main() { return 0; }\n");

        const String noExtZip = tmpDir + "/packed_no_ext_zip";
        const String noExtTgz = tmpDir + "/packed_no_ext_tgz";
        const String autoTgz = tmpDir + "/packed_auto.tar.gz";

        CHECK(Archive::pack(noExtZip, srcProj, "zip"));
        CHECK(Archive::pack(noExtTgz, srcProj, Archive::TarGz));
        CHECK(Archive::pack(autoTgz, srcProj));

        CHECK(Archive::unpack(noExtZip, tmpDir + "/out_zip"));
        CHECK(Archive::unpack(noExtTgz, tmpDir + "/out_tgz"));
        CHECK(Archive::unpack(autoTgz, tmpDir + "/out_auto"));

        for (const String& outBase : {tmpDir + "/out_zip", tmpDir + "/out_tgz", tmpDir + "/out_auto"})
        {
            CHECK(File::readText(outBase + "/main.cpp") == "int main() { return 0; }\n");
            CHECK(File::readText(outBase + "/sub/cfg.ini") == "[core]\nversion=1\n");
            CHECK(File::readFile(outBase + "/sub/data.bin") == binData);
            CHECK(Dir(outBase + "/empty_subdir").exists());
        }

        CHECK(!Archive::pack(tmpDir + "/fail.zip", tmpDir + "/nonexistent_source_xyz"));
        CHECK(!Archive::lastError().isEmpty());

        CHECK(!Archive::pack(tmpDir + "/fail.rar", srcProj, "rar"));
        CHECK(Archive::lastError().contains("Unsupported"));

        CHECK(!Archive::unpack(tmpDir + "/nonexistent_archive.zip", tmpDir + "/out_fail"));
        CHECK(!Archive::lastError().isEmpty());

        CHECK(!Archive::unpack(autoTgz, tmpDir + "/out_fail_fmt", "rar"));
        CHECK(Archive::lastError().contains("Unsupported"));

        const String emptyArc = tmpDir + "/empty.zip";
        CHECK(File::writeFile(emptyArc, ByteArray{}));
        CHECK(!Archive::unpack(emptyArc, tmpDir + "/out_empty"));
        CHECK(Archive::lastError().contains("empty"));

        const String corruptZip = tmpDir + "/corrupt.zip";
        CHECK(File::writeText(corruptZip, "NOT_A_VALID_ARCHIVE_PAYLOAD_12345"));
        CHECK(!Archive::unpack(corruptZip, tmpDir + "/out_corrupt_zip", Archive::Zip));

        const String corruptTgz = tmpDir + "/corrupt.tar.gz";
        CHECK(File::writeText(corruptTgz, "INVALID_GZIP_STREAM_DATA"));
        CHECK(!Archive::unpack(corruptTgz, tmpDir + "/out_corrupt_tgz", Archive::TarGz));

        Archive memBad;
        CHECK(!memBad.open(ByteArray{}));
        CHECK(!memBad.open(ByteArray("corrupt_bytes"), Archive::Zip));

        return 0;
    }

    ByteArray buildCraftedArchiveWithUnsafePath(Archive::Format fmt, StringView unsafePath)
    {
        Archive base(fmt);
        base.addData("placeholder_path_slot_00000000000000000000000000000000.txt", ByteArray("malicious"));
        ByteArray bytes = base.toByteArray();
        const String placeholder = "placeholder_path_slot_00000000000000000000000000000000.txt";
        if (fmt == Archive::Tar)
        {
            std::memset(bytes.data(), 0, 100);
            std::memcpy(bytes.data(), unsafePath.data(), unsafePath.size());
            std::memset(bytes.data() + 148, ' ', 8);
            uint32 sum = 0;
            for (std::size_t i = 0; i < 512; ++i)
                sum += static_cast<unsigned char>(bytes[i]);
            char chk[8]{};
            std::snprintf(chk, sizeof(chk), "%06o", sum);
            std::memcpy(bytes.data() + 148, chk, 6);
            bytes[154] = '\0';
            bytes[155] = ' ';
        }
        else
        {
            std::size_t searchPos = 0;
            while (searchPos < bytes.size())
            {
                const std::size_t hit = bytes.indexOf(placeholder.view(), searchPos);
                if (hit == ByteArray::npos)
                    break;
                std::memset(bytes.data() + hit, 0, placeholder.size());
                std::memcpy(bytes.data() + hit, unsafePath.data(), unsafePath.size());
                searchPos = hit + placeholder.size();
            }
        }
        return bytes;
    }

    int testSecurityTraversalAndLimits(const String& tmpDir)
    {
        for (Archive::Format fmt : {Archive::Zip, Archive::Tar})
        {
            Archive reader1(buildCraftedArchiveWithUnsafePath(fmt, "../evil.txt"));
            CHECK(reader1.isOpen());
            CHECK(!reader1.extractAll(tmpDir + "/safe_out"));

            Archive reader2(buildCraftedArchiveWithUnsafePath(fmt, "..\\evil.txt"));
            CHECK(reader2.isOpen());
            CHECK(!reader2.extractAll(tmpDir + "/safe_out"));

            Archive reader3(buildCraftedArchiveWithUnsafePath(fmt, "sub/../../escape.txt"));
            CHECK(reader3.isOpen());
            CHECK(!reader3.extractAll(tmpDir + "/safe_out"));
        }

        Archive bombWriter(Archive::Zip);
        CHECK(bombWriter.addData("big.txt", ByteArray(1024, 'A')));
        const ByteArray bombBytes = bombWriter.toByteArray();

        Archive bombReader;
        bombReader.setMaxUnpackedSize(64);
        CHECK(bombReader.open(bombBytes));
        CHECK(!bombReader.extractAll(tmpDir + "/bomb_out"));

        Archive multiWriter(Archive::Zip);
        CHECK(multiWriter.addData("p1.txt", ByteArray(40, 'X')));
        CHECK(multiWriter.addData("p2.txt", ByteArray(40, 'Y')));
        Archive multiReader;
        multiReader.setMaxUnpackedSize(64);
        CHECK(multiReader.open(multiWriter.toByteArray()));
        CHECK(!multiReader.extractAll(tmpDir + "/multi_bomb_out"));

#if !defined(_WIN32)
        const String outsideDir = tmpDir + "/outside_target";
        const String symlinkRoot = tmpDir + "/symlink_root";
        CHECK(Dir::makePath(outsideDir));
        CHECK(Dir::makePath(symlinkRoot));
        if (Dir::createSymlink(outsideDir, symlinkRoot + "/escape"))
        {
            Archive symWriter(Archive::Zip);
            CHECK(symWriter.addData("escape/pwned.txt", ByteArray("escaped")));
            Archive symReader(symWriter.toByteArray());
            CHECK(symReader.isOpen());
            CHECK(!symReader.extractAll(symlinkRoot));
            CHECK(!FileInfo(outsideDir + "/pwned.txt").exists());
        }
#endif

        return 0;
    }

    int testDeclarativePackAndUnpack(const String& tmpDir)
    {
        const String srcDir = tmpDir + "/decl_src";
        const String extraFile = tmpDir + "/extra_note.md";
        CHECK(Dir::makePath(srcDir + "/sub"));
        CHECK(File::writeText(srcDir + "/keep.txt", "kept"));
        CHECK(File::writeText(srcDir + "/ignore.tmp", "temp"));
        CHECK(File::writeText(srcDir + "/debug.log", "log"));
        CHECK(File::writeText(srcDir + "/.secret_cfg", "hidden=1"));
        CHECK(File::writeText(srcDir + "/sub/data.json", "{}"));
        CHECK(File::writeText(extraFile, "# Extra"));

        const String archiveNoHidden = tmpDir + "/decl_no_hidden.tar.gz";
        const ArchiveResult packNoHidden = Kite::Pack(
            archiveNoHidden,
            Kite::Source{srcDir, "bundle"},
            Kite::Source{extraFile, "docs/note.md"},
            Kite::Exclude{"*.tmp", "*.log"},
            Kite::IncludeHidden{false},
            Archive::TarGz
        );
        CHECK(packNoHidden.ok);
        CHECK(static_cast<bool>(packNoHidden));
        CHECK(!packNoHidden.canceled);
        CHECK(packNoHidden.entryCount > 0);

        const String outNoHidden = tmpDir + "/decl_out_no_hidden";
        const ArchiveResult unpackNoHidden = Kite::Unpack(
            archiveNoHidden, Kite::Destination{outNoHidden}, Kite::MaxUnpackedSize{1024u * 1024u}
        );
        CHECK(unpackNoHidden.ok);
        CHECK(FileInfo(outNoHidden + "/bundle/keep.txt").exists());
        CHECK(FileInfo(outNoHidden + "/bundle/sub/data.json").exists());
        CHECK(FileInfo(outNoHidden + "/docs/note.md").exists());
        CHECK(!FileInfo(outNoHidden + "/bundle/ignore.tmp").exists());
        CHECK(!FileInfo(outNoHidden + "/bundle/debug.log").exists());
        CHECK(!FileInfo(outNoHidden + "/bundle/.secret_cfg").exists());

        const String archiveWithHidden = tmpDir + "/decl_with_hidden.zip";
        const ArchiveResult packWithHidden = Kite::Pack(
            archiveWithHidden,
            Kite::Source{srcDir},
            Kite::Exclude{StringList{"*.tmp", "*.log"}},
            Kite::IncludeHidden{true},
            Archive::Zip
        );
        CHECK(packWithHidden.ok);

        const String outWithHidden = tmpDir + "/decl_out_with_hidden";
        const ArchiveResult unpackWithHidden = Kite::Unpack(
            archiveWithHidden, Kite::Destination{outWithHidden}, Archive::Zip
        );
        CHECK(unpackWithHidden.ok);
        CHECK(FileInfo(outWithHidden + "/.secret_cfg").exists());
        CHECK(File::readText(outWithHidden + "/.secret_cfg") == "hidden=1");

        const ArchiveResult smallLimitRes = Kite::Unpack(
            archiveWithHidden, Kite::Destination{tmpDir + "/decl_fail_limit"}, Kite::MaxUnpackedSize{2u}
        );
        CHECK(!smallLimitRes.ok);
        CHECK(!static_cast<bool>(smallLimitRes));

        const ArchiveResult noSourceRes = Kite::Pack(tmpDir + "/no_src.zip");
        CHECK(!noSourceRes.ok);
        CHECK(!noSourceRes.errorString.isEmpty());

        const ArchiveResult missingSourceRes = Kite::Pack(
            tmpDir + "/missing_src.zip", Kite::Source{tmpDir + "/does_not_exist_dir"}
        );
        CHECK(!missingSourceRes.ok);

        const ArchiveResult noDestRes = Kite::Unpack(archiveWithHidden);
        CHECK(!noDestRes.ok);
        CHECK(!noDestRes.errorString.isEmpty());

        CancelToken cancelTok;
        cancelTok.cancel();

        const String canceledArchive = tmpDir + "/canceled_pack.zip";
        const ArchiveResult canceledPackRes = Kite::Pack(canceledArchive, Kite::Source{srcDir}, cancelTok);
        CHECK(!canceledPackRes.ok);
        CHECK(canceledPackRes.canceled);
        CHECK(!FileInfo(canceledArchive).exists());

        const ArchiveResult canceledUnpackRes = Kite::Unpack(
            archiveWithHidden, Kite::Destination{tmpDir + "/canceled_out"}, cancelTok
        );
        CHECK(!canceledUnpackRes.ok);
        CHECK(canceledUnpackRes.canceled);

        // Static Archive::pack/unpack for single file and errors + cancelToken() + closed archive errors
        const String singleFile = tmpDir + "/single.txt";
        CHECK(File::writeText(singleFile, "SingleFileData"));

        const String singleArc = tmpDir + "/single.tar";
        CHECK(Archive::pack(singleArc, singleFile, "tar"));
        CHECK(Archive::lastError().isEmpty());

        const String singleOut = tmpDir + "/single_out";
        CHECK(Archive::unpack(singleArc, singleOut, "tar"));
        CHECK(File::readText(singleOut + "/single.txt") == "SingleFileData");

        CHECK(!Archive::pack(tmpDir + "/bad_fmt.arc", singleFile, "rar"));
        CHECK(!Archive::lastError().isEmpty());
        CHECK(!Archive::pack(tmpDir + "/no_src.zip", tmpDir + "/missing_source_xyz"));
        CHECK(!Archive::lastError().isEmpty());

        CHECK(!Archive::unpack(singleArc, singleOut, "rar"));
        CHECK(!Archive::lastError().isEmpty());
        CHECK(!Archive::unpack(tmpDir + "/missing_archive_xyz.zip", singleOut));
        CHECK(!Archive::lastError().isEmpty());

        // Archive(filePath), open(mode), addFile(singleArg), fileData(), read(dir), and operation errors
        const String ctorPath = tmpDir + "/ctor_test.zip";
        Archive pathArc(ctorPath);
        CHECK(pathArc.cancelToken().isCanceled() == false);
        CHECK(!pathArc.addData("x.txt", ByteArray("1")));
        CHECK(!pathArc.addFile(singleFile));
        CHECK(!pathArc.addDirectory("d"));
        CHECK(!pathArc.addDirectory("d", srcDir));
        CHECK(!pathArc.extract("x.txt", singleOut));
        CHECK(!pathArc.extractAll(singleOut));

        CHECK(pathArc.open(Archive::Write));
        CHECK(pathArc.addFile(singleFile));
        CHECK(pathArc.addDirectory("empty_dir"));
        CHECK(!pathArc.addData("", ByteArray("1")));
        CHECK(!pathArc.addDirectory(""));
        CHECK(!pathArc.addFile("missing.txt", tmpDir + "/no_such_file.txt"));
        CHECK(!pathArc.addDirectory("bad", tmpDir + "/no_such_dir"));
        CHECK(pathArc.close());

        CHECK(pathArc.open(Archive::Read));
        CHECK(pathArc.fileData("single.txt") == ByteArray("SingleFileData"));
        CHECK(pathArc.read("empty_dir/").isEmpty());
        CHECK(!pathArc.extract("missing_entry.txt", singleOut));
        CHECK(pathArc.close());

        Archive emptyBytesArc;
        CHECK(!emptyBytesArc.open(ByteArray()));
        const String emptyFile = tmpDir + "/empty_file.zip";
        CHECK(File::writeText(emptyFile, ""));
        CHECK(!emptyBytesArc.open(emptyFile));

        // Archive write failure to non-existent directory and format detection (512 zeros = Tar, unknown extension)
        {
            Archive badOutArc("/nonexistent_kite_arc_dir_987654/out.zip");
            CHECK(badOutArc.open(Archive::Write, Archive::Zip));
            CHECK(badOutArc.addData("a.txt", ByteArray("abc")));
            CHECK(!badOutArc.close());
            CHECK(!badOutArc.errorString().isEmpty());

            Archive unknownExtArc("bundle.unknown_ext");
            CHECK(!unknownExtArc.open(Archive::Read));

            Archive zeroTarArc;
            (void)zeroTarArc.open(ByteArray(512, '\0'));
            Archive shortArc;
            CHECK(!shortArc.open(ByteArray("short")));

            // Exceeding maxUnpackedSize for compressed TarGz archive
            Archive bigTarGz(Archive::TarGz);
            CHECK(bigTarGz.isOpen());
            CHECK(bigTarGz.addData("big.bin", ByteArray(2048, 'Z')));
            const ByteArray gzBytes = bigTarGz.toByteArray();
            CHECK(!gzBytes.isEmpty());

            Archive smallLimitTarGz;
            smallLimitTarGz.setMaxUnpackedSize(128);
            CHECK(!smallLimitTarGz.open(gzBytes, Archive::TarGz));
            CHECK(!smallLimitTarGz.errorString().isEmpty());

            // Canceling archive write and extraction via CancelToken
            CancelToken midCancel;
            Archive canceledWriteArc(Archive::Zip);
            canceledWriteArc.setCancelToken(midCancel);
            CHECK(canceledWriteArc.open(Archive::Write));
            CHECK(canceledWriteArc.addData("one.txt", ByteArray("123")));
            midCancel.cancel();
            CHECK(!canceledWriteArc.close());
            CHECK(canceledWriteArc.errorString().contains("canceled"));

            Archive validZipForCancel;
            CHECK(validZipForCancel.open(gzBytes, Archive::TarGz));
            validZipForCancel.setCancelToken(midCancel);
            CHECK(!validZipForCancel.extractAll(tmpDir + "/canceled_extract_dir"));
        }

#if defined(KITE_ENABLE_LIBARCHIVE)
        // Reading CPIO archive via libarchive backend (readWithLibArchive) + limits and path traversal rejection
        {
            auto buildCpio = [](bool includeTraversal, bool includeEmptyName) -> ByteArray
            {
                ByteArray out(65536, '\0');
                std::size_t used = 0;
                struct archive* a = ::archive_write_new();
                ::archive_write_set_format_cpio_newc(a);
                if (::archive_write_open_memory(a, out.data(), out.size(), &used) != ARCHIVE_OK)
                {
                    ::archive_write_free(a);
                    return {};
                }

                struct archive_entry* dirEnt = ::archive_entry_new();
                ::archive_entry_set_pathname(dirEnt, "cpio_dir/");
                ::archive_entry_set_filetype(dirEnt, AE_IFDIR);
                ::archive_entry_set_perm(dirEnt, 0755);
                ::archive_entry_set_size(dirEnt, 0);
                ::archive_write_header(a, dirEnt);
                ::archive_entry_free(dirEnt);

                struct archive_entry* fileEnt = ::archive_entry_new();
                ::archive_entry_set_pathname(fileEnt, "cpio_dir/hello.txt");
                ::archive_entry_set_filetype(fileEnt, AE_IFREG);
                ::archive_entry_set_perm(fileEnt, 0644);
                ::archive_entry_set_mtime(fileEnt, 1767267296, 0);
                ::archive_entry_set_size(fileEnt, 11);
                ::archive_write_header(a, fileEnt);
                ::archive_write_data(a, "CPIO_LIBARC", 11);
                ::archive_entry_free(fileEnt);

                if (includeTraversal)
                {
                    struct archive_entry* badEnt = ::archive_entry_new();
                    ::archive_entry_set_pathname(badEnt, "../evil.txt");
                    ::archive_entry_set_filetype(badEnt, AE_IFREG);
                    ::archive_entry_set_size(badEnt, 3);
                    ::archive_write_header(a, badEnt);
                    ::archive_write_data(a, "bad", 3);
                    ::archive_entry_free(badEnt);
                }

                if (includeEmptyName)
                {
                    struct archive_entry* emptyEnt = ::archive_entry_new();
                    ::archive_entry_set_pathname(emptyEnt, "");
                    ::archive_entry_set_filetype(emptyEnt, AE_IFREG);
                    ::archive_entry_set_size(emptyEnt, 0);
                    ::archive_write_header(a, emptyEnt);
                    ::archive_entry_free(emptyEnt);
                }

                ::archive_write_close(a);
                ::archive_write_free(a);
                out.resize(used);
                return out;
            };

            const ByteArray cpioBytes = buildCpio(false, false);
            CHECK(!cpioBytes.isEmpty());

            Archive cpioReader;
            CHECK(cpioReader.open(cpioBytes));
            CHECK(cpioReader.isOpen());
            CHECK(cpioReader.fileData("cpio_dir/hello.txt") == ByteArray("CPIO_LIBARC"));
            CHECK(cpioReader.extractAll(tmpDir + "/cpio_out"));
            CHECK(File::readText(tmpDir + "/cpio_out/cpio_dir/hello.txt") == "CPIO_LIBARC");

            Archive cpioLimitReader;
            cpioLimitReader.setMaxUnpackedSize(4);
            CHECK(!cpioLimitReader.open(cpioBytes));
            CHECK(!cpioLimitReader.errorString().isEmpty());

            const ByteArray badCpioBytes = buildCpio(true, false);
            Archive badCpioReader;
            CHECK(!badCpioReader.open(badCpioBytes));
            CHECK(badCpioReader.errorString().contains("Unsafe"));

            // CPIO z wpisem typu symlink (AE_IFLNK) -> bezpiecznie pomijany przez readWithLibArchive
            ByteArray symlinkCpio(32768, '\0');
            std::size_t symUsed = 0;
            struct archive* sa = ::archive_write_new();
            ::archive_write_set_format_cpio_newc(sa);
            if (::archive_write_open_memory(sa, symlinkCpio.data(), symlinkCpio.size(), &symUsed) == ARCHIVE_OK)
            {
                struct archive_entry* lnk = ::archive_entry_new();
                ::archive_entry_set_pathname(lnk, "sym_link");
                ::archive_entry_set_filetype(lnk, AE_IFLNK);
                ::archive_entry_set_symlink(lnk, "/etc/hosts");
                ::archive_entry_set_size(lnk, 0);
                ::archive_write_header(sa, lnk);
                ::archive_entry_free(lnk);

                struct archive_entry* reg = ::archive_entry_new();
                ::archive_entry_set_pathname(reg, "kept_after_symlink.txt");
                ::archive_entry_set_filetype(reg, AE_IFREG);
                ::archive_entry_set_size(reg, 2);
                ::archive_write_header(sa, reg);
                ::archive_write_data(sa, "OK", 2);
                ::archive_entry_free(reg);

                ::archive_write_close(sa);
                ::archive_write_free(sa);
                symlinkCpio.resize(symUsed);

                Archive symArc;
                CHECK(symArc.open(symlinkCpio));
                CHECK(symArc.fileData("kept_after_symlink.txt") == ByteArray("OK"));
            }
            else
            {
                ::archive_write_free(sa);
            }
        }
#endif

        // Long USTAR path (>100 chars -> prefix/name split in TAR), Kite::Pack/Unpack errors, and single file without prefix
        {
            const String longUstarPath =
                "very/deep/nested/directory/structure/that/exceeds/one/hundred/characters/in/total/length/for/ustar/prefix_split_test.txt";
            Archive ustarTar(Archive::Tar);
            CHECK(ustarTar.isOpen());
            CHECK(ustarTar.addData(longUstarPath, ByteArray("USTAR_LONG_OK"), DateTime()));
            const ByteArray ustarBytes = ustarTar.toByteArray();
            CHECK(!ustarBytes.isEmpty());

            Archive ustarReader(ustarBytes);
            CHECK(ustarReader.isOpen());
            CHECK(ustarReader.fileData(longUstarPath) == ByteArray("USTAR_LONG_OK"));

            const ArchiveResult singleFilePack = Kite::Pack(
                tmpDir + "/single_no_prefix.zip", Kite::Source{singleFile}
            );
            CHECK(singleFilePack.ok);

            const ArchiveResult failOutPack = Kite::Pack(
                "/nonexistent_kite_pack_dir_987654/fail.zip", Kite::Source{singleFile}
            );
            CHECK(!failOutPack.ok && !failOutPack.errorString.isEmpty());

            const ArchiveResult failMissingUnpack = Kite::Unpack(
                tmpDir + "/does_not_exist_arc.zip", Kite::Destination{tmpDir + "/fail_unpack_out"}
            );
            CHECK(!failMissingUnpack.ok && !failMissingUnpack.errorString.isEmpty());

            CHECK(!Archive::pack("/nonexistent_kite_pack_dir_987654/s.zip", singleFile));
            CHECK(!Archive::unpack(tmpDir + "/does_not_exist_arc.zip", tmpDir + "/fail_unpack_out2"));

            // V7 TAR format detection (header checksum without "ustar") and .tar paths
            Archive missingTar(tmpDir + "/missing_backup.tar");
            CHECK(!missingTar.open(Archive::Read));

            ByteArray v7TarHeader(1024, '\0');
            std::memcpy(v7TarHeader.data(), "v7file.txt", 10);
            std::memcpy(v7TarHeader.data() + 100, "0000644", 7);
            std::memcpy(v7TarHeader.data() + 124, "00000000000", 11);
            std::memcpy(v7TarHeader.data() + 136, "00000000000", 11);
            uint32 cksum = 0;
            for (std::size_t i = 0; i < 512; ++i)
                cksum += (i >= 148 && i < 156) ? static_cast<unsigned char>(' ')
                                               : static_cast<unsigned char>(v7TarHeader[i]);
            char octalBuf[8]{};
            std::snprintf(octalBuf, sizeof(octalBuf), "%06o", cksum);
            std::memcpy(v7TarHeader.data() + 148, octalBuf, 6);
            v7TarHeader[154] = '\0';
            v7TarHeader[155] = ' ';
            Archive v7Reader(v7TarHeader);
            CHECK(v7Reader.isOpen() && v7Reader.format() == Archive::Format::Tar);
            CHECK(v7Reader.contains("v7file.txt"));

            // Kite::Pack: missing Source, non-existent Source, pre-canceled token, Source with directory prefix, and Kite::Unpack with CancelToken
            const ArchiveResult noSrcPack = Kite::Pack(tmpDir + "/nosrc.zip");
            CHECK(!noSrcPack.ok && noSrcPack.errorString.contains("No Source"));

            const ArchiveResult missingSrcPack = Kite::Pack(
                tmpDir + "/missingsrc.zip", Kite::Source{tmpDir + "/does_not_exist_src_file.txt"}
            );
            CHECK(!missingSrcPack.ok && missingSrcPack.errorString.contains("does not exist"));

            CancelToken preCanceledPackTok;
            preCanceledPackTok.cancel();
            const ArchiveResult canceledDirPackRes = Kite::Pack(
                tmpDir + "/canceled_pack.zip", Kite::Source{singleFile}, preCanceledPackTok
            );
            CHECK(!canceledDirPackRes.ok && canceledDirPackRes.canceled);

            const String prefDir = tmpDir + "/pref_src_dir";
            CHECK(Dir::makePath(prefDir));
            CHECK(File::writeText(prefDir + "/item.txt", "PREFIXED_ITEM"));
            const String prefZip = tmpDir + "/prefixed_dir.zip";
            const ArchiveResult prefPack = Kite::Pack(prefZip, Kite::Source{prefDir, "custom_root"});
            CHECK(prefPack.ok && prefPack.entryCount >= 2);

            const ArchiveResult canceledDirUnpackRes = Kite::Unpack(
                prefZip, Kite::Destination{tmpDir + "/canceled_unpack_dest"}, preCanceledPackTok
            );
            CHECK(!canceledDirUnpackRes.ok && canceledDirUnpackRes.canceled);

#if defined(KITE_ENABLE_LIBARCHIVE)
            // CPIO containing only a symlink entry -> parseWithLibArchive rejects empty archive (entries.isEmpty())
            ByteArray onlySymCpio(16384, '\0');
            std::size_t onlySymUsed = 0;
            struct archive* osa = ::archive_write_new();
            ::archive_write_set_format_cpio_newc(osa);
            if (::archive_write_open_memory(osa, onlySymCpio.data(), onlySymCpio.size(), &onlySymUsed) == ARCHIVE_OK)
            {
                struct archive_entry* lnk = ::archive_entry_new();
                ::archive_entry_set_pathname(lnk, "only_symlink");
                ::archive_entry_set_filetype(lnk, AE_IFLNK);
                ::archive_entry_set_symlink(lnk, "/etc/passwd");
                ::archive_entry_set_size(lnk, 0);
                ::archive_write_header(osa, lnk);
                ::archive_entry_free(lnk);
                ::archive_write_close(osa);
                ::archive_write_free(osa);
                onlySymCpio.resize(onlySymUsed);

                Archive emptyFilteredCpio;
                CHECK(!emptyFilteredCpio.open(onlySymCpio));
            }
            else
            {
                ::archive_write_free(osa);
            }
#endif
        }

        // Edge cases: corrupted ZIP, TAR filename truncation, addFile/addDirectory, normalization, and CancelToken
        {
            Archive writer(Archive::Tar);
            CHECK(!writer.addFile(tmpDir + "/missing_input_file.txt", "missing.txt"));
            CHECK(writer.addDirectory("trailing_slash/", tmpDir + "/pref_src_dir"));
            CHECK(writer.addData("/leading_slash.txt", ByteArray("SLASH_OK")));
            CHECK(!writer.addData("../escape.txt", ByteArray("BAD")));
            CHECK(!writer.addData("a/../b.txt", ByteArray("BAD")));

            const String unsplitLongTarName(120, 'x');
            CHECK(writer.addData(unsplitLongTarName, ByteArray("TRUNC")));
            const ByteArray edgeTarBytes = writer.toByteArray();
            CHECK(!edgeTarBytes.isEmpty());

            Archive edgeTarReader;
            CHECK(edgeTarReader.open(edgeTarBytes, Archive::Tar));
            CHECK(edgeTarReader.contains("trailing_slash/item.txt"));
            CHECK(edgeTarReader.contains("leading_slash.txt"));

            Archive zipMaker(Archive::Zip);
            CHECK(zipMaker.addData("payload.txt", ByteArray("0123456789ABCDEF")));
            const ByteArray validZip = zipMaker.toByteArray();
            CHECK(!validZip.isEmpty());

            // 1) Invalid cdOffset/cdSize in EOCD -> parseZipBytes returns false
            ByteArray badCdRange = validZip;
            const std::size_t eocdIdx = badCdRange.size() - 22;
            badCdRange[eocdIdx + 12] = static_cast<ByteArray::value_type>(0xFF);
            badCdRange[eocdIdx + 13] = static_cast<ByteArray::value_type>(0xFF);
            Archive badZip1;
            CHECK(!badZip1.open(badCdRange, Archive::Zip));

            // 2) Corrupted Central Directory signature -> parseZipBytes returns false
            ByteArray badCdSig = validZip;
            const uint32 cdOff = static_cast<uint32>(static_cast<uint8>(validZip[eocdIdx + 16])) |
                                 (static_cast<uint32>(static_cast<uint8>(validZip[eocdIdx + 17])) << 8u) |
                                 (static_cast<uint32>(static_cast<uint8>(validZip[eocdIdx + 18])) << 16u) |
                                 (static_cast<uint32>(static_cast<uint8>(validZip[eocdIdx + 19])) << 24u);
            badCdSig[cdOff] = 'X';
            Archive badZip2;
            CHECK(!badZip2.open(badCdSig, Archive::Zip));

            // 3) Excessive entry filename length in CD -> parseZipBytes returns false
            ByteArray badNameLen = validZip;
            badNameLen[cdOff + 28] = static_cast<ByteArray::value_type>(0xFF);
            badNameLen[cdOff + 29] = static_cast<ByteArray::value_type>(0x7F);
            Archive badZip3;
            CHECK(!badZip3.open(badNameLen, Archive::Zip));

            // 4) Corrupted Local File Header signature -> fileData() is empty
            ByteArray badLocalSig = validZip;
            badLocalSig[0] = 'Z';
            Archive badZip4;
            CHECK(badZip4.open(badLocalSig, Archive::Zip));
            CHECK(badZip4.fileData("payload.txt").isEmpty());

            // 5) Unsupported compression method (99) -> fileData() is empty
            ByteArray badMethod = validZip;
            badMethod[cdOff + 10] = static_cast<char>(99);
            badMethod[cdOff + 11] = static_cast<char>(0);
            Archive badZip5;
            CHECK(badZip5.open(badMethod, Archive::Zip));
            CHECK(badZip5.fileData("payload.txt").isEmpty());

            // 6) CRC32 mismatch -> fileData() is empty
            ByteArray badCrc = validZip;
            badCrc[cdOff + 16] = static_cast<char>(static_cast<uint8>(badCrc[cdOff + 16]) ^ 0xFFu);
            Archive badZip6;
            CHECK(badZip6.open(badCrc, Archive::Zip));
            CHECK(badZip6.fileData("payload.txt").isEmpty());

            // 7) Exceeding maxUnpackedSize when reading ZIP entry
            Archive limitedZip;
            limitedZip.setMaxUnpackedSize(4);
            CHECK(limitedZip.open(validZip, Archive::Zip));
            CHECK(limitedZip.fileData("payload.txt").isEmpty());

            // 8) extractAll() on a closed archive and with a canceled CancelToken
            Archive closedArc;
            CHECK(!closedArc.extractAll(tmpDir + "/closed_out"));

            Archive cancelExtract;
            CHECK(cancelExtract.open(validZip, Archive::Zip));
            CancelToken tok;
            tok.cancel();
            cancelExtract.setCancelToken(tok);
            CHECK(!cancelExtract.extractAll(tmpDir + "/canceled_extract_out"));
        }

        return 0;
    }

    int testLazyEntryViewsAndSelectiveExtraction(const String& tmpDir)
    {
        using namespace Kite::Literals;

        Archive writer(Archive::Zip);
        CHECK(writer.addDirectory("config"));
        CHECK(writer.addData("config/app.json", ByteArray(R"({"env":"prod"})")));
        CHECK(writer.addData("config/db.json", ByteArray(R"({"port":5432})")));
        CHECK(writer.addData("config/readme.md", ByteArray("# Docs")));
        CHECK(writer.addData("logs/big.log", ByteArray(2048, 'X')));
        const ByteArray zipBytes = writer.toByteArray();
        CHECK(!zipBytes.isEmpty());

        Archive reader(zipBytes);
        CHECK(reader.isOpen());

        // Zero-copy Item queries on entryViews()
        const auto jsonCount = reader.entryViews().count(Item.isFile() && Item.name().endsWith(".json"));
        CHECK(jsonCount == 2);
        CHECK(reader.entryViews().any(Item.path() == "logs/big.log" && Item.size() == 2048));
        CHECK(reader.entryViews().where(Item.isDir()).count() == 1);

        // Single-entry read() without extracting to disk
        const auto manifest = reader.entryViews().where(Item.name() == "app.json").first();
        CHECK(manifest.isValid());
        CHECK(manifest.path() == "config/app.json");
        CHECK(manifest.name() == "app.json");
        CHECK(manifest.read().toStringView() == R"({"env":"prod"})");

        // Selective extraction of filtered subset
        const String outDir = tmpDir + "/lazy_selected";
        const ArchiveResult res = reader.entryViews()
            .where(Item.isFile() && Item.path().startsWith("config/") && Item.name().endsWith(".json") && Item.size() < 1_KiB)
            .extractTo(outDir);

        CHECK(res.ok);
        CHECK(res.entryCount == 2);
        CHECK(File::exists(outDir + "/config/app.json"));
        CHECK(File::exists(outDir + "/config/db.json"));
        CHECK(!File::exists(outDir + "/config/readme.md"));
        CHECK(!File::exists(outDir + "/logs/big.log"));

        // One-liner temporary Archive::fromFile("...").entryViews() with .log(...) and Item.total
        const String arcDiskPath = tmpDir + "/temporary_chain.zip";
        CHECK(File::writeBytes(arcDiskPath, zipBytes));
        const String oneLinerOut = tmpDir + "/one_liner_out";

        const ArchiveResult oneLinerRes = Archive::fromFile(arcDiskPath).entryViews()
            .where(Item.isFile() && Item.path().startsWith("config/") && Item.name().endsWith(".json"))
            .log("[{}/{}] Extracting: {} ({} B)", Item.index + 1, Item.total, Item.path(), Item.size())
            .extractTo(oneLinerOut);

        CHECK(oneLinerRes.ok);
        CHECK(oneLinerRes.entryCount == 2);
        CHECK(File::exists(oneLinerOut + "/config/app.json"));
        CHECK(File::exists(oneLinerOut + "/config/db.json"));

        // Cancellation & error handling on temporary Archive::fromFile("...").entryViews().extractTo(..., token)
        CancelToken cancelTok;
        cancelTok.cancel();
        const ArchiveResult canceledRes = Archive::fromFile(arcDiskPath).entryViews()
            .where(Item.isFile())
            .extractTo(tmpDir + "/canceled_one_liner", cancelTok);
        CHECK(!canceledRes.ok);
        CHECK(canceledRes.canceled);

        const ArchiveResult missingArcRes = Archive::fromFile(tmpDir + "/does_not_exist.zip").entryViews()
            .extractTo(tmpDir + "/missing_out");
        CHECK(!missingArcRes.ok);
        CHECK(!missingArcRes.errorString.isEmpty());

        // Lazy directory walk + .log() + .packTo() with filtering, Prefix, and CancelToken
        const String packSrcDir = tmpDir + "/walk_pack_src";
        CHECK(Dir::makePath(packSrcDir + "/sub"));
        CHECK(File::writeText(packSrcDir + "/keep.txt", "keep_data"));
        CHECK(File::writeText(packSrcDir + "/sub/config.json", R"({"ok":true})"));
        CHECK(File::writeText(packSrcDir + "/sub/skip.tmp", "temp_ignored"));

        const String packedWalkZip = tmpDir + "/walk_packed.zip";
        const ArchiveResult walkPackRes = Dir(packSrcDir).walk()
            .where(Item.isFile() && !Item.name().endsWith(".tmp"))
            .log("[{}] Packing: {} ({} B)", Item.index + 1, Item.path(), Item.size())
            .packTo(packedWalkZip, Kite::Prefix{"release"});

        CHECK(walkPackRes.ok);
        CHECK(walkPackRes.entryCount == 2);

        const Archive verifyWalk = Archive::fromFile(packedWalkZip);
        CHECK(verifyWalk.isOpen());
        CHECK(verifyWalk.contains("release/keep.txt"));
        CHECK(verifyWalk.contains("release/sub/config.json"));
        CHECK(!verifyWalk.contains("release/sub/skip.tmp"));
        CHECK(verifyWalk.read("release/sub/config.json").toStringView() == R"({"ok":true})");

        const String canceledWalkZip = tmpDir + "/walk_canceled.zip";
        const ArchiveResult walkCancelRes = Dir(packSrcDir).walk()
            .where(Item.isFile())
            .packTo(canceledWalkZip, cancelTok);
        CHECK(!walkCancelRes.ok);
        CHECK(walkCancelRes.canceled);
        CHECK(!File::exists(canceledWalkZip));

        // Expired CancelToken(0_ms) cancels archive extraction automatically
        const ArchiveResult expiredTokRes = Archive::fromFile(packedWalkZip).entryViews()
            .extractTo(tmpDir + "/expired_tok_out", CancelToken(std::chrono::milliseconds(0)));
        CHECK(!expiredTokRes.ok);
        CHECK(expiredTokRes.canceled);

        return 0;
    }
} // namespace

int main()
{
    const String tmpDir = Dir::tempPath() + "/kite_unified_archive_test";
    Dir::removeRecursively(tmpDir);
    CHECK(Dir::makePath(tmpDir));

    int rc = 0;
    if ((rc = testFormatDetectionAndLifecycle()) != 0)
    {
        Dir::removeRecursively(tmpDir);
        return rc;
    }
    if ((rc = testInMemoryZipTarAndTarGz()) != 0)
    {
        Dir::removeRecursively(tmpDir);
        return rc;
    }
    if ((rc = testDiskPackUnpackAndExtract(tmpDir)) != 0)
    {
        Dir::removeRecursively(tmpDir);
        return rc;
    }
    if ((rc = testSecurityTraversalAndLimits(tmpDir)) != 0)
    {
        Dir::removeRecursively(tmpDir);
        return rc;
    }
    if ((rc = testDeclarativePackAndUnpack(tmpDir)) != 0)
    {
        Dir::removeRecursively(tmpDir);
        return rc;
    }
    if ((rc = testLazyEntryViewsAndSelectiveExtraction(tmpDir)) != 0)
    {
        Dir::removeRecursively(tmpDir);
        return rc;
    }

    // Global static default unpacked size cap
    {
        const Kite::uint64 origArchive = Archive::defaultMaxUnpackedSize();
        Archive::setDefaultMaxUnpackedSize(8);
        const String tmpZip = tmpDir + "/kite_default_cap_test.zip";
        const String tmpOut = tmpDir + "/kite_default_cap_out";
        {
            Archive writer(tmpZip, Archive::OpenMode::Write, Archive::Format::Zip);
            CHECK(writer.addData("payload.txt", ByteArray("0123456789ABCDEF")));
            CHECK(writer.close());
        }
        const auto resTooBig = Kite::Unpack(tmpZip, Kite::Destination{tmpOut});
        CHECK(!resTooBig.ok);
        Archive::setDefaultMaxUnpackedSize(origArchive);
        const auto resOk = Kite::Unpack(tmpZip, Kite::Destination{tmpOut});
        CHECK(resOk.ok);
    }

    Dir::removeRecursively(tmpDir);
    return 0;
}
