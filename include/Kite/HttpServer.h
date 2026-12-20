// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "Thread.h"

#include "ByteArray.h"
#include "Compression.h"
#include "File.h"
#include "FileInfo.h"
#include "Json.h"
#include "MimeDatabase.h"
#include "String.h"
#include "Url.h"
#include "Xml.h"

#ifdef KITE_ENABLE_SSL
#include "SslSocket.h"
#else
#include "Network.h"
#endif

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <memory>
#include <queue>
#include <utility>

namespace Kite
{
    using KeyValueList = List<Pair<String, String>>;

    namespace HttpDetail
    {
        inline String urlDecode(StringView input)
        {
            return Url::percentDecode(input, true);
        }

        inline bool equalsIgnoreCase(StringView a, StringView b) noexcept
        {
            return String::equalsIgnoreCase(a, b);
        }

        inline bool isValidHeaderName(StringView name) noexcept
        {
            if (name.isEmpty())
                return false;
            for (unsigned char c : name)
            {
                if (c <= 0x20 || c >= 0x7F || c == ':')
                    return false;
            }
            return true;
        }

        inline String sanitizeHeaderValue(StringView value)
        {
            String clean;
            clean.reserve(value.size());
            for (char c : value)
            {
                if (c != '\r' && c != '\n' && c != '\0')
                    clean.append(c);
            }
            return clean;
        }

        inline bool parseStrictContentLength(StringView raw, sizetype& out) noexcept
        {
            raw = raw.trimmed();
            if (raw.isEmpty())
                return false;

            sizetype value = 0;
            for (char c : raw)
            {
                if (c < '0' || c > '9')
                    return false;
                const sizetype digit = c - '0';
                if (value > (sizetype(-1) - digit) / 10u)
                    return false;
                value = value * 10u + digit;
            }
            out = value;
            return true;
        }

        inline bool hasUnsafePathSegment(StringView decodedPath) noexcept
        {
            if (decodedPath.indexOf('\0') != StringView::npos)
                return true;

            for (StringView seg : decodedPath.splitViewAny("/\\"))
            {
                if (seg == "..")
                    return true;
            }
            return false;
        }

        inline KeyValueList parseQueryString(StringView query)
        {
            KeyValueList list;
            for (StringView pair : query.splitView('&', String::SkipEmptyParts))
            {
                const auto [key, val] = pair.splitOnce('=');
                list.emplace_back(urlDecode(key), urlDecode(val));
            }
            return list;
        }

        inline KeyValueList parseCookiesHeader(StringView cookieHeader)
        {
            KeyValueList list;
            for (StringView item : cookieHeader.splitView(';').trimmed().where(!Item.isEmpty()))
            {
                const auto [name, val] = item.splitOnce('=');
                list.emplace_back(name.trimmed().toString(), val.trimmed().toString());
            }
            return list;
        }

        inline bool parseUintMaxDecimal(StringView raw, std::uintmax_t& out) noexcept
        {
            raw = raw.trimmed();
            if (raw.isEmpty())
                return false;

            std::uintmax_t value = 0;
            for (char c : raw)
            {
                if (c < '0' || c > '9')
                    return false;
                const std::uintmax_t digit = static_cast<std::uintmax_t>(c - '0');
                if (value > (std::numeric_limits<std::uintmax_t>::max() - digit) / 10u)
                    return false;
                value = value * 10u + digit;
            }
            out = value;
            return true;
        }

        inline bool parseByteRange(
            StringView rangeHeader,
            std::uintmax_t fileSize,
            std::uintmax_t& outStart,
            std::uintmax_t& outEnd,
            bool& outValid
        ) noexcept
        {
            const StringView trimmed = rangeHeader.trimmed();
            if (trimmed.isEmpty())
                return false;

            outValid = false;
            const auto eqCut = trimmed.splitOnce('=');
            if (!eqCut || !equalsIgnoreCase(eqCut.first.trimmed(), "bytes"))
                return true;

            const StringView spec = eqCut.second.trimmed();
            if (spec.isEmpty() || spec.contains(','))
                return true;

            const auto dashCut = spec.splitOnce('-');
            if (!dashCut)
                return true;

            const StringView startPart = dashCut.first.trimmed();
            const StringView endPart = dashCut.second.trimmed();
            if (fileSize == 0)
                return true;

            if (startPart.isEmpty())
            {
                std::uintmax_t suffixLen = 0;
                if (!parseUintMaxDecimal(endPart, suffixLen) || suffixLen == 0)
                    return true;
                outStart = (suffixLen >= fileSize) ? 0 : (fileSize - suffixLen);
                outEnd = fileSize - 1;
                outValid = true;
                return true;
            }

            std::uintmax_t startVal = 0;
            if (!parseUintMaxDecimal(startPart, startVal) || startVal >= fileSize)
                return true;

            if (endPart.isEmpty())
            {
                outStart = startVal;
                outEnd = fileSize - 1;
                outValid = true;
                return true;
            }

            std::uintmax_t endVal = 0;
            if (!parseUintMaxDecimal(endPart, endVal) || endVal < startVal)
                return true;

            outStart = startVal;
            outEnd = (endVal >= fileSize) ? (fileSize - 1) : endVal;
            outValid = true;
            return true;
        }

        inline String formatFileEtag(std::uintmax_t fileSize, int64 mtimeNs)
        {
            return "\"" + String::number(static_cast<uint64>(fileSize), 16) + "-" +
                   String::number(static_cast<uint64>(mtimeNs), 16) + "\"";
        }

        inline StringView stripWeakEtagPrefix(StringView tag) noexcept
        {
            tag = tag.trimmed();
            if (tag.startsWith("W/") || tag.startsWith("w/"))
                tag = tag.sliced(2).trimmed();
            return tag;
        }

        inline bool matchesIfNoneMatch(StringView ifNoneMatch, StringView currentEtag) noexcept
        {
            if (ifNoneMatch.trimmed().isEmpty() || currentEtag.isEmpty())
                return false;

            const StringView normCurrent = stripWeakEtagPrefix(currentEtag);
            StringView rest = ifNoneMatch;
            while (!rest.isEmpty())
            {
                const auto cut = rest.splitOnce(',');
                const StringView token = stripWeakEtagPrefix(cut ? cut.first : rest);
                if (token == "*" || (!token.isEmpty() && token == normCurrent))
                    return true;
                if (!cut)
                    break;
                rest = cut.second;
            }
            return false;
        }

        inline bool acceptsGzipEncoding(StringView acceptEncoding) noexcept
        {
            StringView rest = acceptEncoding;
            while (!rest.isEmpty())
            {
                const auto cut = rest.splitOnce(',');
                StringView item = (cut ? cut.first : rest).trimmed();
                const auto paramCut = item.splitOnce(';');
                const StringView coding = (paramCut ? paramCut.first : item).trimmed();
                if (equalsIgnoreCase(coding, "gzip"))
                {
                    if (paramCut)
                    {
                        StringView params = paramCut.second.trimmed();
                        if (params.startsWith("q=") || params.startsWith("Q="))
                        {
                            const StringView qVal = params.sliced(2).trimmed();
                            if (qVal == "0" || qVal == "0.0" || qVal == "0.00" || qVal == "0.000")
                                return false;
                        }
                    }
                    return true;
                }
                if (!cut)
                    break;
                rest = cut.second;
            }
            return false;
        }

        inline bool isCompressibleContentType(StringView contentType) noexcept
        {
            const auto semi = contentType.splitOnce(';');
            const StringView mime = (semi ? semi.first : contentType).trimmed();
            if (mime.isEmpty())
                return false;

            if (mime.size() >= 5 && equalsIgnoreCase(mime.sliced(0, 5), "text/"))
                return true;

            return equalsIgnoreCase(mime, "application/json") ||
                   equalsIgnoreCase(mime, "application/javascript") ||
                   equalsIgnoreCase(mime, "application/x-javascript") ||
                   equalsIgnoreCase(mime, "application/xml") ||
                   equalsIgnoreCase(mime, "application/xhtml+xml") ||
                   equalsIgnoreCase(mime, "application/vnd.apple.mpegurl") ||
                   equalsIgnoreCase(mime, "application/x-mpegurl") ||
                   equalsIgnoreCase(mime, "image/svg+xml");
        }

        inline String mergeVaryAcceptEncoding(StringView existingVary)
        {
            const String trimmed = existingVary.trimmed().toString();
            if (trimmed.isEmpty())
                return "Accept-Encoding";

            StringView rest = trimmed.view();
            while (!rest.isEmpty())
            {
                const auto cut = rest.splitOnce(',');
                const StringView token = (cut ? cut.first : rest).trimmed();
                if (token == "*" || equalsIgnoreCase(token, "Accept-Encoding"))
                    return trimmed;
                if (!cut)
                    break;
                rest = cut.second;
            }
            return trimmed + ", Accept-Encoding";
        }
    } // namespace HttpDetail

    class HttpRequest
    {
    public:
        const String& method() const noexcept
        {
            return reqMethod;
        }

        const String& path() const noexcept
        {
            return reqPath;
        }

        const String& rawTarget() const noexcept
        {
            return reqTarget;
        }

        const String& httpVersion() const noexcept
        {
            return reqVersion;
        }

        const String& subPath() const noexcept
        {
            return matchedSubPath;
        }

        const ByteArray& body() const noexcept
        {
            return reqBody;
        }

        String bodyText() const
        {
            return reqBody.toString();
        }

        JsonDocument json(JsonParseError* parseError = nullptr) const
        {
            return JsonDocument::fromJson(reqBody, parseError);
        }

        XmlDocument xml(XmlParseError* parseError = nullptr) const
        {
            return XmlDocument::fromXml(reqBody, parseError);
        }

        const HostAddress& peerAddress() const noexcept
        {
            return remoteAddr;
        }

        uint16 peerPort() const noexcept
        {
            return remotePort;
        }

        const KeyValueList& params() const noexcept
        {
            return queryParams;
        }

        const KeyValueList& headers() const noexcept
        {
            return reqHeaders;
        }

        const KeyValueList& cookies() const noexcept
        {
            return reqCookies;
        }

        bool hasParam(StringView name) const noexcept
        {
            for (const auto& kv : queryParams)
                if (StringView(kv.first) == name)
                    return true;
            return false;
        }

        String param(StringView name, StringView defaultValue = {}) const
        {
            for (const auto& kv : queryParams)
                if (StringView(kv.first) == name)
                    return kv.second;
            return String(defaultValue);
        }

        bool hasHeader(StringView name) const noexcept
        {
            for (const auto& kv : reqHeaders)
                if (HttpDetail::equalsIgnoreCase(kv.first, name))
                    return true;
            return false;
        }

        String header(StringView name, StringView defaultValue = {}) const
        {
            for (const auto& kv : reqHeaders)
                if (HttpDetail::equalsIgnoreCase(kv.first, name))
                    return kv.second;
            return String(defaultValue);
        }

        String userAgent() const
        {
            return header("User-Agent");
        }

        bool hasCookie(StringView name) const noexcept
        {
            for (const auto& kv : reqCookies)
                if (StringView(kv.first) == name)
                    return true;
            return false;
        }

        String cookie(StringView name, StringView defaultValue = {}) const
        {
            for (const auto& kv : reqCookies)
                if (StringView(kv.first) == name)
                    return kv.second;
            return String(defaultValue);
        }

    private:
        friend class HttpServer;

        String reqMethod;
        String reqPath;
        String reqTarget;
        String reqVersion;
        String matchedSubPath;
        ByteArray reqBody;
        HostAddress remoteAddr;
        uint16 remotePort = 0;
        KeyValueList queryParams;
        KeyValueList reqHeaders;
        KeyValueList reqCookies;
    };

    class HttpResponse
    {
    public:
        HttpResponse() = default;

        explicit HttpResponse(
            int statusCode, ByteArray bodyData = {}, StringView contentType = "text/plain; charset=utf-8"
        )
            : code(statusCode), respBody(std::move(bodyData))
        {
            if (!contentType.isEmpty())
                setHeader("Content-Type", contentType);
        }

        HttpResponse(int statusCode, StringView textBody, StringView contentType = "text/plain; charset=utf-8")
            : HttpResponse(statusCode, ByteArray(textBody), contentType)
        {
        }

        int statusCode() const noexcept
        {
            return code;
        }

        void setStatusCode(int statusCode) noexcept
        {
            code = statusCode;
        }

        const ByteArray& body() const noexcept
        {
            return respBody;
        }

        void setBody(ByteArray data)
        {
            respBody = std::move(data);
        }

        void setBody(ByteArrayView data)
        {
            respBody = ByteArray(data);
        }

        void setBody(StringView text)
        {
            respBody = ByteArray(text);
        }

        void setJson(const JsonDocument& doc, StringView contentType = "application/json; charset=utf-8")
        {
            respBody = doc.toJsonBytes(JsonDocument::Compact);
            setHeader("Content-Type", contentType);
        }

        void setXml(const XmlDocument& doc, StringView contentType = "application/xml; charset=utf-8")
        {
            respBody = doc.toXmlBytes(XmlDocument::Compact);
            setHeader("Content-Type", contentType);
        }

        void setCompressedBody(
            ByteArrayView data,
            StringView contentType = "text/plain; charset=utf-8",
            CompressionFormat format = CompressionFormat::Gzip,
            int level = -1
        )
        {
            if (!contentType.isEmpty())
                setHeader("Content-Type", contentType);
            if (format == CompressionFormat::Gzip)
            {
                respBody = Kite::compress(data, CompressionFormat::Gzip, level);
                setHeader("Content-Encoding", "gzip");
            }
            else if (format == CompressionFormat::Zlib || format == CompressionFormat::Auto)
            {
                respBody = Kite::compress(data, CompressionFormat::Zlib, level);
                setHeader("Content-Encoding", "deflate");
            }
            else
            {
                respBody = ByteArray(data);
            }
        }

        const KeyValueList& headers() const noexcept
        {
            return respHeaders;
        }

        String header(StringView name, StringView defaultValue = {}) const
        {
            for (const auto& kv : respHeaders)
            {
                if (HttpDetail::equalsIgnoreCase(kv.first.view(), name))
                    return kv.second;
            }
            return String(defaultValue);
        }

        void setHeader(StringView name, StringView value)
        {
            if (!HttpDetail::isValidHeaderName(name))
                return;
            String cleanVal = HttpDetail::sanitizeHeaderValue(value);
            for (auto& kv : respHeaders)
            {
                if (HttpDetail::equalsIgnoreCase(kv.first.view(), name))
                {
                    kv.second = std::move(cleanVal);
                    return;
                }
            }
            respHeaders.emplace_back(String(name), std::move(cleanVal));
        }

        void addHeader(StringView name, StringView value)
        {
            if (!HttpDetail::isValidHeaderName(name))
                return;
            respHeaders.emplace_back(String(name), HttpDetail::sanitizeHeaderValue(value));
        }

        void setCookie(
            StringView name,
            StringView value,
            int maxAgeSeconds = -1,
            StringView path = "/",
            bool httpOnly = true,
            bool secure = false
        )
        {
            const String cleanName = HttpDetail::sanitizeHeaderValue(name);
            const String cleanValue = HttpDetail::sanitizeHeaderValue(value);
            if (cleanName.isEmpty() || cleanName.contains(';') || cleanName.contains('='))
                return;
            String headerVal = cleanName + "=" + cleanValue;
            if (!path.isEmpty())
                headerVal += String("; Path=") + HttpDetail::sanitizeHeaderValue(path);
            if (maxAgeSeconds >= 0)
                headerVal += String("; Max-Age=") + String::number(maxAgeSeconds);
            if (httpOnly)
                headerVal += "; HttpOnly";
            if (secure)
                headerVal += "; Secure";
            addHeader("Set-Cookie", headerVal);
        }

        static HttpResponse ok(StringView text, StringView contentType = "text/plain; charset=utf-8")
        {
            return HttpResponse(200, text, contentType);
        }

        static HttpResponse html(StringView htmlText)
        {
            return HttpResponse(200, htmlText, "text/html; charset=utf-8");
        }

        static HttpResponse json(StringView jsonText)
        {
            return HttpResponse(200, jsonText, "application/json; charset=utf-8");
        }

        static HttpResponse json(const JsonDocument& doc, JsonDocument::JsonFormat format = JsonDocument::Compact)
        {
            return HttpResponse(200, doc.toJson(format), "application/json; charset=utf-8");
        }

        static HttpResponse json(const JsonObject& obj, JsonDocument::JsonFormat format = JsonDocument::Compact)
        {
            return json(JsonDocument(obj), format);
        }

        static HttpResponse json(
            std::initializer_list<Pair<String, JsonValue>> entries,
            JsonDocument::JsonFormat format = JsonDocument::Compact
        )
        {
            return json(JsonObject(entries), format);
        }

        static HttpResponse json(const JsonArray& arr, JsonDocument::JsonFormat format = JsonDocument::Compact)
        {
            return json(JsonDocument(arr), format);
        }

        static HttpResponse badRequest(StringView message = "Bad Request")
        {
            HttpResponse res(400, message, "text/plain; charset=utf-8");
            res.setHeader("X-Content-Type-Options", "nosniff");
            return res;
        }

        static HttpResponse notFound(StringView message = "Not Found")
        {
            HttpResponse res(404, message, "text/plain; charset=utf-8");
            res.setHeader("X-Content-Type-Options", "nosniff");
            return res;
        }

        static HttpResponse redirect(StringView location, int statusCode = 302)
        {
            HttpResponse res(statusCode, StringView("Redirecting..."), "text/plain; charset=utf-8");
            res.setHeader("Location", location);
            return res;
        }

        ByteArray serialize(bool closeConnection = true) const
        {
            ByteArray packet;
            packet.reserve(256 + respBody.size());
            packet.append("HTTP/1.1 ");
            packet.append(String::number(code).view());
            packet.append(' ');
            packet.append(reasonPhrase(code));
            packet.append("\r\n");

            bool hasContentLength = false;
            bool hasConnection = false;
            for (const auto& kv : respHeaders)
            {
                if (HttpDetail::equalsIgnoreCase(kv.first, "Content-Length"))
                    hasContentLength = true;
                if (HttpDetail::equalsIgnoreCase(kv.first, "Connection"))
                    hasConnection = true;
                packet.append(kv.first.view());
                packet.append(": ");
                packet.append(kv.second.view());
                packet.append("\r\n");
            }

            if (!hasContentLength)
            {
                packet.append("Content-Length: ");
                packet.append(String::number(respBody.size()).view());
                packet.append("\r\n");
            }
            if (!hasConnection)
            {
                packet.append(closeConnection ? "Connection: close\r\n" : "Connection: keep-alive\r\n");
            }

            packet.append("\r\n");
            packet.append(respBody);
            return packet;
        }

    private:
        static const char* reasonPhrase(int statusCode) noexcept
        {
            switch (statusCode)
            {
                case 200: return "OK";
                case 201: return "Created";
                case 204: return "No Content";
                case 301: return "Moved Permanently";
                case 302: return "Found";
                case 206: return "Partial Content";
                case 304: return "Not Modified";
                case 400: return "Bad Request";
                case 401: return "Unauthorized";
                case 403: return "Forbidden";
                case 404: return "Not Found";
                case 405: return "Method Not Allowed";
                case 416: return "Range Not Satisfiable";
                case 429: return "Too Many Requests";
                case 500: return "Internal Server Error";
                case 503: return "Service Unavailable";
                default: return "OK";
            }
        }

        int code = 200;
        ByteArray respBody;
        KeyValueList respHeaders;
    };

    struct MaxBodySize
    {
        sizetype bytes = 0;
    };

    struct RouteTimeout
    {
        int milliseconds = 5000;
    };

    struct RoutePolicy
    {
        bool hasMaxBodySize = false;
        sizetype maxBodySize = 0;
        bool hasTimeout = false;
        int timeoutMs = 5000;
    };

    namespace HttpDetail
    {
        inline void applyRouteOption(RoutePolicy& policy, MaxBodySize opt) noexcept
        {
            policy.hasMaxBodySize = true;
            policy.maxBodySize = opt.bytes;
        }

        inline void applyRouteOption(RoutePolicy& policy, RouteTimeout opt) noexcept
        {
            policy.hasTimeout = true;
            policy.timeoutMs = (opt.milliseconds < 1) ? 1 : opt.milliseconds;
        }

        inline void applyRouteOption(RoutePolicy& policy, Timeout opt) noexcept
        {
            policy.hasTimeout = true;
            policy.timeoutMs = (opt.milliseconds < 1) ? 1 : opt.milliseconds;
        }

        template <typename T> struct IsRouteOption : std::false_type
        {
        };

        template <> struct IsRouteOption<MaxBodySize> : std::true_type
        {
        };

        template <> struct IsRouteOption<RouteTimeout> : std::true_type
        {
        };

        template <> struct IsRouteOption<Timeout> : std::true_type
        {
        };

        template <typename... Args> struct AreRouteArgsImpl : std::false_type
        {
        };

        template <typename Last>
        struct AreRouteArgsImpl<Last> : std::bool_constant<!IsRouteOption<std::decay_t<Last>>::value>
        {
        };

        template <typename First, typename Second, typename... Rest>
        struct AreRouteArgsImpl<First, Second, Rest...>
            : std::bool_constant<IsRouteOption<std::decay_t<First>>::value && AreRouteArgsImpl<Second, Rest...>::value>
        {
        };

        template <typename... Args>
        inline constexpr bool AreRouteArgsV = (sizeof...(Args) >= 2) && AreRouteArgsImpl<Args...>::value;
    } // namespace HttpDetail

    /// @brief Multi-threaded HTTP/HTTPS server with expressive route handlers and path parameters.
    ///
    /// @code
    /// HttpServer server;
    /// server.get("/users/:id", [](const HttpRequest& req) {
    ///     return HttpResponse::json(Kite::format(R"({{"id":"{}"}})", req.param("id")));
    /// });
    /// server.listen(HostAddress::Any, 8080);
    /// @endcode
    class HttpServer
    {
    public:
        using Handler = std::function<HttpResponse(const HttpRequest&)>;
        using RawHandler = std::function<void(const HttpRequest&, TcpSocket&)>;

        HttpServer()
            : workerPool(4)
        {
        }
        HttpServer(const HttpServer&) = delete;
        HttpServer& operator=(const HttpServer&) = delete;

        ~HttpServer()
        {
            stop();
        }

        void setMinThreadPoolSize(std::size_t count) noexcept
        {
            workerPool.setMinThreadCount(static_cast<int>(count));
        }

        std::size_t minThreadPoolSize() const noexcept
        {
            return static_cast<std::size_t>(workerPool.minThreadCount());
        }

        void setThreadPoolSize(std::size_t count) noexcept
        {
            const std::size_t clamped = (count == 0) ? 1 : count;
            workerCount.store(clamped);
            workerPool.setMaxThreadCount(static_cast<int>(clamped));
        }

        std::size_t threadPoolSize() const noexcept
        {
            return workerCount.load();
        }

        void setThreadExpiryTimeout(int msecs) noexcept
        {
            workerPool.setExpiryTimeout(msecs);
        }

        int threadExpiryTimeout() const noexcept
        {
            return workerPool.expiryTimeout();
        }

        void setMaxHeaderCount(std::size_t count) noexcept
        {
            maxHeaderCount.store((count == 0) ? 1 : count);
        }

        std::size_t getMaxHeaderCount() const noexcept
        {
            return maxHeaderCount.load();
        }

        void setMaxHeaderBytes(std::size_t bytes) noexcept
        {
            maxHeaderBytes.store((bytes < 1024) ? 1024 : bytes);
        }

        std::size_t getMaxHeaderBytes() const noexcept
        {
            return maxHeaderBytes.load();
        }

        void setMaxBodySize(std::size_t bytes) noexcept
        {
            maxBodySize.store(bytes);
        }

        std::size_t getMaxBodySize() const noexcept
        {
            return maxBodySize.load();
        }

        void setMaxPendingConnections(std::size_t count) noexcept
        {
            maxPendingConnections.store((count == 0) ? 1 : count);
        }

        std::size_t getMaxPendingConnections() const noexcept
        {
            return maxPendingConnections.load();
        }

        void setSslCertificate(StringView certificateFilePath, StringView privateKeyFilePath)
        {
            MutexLocker lock(lifecycleMutex);
            certFile = String(certificateFilePath);
            keyFile = String(privateKeyFilePath);
            lastSslError.clear();
        }

        bool isSslEnabled() const noexcept
        {
            MutexLocker lock(lifecycleMutex);
            return !certFile.isEmpty() && !keyFile.isEmpty();
        }

        void setGzipEnabled(bool enabled) noexcept
        {
            gzipEnabled.store(enabled);
        }

        bool isGzipEnabled() const noexcept
        {
            return gzipEnabled.load();
        }

        void setGzipMinLength(sizetype minBytes) noexcept
        {
            gzipMinLength.store(minBytes);
        }

        sizetype getGzipMinLength() const noexcept
        {
            return gzipMinLength.load();
        }

        bool listenSsl(
            const HostAddress& address,
            uint16 port,
            StringView certificateFilePath,
            StringView privateKeyFilePath,
            int backlog = 128
        )
        {
            setSslCertificate(certificateFilePath, privateKeyFilePath);
            return listen(address, port, backlog);
        }

        bool listenSsl(
            const HostAddress& address,
            int port,
            StringView certificateFilePath,
            StringView privateKeyFilePath,
            int backlog = 128
        )
        {
            if (port < 0 || port > 65535)
                return false;
            return listenSsl(address, static_cast<uint16>(port), certificateFilePath, privateKeyFilePath, backlog);
        }

        bool isListening() const noexcept
        {
            return running.load() && tcpServer.isListening();
        }

        uint16 serverPort() const noexcept
        {
            return tcpServer.serverPort();
        }

        String errorString() const
        {
            if (!lastSslError.isEmpty())
                return lastSslError;
            return tcpServer.errorString();
        }

        // Single path pattern (exact e.g. "/api" or prefix e.g. "/files/*")
        void get(StringView pattern, Handler handler)
        {
            addRoute({"GET"}, {String(pattern)}, std::move(handler));
        }

        void post(StringView pattern, Handler handler)
        {
            addRoute({"POST"}, {String(pattern)}, std::move(handler));
        }

        void put(StringView pattern, Handler handler)
        {
            addRoute({"PUT"}, {String(pattern)}, std::move(handler));
        }

        void del(StringView pattern, Handler handler)
        {
            addRoute({"DELETE"}, {String(pattern)}, std::move(handler));
        }

        void any(StringView pattern, Handler handler)
        {
            addRoute({}, {String(pattern)}, std::move(handler));
        }

        // Multiple path patterns bound to a single handler (e.g., {"/", "/index.html"})
        void get(std::initializer_list<String> patterns, Handler handler)
        {
            addRoute({"GET"}, StringList(patterns), std::move(handler));
        }

        void post(std::initializer_list<String> patterns, Handler handler)
        {
            addRoute({"POST"}, StringList(patterns), std::move(handler));
        }

        void put(std::initializer_list<String> patterns, Handler handler)
        {
            addRoute({"PUT"}, StringList(patterns), std::move(handler));
        }

        void del(std::initializer_list<String> patterns, Handler handler)
        {
            addRoute({"DELETE"}, StringList(patterns), std::move(handler));
        }

        void any(std::initializer_list<String> patterns, Handler handler)
        {
            addRoute({}, StringList(patterns), std::move(handler));
        }

        // Wariadyczne deklaratywne trasy z politykami: MaxBodySize{...}, RouteTimeout{...} / Timeout{...}
        template <typename... Args, std::enable_if_t<HttpDetail::AreRouteArgsV<Args...>, int> = 0>
        void get(StringView pattern, Args&&... args)
        {
            addRouteWithArgs({"GET"}, {String(pattern)}, std::forward<Args>(args)...);
        }

        template <typename... Args, std::enable_if_t<HttpDetail::AreRouteArgsV<Args...>, int> = 0>
        void post(StringView pattern, Args&&... args)
        {
            addRouteWithArgs({"POST"}, {String(pattern)}, std::forward<Args>(args)...);
        }

        template <typename... Args, std::enable_if_t<HttpDetail::AreRouteArgsV<Args...>, int> = 0>
        void put(StringView pattern, Args&&... args)
        {
            addRouteWithArgs({"PUT"}, {String(pattern)}, std::forward<Args>(args)...);
        }

        template <typename... Args, std::enable_if_t<HttpDetail::AreRouteArgsV<Args...>, int> = 0>
        void del(StringView pattern, Args&&... args)
        {
            addRouteWithArgs({"DELETE"}, {String(pattern)}, std::forward<Args>(args)...);
        }

        template <typename... Args, std::enable_if_t<HttpDetail::AreRouteArgsV<Args...>, int> = 0>
        void any(StringView pattern, Args&&... args)
        {
            addRouteWithArgs({}, {String(pattern)}, std::forward<Args>(args)...);
        }

        template <typename... Args, std::enable_if_t<HttpDetail::AreRouteArgsV<Args...>, int> = 0>
        void get(std::initializer_list<String> patterns, Args&&... args)
        {
            addRouteWithArgs({"GET"}, StringList(patterns), std::forward<Args>(args)...);
        }

        template <typename... Args, std::enable_if_t<HttpDetail::AreRouteArgsV<Args...>, int> = 0>
        void post(std::initializer_list<String> patterns, Args&&... args)
        {
            addRouteWithArgs({"POST"}, StringList(patterns), std::forward<Args>(args)...);
        }

        template <typename... Args, std::enable_if_t<HttpDetail::AreRouteArgsV<Args...>, int> = 0>
        void put(std::initializer_list<String> patterns, Args&&... args)
        {
            addRouteWithArgs({"PUT"}, StringList(patterns), std::forward<Args>(args)...);
        }

        template <typename... Args, std::enable_if_t<HttpDetail::AreRouteArgsV<Args...>, int> = 0>
        void del(std::initializer_list<String> patterns, Args&&... args)
        {
            addRouteWithArgs({"DELETE"}, StringList(patterns), std::forward<Args>(args)...);
        }

        template <typename... Args, std::enable_if_t<HttpDetail::AreRouteArgsV<Args...>, int> = 0>
        void any(std::initializer_list<String> patterns, Args&&... args)
        {
            addRouteWithArgs({}, StringList(patterns), std::forward<Args>(args)...);
        }

        // Arbitrary set of HTTP methods and path patterns (e.g., server.route({"GET", "POST"}, {"/login", "/auth"}, handler))
        void route(StringList methods, StringList patterns, Handler handler)
        {
            addRoute(std::move(methods), std::move(patterns), std::move(handler));
        }

        void rawRoute(StringList methods, StringList patterns, RawHandler handler, RoutePolicy policy = {})
        {
            addRawRoute(std::move(methods), std::move(patterns), std::move(handler), policy);
        }

        void clearRoutes()
        {
            MutexLocker lock(routesMutex);
            routes.clear();
            notFoundHandler = nullptr;
            rawNotFoundHandler = nullptr;
        }

        template <typename... Args, std::enable_if_t<HttpDetail::AreRouteArgsV<Args...>, int> = 0>
        void route(StringList methods, StringList patterns, Args&&... args)
        {
            addRouteWithArgs(std::move(methods), std::move(patterns), std::forward<Args>(args)...);
        }

        void setNotFoundHandler(Handler handler)
        {
            MutexLocker lock(routesMutex);
            notFoundHandler = std::move(handler);
        }

        void setRawNotFoundHandler(RawHandler handler)
        {
            MutexLocker lock(routesMutex);
            rawNotFoundHandler = std::move(handler);
        }

        /// @brief Dispatches an already-parsed HttpRequest against this server's routes and writes the response to socket.
        void dispatchRequest(HttpRequest& req, TcpSocket& socket)
        {
            Handler matchedHandler;
            RawHandler matchedRawHandler;
            RoutePolicy routePolicy;
            const bool hasMatchedRoute = resolveRoute(req, matchedHandler, matchedRawHandler, routePolicy);
            if (hasMatchedRoute && matchedRawHandler)
            {
                try
                {
                    matchedRawHandler(req, socket);
                }
                catch (...)
                {
                }
                return;
            }

            HttpResponse response = dispatchResolvedRequest(req, hasMatchedRoute, matchedHandler);
            if (gzipEnabled.load() && !HttpDetail::equalsIgnoreCase(req.method().view(), "HEAD") &&
                response.statusCode() == 200 && response.header("Content-Encoding").isEmpty() &&
                response.header("Content-Range").isEmpty())
            {
                const sizetype minLen = gzipMinLength.load();
                const sizetype bodyLen = response.body().size();
                constexpr sizetype kMaxAutoGzipBytes = 4u * 1024u * 1024u;
                if (bodyLen >= minLen && bodyLen <= kMaxAutoGzipBytes &&
                    HttpDetail::isCompressibleContentType(response.header("Content-Type").view()) &&
                    HttpDetail::acceptsGzipEncoding(req.header("Accept-Encoding").view()))
                {
                    ByteArray gz = Kite::compress(response.body().view(), CompressionFormat::Gzip);
                    if (!gz.isEmpty() && gz.size() < bodyLen)
                    {
                        response.setBody(std::move(gz));
                        response.setHeader("Content-Encoding", "gzip");
                        response.setHeader("Vary", HttpDetail::mergeVaryAcceptEncoding(response.header("Vary").view()));
                    }
                }
            }
            socket.write(response.serialize(true));
        }

        static bool serveFile(
            const HttpRequest& req,
            TcpSocket& socket,
            const String& filePath,
            StringView contentType = {},
            bool closeConnection = true,
            int ioTimeoutMs = 15000,
            const KeyValueList& extraHeaders = {}
        )
        {
            const bool isGet = HttpDetail::equalsIgnoreCase(req.method().view(), "GET");
            const bool isHead = HttpDetail::equalsIgnoreCase(req.method().view(), "HEAD");
            if (!isGet && !isHead)
            {
                HttpResponse resp(405, "Method Not Allowed");
                resp.setHeader("Allow", "GET, HEAD");
                return socket.write(resp.serialize(closeConnection), ioTimeoutMs) >= 0;
            }

            const FileInfo info(filePath);
            if (!info.isFile())
                return socket.write(HttpResponse::notFound("404 Not Found").serialize(closeConnection), ioTimeoutMs) >= 0;

            const std::uintmax_t fileSize = info.size();
            const String etag = HttpDetail::formatFileEtag(fileSize, info.lastModifiedTimestampNs());
            const DateTime mtimeDt = info.lastModified();
            const String lastModStr = mtimeDt.isValid() ? mtimeDt.toUtcString("%a, %d %b %Y %H:%M:%S GMT") : String();

            const String ifNoneMatch = req.header("If-None-Match");
            const String ifModifiedSince = req.header("If-Modified-Since");
            bool notModified = false;
            if (!ifNoneMatch.isEmpty())
                notModified = HttpDetail::matchesIfNoneMatch(ifNoneMatch.view(), etag.view());
            else if (!ifModifiedSince.isEmpty() && !lastModStr.isEmpty())
                notModified = (ifModifiedSince.trimmed() == lastModStr);

            if (notModified)
            {
                HttpResponse resp(304, ByteArray{}, {});
                resp.setHeader("ETag", etag);
                if (!lastModStr.isEmpty())
                    resp.setHeader("Last-Modified", lastModStr);
                resp.setHeader("Accept-Ranges", "bytes");
                return socket.write(resp.serialize(closeConnection), ioTimeoutMs) >= 0;
            }

            std::uintmax_t rangeStart = 0;
            std::uintmax_t rangeEnd = (fileSize > 0) ? (fileSize - 1) : 0;
            bool isPartial = false;

            const String rangeHeader = req.header("Range");
            if (!rangeHeader.isEmpty())
            {
                bool validRange = false;
                if (HttpDetail::parseByteRange(rangeHeader.view(), fileSize, rangeStart, rangeEnd, validRange))
                {
                    if (!validRange)
                    {
                        HttpResponse resp(416, "Range Not Satisfiable");
                        resp.setHeader("Content-Range", "bytes */" + String::number(static_cast<uint64>(fileSize)));
                        resp.setHeader("Accept-Ranges", "bytes");
                        return socket.write(resp.serialize(closeConnection), ioTimeoutMs) >= 0;
                    }
                    isPartial = true;
                }
            }

            const std::uintmax_t sendLength = (fileSize == 0) ? 0 : (rangeEnd - rangeStart + 1);
            String resolvedMime = contentType.isEmpty() ? MimeDatabase().mimeTypeForFile(filePath).name()
                                                        : String(contentType);
            if (resolvedMime.isEmpty())
                resolvedMime = "application/octet-stream";

            File file(filePath);
            if (isGet && sendLength > 0)
            {
                if (!file.open(File::ReadOnly))
                    return socket.write(HttpResponse::notFound("404 Not Found").serialize(closeConnection), ioTimeoutMs) >= 0;
                if (rangeStart > 0 && !file.seek(rangeStart))
                    return socket.write(HttpResponse(500, "Internal Server Error").serialize(closeConnection), ioTimeoutMs) >= 0;
            }

            String hdr;
            hdr.reserve(384);
            hdr += isPartial ? "HTTP/1.1 206 Partial Content\r\n" : "HTTP/1.1 200 OK\r\n";
            hdr += "Content-Type: " + resolvedMime + "\r\n";
            hdr += "Content-Length: " + String::number(static_cast<uint64>(sendLength)) + "\r\n";
            hdr += "Accept-Ranges: bytes\r\n";
            hdr += "ETag: " + etag + "\r\n";
            if (!lastModStr.isEmpty())
                hdr += "Last-Modified: " + lastModStr + "\r\n";
            if (isPartial)
            {
                hdr += "Content-Range: bytes " + String::number(static_cast<uint64>(rangeStart)) + "-" +
                       String::number(static_cast<uint64>(rangeEnd)) + "/" +
                       String::number(static_cast<uint64>(fileSize)) + "\r\n";
            }
            for (const auto& h : extraHeaders)
                hdr += h.first + ": " + h.second + "\r\n";
            hdr += closeConnection ? "Connection: close\r\n\r\n" : "Connection: keep-alive\r\n\r\n";

            if (socket.write(hdr.view(), ioTimeoutMs) < 0)
                return false;
            if (!isGet || sendLength == 0)
                return true;

            constexpr std::uintmax_t kChunkSize = 32768u;
            std::uintmax_t remaining = sendLength;
            while (remaining > 0)
            {
                const sizetype toRead = static_cast<sizetype>(std::min<std::uintmax_t>(kChunkSize, remaining));
                const ByteArray chunk = file.readBytes(toRead);
                if (chunk.isEmpty() || socket.write(chunk.view(), ioTimeoutMs) < 0)
                    return false;
                remaining -= static_cast<std::uintmax_t>(chunk.size());
            }
            return true;
        }

        static bool serveStaticDirectory(
            const HttpRequest& req,
            TcpSocket& socket,
            const String& rootDir,
            const StringList& indexFiles = {"index.html", "index.htm", "index.nginx-debian.html"},
            bool closeConnection = true,
            int ioTimeoutMs = 15000,
            const KeyValueList& extraHeaders = {}
        )
        {
            const String relPath = req.path();
            if (relPath.isEmpty() || !relPath.startsWith("/") || HttpDetail::hasUnsafePathSegment(relPath.view()))
                return socket.write(HttpResponse::notFound("404 Not Found").serialize(closeConnection), ioTimeoutMs) >= 0;

            String baseRoot = rootDir;
            while (baseRoot.size() > 1 && baseRoot.endsWith("/"))
                baseRoot = baseRoot.left(baseRoot.size() - 1);

            String candidate = baseRoot + relPath;
            const FileInfo info(candidate);
            if (info.isDir())
            {
                if (!candidate.endsWith("/"))
                    candidate += "/";
                bool foundIndex = false;
                for (const auto& idx : indexFiles)
                {
                    if (FileInfo(candidate + idx).isFile())
                    {
                        candidate += idx;
                        foundIndex = true;
                        break;
                    }
                }
                if (!foundIndex)
                    return socket.write(HttpResponse::notFound("404 Not Found").serialize(closeConnection), ioTimeoutMs) >= 0;
            }
            else if (!info.isFile())
            {
                return socket.write(HttpResponse::notFound("404 Not Found").serialize(closeConnection), ioTimeoutMs) >= 0;
            }
            return serveFile(req, socket, candidate, {}, closeConnection, ioTimeoutMs, extraHeaders);
        }

#ifdef KITE_ENABLE_SSL
        void setSniCertificates(List<SslSocket::SniCertificateEntry> entries)
        {
            MutexLocker lock(sniMutex);
            sniCertificates = std::move(entries);
        }

        void clearSniCertificates()
        {
            MutexLocker lock(sniMutex);
            sniCertificates.clear();
        }
#endif

        bool listen(const HostAddress& address = HostAddress::Any, uint16 port = 8080, int backlog = 128)
        {
            MutexLocker lock(lifecycleMutex);
            stopLocked();
            lastSslError.clear();

            if (!certFile.isEmpty() || !keyFile.isEmpty())
            {
#ifndef KITE_ENABLE_SSL
                lastSslError = "SSL support is disabled in this Kite build (KITE_ENABLE_SSL=OFF)";
                return false;
#else
                if (certFile.isEmpty() || keyFile.isEmpty())
                {
                    lastSslError = "Both SSL certificate and private key paths must be provided";
                    return false;
                }
                if (!File::exists(certFile))
                {
                    lastSslError = "SSL certificate file not found: " + certFile;
                    return false;
                }
                if (!File::exists(keyFile))
                {
                    lastSslError = "SSL private key file not found: " + keyFile;
                    return false;
                }
#endif
            }

            if (!tcpServer.listen(address, port, backlog))
                return false;

            inFlightConnections.store(0, std::memory_order_release);
            workerPool.setMaxThreadCount(static_cast<int>(workerCount.load()));
            running.store(true);

            acceptThread = Thread::create([this](Thread&) { acceptLoop(); });
            acceptThread->start();
            return true;
        }

        bool listen(const HostAddress& address, int port, int backlog = 128)
        {
            if (port < 0 || port > 65535)
                return false;
            return listen(address, static_cast<uint16>(port), backlog);
        }

        void stop()
        {
            MutexLocker lock(lifecycleMutex);
            stopLocked();
        }

    private:
        void stopLocked()
        {
            running.store(false);
            tcpServer.close();

            if (acceptThread)
            {
                acceptThread->wait();
                acceptThread.reset();
            }

            workerPool.waitForDone(5000);
        }

        void acceptLoop()
        {
            while (running.load())
            {
                if (!tcpServer.waitForNewConnection(50))
                    continue;

                auto client = tcpServer.nextPendingConnection();
                if (!client)
                    continue;

                Detail::SocketHandle rawFd = client->releaseSocketDescriptor();
                if (rawFd == Detail::kInvalidSocket)
                    continue;

                const std::size_t inFlight = inFlightConnections.load(std::memory_order_acquire);
                if (running.load() && inFlight < maxPendingConnections.load())
                {
                    inFlightConnections.fetch_add(1, std::memory_order_release);
                    workerPool.start(
                        [this, rawFd]()
                        {
                            if (running.load())
                                handleClientDescriptor(rawFd);
                            else
                                Detail::closeSocket(rawFd);
                            inFlightConnections.fetch_sub(1, std::memory_order_release);
                        }
                    );
                }
                else
                {
                    TcpSocket overloadClient(rawFd);
                    overloadClient.write(HttpResponse(503, "Server Busy").serialize(true));
                    overloadClient.disconnectFromHost();
                }
            }
        }

        void handleClientDescriptor(Detail::SocketHandle clientFd)
        {
#ifdef KITE_ENABLE_SSL
            if (!certFile.isEmpty() && !keyFile.isEmpty())
            {
                SslSocket sslClient(clientFd);
                sslClient.setLocalCertificate(certFile);
                sslClient.setPrivateKey(keyFile);
                {
                    MutexLocker lock(sniMutex);
                    if (!sniCertificates.isEmpty())
                        sslClient.setSniCertificates(sniCertificates);
                }
                if (!sslClient.startServerEncryption(5000))
                {
                    sslClient.abort();
                    return;
                }
                serveSocket(sslClient);
                sslClient.disconnectFromHost();
                return;
            }
#endif
            TcpSocket tcpClient(clientFd);
            serveSocket(tcpClient);
            tcpClient.disconnectFromHost();
        }

        bool readChunkedRequestBody(
            TcpSocket& socket, ByteArray& outBody, sizetype maxAllowedBytes, int timeoutMs, int& outErrorStatus
        )
        {
            outErrorStatus = 400;
            ElapsedTimer chunkTimer;
            chunkTimer.start();

            while (true)
            {
                const int64 elapsedMs = chunkTimer.elapsed();
                if (elapsedMs >= timeoutMs)
                {
                    outErrorStatus = 408;
                    return false;
                }
                const ByteArray sizeLine =
                    socket.readLine(256, std::max(1, static_cast<int>(timeoutMs - elapsedMs)));
                if (sizeLine.isEmpty())
                {
                    if (chunkTimer.elapsed() >= timeoutMs)
                        outErrorStatus = 408;
                    return false;
                }

                const ByteArrayView hexView = sizeLine.view().trimmed().splitOnce(';').first.trimmed();
                if (hexView.isEmpty())
                    return false;

                sizetype chunkSize = 0;
                for (sizetype idx = 0; idx < hexView.size(); ++idx)
                {
                    const char c = hexView[idx];
                    sizetype nibble = 0;
                    if (c >= '0' && c <= '9')
                        nibble = static_cast<sizetype>(c - '0');
                    else if (c >= 'a' && c <= 'f')
                        nibble = static_cast<sizetype>(10 + (c - 'a'));
                    else if (c >= 'A' && c <= 'F')
                        nibble = static_cast<sizetype>(10 + (c - 'A'));
                    else
                        return false;

                    if (chunkSize > (sizetype(-1) - nibble) / 16u)
                        return false;
                    chunkSize = (chunkSize << 4u) | nibble;
                }

                if (chunkSize == 0)
                {
                    while (true)
                    {
                        const int64 remElapsed = chunkTimer.elapsed();
                        if (remElapsed >= timeoutMs)
                        {
                            outErrorStatus = 408;
                            return false;
                        }
                        const ByteArray trailerLine =
                            socket.readLine(8192, std::max(1, static_cast<int>(timeoutMs - remElapsed)));
                        if (trailerLine.isEmpty())
                            return false;
                        if (trailerLine.view().trimmed().isEmpty())
                            return true;
                    }
                }

                if (chunkSize > maxAllowedBytes || outBody.size() > maxAllowedBytes - chunkSize)
                {
                    outErrorStatus = 413;
                    return false;
                }

                sizetype chunkRead = 0;
                while (chunkRead < chunkSize)
                {
                    const int64 remElapsed = chunkTimer.elapsed();
                    if (remElapsed >= timeoutMs)
                    {
                        outErrorStatus = 408;
                        return false;
                    }
                    ByteArray part =
                        socket.read(chunkSize - chunkRead, std::max(1, static_cast<int>(timeoutMs - remElapsed)));
                    if (part.isEmpty())
                    {
                        if (socket.error() == TcpSocket::SocketTimeoutError || chunkTimer.elapsed() >= timeoutMs)
                            outErrorStatus = 408;
                        return false;
                    }
                    outBody.append(part);
                    chunkRead += part.size();
                }

                const int64 crlfElapsed = chunkTimer.elapsed();
                if (crlfElapsed >= timeoutMs)
                {
                    outErrorStatus = 408;
                    return false;
                }
                const ByteArray crlf = socket.readLine(16, std::max(1, static_cast<int>(timeoutMs - crlfElapsed)));
                if (crlf != ByteArray("\r\n"))
                    return false;
            }
        }

        void serveSocket(TcpSocket& socket)
        {
            const HostAddress peerAddr = socket.peerAddress();
            const uint16 peerPortNum = socket.peerPort();
            constexpr int kMaxKeepAliveRequests = 64;

            for (int reqIdx = 0; reqIdx < kMaxKeepAliveRequests && running.load(); ++reqIdx)
            {
                const int lineTimeoutMs = (reqIdx == 0) ? 5000 : 1500;
                const ByteArray requestLine = socket.readLine(8192, lineTimeoutMs);
                if (requestLine.isEmpty())
                    return;

                HttpRequest req;
                req.remoteAddr = peerAddr;
                req.remotePort = peerPortNum;

            const StringView lineView = requestLine.toStringView().trimmed();
            const auto firstCut = lineView.splitOnce(' ');
            const StringView restLine = firstCut.second.trimmed();
            if (!firstCut || firstCut.first.isEmpty() || restLine.isEmpty())
            {
                socket.write(HttpResponse::badRequest("Malformed HTTP request line").serialize(true));
                return;
            }

            const auto secondCut = restLine.splitOnce(' ');
            const StringView targetView = secondCut.first;
            const StringView versionView = secondCut.second.trimmed();

            req.reqMethod = String(firstCut.first).toUpper();
            req.reqTarget = String(targetView);
            req.reqVersion = versionView.isEmpty() ? String("HTTP/1.1") : String(versionView);

            const auto [rawPath, rawQuery] = targetView.splitOnce('?');
            req.reqPath = HttpDetail::urlDecode(rawPath);
            if (!rawQuery.isEmpty())
                req.queryParams = HttpDetail::parseQueryString(rawQuery);

            if (req.reqPath.isEmpty() || !req.reqPath.startsWith("/") ||
                HttpDetail::hasUnsafePathSegment(req.reqPath.view()))
            {
                socket.write(HttpResponse::badRequest("Invalid or unsafe request path").serialize(true));
                return;
            }

            std::size_t contentLength = 0;
            bool hasContentLength = false;
            bool hasTransferEncoding = false;
            std::size_t totalHeaderBytes = requestLine.size();
            ElapsedTimer headerTimer;
            headerTimer.start();

            bool transferEncodingChunked = false;
            bool clientRequestedKeepAlive = false;
            bool clientRequestedClose = false;
            const std::size_t currentMaxHeaderBytes = maxHeaderBytes.load();
            const std::size_t currentMaxHeaderCount = maxHeaderCount.load();

            while (true)
            {
                if (headerTimer.hasExpired(10000))
                {
                    socket.write(HttpResponse(408, "Request Timeout").serialize(true));
                    return;
                }
                const int remainingMs = static_cast<int>(std::min<int64>(5000, 10000 - headerTimer.elapsed()));

                const ByteArray hdrLine = socket.readLine(8192, std::max(1, remainingMs));
                if (hdrLine.isEmpty())
                    return;

                totalHeaderBytes += hdrLine.size();
                if (totalHeaderBytes > currentMaxHeaderBytes)
                {
                    socket.write(HttpResponse(431, "Request Header Fields Too Large").serialize(true));
                    return;
                }

                const StringView hv = hdrLine.toStringView().trimmed();
                if (hv.isEmpty())
                    break; // End of headers (\r\n\r\n)

                if (req.reqHeaders.size() >= currentMaxHeaderCount)
                {
                    socket.write(HttpResponse(431, "Too Many Request Headers").serialize(true));
                    return;
                }

                const auto hdrCut = hv.splitOnce(':');
                if (!hdrCut)
                {
                    socket.write(HttpResponse::badRequest("Malformed HTTP header").serialize(true));
                    return;
                }

                const String key = hdrCut.first.trimmed().toString();
                const String val = hdrCut.second.trimmed().toString();
                if (!HttpDetail::isValidHeaderName(key))
                {
                    socket.write(HttpResponse::badRequest("Invalid HTTP header name").serialize(true));
                    return;
                }
                req.reqHeaders.emplace_back(key, val);

                if (HttpDetail::equalsIgnoreCase(key.view(), "Content-Length"))
                {
                    std::size_t parsedLen = 0;
                    if (!HttpDetail::parseStrictContentLength(val.view(), parsedLen))
                    {
                        socket.write(HttpResponse::badRequest("Invalid Content-Length").serialize(true));
                        return;
                    }
                    if (hasContentLength && parsedLen != contentLength)
                    {
                        socket.write(HttpResponse::badRequest("Conflicting Content-Length headers").serialize(true));
                        return;
                    }
                    hasContentLength = true;
                    contentLength = parsedLen;
                }
                else if (HttpDetail::equalsIgnoreCase(key.view(), "Transfer-Encoding"))
                {
                    hasTransferEncoding = true;
                    if (HttpDetail::equalsIgnoreCase(val.view(), "chunked"))
                        transferEncodingChunked = true;
                }
                else if (HttpDetail::equalsIgnoreCase(key.view(), "Connection"))
                {
                    if (val.toLower().contains("keep-alive"))
                        clientRequestedKeepAlive = true;
                    if (val.toLower().contains("close"))
                        clientRequestedClose = true;
                }
                else if (HttpDetail::equalsIgnoreCase(key.view(), "Cookie"))
                {
                    KeyValueList parsedCookies = HttpDetail::parseCookiesHeader(val.view());
                    req.reqCookies.insert(req.reqCookies.end(), parsedCookies.begin(), parsedCookies.end());
                }
            }

            if (hasTransferEncoding && hasContentLength)
            {
                socket.write(
                    HttpResponse::badRequest("Transfer-Encoding with Content-Length is forbidden").serialize(true)
                );
                return;
            }

            Handler matchedHandler;
            RawHandler matchedRawHandler;
            RoutePolicy routePolicy;
            const bool hasMatchedRoute = resolveRoute(req, matchedHandler, matchedRawHandler, routePolicy);
            const sizetype effectiveMaxBodySize =
                routePolicy.hasMaxBodySize ? routePolicy.maxBodySize : maxBodySize.load();
            const int effectiveReadTimeoutMs = routePolicy.hasTimeout ? routePolicy.timeoutMs : 5000;

            if (HttpDetail::equalsIgnoreCase(req.header("Expect").view(), "100-continue"))
            {
                if (socket.write("HTTP/1.1 100 Continue\r\n\r\n", 3000) < 0)
                    return;
            }

            if (hasTransferEncoding)
            {
                if (!transferEncodingChunked)
                {
                    socket.write(HttpResponse(501, "Unsupported Transfer-Encoding").serialize(true));
                    return;
                }
                int chunkErrStatus = 400;
                if (!readChunkedRequestBody(
                        socket, req.reqBody, effectiveMaxBodySize, effectiveReadTimeoutMs, chunkErrStatus
                    ))
                {
                    if (chunkErrStatus == 413)
                        socket.write(HttpResponse(413, "Payload Too Large").serialize(true));
                    else if (chunkErrStatus == 408)
                        socket.write(HttpResponse(408, "Request Timeout").serialize(true));
                    else
                        socket.write(HttpResponse::badRequest("Malformed chunked request body").serialize(true));
                    return;
                }
            }
            else if (contentLength > 0)
            {
                if (contentLength > effectiveMaxBodySize)
                {
                    socket.write(HttpResponse(413, "Payload Too Large").serialize(true));
                    return;
                }

                ElapsedTimer bodyTimer;
                bodyTimer.start();
                req.reqBody.reserve(contentLength);
                while (req.reqBody.size() < contentLength)
                {
                    const int64 elapsedMs = bodyTimer.elapsed();
                    if (elapsedMs >= effectiveReadTimeoutMs)
                    {
                        socket.write(HttpResponse(408, "Request Timeout").serialize(true));
                        return;
                    }
                    const int stepTimeoutMs = static_cast<int>(effectiveReadTimeoutMs - elapsedMs);
                    ByteArray chunk = socket.read(contentLength - req.reqBody.size(), std::max(1, stepTimeoutMs));
                    if (chunk.isEmpty())
                    {
                        if (socket.error() == TcpSocket::SocketTimeoutError || bodyTimer.elapsed() >= effectiveReadTimeoutMs)
                        {
                            socket.write(HttpResponse(408, "Request Timeout").serialize(true));
                            return;
                        }
                        if (socket.state() == TcpSocket::ConnectedState && socket.error() == TcpSocket::UnknownSocketError)
                            continue;
                        return;
                    }
                    if (req.reqBody.isEmpty() && chunk.size() == contentLength)
                        req.reqBody = std::move(chunk);
                    else
                        req.reqBody.append(chunk);
                }
            }

            if (hasMatchedRoute && matchedRawHandler)
            {
                try
                {
                    matchedRawHandler(req, socket);
                }
                catch (...)
                {
                }
                return;
            }

            if (!hasMatchedRoute)
            {
                RawHandler fallbackRaw;
                {
                    MutexLocker lock(routesMutex);
                    fallbackRaw = rawNotFoundHandler;
                }
                if (fallbackRaw)
                {
                    try
                    {
                        fallbackRaw(req, socket);
                    }
                    catch (...)
                    {
                    }
                    return;
                }
            }

            HttpResponse response = dispatchResolvedRequest(req, hasMatchedRoute, matchedHandler);
            if (gzipEnabled.load() && !HttpDetail::equalsIgnoreCase(req.method().view(), "HEAD") &&
                response.statusCode() == 200 && response.header("Content-Encoding").isEmpty() &&
                response.header("Content-Range").isEmpty())
            {
                const sizetype minLen = gzipMinLength.load();
                const sizetype bodyLen = response.body().size();
                constexpr sizetype kMaxAutoGzipBytes = 4u * 1024u * 1024u;
                if (bodyLen >= minLen && bodyLen <= kMaxAutoGzipBytes &&
                    HttpDetail::isCompressibleContentType(response.header("Content-Type").view()) &&
                    HttpDetail::acceptsGzipEncoding(req.header("Accept-Encoding").view()))
                {
                    ByteArray gz = Kite::compress(response.body().view(), CompressionFormat::Gzip);
                    if (!gz.isEmpty() && gz.size() < bodyLen)
                    {
                        response.setBody(std::move(gz));
                        response.setHeader("Content-Encoding", "gzip");
                        response.setHeader("Vary", HttpDetail::mergeVaryAcceptEncoding(response.header("Vary").view()));
                    }
                }
            }
            const bool keepAlive = clientRequestedKeepAlive && !clientRequestedClose && running.load() &&
                                   (reqIdx + 1 < kMaxKeepAliveRequests);
            if (socket.write(response.serialize(!keepAlive)) < 0 || !keepAlive)
                return;
            }
        }

        struct RouteEntry
        {
            StringList methods;
            String pattern;
            bool prefixMatch = false;
            Handler handler;
            RawHandler rawHandler;
            RoutePolicy policy;
        };

        template <typename Tuple, std::size_t... Is>
        static RoutePolicy buildPolicyFromTuple(Tuple& tup, std::index_sequence<Is...>) noexcept
        {
            RoutePolicy policy;
            (HttpDetail::applyRouteOption(policy, std::get<Is>(tup)), ...);
            return policy;
        }

        template <typename... Args> void addRouteWithArgs(StringList methods, StringList patterns, Args&&... args)
        {
            auto tup = std::forward_as_tuple(std::forward<Args>(args)...);
            constexpr std::size_t N = sizeof...(Args);
            RoutePolicy policy = buildPolicyFromTuple(tup, std::make_index_sequence<N - 1>{});
            Handler handler(std::forward<std::tuple_element_t<N - 1, decltype(tup)>>(std::get<N - 1>(tup)));
            addRoute(std::move(methods), std::move(patterns), std::move(handler), policy);
        }

        static bool
        matchRouteEntry(const RouteEntry& entry, StringView method, StringView path, String* outSubPath = nullptr)
        {
            if (!entry.methods.isEmpty())
            {
                bool methodOk = false;
                for (const auto& m : entry.methods)
                {
                    if (HttpDetail::equalsIgnoreCase(m.view(), method))
                    {
                        methodOk = true;
                        break;
                    }
                }
                if (!methodOk)
                    return false;
            }

            if (!entry.prefixMatch)
            {
                if (entry.pattern == path)
                {
                    if (outSubPath)
                        outSubPath->clear();
                    return true;
                }
                return false;
            }

            const StringView patView(entry.pattern);
            const StringView baseNoSlash = patView.sliced(0, patView.size() - 1);
            if (path == baseNoSlash)
            {
                if (outSubPath)
                    outSubPath->clear();
                return true;
            }
            if (path.startsWith(patView))
            {
                if (outSubPath)
                    *outSubPath = String(path.sliced(patView.size()));
                return true;
            }
            return false;
        }

        bool resolveRoute(HttpRequest& req, Handler& outHandler, RawHandler& outRawHandler, RoutePolicy& outPolicy)
        {
            MutexLocker lock(routesMutex);
            for (const auto& entry : routes)
            {
                if (matchRouteEntry(entry, req.reqMethod.view(), req.reqPath.view(), &req.matchedSubPath))
                {
                    outHandler = entry.handler;
                    outRawHandler = entry.rawHandler;
                    outPolicy = entry.policy;
                    return true;
                }
            }
            return false;
        }

        HttpResponse dispatchResolvedRequest(const HttpRequest& req, bool hasMatchedRoute, const Handler& matchedHandler)
        {
            try
            {
                if (hasMatchedRoute && matchedHandler)
                    return matchedHandler(req);

                Handler fallbackNotFound;
                {
                    MutexLocker lock(routesMutex);
                    fallbackNotFound = notFoundHandler;
                }
                if (fallbackNotFound)
                    return fallbackNotFound(req);
                return HttpResponse::notFound(String("404 Not Found: ") + req.reqPath);
            }
            catch (...)
            {
                return HttpResponse(500, "Internal Server Error");
            }
        }

        void addRoute(StringList methods, StringList patterns, Handler handler, RoutePolicy policy = {})
        {
            if (!handler)
                return;
            MutexLocker lock(routesMutex);
            for (const auto& pat : patterns)
            {
                if (pat.isEmpty())
                    continue;
                RouteEntry entry;
                entry.methods = methods;
                entry.prefixMatch = pat.endsWith("/*");
                entry.pattern = entry.prefixMatch ? pat.left(pat.size() - 1) : pat;
                entry.handler = handler;
                entry.policy = policy;
                routes.append(std::move(entry));
            }
        }

        void addRawRoute(StringList methods, StringList patterns, RawHandler handler, RoutePolicy policy = {})
        {
            if (!handler)
                return;
            MutexLocker lock(routesMutex);
            for (const auto& pat : patterns)
            {
                if (pat.isEmpty())
                    continue;
                RouteEntry entry;
                entry.methods = methods;
                entry.prefixMatch = pat.endsWith("/*");
                entry.pattern = entry.prefixMatch ? pat.left(pat.size() - 1) : pat;
                entry.rawHandler = handler;
                entry.policy = policy;
                routes.append(std::move(entry));
            }
        }

        TcpServer tcpServer;
        AtomicSize workerCount{4};
        AtomicSize maxHeaderCount{100};
        AtomicSize maxHeaderBytes{64u * 1024u};
        AtomicSize maxBodySize{16u * 1024u * 1024u};
        AtomicSize maxPendingConnections{256};
        AtomicBool gzipEnabled{true};
        AtomicSize gzipMinLength{1024u};
        String certFile;
        String keyFile;
        String lastSslError;
#ifdef KITE_ENABLE_SSL
        mutable Mutex sniMutex;
        List<SslSocket::SniCertificateEntry> sniCertificates;
#endif

        mutable Mutex lifecycleMutex;
        Mutex routesMutex;
        List<RouteEntry> routes;
        Handler notFoundHandler;
        RawHandler rawNotFoundHandler;

        AtomicBool running{false};
        Thread::Ptr acceptThread;
        ThreadPool workerPool;
        AtomicSize inFlightConnections{0};
    };
} // namespace Kite
