// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "ByteArray.h"
#include "String.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>

#ifndef KITE_INLINE
#    ifdef KITE_COMPILED_LIB
#        define KITE_INLINE
#    else
#        define KITE_INLINE inline
#    endif
#endif

#ifndef KITE_API
#    if defined(KITE_COMPILED_LIB) && defined(KITE_SHARED_LIB)
#        if defined(_WIN32)
#            ifdef KITE_BUILDING_LIB
#                define KITE_API __declspec(dllexport)
#            else
#                define KITE_API __declspec(dllimport)
#            endif
#        else
#            define KITE_API __attribute__((visibility("default")))
#        endif
#    else
#        define KITE_API
#    endif
#endif

struct evp_pkey_st;
typedef struct evp_pkey_st EVP_PKEY;
struct evp_md_ctx_st;
typedef struct evp_md_ctx_st EVP_MD_CTX;

namespace Kite
{
    enum class ConvertResult
    {
        ConvertGood = 0,
        ErrorDecode,
        ErrorPassphrase,
        ErrorUnsupported
    };

    enum class EncryptionAlgorithm
    {
        EME_PKCS1_OAEP = 0,
        EME_PKCS1v15,
        EME_PKCS1_OAEP_SHA256
    };

    enum class SignatureAlgorithm
    {
        EMSA3_SHA256 = 0,
        EMSA3_SHA512,
        EMSA4_PSS_SHA256
    };

    namespace CryptoDetail
    {
        using EvpPkeyPtr = std::shared_ptr<EVP_PKEY>;

        KITE_API EvpPkeyPtr wrapKey(EVP_PKEY* raw);
        KITE_API String lastOpenSslError();
        KITE_API void cleanseString(String& s) noexcept;
        KITE_API void cleanseBytes(ByteArray& b) noexcept;

        // Helpers for JWT/ECDSA without exposing <openssl/*> in HttpSecurity.h
        KITE_API EvpPkeyPtr loadPublicKeyPemWithType(StringView pem, int* outBaseId) noexcept;
        KITE_API EvpPkeyPtr loadPrivateKeyPemWithType(StringView pem, StringView passphrase, int* outBaseId) noexcept;
        KITE_API bool isRsaKeyType(int baseId) noexcept;
        KITE_API bool isEcKeyType(int baseId) noexcept;
        KITE_API ByteArray signSha256Raw(const EvpPkeyPtr& key, ByteArrayView data);
        KITE_API bool verifySha256Raw(const EvpPkeyPtr& key, ByteArrayView data, ByteArrayView signature);
        KITE_API ByteArray ecdsaDerToJose(ByteArrayView derSig, sizetype coordSize = 32);
        KITE_API ByteArray ecdsaJoseToDer(ByteArrayView joseSig, sizetype coordSize = 32);
    } // namespace CryptoDetail

    /// @brief Cryptographic hashing and HMAC (SHA-256, SHA-512, SHA-1, MD5).
    class KITE_API Hash
    {
    public:
        enum Algorithm : int
        {
            Md5 = 0,
            Sha1,
            Sha256,
            Sha512
        };

        explicit Hash(Algorithm alg = Sha256);
        ~Hash();

        Hash(const Hash&) = delete;
        Hash& operator=(const Hash&) = delete;

        void reset();
        void update(const void* data, sizetype size);
        void update(ByteArrayView data) { update(data.data(), data.size()); }
        void update(const ByteArray& data) { update(data.view()); }
        void update(StringView text) { update(text.data(), text.size()); }
        void update(const String& text) { update(text.view()); }
        void update(const char* text) { update(StringView(text)); }

        ByteArray final();

        static ByteArray hash(ByteArrayView data, Algorithm alg = Sha256);
        static ByteArray hash(const ByteArray& data, Algorithm alg = Sha256) { return hash(data.view(), alg); }
        static ByteArray hash(StringView text, Algorithm alg = Sha256)
        {
            return hash(ByteArrayView(text.data(), text.size()), alg);
        }
        static ByteArray hash(const String& text, Algorithm alg = Sha256) { return hash(text.view(), alg); }
        static ByteArray hash(const char* text, Algorithm alg = Sha256) { return hash(StringView(text), alg); }

        static ByteArray hmac(Algorithm alg, ByteArrayView key, ByteArrayView message);
        static ByteArray hmac(Algorithm alg, const SecureByteArray& key, ByteArrayView message);
        static ByteArray hmacSha256(ByteArrayView key, ByteArrayView message) { return hmac(Sha256, key, message); }

    private:
        Algorithm algorithm;
        EVP_MD_CTX* ctx = nullptr;
    };
    class KITE_API PublicKey
    {
    public:
        PublicKey() = default;

        bool isNull() const noexcept { return pkey == nullptr; }
        bool isValid() const noexcept { return pkey != nullptr; }
        String errorString() const { return lastErr; }
        int bitSize() const noexcept;

        static PublicKey fromDER(ByteArrayView der, ConvertResult* result = nullptr);
        static PublicKey fromPEM(StringView pem, ConvertResult* result = nullptr);

        ByteArray toDER() const;
        String toPEM() const;

        ByteArray encrypt(
            const SecureByteArray& plainData, EncryptionAlgorithm alg = EncryptionAlgorithm::EME_PKCS1_OAEP_SHA256
        ) const;
        ByteArray encrypt(ByteArrayView plainData, EncryptionAlgorithm alg = EncryptionAlgorithm::EME_PKCS1_OAEP) const;

        bool verifyMessage(
            ByteArrayView message,
            ByteArrayView signature,
            SignatureAlgorithm alg = SignatureAlgorithm::EMSA3_SHA256
        ) const;

    private:
        friend class PrivateKey;
        CryptoDetail::EvpPkeyPtr pkey;
        String lastErr;
    };

    class KITE_API PrivateKey
    {
    public:
        PrivateKey() = default;

        bool isNull() const noexcept { return pkey == nullptr; }
        bool isValid() const noexcept { return pkey != nullptr; }
        String errorString() const { return lastErr; }
        int bitSize() const noexcept;

        static PrivateKey generateRsa(unsigned int bits = 2048);
        static PrivateKey generateEc(StringView curveName = "prime256v1");
        static PrivateKey generateEd25519();
        static PrivateKey generateX25519();
        static PrivateKey fromDER(ByteArrayView der, ConvertResult* result = nullptr);
        static PrivateKey fromPEM(StringView pem, StringView passphrase = {}, ConvertResult* result = nullptr);

        ByteArray toDER() const;
        String toPEM(StringView passphrase = {}) const;
        PublicKey toPublicKey() const;

        ByteArray decrypt(ByteArrayView cipherData, EncryptionAlgorithm alg = EncryptionAlgorithm::EME_PKCS1_OAEP) const;
        SecureByteArray decryptSecure(
            ByteArrayView cipherData, EncryptionAlgorithm alg = EncryptionAlgorithm::EME_PKCS1_OAEP_SHA256
        ) const;
        SecureByteArray toSecureDER() const;

        ByteArray deriveSharedSecret(const PublicKey& peerPublicKey) const;
        SecureByteArray deriveSecureSharedSecret(const PublicKey& peerPublicKey) const;

        ByteArray signMessage(ByteArrayView message, SignatureAlgorithm alg = SignatureAlgorithm::EMSA3_SHA256) const;

    private:
        ByteArray toPublicDER() const;

        CryptoDetail::EvpPkeyPtr pkey;
        String lastErr;
    };

    namespace Crypto
    {
        inline ByteArray sha256(ByteArrayView data) { return Hash::hash(data, Hash::Sha256); }
        inline ByteArray sha256(const ByteArray& data) { return Hash::hash(data.view(), Hash::Sha256); }
        inline ByteArray sha256(StringView text) { return Hash::hash(text, Hash::Sha256); }
        inline ByteArray sha256(const String& text) { return Hash::hash(text.view(), Hash::Sha256); }
        inline ByteArray sha256(const char* text) { return Hash::hash(StringView(text), Hash::Sha256); }

        inline ByteArray sha512(ByteArrayView data) { return Hash::hash(data, Hash::Sha512); }
        inline ByteArray sha512(const ByteArray& data) { return Hash::hash(data.view(), Hash::Sha512); }
        inline ByteArray sha512(StringView text) { return Hash::hash(text, Hash::Sha512); }
        inline ByteArray sha512(const String& text) { return Hash::hash(text.view(), Hash::Sha512); }
        inline ByteArray sha512(const char* text) { return Hash::hash(StringView(text), Hash::Sha512); }

        inline ByteArray hmac(Hash::Algorithm alg, ByteArrayView key, ByteArrayView message)
        {
            return Hash::hmac(alg, key, message);
        }
        inline ByteArray hmac(Hash::Algorithm alg, const SecureByteArray& key, ByteArrayView message)
        {
            return Hash::hmac(alg, key, message);
        }
        inline ByteArray hmacSha256(ByteArrayView key, ByteArrayView message)
        {
            return Hash::hmacSha256(key, message);
        }

        KITE_API bool constantTimeEquals(ByteArrayView a, ByteArrayView b) noexcept;
        inline bool constantTimeEquals(const ByteArray& a, const ByteArray& b) noexcept
        {
            return constantTimeEquals(a.view(), b.view());
        }
        KITE_API bool constantTimeEquals(StringView a, StringView b) noexcept;

        KITE_API ByteArray randomBytes(sizetype count);
    } // namespace Crypto

    /// @brief Authenticated symmetric encryption (AES-256-GCM and ChaCha20-Poly1305) via OpenSSL.
    class KITE_API Cipher
    {
    public:
        enum Algorithm : int
        {
            Aes256Gcm = 0,
            ChaCha20Poly1305
        };

        static constexpr sizetype kKeySize = 32;
        static constexpr sizetype kNonceSize = 12;
        static constexpr sizetype kTagSize = 16;

        static ByteArray generateKey() { return Crypto::randomBytes(kKeySize); }
        static SecureByteArray generateSecureKey() { return SecureByteArray(Crypto::randomBytes(kKeySize)); }
        static SecureByteArray deriveSecureKey(StringView passphrase, ByteArrayView salt, int iterations = 100000)
        {
            return SecureByteArray(deriveKey(passphrase, salt, iterations));
        }

        static ByteArray encrypt(
            ByteArrayView plaintext, const SecureByteArray& key, Algorithm alg = Aes256Gcm, ByteArrayView aad = {}
        )
        {
            return encrypt(plaintext, key.toByteArray(), alg, aad);
        }
        static ByteArray encrypt(
            const SecureByteArray& plaintext,
            const SecureByteArray& key,
            Algorithm alg = Aes256Gcm,
            ByteArrayView aad = {}
        )
        {
            return encrypt(plaintext.toByteArray(), key.toByteArray(), alg, aad);
        }
        static ByteArray decrypt(
            ByteArrayView sealedBlob,
            const SecureByteArray& key,
            Algorithm alg = Aes256Gcm,
            ByteArrayView aad = {},
            bool* okOut = nullptr
        )
        {
            return decrypt(sealedBlob, key.toByteArray(), alg, aad, okOut);
        }
        static SecureByteArray decryptSecure(
            ByteArrayView sealedBlob,
            const SecureByteArray& key,
            Algorithm alg = Aes256Gcm,
            ByteArrayView aad = {},
            bool* okOut = nullptr
        )
        {
            return SecureByteArray(decrypt(sealedBlob, key.toByteArray(), alg, aad, okOut));
        }

        static ByteArray deriveKey(StringView passphrase, ByteArrayView salt, int iterations = 100000);
        static ByteArray
        encrypt(ByteArrayView plaintext, ByteArrayView key, Algorithm alg = Aes256Gcm, ByteArrayView aad = {});
        static ByteArray decrypt(
            ByteArrayView sealedBlob,
            ByteArrayView key,
            Algorithm alg = Aes256Gcm,
            ByteArrayView aad = {},
            bool* okOut = nullptr
        );
    };
} // namespace Kite

#ifndef KITE_COMPILED_LIB
#    include "Crypto.ipp"
#endif
