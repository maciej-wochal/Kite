#include <Kite/Core.h>
#ifdef KITE_HAS_CRYPTO
#include <Kite/Crypto.h>
#include <QCryptographicHash>
#include <QMessageAuthenticationCode>
#endif
#ifdef KITE_HAS_QCA
#include <QtCrypto>
#endif
#include <QCoreApplication>
#include <QDir>
#include <QRandomGenerator>
#include <QStandardPaths>
#include <QUrl>

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            cCritical() << "QtParityTest failed at line" << __LINE__ << ":" << #condition;                             \
            return __LINE__;                                                                                           \
        }                                                                                                              \
    } while (false)

static int compareAllLocations(bool verbose)
{
    const struct Entry
    {
        QStandardPaths::StandardLocation qtLoc;
        Kite::StandardPaths::StandardLocation cuteLoc;
        const char* name;
    } items[] = {
        {QStandardPaths::DesktopLocation, Kite::StandardPaths::DesktopLocation, "DesktopLocation"},
        {QStandardPaths::DocumentsLocation, Kite::StandardPaths::DocumentsLocation, "DocumentsLocation"},
        {QStandardPaths::FontsLocation, Kite::StandardPaths::FontsLocation, "FontsLocation"},
        {QStandardPaths::ApplicationsLocation, Kite::StandardPaths::ApplicationsLocation, "ApplicationsLocation"},
        {QStandardPaths::MusicLocation, Kite::StandardPaths::MusicLocation, "MusicLocation"},
        {QStandardPaths::MoviesLocation, Kite::StandardPaths::MoviesLocation, "MoviesLocation"},
        {QStandardPaths::PicturesLocation, Kite::StandardPaths::PicturesLocation, "PicturesLocation"},
        {QStandardPaths::TempLocation, Kite::StandardPaths::TempLocation, "TempLocation"},
        {QStandardPaths::HomeLocation, Kite::StandardPaths::HomeLocation, "HomeLocation"},
        {QStandardPaths::AppLocalDataLocation, Kite::StandardPaths::AppLocalDataLocation, "AppLocalDataLocation"},
        {QStandardPaths::CacheLocation, Kite::StandardPaths::CacheLocation, "CacheLocation"},
        {QStandardPaths::GenericDataLocation, Kite::StandardPaths::GenericDataLocation, "GenericDataLocation"},
        {QStandardPaths::RuntimeLocation, Kite::StandardPaths::RuntimeLocation, "RuntimeLocation"},
        {QStandardPaths::ConfigLocation, Kite::StandardPaths::ConfigLocation, "ConfigLocation"},
        {QStandardPaths::DownloadLocation, Kite::StandardPaths::DownloadLocation, "DownloadLocation"},
        {QStandardPaths::GenericCacheLocation, Kite::StandardPaths::GenericCacheLocation, "GenericCacheLocation"},
        {QStandardPaths::GenericConfigLocation, Kite::StandardPaths::GenericConfigLocation, "GenericConfigLocation"},
        {QStandardPaths::AppDataLocation, Kite::StandardPaths::AppDataLocation, "AppDataLocation"},
        {QStandardPaths::AppConfigLocation, Kite::StandardPaths::AppConfigLocation, "AppConfigLocation"}
#if QT_VERSION >= QT_VERSION_CHECK(6, 4, 0)
        ,
        {QStandardPaths::PublicShareLocation, Kite::StandardPaths::PublicShareLocation, "PublicShareLocation"},
        {QStandardPaths::TemplatesLocation, Kite::StandardPaths::TemplatesLocation, "TemplatesLocation"},
        {QStandardPaths::StateLocation, Kite::StandardPaths::StateLocation, "StateLocation"}
#endif
    };

    int diffs = 0;
    for (const auto& item : items)
    {
        const String qtVal(QStandardPaths::writableLocation(item.qtLoc).toUtf8().constData());
        const String cuteVal = Kite::StandardPaths::writableLocation(item.cuteLoc);
        if (qtVal != cuteVal)
        {
            ++diffs;
            Kite::println("DIFF writableLocation [{}]: Qt='{}' vs Kite='{}'", item.name, qtVal, cuteVal);
        }
        else if (verbose)
        {
            Kite::println("OK   writableLocation [{}]: '{}'", item.name, cuteVal);
        }

        const QStringList qtList = QStandardPaths::standardLocations(item.qtLoc);
        StringList qtStd;
        for (const auto& s : qtList)
            qtStd.append(String(s.toUtf8().constData()));

        const StringList cuteStd = Kite::StandardPaths::standardLocations(item.cuteLoc);
        if (qtStd != cuteStd)
        {
            ++diffs;
            Kite::println(
                "DIFF standardLocations [{}]: Qt='{}' vs Kite='{}'", item.name, qtStd.join(", "), cuteStd.join(", ")
            );
        }
        else if (verbose)
        {
            Kite::println("OK   standardLocations [{}]: [{}]", item.name, cuteStd.join(", "));
        }
    }
    return diffs;
}

int main(int argc, char** argv)
{
    QCoreApplication qapp(argc, argv);
    QCoreApplication::setOrganizationName("KiteOrg");
    QCoreApplication::setApplicationName("KiteApp");

    Kite::CoreApplication capp(argc, argv);
    Kite::CoreApplication::setOrganizationName("KiteOrg");
    Kite::CoreApplication::setApplicationName("KiteApp");

    const StringList args = Kite::CoreApplication::arguments();
    const bool verbose = args.contains("--verbose") || args.contains("-v");

    if (verbose)
        Kite::println("=== Mode: Normal ===");
    const int normalDiffs = compareAllLocations(verbose);
    CHECK(normalDiffs == 0);

    if (verbose)
        Kite::println("=== Mode: TestMode ===");
    QStandardPaths::setTestModeEnabled(true);
    Kite::StandardPaths::setTestModeEnabled(true);
    const int testDiffs = compareAllLocations(verbose);
    QStandardPaths::setTestModeEnabled(false);
    Kite::StandardPaths::setTestModeEnabled(false);
    CHECK(testDiffs == 0);

    if (verbose)
        Kite::println("=== Mode: Empty Org/App ===");
    QCoreApplication::setOrganizationName("");
    QCoreApplication::setApplicationName("");
    Kite::CoreApplication::setOrganizationName("");
    Kite::CoreApplication::setApplicationName("");
    const int emptyOrgDiffs = compareAllLocations(verbose);
    CHECK(emptyOrgDiffs == 0);

    // Restore Org/App
    QCoreApplication::setOrganizationName("KiteOrg");
    QCoreApplication::setApplicationName("KiteApp");
    Kite::CoreApplication::setOrganizationName("KiteOrg");
    Kite::CoreApplication::setApplicationName("KiteApp");

    if (verbose)
        Kite::println("=== Mode: findExecutable & locate ===");
    const String qtSh(QStandardPaths::findExecutable("sh").toUtf8().constData());
    const String cuteSh = Kite::StandardPaths::findExecutable("sh");
    if (verbose)
        Kite::println("findExecutable('sh'): Qt='{}' vs Kite='{}'", qtSh, cuteSh);
    CHECK(qtSh == cuteSh);
    CHECK(
        String(QStandardPaths::findExecutable("non_existent_xyz_999").toUtf8().constData()) ==
        Kite::StandardPaths::findExecutable("non_existent_xyz_999")
    );

    if (verbose)
        Kite::println("=== Mode: Dir::cleanPath ===");
    const char* cleanCases[] = {
        "",
        ".",
        "..",
        "/",
        "//",
        "/a/b/c/",
        "/a//b/./c/../d/",
        "a/b/../c",
        "../../a/b"
#ifdef _WIN32
        ,
        "C:\\foo\\bar\\..\\baz\\"
#endif
    };
    int dirDiffs = 0;
    for (const char* raw : cleanCases)
    {
        const String qtClean(QDir::cleanPath(QString::fromUtf8(raw)).toUtf8().constData());
        const String cuteClean = Kite::Dir::cleanPath(raw);
        if (qtClean != cuteClean)
        {
            ++dirDiffs;
            Kite::println("DIFF Dir::cleanPath ['{}']: Qt='{}' vs Kite='{}'", raw, qtClean, cuteClean);
        }
        else if (verbose)
        {
            Kite::println("OK   Dir::cleanPath ['{}']: '{}'", raw, cuteClean);
        }
    }
    CHECK(dirDiffs == 0);

    if (verbose)
        Kite::println("=== Mode: FileInfo ===");
    const char* fileCases[] = {
        "/path/to/archive.tar.gz", "/path/to/.gitignore", "/path/to/Makefile", "/path/to/file.txt"};
    int fiDiffs = 0;
    for (const char* raw : fileCases)
    {
        const QFileInfo qfi(QString::fromUtf8(raw));
        const Kite::FileInfo cfi(raw);

        const String qfn(qfi.fileName().toUtf8().constData());
        const String qbn(qfi.baseName().toUtf8().constData());
        const String qcbn(qfi.completeBaseName().toUtf8().constData());
        const String qsuf(qfi.suffix().toUtf8().constData());
        const String qcsuf(qfi.completeSuffix().toUtf8().constData());

        if (qfn != cfi.fileName() || qbn != cfi.baseName() || qcbn != cfi.completeBaseName() || qsuf != cfi.suffix() ||
            qcsuf != cfi.completeSuffix())
        {
            ++fiDiffs;
            Kite::println(
                "DIFF FileInfo ['{}']: Qt=({},{},{},{},{}) vs Kite=({},{},{},{},{})",
                raw,
                qfn,
                qbn,
                qcbn,
                qsuf,
                qcsuf,
                cfi.fileName(),
                cfi.baseName(),
                cfi.completeBaseName(),
                cfi.suffix(),
                cfi.completeSuffix()
            );
        }
        else if (verbose)
        {
            Kite::println(
                "OK   FileInfo ['{}']: base='{}' completeBase='{}' suffix='{}' completeSuffix='{}'",
                raw,
                cfi.baseName(),
                cfi.completeBaseName(),
                cfi.suffix(),
                cfi.completeSuffix()
            );
        }
    }
    CHECK(fiDiffs == 0);

    if (verbose)
        Kite::println("=== Mode: Url ===");
    const char* urlCases[] = {"https://example.com", "http://localhost/path/to/resource"};
    int urlDiffs = 0;
    for (const char* raw : urlCases)
    {
        const QUrl qu(QString::fromUtf8(raw));
        const Kite::Url cu(raw);

        const String qs(qu.scheme().toUtf8().constData());
        const String qh(qu.host().toUtf8().constData());
        const String qp(qu.path().toUtf8().constData());
        const String qf(qu.fragment().toUtf8().constData());

        if (qs != cu.scheme() || qh != cu.host() || qu.port() != cu.port() || qp != cu.path() || qf != cu.fragment())
        {
            ++urlDiffs;
            Kite::println(
                "DIFF Url ['{}']: Qt=({},{},{},{},{}) vs Kite=({},{},{},{},{})",
                raw,
                qs,
                qh,
                qu.port(),
                qp,
                qf,
                cu.scheme(),
                cu.host(),
                cu.port(),
                cu.path(),
                cu.fragment()
            );
        }
        else if (verbose)
        {
            Kite::println(
                "OK   Url ['{}']: scheme='{}' host='{}' port={} path='{}' frag='{}'",
                raw,
                cu.scheme(),
                cu.host(),
                cu.port(),
                cu.path(),
                cu.fragment()
            );
        }
    }
    CHECK(urlDiffs == 0);

#ifdef KITE_HAS_CRYPTO
    if (verbose)
        Kite::println("=== Mode: Crypto (QCryptographicHash & QMessageAuthenticationCode) ===");
    const ByteArray sampleMsg("Zażółć gęślą jaźń — Kite vs Qt Crypto 12345!");
    const ByteArray sampleKey("super-secret-hmac-key-2026");

    const struct HashEntry
    {
        QCryptographicHash::Algorithm qtAlg;
        Kite::Hash::Algorithm cuteAlg;
        const char* name;
    } hashCases[] = {
        {QCryptographicHash::Md5, Kite::Hash::Md5, "Md5"},
        {QCryptographicHash::Sha1, Kite::Hash::Sha1, "Sha1"},
        {QCryptographicHash::Sha256, Kite::Hash::Sha256, "Sha256"},
        {QCryptographicHash::Sha512, Kite::Hash::Sha512, "Sha512"}};

    auto toQBytes = [](const ByteArray& b)
    {
        return QByteArray(reinterpret_cast<const char*>(b.constData()), static_cast<int>(b.size()));
    };

    int cryptoDiffs = 0;
    for (const auto& hc : hashCases)
    {
        const QByteArray qtHex = QCryptographicHash::hash(toQBytes(sampleMsg), hc.qtAlg).toHex();
        const String qtHexStr(qtHex.constData());
        const String cuteHexStr = Kite::Hash::hash(sampleMsg, hc.cuteAlg).toHex();

        if (qtHexStr != cuteHexStr)
        {
            ++cryptoDiffs;
            Kite::println("DIFF Hash [{}]: Qt='{}' vs Kite='{}'", hc.name, qtHexStr, cuteHexStr);
        }
        else if (verbose)
        {
            Kite::println("OK   Hash [{}]: '{}'", hc.name, cuteHexStr);
        }
    }

    const QByteArray qtHmacHex =
        QMessageAuthenticationCode::hash(toQBytes(sampleMsg), toQBytes(sampleKey), QCryptographicHash::Sha256).toHex();
    const String qtHmacStr(qtHmacHex.constData());
    const String cuteHmacStr = Kite::Hash::hmacSha256(sampleKey, sampleMsg).toHex();
    if (qtHmacStr != cuteHmacStr)
    {
        ++cryptoDiffs;
        Kite::println("DIFF HMAC-SHA256: Qt='{}' vs Kite='{}'", qtHmacStr, cuteHmacStr);
    }
    else if (verbose)
    {
        Kite::println("OK   HMAC-SHA256: '{}'", cuteHmacStr);
    }
    CHECK(cryptoDiffs == 0);
#endif

#ifdef KITE_HAS_QCA
    if (verbose)
        Kite::println("=== Mode: QCA (Qt Cryptographic Architecture) ===");
    QCA::Initializer qcaInit;
    int qcaDiffs = 0;

    const struct QcaHashEntry
    {
        const char* qcaName;
        Kite::Hash::Algorithm cuteAlg;
    } qcaCases[] = {
        {"md5", Kite::Hash::Md5},
        {"sha1", Kite::Hash::Sha1},
        {"sha256", Kite::Hash::Sha256},
        {"sha512", Kite::Hash::Sha512}};

    for (const auto& qc : qcaCases)
    {
        if (QCA::isSupported(qc.qcaName))
        {
            const QByteArray qcaHex = QCA::Hash(qc.qcaName).hash(toQBytes(sampleMsg)).toByteArray().toHex();
            const String qcaHexStr(qcaHex.constData());
            const String cuteHexStr = Kite::Hash::hash(sampleMsg, qc.cuteAlg).toHex();
            if (qcaHexStr != cuteHexStr)
            {
                ++qcaDiffs;
                Kite::println("DIFF QCA::Hash [{}]: QCA='{}' vs Kite='{}'", qc.qcaName, qcaHexStr, cuteHexStr);
            }
            else if (verbose)
            {
                Kite::println("OK   QCA::Hash [{}]: '{}'", qc.qcaName, cuteHexStr);
            }
        }
    }
    if (QCA::isSupported("hmac(sha256)"))
    {
        QCA::MessageAuthenticationCode qcaHmac("hmac(sha256)", QCA::SymmetricKey(toQBytes(sampleKey)));
        qcaHmac.update(toQBytes(sampleMsg));
        const String qcaHmacStr(qcaHmac.final().toByteArray().toHex().constData());
        const String cuteHmacStr = Kite::Hash::hmacSha256(sampleKey, sampleMsg).toHex();
        if (qcaHmacStr != cuteHmacStr)
        {
            ++qcaDiffs;
            Kite::println("DIFF QCA::HMAC-SHA256: QCA='{}' vs Kite='{}'", qcaHmacStr, cuteHmacStr);
        }
        else if (verbose)
        {
            Kite::println("OK   QCA::HMAC-SHA256: '{}'", cuteHmacStr);
        }
    }

    if (QCA::isSupported("rsa"))
    {
        const Kite::PrivateKey cutePriv = Kite::PrivateKey::generateRsa(2048);
        const Kite::PublicKey cutePub = cutePriv.toPublicKey();
        CHECK(cutePriv.isValid() && cutePub.isValid());

        const QString privPem = QString::fromUtf8(cutePriv.toPEM().c_str(), static_cast<int>(cutePriv.toPEM().size()));
        const QString pubPem = QString::fromUtf8(cutePub.toPEM().c_str(), static_cast<int>(cutePub.toPEM().size()));

        QCA::ConvertResult qcaConv = QCA::ConvertGood;
        QCA::PrivateKey qcaPriv = QCA::PrivateKey::fromPEM(privPem, QCA::SecureArray(), &qcaConv);
        CHECK(qcaConv == QCA::ConvertGood && !qcaPriv.isNull());

        QCA::PublicKey qcaPub = QCA::PublicKey::fromPEM(pubPem, &qcaConv);
        CHECK(qcaConv == QCA::ConvertGood && !qcaPub.isNull());

        // 1. Szyfrowanie QCA::PublicKey -> deszyfrowanie Kite::PrivateKey
        const QCA::SecureArray qcaCipher = qcaPub.encrypt(QCA::SecureArray(toQBytes(sampleMsg)), QCA::EME_PKCS1_OAEP);
        const ByteArray cuteDecrypted = cutePriv.decrypt(
            ByteArray(qcaCipher.constData(), static_cast<std::size_t>(qcaCipher.size())),
            Kite::EncryptionAlgorithm::EME_PKCS1_OAEP
        );
        if (cuteDecrypted != sampleMsg)
        {
            ++qcaDiffs;
            Kite::println("DIFF QCA->Kite RSA-OAEP decrypt failed");
        }
        else if (verbose)
        {
            Kite::println("OK   QCA::PublicKey::encrypt -> Kite::PrivateKey::decrypt (RSA-OAEP)");
        }

        // 2. Szyfrowanie Kite::PublicKey -> deszyfrowanie QCA::PrivateKey
        const ByteArray cuteCipher = cutePub.encrypt(sampleMsg, Kite::EncryptionAlgorithm::EME_PKCS1_OAEP);
        QCA::SecureArray qcaDecrypted;
        const bool qcaDecOk = qcaPriv.decrypt(
            QCA::SecureArray(toQBytes(cuteCipher)), &qcaDecrypted, QCA::EME_PKCS1_OAEP
        );
        const ByteArray qcaDecBytes(qcaDecrypted.constData(), static_cast<std::size_t>(qcaDecrypted.size()));
        if (!qcaDecOk || qcaDecBytes != sampleMsg)
        {
            ++qcaDiffs;
            Kite::println("DIFF Kite->QCA RSA-OAEP decrypt failed");
        }
        else if (verbose)
        {
            Kite::println("OK   Kite::PublicKey::encrypt -> QCA::PrivateKey::decrypt (RSA-OAEP)");
        }

        // 3. Podpis Kite::PrivateKey -> weryfikacja QCA::PublicKey
        const ByteArray cuteSig = cutePriv.signMessage(sampleMsg, Kite::SignatureAlgorithm::EMSA3_SHA256);
        if (!qcaPub.verifyMessage(toQBytes(sampleMsg), toQBytes(cuteSig), QCA::EMSA3_SHA256))
        {
            ++qcaDiffs;
            Kite::println("DIFF Kite->QCA RSA-SHA256 signature verify failed");
        }
        else if (verbose)
        {
            Kite::println("OK   Kite::PrivateKey::signMessage -> QCA::PublicKey::verifyMessage (EMSA3_SHA256)");
        }

        // 4. Podpis QCA::PrivateKey -> weryfikacja Kite::PublicKey
        const QByteArray qcaSig = qcaPriv.signMessage(toQBytes(sampleMsg), QCA::EMSA3_SHA256);
        const ByteArray qcaSigBytes(qcaSig.constData(), static_cast<std::size_t>(qcaSig.size()));
        if (!cutePub.verifyMessage(sampleMsg, qcaSigBytes, Kite::SignatureAlgorithm::EMSA3_SHA256))
        {
            ++qcaDiffs;
            Kite::println("DIFF QCA->Kite RSA-SHA256 signature verify failed");
        }
        else if (verbose)
        {
            Kite::println("OK   QCA::PrivateKey::signMessage -> Kite::PublicKey::verifyMessage (EMSA3_SHA256)");
        }
    }
    CHECK(qcaDiffs == 0);
#endif

    if (verbose)
        Kite::println("=== Mode: QRandomGenerator vs Kite::QtRandomGenerator & RandomGenerator::xorWith ===");
    int rngDiffs = 0;

    // 1. 1:1 comparison of QRandomGenerator vs Kite::QtRandomGenerator for a single seed (42u)
    {
        QRandomGenerator qRng(42u);
        Kite::QtRandomGenerator cRng(42u);
        for (int i = 0; i < 1000; ++i)
        {
            const uint32 q32 = qRng.generate();
            const uint32 c32 = cRng.generate();
            if (q32 != c32)
            {
                ++rngDiffs;
                Kite::println("DIFF QRandomGenerator(42).generate() [{}]: Qt={} vs Kite={}", i, q32, c32);
                break;
            }
        }
        for (int i = 0; i < 200; ++i)
        {
            if (qRng.generate64() != cRng.generate64() || qRng.bounded(1000u) != cRng.bounded(1000u) ||
                qRng.bounded(-50, 50) != cRng.bounded(-50, 50))
            {
                ++rngDiffs;
                Kite::println("DIFF QRandomGenerator(42) bounded/64 at step {}", i);
                break;
            }
        }
        qRng.discard(77);
        cRng.discard(77);
        if (qRng.generate() != cRng.generate())
        {
            ++rngDiffs;
            Kite::println("DIFF QRandomGenerator(42) after discard(77)");
        }
        else if (verbose)
        {
            Kite::println(
                "OK   QRandomGenerator(42u) vs Kite::QtRandomGenerator(42u): 1278 calls + discard(77) identical"
            );
        }
    }

    // 2. 1:1 comparison for the same 256-bit key (8 x uint32) + fillRange
    const uint32 keyWords[8] = {
        0x01234567u, 0x89ABCDEFu, 0xFEDCBA98u, 0x76543210u, 0x11223344u, 0x55667788u, 0x99AABBCCu, 0xDDEEFF00u};
    {
        QRandomGenerator qKeyRng(keyWords, 8);
        Kite::QtRandomGenerator cKeyRng(keyWords, 8);

        Array<uint32, 64> qWords{};
        Array<uint32, 64> cWords{};
        qKeyRng.fillRange(qWords.data(), static_cast<qsizetype>(qWords.size()));
        cKeyRng.fillRange(cWords.data(), static_cast<sizetype>(cWords.size()));
        if (qWords != cWords)
        {
            ++rngDiffs;
            Kite::println("DIFF QRandomGenerator(keyWords, 8).fillRange vs Kite::QtRandomGenerator");
        }
        else if (verbose)
        {
            Kite::println(
                "OK   QRandomGenerator(keyWords[8]) vs Kite::QtRandomGenerator(keyWords[8]): fillRange(64) identical"
            );
        }
    }

    // 3. Cross-XOR for the same key (4 MB payload):
    //    step A: encryption (XOR) in Qt (QRandomGenerator)
    //    step B: decryption (XOR) in Kite (Kite::QtRandomGenerator) -> must recover original
    //    step C: hardware-accelerated Kite::RandomGenerator::xorWith (AES-256-CTR) for the same key
    {
        constexpr std::size_t benchSize = 4u * 1024u * 1024u;
        ByteArray original(benchSize, static_cast<uint8>(0x5A));
        for (std::size_t i = 0; i < benchSize; i += 257)
            original[i] = static_cast<uint8>(i & 0xFFu);

        // Step A: XOR on Qt side (QRandomGenerator)
        ByteArray sharedBuf = original;
        ElapsedTimer timerQt;
        timerQt.start();
        {
            QRandomGenerator qStream(keyWords, 8);
            auto* words = reinterpret_cast<uint32*>(sharedBuf.data());
            const std::size_t wordCount = benchSize / sizeof(uint32);
            for (std::size_t i = 0; i < wordCount; ++i)
                words[i] ^= qStream.generate();
        }
        const int64 nsQt = timerQt.nsecsElapsed();
        CHECK(sharedBuf != original);

        // Step B: XOR on Kite side (Kite::QtRandomGenerator) on the same buffer -> decryption
        ElapsedTimer timerKiteMt;
        timerKiteMt.start();
        {
            Kite::QtRandomGenerator cStream(keyWords, 8);
            auto* words = reinterpret_cast<uint32*>(sharedBuf.data());
            const std::size_t wordCount = benchSize / sizeof(uint32);
            for (std::size_t i = 0; i < wordCount; ++i)
                words[i] ^= cStream.generate();
        }
        const int64 nsKiteMt = timerKiteMt.nsecsElapsed();
        if (sharedBuf != original)
        {
            ++rngDiffs;
            Kite::println("DIFF Cross-XOR Qt(QRandomGenerator) -> Kite(QtRandomGenerator) mismatch");
        }

        // Step C: Hardware-accelerated Kite::RandomGenerator::xorWith (AES-256-CTR with AES-NI) for the same key
        ByteArray bufAes = original;
        ElapsedTimer timerKiteAes;
        timerKiteAes.start();
        {
            Kite::RandomGenerator cAesStream(keyWords, 8);
            cAesStream.xorWith(bufAes);
        }
        const int64 nsKiteAes = timerKiteAes.nsecsElapsed();
        CHECK(bufAes != original);
        Kite::RandomGenerator(keyWords, 8).xorWith(bufAes);
        CHECK(bufAes == original);

        if (verbose)
        {
            const double mb = static_cast<double>(benchSize) / (1024.0 * 1024.0);
            const double mbpsQt = nsQt > 0 ? (mb / (static_cast<double>(nsQt) / 1e9)) : 0.0;
            const double mbpsKiteMt = nsKiteMt > 0 ? (mb / (static_cast<double>(nsKiteMt) / 1e9)) : 0.0;
            const double mbpsKiteAes = nsKiteAes > 0 ? (mb / (static_cast<double>(nsKiteAes) / 1e9)) : 0.0;
            Kite::println(
                "OK   Cross-XOR (encrypt in Qt QRandomGenerator -> decrypt in Kite::QtRandomGenerator): 4 MB identical"
            );
            Kite::println("BENCH 4 MB XOR with same 256-bit key:");
            Kite::println(
                "  1. QRandomGenerator (Qt MT19937)            : {:.2f} ms ({:.1f} MB/s)",
                static_cast<double>(nsQt) / 1e6,
                mbpsQt
            );
            Kite::println(
                "  2. Kite::QtRandomGenerator (Kite MT19937)   : {:.2f} ms ({:.1f} MB/s)",
                static_cast<double>(nsKiteMt) / 1e6,
                mbpsKiteMt
            );
            Kite::println(
                "  3. Kite::RandomGenerator::xorWith (AES-256) : {:.2f} ms ({:.1f} MB/s)",
                static_cast<double>(nsKiteAes) / 1e6,
                mbpsKiteAes
            );
        }
    }
    CHECK(rngDiffs == 0);

    extern int runQtParityCoreTypesTests(bool verbose);
    return runQtParityCoreTypesTests(verbose);
}

