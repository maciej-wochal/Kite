// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "ByteArray.h"
#include "String.h"

#include <openssl/crypto.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <openssl/rsa.h>
#include <openssl/x509.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <utility>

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

        inline EvpPkeyPtr wrapKey(EVP_PKEY* raw)
        {
            if (!raw)
                return nullptr;
            return EvpPkeyPtr(raw, &::EVP_PKEY_free);
        }

        inline String lastOpenSslError()
        {
            const unsigned long err = ::ERR_get_error();
            if (err == 0)
                return {};
            char buf[256]{};
            ::ERR_error_string_n(err, buf, sizeof(buf));
            return String(buf);
        }

        inline const EVP_MD* signatureDigest(SignatureAlgorithm alg) noexcept
        {
            switch (alg)
            {
                case SignatureAlgorithm::EMSA3_SHA256: return ::EVP_sha256();
                case SignatureAlgorithm::EMSA3_SHA512: return ::EVP_sha512();
                case SignatureAlgorithm::EMSA4_PSS_SHA256: return ::EVP_sha256();
                default: return nullptr;
            }
        }

        inline void cleanseString(String& s) noexcept
        {
            if (!s.isEmpty())
            {
                ::OPENSSL_cleanse(s.data(), s.size());
                s.clear();
            }
        }

        inline void cleanseBytes(ByteArray& b) noexcept
        {
            if (!b.isEmpty())
            {
                ::OPENSSL_cleanse(b.data(), b.size());
                b.clear();
            }
        }

        inline bool configurePadding(EVP_PKEY_CTX* ctx, EncryptionAlgorithm alg) noexcept
        {
            if (alg == EncryptionAlgorithm::EME_PKCS1_OAEP)
            {
                if (::EVP_PKEY_CTX_set_rsa_padding(ctx, RSA_PKCS1_OAEP_PADDING) <= 0)
                    return false;
                return ::EVP_PKEY_CTX_set_rsa_oaep_md(ctx, ::EVP_sha1()) > 0;
            }
            if (alg == EncryptionAlgorithm::EME_PKCS1_OAEP_SHA256)
            {
                if (::EVP_PKEY_CTX_set_rsa_padding(ctx, RSA_PKCS1_OAEP_PADDING) <= 0)
                    return false;
                if (::EVP_PKEY_CTX_set_rsa_oaep_md(ctx, ::EVP_sha256()) <= 0)
                    return false;
                return ::EVP_PKEY_CTX_set_rsa_mgf1_md(ctx, ::EVP_sha256()) > 0;
            }
            return ::EVP_PKEY_CTX_set_rsa_padding(ctx, RSA_PKCS1_PADDING) > 0;
        }
    } // namespace CryptoDetail

    /// @brief Cryptographic hashing and HMAC (SHA-256, SHA-512, SHA-1, MD5).
    ///
    /// @code
    /// String hex = Hash::sha256(ByteArrayView("hello")).toHex();
    /// ByteArray mac = Hash::hmacSha256(ByteArrayView("secret"), ByteArrayView("payload"));
    /// @endcode
    class Hash
    {
    public:
        enum Algorithm : int
        {
            Md5 = 0,
            Sha1,
            Sha256,
            Sha512
        };

        explicit Hash(Algorithm alg = Sha256) : algorithm(alg)
        {
            reset();
        }

        ~Hash()
        {
            if (ctx)
                ::EVP_MD_CTX_free(ctx);
        }

        Hash(const Hash&) = delete;
        Hash& operator=(const Hash&) = delete;

        void reset()
        {
            if (ctx)
            {
                ::EVP_MD_CTX_free(ctx);
                ctx = nullptr;
            }
            const EVP_MD* md = resolveMd(algorithm);
            if (!md)
                return;
            ctx = ::EVP_MD_CTX_new();
            if (ctx)
                ::EVP_DigestInit_ex(ctx, md, nullptr);
        }

        void update(const void* data, sizetype size)
        {
            if (ctx && data && size > 0)
                ::EVP_DigestUpdate(ctx, data, size);
        }

        void update(ByteArrayView data)
        {
            update(data.data(), data.size());
        }

        void update(const ByteArray& data)
        {
            update(data.view());
        }

        void update(StringView text)
        {
            update(text.data(), text.size());
        }

        void update(const String& text)
        {
            update(text.view());
        }

        void update(const char* text)
        {
            update(StringView(text));
        }

        ByteArray final()
        {
            if (!ctx)
                return {};
            unsigned char digest[EVP_MAX_MD_SIZE]{};
            unsigned int len = 0;
            if (::EVP_DigestFinal_ex(ctx, digest, &len) != 1)
            {
                ::OPENSSL_cleanse(digest, sizeof(digest));
                return {};
            }
            reset();
            ByteArray res(reinterpret_cast<const char*>(digest), len);
            ::OPENSSL_cleanse(digest, sizeof(digest));
            return res;
        }

        static ByteArray hash(ByteArrayView data, Algorithm alg = Sha256)
        {
            Hash h(alg);
            h.update(data);
            return h.final();
        }

        static ByteArray hash(const ByteArray& data, Algorithm alg = Sha256)
        {
            return hash(data.view(), alg);
        }

        static ByteArray hash(StringView text, Algorithm alg = Sha256)
        {
            Hash h(alg);
            h.update(text);
            return h.final();
        }

        static ByteArray hash(const String& text, Algorithm alg = Sha256)
        {
            return hash(text.view(), alg);
        }

        static ByteArray hash(const char* text, Algorithm alg = Sha256)
        {
            return hash(StringView(text), alg);
        }

        static ByteArray hmac(Algorithm alg, ByteArrayView key, ByteArrayView message)
        {
            const EVP_MD* md = resolveMd(alg);
            if (!md || key.size() > static_cast<sizetype>(std::numeric_limits<int>::max()))
                return {};
            const char* keyPtr = key.data() ? key.data() : "";
            unsigned char out[EVP_MAX_MD_SIZE]{};
            unsigned int len = 0;
            unsigned char* res = ::HMAC(
                md,
                keyPtr,
                static_cast<int>(key.size()),
                reinterpret_cast<const unsigned char*>(message.data()),
                message.size(),
                out,
                &len
            );
            if (!res)
            {
                ::OPENSSL_cleanse(out, sizeof(out));
                return {};
            }
            ByteArray mac(reinterpret_cast<const char*>(out), len);
            ::OPENSSL_cleanse(out, sizeof(out));
            return mac;
        }

        static ByteArray hmac(Algorithm alg, const SecureByteArray& key, ByteArrayView message)
        {
            const EVP_MD* md = resolveMd(alg);
            if (!md || key.size() > static_cast<sizetype>(std::numeric_limits<int>::max()))
                return {};
            unsigned char out[EVP_MAX_MD_SIZE]{};
            unsigned int len = 0;
            unsigned char* res = ::HMAC(
                md,
                key.constData(),
                static_cast<int>(key.size()),
                reinterpret_cast<const unsigned char*>(message.data()),
                message.size(),
                out,
                &len
            );
            if (!res)
            {
                ::OPENSSL_cleanse(out, sizeof(out));
                return {};
            }
            ByteArray mac(reinterpret_cast<const char*>(out), len);
            ::OPENSSL_cleanse(out, sizeof(out));
            return mac;
        }

        static ByteArray hmacSha256(ByteArrayView key, ByteArrayView message)
        {
            return hmac(Sha256, key, message);
        }

    private:
        static const EVP_MD* resolveMd(Algorithm alg) noexcept
        {
            switch (alg)
            {
                case Md5: return ::EVP_md5();
                case Sha1: return ::EVP_sha1();
                case Sha256: return ::EVP_sha256();
                case Sha512: return ::EVP_sha512();
                default: return nullptr;
            }
        }

        Algorithm algorithm;
        EVP_MD_CTX* ctx = nullptr;
    };

    class PublicKey
    {
    public:
        PublicKey() = default;

        bool isNull() const noexcept
        {
            return pkey == nullptr;
        }

        bool isValid() const noexcept
        {
            return pkey != nullptr;
        }

        String errorString() const
        {
            return lastErr;
        }

        int bitSize() const noexcept
        {
            return pkey ? ::EVP_PKEY_bits(pkey.get()) : 0;
        }

        static PublicKey fromDER(ByteArrayView der, ConvertResult* result = nullptr)
        {
            PublicKey out;
            if (der.isEmpty())
            {
                out.lastErr = "Empty DER buffer";
                if (result)
                    *result = ConvertResult::ErrorDecode;
                return out;
            }

            const auto* ptr = reinterpret_cast<const unsigned char*>(der.data());
            EVP_PKEY* raw = ::d2i_PUBKEY(nullptr, &ptr, static_cast<long>(der.size()));
            if (!raw)
            {
                out.lastErr = CryptoDetail::lastOpenSslError();
                if (result)
                    *result = ConvertResult::ErrorDecode;
                return out;
            }

            out.pkey = CryptoDetail::wrapKey(raw);
            if (result)
                *result = ConvertResult::ConvertGood;
            return out;
        }

        static PublicKey fromPEM(StringView pem, ConvertResult* result = nullptr)
        {
            PublicKey out;
            if (pem.isEmpty() || pem.size() > static_cast<sizetype>(std::numeric_limits<int>::max()))
            {
                out.lastErr = pem.isEmpty() ? "Empty PEM string" : "PEM string exceeds maximum size";
                if (result)
                    *result = ConvertResult::ErrorDecode;
                return out;
            }

            BIO* bio = ::BIO_new_mem_buf(pem.data(), static_cast<int>(pem.size()));
            if (!bio)
            {
                out.lastErr = "Failed to allocate BIO";
                if (result)
                    *result = ConvertResult::ErrorDecode;
                return out;
            }

            EVP_PKEY* raw = ::PEM_read_bio_PUBKEY(bio, nullptr, nullptr, nullptr);
            ::BIO_free(bio);
            if (!raw)
            {
                out.lastErr = CryptoDetail::lastOpenSslError();
                if (result)
                    *result = ConvertResult::ErrorDecode;
                return out;
            }

            out.pkey = CryptoDetail::wrapKey(raw);
            if (result)
                *result = ConvertResult::ConvertGood;
            return out;
        }

        ByteArray toDER() const
        {
            if (!pkey)
                return {};

            const int len = ::i2d_PUBKEY(pkey.get(), nullptr);
            if (len <= 0)
                return {};

            ByteArray buf(static_cast<std::size_t>(len), '\0');
            auto* outPtr = reinterpret_cast<unsigned char*>(buf.data());
            if (::i2d_PUBKEY(pkey.get(), &outPtr) != len)
                return {};

            return buf;
        }

        String toPEM() const
        {
            if (!pkey)
                return {};

            BIO* bio = ::BIO_new(::BIO_s_mem());
            if (!bio)
                return {};

            if (::PEM_write_bio_PUBKEY(bio, pkey.get()) != 1)
            {
                ::BIO_free(bio);
                return {};
            }

            BUF_MEM* mem = nullptr;
            ::BIO_get_mem_ptr(bio, &mem);
            String pem(mem->data, mem->length);
            ::BIO_free(bio);
            return pem;
        }

        ByteArray encrypt(
            const SecureByteArray& plainData, EncryptionAlgorithm alg = EncryptionAlgorithm::EME_PKCS1_OAEP_SHA256
        ) const
        {
            return encrypt(ByteArray(plainData.constData(), plainData.size()), alg);
        }

        ByteArray
        encrypt(ByteArrayView plainData, EncryptionAlgorithm alg = EncryptionAlgorithm::EME_PKCS1_OAEP) const
        {
            if (!pkey)
                return {};

            EVP_PKEY_CTX* ctx = ::EVP_PKEY_CTX_new(pkey.get(), nullptr);
            if (!ctx)
                return {};

            if (::EVP_PKEY_encrypt_init(ctx) <= 0 || !CryptoDetail::configurePadding(ctx, alg))
            {
                ::EVP_PKEY_CTX_free(ctx);
                return {};
            }

            sizetype outLen = 0;
            const auto* inPtr = reinterpret_cast<const unsigned char*>(plainData.data());
            if (::EVP_PKEY_encrypt(ctx, nullptr, &outLen, inPtr, plainData.size()) <= 0)
            {
                ::EVP_PKEY_CTX_free(ctx);
                return {};
            }

            ByteArray out(outLen, '\0');
            auto* outPtr = reinterpret_cast<unsigned char*>(out.data());
            if (::EVP_PKEY_encrypt(ctx, outPtr, &outLen, inPtr, plainData.size()) <= 0)
            {
                ::EVP_PKEY_CTX_free(ctx);
                return {};
            }

            ::EVP_PKEY_CTX_free(ctx);
            out.resize(outLen);
            return out;
        }

        bool verifyMessage(
            ByteArrayView message,
            ByteArrayView signature,
            SignatureAlgorithm alg = SignatureAlgorithm::EMSA3_SHA256
        ) const
        {
            if (!pkey || signature.isEmpty())
                return false;

            const bool isEdDsa =
                (::EVP_PKEY_id(pkey.get()) == EVP_PKEY_ED25519 || ::EVP_PKEY_id(pkey.get()) == EVP_PKEY_ED448);
            const EVP_MD* md = isEdDsa ? nullptr : CryptoDetail::signatureDigest(alg);
            if (!isEdDsa && !md)
                return false;

            EVP_MD_CTX* mdCtx = ::EVP_MD_CTX_new();
            if (!mdCtx)
                return false;

            EVP_PKEY_CTX* pkeyCtx = nullptr;
            if (::EVP_DigestVerifyInit(mdCtx, &pkeyCtx, md, nullptr, pkey.get()) <= 0)
            {
                ::EVP_MD_CTX_free(mdCtx);
                return false;
            }

            if (!isEdDsa && alg == SignatureAlgorithm::EMSA4_PSS_SHA256 && ::EVP_PKEY_id(pkey.get()) == EVP_PKEY_RSA)
            {
                ::EVP_PKEY_CTX_set_rsa_padding(pkeyCtx, RSA_PKCS1_PSS_PADDING);
                ::EVP_PKEY_CTX_set_rsa_pss_saltlen(pkeyCtx, RSA_PSS_SALTLEN_DIGEST);
            }

            const int ok = ::EVP_DigestVerify(
                mdCtx,
                reinterpret_cast<const unsigned char*>(signature.data()),
                signature.size(),
                reinterpret_cast<const unsigned char*>(message.data()),
                message.size()
            );

            ::EVP_MD_CTX_free(mdCtx);
            return ok == 1;
        }

    private:
        friend class PrivateKey;
        CryptoDetail::EvpPkeyPtr pkey;
        String lastErr;
    };

    class PrivateKey
    {
    public:
        PrivateKey() = default;

        bool isNull() const noexcept
        {
            return pkey == nullptr;
        }

        bool isValid() const noexcept
        {
            return pkey != nullptr;
        }

        String errorString() const
        {
            return lastErr;
        }

        int bitSize() const noexcept
        {
            return pkey ? ::EVP_PKEY_bits(pkey.get()) : 0;
        }

        static PrivateKey generateRsa(unsigned int bits = 2048)
        {
            PrivateKey out;
            if (bits < 2048u)
            {
                out.lastErr = "RSA key size must be at least 2048 bits";
                return out;
            }
            EVP_PKEY* raw = ::EVP_RSA_gen(bits);
            if (!raw)
            {
                out.lastErr = CryptoDetail::lastOpenSslError();
                return out;
            }
            out.pkey = CryptoDetail::wrapKey(raw);
            return out;
        }

        static PrivateKey generateEc(StringView curveName = "prime256v1")
        {
            PrivateKey out;
            if (curveName.isEmpty())
            {
                out.lastErr = "Curve name cannot be empty";
                return out;
            }
            const String curveStr(curveName);
            EVP_PKEY* raw = ::EVP_EC_gen(curveStr.c_str());
            if (!raw)
            {
                out.lastErr = CryptoDetail::lastOpenSslError();
                return out;
            }
            out.pkey = CryptoDetail::wrapKey(raw);
            return out;
        }

        static PrivateKey generateEd25519()
        {
            PrivateKey out;
            EVP_PKEY_CTX* ctx = ::EVP_PKEY_CTX_new_id(EVP_PKEY_ED25519, nullptr);
            if (!ctx)
            {
                out.lastErr = CryptoDetail::lastOpenSslError();
                return out;
            }
            EVP_PKEY* raw = nullptr;
            if (::EVP_PKEY_keygen_init(ctx) <= 0 || ::EVP_PKEY_keygen(ctx, &raw) <= 0)
            {
                out.lastErr = CryptoDetail::lastOpenSslError();
                ::EVP_PKEY_CTX_free(ctx);
                return out;
            }
            ::EVP_PKEY_CTX_free(ctx);
            out.pkey = CryptoDetail::wrapKey(raw);
            return out;
        }

        static PrivateKey generateX25519()
        {
            PrivateKey out;
            EVP_PKEY_CTX* ctx = ::EVP_PKEY_CTX_new_id(EVP_PKEY_X25519, nullptr);
            if (!ctx)
            {
                out.lastErr = CryptoDetail::lastOpenSslError();
                return out;
            }
            EVP_PKEY* raw = nullptr;
            if (::EVP_PKEY_keygen_init(ctx) <= 0 || ::EVP_PKEY_keygen(ctx, &raw) <= 0)
            {
                out.lastErr = CryptoDetail::lastOpenSslError();
                ::EVP_PKEY_CTX_free(ctx);
                return out;
            }
            ::EVP_PKEY_CTX_free(ctx);
            out.pkey = CryptoDetail::wrapKey(raw);
            return out;
        }

        static PrivateKey fromDER(ByteArrayView der, ConvertResult* result = nullptr)
        {
            PrivateKey out;
            if (der.isEmpty())
            {
                out.lastErr = "Empty DER buffer";
                if (result)
                    *result = ConvertResult::ErrorDecode;
                return out;
            }

            const auto* ptr = reinterpret_cast<const unsigned char*>(der.data());
            EVP_PKEY* raw = ::d2i_AutoPrivateKey(nullptr, &ptr, static_cast<long>(der.size()));
            if (!raw)
            {
                out.lastErr = CryptoDetail::lastOpenSslError();
                if (result)
                    *result = ConvertResult::ErrorDecode;
                return out;
            }

            out.pkey = CryptoDetail::wrapKey(raw);
            if (result)
                *result = ConvertResult::ConvertGood;
            return out;
        }

        static PrivateKey fromPEM(StringView pem, StringView passphrase = {}, ConvertResult* result = nullptr)
        {
            PrivateKey out;
            if (pem.isEmpty() || pem.size() > static_cast<sizetype>(std::numeric_limits<int>::max()))
            {
                out.lastErr = pem.isEmpty() ? "Empty PEM string" : "PEM string exceeds maximum size";
                if (result)
                    *result = ConvertResult::ErrorDecode;
                return out;
            }

            BIO* bio = ::BIO_new_mem_buf(pem.data(), static_cast<int>(pem.size()));
            if (!bio)
            {
                out.lastErr = "Failed to allocate BIO";
                if (result)
                    *result = ConvertResult::ErrorDecode;
                return out;
            }

            String passStr(passphrase);
            void* passUserData = passStr.isEmpty() ? nullptr : static_cast<void*>(&passStr);
            auto passCb = [](char* buf, int size, int /*rwflag*/, void* u) -> int
            {
                if (!u || size <= 0)
                    return 0;
                const auto* p = static_cast<const String*>(u);
                const int len = static_cast<int>(std::min<std::size_t>(p->size(), static_cast<std::size_t>(size)));
                std::memcpy(buf, p->constData(), static_cast<std::size_t>(len));
                return len;
            };

            EVP_PKEY* raw = ::PEM_read_bio_PrivateKey(bio, nullptr, passCb, passUserData);
            ::BIO_free(bio);
            CryptoDetail::cleanseString(passStr);
            if (!raw)
            {
                out.lastErr = CryptoDetail::lastOpenSslError();
                if (result)
                    *result = out.lastErr.contains("bad decrypt") ? ConvertResult::ErrorPassphrase
                                                                  : ConvertResult::ErrorDecode;
                return out;
            }

            out.pkey = CryptoDetail::wrapKey(raw);
            if (result)
                *result = ConvertResult::ConvertGood;
            return out;
        }

        ByteArray toDER() const
        {
            if (!pkey)
                return {};

            const int len = ::i2d_PrivateKey(pkey.get(), nullptr);
            if (len <= 0)
                return {};

            ByteArray der(static_cast<std::size_t>(len), '\0');
            auto* outPtr = reinterpret_cast<unsigned char*>(der.data());
            if (::i2d_PrivateKey(pkey.get(), &outPtr) != len)
            {
                CryptoDetail::cleanseBytes(der);
                return {};
            }

            return der;
        }

        String toPEM(StringView passphrase = {}) const
        {
            if (!pkey)
                return {};

            BIO* bio = ::BIO_new(::BIO_s_mem());
            if (!bio)
                return {};

            int ok = 0;
            if (passphrase.isEmpty())
            {
                ok = ::PEM_write_bio_PrivateKey(bio, pkey.get(), nullptr, nullptr, 0, nullptr, nullptr);
            }
            else
            {
                String pass(passphrase);
                ok = ::PEM_write_bio_PrivateKey(
                    bio,
                    pkey.get(),
                    ::EVP_aes_256_cbc(),
                    reinterpret_cast<const unsigned char*>(pass.constData()),
                    static_cast<int>(pass.size()),
                    nullptr,
                    nullptr
                );
                CryptoDetail::cleanseString(pass);
            }

            if (ok != 1)
            {
                ::BIO_free(bio);
                return {};
            }

            BUF_MEM* mem = nullptr;
            ::BIO_get_mem_ptr(bio, &mem);
            String pem;
            if (mem && mem->data && mem->length > 0)
            {
                pem = String(mem->data, mem->length);
                ::OPENSSL_cleanse(mem->data, mem->length);
            }
            ::BIO_free(bio);
            return pem;
        }

        PublicKey toPublicKey() const
        {
            PublicKey pub;
            if (!pkey)
                return pub;

            const ByteArray der = toPublicDER();
            if (der.isEmpty())
                return pub;
            return PublicKey::fromDER(der);
        }

        ByteArray
        decrypt(ByteArrayView cipherData, EncryptionAlgorithm alg = EncryptionAlgorithm::EME_PKCS1_OAEP) const
        {
            if (!pkey || cipherData.isEmpty())
                return {};

            EVP_PKEY_CTX* ctx = ::EVP_PKEY_CTX_new(pkey.get(), nullptr);
            if (!ctx)
                return {};

            if (::EVP_PKEY_decrypt_init(ctx) <= 0 || !CryptoDetail::configurePadding(ctx, alg))
            {
                ::EVP_PKEY_CTX_free(ctx);
                return {};
            }

            sizetype outLen = 0;
            const auto* inPtr = reinterpret_cast<const unsigned char*>(cipherData.data());
            if (::EVP_PKEY_decrypt(ctx, nullptr, &outLen, inPtr, cipherData.size()) <= 0)
            {
                ::EVP_PKEY_CTX_free(ctx);
                return {};
            }

            ByteArray plain(outLen, '\0');
            auto* outPtr = reinterpret_cast<unsigned char*>(plain.data());
            if (::EVP_PKEY_decrypt(ctx, outPtr, &outLen, inPtr, cipherData.size()) <= 0)
            {
                CryptoDetail::cleanseBytes(plain);
                ::EVP_PKEY_CTX_free(ctx);
                return {};
            }

            ::EVP_PKEY_CTX_free(ctx);
            plain.resize(outLen);
            return plain;
        }

        SecureByteArray decryptSecure(
            ByteArrayView cipherData, EncryptionAlgorithm alg = EncryptionAlgorithm::EME_PKCS1_OAEP_SHA256
        ) const
        {
            ByteArray plain = decrypt(cipherData, alg);
            return SecureByteArray(std::move(plain));
        }

        SecureByteArray toSecureDER() const
        {
            ByteArray der = toDER();
            return SecureByteArray(std::move(der));
        }

        ByteArray deriveSharedSecret(const PublicKey& peerPublicKey) const
        {
            if (!pkey || !peerPublicKey.pkey)
                return {};

            EVP_PKEY_CTX* ctx = ::EVP_PKEY_CTX_new(pkey.get(), nullptr);
            if (!ctx)
                return {};

            if (::EVP_PKEY_derive_init(ctx) <= 0 ||
                ::EVP_PKEY_derive_set_peer(ctx, peerPublicKey.pkey.get()) <= 0)
            {
                ::EVP_PKEY_CTX_free(ctx);
                return {};
            }

            sizetype secretLen = 0;
            if (::EVP_PKEY_derive(ctx, nullptr, &secretLen) <= 0 || secretLen == 0)
            {
                ::EVP_PKEY_CTX_free(ctx);
                return {};
            }

            ByteArray secret(secretLen, '\0');
            auto* outPtr = reinterpret_cast<unsigned char*>(secret.data());
            if (::EVP_PKEY_derive(ctx, outPtr, &secretLen) <= 0)
            {
                CryptoDetail::cleanseBytes(secret);
                ::EVP_PKEY_CTX_free(ctx);
                return {};
            }

            ::EVP_PKEY_CTX_free(ctx);
            secret.resize(secretLen);
            return secret;
        }

        SecureByteArray deriveSecureSharedSecret(const PublicKey& peerPublicKey) const
        {
            ByteArray secret = deriveSharedSecret(peerPublicKey);
            return SecureByteArray(std::move(secret));
        }

        ByteArray signMessage(ByteArrayView message, SignatureAlgorithm alg = SignatureAlgorithm::EMSA3_SHA256) const
        {
            if (!pkey)
                return {};

            const int keyId = ::EVP_PKEY_id(pkey.get());
            if (keyId == EVP_PKEY_X25519 || keyId == EVP_PKEY_X448)
                return {};

            const bool isEdDsa = (keyId == EVP_PKEY_ED25519 || keyId == EVP_PKEY_ED448);
            const EVP_MD* md = isEdDsa ? nullptr : CryptoDetail::signatureDigest(alg);
            if (!isEdDsa && !md)
                return {};

            EVP_MD_CTX* mdCtx = ::EVP_MD_CTX_new();
            if (!mdCtx)
                return {};

            EVP_PKEY_CTX* pkeyCtx = nullptr;
            if (::EVP_DigestSignInit(mdCtx, &pkeyCtx, md, nullptr, pkey.get()) <= 0)
            {
                ::EVP_MD_CTX_free(mdCtx);
                return {};
            }

            if (!isEdDsa && alg == SignatureAlgorithm::EMSA4_PSS_SHA256 && ::EVP_PKEY_id(pkey.get()) == EVP_PKEY_RSA)
            {
                ::EVP_PKEY_CTX_set_rsa_padding(pkeyCtx, RSA_PKCS1_PSS_PADDING);
                ::EVP_PKEY_CTX_set_rsa_pss_saltlen(pkeyCtx, RSA_PSS_SALTLEN_DIGEST);
            }

            sizetype sigLen = 0;
            const auto* msgPtr = reinterpret_cast<const unsigned char*>(message.data());
            if (::EVP_DigestSign(mdCtx, nullptr, &sigLen, msgPtr, message.size()) <= 0)
            {
                ::EVP_MD_CTX_free(mdCtx);
                return {};
            }

            ByteArray sig(sigLen, '\0');
            auto* sigPtr = reinterpret_cast<unsigned char*>(sig.data());
            if (::EVP_DigestSign(mdCtx, sigPtr, &sigLen, msgPtr, message.size()) <= 0)
            {
                ::EVP_MD_CTX_free(mdCtx);
                return {};
            }

            ::EVP_MD_CTX_free(mdCtx);
            sig.resize(sigLen);
            return sig;
        }

    private:
        ByteArray toPublicDER() const
        {
            const int len = ::i2d_PUBKEY(pkey.get(), nullptr);
            if (len <= 0)
                return {};
            ByteArray buf(static_cast<std::size_t>(len), '\0');
            auto* outPtr = reinterpret_cast<unsigned char*>(buf.data());
            if (::i2d_PUBKEY(pkey.get(), &outPtr) != len)
                return {};
            return buf;
        }

        CryptoDetail::EvpPkeyPtr pkey;
        String lastErr;
    };

    namespace Crypto
    {
        inline ByteArray sha256(ByteArrayView data)
        {
            return Hash::hash(data, Hash::Sha256);
        }

        inline ByteArray sha256(const ByteArray& data)
        {
            return Hash::hash(data.view(), Hash::Sha256);
        }

        inline ByteArray sha256(StringView text)
        {
            return Hash::hash(text, Hash::Sha256);
        }

        inline ByteArray sha256(const String& text)
        {
            return Hash::hash(text.view(), Hash::Sha256);
        }

        inline ByteArray sha256(const char* text)
        {
            return Hash::hash(StringView(text), Hash::Sha256);
        }

        inline ByteArray sha512(ByteArrayView data)
        {
            return Hash::hash(data, Hash::Sha512);
        }

        inline ByteArray sha512(const ByteArray& data)
        {
            return Hash::hash(data.view(), Hash::Sha512);
        }

        inline ByteArray sha512(StringView text)
        {
            return Hash::hash(text, Hash::Sha512);
        }

        inline ByteArray sha512(const String& text)
        {
            return Hash::hash(text.view(), Hash::Sha512);
        }

        inline ByteArray sha512(const char* text)
        {
            return Hash::hash(StringView(text), Hash::Sha512);
        }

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

        inline bool constantTimeEquals(ByteArrayView a, ByteArrayView b) noexcept
        {
            if (a.size() != b.size())
                return false;
            if (a.isEmpty())
                return true;
            return ::CRYPTO_memcmp(a.data(), b.data(), a.size()) == 0;
        }

        inline bool constantTimeEquals(const ByteArray& a, const ByteArray& b) noexcept
        {
            return constantTimeEquals(a.view(), b.view());
        }

        inline bool constantTimeEquals(StringView a, StringView b) noexcept
        {
            if (a.size() != b.size())
                return false;
            if (a.isEmpty())
                return true;
            return ::CRYPTO_memcmp(a.data(), b.data(), a.size()) == 0;
        }

        inline ByteArray randomBytes(sizetype count)
        {
            if (count == 0 || count > static_cast<sizetype>(std::numeric_limits<int>::max()))
                return {};
            ByteArray out;
            out.resizeUninitialized(count);
            if (::RAND_bytes(reinterpret_cast<unsigned char*>(out.data()), static_cast<int>(count)) != 1)
            {
                CryptoDetail::cleanseBytes(out);
                return {};
            }
            return out;
        }
    } // namespace Crypto

    /// @brief Authenticated symmetric encryption (AES-256-GCM and ChaCha20-Poly1305) via OpenSSL.
    ///
    /// @code
    /// auto key = Cipher::generateSecureKey();
    /// ByteArray sealed = Cipher::encrypt(ByteArrayView("secret"), key);
    /// SecureByteArray plain = Cipher::decryptSecure(sealed, key);
    /// @endcode
    class Cipher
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

        static ByteArray generateKey()
        {
            return Crypto::randomBytes(kKeySize);
        }

        static SecureByteArray generateSecureKey()
        {
            ByteArray key = Crypto::randomBytes(kKeySize);
            return SecureByteArray(std::move(key));
        }

        static SecureByteArray deriveSecureKey(StringView passphrase, ByteArrayView salt, int iterations = 100000)
        {
            ByteArray key = deriveKey(passphrase, salt, iterations);
            return SecureByteArray(std::move(key));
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
            ByteArray plain = decrypt(sealedBlob, key.toByteArray(), alg, aad, okOut);
            return SecureByteArray(std::move(plain));
        }

        static ByteArray deriveKey(StringView passphrase, ByteArrayView salt, int iterations = 100000)
        {
            if (passphrase.isEmpty() || salt.isEmpty() || iterations < 1000)
                return {};
            ByteArray out(kKeySize, '\0');
            const int rc = ::PKCS5_PBKDF2_HMAC(
                passphrase.data(),
                static_cast<int>(passphrase.size()),
                reinterpret_cast<const unsigned char*>(salt.data()),
                static_cast<int>(salt.size()),
                iterations,
                ::EVP_sha256(),
                static_cast<int>(kKeySize),
                reinterpret_cast<unsigned char*>(out.data())
            );
            if (rc != 1)
            {
                CryptoDetail::cleanseBytes(out);
                return {};
            }
            return out;
        }

        static ByteArray
        encrypt(ByteArrayView plaintext, ByteArrayView key, Algorithm alg = Aes256Gcm, ByteArrayView aad = {})
        {
            if (key.size() != kKeySize ||
                plaintext.size() > static_cast<sizetype>(std::numeric_limits<int>::max() - 64))
                return {};

            const EVP_CIPHER* cipher = resolveCipher(alg);
            if (!cipher)
                return {};

            const ByteArray nonce = Crypto::randomBytes(kNonceSize);
            if (nonce.size() != kNonceSize)
                return {};

            EVP_CIPHER_CTX* ctx = ::EVP_CIPHER_CTX_new();
            if (!ctx)
                return {};

            ByteArray out;
            out.resizeUninitialized(kNonceSize + plaintext.size() + kTagSize);
            std::memcpy(out.data(), nonce.constData(), kNonceSize);

            int len = 0;
            int totalCipherLen = 0;
            bool ok = ::EVP_EncryptInit_ex(ctx, cipher, nullptr, nullptr, nullptr) == 1 &&
                      ::EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_AEAD_SET_IVLEN, static_cast<int>(kNonceSize), nullptr) == 1 &&
                      ::EVP_EncryptInit_ex(
                          ctx,
                          nullptr,
                          nullptr,
                          reinterpret_cast<const unsigned char*>(key.data()),
                          reinterpret_cast<const unsigned char*>(nonce.constData())
                      ) == 1;

            if (ok && !aad.isEmpty())
            {
                ok = ::EVP_EncryptUpdate(
                         ctx,
                         nullptr,
                         &len,
                         reinterpret_cast<const unsigned char*>(aad.data()),
                         static_cast<int>(aad.size())
                     ) == 1;
            }

            if (ok && !plaintext.isEmpty())
            {
                ok = ::EVP_EncryptUpdate(
                         ctx,
                         reinterpret_cast<unsigned char*>(out.data() + kNonceSize),
                         &len,
                         reinterpret_cast<const unsigned char*>(plaintext.data()),
                         static_cast<int>(plaintext.size())
                     ) == 1;
                totalCipherLen += len;
            }

            if (ok)
            {
                ok = ::EVP_EncryptFinal_ex(
                         ctx, reinterpret_cast<unsigned char*>(out.data() + kNonceSize + totalCipherLen), &len
                     ) == 1;
                totalCipherLen += len;
            }

            if (ok)
            {
                ok =
                    ::EVP_CIPHER_CTX_ctrl(
                        ctx, EVP_CTRL_AEAD_GET_TAG, static_cast<int>(kTagSize), out.data() + kNonceSize + totalCipherLen
                    ) == 1;
            }

            ::EVP_CIPHER_CTX_free(ctx);
            if (!ok)
                return {};

            out.resizeUninitialized(kNonceSize + static_cast<std::size_t>(totalCipherLen) + kTagSize);
            return out;
        }

        static ByteArray decrypt(
            ByteArrayView sealedBlob,
            ByteArrayView key,
            Algorithm alg = Aes256Gcm,
            ByteArrayView aad = {},
            bool* okOut = nullptr
        )
        {
            if (okOut)
                *okOut = false;
            if (key.size() != kKeySize || sealedBlob.size() < kNonceSize + kTagSize ||
                sealedBlob.size() > static_cast<sizetype>(std::numeric_limits<int>::max()))
                return {};

            const EVP_CIPHER* cipher = resolveCipher(alg);
            if (!cipher)
                return {};

            const auto* raw = reinterpret_cast<const unsigned char*>(sealedBlob.data());
            const unsigned char* noncePtr = raw;
            const sizetype cipherLen = sealedBlob.size() - kNonceSize - kTagSize;
            const unsigned char* cipherPtr = raw + kNonceSize;
            const unsigned char* tagPtr = raw + kNonceSize + cipherLen;

            EVP_CIPHER_CTX* ctx = ::EVP_CIPHER_CTX_new();
            if (!ctx)
                return {};

            ByteArray plain;
            plain.resizeUninitialized(cipherLen);
            int len = 0;
            int totalPlainLen = 0;

            bool ok = ::EVP_DecryptInit_ex(ctx, cipher, nullptr, nullptr, nullptr) == 1 &&
                      ::EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_AEAD_SET_IVLEN, static_cast<int>(kNonceSize), nullptr) == 1 &&
                      ::EVP_DecryptInit_ex(
                          ctx, nullptr, nullptr, reinterpret_cast<const unsigned char*>(key.data()), noncePtr
                      ) == 1;

            if (ok && !aad.isEmpty())
            {
                ok = ::EVP_DecryptUpdate(
                         ctx,
                         nullptr,
                         &len,
                         reinterpret_cast<const unsigned char*>(aad.data()),
                         static_cast<int>(aad.size())
                     ) == 1;
            }

            if (ok && cipherLen > 0)
            {
                ok = ::EVP_DecryptUpdate(
                         ctx,
                         reinterpret_cast<unsigned char*>(plain.data()),
                         &len,
                         cipherPtr,
                         static_cast<int>(cipherLen)
                     ) == 1;
                totalPlainLen += len;
            }

            if (ok)
            {
                ok = ::EVP_CIPHER_CTX_ctrl(
                         ctx, EVP_CTRL_AEAD_SET_TAG, static_cast<int>(kTagSize), const_cast<unsigned char*>(tagPtr)
                     ) == 1;
            }

            if (ok)
            {
                ok = ::EVP_DecryptFinal_ex(ctx, reinterpret_cast<unsigned char*>(plain.data() + totalPlainLen), &len) ==
                     1;
                totalPlainLen += len;
            }

            ::EVP_CIPHER_CTX_free(ctx);
            if (!ok)
            {
                CryptoDetail::cleanseBytes(plain);
                return {};
            }

            plain.resizeUninitialized(static_cast<std::size_t>(totalPlainLen));
            if (okOut)
                *okOut = true;
            return plain;
        }

    private:
        static const EVP_CIPHER* resolveCipher(Algorithm alg) noexcept
        {
            switch (alg)
            {
                case Aes256Gcm: return ::EVP_aes_256_gcm();
                case ChaCha20Poly1305: return ::EVP_chacha20_poly1305();
                default: return nullptr;
            }
        }
    };
} // namespace Kite
