// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "Containers.h"
#include "Debug.h"
#include "Dir.h"
#include "File.h"
#include "FileSystemWatcher.h"
#include "HttpProxy.h"
#include "HttpSecurity.h"
#include "HttpServer.h"
#include "RegularExpression.h"
#include "String.h"
#include "Thread.h"
#ifdef KITE_ENABLE_SSL
#    include "SslSocket.h"
#endif

#if defined(_WIN32)
#    ifndef WIN32_LEAN_AND_MEAN
#        define WIN32_LEAN_AND_MEAN
#    endif
#    include <windows.h>
#else
#    include <csignal>
#endif

namespace Kite
{
    struct WebServerListenEndpoint
    {
        String address = "0.0.0.0";
        uint16 port = 80;
        bool ssl = false;
        bool ipv6Only = false;
        bool defaultServer = false;
    };

    struct WebServerMapRule
    {
        bool isRegex = false;
        bool caseInsensitive = false;
        String pattern;
        String value;
        RegularExpression compiledRegex;
    };

    struct WebServerMapBlock
    {
        String sourceVar;
        String targetVar;
        String defaultValue;
        List<WebServerMapRule> rules;

        String evaluate(StringView input) const
        {
            const String inStr(input);
            for (const auto& rule : rules)
            {
                if (rule.isRegex)
                {
                    if (rule.compiledRegex.isValid() && rule.compiledRegex.match(inStr.view()).hasMatch())
                        return rule.value;
                }
                else if (rule.caseInsensitive)
                {
                    if (HttpDetail::equalsIgnoreCase(inStr.view(), rule.pattern.view()))
                        return rule.value;
                }
                else
                {
                    if (inStr == rule.pattern)
                        return rule.value;
                }
            }
            return defaultValue;
        }
    };

    struct WebServerLimitReqZone
    {
        String name;
        String keyVariable = "$remote_addr";
        double ratePerSecond = 10.0;
        bool valid = true;
    };

    struct WebServerLimitReqDirective
    {
        String zoneName;
        double burst = 0.0;
        bool nodelay = false;
    };

    struct WebServerAddHeader
    {
        String name;
        String value;
        bool always = false;
    };

    struct WebServerLogFormat
    {
        String name;
        String pattern;
    };

    struct WebServerAccessLogConfig
    {
        bool off = false;
        String filePath;
        String formatName = "combined";
    };

    struct WebServerAuthConfig
    {
        bool hasBasicOverride = false;
        bool basicEnabled = false;
        String basicRealm = "Restricted";
        String basicUserFile;

        bool hasJwtOverride = false;
        bool jwtEnabled = false;
        String jwtRealm = "API";
        String jwtSecret;
        String jwtSecretFile;
        String jwtPublicKeyFile;
        String jwtIssuer;
    };

    struct WebServerLocationConfig
    {
        String path = "/";
        bool exactMatch = false;
        bool priorityPrefix = false;
        bool hasReturn = false;
        int returnCode = 301;
        String returnTarget;

        String proxyPass;
        bool hasProxyRedirectOff = false;
        String proxyRedirectFrom;
        String proxyRedirectTo;
        KeyValueList proxySetHeaders;
        List<WebServerAddHeader> addHeaders;
        bool hasCorsPreflightOverride = false;
        bool corsPreflight = false;
        bool proxySslVerify = true;
        int proxyConnectTimeoutMs = 5000;
        int proxyReadTimeoutMs = 15000;

        String root;
        String alias;
        bool autoindex = false;
        StringList tryFiles;
        List<Pair<AccessControlList::Action, String>> aclRules;
        bool hasGzipOverride = false;
        bool gzipEnabled = true;
        bool hasLimitReq = false;
        WebServerLimitReqDirective limitReq;
        int limitReqStatus = 0;
        WebServerAuthConfig auth;
        bool hasAccessLogOverride = false;
        WebServerAccessLogConfig accessLog;
    };

    struct WebServerVirtualHost
    {
        List<WebServerListenEndpoint> listens;
        StringList serverNames;
        String sslCertificate;
        String sslCertificateKey;
        bool gzipEnabled = true;
        sizetype gzipMinLength = 1024;
        String root;
        StringList tryFiles;
        List<Pair<AccessControlList::Action, String>> aclRules;
        List<WebServerAddHeader> addHeaders;
        bool corsPreflight = false;
        bool hasLimitReq = false;
        WebServerLimitReqDirective limitReq;
        int limitReqStatus = 429;
        WebServerAuthConfig auth;
        bool hasAccessLog = false;
        WebServerAccessLogConfig accessLog;
        List<WebServerLocationConfig> locations;
    };

    namespace WebServerDetail
    {
        inline String resolveHttpVariable(StringView varName, const HttpRequest& req, bool isHttps)
        {
            if (varName == "host")
            {
                const String h = req.header("Host");
                const auto colon = h.view().splitOnce(':');
                return colon ? String(colon.first) : h;
            }
            if (varName == "http_host")
                return req.header("Host");
            if (varName == "remote_addr" || varName == "binary_remote_addr")
                return req.peerAddress().toString();
            if (varName == "proxy_add_x_forwarded_for")
            {
                const String remote = req.peerAddress().toString();
                const String prior = req.header("X-Forwarded-For");
                if (prior.isEmpty())
                    return remote;
                if (remote.isEmpty())
                    return prior;
                return prior + ", " + remote;
            }
            if (varName == "scheme")
                return isHttps ? "https" : "http";
            if (varName == "request_uri")
                return req.rawTarget().isEmpty() ? req.path() : req.rawTarget();
            if (varName == "uri")
                return req.path();
            if (varName == "args" || varName == "query_string")
            {
                const auto q = req.rawTarget().view().splitOnce('?');
                return q ? String(q.second) : String();
            }
            if (varName == "request_method")
                return req.method();
            if (varName.startsWith("http_"))
            {
                String headerName = String(varName.sliced(5));
                for (sizetype k = 0; k < headerName.size(); ++k)
                {
                    if (headerName[k] == '_')
                        headerName[k] = '-';
                }
                return req.header(headerName.view());
            }
            return {};
        }

        inline String expandVariables(
            StringView expr,
            const HttpRequest& req,
            bool isHttps,
            const List<WebServerMapBlock>& maps
        )
        {
            String out;
            out.reserve(expr.size() + 32);
            sizetype i = 0;
            while (i < expr.size())
            {
                if (expr[i] != '$')
                {
                    out.append(expr[i]);
                    ++i;
                    continue;
                }

                sizetype start = i + 1;
                bool braced = false;
                if (start < expr.size() && expr[start] == '{')
                {
                    braced = true;
                    ++start;
                }
                sizetype end = start;
                while (end < expr.size())
                {
                    const char c = expr[end];
                    const bool isIdent = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                                         (c >= '0' && c <= '9') || c == '_';
                    if (!isIdent)
                        break;
                    ++end;
                }

                if (end == start)
                {
                    out.append('$');
                    ++i;
                    continue;
                }

                const StringView varName = expr.sliced(start, end - start);
                i = end;
                if (braced && i < expr.size() && expr[i] == '}')
                    ++i;

                bool resolvedFromMap = false;
                for (const auto& m : maps)
                {
                    if (m.targetVar == varName)
                    {
                        StringView srcName = m.sourceVar.view();
                        if (srcName.startsWith("$"))
                            srcName = srcName.sliced(1);
                        const String srcVal = resolveHttpVariable(srcName, req, isHttps);
                        const String mappedRaw = m.evaluate(srcVal.view());
                        out += expandVariables(mappedRaw.view(), req, isHttps, {});
                        resolvedFromMap = true;
                        break;
                    }
                }
                if (!resolvedFromMap)
                    out += resolveHttpVariable(varName, req, isHttps);
            }
            return out;
        }
        inline StringList tokenizeConfig(StringView src)
        {
            StringList tokens;
            sizetype i = 0;
            while (i < src.size())
            {
                const char c = src[i];
                if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
                {
                    ++i;
                    continue;
                }
                if (c == '#')
                {
                    while (i < src.size() && src[i] != '\n')
                        ++i;
                    continue;
                }
                if (c == '{' || c == '}' || c == ';')
                {
                    tokens.append(String(1, c));
                    ++i;
                    continue;
                }
                if (c == '"' || c == '\'')
                {
                    const char quote = c;
                    ++i;
                    String tok;
                    while (i < src.size() && src[i] != quote)
                    {
                        if (src[i] == '\\' && i + 1 < src.size())
                        {
                            ++i;
                            tok.append(src[i]);
                        }
                        else
                        {
                            tok.append(src[i]);
                        }
                        ++i;
                    }
                    if (i < src.size() && src[i] == quote)
                        ++i;
                    tokens.append(std::move(tok));
                    continue;
                }

                String tok;
                while (i < src.size())
                {
                    const char ch = src[i];
                    if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' || ch == '{' || ch == '}' || ch == ';' || ch == '#')
                        break;
                    tok.append(ch);
                    ++i;
                }
                if (!tok.isEmpty())
                    tokens.append(std::move(tok));
            }
            return tokens;
        }

        inline int parseDurationMs(StringView val, int defaultMs) noexcept
        {
            String s = val.trimmed().toString();
            if (s.isEmpty())
                return defaultMs;
            int mult = 1000;
            if (s.endsWith("ms"))
            {
                mult = 1;
                s = s.left(s.size() - 2);
            }
            else if (s.endsWith("s"))
            {
                mult = 1000;
                s = s.left(s.size() - 1);
            }
            else if (s.endsWith("m"))
            {
                mult = 60000;
                s = s.left(s.size() - 1);
            }
            bool ok = false;
            const int num = s.toInt(&ok);
            return ok && num > 0 ? num * mult : defaultMs;
        }

        inline WebServerListenEndpoint parseListenArgs(const StringList& args)
        {
            WebServerListenEndpoint ep;
            if (args.isEmpty())
                return ep;

            String addrPort = args[0];
            if (addrPort.startsWith("["))
            {
                const auto closeBr = addrPort.view().splitOnce(']');
                if (closeBr)
                {
                    ep.address = String(closeBr.first.sliced(1));
                    if (closeBr.second.startsWith(":"))
                        ep.port = static_cast<uint16>(String(closeBr.second.sliced(1)).toInt());
                }
            }
            else
            {
                const auto colon = addrPort.view().splitOnce(':');
                if (colon)
                {
                    ep.address = String(colon.first);
                    ep.port = static_cast<uint16>(String(colon.second).toInt());
                }
                else
                {
                    bool isNum = false;
                    const int p = addrPort.toInt(&isNum);
                    if (isNum)
                        ep.port = static_cast<uint16>(p);
                    else
                        ep.address = addrPort;
                }
            }

            for (sizetype i = 1; i < args.size(); ++i)
            {
                if (args[i] == "ssl" || args[i] == "http2")
                    ep.ssl = true;
                else if (args[i] == "ipv6only=on")
                    ep.ipv6Only = true;
                else if (args[i] == "default_server")
                    ep.defaultServer = true;
            }
            return ep;
        }

        inline int matchServerNamePattern(StringView hostLower, StringView patternLower) noexcept
        {
            if (hostLower.isEmpty() || patternLower.isEmpty())
                return 0;
            if (patternLower.startsWith("*."))
            {
                const StringView suffix = patternLower.mid(1);
                if (hostLower.size() > suffix.size() && hostLower.endsWith(suffix))
                    return 200 + static_cast<int>(suffix.size());
                return 0;
            }
            if (patternLower.endsWith(".*"))
            {
                const StringView prefix = patternLower.left(patternLower.size() - 1);
                if (hostLower.size() > prefix.size() && hostLower.startsWith(prefix))
                    return 100 + static_cast<int>(prefix.size());
                return 0;
            }
            if (hostLower == patternLower)
                return 300 + static_cast<int>(patternLower.size());
            return 0;
        }

        inline sizetype selectVirtualHostIndex(
            const List<WebServerVirtualHost>& servers,
            StringView rawHostHeader
        )
        {
            if (servers.isEmpty())
                return 0;

            String hostOnly = rawHostHeader.trimmed().toString().toLower();
            if (hostOnly.startsWith("["))
            {
                const auto br = hostOnly.view().splitOnce(']');
                if (br)
                    hostOnly = String(br.first.mid(1));
            }
            else
            {
                const auto colon = hostOnly.view().splitOnce(':');
                if (colon)
                    hostOnly = String(colon.first);
            }

            int bestScore = 0;
            sizetype bestIdx = String::npos;
            sizetype defaultServerIdx = String::npos;

            for (sizetype i = 0; i < servers.size(); ++i)
            {
                const auto& srv = servers[i];
                if (defaultServerIdx == String::npos)
                {
                    for (const auto& ep : srv.listens)
                    {
                        if (ep.defaultServer)
                        {
                            defaultServerIdx = i;
                            break;
                        }
                    }
                }
                if (!hostOnly.isEmpty())
                {
                    for (const auto& sn : srv.serverNames)
                    {
                        const int sc = matchServerNamePattern(hostOnly.view(), sn.toLower().view());
                        if (sc > bestScore)
                        {
                            bestScore = sc;
                            bestIdx = i;
                        }
                    }
                }
            }

            if (bestIdx != String::npos)
                return bestIdx;
            if (defaultServerIdx != String::npos)
                return defaultServerIdx;
            return 0;
        }

        inline bool matchesSimpleWildcard(StringView text, StringView pattern)
        {
            sizetype ti = 0;
            sizetype pi = 0;
            sizetype starIdx = String::npos;
            sizetype matchIdx = 0;
            while (ti < text.size())
            {
                if (pi < pattern.size() && (pattern[pi] == '?' || pattern[pi] == text[ti]))
                {
                    ++ti;
                    ++pi;
                }
                else if (pi < pattern.size() && pattern[pi] == '*')
                {
                    starIdx = pi++;
                    matchIdx = ti;
                }
                else if (starIdx != String::npos)
                {
                    pi = starIdx + 1;
                    ti = ++matchIdx;
                }
                else
                {
                    return false;
                }
            }
            while (pi < pattern.size() && pattern[pi] == '*')
                ++pi;
            return pi == pattern.size();
        }

        inline StringList expandIncludePaths(
            StringView pattern,
            StringView baseDir,
            const List<Pair<String, String>>& virtualOverrides = {}
        )
        {
            String pat = pattern.trimmed().toString();
            if (!pat.startsWith("/") && !(pat.size() >= 2 && pat[1] == ':') && !baseDir.isEmpty())
            {
                String dirStr = baseDir.toString();
                if (!dirStr.endsWith("/"))
                    dirStr += "/";
                pat = dirStr + pat;
            }

            const sizetype starPos = pat.indexOf('*');
            if (starPos == String::npos)
            {
                if (File::exists(pat.view()))
                    return {pat};
                const String canonPat = FileInfo(pat).canonicalFilePath();
                for (const auto& ov : virtualOverrides)
                {
                    if (ov.first == pat || (!canonPat.isEmpty() && ov.first == canonPat))
                        return {pat};
                }
                return {};
            }

            const sizetype lastSlash = pat.lastIndexOf('/');
            const String dirPath = (lastSlash == String::npos) ? String(".") : pat.left(lastSlash);
            const String fileGlob = (lastSlash == String::npos) ? pat : pat.mid(lastSlash + 1);
            StringList matches;
            Dir d(dirPath);
            if (d.exists())
            {
                const StringList entries = d.entryList(StringList{fileGlob}, Dir::Files | Dir::NoDotAndDotDot, Dir::Name);
                for (const auto& name : entries)
                    matches.append(dirPath + "/" + name);
            }

            const String canonDir = FileInfo(dirPath).canonicalFilePath();
            for (const auto& ov : virtualOverrides)
            {
                const sizetype ovSlash = ov.first.lastIndexOf('/');
                const String ovDir = (ovSlash == String::npos) ? String(".") : ov.first.left(ovSlash);
                const String ovName = (ovSlash == String::npos) ? ov.first : ov.first.mid(ovSlash + 1);
                const String canonOvDir = FileInfo(ovDir).canonicalFilePath();
                const bool sameDir = (ovDir == dirPath) || (!canonDir.isEmpty() && canonDir == canonOvDir);
                if (sameDir && matchesSimpleWildcard(ovName.view(), fileGlob.view()))
                {
                    const String candidate = dirPath + "/" + ovName;
                    if (!matches.contains(candidate))
                        matches.append(candidate);
                }
            }
            return matches;
        }
    } // namespace WebServerDetail

    /// @brief Declarative web server & reverse proxy configuration parser supporting include, map, upstream, server, location, TLS, ACL, and gzip.
    class WebServer;

    class WebServerConfig
    {
        friend class WebServer;
    public:
        List<UpstreamGroup> upstreams;
        List<WebServerMapBlock> maps;
        List<WebServerLimitReqZone> limitReqZones;
        List<WebServerVirtualHost> servers;
        List<Pair<AccessControlList::Action, String>> globalAclRules;
        List<WebServerAddHeader> globalAddHeaders;
        bool globalCorsPreflight = false;
        bool hasGlobalLimitReq = false;
        WebServerLimitReqDirective globalLimitReq;
        int globalLimitReqStatus = 429;
        WebServerAuthConfig globalAuth;
        List<WebServerLogFormat> logFormats;
        bool hasGlobalAccessLog = false;
        WebServerAccessLogConfig globalAccessLog;
        bool gzipEnabled = true;
        sizetype gzipMinLength = 1024;
        String sourceFilePath;
        StringList includedFiles;
        StringList unknownDirectives;

        const String& errorString() const noexcept
        {
            return lastError;
        }

        bool loadFromFile(StringView filePath, StringView overrideBaseDir = {})
        {
            clear();
            sourceFilePath = filePath.toString();
            File cfgFile(filePath, File::ReadOnly);
            if (!cfgFile.isOpen())
            {
                lastError = "Cannot open nginx config file: " + sourceFilePath;
                return false;
            }
            String raw;
            cfgFile.readAll(raw);
            String baseDir;
            if (!overrideBaseDir.isEmpty())
            {
                baseDir = overrideBaseDir.toString();
            }
            else
            {
                const sizetype slash = sourceFilePath.lastIndexOf('/');
                const sizetype bslash = sourceFilePath.lastIndexOf('\\');
                const sizetype sep = (slash == String::npos)
                                         ? bslash
                                         : ((bslash == String::npos) ? slash : std::max(slash, bslash));
                baseDir = (sep == String::npos) ? String(".") : sourceFilePath.left(sep);
            }
            StringList visited;
            if (!sourceFilePath.isEmpty())
                visited.append(FileInfo(sourceFilePath).canonicalFilePath());
            return parseInternal(raw.view(), baseDir.view(), visited);
        }

        List<Pair<String, String>> fileOverrides;

        static bool validateFile(
            StringView filePath,
            String* outError = nullptr,
            StringView overrideBaseDir = {},
            const List<Pair<String, String>>& overrides = {}
        )
        {
            WebServerConfig probe;
            probe.fileOverrides = overrides;
            if (!probe.loadFromFile(filePath, overrideBaseDir))
            {
                if (outError)
                    *outError = probe.errorString();
                return false;
            }
            if (probe.servers.isEmpty())
            {
                if (outError)
                    *outError = "No 'server { ... }' blocks found in " + filePath.toString();
                return false;
            }
            if (!probe.validateSemantics(outError))
                return false;
            if (outError)
                outError->clear();
            return true;
        }

        bool validateSemantics(String* outError = nullptr) const
        {
            auto fail = [outError](const String& msg) -> bool {
                if (outError)
                    *outError = msg;
                return false;
            };

            if (!unknownDirectives.isEmpty())
                return fail("Unknown or misspelled directive: " + unknownDirectives[0]);

            if (!validateAclRules(globalAclRules, "http", outError))
                return false;

            auto findLimitZone = [this](StringView zName) -> const WebServerLimitReqZone* {
                for (const auto& z : limitReqZones)
                {
                    if (z.name == zName)
                        return &z;
                }
                return nullptr;
            };

            for (const auto& z : limitReqZones)
            {
                if (!z.valid || z.name.isEmpty() || z.ratePerSecond <= 0.0)
                    return fail("Invalid limit_req_zone definition for '" + z.name + "'");
                if (!validateVariablesInText(z.keyVariable.view(), "limit_req_zone", outError))
                    return false;
            }
            if (globalLimitReqStatus < 400 || globalLimitReqStatus > 599)
                return fail("Invalid limit_req_status in http scope");
            if (hasGlobalLimitReq && findLimitZone(globalLimitReq.zoneName.view()) == nullptr)
                return fail("Undefined limit_req zone '" + globalLimitReq.zoneName + "' in http scope");

            StringList seenDefaultServers;
            StringList seenListenHostPairs;
            for (sizetype si = 0; si < servers.size(); ++si)
            {
                const auto& srv = servers[si];
                if (!validateAclRules(srv.aclRules, "server", outError))
                    return false;
                if (srv.limitReqStatus < 400 || srv.limitReqStatus > 599)
                    return fail("Invalid limit_req_status in server block");
                if (srv.hasLimitReq && findLimitZone(srv.limitReq.zoneName.view()) == nullptr)
                    return fail("Undefined limit_req zone '" + srv.limitReq.zoneName + "' in server block");

                for (const auto& ep : srv.listens)
                {
                    if (ep.port == 0)
                        return fail("Invalid listen port 0 in server block");
                    const String bindKey = ep.address + ":" + String::number(ep.port);
                    if (ep.defaultServer)
                    {
                        if (seenDefaultServers.contains(bindKey))
                            return fail("Duplicate default_server for '" + bindKey + "' across server blocks");
                        seenDefaultServers.append(bindKey);
                    }
                    if (srv.serverNames.isEmpty())
                    {
                        const String pairKey = bindKey + "|_";
                        if (seenListenHostPairs.contains(pairKey))
                            return fail("Duplicate unnamed server block for '" + bindKey + "'");
                        seenListenHostPairs.append(pairKey);
                    }
                    else
                    {
                        for (const auto& sn : srv.serverNames)
                        {
                            const String pairKey = bindKey + "|" + sn.toLower();
                            if (seenListenHostPairs.contains(pairKey))
                                return fail("Duplicate server_name '" + sn + "' on '" + bindKey + "'");
                            seenListenHostPairs.append(pairKey);
                        }
                    }
                }

                if (srv.sslCertificate.isEmpty() != srv.sslCertificateKey.isEmpty())
                    return fail("Both ssl_certificate and ssl_certificate_key must be set together");

                if (!srv.sslCertificate.isEmpty())
                {
                    if (!File::exists(srv.sslCertificate.view()))
                        return fail("ssl_certificate not found: " + srv.sslCertificate);
                    if (!File::exists(srv.sslCertificateKey.view()))
                        return fail("ssl_certificate_key not found: " + srv.sslCertificateKey);
#ifdef KITE_ENABLE_SSL
                    String tlsErr;
                    if (!SslSocket::verifyCertificateAndKey(srv.sslCertificate.view(), srv.sslCertificateKey.view(), &tlsErr))
                        return fail(tlsErr);
#endif
                }

                if (!validateAuthSemantics(srv.auth, "server", outError))
                    return false;
                if (srv.hasAccessLog && !validateAccessLogSemantics(srv.accessLog, "server", outError))
                    return false;

                for (const auto& loc : srv.locations)
                {
                    if (!validateLocationSemantics(srv, loc, outError))
                        return false;
                }
            }
            if (!validateAuthSemantics(globalAuth, "http", outError))
                return false;
            if (hasGlobalAccessLog && !validateAccessLogSemantics(globalAccessLog, "http", outError))
                return false;
            return true;
        }

        static bool validateIncludeFile(
            StringView mainConfigPath,
            StringView targetIncludePath,
            StringView stagedTempPath,
            String* outError = nullptr
        )
        {
            const String targetStr = targetIncludePath.toString();
            const String canonTarget = FileInfo(targetIncludePath).canonicalFilePath();
            List<Pair<String, String>> overrides;
            overrides.emplace_back(targetStr, stagedTempPath.toString());
            if (!canonTarget.isEmpty() && canonTarget != targetStr)
                overrides.emplace_back(canonTarget, stagedTempPath.toString());
            return validateFile(mainConfigPath, outError, {}, overrides);
        }

        bool parseString(StringView configText, StringView baseDir = ".")
        {
            clear();
            StringList visited;
            return parseInternal(configText, baseDir, visited);
        }

        void clear()
        {
            upstreams.clear();
            maps.clear();
            limitReqZones.clear();
            servers.clear();
            globalAclRules.clear();
            globalAddHeaders.clear();
            globalCorsPreflight = false;
            hasGlobalLimitReq = false;
            globalLimitReq = {};
            globalLimitReqStatus = 429;
            globalAuth = {};
            logFormats.clear();
            hasGlobalAccessLog = false;
            globalAccessLog = {};
            gzipEnabled = true;
            gzipMinLength = 1024;
            includedFiles.clear();
            unknownDirectives.clear();
            lastError.clear();
        }
    private:
        String lastError;

        static bool validateAclRules(
            const List<Pair<AccessControlList::Action, String>>& rules,
            StringView ctx,
            String* outError
        )
        {
            AccessControlList probeAcl;
            for (const auto& r : rules)
            {
                if (!probeAcl.addRule(r.first, r.second.view()))
                {
                    if (outError)
                        *outError = "Invalid IP/CIDR '" + r.second + "' in " + ctx.toString();
                    return false;
                }
            }
            return true;
        }

        bool isKnownVarName(StringView name) const
        {
            if (name.startsWith("http_") || name.startsWith("arg_") ||
                name.startsWith("cookie_") || name.startsWith("upstream_"))
                return true;
            static const char* const kBuiltins[] = {
                "host", "scheme", "remote_addr", "binary_remote_addr", "remote_port",
                "server_addr", "server_port", "server_name",
                "request_uri", "uri", "document_uri", "args",
                "query_string", "is_args", "request_method", "server_protocol",
                "proxy_add_x_forwarded_for", "proxy_host", "proxy_port",
                "status", "body_bytes_sent", "bytes_sent", "request_time",
                "content_type", "content_length", "realpath_root", "document_root"
            };
            for (const char* b : kBuiltins)
            {
                if (name == b)
                    return true;
            }
            for (const auto& m : maps)
            {
                String target = m.targetVar;
                if (target.startsWith("$"))
                    target = target.mid(1);
                if (name == target)
                    return true;
            }
            return false;
        }

        bool validateVariablesInText(StringView expr, StringView ctx, String* outError) const
        {
            sizetype i = 0;
            while (i < expr.size())
            {
                if (expr[i] != '$')
                {
                    ++i;
                    continue;
                }
                ++i;
                if (i >= expr.size())
                    break;
                StringView varName;
                if (expr[i] == '{')
                {
                    const sizetype endBrace = expr.indexOf('}', i + 1);
                    if (endBrace == StringView::npos)
                    {
                        if (outError)
                            *outError = "Unclosed '${...}' variable reference in " + ctx.toString();
                        return false;
                    }
                    varName = expr.mid(i + 1, endBrace - (i + 1));
                    i = endBrace + 1;
                }
                else
                {
                    const sizetype start = i;
                    while (i < expr.size() &&
                           ((expr[i] >= 'a' && expr[i] <= 'z') ||
                            (expr[i] >= 'A' && expr[i] <= 'Z') ||
                            (expr[i] >= '0' && expr[i] <= '9') ||
                            expr[i] == '_'))
                    {
                        ++i;
                    }
                    varName = expr.mid(start, i - start);
                }
                if (!varName.isEmpty() && !isKnownVarName(varName))
                {
                    if (outError)
                        *outError = "Undefined variable '$" + varName.toString() + "' in " + ctx.toString();
                    return false;
                }
            }
            return true;
        }

        static WebServerAuthConfig mergeAuthConfig(const WebServerAuthConfig& parent, const WebServerAuthConfig& child)
        {
            WebServerAuthConfig out = parent;
            if (child.hasBasicOverride)
            {
                out.hasBasicOverride = true;
                out.basicEnabled = child.basicEnabled;
                if (!child.basicRealm.isEmpty())
                    out.basicRealm = child.basicRealm;
            }
            if (!child.basicUserFile.isEmpty())
                out.basicUserFile = child.basicUserFile;
            if (child.hasJwtOverride)
            {
                out.hasJwtOverride = true;
                out.jwtEnabled = child.jwtEnabled;
                if (!child.jwtRealm.isEmpty())
                    out.jwtRealm = child.jwtRealm;
            }
            if (!child.jwtSecret.isEmpty())
            {
                out.jwtSecret = child.jwtSecret;
                out.jwtSecretFile.clear();
                out.jwtPublicKeyFile.clear();
            }
            if (!child.jwtSecretFile.isEmpty())
            {
                out.jwtSecretFile = child.jwtSecretFile;
                out.jwtSecret.clear();
                out.jwtPublicKeyFile.clear();
            }
            if (!child.jwtPublicKeyFile.isEmpty())
            {
                out.jwtPublicKeyFile = child.jwtPublicKeyFile;
                out.jwtSecret.clear();
                out.jwtSecretFile.clear();
            }
            if (!child.jwtIssuer.isEmpty())
                out.jwtIssuer = child.jwtIssuer;
            return out;
        }

        static bool applyAuthDirective(const String& dir, const StringList& args, WebServerAuthConfig& auth)
        {
            if (dir == "auth_basic" && !args.isEmpty())
            {
                auth.hasBasicOverride = true;
                auth.basicEnabled = (args[0] != "off");
                if (auth.basicEnabled)
                    auth.basicRealm = args[0];
                return true;
            }
            if (dir == "auth_basic_user_file" && !args.isEmpty())
            {
                auth.basicUserFile = args[0];
                return true;
            }
            if (dir == "auth_jwt" && !args.isEmpty())
            {
                auth.hasJwtOverride = true;
                auth.jwtEnabled = (args[0] != "off");
                if (auth.jwtEnabled)
                    auth.jwtRealm = args[0];
                return true;
            }
            if (dir == "auth_jwt_secret" && !args.isEmpty())
            {
                auth.jwtSecret = args[0];
                return true;
            }
            if (dir == "auth_jwt_secret_file" && !args.isEmpty())
            {
                auth.jwtSecretFile = args[0];
                return true;
            }
            if (dir == "auth_jwt_public_key_file" && !args.isEmpty())
            {
                auth.jwtPublicKeyFile = args[0];
                return true;
            }
            if (dir == "auth_jwt_issuer" && !args.isEmpty())
            {
                auth.jwtIssuer = args[0];
                return true;
            }
            return false;
        }

        static WebServerAccessLogConfig parseAccessLogArgs(const StringList& args)
        {
            WebServerAccessLogConfig cfg;
            if (args.isEmpty())
                return cfg;
            if (args[0] == "off")
            {
                cfg.off = true;
                return cfg;
            }
            cfg.filePath = args[0];
            if (args.size() >= 2)
                cfg.formatName = args[1];
            return cfg;
        }

        bool validateAuthSemantics(const WebServerAuthConfig& auth, StringView ctx, String* outError) const
        {
            auto fail = [outError](const String& msg) -> bool {
                if (outError)
                    *outError = msg;
                return false;
            };
            if (auth.basicEnabled)
            {
                if (auth.basicUserFile.isEmpty())
                    return fail("auth_basic enabled without auth_basic_user_file in " + ctx.toString());
                if (!File::exists(auth.basicUserFile.view()))
                    return fail("auth_basic_user_file not found in " + ctx.toString() + ": " + auth.basicUserFile);
#ifdef KITE_ENABLE_SSL
                HtpasswdVerifier probe;
                if (!probe.loadFromFile(auth.basicUserFile.view()))
                    return fail("auth_basic_user_file is empty or invalid in " + ctx.toString() + ": " + auth.basicUserFile);
#endif
            }
            if (auth.jwtEnabled)
            {
                if (auth.jwtSecret.isEmpty() && auth.jwtSecretFile.isEmpty() && auth.jwtPublicKeyFile.isEmpty())
                {
                    return fail(
                        "auth_jwt enabled without auth_jwt_secret, auth_jwt_secret_file, or auth_jwt_public_key_file in " +
                        ctx.toString()
                    );
                }
                if (!auth.jwtSecretFile.isEmpty() && !File::exists(auth.jwtSecretFile.view()))
                    return fail("auth_jwt_secret_file not found in " + ctx.toString() + ": " + auth.jwtSecretFile);
                if (!auth.jwtPublicKeyFile.isEmpty())
                {
                    if (!File::exists(auth.jwtPublicKeyFile.view()))
                        return fail("auth_jwt_public_key_file not found in " + ctx.toString() + ": " + auth.jwtPublicKeyFile);
#ifdef KITE_ENABLE_SSL
                    JwtVerifier probe;
                    if (!probe.loadPublicKeyFromFile(auth.jwtPublicKeyFile.view()))
                        return fail("Invalid RSA/EC public key PEM in auth_jwt_public_key_file: " + auth.jwtPublicKeyFile);
#endif
                }
            }
            return true;
        }

        bool validateAccessLogSemantics(const WebServerAccessLogConfig& logCfg, StringView ctx, String* outError) const
        {
            if (logCfg.off)
                return true;
            if (logCfg.filePath.isEmpty())
            {
                if (outError)
                    *outError = "access_log missing output file path in " + ctx.toString();
                return false;
            }
            if (logCfg.filePath == "stderr" || logCfg.filePath == "stdout")
                return true;
            if (logCfg.formatName != "combined" && logCfg.formatName != "main")
            {
                bool found = false;
                for (const auto& lf : logFormats)
                {
                    if (lf.name == logCfg.formatName)
                    {
                        found = true;
                        break;
                    }
                }
                if (!found)
                {
                    if (outError)
                        *outError = "Undefined log_format '" + logCfg.formatName + "' in " + ctx.toString();
                    return false;
                }
            }
            return true;
        }

        bool validateLocationSemantics(
            const WebServerVirtualHost& srv,
            const WebServerLocationConfig& loc,
            String* outError
        ) const
        {
            const String locCtx = "location " + loc.path;
            auto fail = [outError](const String& msg) -> bool {
                if (outError)
                    *outError = msg;
                return false;
            };

            const WebServerAuthConfig effectiveAuth = mergeAuthConfig(srv.auth, loc.auth);
            if (!validateAuthSemantics(effectiveAuth, locCtx.view(), outError))
                return false;
            if (loc.hasAccessLogOverride && !validateAccessLogSemantics(loc.accessLog, locCtx.view(), outError))
                return false;
            if (!validateAclRules(loc.aclRules, locCtx.view(), outError))
                return false;
            if (loc.limitReqStatus != 0 && (loc.limitReqStatus < 400 || loc.limitReqStatus > 599))
                return fail("Invalid limit_req_status in " + locCtx);
            if (loc.hasLimitReq)
            {
                bool foundZone = false;
                for (const auto& z : limitReqZones)
                {
                    if (z.name == loc.limitReq.zoneName)
                    {
                        foundZone = true;
                        break;
                    }
                }
                if (!foundZone)
                    return fail("Undefined limit_req zone '" + loc.limitReq.zoneName + "' in " + locCtx);
            }

            if (loc.hasReturn)
            {
                if (loc.returnCode < 100 || loc.returnCode > 599)
                    return fail("Invalid HTTP status code " + String::number(loc.returnCode) + " in " + locCtx);
                if (loc.returnCode >= 300 && loc.returnCode < 400 && loc.returnTarget.isEmpty())
                    return fail("Redirect return " + String::number(loc.returnCode) + " requires target URL in " + locCtx);
                if (!validateVariablesInText(loc.returnTarget.view(), locCtx.view(), outError))
                    return false;
            }

            for (const auto& h : loc.proxySetHeaders)
            {
                if (!validateVariablesInText(h.second.view(), locCtx.view(), outError))
                    return false;
            }
            for (const auto& h : loc.addHeaders)
            {
                if (!validateVariablesInText(h.value.view(), locCtx.view(), outError))
                    return false;
            }
            for (const auto& tf : loc.tryFiles)
            {
                if (!validateVariablesInText(tf.view(), locCtx.view(), outError))
                    return false;
            }

            if (!loc.proxyPass.isEmpty())
            {
                StringView pp = loc.proxyPass.view();
                if (pp.startsWith("http://"))
                    pp = pp.mid(7);
                else if (pp.startsWith("https://"))
                    pp = pp.mid(8);
                else
                    return fail("proxy_pass must start with http:// or https:// in " + locCtx + ": " + loc.proxyPass);

                const sizetype slashCut = pp.indexOf('/');
                const StringView authority = (slashCut == StringView::npos) ? pp : pp.mid(0, slashCut);
                if (authority.isEmpty())
                    return fail("proxy_pass missing upstream host in " + locCtx);

                const bool hasPort = (authority.indexOf(':') != StringView::npos);
                const bool isIpOrLocal = (authority == "localhost" || authority.startsWith("[") ||
                                          (authority[0] >= '0' && authority[0] <= '9'));
                if (!hasPort && !isIpOrLocal)
                {
                    bool foundUpstream = false;
                    for (const auto& up : upstreams)
                    {
                        if (up.name == authority)
                        {
                            if (up.servers.isEmpty())
                                return fail("Upstream '" + up.name + "' referenced in " + locCtx + " has no servers");
                            foundUpstream = true;
                            break;
                        }
                    }
                    if (!foundUpstream)
                        return fail("Undefined upstream '" + authority.toString() + "' in " + locCtx);
                }
            }
            return true;
        }

        static void skipUnknownBlock(const StringList& tokens, sizetype& pos)
        {
            int depth = 1;
            while (pos < tokens.size() && depth > 0)
            {
                if (tokens[pos] == "{")
                    ++depth;
                else if (tokens[pos] == "}")
                    --depth;
                ++pos;
            }
        }

        static StringList readDirectiveArgs(const StringList& tokens, sizetype& pos)
        {
            StringList args;
            while (pos < tokens.size() && tokens[pos] != ";" && tokens[pos] != "{" && tokens[pos] != "}")
            {
                args.append(tokens[pos]);
                ++pos;
            }
            if (pos < tokens.size() && tokens[pos] == ";")
                ++pos;
            return args;
        }

        bool parseInternal(StringView text, StringView baseDir, StringList& visitedFiles)
        {
            const StringList tokens = WebServerDetail::tokenizeConfig(text);
            sizetype pos = 0;
            return parseScope(tokens, pos, baseDir, visitedFiles, false);
        }

        bool parseScope(const StringList& tokens, sizetype& pos, StringView baseDir, StringList& visitedFiles, bool stopAtBrace)
        {
            while (pos < tokens.size())
            {
                const String& tok = tokens[pos];
                if (tok == "}")
                {
                    if (stopAtBrace)
                    {
                        ++pos;
                        return true;
                    }
                    lastError = "Unexpected '}' in nginx config";
                    return false;
                }
                ++pos;

                if (tok == "include")
                {
                    const StringList args = readDirectiveArgs(tokens, pos);
                    if (args.isEmpty())
                        continue;
                    const StringList files = WebServerDetail::expandIncludePaths(args[0].view(), baseDir, fileOverrides);
                    for (const auto& f : files)
                    {
                        const String canon = FileInfo(f).canonicalFilePath();
                        const String key = canon.isEmpty() ? f : canon;
                        if (visitedFiles.contains(key))
                        {
                            lastError = "Cyclic include detected: " + f;
                            return false;
                        }
                        if (!includedFiles.contains(f))
                            includedFiles.append(f);
                        visitedFiles.append(key);
                        const String effectivePath = resolveEffectivePath(f.view());
                        File subFile(effectivePath.view(), File::ReadOnly);
                        String subText;
                        if (subFile.isOpen())
                            subFile.readAll(subText);
                        const sizetype sl = f.lastIndexOf('/');
                        const String subDir = (sl == String::npos) ? String(".") : f.left(sl);
                        if (!parseInternal(subText.view(), subDir.view(), visitedFiles))
                            return false;
                        visitedFiles.removeAt(visitedFiles.size() - 1);
                    }
                }
                else if (tok == "http")
                {
                    if (pos < tokens.size() && tokens[pos] == "{")
                    {
                        ++pos;
                        if (!parseScope(tokens, pos, baseDir, visitedFiles, true))
                            return false;
                    }
                }
                else if (tok == "events" || tok == "stream" || tok == "types")
                {
                    if (pos < tokens.size() && tokens[pos] == "{")
                    {
                        ++pos;
                        skipUnknownBlock(tokens, pos);
                    }
                }
                else if (tok == "upstream")
                {
                    if (!parseUpstreamBlock(tokens, pos))
                        return false;
                }
                else if (tok == "map")
                {
                    if (!parseMapBlock(tokens, pos))
                        return false;
                }
                else if (tok == "server")
                {
                    if (!parseServerBlock(tokens, pos, baseDir, visitedFiles))
                        return false;
                }
                else if (tok == "gzip")
                {
                    const StringList args = readDirectiveArgs(tokens, pos);
                    if (!args.isEmpty())
                        gzipEnabled = (args[0] == "on");
                }
                else if (tok == "gzip_min_length")
                {
                    const StringList args = readDirectiveArgs(tokens, pos);
                    if (!args.isEmpty())
                        gzipMinLength = static_cast<sizetype>(args[0].toInt());
                }
                else if (tok == "allow")
                {
                    const StringList args = readDirectiveArgs(tokens, pos);
                    if (!args.isEmpty())
                        globalAclRules.emplace_back(AccessControlList::Action::Allow, args[0]);
                }
                else if (tok == "deny")
                {
                    const StringList args = readDirectiveArgs(tokens, pos);
                    if (!args.isEmpty())
                        globalAclRules.emplace_back(AccessControlList::Action::Deny, args[0]);
                }
                else if (tok == "limit_req_zone")
                {
                    limitReqZones.append(parseLimitReqZoneArgs(readDirectiveArgs(tokens, pos)));
                }
                else if (tok == "limit_req")
                {
                    hasGlobalLimitReq = true;
                    globalLimitReq = parseLimitReqArgs(readDirectiveArgs(tokens, pos));
                }
                else if (tok == "limit_req_status")
                {
                    const StringList args = readDirectiveArgs(tokens, pos);
                    if (!args.isEmpty())
                        globalLimitReqStatus = args[0].toInt();
                }
                else if (tok == "add_header")
                {
                    const StringList args = readDirectiveArgs(tokens, pos);
                    if (args.size() >= 2)
                        globalAddHeaders.push_back(WebServerAddHeader{args[0], args[1], args.size() >= 3 && args[2] == "always"});
                }
                else if (tok == "cors_preflight")
                {
                    const StringList args = readDirectiveArgs(tokens, pos);
                    if (!args.isEmpty())
                        globalCorsPreflight = (args[0] == "on");
                }
                else if (tok == "log_format")
                {
                    const StringList args = readDirectiveArgs(tokens, pos);
                    if (args.size() >= 2)
                    {
                        String pattern;
                        for (sizetype i = 1; i < args.size(); ++i)
                            pattern += args[i];
                        logFormats.push_back(WebServerLogFormat{args[0], std::move(pattern)});
                    }
                }
                else if (tok == "access_log")
                {
                    hasGlobalAccessLog = true;
                    globalAccessLog = parseAccessLogArgs(readDirectiveArgs(tokens, pos));
                }
                else if (tok.startsWith("auth_basic") || tok.startsWith("auth_jwt"))
                {
                    const StringList args = readDirectiveArgs(tokens, pos);
                    applyAuthDirective(tok, args, globalAuth);
                }
                else
                {
                    readDirectiveArgs(tokens, pos);
                    if (pos < tokens.size() && tokens[pos] == "{")
                    {
                        ++pos;
                        skipUnknownBlock(tokens, pos);
                    }
                    else if (!isKnownStandardDirective(tok.view()))
                    {
                        unknownDirectives.append(tok + " (in http/global scope)");
                    }
                }
            }
            if (stopAtBrace)
            {
                lastError = "Unexpected end of file: missing closing '}'";
                return false;
            }
            return true;
        }

        bool parseUpstreamBlock(const StringList& tokens, sizetype& pos)
        {
            if (pos >= tokens.size())
            {
                lastError = "Expected upstream name";
                return false;
            }
            UpstreamGroup group;
            group.name = tokens[pos++];
            if (pos >= tokens.size() || tokens[pos] != "{")
            {
                lastError = "Expected '{' after upstream " + group.name;
                return false;
            }
            ++pos;

            while (pos < tokens.size() && tokens[pos] != "}")
            {
                const String dir = tokens[pos++];
                const StringList args = readDirectiveArgs(tokens, pos);
                if (dir == "least_conn")
                {
                    group.policy = LoadBalancePolicy::LeastConnections;
                }
                else if (dir == "server" && !args.isEmpty())
                {
                    UpstreamServer srv;
                    String addr = args[0];
                    if (!addr.startsWith("http://") && !addr.startsWith("https://"))
                        addr = "http://" + addr;
                    srv.url = addr;
                    for (sizetype i = 1; i < args.size(); ++i)
                    {
                        if (args[i].startsWith("weight="))
                            srv.weight = args[i].mid(7).toInt();
                        else if (args[i].startsWith("max_fails="))
                            srv.maxFails = args[i].mid(10).toInt();
                        else if (args[i].startsWith("fail_timeout="))
                            srv.failTimeoutMs = WebServerDetail::parseDurationMs(args[i].mid(13).view(), 10000);
                        else if (args[i] == "backup")
                            srv.backup = true;
                    }
                    group.servers.append(std::move(srv));
                }
            }
            if (pos >= tokens.size() || tokens[pos] != "}")
            {
                lastError = "Missing closing '}' in upstream " + group.name;
                return false;
            }
            ++pos;
            upstreams.append(std::move(group));
            return true;
        }

        bool parseMapBlock(const StringList& tokens, sizetype& pos)
        {
            if (pos + 2 >= tokens.size())
            {
                lastError = "Invalid map block header";
                return false;
            }
            WebServerMapBlock block;
            block.sourceVar = tokens[pos++];
            block.targetVar = tokens[pos++];
            if (block.targetVar.startsWith("$"))
                block.targetVar = block.targetVar.mid(1);
            if (tokens[pos] != "{")
            {
                lastError = "Expected '{' in map block";
                return false;
            }
            ++pos;

            while (pos < tokens.size() && tokens[pos] != "}")
            {
                const String key = tokens[pos++];
                const StringList args = readDirectiveArgs(tokens, pos);
                if (args.isEmpty())
                    continue;
                if (key == "default")
                {
                    block.defaultValue = args[0];
                    continue;
                }
                WebServerMapRule r;
                r.value = args[0];
                if (key.startsWith("~*"))
                {
                    r.isRegex = true;
                    r.caseInsensitive = true;
                    r.pattern = key.mid(2);
                    r.compiledRegex = RegularExpression(r.pattern.view(), RegularExpression::CaseInsensitiveOption);
                }
                else if (key.startsWith("~"))
                {
                    r.isRegex = true;
                    r.pattern = key.mid(1);
                    r.compiledRegex = RegularExpression(r.pattern.view());
                }
                else
                {
                    r.pattern = key;
                }
                block.rules.append(std::move(r));
            }
            if (pos >= tokens.size() || tokens[pos] != "}")
            {
                lastError = "Missing closing '}' in map block";
                return false;
            }
            ++pos;
            maps.append(std::move(block));
            return true;
        }
        bool parseServerBlock(const StringList& tokens, sizetype& pos, StringView baseDir, StringList& visitedFiles)
        {
            if (pos >= tokens.size() || tokens[pos] != "{")
            {
                lastError = "Expected '{' after server";
                return false;
            }
            ++pos;

            WebServerVirtualHost srv;
            srv.gzipEnabled = gzipEnabled;
            srv.gzipMinLength = gzipMinLength;
            srv.hasLimitReq = hasGlobalLimitReq;
            srv.limitReq = globalLimitReq;
            srv.limitReqStatus = globalLimitReqStatus;
            srv.addHeaders = globalAddHeaders;
            srv.corsPreflight = globalCorsPreflight;
            srv.auth = globalAuth;
            srv.hasAccessLog = hasGlobalAccessLog;
            srv.accessLog = globalAccessLog;

            while (pos < tokens.size() && tokens[pos] != "}")
            {
                const String dir = tokens[pos++];
                if (dir == "include")
                {
                    const StringList args = readDirectiveArgs(tokens, pos);
                    if (args.isEmpty())
                        continue;
                    const StringList files = WebServerDetail::expandIncludePaths(args[0].view(), baseDir, fileOverrides);
                    for (const auto& f : files)
                    {
                        const String canon = FileInfo(f).canonicalFilePath();
                        const String key = canon.isEmpty() ? f : canon;
                        if (visitedFiles.contains(key))
                        {
                            lastError = "Cyclic include detected: " + f;
                            return false;
                        }
                        if (!includedFiles.contains(f))
                            includedFiles.append(f);
                        visitedFiles.append(key);
                        const String effectivePath = resolveEffectivePath(f.view());
                        File subFile(effectivePath.view(), File::ReadOnly);
                        String subText;
                        if (subFile.isOpen())
                            subFile.readAll(subText);
                        const sizetype sl = f.lastIndexOf('/');
                        const String subDir = (sl == String::npos) ? String(".") : f.left(sl);
                        const StringList subTokens = WebServerDetail::tokenizeConfig(subText.view());
                        sizetype subPos = 0;
                        while (subPos < subTokens.size())
                        {
                            const String subDirName = subTokens[subPos++];
                            if (subDirName == "location")
                            {
                                if (!parseLocationBlock(subTokens, subPos, srv))
                                    return false;
                            }
                            else
                            {
                                applyServerDirective(subDirName, readDirectiveArgs(subTokens, subPos), srv);
                            }
                        }
                        visitedFiles.removeAt(visitedFiles.size() - 1);
                    }
                }
                else if (dir == "location")
                {
                    if (!parseLocationBlock(tokens, pos, srv))
                        return false;
                }
                else
                {
                    const StringList args = readDirectiveArgs(tokens, pos);
                    if (pos < tokens.size() && tokens[pos] == "{")
                    {
                        ++pos;
                        skipUnknownBlock(tokens, pos);
                    }
                    else
                    {
                        applyServerDirective(dir, args, srv);
                    }
                }
            }
            if (pos >= tokens.size() || tokens[pos] != "}")
            {
                lastError = "Missing closing '}' in server block";
                return false;
            }
            ++pos;
            servers.append(std::move(srv));
            return true;
        }

        void applyServerDirective(const String& dir, const StringList& args, WebServerVirtualHost& srv)
        {
            if (dir == "listen")
                srv.listens.append(WebServerDetail::parseListenArgs(args));
            else if (dir == "server_name")
            {
                for (const auto& a : args)
                    srv.serverNames.append(a);
            }
            else if (dir == "ssl_certificate" && !args.isEmpty())
                srv.sslCertificate = args[0];
            else if (dir == "ssl_certificate_key" && !args.isEmpty())
                srv.sslCertificateKey = args[0];
            else if (dir == "gzip" && !args.isEmpty())
                srv.gzipEnabled = (args[0] == "on");
            else if (dir == "gzip_min_length" && !args.isEmpty())
                srv.gzipMinLength = static_cast<sizetype>(args[0].toInt());
            else if (dir == "root" && !args.isEmpty())
                srv.root = args[0];
            else if (dir == "try_files")
                srv.tryFiles = args;
            else if (dir == "allow" && !args.isEmpty())
                srv.aclRules.emplace_back(AccessControlList::Action::Allow, args[0]);
            else if (dir == "deny" && !args.isEmpty())
                srv.aclRules.emplace_back(AccessControlList::Action::Deny, args[0]);
            else if (dir == "limit_req")
            {
                srv.hasLimitReq = true;
                srv.limitReq = parseLimitReqArgs(args);
            }
            else if (dir == "limit_req_status" && !args.isEmpty())
                srv.limitReqStatus = args[0].toInt();
            else if (dir == "add_header" && args.size() >= 2)
                srv.addHeaders.push_back(WebServerAddHeader{args[0], args[1], args.size() >= 3 && args[2] == "always"});
            else if (dir == "cors_preflight" && !args.isEmpty())
                srv.corsPreflight = (args[0] == "on");
            else if (dir == "access_log")
            {
                srv.hasAccessLog = true;
                srv.accessLog = parseAccessLogArgs(args);
            }
            else if (applyAuthDirective(dir, args, srv.auth))
            {
            }
            else if (!isKnownStandardDirective(dir.view()))
                unknownDirectives.append(dir + " (in server block)");
        }

        static WebServerLimitReqZone parseLimitReqZoneArgs(const StringList& args)
        {
            WebServerLimitReqZone z;
            if (args.size() < 3)
            {
                z.valid = false;
                return z;
            }
            z.keyVariable = args[0];
            z.valid = false;
            bool gotZone = false;
            bool gotRate = false;
            for (sizetype i = 1; i < args.size(); ++i)
            {
                if (args[i].startsWith("zone="))
                {
                    String spec = args[i].mid(5);
                    const auto colon = spec.view().splitOnce(':');
                    z.name = colon ? String(colon.first) : spec;
                    gotZone = !z.name.isEmpty();
                }
                else if (args[i].startsWith("rate="))
                {
                    String r = args[i].mid(5);
                    if (r.endsWith("r/s"))
                    {
                        bool ok = false;
                        const double val = r.left(r.size() - 3).toDouble(&ok);
                        if (ok && val > 0.0)
                        {
                            z.ratePerSecond = val;
                            gotRate = true;
                        }
                    }
                    else if (r.endsWith("r/m"))
                    {
                        bool ok = false;
                        const double val = r.left(r.size() - 3).toDouble(&ok);
                        if (ok && val > 0.0)
                        {
                            z.ratePerSecond = val / 60.0;
                            gotRate = true;
                        }
                    }
                }
            }
            z.valid = (gotZone && gotRate);
            return z;
        }

        static WebServerLimitReqDirective parseLimitReqArgs(const StringList& args)
        {
            WebServerLimitReqDirective d;
            for (const auto& a : args)
            {
                if (a.startsWith("zone="))
                    d.zoneName = a.mid(5);
                else if (a.startsWith("burst="))
                    d.burst = a.mid(6).toDouble();
                else if (a == "nodelay")
                    d.nodelay = true;
            }
            return d;
        }

        static bool isKnownStandardDirective(StringView dir) noexcept
        {
            static const char* const kKnown[] = {
                "worker_processes", "worker_connections", "pid", "user",
                "error_log", "access_log", "log_format",
                "sendfile", "tcp_nopush", "tcp_nodelay", "keepalive_timeout",
                "types_hash_max_size", "server_names_hash_bucket_size",
                "default_type", "client_max_body_size", "client_body_timeout",
                "send_timeout", "resolver", "resolver_timeout",
                "ssl_protocols", "ssl_ciphers", "ssl_prefer_server_ciphers",
                "ssl_session_cache", "ssl_session_timeout", "ssl_session_tickets",
                "ssl_dhparam", "ssl_stapling", "ssl_stapling_verify", "ssl_trusted_certificate",
                "proxy_http_version", "proxy_buffering", "proxy_request_buffering",
                "proxy_cache_bypass", "proxy_send_timeout", "proxy_next_upstream",
                "gzip_vary", "gzip_proxied", "gzip_comp_level", "gzip_buffers",
                "gzip_http_version", "gzip_types", "gzip_disable",
                "expires", "charset", "index", "error_page",
                "limit_req", "limit_req_zone", "limit_conn", "limit_conn_zone"
            };
            for (const char* k : kKnown)
            {
                if (dir == k)
                    return true;
            }
            return false;
        }

        String resolveEffectivePath(StringView targetPath) const
        {
            const String targetStr = targetPath.toString();
            const String canon = FileInfo(targetPath).canonicalFilePath();
            for (const auto& ov : fileOverrides)
            {
                if (ov.first == targetStr || (!canon.isEmpty() && ov.first == canon))
                    return ov.second;
            }
            return targetStr;
        }

        bool parseLocationBlock(const StringList& tokens, sizetype& pos, WebServerVirtualHost& srv)
        {
            WebServerLocationConfig loc;
            if (pos < tokens.size() && tokens[pos] == "=")
            {
                loc.exactMatch = true;
                ++pos;
            }
            else if (pos < tokens.size() && tokens[pos] == "^~")
            {
                loc.priorityPrefix = true;
                ++pos;
            }
            if (pos >= tokens.size())
            {
                lastError = "Expected path in location block";
                return false;
            }
            loc.path = tokens[pos++];
            if (pos >= tokens.size() || tokens[pos] != "{")
            {
                lastError = "Expected '{' after location " + loc.path;
                return false;
            }
            ++pos;

            while (pos < tokens.size() && tokens[pos] != "}")
            {
                const String dir = tokens[pos++];
                const StringList args = readDirectiveArgs(tokens, pos);
                if (dir == "return" && !args.isEmpty())
                {
                    loc.hasReturn = true;
                    loc.returnCode = args[0].toInt();
                    if (args.size() >= 2)
                        loc.returnTarget = args[1];
                }
                else if (dir == "proxy_pass" && !args.isEmpty())
                    loc.proxyPass = args[0];
                else if (dir == "proxy_set_header" && args.size() >= 2)
                    loc.proxySetHeaders.emplace_back(args[0], args[1]);
                else if (dir == "proxy_redirect" && !args.isEmpty())
                {
                    if (args[0] == "off")
                        loc.hasProxyRedirectOff = true;
                    else if (args.size() >= 2)
                    {
                        loc.proxyRedirectFrom = args[0];
                        loc.proxyRedirectTo = args[1];
                    }
                }
                else if (dir == "proxy_ssl_verify" && !args.isEmpty())
                    loc.proxySslVerify = (args[0] == "on");
                else if (dir == "proxy_connect_timeout" && !args.isEmpty())
                    loc.proxyConnectTimeoutMs = WebServerDetail::parseDurationMs(args[0].view(), 5000);
                else if (dir == "proxy_read_timeout" && !args.isEmpty())
                    loc.proxyReadTimeoutMs = WebServerDetail::parseDurationMs(args[0].view(), 15000);
                else if (dir == "root" && !args.isEmpty())
                    loc.root = args[0];
                else if (dir == "alias" && !args.isEmpty())
                    loc.alias = args[0];
                else if (dir == "autoindex" && !args.isEmpty())
                    loc.autoindex = (args[0] == "on");
                else if (dir == "try_files")
                    loc.tryFiles = args;
                else if (dir == "add_header" && args.size() >= 2)
                    loc.addHeaders.push_back(WebServerAddHeader{args[0], args[1], args.size() >= 3 && args[2] == "always"});
                else if (dir == "cors_preflight" && !args.isEmpty())
                {
                    loc.hasCorsPreflightOverride = true;
                    loc.corsPreflight = (args[0] == "on");
                }
                else if (dir == "allow" && !args.isEmpty())
                    loc.aclRules.emplace_back(AccessControlList::Action::Allow, args[0]);
                else if (dir == "deny" && !args.isEmpty())
                    loc.aclRules.emplace_back(AccessControlList::Action::Deny, args[0]);
                else if (dir == "gzip" && !args.isEmpty())
                {
                    loc.hasGzipOverride = true;
                    loc.gzipEnabled = (args[0] == "on");
                }
                else if (dir == "limit_req")
                {
                    loc.hasLimitReq = true;
                    loc.limitReq = parseLimitReqArgs(args);
                }
                else if (dir == "limit_req_status" && !args.isEmpty())
                {
                    loc.limitReqStatus = args[0].toInt();
                }
                else if (dir == "access_log")
                {
                    loc.hasAccessLogOverride = true;
                    loc.accessLog = parseAccessLogArgs(args);
                }
                else if (applyAuthDirective(dir, args, loc.auth))
                {
                }
                else if (!isKnownStandardDirective(dir.view()))
                {
                    unknownDirectives.append(dir + " (in location " + loc.path + ")");
                }
            }
            if (pos >= tokens.size() || tokens[pos] != "}")
            {
                lastError = "Missing closing '}' in location " + loc.path;
                return false;
            }
            ++pos;
            srv.locations.append(std::move(loc));
            return true;
        }
    };
    /// @brief Live-reloadable HTTP/HTTPS web server & reverse proxy driven by WebServerConfig (supports FileSystemWatcher & SIGHUP/systemctl reload).
    class WebServer
    {
    public:
        using Handler = HttpServer::Handler;
        using ReloadCallback = std::function<void(bool success, const String& error)>;

        WebServer() = default;

        ~WebServer()
        {
            enableAutoReload(false);
            enableSignalReload(false);
        }

        WebServer(const WebServer&) = delete;
        WebServer& operator=(const WebServer&) = delete;

        void onReloaded(ReloadCallback cb)
        {
            MutexLocker lock(reloadMutex);
            reloadCallback = std::move(cb);
        }

        uint64 reloadCount() const noexcept
        {
            return successfulReloads.load();
        }

        /// @brief Automatically watches nginx.conf, included files, and TLS certificates via FileSystemWatcher and reloads on change.
        void enableAutoReload(bool enabled = true, int debounceMs = 150)
        {
            autoReloadEnabled.store(enabled);
            autoReloadDebounceMs.store(debounceMs > 20 ? debounceMs : 20);
            if (!enabled)
            {
                watcher.clear();
                Thread::Ptr toJoin;
                List<Thread::Ptr> retiredToJoin;
                {
                    MutexLocker lock(debounceMutex);
                    toJoin = std::move(debounceThread);
                    retiredToJoin = std::move(retiredDebounceThreads);
                }
                if (toJoin)
                    toJoin->wait();
                for (auto& t : retiredToJoin)
                {
                    if (t)
                        t->wait();
                }
                return;
            }
            watcher.setPollInterval(50);
            watcher.onChange([this](const FileChange& change) {
                if (!autoReloadEnabled.load())
                    return;
                if (!isWatchedTarget(change.path))
                    return;
                scheduleDebouncedReload();
            });
            refreshWatchedPaths();
        }

        /// @brief Enables SIGHUP handling so `systemctl reload` (ExecReload=/bin/kill -HUP $MAINPID) hot-reloads configuration.
        void flushAccessLogs()
        {
            MutexLocker lock(accessLoggersMutex);
            for (sizetype i = 0; i < activeAccessLoggers.size(); ++i)
            {
                if (auto logger = activeAccessLoggers[i].lock())
                    logger->flush();
            }
        }

        void reopenAccessLogs()
        {
            MutexLocker lock(accessLoggersMutex);
            for (sizetype i = 0; i < activeAccessLoggers.size(); ++i)
            {
                if (auto logger = activeAccessLoggers[i].lock())
                    logger->reopen();
            }
        }

        void enableSignalReload(bool enabled = true)
        {
#if !defined(_WIN32)
            if (!enabled)
            {
                signalPumpRunning.store(false);
                if (signalPumpThread)
                {
                    signalPumpThread->wait();
                    signalPumpThread.reset();
                }
                return;
            }
            struct sigaction sa{};
            sa.sa_handler = &WebServer::handleSighup;
            sigemptyset(&sa.sa_mask);
            sa.sa_flags = SA_RESTART;
            ::sigaction(SIGHUP, &sa, nullptr);

            struct sigaction saUsr1{};
            saUsr1.sa_handler = &WebServer::handleSigusr1;
            sigemptyset(&saUsr1.sa_mask);
            saUsr1.sa_flags = SA_RESTART;
            ::sigaction(SIGUSR1, &saUsr1, nullptr);

            if (!signalPumpRunning.exchange(true))
            {
                lastObservedSighup.store(globalSighupCounter().load());
                lastObservedSigusr1.store(globalSigusr1Counter().load());
                signalPumpThread = Thread::create([this](Thread&) {
                    while (signalPumpRunning.load())
                    {
                        Thread::msleep(50);
                        const uint64 cur = globalSighupCounter().load();
                        const uint64 prev = lastObservedSighup.load();
                        if (cur != prev)
                        {
                            lastObservedSighup.store(cur);
                            reload();
                        }
                        const uint64 curUsr1 = globalSigusr1Counter().load();
                        const uint64 prevUsr1 = lastObservedSigusr1.load();
                        if (curUsr1 != prevUsr1)
                        {
                            lastObservedSigusr1.store(curUsr1);
                            reopenAccessLogs();
                        }
                    }
                });
                signalPumpThread->start();
            }
#else
            if (!enabled)
            {
                signalPumpRunning.store(false);
                if (signalPumpThread)
                {
                    signalPumpThread->wait();
                    signalPumpThread.reset();
                }
                return;
            }
            ::SetConsoleCtrlHandler(&WebServer::handleWindowsBreak, TRUE);
            if (!signalPumpRunning.exchange(true))
            {
                lastObservedSighup.store(globalSighupCounter().load());
                signalPumpThread = Thread::create([this](Thread&) {
                    const String eventName = "Local\\KiteEdgeReload_" + String::number(::GetCurrentProcessId());
                    HANDLE hEvent = ::CreateEventA(nullptr, FALSE, FALSE, eventName.c_str());
                    while (signalPumpRunning.load())
                    {
                        if (hEvent != nullptr && ::WaitForSingleObject(hEvent, 50) == WAIT_OBJECT_0)
                        {
                            reload();
                            continue;
                        }
                        if (hEvent == nullptr)
                            Thread::msleep(50);
                        const uint64 cur = globalSighupCounter().load();
                        const uint64 prev = lastObservedSighup.load();
                        if (cur != prev)
                        {
                            lastObservedSighup.store(cur);
                            reload();
                        }
                    }
                    if (hEvent != nullptr)
                        ::CloseHandle(hEvent);
                });
                signalPumpThread->start();
            }
#endif
        }

        HttpServer& httpServer() noexcept
        {
            return server;
        }

        HttpProxy& reverseProxy() noexcept
        {
            return proxy;
        }

        const WebServerConfig& configuration() const noexcept
        {
            return activeConfig;
        }

        static constexpr sizetype kAllServerBlocks = static_cast<sizetype>(-1);

        bool loadFromFile(StringView configPath, sizetype serverBlockIndex = 0)
        {
            MutexLocker lock(reloadMutex);
            WebServerConfig parsed;
            if (!parsed.loadFromFile(configPath))
            {
                lastError = parsed.errorString();
                return false;
            }
            const bool ok = applyConfig(std::move(parsed), serverBlockIndex);
            if (ok)
            {
                activeServerBlockIndex = serverBlockIndex;
                if (autoReloadEnabled.load())
                    refreshWatchedPaths();
            }
            return ok;
        }

        bool loadAllFromFile(StringView configPath)
        {
            return loadFromFile(configPath, kAllServerBlocks);
        }

        bool loadFromString(StringView configText, StringView baseDir = ".", sizetype serverBlockIndex = 0)
        {
            WebServerConfig parsed;
            if (!parsed.parseString(configText, baseDir))
            {
                lastError = parsed.errorString();
                return false;
            }
            const bool ok = applyConfig(std::move(parsed), serverBlockIndex);
            if (ok)
                activeServerBlockIndex = serverBlockIndex;
            return ok;
        }

        bool loadAllFromString(StringView configText, StringView baseDir = ".")
        {
            return loadFromString(configText, baseDir, kAllServerBlocks);
        }

        bool loadConfig(WebServerConfig config, sizetype serverBlockIndex = kAllServerBlocks)
        {
            MutexLocker lock(reloadMutex);
            if (!config.validateSemantics(&lastError))
                return false;
            const bool ok = applyConfig(std::move(config), serverBlockIndex);
            if (ok)
            {
                activeServerBlockIndex = serverBlockIndex;
                if (autoReloadEnabled.load())
                    refreshWatchedPaths();
            }
            return ok;
        }

        bool reload()
        {
            return reload(activeServerBlockIndex);
        }

        bool reload(sizetype serverBlockIndex)
        {
            MutexLocker lock(reloadMutex);
            String pathCopy = activeConfig.sourceFilePath;
            if (pathCopy.isEmpty())
            {
                lastError = "No source config file path recorded for reload()";
                if (reloadCallback)
                    reloadCallback(false, lastError);
                return false;
            }
            WebServerConfig parsed;
            if (!parsed.loadFromFile(pathCopy.view()))
            {
                lastError = parsed.errorString();
                if (reloadCallback)
                    reloadCallback(false, lastError);
                return false;
            }
            const bool ok = applyConfig(std::move(parsed), serverBlockIndex);
            if (ok)
            {
                activeServerBlockIndex = serverBlockIndex;
                successfulReloads.fetch_add(1);
                if (autoReloadEnabled.load())
                    refreshWatchedPaths();
            }
            if (reloadCallback)
                reloadCallback(ok, lastError);
            return ok;
        }

        /// @brief Validates a staged temporary config file, atomically replaces targetFilePath, and reloads live.
        bool deployConfigFromFile(StringView stagedTempPath, StringView targetFilePath = {}, bool triggerReload = true)
        {
            MutexLocker lock(reloadMutex);
            const String target = targetFilePath.isEmpty() ? activeConfig.sourceFilePath : targetFilePath.toString();
            if (target.isEmpty())
            {
                lastError = "Target configuration file path is empty";
                if (reloadCallback)
                    reloadCallback(false, lastError);
                return false;
            }

            const sizetype slash = target.lastIndexOf('/');
            const sizetype bslash = target.lastIndexOf('\\');
            const sizetype sep = (slash == String::npos)
                                     ? bslash
                                     : ((bslash == String::npos) ? slash : std::max(slash, bslash));
            const String targetBaseDir = (sep == String::npos) ? String(".") : target.left(sep);

            String validationErr;
            if (!WebServerConfig::validateFile(stagedTempPath, &validationErr, targetBaseDir.view()))
            {
                lastError = validationErr;
                if (reloadCallback)
                    reloadCallback(false, lastError);
                return false;
            }

            const bool wasAutoReload = autoReloadEnabled.load();
            if (wasAutoReload)
                autoReloadEnabled.store(false);

            const String stagedStr = stagedTempPath.toString();
            if (File::exists(target.view()))
                File::remove(target);
            if (!File::rename(stagedStr, target))
            {
                if (!File(stagedStr).copy(target, true))
                {
                    lastError = "Failed to replace config file '" + target + "' from '" + stagedStr + "'";
                    if (wasAutoReload)
                        autoReloadEnabled.store(true);
                    if (reloadCallback)
                        reloadCallback(false, lastError);
                    return false;
                }
                File::remove(stagedStr);
            }

            bool ok = true;
            if (triggerReload && !activeConfig.sourceFilePath.isEmpty())
            {
                WebServerConfig parsed;
                if (!parsed.loadFromFile(activeConfig.sourceFilePath.view()))
                {
                    lastError = parsed.errorString();
                    ok = false;
                }
                else
                {
                    ok = applyConfig(std::move(parsed), activeServerBlockIndex);
                    if (ok)
                        successfulReloads.fetch_add(1);
                }
            }
            else
            {
                lastError.clear();
            }

            if (wasAutoReload)
            {
                autoReloadEnabled.store(true);
                refreshWatchedPaths();
            }
            if (reloadCallback)
                reloadCallback(ok, lastError);
            return ok;
        }

        bool deployIncludeFile(
            StringView stagedTempPath,
            StringView targetIncludePath,
            bool triggerReload = true
        )
        {
            MutexLocker lock(reloadMutex);
            if (activeConfig.sourceFilePath.isEmpty())
            {
                lastError = "No active main configuration file loaded for deployIncludeFile()";
                if (reloadCallback)
                    reloadCallback(false, lastError);
                return false;
            }
            if (targetIncludePath.isEmpty())
            {
                lastError = "Target include file path is empty";
                if (reloadCallback)
                    reloadCallback(false, lastError);
                return false;
            }

            String validationErr;
            if (!WebServerConfig::validateIncludeFile(
                    activeConfig.sourceFilePath.view(),
                    targetIncludePath,
                    stagedTempPath,
                    &validationErr
                ))
            {
                lastError = validationErr;
                if (reloadCallback)
                    reloadCallback(false, lastError);
                return false;
            }

            const bool wasAutoReload = autoReloadEnabled.load();
            if (wasAutoReload)
                autoReloadEnabled.store(false);

            const String stagedStr = stagedTempPath.toString();
            const String targetStr = targetIncludePath.toString();
            if (File::exists(targetStr.view()))
                File::remove(targetStr);
            if (!File::rename(stagedStr, targetStr))
            {
                if (!File(stagedStr).copy(targetStr, true))
                {
                    lastError = "Failed to replace include file '" + targetStr + "' from '" + stagedStr + "'";
                    if (wasAutoReload)
                        autoReloadEnabled.store(true);
                    if (reloadCallback)
                        reloadCallback(false, lastError);
                    return false;
                }
                File::remove(stagedStr);
            }

            bool ok = true;
            if (triggerReload)
            {
                WebServerConfig parsed;
                if (!parsed.loadFromFile(activeConfig.sourceFilePath.view()))
                {
                    lastError = parsed.errorString();
                    ok = false;
                }
                else
                {
                    ok = applyConfig(std::move(parsed), activeServerBlockIndex);
                    if (ok)
                        successfulReloads.fetch_add(1);
                }
            }
            else
            {
                lastError.clear();
            }

            if (wasAutoReload)
            {
                autoReloadEnabled.store(true);
                refreshWatchedPaths();
            }
            if (reloadCallback)
                reloadCallback(ok, lastError);
            return ok;
        }

        bool listen(const HostAddress& address = HostAddress::Any, uint16 port = 0, int backlog = 128)
        {
            return server.listen(address, port, backlog);
        }

        bool listenSsl(
            const HostAddress& address,
            uint16 port,
            StringView certPath,
            StringView keyPath,
            int backlog = 128
        )
        {
            return server.listenSsl(address, port, certPath, keyPath, backlog);
        }

        void stop()
        {
            enableAutoReload(false);
            enableSignalReload(false);
            proxy.stop();
            for (auto& vh : vhostRuntimes)
            {
                if (vh)
                    vh->proxy.stop();
            }
            server.stop();
        }

        uint16 serverPort() const noexcept
        {
            return server.serverPort();
        }

        const String& errorString() const noexcept
        {
            return lastError;
        }

        void get(StringView pattern, Handler handler)
        {
            route({"GET"}, {String(pattern)}, std::move(handler));
        }

        void post(StringView pattern, Handler handler)
        {
            route({"POST"}, {String(pattern)}, std::move(handler));
        }

        void put(StringView pattern, Handler handler)
        {
            route({"PUT"}, {String(pattern)}, std::move(handler));
        }

        void patch(StringView pattern, Handler handler)
        {
            route({"PATCH"}, {String(pattern)}, std::move(handler));
        }

        void del(StringView pattern, Handler handler)
        {
            route({"DELETE"}, {String(pattern)}, std::move(handler));
        }

        void any(StringView pattern, Handler handler)
        {
            route({}, {String(pattern)}, std::move(handler));
        }

        void getForHost(StringView serverName, StringView pattern, Handler handler)
        {
            routeForHost(serverName, {"GET"}, {String(pattern)}, std::move(handler));
        }

        void postForHost(StringView serverName, StringView pattern, Handler handler)
        {
            routeForHost(serverName, {"POST"}, {String(pattern)}, std::move(handler));
        }

        void putForHost(StringView serverName, StringView pattern, Handler handler)
        {
            routeForHost(serverName, {"PUT"}, {String(pattern)}, std::move(handler));
        }

        void patchForHost(StringView serverName, StringView pattern, Handler handler)
        {
            routeForHost(serverName, {"PATCH"}, {String(pattern)}, std::move(handler));
        }

        void delForHost(StringView serverName, StringView pattern, Handler handler)
        {
            routeForHost(serverName, {"DELETE"}, {String(pattern)}, std::move(handler));
        }

        void anyForHost(StringView serverName, StringView pattern, Handler handler)
        {
            routeForHost(serverName, {}, {String(pattern)}, std::move(handler));
        }

        void route(const StringList& methods, const StringList& patterns, Handler handler)
        {
            routeForHost({}, methods, patterns, std::move(handler));
        }

        void routeForHost(StringView serverName, const StringList& methods, const StringList& patterns, Handler handler)
        {
            if (!handler || patterns.isEmpty())
                return;
            MutexLocker lock(reloadMutex);
            customRoutes.push_back(CustomRouteEntry{serverName.toString(), methods, patterns, std::move(handler)});
            if (!activeConfig.servers.isEmpty())
            {
                WebServerConfig cfgCopy = activeConfig;
                applyConfig(std::move(cfgCopy), activeServerBlockIndex);
            }
            else
            {
                const auto& entry = customRoutes.back();
                server.route(entry.methods, entry.patterns, entry.handler);
            }
        }

        void setFallbackHandler(Handler handler)
        {
            MutexLocker lock(reloadMutex);
            customFallbackHandler = std::move(handler);
            if (!activeConfig.servers.isEmpty())
            {
                WebServerConfig cfgCopy = activeConfig;
                applyConfig(std::move(cfgCopy), activeServerBlockIndex);
            }
            else
            {
                server.setNotFoundHandler(customFallbackHandler);
            }
        }

        void setNotFoundHandler(Handler handler)
        {
            setFallbackHandler(std::move(handler));
        }

        void clearRoutes()
        {
            MutexLocker lock(reloadMutex);
            customRoutes.clear();
            if (!activeConfig.servers.isEmpty())
            {
                WebServerConfig cfgCopy = activeConfig;
                applyConfig(std::move(cfgCopy), activeServerBlockIndex);
            }
            else
            {
                server.clearRoutes();
            }
        }
    private:
        struct CustomRouteEntry
        {
            String serverName;
            StringList methods;
            StringList patterns;
            Handler handler;
        };

        static bool isIpAllowedByList(const List<Pair<AccessControlList::Action, String>>& rules, StringView ip)
        {
            if (rules.isEmpty())
                return true;
            AccessControlList acl;
            for (const auto& r : rules)
                acl.addRule(r.first, r.second.view());
            return acl.isAllowed(ip);
        }

        static bool isDefaultAddHeaderStatus(int statusCode) noexcept
        {
            switch (statusCode)
            {
                case 200:
                case 201:
                case 204:
                case 206:
                case 301:
                case 302:
                case 303:
                case 304:
                case 307:
                case 308:
                    return true;
                default:
                    return false;
            }
        }

        static KeyValueList evaluateAddHeaders(
            const List<WebServerAddHeader>& headers,
            const HttpRequest& req,
            bool isHttps,
            int statusCode,
            const List<WebServerMapBlock>& mapsSnapshot
        )
        {
            KeyValueList out;
            const bool isSuccessStatus = isDefaultAddHeaderStatus(statusCode);
            for (const auto& h : headers)
            {
                if (!h.always && !isSuccessStatus)
                    continue;
                out.emplace_back(
                    h.name, WebServerDetail::expandVariables(h.value.view(), req, isHttps, mapsSnapshot)
                );
            }
            return out;
        }

        static bool hasCorsOriginHeader(const List<WebServerAddHeader>& headers) noexcept
        {
            for (const auto& h : headers)
            {
                if (HttpDetail::equalsIgnoreCase(h.name.view(), "Access-Control-Allow-Origin"))
                    return true;
            }
            return false;
        }

        class WebServerAccessLogger
        {
        public:
            enum class SinkKind
            {
                FileSink,
                StderrSink,
                StdoutSink
            };

            WebServerAccessLogger(StringView path, StringView formatPattern)
                : filePath(path.toString()), pattern(formatPattern.toString())
            {
                if (pattern.isEmpty())
                {
                    pattern = "$remote_addr - $remote_user [$time_local] \"$request\" "
                              "$status $body_bytes_sent \"$http_referer\" \"$http_user_agent\"";
                }
                if (filePath == "stderr")
                {
                    sink = SinkKind::StderrSink;
                }
                else if (filePath == "stdout")
                {
                    sink = SinkKind::StdoutSink;
                }
                else
                {
                    sink = SinkKind::FileSink;
                    openLocked();
                }
            }

            ~WebServerAccessLogger()
            {
                flush();
            }

            void flush()
            {
                MutexLocker lock(mutex);
                flushLocked();
            }

            void reopen()
            {
                MutexLocker lock(mutex);
                if (sink != SinkKind::FileSink)
                    return;
                flushLocked();
                if (outFile.isOpen())
                    outFile.close();
                openLocked();
            }

            void log(
                const HttpRequest& req,
                bool isHttps,
                int statusCode,
                uint64 bodyBytesSent,
                double requestTimeSec,
                StringView remoteUser
            )
            {
                const String userStr = remoteUser.isEmpty() ? String("-") : remoteUser.toString();
                const String timeLocal = DateTime::currentDateTime().toString("%d/%b/%Y:%H:%M:%S %z");
                const String reqLine = req.method() + " " + req.path() + " HTTP/1.1";
                const String referer = req.header("Referer").isEmpty() ? String("-") : req.header("Referer");
                const String userAgent = req.header("User-Agent").isEmpty() ? String("-") : req.header("User-Agent");

                String line;
                line.reserve(pattern.size() + 128);
                sizetype i = 0;
                while (i < pattern.size())
                {
                    if (pattern[i] != '$')
                    {
                        line.append(pattern[i]);
                        ++i;
                        continue;
                    }
                    sizetype start = i + 1;
                    sizetype end = start;
                    while (end < pattern.size())
                    {
                        const char c = pattern[end];
                        const bool isIdent = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                                             (c >= '0' && c <= '9') || c == '_';
                        if (!isIdent)
                            break;
                        ++end;
                    }
                    if (end == start)
                    {
                        line.append('$');
                        ++i;
                        continue;
                    }
                    const StringView varName = pattern.view().sliced(start, end - start);
                    i = end;
                    if (varName == "remote_user")
                        line += userStr;
                    else if (varName == "time_local")
                        line += timeLocal;
                    else if (varName == "request")
                        line += reqLine;
                    else if (varName == "request_method")
                        line += req.method();
                    else if (varName == "status")
                        line += String::number(statusCode);
                    else if (varName == "body_bytes_sent")
                        line += String::number(bodyBytesSent);
                    else if (varName == "request_time")
                        line += String::number(requestTimeSec, 3);
                    else if (varName == "http_referer")
                        line += referer;
                    else if (varName == "http_user_agent")
                        line += userAgent;
                    else
                        line += WebServerDetail::resolveHttpVariable(varName, req, isHttps);
                }

                MutexLocker lock(mutex);
                if (sink == SinkKind::StderrSink)
                {
                    eprintln("{}", line);
                    return;
                }
                if (sink == SinkKind::StdoutSink)
                {
                    println("{}", line);
                    return;
                }
                line.append('\n');
                writeBuffer += line;
                if (writeBuffer.size() >= 4096)
                    flushLocked();
            }

        private:
            void openLocked()
            {
                const sizetype slash = filePath.lastIndexOf('/');
                if (slash != StringView::npos && slash > 0)
                    Dir().mkpath(filePath.left(slash).view());
                outFile.setFileName(filePath);
                outFile.open(static_cast<File::OpenMode>(File::WriteOnly | File::Append));
            }

            void flushLocked()
            {
                if (sink != SinkKind::FileSink)
                    return;
                if (!outFile.isOpen())
                    openLocked();
                if (outFile.isOpen() && !writeBuffer.isEmpty())
                {
                    outFile.write(writeBuffer.view());
                    outFile.flush();
                    writeBuffer.clear();
                }
            }

            Mutex mutex;
            SinkKind sink = SinkKind::FileSink;
            String filePath;
            String pattern;
            String writeBuffer;
            File outFile;
        };

        class WebServerRouteAuthRuntime
        {
        public:
            static std::shared_ptr<WebServerRouteAuthRuntime> create(const WebServerAuthConfig& cfg)
            {
                if (!cfg.basicEnabled && !cfg.jwtEnabled)
                    return nullptr;
                auto rt = std::make_shared<WebServerRouteAuthRuntime>();
                rt->basicEnabled = cfg.basicEnabled;
                rt->basicRealm = cfg.basicRealm.isEmpty() ? String("Restricted") : cfg.basicRealm;
                rt->jwtEnabled = cfg.jwtEnabled;
                rt->jwtRealm = cfg.jwtRealm.isEmpty() ? String("API") : cfg.jwtRealm;
#ifdef KITE_ENABLE_SSL
                if (cfg.basicEnabled && !cfg.basicUserFile.isEmpty())
                    rt->htpasswd.loadFromFile(cfg.basicUserFile.view());
                if (cfg.jwtEnabled)
                {
                    if (!cfg.jwtPublicKeyFile.isEmpty())
                        rt->jwtVerifier.loadPublicKeyFromFile(cfg.jwtPublicKeyFile.view(), cfg.jwtIssuer.view());
                    else if (!cfg.jwtSecret.isEmpty())
                        rt->jwtVerifier.configure(cfg.jwtSecret.view(), cfg.jwtIssuer.view());
                    else if (!cfg.jwtSecretFile.isEmpty())
                        rt->jwtVerifier.loadSecretFromFile(cfg.jwtSecretFile.view(), cfg.jwtIssuer.view());
                }
#endif
                return rt;
            }

            bool authorize(const HttpRequest& req, HttpResponse* outChallenge, String* outUser) const
            {
                const String authHdr = req.header("Authorization");
#ifdef KITE_ENABLE_SSL
                if (basicEnabled && jwtEnabled)
                {
                    if (htpasswd.verifyAuthorizationHeader(authHdr.view(), outUser))
                        return true;
                    if (jwtVerifier.verifyAuthorizationHeader(authHdr.view(), outUser))
                        return true;
                    if (outChallenge)
                    {
                        *outChallenge = HttpResponse(401, "Unauthorized");
                        outChallenge->setHeader("WWW-Authenticate", "Basic realm=\"" + basicRealm + "\"");
                    }
                    return false;
                }
                if (basicEnabled)
                {
                    if (htpasswd.verifyAuthorizationHeader(authHdr.view(), outUser))
                        return true;
                    if (outChallenge)
                    {
                        *outChallenge = HttpResponse(401, "Unauthorized");
                        outChallenge->setHeader("WWW-Authenticate", "Basic realm=\"" + basicRealm + "\"");
                    }
                    return false;
                }
                if (jwtEnabled)
                {
                    if (jwtVerifier.verifyAuthorizationHeader(authHdr.view(), outUser))
                        return true;
                    if (outChallenge)
                    {
                        *outChallenge = HttpResponse(401, "Unauthorized");
                        outChallenge->setHeader("WWW-Authenticate", "Bearer realm=\"" + jwtRealm + "\"");
                    }
                    return false;
                }
#else
                (void)req;
                (void)outChallenge;
                (void)outUser;
#endif
                return true;
            }

        private:
            bool basicEnabled = false;
            String basicRealm;
            bool jwtEnabled = false;
            String jwtRealm;
#ifdef KITE_ENABLE_SSL
            HtpasswdVerifier htpasswd;
            JwtHs256Verifier jwtVerifier;
#endif
        };

        struct VhostRuntime
        {
            HttpServer router;
            HttpProxy proxy;
        };

        std::shared_ptr<WebServerAccessLogger> createAccessLogger(
            const WebServerConfig& cfg,
            const WebServerVirtualHost& srvCfg,
            const WebServerLocationConfig& loc
        )
        {
            WebServerAccessLogConfig effective = cfg.globalAccessLog;
            bool active = cfg.hasGlobalAccessLog;
            if (srvCfg.hasAccessLog)
            {
                effective = srvCfg.accessLog;
                active = true;
            }
            if (loc.hasAccessLogOverride)
            {
                effective = loc.accessLog;
                active = true;
            }
            if (!active || effective.off || effective.filePath.isEmpty())
                return nullptr;

            String pattern;
            for (const auto& lf : cfg.logFormats)
            {
                if (lf.name == effective.formatName)
                {
                    pattern = lf.pattern;
                    break;
                }
            }
            auto logger = std::make_shared<WebServerAccessLogger>(effective.filePath.view(), pattern.view());
            MutexLocker lock(accessLoggersMutex);
            activeAccessLoggers.append(logger);
            return logger;
        }

        void registerStaticLocation(
            HttpServer& targetServer,
            const WebServerConfig& cfg,
            const WebServerVirtualHost& srvCfg,
            const WebServerLocationConfig& loc,
            const String& pattern,
            const List<WebServerMapBlock>& mapsSnapshot,
            const List<Pair<AccessControlList::Action, String>>& globalAclSnapshot,
            const List<Pair<AccessControlList::Action, String>>& serverAclSnapshot
        )
        {
            const bool hasAlias = !loc.alias.isEmpty();
            const String docRoot = hasAlias ? loc.alias : (loc.root.isEmpty() ? srvCfg.root : loc.root);
            const StringList tryList = loc.tryFiles.isEmpty() ? srvCfg.tryFiles : loc.tryFiles;
            const List<WebServerAddHeader> effectiveAddHeaders =
                loc.addHeaders.isEmpty() ? srvCfg.addHeaders : loc.addHeaders;
            const auto routeAuth = WebServerRouteAuthRuntime::create(WebServerConfig::mergeAuthConfig(srvCfg.auth, loc.auth));
            const auto routeLogger = createAccessLogger(cfg, srvCfg, loc);
            if (docRoot.isEmpty())
                return;

            targetServer.rawRoute(
                {"GET", "HEAD"},
                {pattern},
                [docRoot, hasAlias, tryList, loc, effectiveAddHeaders, routeAuth, routeLogger, mapsSnapshot, globalAclSnapshot, serverAclSnapshot](
                    const HttpRequest& req, TcpSocket& sock
                ) {
                    ElapsedTimer timer;
                    timer.start();
                    String remoteUser;
                    auto finishLog = [&](int status, uint64 bytes) {
                        if (routeLogger)
                        {
                            const double sec = static_cast<double>(timer.elapsed()) / 1000.0;
                            routeLogger->log(req, sock.isEncrypted(), status, bytes, sec, remoteUser.view());
                        }
                    };

                    const String ip = req.peerAddress().toString();
                    if (!isIpAllowedByList(globalAclSnapshot, ip.view()) ||
                        !isIpAllowedByList(serverAclSnapshot, ip.view()) ||
                        !isIpAllowedByList(loc.aclRules, ip.view()))
                    {
                        sock.write(HttpResponse(403, "Forbidden").serialize(true));
                        finishLog(403, 9);
                        return;
                    }
                    if (routeAuth)
                    {
                        HttpResponse challenge(401, "Unauthorized");
                        if (!routeAuth->authorize(req, &challenge, &remoteUser))
                        {
                            sock.write(challenge.serialize(true));
                            finishLog(challenge.statusCode(), challenge.body().size());
                            return;
                        }
                    }
                    if (hasAlias)
                    {
                        String reqPath = req.path();
                        String prefix = loc.path;
                        String rel = reqPath.startsWith(prefix) ? reqPath.mid(prefix.size()) : String();
                        while (rel.startsWith("/"))
                            rel = rel.mid(1);
                        if (rel.contains(".."))
                        {
                            sock.write(HttpResponse(403, "Forbidden").serialize(true));
                            return;
                        }
                        String fullPath = docRoot;
                        if (!fullPath.endsWith("/"))
                            fullPath += "/";
                        fullPath += rel;
                        FileInfo info(fullPath);
                        const KeyValueList extraHdrs =
                            evaluateAddHeaders(effectiveAddHeaders, req, sock.isEncrypted(), 200, mapsSnapshot);
                        if (info.isDir())
                        {
                            const String idxPath = fullPath.endsWith("/") ? (fullPath + "index.html") : (fullPath + "/index.html");
                            const FileInfo idxInfo(idxPath);
                            if (idxInfo.isFile())
                            {
                                HttpServer::serveFile(req, sock, idxPath, {}, true, 15000, extraHdrs);
                                finishLog(200, static_cast<uint64>(idxInfo.size()));
                                return;
                            }
                            if (!loc.autoindex)
                            {
                                sock.write(HttpResponse(403, "Forbidden").serialize(true));
                                finishLog(403, 9);
                                return;
                            }
                        }
                        if (info.isFile())
                        {
                            HttpServer::serveFile(req, sock, fullPath, {}, true, 15000, extraHdrs);
                            finishLog(200, static_cast<uint64>(info.size()));
                            return;
                        }
                        sock.write(HttpResponse::notFound("404 Not Found").serialize(true));
                        finishLog(404, 13);
                        return;
                    }
                    const KeyValueList extraHdrs =
                        evaluateAddHeaders(effectiveAddHeaders, req, sock.isEncrypted(), 200, mapsSnapshot);
                    if (!tryList.isEmpty())
                    {
                        for (const auto& candidate : tryList)
                        {
                            if (candidate.startsWith("="))
                            {
                                const int code = candidate.mid(1).toInt();
                                const int finalCode = code > 0 ? code : 404;
                                sock.write(HttpResponse(finalCode, "").serialize(true));
                                finishLog(finalCode, 0);
                                return;
                            }
                            const String expanded =
                                WebServerDetail::expandVariables(candidate.view(), req, sock.isEncrypted(), mapsSnapshot);
                            if (expanded.endsWith("/"))
                                continue;
                            String fullPath = docRoot;
                            if (!fullPath.endsWith("/") && !expanded.startsWith("/"))
                                fullPath += "/";
                            fullPath += expanded;
                            const FileInfo fInfo(fullPath);
                            if (fInfo.isFile())
                            {
                                HttpServer::serveFile(req, sock, fullPath, {}, true, 15000, extraHdrs);
                                finishLog(200, static_cast<uint64>(fInfo.size()));
                                return;
                            }
                        }
                        sock.write(HttpResponse::notFound("404 Not Found").serialize(true));
                        finishLog(404, 13);
                        return;
                    }
                    HttpServer::serveStaticDirectory(req, sock, docRoot, StringList{"index.html"}, true, 15000, extraHdrs);
                    finishLog(200, 0);
                }
            );
        }

        void configureServerInstance(
            HttpServer& targetServer,
            HttpProxy& targetProxy,
            const WebServerConfig& cfg,
            sizetype serverBlockIndex
        )
        {
            const auto& srvCfg = cfg.servers[serverBlockIndex];
            targetServer.setGzipEnabled(srvCfg.gzipEnabled);
            targetServer.setGzipMinLength(srvCfg.gzipMinLength);

            if (!srvCfg.sslCertificate.isEmpty() && !srvCfg.sslCertificateKey.isEmpty())
                targetServer.setSslCertificate(srvCfg.sslCertificate.view(), srvCfg.sslCertificateKey.view());

            targetProxy.clearConfiguration();
            targetServer.clearRoutes();

            for (const auto& rule : cfg.globalAclRules)
            {
                if (rule.first == AccessControlList::Action::Allow)
                    targetProxy.allowIp(rule.second.view());
                else
                    targetProxy.denyIp(rule.second.view());
            }
            for (const auto& rule : srvCfg.aclRules)
            {
                if (rule.first == AccessControlList::Action::Allow)
                    targetProxy.allowIp(rule.second.view());
                else
                    targetProxy.denyIp(rule.second.view());
            }
            for (const auto& up : cfg.upstreams)
                targetProxy.addUpstream(up);

            const auto mapsSnapshot = cfg.maps;
            const auto serverAclSnapshot = srvCfg.aclRules;
            const auto globalAclSnapshot = cfg.globalAclRules;

            WebServerLocationConfig catchAllLocation;
            bool hasCatchAllLocation = false;
            List<WebServerLocationConfig> sortedLocations = srvCfg.locations;
            for (sizetype i = 0; i < sortedLocations.size(); ++i)
            {
                for (sizetype j = i + 1; j < sortedLocations.size(); ++j)
                {
                    const auto& a = sortedLocations[i];
                    const auto& b = sortedLocations[j];
                    const bool bBeforeA =
                        (b.exactMatch && !a.exactMatch) ||
                        (b.exactMatch == a.exactMatch && b.path.size() > a.path.size());
                    if (bBeforeA)
                    {
                        WebServerLocationConfig tmp = std::move(sortedLocations[i]);
                        sortedLocations[i] = std::move(sortedLocations[j]);
                        sortedLocations[j] = std::move(tmp);
                    }
                }
            }

            // 1. Explicit config `return` rules first (allows emergency maintenance / blocks from .conf)
            for (const auto& loc : sortedLocations)
            {
                if (!loc.hasReturn)
                    continue;
                String pattern = loc.path;
                if (!loc.exactMatch && pattern != "/" && !pattern.endsWith("/*"))
                    pattern += pattern.endsWith("/") ? "*" : "/*";
                else if (!loc.exactMatch && pattern == "/")
                    pattern = "/*";

                const List<WebServerAddHeader> effectiveAddHeaders =
                    loc.addHeaders.isEmpty() ? srvCfg.addHeaders : loc.addHeaders;
                const auto routeAuth =
                    WebServerRouteAuthRuntime::create(WebServerConfig::mergeAuthConfig(srvCfg.auth, loc.auth));
                const auto routeLogger = createAccessLogger(cfg, srvCfg, loc);

                targetServer.any({pattern}, [loc, effectiveAddHeaders, routeAuth, routeLogger, mapsSnapshot, globalAclSnapshot, serverAclSnapshot](const HttpRequest& req) -> HttpResponse {
                    ElapsedTimer timer;
                    timer.start();
                    String remoteUser;
                    auto logAndReturn = [&](HttpResponse&& resp) -> HttpResponse {
                        if (routeLogger)
                        {
                            const double sec = static_cast<double>(timer.elapsed()) / 1000.0;
                            routeLogger->log(req, false, resp.statusCode(), resp.body().size(), sec, remoteUser.view());
                        }
                        return std::move(resp);
                    };

                    const String ip = req.peerAddress().toString();
                    if (!isIpAllowedByList(globalAclSnapshot, ip.view()) ||
                        !isIpAllowedByList(serverAclSnapshot, ip.view()) ||
                        !isIpAllowedByList(loc.aclRules, ip.view()))
                        return logAndReturn(HttpResponse(403, "Forbidden"));

                    if (routeAuth)
                    {
                        HttpResponse challenge(401, "Unauthorized");
                        if (!routeAuth->authorize(req, &challenge, &remoteUser))
                            return logAndReturn(std::move(challenge));
                    }

                    const String target =
                        WebServerDetail::expandVariables(loc.returnTarget.view(), req, false, mapsSnapshot);
                    HttpResponse resp(loc.returnCode, "");
                    if (loc.returnCode >= 300 && loc.returnCode < 400 && !target.isEmpty())
                        resp.setHeader("Location", target);
                    else
                        resp.setBody(target.view());
                    const KeyValueList evaluated =
                        evaluateAddHeaders(effectiveAddHeaders, req, false, loc.returnCode, mapsSnapshot);
                    for (const auto& hdr : evaluated)
                        resp.setHeader(hdr.first, hdr.second);
                    return logAndReturn(std::move(resp));
                });
            }

            // 2. Direct in-memory C++ routes registered on WebServer (persist across reload())
            for (const auto& entry : customRoutes)
            {
                bool matchesVhost = entry.serverName.isEmpty() || srvCfg.serverNames.isEmpty();
                if (!matchesVhost)
                {
                    for (const auto& sn : srvCfg.serverNames)
                    {
                        if (sn == "_" || WebServerDetail::matchServerNamePattern(sn.view(), entry.serverName.view()))
                        {
                            matchesVhost = true;
                            break;
                        }
                    }
                }
                if (matchesVhost)
                    targetServer.route(entry.methods, entry.patterns, entry.handler);
            }

            // 3. Remaining declarative location blocks (proxy_pass, static files, CORS preflight)
            for (const auto& loc : sortedLocations)
            {
                if (loc.hasReturn)
                    continue;
                String pattern = loc.path;
                if (!loc.exactMatch && pattern != "/" && !pattern.endsWith("/*"))
                    pattern += pattern.endsWith("/") ? "*" : "/*";
                else if (!loc.exactMatch && pattern == "/")
                    pattern = "/*";

                const List<WebServerAddHeader> effectiveAddHeaders =
                    loc.addHeaders.isEmpty() ? srvCfg.addHeaders : loc.addHeaders;
                const bool effectiveCorsPreflight =
                    loc.hasCorsPreflightOverride ? loc.corsPreflight
                                                 : (srvCfg.corsPreflight || hasCorsOriginHeader(effectiveAddHeaders));
                const auto routeAuth =
                    WebServerRouteAuthRuntime::create(WebServerConfig::mergeAuthConfig(srvCfg.auth, loc.auth));
                const auto routeLogger = createAccessLogger(cfg, srvCfg, loc);

                if (effectiveCorsPreflight)
                {
                    targetServer.route(
                        {"OPTIONS"},
                        {pattern},
                        [effectiveAddHeaders, loc, mapsSnapshot, globalAclSnapshot, serverAclSnapshot](
                            const HttpRequest& req
                        ) -> HttpResponse {
                            const String ip = req.peerAddress().toString();
                            if (!isIpAllowedByList(globalAclSnapshot, ip.view()) ||
                                !isIpAllowedByList(serverAclSnapshot, ip.view()) ||
                                !isIpAllowedByList(loc.aclRules, ip.view()))
                                return HttpResponse(403, "Forbidden");

                            HttpResponse resp(204, "");
                            const KeyValueList evaluated =
                                evaluateAddHeaders(effectiveAddHeaders, req, false, 204, mapsSnapshot);
                            bool hasMethods = false;
                            bool hasHeaders = false;
                            for (const auto& h : evaluated)
                            {
                                resp.setHeader(h.first, h.second);
                                if (HttpDetail::equalsIgnoreCase(h.first.view(), "Access-Control-Allow-Methods"))
                                    hasMethods = true;
                                else if (HttpDetail::equalsIgnoreCase(h.first.view(), "Access-Control-Allow-Headers"))
                                    hasHeaders = true;
                            }
                            if (!hasMethods)
                                resp.setHeader("Access-Control-Allow-Methods", "GET, POST, PUT, PATCH, DELETE, OPTIONS");
                            if (!hasHeaders)
                                resp.setHeader("Access-Control-Allow-Headers", "Content-Type, Authorization, X-Requested-With");
                            return resp;
                        }
                    );
                }

                if (loc.hasReturn)
                {
                    targetServer.any({pattern}, [loc, effectiveAddHeaders, routeAuth, routeLogger, mapsSnapshot, globalAclSnapshot, serverAclSnapshot](const HttpRequest& req) -> HttpResponse {
                        ElapsedTimer timer;
                        timer.start();
                        String remoteUser;
                        auto logAndReturn = [&](HttpResponse&& resp) -> HttpResponse {
                            if (routeLogger)
                            {
                                const double sec = static_cast<double>(timer.elapsed()) / 1000.0;
                                routeLogger->log(req, false, resp.statusCode(), resp.body().size(), sec, remoteUser.view());
                            }
                            return std::move(resp);
                        };

                        const String ip = req.peerAddress().toString();
                        if (!isIpAllowedByList(globalAclSnapshot, ip.view()) ||
                            !isIpAllowedByList(serverAclSnapshot, ip.view()) ||
                            !isIpAllowedByList(loc.aclRules, ip.view()))
                            return logAndReturn(HttpResponse(403, "Forbidden"));

                        if (routeAuth)
                        {
                            HttpResponse challenge(401, "Unauthorized");
                            if (!routeAuth->authorize(req, &challenge, &remoteUser))
                                return logAndReturn(std::move(challenge));
                        }

                        const String target =
                            WebServerDetail::expandVariables(loc.returnTarget.view(), req, false, mapsSnapshot);
                        HttpResponse resp(loc.returnCode, "");
                        if (loc.returnCode >= 300 && loc.returnCode < 400 && !target.isEmpty())
                            resp.setHeader("Location", target);
                        else
                            resp.setBody(target.view());
                        const KeyValueList evaluated =
                            evaluateAddHeaders(effectiveAddHeaders, req, false, loc.returnCode, mapsSnapshot);
                        for (const auto& hdr : evaluated)
                            resp.setHeader(hdr.first, hdr.second);
                        return logAndReturn(std::move(resp));
                    });
                }
                else if (!loc.proxyPass.isEmpty())
                {
                    ProxyOptions opts;
                    opts.stripPrefix = (!loc.exactMatch && pattern != "/*");
                    opts.rewriteLocationRedirects = !loc.hasProxyRedirectOff;
                    opts.verifyUpstreamSsl = loc.proxySslVerify;
                    opts.connectTimeoutMs = loc.proxyConnectTimeoutMs;
                    opts.ioTimeoutMs = loc.proxyReadTimeoutMs;
                    opts.aclRules = loc.aclRules;
                    if (loc.hasGzipOverride)
                        opts.enableGzip = loc.gzipEnabled;

                    const bool activeHasLimit = loc.hasLimitReq || srvCfg.hasLimitReq;
                    if (activeHasLimit)
                    {
                        const WebServerLimitReqDirective& lr = loc.hasLimitReq ? loc.limitReq : srvCfg.limitReq;
                        for (const auto& z : cfg.limitReqZones)
                        {
                            if (z.name == lr.zoneName && z.valid && z.ratePerSecond > 0.0)
                            {
                                opts.rateLimitPerSecond = z.ratePerSecond;
                                opts.rateLimitBurst = (lr.burst > 0.0) ? lr.burst : 1.0;
                                break;
                            }
                        }
                    }
                    if (!loc.proxySetHeaders.isEmpty())
                    {
                        const auto hdrTemplates = loc.proxySetHeaders;
                        opts.dynamicHeaders = [hdrTemplates, mapsSnapshot](
                                                  const HttpRequest& req, bool isHttps
                                              ) -> KeyValueList {
                            KeyValueList out;
                            for (const auto& h : hdrTemplates)
                            {
                                out.emplace_back(
                                    h.first, WebServerDetail::expandVariables(h.second.view(), req, isHttps, mapsSnapshot)
                                );
                            }
                            return out;
                        };
                    }
                    if (!effectiveAddHeaders.isEmpty())
                    {
                        opts.dynamicResponseHeaders = [effectiveAddHeaders, mapsSnapshot](
                                                          const HttpRequest& req, bool isHttps, int statusCode
                                                      ) -> KeyValueList {
                            return evaluateAddHeaders(effectiveAddHeaders, req, isHttps, statusCode, mapsSnapshot);
                        };
                    }
                    if (routeAuth)
                    {
                        opts.routeAuthGuard = [routeAuth](const HttpRequest& req, HttpResponse* outChallenge) -> bool {
                            String user;
                            return routeAuth->authorize(req, outChallenge, &user);
                        };
                    }
                    if (routeLogger)
                    {
                        opts.onRequestCompleted = [routeLogger, routeAuth](
                                                      const HttpRequest& req, int statusCode, uint64 bytesSent, double elapsedSec
                                                  ) {
                            String remoteUser;
                            if (routeAuth)
                                routeAuth->authorize(req, nullptr, &remoteUser);
                            routeLogger->log(req, false, statusCode, bytesSent, elapsedSec, remoteUser.view());
                        };
                    }
                    targetProxy.route(pattern.view(), loc.proxyPass.view(), opts);
                }
                else
                {
                    if (pattern == "/*")
                    {
                        catchAllLocation = loc;
                        hasCatchAllLocation = true;
                    }
                    else
                    {
                        registerStaticLocation(targetServer, cfg, srvCfg, loc, pattern, mapsSnapshot, globalAclSnapshot, serverAclSnapshot);
                    }
                }
            }

            targetProxy.attachTo(targetServer);
            if (hasCatchAllLocation)
                registerStaticLocation(targetServer, cfg, srvCfg, catchAllLocation, "/*", mapsSnapshot, globalAclSnapshot, serverAclSnapshot);
            if (customFallbackHandler)
                targetServer.setNotFoundHandler(customFallbackHandler);
        }

        bool applyConfig(WebServerConfig&& cfg, sizetype serverBlockIndex)
        {
            if (cfg.servers.isEmpty())
            {
                lastError = "No server blocks found in web server configuration";
                return false;
            }

            if (serverBlockIndex != kAllServerBlocks)
            {
                if (serverBlockIndex >= cfg.servers.size())
                {
                    lastError = "Requested server block index out of range";
                    return false;
                }
                server.setRawNotFoundHandler(nullptr);
#ifdef KITE_ENABLE_SSL
                server.clearSniCertificates();
#endif
                vhostRuntimes.clear();
                configureServerInstance(server, proxy, cfg, serverBlockIndex);
                activeConfig = std::move(cfg);
                lastError.clear();
                return true;
            }

            proxy.clearConfiguration();
            server.clearRoutes();
            server.setGzipEnabled(cfg.gzipEnabled);
            server.setGzipMinLength(cfg.gzipMinLength);

#ifdef KITE_ENABLE_SSL
            List<SslSocket::SniCertificateEntry> sniEntries;
            String defaultCert;
            String defaultKey;
            for (const auto& srvCfg : cfg.servers)
            {
                if (srvCfg.sslCertificate.isEmpty() || srvCfg.sslCertificateKey.isEmpty())
                    continue;
                bool isDefault = false;
                for (const auto& ep : srvCfg.listens)
                {
                    if (ep.defaultServer)
                        isDefault = true;
                }
                if (defaultCert.isEmpty() || isDefault)
                {
                    defaultCert = srvCfg.sslCertificate;
                    defaultKey = srvCfg.sslCertificateKey;
                }
                for (const auto& sn : srvCfg.serverNames)
                    sniEntries.push_back(SslSocket::SniCertificateEntry{sn, srvCfg.sslCertificate, srvCfg.sslCertificateKey});
            }
            if (!defaultCert.isEmpty() && !defaultKey.isEmpty())
                server.setSslCertificate(defaultCert.view(), defaultKey.view());
            server.setSniCertificates(std::move(sniEntries));
#endif

            List<std::shared_ptr<VhostRuntime>> nextVhosts;
            nextVhosts.reserve(cfg.servers.size());
            for (sizetype i = 0; i < cfg.servers.size(); ++i)
            {
                auto rt = std::make_shared<VhostRuntime>();
                configureServerInstance(rt->router, rt->proxy, cfg, i);
                nextVhosts.push_back(std::move(rt));
            }

            const auto serversSnapshot = cfg.servers;
            const auto vhostsSnapshot = nextVhosts;
            server.setRawNotFoundHandler(
                [serversSnapshot, vhostsSnapshot](const HttpRequest& req, TcpSocket& sock) {
                    String hostToMatch = req.header("Host");
#ifdef KITE_ENABLE_SSL
                    if (hostToMatch.isEmpty() && sock.isEncrypted())
                    {
                        auto* sslSock = dynamic_cast<SslSocket*>(&sock);
                        if (sslSock)
                            hostToMatch = sslSock->negotiatedServerName();
                    }
#endif
                    const sizetype idx = WebServerDetail::selectVirtualHostIndex(serversSnapshot, hostToMatch.view());
                    if (idx >= vhostsSnapshot.size())
                    {
                        sock.write(HttpResponse::notFound("404 Not Found").serialize(true));
                        return;
                    }
                    HttpRequest mutableReq = req;
                    vhostsSnapshot[idx]->router.dispatchRequest(mutableReq, sock);
                }
            );

            vhostRuntimes = std::move(nextVhosts);
            activeConfig = std::move(cfg);
            lastError.clear();
            return true;
        }

        static AtomicUInt64& globalSighupCounter() noexcept
        {
            static AtomicUInt64 counter{0};
            return counter;
        }

        static AtomicUInt64& globalSigusr1Counter() noexcept
        {
            static AtomicUInt64 counter{0};
            return counter;
        }

#if defined(_WIN32)
        static BOOL WINAPI handleWindowsBreak(DWORD ctrlType) noexcept
        {
            if (ctrlType == CTRL_BREAK_EVENT)
            {
                globalSighupCounter().fetch_add(1);
                return TRUE;
            }
            return FALSE;
        }
#else
        static void handleSighup(int) noexcept
        {
            globalSighupCounter().fetch_add(1);
        }

        static void handleSigusr1(int) noexcept
        {
            globalSigusr1Counter().fetch_add(1);
        }
#endif

        static String canonicalOrOriginal(StringView p)
        {
            const String canon = FileInfo(p).canonicalFilePath();
            return canon.isEmpty() ? p.toString() : canon;
        }

        void refreshWatchedPaths()
        {
            StringList targetFiles;
            auto addTargetFile = [&targetFiles](StringView p) {
                if (p.isEmpty())
                    return;
                const String canon = canonicalOrOriginal(p);
                if (!targetFiles.contains(canon))
                    targetFiles.append(canon);
                const String raw = p.toString();
                if (!targetFiles.contains(raw))
                    targetFiles.append(raw);
            };

            addTargetFile(activeConfig.sourceFilePath.view());
            for (const auto& inc : activeConfig.includedFiles)
                addTargetFile(inc.view());
            for (const auto& srv : activeConfig.servers)
            {
                addTargetFile(srv.sslCertificate.view());
                addTargetFile(srv.sslCertificateKey.view());
            }

            StringList watchPaths;
            for (const auto& f : targetFiles)
            {
                if (File::exists(f.view()) && !watchPaths.contains(f))
                    watchPaths.append(f);
                const sizetype slash = f.lastIndexOf('/');
                const sizetype bslash = f.lastIndexOf('\\');
                const sizetype sep = (slash == String::npos)
                                         ? bslash
                                         : ((bslash == String::npos) ? slash : std::max(slash, bslash));
                if (sep != String::npos)
                {
                    const String parent = (sep == 0) ? String("/") : f.left(sep);
                    if (!watchPaths.contains(parent))
                        watchPaths.append(parent);
                }
            }

            {
                MutexLocker lock(watchTargetsMutex);
                watchedTargetFiles = std::move(targetFiles);
            }
            watcher.replacePaths(watchPaths);
        }

        bool isWatchedTarget(StringView changedPath) const
        {
            const String canon = canonicalOrOriginal(changedPath);
            MutexLocker lock(watchTargetsMutex);
            return watchedTargetFiles.contains(canon) || watchedTargetFiles.contains(changedPath.toString());
        }

        void scheduleDebouncedReload()
        {
            debounceGeneration.fetch_add(1);
            MutexLocker lock(debounceMutex);
            if (debounceWorkerRunning.load() || !autoReloadEnabled.load())
                return;
            if (debounceThread)
                retiredDebounceThreads.append(std::move(debounceThread));
            debounceWorkerRunning.store(true);
            debounceThread = Thread::create([this](Thread&) {
                while (autoReloadEnabled.load())
                {
                    const uint64 gen = debounceGeneration.load();
                    const int delayMs = autoReloadDebounceMs.load();
                    Thread::msleep(static_cast<unsigned long>(delayMs));
                    if (!autoReloadEnabled.load())
                        break;
                    if (debounceGeneration.load() == gen)
                    {
                        reload();
                        if (debounceGeneration.load() == gen)
                            break;
                    }
                }
                debounceWorkerRunning.store(false);
            });
            debounceThread->start();
        }

        WebServerConfig activeConfig;
        sizetype activeServerBlockIndex = 0;
        List<CustomRouteEntry> customRoutes;
        Handler customFallbackHandler;
        HttpServer server;
        HttpProxy proxy;
        List<std::shared_ptr<VhostRuntime>> vhostRuntimes;
        String lastError;
        Mutex reloadMutex;
        Mutex debounceMutex;
        mutable Mutex watchTargetsMutex;
        StringList watchedTargetFiles;
        FileSystemWatcher watcher;
        ReloadCallback reloadCallback;
        AtomicBool autoReloadEnabled{false};
        AtomicInt autoReloadDebounceMs{150};
        AtomicUInt64 debounceGeneration{0};
        AtomicBool debounceWorkerRunning{false};
        Thread::Ptr debounceThread;
        List<Thread::Ptr> retiredDebounceThreads;
        AtomicUInt64 successfulReloads{0};
        Mutex accessLoggersMutex;
        List<std::weak_ptr<WebServerAccessLogger>> activeAccessLoggers;
        AtomicBool signalPumpRunning{false};
        AtomicUInt64 lastObservedSighup{0};
        AtomicUInt64 lastObservedSigusr1{0};
        Thread::Ptr signalPumpThread;
    };
} // namespace Kite

