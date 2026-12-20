// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "Containers.h"
#include "Network.h"
#include "String.h"
#include "Thread.h"
#include "Timer.h"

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
} // namespace Kite
