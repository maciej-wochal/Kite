#include <Kite/Core.h>
#include <Kite/Json.h>
#include <Kite/Xml.h>
#ifdef KITE_HAS_CRYPTO
#include <Kite/Crypto.h>
#include <QCryptographicHash>
#include <QMessageAuthenticationCode>
#endif
#ifdef KITE_HAS_QCA
#include <QtCrypto>
#endif
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QLocale>
#include <QTimeZone>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimeZone>
#include <QUrl>
#include <QUuid>
#include <QXmlStreamReader>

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

    if (verbose)
        Kite::println("=== Mode: DateTime vs QDateTime ===");
    int dtDiffs = 0;
    {
        const QDateTime qDt(QDate(2024, 2, 29), QTime(14, 35, 50), Qt::UTC);
        const Kite::DateTime cDt = Kite::DateTime::fromUtcComponents(2024, 2, 29, 14, 35, 50);

        if (!qDt.isValid() || !cDt.isValid() || qDt.toSecsSinceEpoch() != cDt.toUnixTimestamp() ||
            qDt.date().dayOfWeek() != cDt.dayOfWeek() || qDt.date().dayOfYear() != cDt.dayOfYear())
        {
            ++dtDiffs;
            Kite::println(
                "DIFF DateTime(2024-02-29): Qt epoch={} vs Kite epoch={}", qDt.toSecsSinceEpoch(), cDt.toUnixTimestamp()
            );
        }
        else if (verbose)
        {
            Kite::println(
                "OK   DateTime(2024-02-29T14:35:50Z): epoch={} dow={} doy={}",
                cDt.toUnixTimestamp(),
                cDt.dayOfWeek(),
                cDt.dayOfYear()
            );
        }

        const QDateTime qPlus = qDt.addDays(10).addSecs(3665);
        const Kite::DateTime cPlus = cDt.addDays(10).addSecs(3665);
        if (qPlus.toSecsSinceEpoch() != cPlus.toUnixTimestamp())
        {
            ++dtDiffs;
            Kite::println(
                "DIFF DateTime::addDays/addSecs: Qt={} vs Kite={}", qPlus.toSecsSinceEpoch(), cPlus.toUnixTimestamp()
            );
        }
        else if (verbose)
        {
            Kite::println("OK   DateTime::addDays(10).addSecs(3665): epoch={}", cPlus.toUnixTimestamp());
        }

        // Non-leap 2025-02-29 must be invalid in both
        const QDateTime qInvalid(QDate(2025, 2, 29), QTime(12, 0, 0), Qt::UTC);
        const Kite::DateTime cInvalid = Kite::DateTime::fromUtcComponents(2025, 2, 29, 12, 0, 0);
        if (qInvalid.isValid() != cInvalid.isValid())
        {
            ++dtDiffs;
            Kite::println(
                "DIFF DateTime(2025-02-29 invalid): Qt={} vs Kite={}", qInvalid.isValid(), cInvalid.isValid()
            );
        }
        else if (verbose)
        {
            Kite::println("OK   DateTime(2025-02-29 invalid): both invalid");
        }

        // ISO, ISO+ms, RFC2822 formats and Qt patterns
        const QDateTime qMs(QDate(2024, 2, 29), QTime(14, 35, 50, 123), Qt::UTC);
        const Kite::DateTime cMs = Kite::DateTime::fromUtcComponents(2024, 2, 29, 14, 35, 50, 123);

        const String qIso(qMs.toString(Qt::ISODate).toUtf8().constData());
        const String cIso = cMs.toString(Kite::DateTime::ISODate);
        const String qIsoMs(qMs.toString(Qt::ISODateWithMs).toUtf8().constData());
        const String cIsoMs = cMs.toString(Kite::DateTime::ISODateWithMs);
        const String qRfc(qMs.toString(Qt::RFC2822Date).toUtf8().constData());
        const String cRfc = cMs.toString(Kite::DateTime::RFC2822Date);

        if (qIso != cIso || qIsoMs != cIsoMs || qRfc != cRfc || cMs.msec() != 123)
        {
            ++dtDiffs;
            Kite::println(
                "DIFF DateTime ISO/RFC2822: Qt=({},{},{}) vs Kite=({},{},{})", qIso, qIsoMs, qRfc, cIso, cIsoMs, cRfc
            );
        }
        else if (verbose)
        {
            Kite::println("OK   DateTime formats: ISO='{}' ISO+ms='{}' RFC2822='{}'", cIso, cIsoMs, cRfc);
        }

        // Qt patterns (yyyy-MM-dd HH:mm:ss.zzz, dd.MM.yyyy, h:m:s AP, single quotes)
        const char* qtPatterns[] = {"yyyy-MM-dd HH:mm:ss.zzz", "dd.MM.yyyy", "h:m:s AP", "yyyy-MM-dd'T'HH:mm:ss'Z'"};
        for (const char* pat : qtPatterns)
        {
            const String qFmt(qMs.toString(QString::fromUtf8(pat)).toUtf8().constData());
            const String cFmt = cMs.toString(pat);
            if (qFmt != cFmt)
            {
                ++dtDiffs;
                Kite::println("DIFF DateTime pattern ['{}']: Qt='{}' vs Kite='{}'", pat, qFmt, cFmt);
            }
            else if (verbose)
            {
                Kite::println("OK   DateTime pattern ['{}']: '{}'", pat, cFmt);
            }
        }

        // ISO 8601 parsing with timezone offsets (+02:00, Z)
        const QDateTime qParsedOff = QDateTime::fromString(
            QStringLiteral("2024-02-29T16:35:50.123+02:00"), Qt::ISODateWithMs
        );
        const Kite::DateTime cParsedOff = Kite::DateTime::fromIsoString("2024-02-29T16:35:50.123+02:00");
        if (!qParsedOff.isValid() || !cParsedOff.isValid() ||
            qParsedOff.toMSecsSinceEpoch() != cParsedOff.toMSecsSinceEpoch() ||
            qParsedOff.offsetFromUtc() != cParsedOff.offsetFromUtc() ||
            String(qParsedOff.toString(Qt::ISODateWithMs).toUtf8().constData()) !=
                cParsedOff.toString(Kite::DateTime::ISODateWithMs))
        {
            ++dtDiffs;
            Kite::println(
                "DIFF DateTime ISO offset parse: Qt ms={} off={} str='{}' vs Kite ms={} off={} str='{}'",
                qParsedOff.toMSecsSinceEpoch(),
                qParsedOff.offsetFromUtc(),
                String(qParsedOff.toString(Qt::ISODateWithMs).toUtf8().constData()),
                cParsedOff.toMSecsSinceEpoch(),
                cParsedOff.offsetFromUtc(),
                cParsedOff.toString(Kite::DateTime::ISODateWithMs)
            );
        }
        else if (verbose)
        {
            Kite::println(
                "OK   DateTime ISO offset parse: '{}' (ms={}, offset={}s)",
                cParsedOff.toString(Kite::DateTime::ISODateWithMs),
                cParsedOff.toMSecsSinceEpoch(),
                cParsedOff.offsetFromUtc()
            );
        }

        // Current local and UTC time: QDateTime::currentDateTime() & currentDateTimeUtc()
        const QDateTime qNow = QDateTime::currentDateTime();
        const Kite::DateTime cNow = Kite::DateTime::currentDateTime();
        const QDateTime qNowUtc = QDateTime::currentDateTimeUtc();
        const Kite::DateTime cNowUtc = Kite::DateTime::currentDateTimeUtc();

        const int64 diffNowMs = std::abs(qNow.toMSecsSinceEpoch() - cNow.toMSecsSinceEpoch());
        const int64 diffUtcMs = std::abs(qNowUtc.toMSecsSinceEpoch() - cNowUtc.toMSecsSinceEpoch());

        // Compare formatting for the exact same local timestamp (avoids second-boundary race)
        const int64 snapMs = qNow.toMSecsSinceEpoch();
        const QDateTime qSnapLocal = QDateTime::fromMSecsSinceEpoch(snapMs, Qt::LocalTime);
        const Kite::DateTime cSnapLocal = Kite::DateTime::fromMSecsSinceEpoch(snapMs, Kite::DateTime::LocalTime);

        const String qLocalIso(qSnapLocal.toString(Qt::ISODate).toUtf8().constData());
        const String cLocalIso = cSnapLocal.toString(Kite::DateTime::ISODate);
        const String qLocalRfc(qSnapLocal.toString(Qt::RFC2822Date).toUtf8().constData());
        const String cLocalRfc = cSnapLocal.toString(Kite::DateTime::RFC2822Date);
        const String qLocalText(
            QLocale::c().toString(qSnapLocal, QStringLiteral("ddd MMM d HH:mm:ss yyyy")).toUtf8().constData()
        );
        const String cLocalText = cSnapLocal.toString(Kite::DateTime::TextDate);

        if (!cNow.isValid() || !cNowUtc.isValid() || diffNowMs > 100 || diffUtcMs > 100 ||
            qNow.offsetFromUtc() != cNow.offsetFromUtc() || qLocalIso != cLocalIso || qLocalRfc != cLocalRfc ||
            qLocalText != cLocalText)
        {
            ++dtDiffs;
            Kite::println(
                "DIFF currentDateTime(): diffMs={} offsetQt={} vs Kite={}, ISO='{}' vs '{}', RFC='{}' vs '{}', "
                "Text='{}' vs '{}'",
                diffNowMs,
                qNow.offsetFromUtc(),
                cNow.offsetFromUtc(),
                qLocalIso,
                cLocalIso,
                qLocalRfc,
                cLocalRfc,
                qLocalText,
                cLocalText
            );
        }
        else if (verbose)
        {
            Kite::println(
                "OK   currentDateTime(): localISO='{}' RFC2822='{}' TextDate='{}' (offset={}s, delta={}ms)",
                cLocalIso,
                cLocalRfc,
                cLocalText,
                cNow.offsetFromUtc(),
                diffNowMs
            );
        }

        // Przeliczanie stref czasowych: tekst (+02:00) -> UTC -> offset (-05:00) -> LocalTime -> timestamp -> tekst ->
        // timestamp
        {
            const QDateTime qSrc = QDateTime::fromString(
                QStringLiteral("2024-07-15T18:30:45.250+02:00"), Qt::ISODateWithMs
            );
            const Kite::DateTime cSrc = Kite::DateTime::fromIsoString("2024-07-15T18:30:45.250+02:00");

            const QDateTime qUtc = qSrc.toUTC();
            const Kite::DateTime cUtc = cSrc.toUTC();

            const QDateTime qNy = qSrc.toOffsetFromUtc(-5 * 3600);
            const Kite::DateTime cNy = cSrc.toOffsetFromUtc(-5 * 3600);

            const QDateTime qLoc = qSrc.toLocalTime();
            const Kite::DateTime cLoc = cSrc.toLocalTime();

            const String qUtcStr(qUtc.toString(Qt::ISODateWithMs).toUtf8().constData());
            const String cUtcStr = cUtc.toString(Kite::DateTime::ISODateWithMs);
            const String qNyStr(qNy.toString(Qt::ISODateWithMs).toUtf8().constData());
            const String cNyStr = cNy.toString(Kite::DateTime::ISODateWithMs);
            const String qLocStr(qLoc.toString(Qt::ISODateWithMs).toUtf8().constData());
            const String cLocStr = cLoc.toString(Kite::DateTime::ISODateWithMs);

            // Round-trip: timestamp -> UTC+3 -> tekst ISO -> ponowne parsowanie -> timestamp
            const int64 baseEpoch = 1721061045; // 2024-07-15T16:30:45Z
            const QDateTime qFromTs = QDateTime::fromSecsSinceEpoch(baseEpoch, Qt::OffsetFromUTC, 3 * 3600);
            const Kite::DateTime cFromTs = Kite::DateTime::fromSecsSinceEpoch(
                baseEpoch, Kite::DateTime::OffsetFromUTC, 3 * 3600
            );
            const String qTsIso(qFromTs.toString(Qt::ISODate).toUtf8().constData());
            const String cTsIso = cFromTs.toString(Kite::DateTime::ISODate);
            const Kite::DateTime cRoundTrip = Kite::DateTime::fromIsoString(cTsIso);

            if (qUtcStr != cUtcStr || qNyStr != cNyStr || qLocStr != cLocStr || qTsIso != cTsIso ||
                cRoundTrip.toUnixTimestamp() != baseEpoch || cRoundTrip.offsetFromUtc() != 3 * 3600 ||
                qLoc.time().hour() != cLoc.hour() || qNy.time().hour() != cNy.hour())
            {
                ++dtDiffs;
                Kite::println(
                    "DIFF Timezone conversion: UTC=('{}' vs '{}') NY=('{}' vs '{}') LOC=('{}' vs '{}') TS=('{}' vs "
                    "'{}')",
                    qUtcStr,
                    cUtcStr,
                    qNyStr,
                    cNyStr,
                    qLocStr,
                    cLocStr,
                    qTsIso,
                    cTsIso
                );
            }
            else if (verbose)
            {
                Kite::println(
                    "OK   Timezone conversions (+02:00 -> UTC '{}' -> -05:00 '{}' -> Local '{}' -> TS round-trip '{}')",
                    cUtcStr,
                    cNyStr,
                    cLocStr,
                    cTsIso
                );
            }
        }

        // Exact user scenario: fromString("yyyy-MM-dd_hh-mm-ss-zzz" and "yyyy-MM-ddTHH:mm:ss.zzzZ") +
        // setTimeSpec(UTC) + toLocalTime() + msecsTo()
        {
            const StringList cParts = String("2024-07-15_18-30-00-250").split('_');
            const QStringList qParts = QStringLiteral("2024-07-15_18-30-00-250").split('_');

            QDateTime qFstart = QDateTime::fromString(
                qParts[0] + "_" + qParts[1], QStringLiteral("yyyy-MM-dd_hh-mm-ss-zzz")
            );
            qFstart.setTimeSpec(Qt::UTC);

            Kite::DateTime cFstart = Kite::DateTime::fromString(cParts[0] + "_" + cParts[1], "yyyy-MM-dd_hh-mm-ss-zzz");
            cFstart.setTimeSpec(Kite::DateTime::UTC);

            const char* startStr = "2024-07-15T18:32:15.750Z";
            const char* endStr = "2024-07-15T19:00:00.000Z";

            QDateTime qStart = QDateTime::fromString(
                QString::fromUtf8(startStr), QStringLiteral("yyyy-MM-ddTHH:mm:ss.zzzZ")
            );
            qStart.setTimeSpec(Qt::UTC);
            const auto qLocalStart = qStart.toLocalTime();

            QDateTime qEnd = QDateTime::fromString(
                QString::fromUtf8(endStr), QStringLiteral("yyyy-MM-ddTHH:mm:ss.zzzZ")
            );
            qEnd.setTimeSpec(Qt::UTC);
            qEnd = qEnd.toLocalTime();

            Kite::DateTime cStart = Kite::DateTime::fromString(startStr, "yyyy-MM-ddTHH:mm:ss.zzzZ");
            cStart.setTimeSpec(Kite::DateTime::UTC);
            const auto cLocalStart = cStart.toLocalTime();

            Kite::DateTime cEnd = Kite::DateTime::fromString(endStr, "yyyy-MM-ddTHH:mm:ss.zzzZ");
            cEnd.setTimeSpec(Kite::DateTime::UTC);
            cEnd = cEnd.toLocalTime();

            const int64 qDeltaMs = qFstart.msecsTo(qStart);
            const int64 cDeltaMs = cFstart.msecsTo(cStart);

            if (!qFstart.isValid() || !cFstart.isValid() || !qStart.isValid() || !cStart.isValid() ||
                qFstart.toMSecsSinceEpoch() != cFstart.toMSecsSinceEpoch() ||
                qStart.toMSecsSinceEpoch() != cStart.toMSecsSinceEpoch() || qDeltaMs != cDeltaMs ||
                String(qLocalStart.toString(Qt::ISODateWithMs).toUtf8().constData()) !=
                    cLocalStart.toString(Kite::DateTime::ISODateWithMs) ||
                String(qEnd.toString(Qt::ISODateWithMs).toUtf8().constData()) !=
                    cEnd.toString(Kite::DateTime::ISODateWithMs))
            {
                ++dtDiffs;
                Kite::println(
                    "DIFF setTimeSpec(UTC) + toLocalTime(): qDelta={} vs cDelta={}, qLoc='{}' vs cLoc='{}'",
                    qDeltaMs,
                    cDeltaMs,
                    String(qLocalStart.toString(Qt::ISODateWithMs).toUtf8().constData()),
                    cLocalStart.toString(Kite::DateTime::ISODateWithMs)
                );
            }
            else if (verbose)
            {
                Kite::println(
                    "OK   setTimeSpec(UTC) + toLocalTime() + msecsTo(): delta={}ms localStart='{}' localEnd='{}'",
                    cDeltaMs,
                    cLocalStart.toString(Kite::DateTime::ISODateWithMs),
                    cEnd.toString(Kite::DateTime::ISODateWithMs)
                );
            }
        }

        // QDateTime::fromString("2026-01-01T12:34:56.789", Qt::ISODateWithMs)
        {
            const QDateTime qDtMs = QDateTime::fromString(QStringLiteral("2026-01-01T12:34:56.789"), Qt::ISODateWithMs);
            const Kite::DateTime cDtMs = Kite::DateTime::fromString(
                "2026-01-01T12:34:56.789", Kite::DateTime::ISODateWithMs
            );
            if (!qDtMs.isValid() || !cDtMs.isValid() || qDtMs.toMSecsSinceEpoch() != cDtMs.toMSecsSinceEpoch() ||
                qDtMs.time().msec() != cDtMs.msec() ||
                String(qDtMs.toString(Qt::ISODateWithMs).toUtf8().constData()) !=
                    cDtMs.toString(Kite::DateTime::ISODateWithMs))
            {
                ++dtDiffs;
                Kite::println(
                    "DIFF fromString('2026-01-01T12:34:56.789', ISODateWithMs): Qt='{}' vs Kite='{}'",
                    String(qDtMs.toString(Qt::ISODateWithMs).toUtf8().constData()),
                    cDtMs.toString(Kite::DateTime::ISODateWithMs)
                );
            }
            else if (verbose)
            {
                Kite::println(
                    "OK   fromString('2026-01-01T12:34:56.789', ISODateWithMs): '{}' (ms={})",
                    cDtMs.toString(Kite::DateTime::ISODateWithMs),
                    cDtMs.msec()
                );
            }
        }

        // Kite::Date vs QDate and Kite::Time vs QTime + composing DateTime(Date, Time)
        {
            const QDate qD1(2024, 1, 31);
            const Kite::Date cD1(2024, 1, 31);
            const QDate qD2(2025, 1, 31);
            const Kite::Date cD2(2025, 1, 31);

            const QDate qLeapNext = qD1.addMonths(1);
            const Kite::Date cLeapNext = cD1.addMonths(1);
            const QDate qNonLeapNext = qD2.addMonths(1);
            const Kite::Date cNonLeapNext = cD2.addMonths(1);
            const QDate qYearLater = qLeapNext.addYears(1);
            const Kite::Date cYearLater = cLeapNext.addYears(1);

            if (qLeapNext.day() != cLeapNext.day() || qNonLeapNext.day() != cNonLeapNext.day() ||
                qYearLater.day() != cYearLater.day() || qLeapNext.toJulianDay() != cLeapNext.toJulianDay() ||
                qD1.daysTo(qD2) != cD1.daysTo(cD2) ||
                String(qLeapNext.toString(QStringLiteral("dd.MM.yyyy")).toUtf8().constData()) !=
                    cLeapNext.toString("dd.MM.yyyy"))
            {
                ++dtDiffs;
                Kite::println("DIFF Date vs QDate");
            }
            else if (verbose)
            {
                Kite::println(
                    "OK   Date vs QDate: 2024-01-31+1m='{}' 2025-01-31+1m='{}' jd={} daysTo={}",
                    cLeapNext.toString(),
                    cNonLeapNext.toString(),
                    cLeapNext.toJulianDay(),
                    cD1.daysTo(cD2)
                );
            }

            const QTime qT1(23, 50, 0, 500);
            const Kite::Time cT1(23, 50, 0, 500);
            const QTime qTWrap = qT1.addSecs(900);
            const Kite::Time cTWrap = cT1.addSecs(900);
            const QTime qTBack = QTime(0, 5, 0, 0).addSecs(-600);
            const Kite::Time cTBack = Kite::Time(0, 5, 0, 0).addSecs(-600);

            const QTime qTParsed = QTime::fromString(QStringLiteral("12:34:56.789"), Qt::ISODateWithMs);
            const Kite::Time cTParsed = Kite::Time::fromString("12:34:56.789", Kite::Time::ISODateWithMs);

            if (qTWrap.hour() != cTWrap.hour() || qTWrap.minute() != cTWrap.minute() ||
                qTWrap.msec() != cTWrap.msec() || qTBack.hour() != cTBack.hour() ||
                qTBack.minute() != cTBack.minute() ||
                qTParsed.msecsSinceStartOfDay() != cTParsed.msecsSinceStartOfDay() ||
                String(qTParsed.toString(Qt::ISODateWithMs).toUtf8().constData()) !=
                    cTParsed.toString(Kite::Time::ISODateWithMs))
            {
                ++dtDiffs;
                Kite::println("DIFF Time vs QTime");
            }
            else if (verbose)
            {
                Kite::println(
                    "OK   Time vs QTime: wrap='{}' back='{}' parsed='{}'",
                    cTWrap.toString(Kite::Time::ISODateWithMs),
                    cTBack.toString(),
                    cTParsed.toString(Kite::Time::ISODateWithMs)
                );
            }

            // Composing DateTime(Date, Time) + toOffsetFromUtc(offsetFromUtc()).toString(ISODate)
            const QDateTime qCombined(QDate(2026, 1, 1), QTime(12, 34, 56, 789));
            const Kite::DateTime cCombined(Kite::Date(2026, 1, 1), Kite::Time(12, 34, 56, 789));
            const QDateTime qWithOff = qCombined.toOffsetFromUtc(qCombined.offsetFromUtc());
            const Kite::DateTime cWithOff = cCombined.toOffsetFromUtc(cCombined.offsetFromUtc());

            if (qCombined.toMSecsSinceEpoch() != cCombined.toMSecsSinceEpoch() ||
                cCombined.date() != Kite::Date(2026, 1, 1) || cCombined.time() != Kite::Time(12, 34, 56, 789) ||
                String(qWithOff.toString(Qt::ISODate).toUtf8().constData()) !=
                    cWithOff.toString(Kite::DateTime::ISODate))
            {
                ++dtDiffs;
                Kite::println("DIFF DateTime(Date, Time) / toOffsetFromUtc(offsetFromUtc())");
            }
            else if (verbose)
            {
                Kite::println(
                    "OK   DateTime(Date, Time) + toOffsetFromUtc: '{}'", cWithOff.toString(Kite::DateTime::ISODate)
                );
            }

            // fromMSecsSinceEpoch, fromSecsSinceEpoch, fromTime_t / toTime_t
            const int64 epochMs = 1767267296789LL; // 2026-01-01T11:34:56.789Z
            const uint epochSec = 1767267296u;

            const QDateTime qFromMs = QDateTime::fromMSecsSinceEpoch(epochMs, Qt::UTC);
            const Kite::DateTime cFromMs = Kite::DateTime::fromMSecsSinceEpoch(epochMs, Kite::DateTime::UTC);

            const QDateTime qFromSec = QDateTime::fromSecsSinceEpoch(epochSec, Qt::LocalTime);
            const Kite::DateTime cFromSec = Kite::DateTime::fromSecsSinceEpoch(epochSec, Kite::DateTime::LocalTime);

            const QDateTime qFromTt = QDateTime::fromTime_t(epochSec, Qt::OffsetFromUTC, 7200);
            const Kite::DateTime cFromTt = Kite::DateTime::fromTime_t(epochSec, Kite::DateTime::OffsetFromUTC, 7200);

            if (String(qFromMs.toString(Qt::ISODateWithMs).toUtf8().constData()) !=
                    cFromMs.toString(Kite::DateTime::ISODateWithMs) ||
                String(qFromSec.toString(Qt::ISODate).toUtf8().constData()) !=
                    cFromSec.toString(Kite::DateTime::ISODate) ||
                String(qFromTt.toString(Qt::ISODate).toUtf8().constData()) !=
                    cFromTt.toString(Kite::DateTime::ISODate) ||
                qFromTt.toTime_t() != cFromTt.toTime_t() || QDateTime().toTime_t() != Kite::DateTime().toTime_t())
            {
                ++dtDiffs;
                Kite::println("DIFF fromMSecsSinceEpoch / fromSecsSinceEpoch / fromTime_t");
            }
            else if (verbose)
            {
                Kite::println(
                    "OK   Epoch constructors: fromMSecs='{}' fromSecs='{}' fromTime_t='{}' toTime_t={}",
                    cFromMs.toString(Kite::DateTime::ISODateWithMs),
                    cFromSec.toString(Kite::DateTime::ISODate),
                    cFromTt.toString(Kite::DateTime::ISODate),
                    cFromTt.toTime_t()
                );
            }

            // TimeZone vs QTimeZone (UTC, Europe/Warsaw winter and summer DST, America/New_York, setTimeZone, toTimeZone)
            const QTimeZone qWaw("Europe/Warsaw");
            const Kite::TimeZone cWaw("Europe/Warsaw");
            const QTimeZone qNyTz("America/New_York");
            const Kite::TimeZone cNyTz("America/New_York");

            // 1. Winter: 2026-01-15 12:00:00 in Europe/Warsaw (+01:00, CET, no DST)
            QDateTime qWinter(QDate(2026, 1, 15), QTime(12, 0, 0), QTimeZone::utc());
            qWinter.setTimeZone(qWaw);
            Kite::DateTime cWinter(Kite::Date(2026, 1, 15), Kite::Time(12, 0, 0), Kite::TimeZone::UTC);
            cWinter.setTimeZone(cWaw);

            // 2. Lato: 2026-07-15 12:00:00 w Europe/Warsaw (+02:00, CEST, aktywny DST)
            QDateTime qSummer(QDate(2026, 7, 15), QTime(12, 0, 0), QTimeZone::utc());
            qSummer.setTimeZone(qWaw);
            Kite::DateTime cSummer(Kite::Date(2026, 7, 15), Kite::Time(12, 0, 0), Kite::TimeZone::UTC);
            cSummer.setTimeZone(cWaw);

            // 3. Przeliczenie tego samego momentu z Europe/Warsaw na America/New_York oraz UTC
            const QDateTime qSummerNy = qSummer.toTimeZone(qNyTz);
            const Kite::DateTime cSummerNy = cSummer.toTimeZone(cNyTz);

            QDateTime qUtcMode = cSummer.isValid() ? QDateTime(QDate(2026, 7, 15), QTime(12, 0, 0)) : QDateTime();
            qUtcMode.setTimeZone(QTimeZone::utc());
            Kite::DateTime cUtcMode(Kite::Date(2026, 7, 15), Kite::Time(12, 0, 0));
            cUtcMode.setTimeZone(Kite::TimeZone::UTC);

            if (!qWaw.isValid() || !cWaw.isValid() || qWinter.offsetFromUtc() != cWinter.offsetFromUtc() ||
                qSummer.offsetFromUtc() != cSummer.offsetFromUtc() ||
                qWaw.isDaylightTime(qWinter) != cWaw.isDaylightTime(cWinter) ||
                qWaw.isDaylightTime(qSummer) != cWaw.isDaylightTime(cSummer) ||
                String(qWinter.toString(Qt::ISODate).toUtf8().constData()) !=
                    cWinter.toString(Kite::DateTime::ISODate) ||
                String(qSummer.toString(Qt::ISODate).toUtf8().constData()) !=
                    cSummer.toString(Kite::DateTime::ISODate) ||
                String(qSummerNy.toString(Qt::ISODate).toUtf8().constData()) !=
                    cSummerNy.toString(Kite::DateTime::ISODate) ||
                String(qUtcMode.toString(Qt::ISODate).toUtf8().constData()) !=
                    cUtcMode.toString(Kite::DateTime::ISODate))
            {
                ++dtDiffs;
                Kite::println(
                    "DIFF TimeZone vs QTimeZone: utc=('{}' vs '{}') dstW=({} vs {}) dstS=({} vs {})",
                    String(qUtcMode.toString(Qt::ISODate).toUtf8().constData()),
                    cUtcMode.toString(Kite::DateTime::ISODate),
                    qWaw.isDaylightTime(qWinter),
                    cWaw.isDaylightTime(cWinter),
                    qWaw.isDaylightTime(qSummer),
                    cWaw.isDaylightTime(cSummer)
                );
            }
            else if (verbose)
            {
                Kite::println(
                    "OK   TimeZone vs QTimeZone: winter='{}' ({}) summer='{}' ({}) -> NY='{}'",
                    cWinter.toString(Kite::DateFormat::ISODate),
                    cWaw.abbreviation(cWinter),
                    cSummer.toString(Kite::DateFormat::ISODate),
                    cWaw.abbreviation(cSummer),
                    cSummerNy.toString(Kite::DateFormat::ISODate)
                );
            }

            // 4. Exact spring DST transition boundary (2026-03-29 00:59:59Z -> 01:00:00Z) and pre-1970 date
            const QDateTime qDstBefore =
                QDateTime(QDate(2026, 3, 29), QTime(0, 59, 59), QTimeZone::utc()).toTimeZone(qWaw);
            const Kite::DateTime cDstBefore =
                Kite::DateTime::fromUtcComponents(2026, 3, 29, 0, 59, 59).toTimeZone(cWaw);
            const QDateTime qDstAfter =
                QDateTime(QDate(2026, 3, 29), QTime(1, 0, 0), QTimeZone::utc()).toTimeZone(qWaw);
            const Kite::DateTime cDstAfter = Kite::DateTime::fromUtcComponents(2026, 3, 29, 1, 0, 0).toTimeZone(cWaw);

            const QDateTime qPreEpoch(QDate(1969, 7, 20), QTime(20, 17, 40), Qt::UTC);
            const Kite::DateTime cPreEpoch = Kite::DateTime::fromUtcComponents(1969, 7, 20, 20, 17, 40);

            if (String(qDstBefore.toString(Qt::ISODate).toUtf8().constData()) !=
                    cDstBefore.toString(Kite::DateFormat::ISODate) ||
                String(qDstAfter.toString(Qt::ISODate).toUtf8().constData()) !=
                    cDstAfter.toString(Kite::DateFormat::ISODate) ||
                cDstAfter.timeSpec() != Kite::TimeSpec::TimeZone ||
                qPreEpoch.toSecsSinceEpoch() != cPreEpoch.toUnixTimestamp() ||
                String(qPreEpoch.toString(Qt::ISODate).toUtf8().constData()) !=
                    cPreEpoch.toString(Kite::DateFormat::ISODate))
            {
                ++dtDiffs;
                Kite::println(
                    "DIFF DST/pre1970: before=('{}' vs '{}') after=('{}' vs '{}') spec={} pre=('{}' {} vs '{}' {})",
                    String(qDstBefore.toString(Qt::ISODate).toUtf8().constData()),
                    cDstBefore.toString(Kite::DateFormat::ISODate),
                    String(qDstAfter.toString(Qt::ISODate).toUtf8().constData()),
                    cDstAfter.toString(Kite::DateFormat::ISODate),
                    static_cast<int>(cDstAfter.timeSpec()),
                    String(qPreEpoch.toString(Qt::ISODate).toUtf8().constData()),
                    qPreEpoch.toSecsSinceEpoch(),
                    cPreEpoch.toString(Kite::DateFormat::ISODate),
                    cPreEpoch.toUnixTimestamp()
                );
            }
            else if (verbose)
            {
                Kite::println(
                    "OK   DST boundary & pre-1970: '{}' -> '{}', pre1970='{}'",
                    cDstBefore.toString(Kite::DateFormat::ISODate),
                    cDstAfter.toString(Kite::DateFormat::ISODate),
                    cPreEpoch.toString(Kite::DateFormat::ISODate)
                );
            }
        }
    }
    CHECK(dtDiffs == 0);

    if (verbose)
        Kite::println("=== Mode: RegularExpression vs QRegularExpression ===");
    int rxDiffs = 0;
    {
        const QString qPat = QStringLiteral("([a-z]+)-(\\d+)");
        const QString qSub = QStringLiteral("Order: item-42 and box-108!");
        const QRegularExpression qRx(qPat, QRegularExpression::CaseInsensitiveOption);
        const Kite::RegularExpression cRx("([a-z]+)-(\\d+)", Kite::RegularExpression::CaseInsensitiveOption);

        const QRegularExpressionMatch qm = qRx.match(qSub);
        const Kite::RegularExpressionMatch cm = cRx.match("Order: item-42 and box-108!");

        if (qm.hasMatch() != cm.hasMatch() || String(qm.captured(0).toUtf8().constData()) != cm.captured(0) ||
            String(qm.captured(1).toUtf8().constData()) != cm.captured(1) ||
            String(qm.captured(2).toUtf8().constData()) != cm.captured(2) ||
            static_cast<std::size_t>(qm.capturedStart(1)) != cm.capturedStart(1) ||
            static_cast<std::size_t>(qm.capturedLength(1)) != cm.capturedLength(1) ||
            static_cast<std::size_t>(qm.capturedEnd(2)) != cm.capturedEnd(2))
        {
            ++rxDiffs;
            Kite::println("DIFF RegularExpression match/captures");
        }
        else if (verbose)
        {
            Kite::println(
                "OK   RegularExpression::match: full='{}' g1='{}' g2='{}' start={} end={}",
                cm.captured(0),
                cm.captured(1),
                cm.captured(2),
                cm.capturedStart(1),
                cm.capturedEnd(2)
            );
        }

        // Global match
        StringList qAll;
        auto it = qRx.globalMatch(qSub);
        while (it.hasNext())
            qAll.append(String(it.next().captured(0).toUtf8().constData()));

        StringList cAll;
        for (const auto& mItem : cRx.globalMatch("Order: item-42 and box-108!"))
            cAll.append(mItem.captured(0));

        if (qAll != cAll)
        {
            ++rxDiffs;
            Kite::println(
                "DIFF RegularExpression::globalMatch: Qt=[{}] vs Kite=[{}]", qAll.join(", "), cAll.join(", ")
            );
        }
        else if (verbose)
        {
            Kite::println("OK   RegularExpression::globalMatch: [{}]", cAll.join(", "));
        }
    }
    CHECK(rxDiffs == 0);

    if (verbose)
        Kite::println("=== Mode: JsonDocument vs QJsonDocument ===");
    int jsonDiffs = 0;
    {
        const char* rawJson =
            R"({"city":"Częstochowa","count":42,"pi":3.14,"ok":true,"empty":null,"tags":["qt","cute","c++20"]})";
        QJsonParseError qErr{};
        const QJsonDocument qDoc = QJsonDocument::fromJson(QByteArray(rawJson), &qErr);
        Kite::JsonParseError cErr{};
        const Kite::JsonDocument cDoc = Kite::JsonDocument::fromJson(rawJson, &cErr);

        if (qDoc.isNull() || !cDoc.isValid() || !qDoc.isObject() || !cDoc.isObject())
        {
            ++jsonDiffs;
            Kite::println("DIFF JsonDocument parse validity");
        }
        else
        {
            const QJsonObject qo = qDoc.object();
            const Kite::JsonObject co = cDoc.object();

            const String qCity(qo.value("city").toString().toUtf8().constData());
            const String cCity = co.value("city").toString();
            const int qCount = qo.value("count").toInt();
            const int cCount = co.value("count").toInt();
            const bool qOk = qo.value("ok").toBool();
            const bool cOk = co.value("ok").toBool();
            const bool qIsNull = qo.value("empty").isNull();
            const bool cIsNull = co.value("empty").isNull();
            const int qArrSize = qo.value("tags").toArray().size();
            const int cArrSize = static_cast<int>(co.value("tags").toArray().size());

            // Cross round-trip: Kite -> compact JSON -> QJsonDocument
            const String cuteCompact = cDoc.toJson(Kite::JsonDocument::Compact);
            const QJsonDocument qFromKite = QJsonDocument::fromJson(
                QByteArray(cuteCompact.c_str(), static_cast<int>(cuteCompact.size()))
            );

            if (qCity != cCity || qCount != cCount || qOk != cOk || qIsNull != cIsNull || qArrSize != cArrSize ||
                qFromKite != qDoc)
            {
                ++jsonDiffs;
                Kite::println("DIFF JsonDocument fields or cross-roundtrip mismatch");
            }
            else if (verbose)
            {
                Kite::println(
                    "OK   JsonDocument: city='{}' count={} tags={} + cross-roundtrip identical", cCity, cCount, cArrSize
                );
            }
        }
    }
    CHECK(jsonDiffs == 0);

    if (verbose)
        Kite::println("=== Mode: XmlDocument vs QXmlStreamReader ===");
    int xmlDiffs = 0;
    {
        const char* rawXml =
            R"(<?xml version="1.0" encoding="UTF-8"?><root env="prod"><item id="1">A &amp; B</item><note><![CDATA[raw <tag> text]]></note></root>)";
        Kite::XmlParseError xErr{};
        const Kite::XmlDocument cXml = Kite::XmlDocument::fromXml(rawXml, &xErr);
        CHECK(!xErr.hasError && !cXml.root().isNull());

        // Cross round-trip: Kite::XmlDocument::toXml -> QXmlStreamReader
        const String serialized = cXml.toXml(Kite::XmlDocument::Compact, true);
        QXmlStreamReader xr(QString::fromUtf8(serialized.c_str(), static_cast<int>(serialized.size())));

        String qtRootTag;
        String qtRootEnv;
        String qtItemText;
        String qtNoteText;

        while (!xr.atEnd())
        {
            xr.readNext();
            if (xr.isStartElement())
            {
                const String tag(xr.name().toUtf8().constData());
                if (tag == "root")
                {
                    qtRootTag = tag;
                    qtRootEnv = String(xr.attributes().value("env").toUtf8().constData());
                }
                else if (tag == "item")
                {
                    qtItemText = String(xr.readElementText().toUtf8().constData());
                }
                else if (tag == "note")
                {
                    qtNoteText = String(xr.readElementText().toUtf8().constData());
                }
            }
        }

        const Kite::XmlElement* cItem = cXml.root().firstChild("item");
        const Kite::XmlElement* cNote = cXml.root().firstChild("note");

        if (xr.hasError() || qtRootTag != cXml.root().tagName() || qtRootEnv != cXml.root().attribute("env") ||
            !cItem || qtItemText != cItem->text() || !cNote || qtNoteText != cNote->text())
        {
            ++xmlDiffs;
            Kite::println("DIFF XmlDocument vs QXmlStreamReader");
        }
        else if (verbose)
        {
            Kite::println(
                "OK   XmlDocument vs QXmlStreamReader: root='{}' env='{}' item='{}' note='{}'",
                qtRootTag,
                qtRootEnv,
                qtItemText,
                qtNoteText
            );
        }
    }
    CHECK(xmlDiffs == 0);

    // Parytet String::simplified, String::section oraz Url::fromLocalFile/toLocalFile z natywnym Qt
    {
        const QString qRaw("  \t Alpha \r\n   Beta\t\tGamma  ");
        const String cRaw("  \t Alpha \r\n   Beta\t\tGamma  ");
        CHECK(String(qRaw.simplified().toUtf8().constData()) == cRaw.simplified());

        const QString qSec("one::two::three::four");
        const String cSec("one::two::three::four");
        CHECK(String(qSec.section("::", 1, 2).toUtf8().constData()) == cSec.section("::", 1, 2));
        CHECK(String(qSec.section("::", -2, -1).toUtf8().constData()) == cSec.section("::", -2, -1));

        const QUrl qLocal = QUrl::fromLocalFile("/tmp/kite_parity_test.txt");
        const Url cLocal = Url::fromLocalFile("/tmp/kite_parity_test.txt");
        CHECK(String(qLocal.toLocalFile().toUtf8().constData()) == cLocal.toLocalFile());
        CHECK(qLocal.isLocalFile() == cLocal.isLocalFile());
    }

    // Parytet QDate::weekNumber, QUuid::toRfc4122, QFileInfo::dir, QDir::relativeFilePath
    {
        int qYear = 0;
        int cYear = 0;
        CHECK(QDate(2020, 12, 31).weekNumber(&qYear) == Date(2020, 12, 31).weekNumber(&cYear));
        CHECK(qYear == cYear);
        CHECK(QDate(2021, 1, 1).weekNumber(&qYear) == Date(2021, 1, 1).weekNumber(&cYear));
        CHECK(qYear == cYear);

        const QUuid qUuid = QUuid::createUuid();
        const QByteArray qRfc = qUuid.toRfc4122();
        const Uuid cUuid = Uuid::fromRfc4122(ByteArrayView(qRfc.constData(), static_cast<sizetype>(qRfc.size())));
        const ByteArray cRfc = cUuid.toRfc4122();
        CHECK(cRfc.size() == static_cast<sizetype>(qRfc.size()));
        CHECK(cRfc == ByteArray(qRfc.constData(), static_cast<sizetype>(qRfc.size())));

        const QFileInfo qtFileInfo(QStringLiteral("/tmp/kite_parity_sub/example.txt"));
        const FileInfo cuteFileInfo("/tmp/kite_parity_sub/example.txt");
        CHECK(String(qtFileInfo.dir().path().toUtf8().constData()) == cuteFileInfo.dir().path());

        const QDir qBase{QStringLiteral("/tmp/kite_parity_base")};
        const Dir cBase("/tmp/kite_parity_base");
        CHECK(
            String(qBase.relativeFilePath(QStringLiteral("nested/data.json")).toUtf8().constData()) ==
            cBase.relativeFilePath("nested/data.json")
        );
    }

    if (verbose)
        Kite::println("=== Summary: 0 diffs ===");
    return 0;
}
