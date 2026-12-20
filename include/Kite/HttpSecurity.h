// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "ByteArray.h"
#include "Containers.h"
#include "DateTime.h"
#include "File.h"
#include "Json.h"
#include "Network.h"
#include "String.h"
#include "Thread.h"
#include "Timer.h"

#if !defined(_WIN32)
#include <dlfcn.h>
#endif

#ifdef KITE_ENABLE_SSL
#include "Crypto.h"
#endif

namespace Kite
{
    /// @brief IPv4/IPv6 CIDR access control list (nginx allow/deny compatible).
    class AccessControlList
    {
    public:
        enum class Action
        {
            Allow,
            Deny
        };

        struct Rule
        {
            Action action = Action::Allow;
            bool isIpv6 = false;
            bool matchAll = false;
            Array<uint8, 16> network{};
            int prefixLen = 0;
        };

        void clear()
        {
            MutexLocker lock(mutex);
            rules.clear();
        }

        bool addRule(Action action, StringView spec)
        {
            const String trimmed = spec.trimmed().toString();
            if (trimmed.isEmpty())
                return false;

            Rule rule;
            rule.action = action;

            if (trimmed == "all")
            {
                rule.matchAll = true;
                MutexLocker lock(mutex);
                rules.append(rule);
                return true;
            }

            String ipPart = trimmed;
            int prefix = -1;
            const auto slash = trimmed.view().splitOnce('/');
            if (slash)
            {
                ipPart = slash.first.trimmed().toString();
                bool ok = false;
                prefix = slash.second.trimmed().toString().toInt(&ok);
                if (!ok || prefix < 0)
                    return false;
            }

            if (ipPart.contains(':'))
            {
                if (!parseIpv6(ipPart.view(), rule.network))
                    return false;
                rule.isIpv6 = true;
                rule.prefixLen = (prefix < 0) ? 128 : std::min(prefix, 128);
                applyMask(rule.network, rule.prefixLen);
            }
            else
            {
                uint32_t addr = 0;
                if (!parseIpv4(ipPart.view(), addr))
                    return false;
                rule.isIpv6 = false;
                rule.prefixLen = (prefix < 0) ? 32 : std::min(prefix, 32);
                const uint32_t mask = (rule.prefixLen == 0) ? 0u : (~0u << (32 - rule.prefixLen));
                addr &= mask;
                rule.network[0] = static_cast<uint8_t>((addr >> 24) & 0xFFu);
                rule.network[1] = static_cast<uint8_t>((addr >> 16) & 0xFFu);
                rule.network[2] = static_cast<uint8_t>((addr >> 8) & 0xFFu);
                rule.network[3] = static_cast<uint8_t>(addr & 0xFFu);
            }

            MutexLocker lock(mutex);
            rules.append(rule);
            return true;
        }

        bool isAllowed(StringView ipAddress, Action defaultAction = Action::Allow) const
        {
            String ip = ipAddress.trimmed().toString();
            if (ip.startsWith("::ffff:"))
                ip = ip.sliced(7);

            bool isIpv6 = false;
            Array<uint8, 16> addrBytes{};

            if (ip.contains(':'))
            {
                if (!parseIpv6(ip.view(), addrBytes))
                    return defaultAction == Action::Allow;
                isIpv6 = true;
            }
            else
            {
                uint32_t v4 = 0;
                if (!parseIpv4(ip.view(), v4))
                    return defaultAction == Action::Allow;
                addrBytes[0] = static_cast<uint8_t>((v4 >> 24) & 0xFFu);
                addrBytes[1] = static_cast<uint8_t>((v4 >> 16) & 0xFFu);
                addrBytes[2] = static_cast<uint8_t>((v4 >> 8) & 0xFFu);
                addrBytes[3] = static_cast<uint8_t>(v4 & 0xFFu);
            }

            MutexLocker lock(mutex);
            for (const auto& rule : rules)
            {
                if (rule.matchAll)
                    return rule.action == Action::Allow;
                if (rule.isIpv6 != isIpv6)
                    continue;
                if (matchesPrefix(addrBytes, rule.network, rule.prefixLen))
                    return rule.action == Action::Allow;
            }
            return defaultAction == Action::Allow;
        }

        bool isEmpty() const
        {
            MutexLocker lock(mutex);
            return rules.isEmpty();
        }
    private:
        static bool parseIpv4(StringView s, uint32_t& out) noexcept
        {
            uint32_t acc = 0;
            int parts = 0;
            StringView rest = s;
            while (!rest.isEmpty() && parts < 4)
            {
                const auto cut = rest.splitOnce('.');
                const StringView part = cut ? cut.first : rest;
                if (part.isEmpty() || part.size() > 3)
                    return false;
                uint32_t octet = 0;
                for (sizetype i = 0; i < part.size(); ++i)
                {
                    const char c = part[i];
                    if (c < '0' || c > '9')
                        return false;
                    octet = octet * 10u + static_cast<uint32_t>(c - '0');
                }
                if (octet > 255u)
                    return false;
                acc = (acc << 8) | octet;
                ++parts;
                if (!cut)
                    break;
                rest = cut.second;
            }
            if (parts != 4)
                return false;
            out = acc;
            return true;
        }

        static bool parseIpv6(StringView s, Array<uint8, 16>& out) noexcept
        {
            out.fill(0);
            Detail::ensureNetworkInitialized();
            const String str = s.trimmed().toString();
            struct in6_addr addr6{};
            if (::inet_pton(AF_INET6, str.c_str(), &addr6) != 1)
                return false;
            std::memcpy(out.data(), &addr6, 16);
            return true;
        }

        static void applyMask(Array<uint8, 16>& bytes, int prefixLen) noexcept
        {
            int rem = prefixLen;
            for (int i = 0; i < 16; ++i)
            {
                if (rem <= 0)
                    bytes[static_cast<sizetype>(i)] = 0;
                else if (rem < 8)
                {
                    const uint8 mask = static_cast<uint8>(0xFFu << (8 - rem));
                    bytes[static_cast<sizetype>(i)] &= mask;
                    rem = 0;
                }
                else
                    rem -= 8;
            }
        }

        static bool matchesPrefix(const Array<uint8, 16>& addr, const Array<uint8, 16>& net, int prefixLen) noexcept
        {
            int rem = prefixLen;
            for (int i = 0; i < 16 && rem > 0; ++i)
            {
                const auto idx = static_cast<sizetype>(i);
                if (rem >= 8)
                {
                    if (addr[idx] != net[idx])
                        return false;
                    rem -= 8;
                }
                else
                {
                    const uint8 mask = static_cast<uint8>(0xFFu << (8 - rem));
                    return (addr[idx] & mask) == (net[idx] & mask);
                }
            }
            return true;
        }

        mutable Mutex mutex;
        List<Rule> rules;
    };

    /// @brief Per-key leaky bucket rate limiter (nginx limit_req_zone compatible -> 429).
    class LeakyBucketRateLimiter
    {
    public:
        LeakyBucketRateLimiter(double requestsPerSecond = 20.0, double burstCapacity = 40.0) noexcept
            : ratePerSec(requestsPerSecond > 0.1 ? requestsPerSecond : 0.1)
            , capacity(burstCapacity > 1.0 ? burstCapacity : 1.0)
        {
        }

        void configure(double requestsPerSecond, double burstCapacity)
        {
            MutexLocker lock(mutex);
            ratePerSec = requestsPerSecond > 0.1 ? requestsPerSecond : 0.1;
            capacity = burstCapacity > 1.0 ? burstCapacity : 1.0;
        }

        bool allow(StringView key, int* retryAfterSecondsOut = nullptr)
        {
            const String k = key.trimmed().isEmpty() ? String("unknown") : key.trimmed().toString();

            MutexLocker lock(mutex);
            auto it = buckets.find(k);
            if (it == buckets.end())
            {
                Bucket b;
                b.water = 1.0;
                b.timer.start();
                buckets.insert(k, b);
                if (retryAfterSecondsOut)
                    *retryAfterSecondsOut = 0;
                return true;
            }

            Bucket& b = it->second;
            const int64 elapsedMs = b.timer.elapsed();
            if (elapsedMs > 0)
            {
                const double drained = (static_cast<double>(elapsedMs) / 1000.0) * ratePerSec;
                b.water = (b.water > drained) ? (b.water - drained) : 0.0;
                b.timer.restart();
            }

            if (b.water + 1.0 <= capacity)
            {
                b.water += 1.0;
                if (retryAfterSecondsOut)
                    *retryAfterSecondsOut = 0;
                return true;
            }

            if (retryAfterSecondsOut)
            {
                const double excess = (b.water + 1.0) - capacity;
                const int waitSec = static_cast<int>((excess / ratePerSec) + 0.999);
                *retryAfterSecondsOut = waitSec > 1 ? waitSec : 1;
            }
            return false;
        }

    private:
        struct Bucket
        {
            double water = 0.0;
            ElapsedTimer timer;
        };

        Mutex mutex;
        double ratePerSec = 20.0;
        double capacity = 40.0;
        HashMap<String, Bucket> buckets;
    };

#ifdef KITE_ENABLE_SSL
    /// @brief Verifies HTTP Basic credentials against an nginx-compatible .htpasswd file using constant-time comparison.
    class HtpasswdVerifier
    {
    public:
        void clear()
        {
            MutexLocker lock(mutex);
            entries.clear();
        }

        bool loadFromFile(StringView filePath)
        {
            File f(filePath);
            if (!f.open(File::ReadOnly))
                return false;
            String raw;
            f.readAll(raw);
            f.close();
            const bool ok = parseContent(raw.view());
            CryptoDetail::cleanseString(raw);
            return ok;
        }

        bool parseContent(StringView content)
        {
            HashMap<String, String> parsed;
            sizetype start = 0;
            while (start <= content.size())
            {
                const sizetype nl = content.indexOf('\n', start);
                StringView line = (nl == StringView::npos) ? content.sliced(start) : content.sliced(start, nl - start);
                line = line.trimmed();
                if (!line.isEmpty() && !line.startsWith("#"))
                {
                    const auto colon = line.splitOnce(':');
                    if (colon && !colon.first.trimmed().isEmpty() && !colon.second.trimmed().isEmpty())
                        parsed.insert(colon.first.trimmed().toString(), colon.second.trimmed().toString());
                }
                if (nl == StringView::npos)
                    break;
                start = nl + 1;
            }
            MutexLocker lock(mutex);
            entries = std::move(parsed);
            return !entries.isEmpty();
        }

        bool isEmpty() const
        {
            MutexLocker lock(mutex);
            return entries.isEmpty();
        }

        bool verifyCredentials(StringView username, StringView password) const
        {
            String storedHash;
            {
                MutexLocker lock(mutex);
                auto it = entries.find(username.toString());
                if (it == entries.end())
                    return false;
                storedHash = it->second;
            }
            return verifyStoredPassword(password, storedHash.view());
        }

        bool verifyAuthorizationHeader(StringView authHeader, String* outUsername = nullptr) const
        {
            const StringView trimmed = authHeader.trimmed();
            if (trimmed.size() < 7 || !startsWithIgnoreCase(trimmed, "Basic "))
                return false;

            const StringView b64Part = trimmed.sliced(6).trimmed();
            ByteArray decoded = ByteArray::fromBase64(b64Part);
            if (decoded.isEmpty())
                return false;

            const StringView pairView = decoded.toStringView();
            const auto colon = pairView.splitOnce(':');
            if (!colon || colon.first.isEmpty())
            {
                CryptoDetail::cleanseBytes(decoded);
                return false;
            }

            const String user = colon.first.toString();
            const bool ok = verifyCredentials(colon.first, colon.second);
            CryptoDetail::cleanseBytes(decoded);
            if (ok && outUsername)
                *outUsername = user;
            return ok;
        }

    private:
        static bool startsWithIgnoreCase(StringView text, StringView prefix) noexcept
        {
            if (text.size() < prefix.size())
                return false;
            for (sizetype i = 0; i < prefix.size(); ++i)
            {
                char a = text[i];
                char b = prefix[i];
                if (a >= 'A' && a <= 'Z')
                    a = static_cast<char>(a + ('a' - 'A'));
                if (b >= 'A' && b <= 'Z')
                    b = static_cast<char>(b + ('a' - 'A'));
                if (a != b)
                    return false;
            }
            return true;
        }

        static bool constantTimeEquals(ByteArrayView a, ByteArrayView b) noexcept
        {
            if (a.size() != b.size() || a.isEmpty())
                return false;
#ifdef KITE_ENABLE_SSL
            return Crypto::constantTimeEquals(a, b);
#else
            volatile unsigned char diff = 0;
            for (sizetype i = 0; i < a.size(); ++i)
                diff |= static_cast<unsigned char>(a[i]) ^ static_cast<unsigned char>(b[i]);
            return diff == 0;
#endif
        }

        static bool verifyPosixCrypt(StringView password, StringView storedHash) noexcept
        {
#if !defined(_WIN32)
            struct CryptDataCompat
            {
                char keysched[16 * 8];
                char sb0[32768];
                char sb1[32768];
                char sb2[32768];
                char sb3[32768];
                char crypt_3_buf[14];
                char current_salt[2];
                long int current_saltbits;
                int direction;
                int initialized;
            };
            using CryptRFn = char* (*)(const char*, const char*, void*);
            static CryptRFn fn = []() -> CryptRFn {
                void* handle = ::dlopen("libcrypt.so.1", RTLD_LAZY);
                if (!handle)
                    handle = ::dlopen("libcrypt.so", RTLD_LAZY);
                if (!handle)
                    handle = ::dlopen(nullptr, RTLD_LAZY);
                if (!handle)
                    return nullptr;
                return reinterpret_cast<CryptRFn>(::dlsym(handle, "crypt_r"));
            }();
            if (!fn)
                return false;

            String passStr(password);
            String saltStr(storedHash);
            auto buf = std::make_unique<CryptDataCompat>();
            std::memset(buf.get(), 0, sizeof(CryptDataCompat));
            const char* out = fn(passStr.c_str(), saltStr.c_str(), buf.get());
            CryptoDetail::cleanseString(passStr);
            if (!out)
                return false;
            const StringView outView(out);
            return constantTimeEquals(
                ByteArrayView(outView.data(), outView.size()),
                ByteArrayView(storedHash.data(), storedHash.size())
            );
#else
            (void)password;
            (void)storedHash;
            return false;
#endif
        }

        static bool verifyStoredPassword(StringView password, StringView storedHash)
        {
            if (storedHash.startsWith("$2y$") || storedHash.startsWith("$2b$") || storedHash.startsWith("$2a$"))
                return verifyPosixCrypt(password, storedHash);

            if (storedHash.startsWith("{SSHA256}"))
            {
                const StringView b64 = storedHash.sliced(9);
                const ByteArray raw = ByteArray::fromBase64(b64);
                if (raw.size() <= 32)
                    return false;
                const ByteArrayView expectedDigest = raw.view().sliced(0, 32);
                const ByteArrayView salt = raw.view().sliced(32);
                Hash h(Hash::Sha256);
                h.update(password);
                h.update(salt);
                const ByteArray computed = h.final();
                return constantTimeEquals(computed.view(), expectedDigest);
            }

            if (storedHash.startsWith("{SHA256}"))
            {
                const StringView b64 = storedHash.sliced(8);
                const ByteArray expected = ByteArray::fromBase64(b64);
                const ByteArray computed = Hash::hash(ByteArrayView(password.data(), password.size()), Hash::Sha256);
                return constantTimeEquals(computed.view(), expected.view());
            }

            if (storedHash.startsWith("{SHA}"))
            {
                const StringView b64 = storedHash.sliced(5);
                const ByteArray expected = ByteArray::fromBase64(b64);
                const ByteArray computed = Hash::hash(ByteArrayView(password.data(), password.size()), Hash::Sha1);
                return constantTimeEquals(computed.view(), expected.view());
            }

            return constantTimeEquals(
                ByteArrayView(password.data(), password.size()),
                ByteArrayView(storedHash.data(), storedHash.size())
            );
        }

        mutable Mutex mutex;
        HashMap<String, String> entries;
    };

    enum class JwtAlgorithm
    {
        HS256 = 0,
        RS256,
        ES256
    };

    namespace JwtDetail
    {
        inline String encodeBase64Url(ByteArrayView raw)
        {
            const String b64 = ByteArray(raw).toBase64();
            String out;
            out.reserve(b64.size());
            for (sizetype i = 0; i < b64.size(); ++i)
            {
                const char c = b64[i];
                if (c == '+')
                    out.append('-');
                else if (c == '/')
                    out.append('_');
                else if (c != '=')
                    out.append(c);
            }
            return out;
        }

        inline ByteArray decodeBase64Url(StringView b64Url)
        {
            String stdB64;
            stdB64.reserve(b64Url.size() + 4);
            for (sizetype i = 0; i < b64Url.size(); ++i)
            {
                const char c = b64Url[i];
                if (c == '-')
                    stdB64.append('+');
                else if (c == '_')
                    stdB64.append('/');
                else
                    stdB64.append(c);
            }
            while ((stdB64.size() % 4) != 0)
                stdB64.append('=');
            return ByteArray::fromBase64(stdB64.view());
        }

        inline ByteArray ecdsaDerToJose(ByteArrayView derSig, sizetype coordSize = 32)
        {
            return CryptoDetail::ecdsaDerToJose(derSig, coordSize);
        }

        inline ByteArray ecdsaJoseToDer(ByteArrayView joseSig, sizetype coordSize = 32)
        {
            return CryptoDetail::ecdsaJoseToDer(joseSig, coordSize);
        }
    } // namespace JwtDetail

    /// @brief Verifies RFC 7519 Bearer JWT tokens (HS256, RS256, ES256) with strict algorithm enforcement and exp/nbf/iss checks.
    class JwtVerifier
    {
    public:
        void configure(StringView secretKey, StringView expectedIssuer = {})
        {
            MutexLocker lock(mutex);
            expectedAlg = JwtAlgorithm::HS256;
            secret = secretKey.toString();
            publicKey.reset();
            issuer = expectedIssuer.toString();
        }

        bool loadSecretFromFile(StringView filePath, StringView expectedIssuer = {})
        {
            File f(filePath);
            if (!f.open(File::ReadOnly))
                return false;
            String raw;
            f.readAll(raw);
            f.close();
            const StringView trimmed = raw.view().trimmed();
            if (trimmed.isEmpty())
            {
                CryptoDetail::cleanseString(raw);
                return false;
            }
            configure(trimmed, expectedIssuer);
            CryptoDetail::cleanseString(raw);
            return true;
        }

        bool configurePublicKeyPem(StringView publicKeyPem, StringView expectedIssuer = {})
        {
            int baseId = 0;
            auto loaded = CryptoDetail::loadPublicKeyPemWithType(publicKeyPem, &baseId);
            if (!loaded)
                return false;

            JwtAlgorithm detectedAlg = JwtAlgorithm::RS256;
            if (CryptoDetail::isRsaKeyType(baseId))
                detectedAlg = JwtAlgorithm::RS256;
            else if (CryptoDetail::isEcKeyType(baseId))
                detectedAlg = JwtAlgorithm::ES256;
            else
                return false;

            MutexLocker lock(mutex);
            expectedAlg = detectedAlg;
            secret.clear();
            publicKey = std::move(loaded);
            issuer = expectedIssuer.toString();
            return true;
        }

        bool loadPublicKeyFromFile(StringView filePath, StringView expectedIssuer = {})
        {
            File f(filePath);
            if (!f.open(File::ReadOnly))
                return false;
            String pem;
            f.readAll(pem);
            f.close();
            return configurePublicKeyPem(pem.view(), expectedIssuer);
        }

        bool isConfigured() const
        {
            MutexLocker lock(mutex);
            return (expectedAlg == JwtAlgorithm::HS256) ? !secret.isEmpty() : (publicKey != nullptr);
        }

        bool verifyToken(
            StringView jwtToken,
            String* outSubject = nullptr,
            JsonObject* outClaims = nullptr
        ) const
        {
            JwtAlgorithm algCopy = JwtAlgorithm::HS256;
            String secretCopy;
            CryptoDetail::EvpPkeyPtr pubKeyCopy;
            String issuerCopy;
            {
                MutexLocker lock(mutex);
                algCopy = expectedAlg;
                secretCopy = secret;
                pubKeyCopy = publicKey;
                issuerCopy = issuer;
            }

            const auto dot1 = jwtToken.splitOnce('.');
            if (!dot1 || dot1.first.isEmpty())
                return false;
            const auto dot2 = dot1.second.splitOnce('.');
            if (!dot2 || dot2.first.isEmpty() || dot2.second.isEmpty() || dot2.second.contains('.'))
                return false;

            const StringView headerB64 = dot1.first;
            const StringView payloadB64 = dot2.first;
            const StringView sigB64 = dot2.second;

            const ByteArray headerBytes = JwtDetail::decodeBase64Url(headerB64);
            if (headerBytes.isEmpty())
                return false;
            JsonParseError hdrErr{};
            const JsonDocument hdrDoc = JsonDocument::fromJson(headerBytes, &hdrErr);
            if (hdrErr.error != JsonParseError::NoError || !hdrDoc.isObject())
                return false;

            const String tokenAlg = hdrDoc.object().value("alg").toString();
            const String expectedAlgStr = (algCopy == JwtAlgorithm::RS256)
                                              ? String("RS256")
                                              : ((algCopy == JwtAlgorithm::ES256) ? String("ES256") : String("HS256"));
            if (tokenAlg != expectedAlgStr)
            {
                CryptoDetail::cleanseString(secretCopy);
                return false;
            }

            const ByteArray decodedSig = JwtDetail::decodeBase64Url(sigB64);
            const String signingInput = String(headerB64) + "." + String(payloadB64);

            if (algCopy == JwtAlgorithm::HS256)
            {
                if (secretCopy.isEmpty() || decodedSig.size() != 32)
                {
                    CryptoDetail::cleanseString(secretCopy);
                    return false;
                }
                const ByteArray expectedMac = Hash::hmacSha256(
                    ByteArrayView(secretCopy.data(), secretCopy.size()),
                    ByteArrayView(signingInput.data(), signingInput.size())
                );
                CryptoDetail::cleanseString(secretCopy);
                if (expectedMac.size() != 32 ||
                    !Crypto::constantTimeEquals(expectedMac.view(), decodedSig.view()))
                    return false;
            }
            else
            {
                if (!pubKeyCopy || decodedSig.isEmpty())
                    return false;
                ByteArray verifySig = decodedSig;
                if (algCopy == JwtAlgorithm::ES256)
                {
                    verifySig = JwtDetail::ecdsaJoseToDer(decodedSig.view(), 32);
                    if (verifySig.isEmpty())
                        return false;
                }
                if (!CryptoDetail::verifySha256Raw(
                        pubKeyCopy,
                        ByteArrayView(signingInput.data(), signingInput.size()),
                        verifySig.view()
                    ))
                    return false;
            }

            const ByteArray payloadBytes = JwtDetail::decodeBase64Url(payloadB64);
            if (payloadBytes.isEmpty())
                return false;
            JsonParseError payErr{};
            const JsonDocument payDoc = JsonDocument::fromJson(payloadBytes, &payErr);
            if (payErr.error != JsonParseError::NoError || !payDoc.isObject())
                return false;

            const JsonObject claims = payDoc.object();
            const int64 nowSec = DateTime::currentDateTimeUtc().toSecsSinceEpoch();

            if (claims.contains("exp"))
            {
                const int64 expSec = claims.value("exp").toInt(0);
                if (expSec <= 0 || nowSec >= expSec)
                    return false;
            }
            if (claims.contains("nbf"))
            {
                const int64 nbfSec = claims.value("nbf").toInt(0);
                if (nowSec < nbfSec)
                    return false;
            }
            if (!issuerCopy.isEmpty())
            {
                if (claims.value("iss").toString() != issuerCopy)
                    return false;
            }

            if (outSubject)
                *outSubject = claims.value("sub").toString();
            if (outClaims)
                *outClaims = claims;
            return true;
        }

        bool verifyAuthorizationHeader(
            StringView authHeader,
            String* outSubject = nullptr,
            JsonObject* outClaims = nullptr
        ) const
        {
            const StringView trimmed = authHeader.trimmed();
            if (trimmed.size() < 8)
                return false;
            if (!(trimmed.startsWith("Bearer ") || trimmed.startsWith("bearer ")))
                return false;
            return verifyToken(trimmed.sliced(7).trimmed(), outSubject, outClaims);
        }

    private:
        mutable Mutex mutex;
        JwtAlgorithm expectedAlg = JwtAlgorithm::HS256;
        String secret;
        CryptoDetail::EvpPkeyPtr publicKey;
        String issuer;
    };

    using JwtHs256Verifier = JwtVerifier;

    /// @brief Signs RFC 7519 JWT tokens using HS256 (HMAC-SHA256), RS256 (RSA-SHA256), or ES256 (ECDSA P-256 SHA256).
    class JwtSigner
    {
    public:
        void configureHs256(StringView secretKey)
        {
            MutexLocker lock(mutex);
            algorithm = JwtAlgorithm::HS256;
            secret = secretKey.toString();
            privateKey.reset();
        }

        bool configurePemPrivateKey(JwtAlgorithm alg, StringView privateKeyPem, StringView passphrase = {})
        {
            if (alg == JwtAlgorithm::HS256 || privateKeyPem.isEmpty())
                return false;
            int baseId = 0;
            auto loaded = CryptoDetail::loadPrivateKeyPemWithType(privateKeyPem, passphrase, &baseId);
            if (!loaded)
                return false;

            if ((alg == JwtAlgorithm::RS256 && !CryptoDetail::isRsaKeyType(baseId)) ||
                (alg == JwtAlgorithm::ES256 && !CryptoDetail::isEcKeyType(baseId)))
            {
                return false;
            }

            MutexLocker lock(mutex);
            algorithm = alg;
            secret.clear();
            privateKey = std::move(loaded);
            return true;
        }

        bool loadPrivateKeyFromFile(JwtAlgorithm alg, StringView filePath, StringView passphrase = {})
        {
            File f(filePath);
            if (!f.open(File::ReadOnly))
                return false;
            String pem;
            f.readAll(pem);
            f.close();
            const bool ok = configurePemPrivateKey(alg, pem.view(), passphrase);
            CryptoDetail::cleanseString(pem);
            return ok;
        }

        String signToken(
            StringView subject,
            int64 ttlSeconds = 3600,
            StringView issuer = {},
            const JsonObject& extraClaims = {}
        ) const
        {
            JwtAlgorithm algCopy = JwtAlgorithm::HS256;
            String secretCopy;
            CryptoDetail::EvpPkeyPtr keyCopy;
            {
                MutexLocker lock(mutex);
                algCopy = algorithm;
                secretCopy = secret;
                keyCopy = privateKey;
            }

            const char* algName = (algCopy == JwtAlgorithm::RS256)
                                      ? "RS256"
                                      : ((algCopy == JwtAlgorithm::ES256) ? "ES256" : "HS256");
            JsonObject hdr;
            hdr.insert("alg", algName);
            hdr.insert("typ", "JWT");

            const int64 nowSec = DateTime::currentDateTimeUtc().toSecsSinceEpoch();
            JsonObject payload = extraClaims;
            payload.insert("iat", nowSec);
            if (ttlSeconds > 0)
                payload.insert("exp", nowSec + ttlSeconds);
            if (!subject.isEmpty())
                payload.insert("sub", subject.toString());
            if (!issuer.isEmpty())
                payload.insert("iss", issuer.toString());

            const String hdrJson = JsonDocument(hdr).toJson(JsonFormat::Compact);
            const String payJson = JsonDocument(payload).toJson(JsonFormat::Compact);
            const String signingInput =
                JwtDetail::encodeBase64Url(ByteArrayView(hdrJson.data(), hdrJson.size())) + "." +
                JwtDetail::encodeBase64Url(ByteArrayView(payJson.data(), payJson.size()));

            if (algCopy == JwtAlgorithm::HS256)
            {
                if (secretCopy.isEmpty())
                    return {};
                const ByteArray mac = Hash::hmacSha256(
                    ByteArrayView(secretCopy.data(), secretCopy.size()),
                    ByteArrayView(signingInput.data(), signingInput.size())
                );
                CryptoDetail::cleanseString(secretCopy);
                if (mac.size() != 32)
                    return {};
                return signingInput + "." + JwtDetail::encodeBase64Url(mac.view());
            }

            if (!keyCopy)
                return {};
            const ByteArray sigBuf =
                CryptoDetail::signSha256Raw(keyCopy, ByteArrayView(signingInput.data(), signingInput.size()));
            if (sigBuf.isEmpty())
                return {};

            if (algCopy == JwtAlgorithm::ES256)
            {
                const ByteArray jose = JwtDetail::ecdsaDerToJose(sigBuf.view(), 32);
                if (jose.size() != 64)
                    return {};
                return signingInput + "." + JwtDetail::encodeBase64Url(jose.view());
            }
            return signingInput + "." + JwtDetail::encodeBase64Url(sigBuf.view());
        }

    private:
        mutable Mutex mutex;
        JwtAlgorithm algorithm = JwtAlgorithm::HS256;
        String secret;
        CryptoDetail::EvpPkeyPtr privateKey;
    };
#endif
} // namespace Kite
