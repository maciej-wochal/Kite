#include <Kite/Crypto.h>
#include <Kite/Debug.h>

using Kite::ByteArray;
using Kite::ConvertResult;
using Kite::EncryptionAlgorithm;
using Kite::Hash;
using Kite::PrivateKey;
using Kite::PublicKey;
using Kite::SignatureAlgorithm;
using Kite::String;
using Kite::Crypto::hmacSha256;
using Kite::Crypto::sha256;
using Kite::Crypto::sha512;

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            cCritical() << "Test failed at line" << __LINE__ << ":" << #condition;                                     \
            return __LINE__;                                                                                           \
        }                                                                                                              \
    } while (false)

int main()
{
    // 1. Hashowanie SHA-256, SHA-512 i HMAC-SHA256 (w tym widoki zero-copy ByteArrayView / StringView)
    const ByteArray abcBytes("abc");
    const String abcStr("abc");
    CHECK(sha256("abc").toHex() == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(sha256(abcBytes) == sha256(abcBytes.view()));
    CHECK(sha256(abcStr) == sha256(abcStr.view()));
    CHECK(Hash::hash(abcBytes.view(), Hash::Sha256) == sha256(abcBytes));
    CHECK(sha512("abc").size() == 64);
    CHECK(sha512(abcBytes.view()) == sha512(abcStr.view()));

    Hash streamHash(Hash::Sha256);
    streamHash.update(abcBytes.view().left(1));
    streamHash.update(abcBytes.view().right(2));
    CHECK(streamHash.final() == sha256("abc"));
    CHECK(hmacSha256(ByteArray("key"), ByteArray("data")).size() == 32);

    // 2. Generowanie pary kluczy RSA + eksport/import DER i zaszyfrowany PEM
    PrivateKey priv = PrivateKey::generateRsa(2048);
    CHECK(priv.isValid());
    PublicKey pub = priv.toPublicKey();
    CHECK(pub.isValid());

    ConvertResult res = ConvertResult::ErrorDecode;
    PublicKey pubFromDer = PublicKey::fromDER(pub.toDER(), &res);
    CHECK(pubFromDer.isValid() && res == ConvertResult::ConvertGood);

    PrivateKey privFromDer = PrivateKey::fromDER(priv.toDER(), &res);
    CHECK(privFromDer.isValid() && res == ConvertResult::ConvertGood);

    const String encryptedPem = priv.toPEM("sekret123");
    CHECK(!encryptedPem.isEmpty());
    CHECK(PrivateKey::fromPEM(encryptedPem, "zleHaslo", &res).isNull());
    CHECK(PrivateKey::fromPEM(encryptedPem, "sekret123", &res).isValid());

    // 3. Szyfrowanie i deszyfrowanie EME_PKCS1_OAEP
    const ByteArray secret("Tajna wiadomosc OAEP");
    const ByteArray cipher = pubFromDer.encrypt(secret, EncryptionAlgorithm::EME_PKCS1_OAEP);
    CHECK(!cipher.isEmpty());
    CHECK(privFromDer.decrypt(cipher, EncryptionAlgorithm::EME_PKCS1_OAEP) == secret);

    // 4. Podpisywanie i weryfikacja EMSA3_SHA512
    const ByteArray message("Dokument do podpisania");
    const ByteArray sig = privFromDer.signMessage(message, SignatureAlgorithm::EMSA3_SHA512);
    CHECK(!sig.isEmpty());
    CHECK(pubFromDer.verifyMessage(message, sig, SignatureAlgorithm::EMSA3_SHA512));
    CHECK(!pubFromDer.verifyMessage(ByteArray("Zmieniony dokument"), sig, SignatureAlgorithm::EMSA3_SHA512));

    // 5. Cryptographic security tests:
    // - rejection of weak RSA key (< 2048 bits)
    CHECK(PrivateKey::generateRsa(1024).isNull());
    // - OAEP z SHA-256
    const ByteArray cipher256 = pubFromDer.encrypt(secret, EncryptionAlgorithm::EME_PKCS1_OAEP_SHA256);
    CHECK(!cipher256.isEmpty());
    CHECK(privFromDer.decrypt(cipher256, EncryptionAlgorithm::EME_PKCS1_OAEP_SHA256) == secret);
    // - constant-time comparison (constantTimeEquals) and CSPRNG (randomBytes)
    const ByteArray mac1 = hmacSha256(ByteArray("k"), ByteArray("m"));
    const ByteArray mac2 = hmacSha256(ByteArray("k"), ByteArray("m"));
    const ByteArray mac3 = hmacSha256(ByteArray("k"), ByteArray("x"));
    CHECK(Kite::Crypto::constantTimeEquals(mac1, mac2));
    CHECK(Kite::Crypto::constantTimeEquals(mac1.view(), mac2.view()));
    CHECK(!Kite::Crypto::constantTimeEquals(mac1, mac3));
    CHECK(!Kite::Crypto::constantTimeEquals(mac1.view(), mac3.view()));
    const ByteArray rnd1 = Kite::Crypto::randomBytes(32);
    const ByteArray rnd2 = Kite::Crypto::randomBytes(32);
    CHECK(rnd1.size() == 32 && rnd2.size() == 32 && rnd1 != rnd2);

    // 6. Szyfrowanie symetryczne AEAD (AES-256-GCM, ChaCha20-Poly1305, PBKDF2, detekcja manipulacji)
    const ByteArray symKey = Kite::Cipher::generateKey();
    CHECK(symKey.size() == 32);
    const ByteArray bigPayload(128 * 1024, 'X');
    const ByteArray aad("header-meta");
    const ByteArray sealedGcm = Kite::Cipher::encrypt(bigPayload, symKey, Kite::Cipher::Aes256Gcm, aad);
    CHECK(sealedGcm.size() == bigPayload.size() + 12 + 16);

    bool decOk = false;
    CHECK(Kite::Cipher::decrypt(sealedGcm, symKey, Kite::Cipher::Aes256Gcm, aad, &decOk) == bigPayload && decOk);
    // Invalid AAD or tampered ciphertext must be rejected
    CHECK(
        Kite::Cipher::decrypt(sealedGcm, symKey, Kite::Cipher::Aes256Gcm, ByteArray("bad-aad"), &decOk).isEmpty() &&
        !decOk
    );
    ByteArray tampered = sealedGcm;
    tampered[20] ^= 0xFF;
    CHECK(Kite::Cipher::decrypt(tampered, symKey, Kite::Cipher::Aes256Gcm, aad, &decOk).isEmpty() && !decOk);

    // ChaCha20-Poly1305 + PBKDF2-HMAC-SHA256
    const ByteArray derivedKey = Kite::Cipher::deriveKey("MojeSilneHaslo!23", Kite::Crypto::randomBytes(16));
    CHECK(derivedKey.size() == 32);
    const ByteArray sealedChaCha = Kite::Cipher::encrypt(
        ByteArray("Strumien ChaCha20"), derivedKey, Kite::Cipher::ChaCha20Poly1305
    );
    CHECK(
        Kite::Cipher::decrypt(sealedChaCha, derivedKey, Kite::Cipher::ChaCha20Poly1305, {}, &decOk) ==
            ByteArray("Strumien ChaCha20") &&
        decOk
    );

    // 7. Full integration of SecureByteArray with Cipher and PublicKey/PrivateKey (RAII zeroing)
    Kite::SecureByteArray secKey = Kite::Cipher::generateSecureKey();
    CHECK(secKey.size() == 32);
    const ByteArray wrappedSecKey = pubFromDer.encrypt(secKey, EncryptionAlgorithm::EME_PKCS1_OAEP_SHA256);
    Kite::SecureByteArray unwrappedSecKey = privFromDer.decryptSecure(
        wrappedSecKey, EncryptionAlgorithm::EME_PKCS1_OAEP_SHA256
    );
    CHECK(unwrappedSecKey == secKey);

    Kite::SecureByteArray secPlain("Wrazliwy tekst w SecureByteArray");
    const ByteArray sealedFromSec = Kite::Cipher::encrypt(secPlain, secKey);
    Kite::SecureByteArray openedSec = Kite::Cipher::decryptSecure(
        sealedFromSec, unwrappedSecKey, Kite::Cipher::Aes256Gcm, {}, &decOk
    );
    CHECK(decOk && openedSec == secPlain);

    // 8. Generic HMAC (SHA-1, SHA-512) and EC P-256 / Ed25519 signatures
    CHECK(Hash::hmac(Hash::Sha1, ByteArray("key"), ByteArray("data")).size() == 20);
    CHECK(Hash::hmac(Hash::Sha512, secKey, ByteArray("data")).size() == 64);

    PrivateKey ecPriv = PrivateKey::generateEc("prime256v1");
    CHECK(ecPriv.isValid());
    PublicKey ecPub = ecPriv.toPublicKey();
    const ByteArray ecSig = ecPriv.signMessage(message, SignatureAlgorithm::EMSA3_SHA256);
    CHECK(ecPub.verifyMessage(message, ecSig, SignatureAlgorithm::EMSA3_SHA256));
    CHECK(!ecPub.verifyMessage(ByteArray("Inna wiadomosc"), ecSig, SignatureAlgorithm::EMSA3_SHA256));

    PrivateKey edPriv = PrivateKey::generateEd25519();
    CHECK(edPriv.isValid());
    PublicKey edPub = edPriv.toPublicKey();
    const ByteArray edSig = edPriv.signMessage(message);
    CHECK(edSig.size() == 64 && edPub.verifyMessage(message, edSig));
    CHECK(!edPub.verifyMessage(ByteArray("Inna wiadomosc"), edSig));

    // 9. Zero-copy tests for non-null-terminated view slices (ByteArrayView / StringView)
    {
        auto wrapBytes = [](const ByteArray& inner) -> ByteArray
        {
            ByteArray padded;
            padded.append("GUARD_PREFIX_");
            padded.append(inner);
            padded.append("_GUARD_SUFFIX");
            return padded;
        };
        constexpr Kite::sizetype kPrefixLen = 13; // "GUARD_PREFIX_"

        const ByteArray keyPadded = wrapBytes(ByteArray("secret-key"));
        const ByteArray msgPadded = wrapBytes(ByteArray("payload-data"));
        const Kite::ByteArrayView keySlice = Kite::ByteArrayView(keyPadded).sliced(kPrefixLen, 10);
        const Kite::ByteArrayView msgSlice = Kite::ByteArrayView(msgPadded).sliced(kPrefixLen, 12);
        CHECK(hmacSha256(keySlice, msgSlice) == hmacSha256(ByteArray("secret-key"), ByteArray("payload-data")));
        CHECK(hmacSha256(Kite::ByteArrayView{}, Kite::ByteArrayView{}).size() == 32);

        const ByteArray pubDer = edPub.toDER();
        const ByteArray pubDerPadded = wrapBytes(pubDer);
        const PublicKey edPubFromSlice = PublicKey::fromDER(
            Kite::ByteArrayView(pubDerPadded).sliced(kPrefixLen, pubDer.size())
        );
        CHECK(edPubFromSlice.isValid());

        const ByteArray privDer = edPriv.toDER();
        const ByteArray privDerPadded = wrapBytes(privDer);
        const PrivateKey edPrivFromSlice = PrivateKey::fromDER(
            Kite::ByteArrayView(privDerPadded).sliced(kPrefixLen, privDer.size())
        );
        CHECK(edPrivFromSlice.isValid());

        const String passPadded = "GUARD_PREFIX_pass1234_GUARD_SUFFIX";
        const Kite::StringView passSlice = Kite::StringView(passPadded).sliced(kPrefixLen, 8);
        const String pemEnc = edPriv.toPEM(passSlice);
        const String pemPadded = "GUARD_PREFIX_" + pemEnc + "_GUARD_SUFFIX";
        const PrivateKey edPrivPemSlice = PrivateKey::fromPEM(
            Kite::StringView(pemPadded).sliced(kPrefixLen, pemEnc.size()), passSlice
        );
        CHECK(edPrivPemSlice.isValid());

        const String pubPem = edPub.toPEM();
        const String pubPemPadded = "GUARD_PREFIX_" + pubPem + "_GUARD_SUFFIX";
        const PublicKey edPubPemSlice = PublicKey::fromPEM(
            Kite::StringView(pubPemPadded).sliced(kPrefixLen, pubPem.size())
        );
        CHECK(edPubPemSlice.isValid());

        const ByteArray sliceSig = edPrivFromSlice.signMessage(msgSlice);
        CHECK(edPubPemSlice.verifyMessage(msgSlice, sliceSig));

        const ByteArray oaepCipher = pubFromDer.encrypt(msgSlice, EncryptionAlgorithm::EME_PKCS1_OAEP_SHA256);
        const ByteArray oaepPadded = wrapBytes(oaepCipher);
        CHECK(
            privFromDer.decrypt(
                Kite::ByteArrayView(oaepPadded).sliced(kPrefixLen, oaepCipher.size()),
                EncryptionAlgorithm::EME_PKCS1_OAEP_SHA256
            ) == ByteArray("payload-data")
        );

        const ByteArray saltPadded = wrapBytes(ByteArray("0123456789abcdef"));
        const Kite::ByteArrayView saltSlice = Kite::ByteArrayView(saltPadded).sliced(kPrefixLen, 16);
        const ByteArray aeadKey = Kite::Cipher::deriveKey(passSlice, saltSlice, 1000);
        const ByteArray aadPadded = wrapBytes(ByteArray("aad-slice"));
        const Kite::ByteArrayView aadSlice = Kite::ByteArrayView(aadPadded).sliced(kPrefixLen, 9);
        const ByteArray sealed = Kite::Cipher::encrypt(msgSlice, aeadKey, Kite::Cipher::Aes256Gcm, aadSlice);
        const ByteArray sealedPadded = wrapBytes(sealed);
        bool sliceOk = false;
        CHECK(
            Kite::Cipher::decrypt(
                Kite::ByteArrayView(sealedPadded).sliced(kPrefixLen, sealed.size()),
                aeadKey,
                Kite::Cipher::Aes256Gcm,
                aadSlice,
                &sliceOk
            ) == ByteArray("payload-data") &&
            sliceOk
        );
    }

    // 10. Hash test vectors for all supported algorithms (MD5, SHA-1, SHA-256, SHA-512) and reset()/update()
    {
        CHECK(Hash::hash("abc", Hash::Md5).toHex() == "900150983cd24fb0d6963f7d28e17f72");
        CHECK(Hash::hash("abc", Hash::Sha1).toHex() == "a9993e364706816aba3e25717850c26c9cd0d89d");
        CHECK(Hash::hash("abc", Hash::Sha256).toHex() == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
        CHECK(
            Hash::hash("abc", Hash::Sha512).toHex() ==
            "ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a"
            "2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f"
        );

        // Empty inputs for all Hash algorithms
        CHECK(Hash::hash(ByteArray{}, Hash::Md5).toHex() == "d41d8cd98f00b204e9800998ecf8427e");
        CHECK(Hash::hash(ByteArray{}, Hash::Sha1).toHex() == "da39a3ee5e6b4b0d3255bfef95601890afd80709");
        CHECK(Hash::hash(ByteArray{}, Hash::Sha256).toHex() == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
        CHECK(Hash::hash(ByteArray{}, Hash::Sha512).size() == 64);

        // Repeated update -> final -> reset -> update -> final cycle and const char*, String, ByteArray overloads
        Hash multiHash(Hash::Sha256);
        multiHash.update(nullptr, 10);
        multiHash.update("abc", 0);
        multiHash.update(String("a"));
        multiHash.update("b");
        multiHash.update(ByteArray("c"));
        CHECK(multiHash.final() == sha256(String("abc")));
        // Context is automatically reset after final()
        multiHash.update(Kite::StringView("abc"));
        CHECK(multiHash.final() == sha256(ByteArray("abc")));
        multiHash.update("nieuzyte-dane");
        multiHash.reset();
        CHECK(multiHash.final() == sha256(ByteArray{}));

        // All overloads of Kite::Crypto::sha256 and Kite::Crypto::sha512
        const char* cstr = "test-overloads";
        const String str(cstr);
        const ByteArray bytes(cstr);
        CHECK(sha256(cstr) == sha256(str));
        CHECK(sha256(str) == sha256(str.view()));
        CHECK(sha256(bytes) == sha256(bytes.view()));
        CHECK(sha512(cstr) == sha512(str));
        CHECK(sha512(str) == sha512(str.view()));
        CHECK(sha512(bytes) == sha512(bytes.view()));

        // Invalid Hash / HMAC algorithm enum
        const auto invalidHashAlg = static_cast<Hash::Algorithm>(999);
        Hash badHash(invalidHashAlg);
        badHash.update("abc");
        CHECK(badHash.final().isEmpty());
        CHECK(Hash::hash(ByteArray("abc"), invalidHashAlg).isEmpty());
        CHECK(Hash::hmac(invalidHashAlg, ByteArray("k"), ByteArray("m")).isEmpty());
        CHECK(Hash::hmac(invalidHashAlg, Kite::SecureByteArray("k"), ByteArray("m")).isEmpty());
    }

    // 11. RFC 4231 HMAC vectors and Kite::Crypto::hmac / constantTimeEquals / randomBytes
    {
        // RFC 4231 Test Case 2: Key = "Jefe", Data = "what do ya want for nothing?"
        const ByteArray key("Jefe");
        const ByteArray data("what do ya want for nothing?");
        CHECK(
            Kite::Crypto::hmac(Hash::Sha256, key, data).toHex() ==
            "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843"
        );
        CHECK(
            Kite::Crypto::hmac(Hash::Sha512, key, data).toHex() ==
            "164b7a7bfcf819e2e395fbe73b56e0a387bd64222e831fd610270cd7ea250554"
            "9758bf75c05a994a6d034f65f8f0e6fdcaeab1a34d4a6b4b636e070a38bce737"
        );
        CHECK(
            Kite::Crypto::hmac(Hash::Sha256, Kite::SecureByteArray(key), data) ==
            Kite::Crypto::hmacSha256(key, data)
        );
        // HMAC with empty key and non-empty message, and vice versa
        CHECK(Hash::hmac(Hash::Md5, ByteArray{}, data).size() == 16);
        CHECK(Hash::hmac(Hash::Sha256, key, ByteArray{}).size() == 32);

        // constantTimeEquals for differing lengths, empty views, and single-byte difference
        CHECK(Kite::Crypto::constantTimeEquals(ByteArray{}, ByteArray{}));
        CHECK(Kite::Crypto::constantTimeEquals(Kite::StringView{}, Kite::StringView{}));
        CHECK(Kite::Crypto::constantTimeEquals(Kite::StringView("sekret"), Kite::StringView("sekret")));
        CHECK(!Kite::Crypto::constantTimeEquals(Kite::StringView("sekret"), Kite::StringView("sekreX")));
        CHECK(!Kite::Crypto::constantTimeEquals(Kite::StringView("sekret"), Kite::StringView("sekret1")));
        CHECK(!Kite::Crypto::constantTimeEquals(ByteArray("abc"), ByteArray("abcd")));

        // randomBytes for count == 0 as well as small and larger sizes
        CHECK(Kite::Crypto::randomBytes(0).isEmpty());
        const ByteArray rnd64 = Kite::Crypto::randomBytes(64);
        CHECK(rnd64.size() == 64);
    }

    // 12. Cipher: AES-256-GCM, ChaCha20-Poly1305, wrong key/tag/IV/AAD, empty payload, truncated ciphertext
    {
        const ByteArray key1 = Kite::Cipher::generateKey();
        const ByteArray key2 = Kite::Cipher::generateKey();
        const ByteArray plain("Poufna wiadomosc symetryczna 12345");
        const ByteArray authContext("kontekst-autoryzacji");

        for (const auto alg : {Kite::Cipher::Aes256Gcm, Kite::Cipher::ChaCha20Poly1305})
        {
            const ByteArray blob = Kite::Cipher::encrypt(plain, key1, alg, authContext);
            CHECK(blob.size() == Kite::Cipher::kNonceSize + plain.size() + Kite::Cipher::kTagSize);

            bool ok = false;
            CHECK(Kite::Cipher::decrypt(blob, key1, alg, authContext, &ok) == plain && ok);

            // Wrong key
            ok = true;
            CHECK(Kite::Cipher::decrypt(blob, key2, alg, authContext, &ok).isEmpty() && !ok);

            // Wrong AAD (missing AAD or altered AAD)
            ok = true;
            CHECK(Kite::Cipher::decrypt(blob, key1, alg, {}, &ok).isEmpty() && !ok);
            ok = true;
            CHECK(Kite::Cipher::decrypt(blob, key1, alg, ByteArray("zle-aad"), &ok).isEmpty() && !ok);

            // IV (nonce) tampering
            ByteArray badIv = blob;
            badIv[0] ^= 0x01;
            ok = true;
            CHECK(Kite::Cipher::decrypt(badIv, key1, alg, aad, &ok).isEmpty() && !ok);

            // Ciphertext tampering
            ByteArray badCipher = blob;
            badCipher[Kite::Cipher::kNonceSize + 1] ^= 0x80;
            ok = true;
            CHECK(Kite::Cipher::decrypt(badCipher, key1, alg, aad, &ok).isEmpty() && !ok);

            // Authentication tag tampering (last byte)
            ByteArray badTag = blob;
            badTag[badTag.size() - 1] ^= 0x40;
            ok = true;
            CHECK(Kite::Cipher::decrypt(badTag, key1, alg, aad, &ok).isEmpty() && !ok);

            // Empty input (0-byte plaintext) with and without AAD
            const ByteArray emptyBlob = Kite::Cipher::encrypt(ByteArray{}, key1, alg, aad);
            CHECK(emptyBlob.size() == Kite::Cipher::kNonceSize + Kite::Cipher::kTagSize);
            ok = false;
            CHECK(Kite::Cipher::decrypt(emptyBlob, key1, alg, aad, &ok).isEmpty() && ok);
            // Call with null okOut pointer (nullptr)
            CHECK(Kite::Cipher::decrypt(emptyBlob, key1, alg, aad, nullptr).isEmpty());
        }

        // Cipher edge cases and error handling
        const auto invalidCipherAlg = static_cast<Kite::Cipher::Algorithm>(99);
        CHECK(Kite::Cipher::encrypt(plain, key1, invalidCipherAlg).isEmpty());
        bool ok = true;
        const ByteArray validBlob = Kite::Cipher::encrypt(plain, key1);
        CHECK(Kite::Cipher::decrypt(validBlob, key1, invalidCipherAlg, {}, &ok).isEmpty() && !ok);
        // Key too short / too long
        CHECK(Kite::Cipher::encrypt(plain, ByteArray(16, 'K')).isEmpty());
        CHECK(Kite::Cipher::encrypt(plain, ByteArray(64, 'K')).isEmpty());
        ok = true;
        CHECK(Kite::Cipher::decrypt(validBlob, ByteArray(16, 'K'), Kite::Cipher::Aes256Gcm, {}, &ok).isEmpty() && !ok);
        // Ciphertext shorter than kNonceSize + kTagSize (28 bytes)
        ok = true;
        CHECK(Kite::Cipher::decrypt(ByteArray(27, 'X'), key1, Kite::Cipher::Aes256Gcm, {}, &ok).isEmpty() && !ok);
        // SecureByteArray overload with an empty key
        Kite::SecureByteArray emptySecKey;
        CHECK(Kite::Cipher::encrypt(ByteArray("abc"), emptySecKey).isEmpty());
        CHECK(Kite::Cipher::encrypt(Kite::SecureByteArray("abc"), emptySecKey).isEmpty());
    }

    // 13. Klucze asymetryczne: RSA (PKCS1v15, OAEP, PSS-SHA256, SHA-256/512, bitSize, errorString, SecureDER),
    //     ECDSA (prime256v1, secp384r1, secp521r1) and Ed25519 (PEM/DER, empty messages, cross-key)
    {
        // RSA: bitSize(), EME_PKCS1v15, EMSA3_SHA256, EMSA4_PSS_SHA256, toSecureDER(), niezaszyfrowany PEM
        PrivateKey rsaPriv = PrivateKey::generateRsa(2048);
        CHECK(rsaPriv.isValid() && rsaPriv.bitSize() == 2048 && rsaPriv.errorString().isEmpty());
        PublicKey rsaPub = rsaPriv.toPublicKey();
        CHECK(rsaPub.isValid() && rsaPub.bitSize() == 2048 && rsaPub.errorString().isEmpty());

        const Kite::SecureByteArray rsaSecDer = rsaPriv.toSecureDER();
        CHECK(rsaSecDer.size() == rsaPriv.toDER().size());
        CHECK(PrivateKey::fromDER(rsaSecDer.toByteArray()).isValid());

        const String rsaPlainPem = rsaPriv.toPEM();
        CHECK(rsaPlainPem.contains("BEGIN PRIVATE KEY"));
        ConvertResult pemRes = ConvertResult::ErrorDecode;
        CHECK(PrivateKey::fromPEM(rsaPlainPem, {}, &pemRes).isValid() && pemRes == ConvertResult::ConvertGood);

        const String rsaPubPem = rsaPub.toPEM();
        CHECK(rsaPubPem.contains("BEGIN PUBLIC KEY"));
        CHECK(PublicKey::fromPEM(rsaPubPem, &pemRes).isValid() && pemRes == ConvertResult::ConvertGood);

        // Szyfrowanie EME_PKCS1v15 i weryfikacja odrzucenia uszkodzonego szyfrogramu
        const ByteArray msg("Wiadomosc testowa RSA PKCS1v15 i PSS");
        const ByteArray cPkcs1 = rsaPub.encrypt(msg, EncryptionAlgorithm::EME_PKCS1v15);
        CHECK(!cPkcs1.isEmpty());
        CHECK(rsaPriv.decrypt(cPkcs1, EncryptionAlgorithm::EME_PKCS1v15) == msg);
        ByteArray badPkcs1 = cPkcs1;
        badPkcs1[badPkcs1.size() / 2] ^= 0xFF;
        // OpenSSL 3 uses implicit rejection (protection against Bleichenbacher attack) — output must not equal msg
        CHECK(rsaPriv.decrypt(badPkcs1, EncryptionAlgorithm::EME_PKCS1v15) != msg);

        // Szyfrowanie EME_PKCS1_OAEP (SHA-1) oraz odrzucenie pustego szyfrogramu
        const ByteArray cOaep = rsaPub.encrypt(msg, EncryptionAlgorithm::EME_PKCS1_OAEP);
        CHECK(rsaPriv.decrypt(cOaep, EncryptionAlgorithm::EME_PKCS1_OAEP) == msg);
        CHECK(rsaPriv.decrypt(ByteArray{}).isEmpty());

        // RSA signatures: EMSA3_SHA256 and EMSA4_PSS_SHA256 (including signing an empty message)
        const ByteArray sigSha256 = rsaPriv.signMessage(msg, SignatureAlgorithm::EMSA3_SHA256);
        CHECK(!sigSha256.isEmpty() && rsaPub.verifyMessage(msg, sigSha256, SignatureAlgorithm::EMSA3_SHA256));
        CHECK(!rsaPub.verifyMessage(msg, sigSha256, SignatureAlgorithm::EMSA3_SHA512));

        const ByteArray sigPss = rsaPriv.signMessage(msg, SignatureAlgorithm::EMSA4_PSS_SHA256);
        CHECK(!sigPss.isEmpty() && rsaPub.verifyMessage(msg, sigPss, SignatureAlgorithm::EMSA4_PSS_SHA256));
        CHECK(!rsaPub.verifyMessage(ByteArray("Zmieniona tresc"), sigPss, SignatureAlgorithm::EMSA4_PSS_SHA256));
        CHECK(!rsaPub.verifyMessage(msg, ByteArray{}));

        const ByteArray sigEmptyMsg = rsaPriv.signMessage(ByteArray{}, SignatureAlgorithm::EMSA4_PSS_SHA256);
        CHECK(!sigEmptyMsg.isEmpty() && rsaPub.verifyMessage(ByteArray{}, sigEmptyMsg, SignatureAlgorithm::EMSA4_PSS_SHA256));

        // ECDSA dla krzywych secp384r1 i secp521r1 + eksport/import PEM i DER + podpis SHA-512
        for (const auto curve : {"secp384r1", "secp521r1"})
        {
            PrivateKey ec = PrivateKey::generateEc(curve);
            CHECK(ec.isValid() && ec.bitSize() >= 384);
            PublicKey ecP = ec.toPublicKey();
            CHECK(ecP.isValid());

            const String ecPem = ec.toPEM("hasloEC!@#");
            ConvertResult r = ConvertResult::ConvertGood;
            CHECK(PrivateKey::fromPEM(ecPem, "zleHaslo", &r).isNull() && r != ConvertResult::ConvertGood);
            PrivateKey ecLoaded = PrivateKey::fromPEM(ecPem, "hasloEC!@#", &r);
            CHECK(ecLoaded.isValid() && r == ConvertResult::ConvertGood);

            const ByteArray ecSig512 = ecLoaded.signMessage(msg, SignatureAlgorithm::EMSA3_SHA512);
            CHECK(!ecSig512.isEmpty() && ecP.verifyMessage(msg, ecSig512, SignatureAlgorithm::EMSA3_SHA512));
            CHECK(!ecP.verifyMessage(ByteArray("falsz"), ecSig512, SignatureAlgorithm::EMSA3_SHA512));
        }

        // Invalid EC generation parameters and key decoding
        PrivateKey badEcEmpty = PrivateKey::generateEc("");
        CHECK(badEcEmpty.isNull() && !badEcEmpty.errorString().isEmpty());
        PrivateKey badEcName = PrivateKey::generateEc("nieistniejaca-krzywa-xyz");
        CHECK(badEcName.isNull() && !badEcName.errorString().isEmpty());

        ConvertResult derRes = ConvertResult::ConvertGood;
        PublicKey emptyPubDer = PublicKey::fromDER(ByteArray{}, &derRes);
        CHECK(emptyPubDer.isNull() && derRes == ConvertResult::ErrorDecode && !emptyPubDer.errorString().isEmpty());
        PrivateKey emptyPrivDer = PrivateKey::fromDER(ByteArray{}, &derRes);
        CHECK(emptyPrivDer.isNull() && derRes == ConvertResult::ErrorDecode && !emptyPrivDer.errorString().isEmpty());
        PublicKey emptyPubPem = PublicKey::fromPEM(String{}, &derRes);
        CHECK(emptyPubPem.isNull() && derRes == ConvertResult::ErrorDecode && !emptyPubPem.errorString().isEmpty());
        PrivateKey emptyPrivPem = PrivateKey::fromPEM(String{}, {}, &derRes);
        CHECK(emptyPrivPem.isNull() && derRes == ConvertResult::ErrorDecode && !emptyPrivPem.errorString().isEmpty());

        // Cross-verification (public key from a different pair) and invalid signature algorithm
        PrivateKey edOther = PrivateKey::generateEd25519();
        PublicKey edOtherPub = edOther.toPublicKey();
        const ByteArray edSigMsg = edOther.signMessage(msg);
        CHECK(edOtherPub.verifyMessage(msg, edSigMsg));
        CHECK(!rsaPub.verifyMessage(msg, edSigMsg));

        const auto invalidSigAlg = static_cast<SignatureAlgorithm>(77);
        CHECK(rsaPriv.signMessage(msg, invalidSigAlg).isEmpty());
        CHECK(!rsaPub.verifyMessage(msg, sigSha256, invalidSigAlg));
    }

    // 14. PBKDF2 (wektor RFC 6070 oraz granica iteracji >= 1000 i deriveSecureKey)
    {
        // RFC 6070 Test Vector 2: Password = "password", Salt = "salt", c = 2 -> niedozwolone (< 1000)
        CHECK(Kite::Cipher::deriveKey("password", ByteArray("salt"), 999).isEmpty());
        CHECK(Kite::Cipher::deriveKey("password", ByteArray("salt"), 1000).size() == 32);

        // Wektor testowy PBKDF2-HMAC-SHA256: Password = "password", Salt = "salt", c = 4096, dkLen = 32
        const ByteArray pbkdfSha256 = Kite::Cipher::deriveKey("password", ByteArray("salt"), 4096);
        CHECK(pbkdfSha256.size() == 32);
        CHECK(pbkdfSha256.toHex() == "c5e478d59288c841aa530db6845c4c8d962893a001ce4e11a4963873aa98134a");

        const Kite::SecureByteArray secRfc = Kite::Cipher::deriveSecureKey("password", ByteArray("salt"), 4096);
        CHECK(secRfc.size() == 32 && secRfc.toByteArray() == pbkdfSha256);
        CHECK(Kite::Cipher::deriveSecureKey("", ByteArray("salt"), 4096).isEmpty());
        CHECK(Kite::Cipher::deriveKey("password", ByteArray{}, 4096).isEmpty());
    }

    // 15. Hash::hash overloads, empty/corrupted PublicKey/PrivateKey, Cipher with SecureByteArray
    {
        const ByteArray bData("overload-check");
        const String sData("overload-check");
        CHECK(Hash::hash(bData, Hash::Sha256) == Hash::hash(bData.view(), Hash::Sha256));
        CHECK(Hash::hash(sData, Hash::Sha512) == Hash::hash(sData.view(), Hash::Sha512));

        // Empty PublicKey and empty PrivateKey
        PublicKey nullPub;
        CHECK(nullPub.isNull() && !nullPub.isValid() && nullPub.bitSize() == 0);
        CHECK(nullPub.toDER().isEmpty() && nullPub.toPEM().isEmpty());
        CHECK(nullPub.encrypt(ByteArray("msg")).isEmpty());
        CHECK(!nullPub.verifyMessage(ByteArray("msg"), ByteArray("sig")));

        PrivateKey nullPriv;
        CHECK(nullPriv.isNull() && !nullPriv.isValid() && nullPriv.bitSize() == 0);
        CHECK(nullPriv.toDER().isEmpty() && nullPriv.toPEM().isEmpty());
        CHECK(nullPriv.toPublicKey().isNull());
        CHECK(nullPriv.decrypt(ByteArray("cipher")).isEmpty());
        CHECK(nullPriv.signMessage(ByteArray("msg")).isEmpty());

        // Corrupted DER and PEM inputs
        ConvertResult conv = ConvertResult::ConvertGood;
        PublicKey badPubDer = PublicKey::fromDER(ByteArray("not-a-valid-der"), &conv);
        CHECK(badPubDer.isNull() && conv == ConvertResult::ErrorDecode && !badPubDer.errorString().isEmpty());

        PublicKey badPubPem = PublicKey::fromPEM("-----BEGIN PUBLIC KEY-----\nYWJj\n-----END PUBLIC KEY-----\n", &conv);
        CHECK(badPubPem.isNull() && conv == ConvertResult::ErrorDecode && !badPubPem.errorString().isEmpty());

        PrivateKey badPrivDer = PrivateKey::fromDER(ByteArray("not-a-valid-der"), &conv);
        CHECK(badPrivDer.isNull() && conv == ConvertResult::ErrorDecode && !badPrivDer.errorString().isEmpty());

        PrivateKey badPrivPem = PrivateKey::fromPEM("-----BEGIN PRIVATE KEY-----\nYWJj\n-----END PRIVATE KEY-----\n", {}, &conv);
        CHECK(badPrivPem.isNull() && conv == ConvertResult::ErrorDecode && !badPrivPem.errorString().isEmpty());

        // Attempt to encrypt/decrypt using an Ed25519 key (does not support encrypt/decrypt)
        PrivateKey edKey = PrivateKey::generateEd25519();
        PublicKey edPublic = edKey.toPublicKey();
        CHECK(edPublic.encrypt(ByteArray("data")).isEmpty());
        CHECK(edKey.decrypt(ByteArray("data")).isEmpty());

        // Cipher::encrypt(ByteArrayView, SecureByteArray) i Cipher::decrypt(ByteArrayView, SecureByteArray)
        const Kite::SecureByteArray sKey = Kite::Cipher::generateSecureKey();
        const ByteArray msgBytes("Tekst jawny z SecureByteArray key");
        const ByteArray aadBytes("meta-aad");
        const ByteArray blobFromView = Kite::Cipher::encrypt(
            msgBytes.view(), sKey, Kite::Cipher::ChaCha20Poly1305, aadBytes.view()
        );
        CHECK(!blobFromView.isEmpty());
        bool okSec = false;
        const ByteArray plainFromView = Kite::Cipher::decrypt(
            blobFromView.view(), sKey, Kite::Cipher::ChaCha20Poly1305, aadBytes.view(), &okSec
        );
        CHECK(okSec && plainFromView == msgBytes);

        // Calls with default parameters (result = nullptr, okOut = nullptr) on errors
        CHECK(PublicKey::fromDER(ByteArray{}).isNull());
        CHECK(PublicKey::fromDER(ByteArray("bad")).isNull());
        CHECK(PublicKey::fromPEM(String{}).isNull());
        CHECK(PublicKey::fromPEM("invalid-pem").isNull());
        CHECK(PrivateKey::fromDER(ByteArray{}).isNull());
        CHECK(PrivateKey::fromDER(ByteArray("bad")).isNull());
        CHECK(PrivateKey::fromPEM(String{}).isNull());
        CHECK(PrivateKey::fromPEM("invalid-pem").isNull());

        CHECK(edPublic.encrypt(Kite::SecureByteArray("secret")).isEmpty());
        CHECK(edKey.decryptSecure(ByteArray("bad")).isEmpty());
        CHECK(Kite::Cipher::decrypt(ByteArray("short"), sKey, Kite::Cipher::Aes256Gcm, {}, nullptr).isEmpty());
        CHECK(Kite::Cipher::decrypt(ByteArray("short"), ByteArray("bad-key"), Kite::Cipher::Aes256Gcm, {}, nullptr).isEmpty());
        CHECK(Kite::Cipher::decryptSecure(ByteArray("short"), sKey, Kite::Cipher::Aes256Gcm, {}, nullptr).isEmpty());

        // Signing, verification, and DER/PEM serialization for EC key with default curve and EMSA4_PSS_SHA256
        PrivateKey ecPss = PrivateKey::generateEc();
        PublicKey ecPssPub = ecPss.toPublicKey();
        const ByteArray ecDer = ecPss.toDER();
        const ByteArray ecPubDer = ecPssPub.toDER();
        const String ecPubPem = ecPssPub.toPEM();
        CHECK(!ecDer.isEmpty() && !ecPubDer.isEmpty() && !ecPubPem.isEmpty());
        CHECK(PrivateKey::fromDER(ecDer).isValid());
        CHECK(PublicKey::fromDER(ecPubDer).isValid());
        CHECK(PublicKey::fromPEM(ecPubPem).isValid());

        const ByteArray ecPssSig = ecPss.signMessage(msgBytes, SignatureAlgorithm::EMSA4_PSS_SHA256);
        CHECK(!ecPssSig.isEmpty() && ecPssPub.verifyMessage(msgBytes, ecPssSig, SignatureAlgorithm::EMSA4_PSS_SHA256));

        // PEM without headers (err == 0 path in lastOpenSslError) and cross DER (pub as priv and vice versa)
        CHECK(PublicKey::fromPEM("plain text without pem headers").isNull());
        CHECK(PrivateKey::fromPEM("plain text without pem headers").isNull());
        CHECK(PublicKey::fromDER(ecDer).isNull());
        CHECK(PrivateKey::fromDER(ecPubDer).isNull());

        // Default Hash() constructor, Hash::hash with default algorithm, and deriveSecureKey with invalid inputs
        Hash defaultHash;
        defaultHash.update(ByteArray("test"));
        CHECK(defaultHash.final() == sha256("test"));
        CHECK(Hash::hash(ByteArray("test")) == sha256("test"));
        CHECK(Hash::hash(String("test")) == sha256("test"));
        CHECK(Hash::hash("test") == sha256("test"));

        CHECK(Kite::Cipher::deriveSecureKey("pass", ByteArray{}, 4096).isEmpty());
        CHECK(Kite::Cipher::deriveSecureKey("pass", ByteArray("salt"), 100).isEmpty());

        const Kite::SecureByteArray secMsg("Tajne dane SecureByteArray");
        const ByteArray sealedChaChaSec = Kite::Cipher::encrypt(
            secMsg, sKey, Kite::Cipher::ChaCha20Poly1305, aadBytes.view()
        );
        bool okChaChaSec = false;
        const Kite::SecureByteArray openedChaChaSec = Kite::Cipher::decryptSecure(
            sealedChaChaSec, sKey, Kite::Cipher::ChaCha20Poly1305, aadBytes.view(), &okChaChaSec
        );
        CHECK(okChaChaSec && openedChaChaSec == secMsg);

        // Encrypting and decrypting an empty payload across all RSA schemes
        for (const auto encAlg : {EncryptionAlgorithm::EME_PKCS1_OAEP,
                                  EncryptionAlgorithm::EME_PKCS1_OAEP_SHA256,
                                  EncryptionAlgorithm::EME_PKCS1v15})
        {
            const ByteArray cEmpty = pubFromDer.encrypt(ByteArray{}, encAlg);
            CHECK(!cEmpty.isEmpty());
            CHECK(privFromDer.decrypt(cEmpty, encAlg).isEmpty());
        }

        // EC signatures with default algorithm and empty message, plus unencrypted PEM for EC and Ed25519
        const ByteArray ecDefSig = ecPss.signMessage(ByteArray{});
        CHECK(!ecDefSig.isEmpty() && ecPssPub.verifyMessage(ByteArray{}, ecDefSig));

        const String ecPlainPem = ecPss.toPEM();
        CHECK(PrivateKey::fromPEM(ecPlainPem).isValid());
        const String edPlainPem = edKey.toPEM();
        CHECK(PrivateKey::fromPEM(edPlainPem).isValid());

        // HMAC for MD5 and SHA1 with SecureByteArray and empty PEM blocks
        CHECK(Hash::hmac(Hash::Md5, Kite::SecureByteArray("key"), ByteArray("msg")).size() == 16);
        CHECK(Hash::hmac(Hash::Sha1, Kite::SecureByteArray("key"), ByteArray("msg")).size() == 20);
        CHECK(PublicKey::fromPEM("-----BEGIN PUBLIC KEY-----\n-----END PUBLIC KEY-----\n").isNull());
        CHECK(PrivateKey::fromPEM("-----BEGIN PRIVATE KEY-----\n-----END PRIVATE KEY-----\n").isNull());

        // AES-256-GCM with empty AAD for encrypt and decrypt, and empty plaintext without AAD
        const ByteArray gcmNoAad = Kite::Cipher::encrypt(ByteArray{}, sKey);
        bool okNoAad = false;
        CHECK(Kite::Cipher::decrypt(gcmNoAad, sKey, Kite::Cipher::Aes256Gcm, {}, &okNoAad).isEmpty() && okNoAad);
        CHECK(Kite::Cipher::decrypt(gcmNoAad, sKey).isEmpty());
        CHECK(Kite::Cipher::decryptSecure(gcmNoAad, sKey).isEmpty());

        // EVP_PKEY_encrypt errors (block too long > 256 B for RSA-2048) and EVP_PKEY_decrypt (invalid ciphertext size)
        CHECK(pubFromDer.encrypt(ByteArray(300, 'A'), EncryptionAlgorithm::EME_PKCS1_OAEP).isEmpty());
        CHECK(privFromDer.decrypt(ByteArray(16, 'B'), EncryptionAlgorithm::EME_PKCS1_OAEP).isEmpty());
        CHECK(ecPssPub.encrypt(ByteArray("x")).isEmpty());
        CHECK(ecPss.decrypt(ByteArray("x")).isEmpty());

        // Encrypted PEM with empty password and PrivateKey::generateRsa(2047)
        ConvertResult emptyPassRes = ConvertResult::ConvertGood;
        CHECK(PrivateKey::fromPEM(encryptedPem, {}, &emptyPassRes).isNull() && emptyPassRes != ConvertResult::ConvertGood);
        CHECK(PrivateKey::generateRsa(2047).isNull());

        // 6. X25519 key exchange (ECDH Curve25519): Alice <-> Bob, DER/PEM serialization, and error cases
        PrivateKey alicePriv = PrivateKey::generateX25519();
        PrivateKey bobPriv = PrivateKey::generateX25519();
        CHECK(alicePriv.isValid() && bobPriv.isValid());
        CHECK(alicePriv.bitSize() == 253 || alicePriv.bitSize() == 256);

        PublicKey alicePub = alicePriv.toPublicKey();
        PublicKey bobPub = bobPriv.toPublicKey();
        CHECK(alicePub.isValid() && bobPub.isValid());

        const ByteArray aliceDer = alicePriv.toDER();
        const ByteArray bobPubDer = bobPub.toDER();
        const String bobPem = bobPriv.toPEM("x25519pass");
        const String alicePubPem = alicePub.toPEM();
        CHECK(!aliceDer.isEmpty() && !bobPubDer.isEmpty() && !bobPem.isEmpty() && !alicePubPem.isEmpty());

        PrivateKey aliceRestored = PrivateKey::fromDER(aliceDer);
        PublicKey bobPubRestored = PublicKey::fromDER(bobPubDer);
        PrivateKey bobRestored = PrivateKey::fromPEM(bobPem, "x25519pass");
        PublicKey alicePubRestored = PublicKey::fromPEM(alicePubPem);
        CHECK(aliceRestored.isValid() && bobPubRestored.isValid());
        CHECK(bobRestored.isValid() && alicePubRestored.isValid());

        const ByteArray sharedAlice = aliceRestored.deriveSharedSecret(bobPubRestored);
        const ByteArray sharedBob = bobRestored.deriveSharedSecret(alicePubRestored);
        CHECK(sharedAlice.size() == 32);
        CHECK(sharedAlice == sharedBob);

        const Kite::SecureByteArray secureSharedAlice = alicePriv.deriveSecureSharedSecret(bobPub);
        CHECK(secureSharedAlice.size() == 32);
        CHECK(secureSharedAlice.toByteArray() == sharedAlice);

        // X25519 error handling: empty key, mismatched peer key type (Ed25519 / RSA), signing with X25519 key
        PrivateKey emptyX25519Priv;
        PublicKey emptyX25519Pub;
        CHECK(emptyX25519Priv.deriveSharedSecret(bobPub).isEmpty());
        CHECK(alicePriv.deriveSharedSecret(emptyX25519Pub).isEmpty());
        CHECK(alicePriv.deriveSharedSecret(edPublic).isEmpty());
        CHECK(alicePriv.deriveSharedSecret(pubFromDer).isEmpty());
        CHECK(alicePriv.deriveSecureSharedSecret(edPublic).isEmpty());
        CHECK(alicePriv.signMessage(ByteArray("msg")).isEmpty());
    }

    return 0;
}
