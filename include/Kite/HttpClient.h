// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "Containers.h"

#include "ByteArray.h"
#include "Compression.h"
#include "Environment.h"
#include "File.h"
#include "FileInfo.h"
#include "Json.h"
#include "RandomGenerator.h"
#include "String.h"
#include "Xml.h"
#include "Thread.h"
#include "Timer.h"
#include "Url.h"
#include "Uuid.h"

#ifdef KITE_ENABLE_SSL
#include "SslSocket.h"
#else
#include "Network.h"
#endif

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <future>
#include <initializer_list>
#include <map>
#include <memory>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Kite
{
    struct ClientResponse;
    using ClientResponseCallback = std::function<void(const ClientResponse&)>;
    using HttpProgressCallback = std::function<void(int64 received, int64 total)>;

    struct Body
    {
        ByteArray value;
        String contentType;

        Body(ByteArray data, String ctype = {}) : value(std::move(data)), contentType(std::move(ctype)) {}

        Body(ByteArrayView data, String ctype = {}) : value(data), contentType(std::move(ctype)) {}

        Body(const String& data, String ctype = "text/plain; charset=utf-8")
            : value(data.view()), contentType(std::move(ctype))
        {
        }

        Body(StringView data, String ctype = "text/plain; charset=utf-8")
            : value(data.data(), data.size()), contentType(std::move(ctype))
        {
        }

        Body(const char* data, String ctype = "text/plain; charset=utf-8")
            : value(data ? StringView(data).data() : "", data ? StringView(data).size() : 0),
              contentType(std::move(ctype))
        {
        }

        Body(std::string_view data, String ctype = "text/plain; charset=utf-8")
            : value(data.data(), data.size()), contentType(std::move(ctype))
        {
        }

        Body(const std::string& data, String ctype = "text/plain; charset=utf-8")
            : value(data.data(), data.size()), contentType(std::move(ctype))
        {
        }

        Body(std::span<const uint8> data, String ctype = "application/octet-stream")
            : value(data), contentType(std::move(ctype))
        {
        }

        Body(std::span<const std::byte> data, String ctype = "application/octet-stream")
            : value(data), contentType(std::move(ctype))
        {
        }

        Body(const std::vector<uint8>& data, String ctype = "application/octet-stream")
            : value(data), contentType(std::move(ctype))
        {
        }

        Body(std::vector<uint8>&& data, String ctype = "application/octet-stream")
            : value(std::move(data)), contentType(std::move(ctype))
        {
        }

        Body(const JsonDocument& doc)
            : value(doc.toJsonBytes(JsonDocument::Compact)), contentType("application/json; charset=utf-8")
        {
        }

        Body(const XmlDocument& doc)
            : value(doc.toXmlBytes(XmlDocument::Compact)), contentType("application/xml; charset=utf-8")
        {
        }
    };

    struct Header
    {
        List<Pair<String, String>> values;

        Header() = default;
        Header(std::initializer_list<Pair<String, String>> list) : values(list.begin(), list.end()) {}
        explicit Header(std::span<const Pair<String, String>> items) : values(items) {}

        explicit Header(const std::map<std::string, std::string>& items)
        {
            values.reserve(items.size());
            for (const auto& [k, v] : items)
                values.emplace_back(String(k), String(v));
        }

        explicit Header(const std::unordered_map<std::string, std::string>& items)
        {
            values.reserve(items.size());
            for (const auto& [k, v] : items)
                values.emplace_back(String(k), String(v));
        }
    };

    struct Parameters
    {
        List<Pair<String, String>> values;

        Parameters() = default;
        Parameters(std::initializer_list<Pair<String, String>> list) : values(list.begin(), list.end()) {}
        explicit Parameters(std::span<const Pair<String, String>> items) : values(items) {}

        explicit Parameters(const std::map<std::string, std::string>& items)
        {
            values.reserve(items.size());
            for (const auto& [k, v] : items)
                values.emplace_back(String(k), String(v));
        }

        explicit Parameters(const std::unordered_map<std::string, std::string>& items)
        {
            values.reserve(items.size());
            for (const auto& [k, v] : items)
                values.emplace_back(String(k), String(v));
        }
    };

    struct Payload
    {
        List<Pair<String, String>> values;

        Payload() = default;
        Payload(std::initializer_list<Pair<String, String>> list) : values(list.begin(), list.end()) {}
        explicit Payload(std::span<const Pair<String, String>> items) : values(items) {}

        explicit Payload(const std::map<std::string, std::string>& items)
        {
            values.reserve(items.size());
            for (const auto& [k, v] : items)
                values.emplace_back(String(k), String(v));
        }

        explicit Payload(const std::unordered_map<std::string, std::string>& items)
        {
            values.reserve(items.size());
            for (const auto& [k, v] : items)
                values.emplace_back(String(k), String(v));
        }
    };

    struct MultipartPart
    {
        String name;
        String filename;
        String contentType;
        ByteArray data;

        static MultipartPart text(String fieldName, const String& value)
        {
            return MultipartPart{std::move(fieldName), {}, {}, ByteArray(value.view())};
        }

        static MultipartPart
        bytes(String fieldName, String fileName, ByteArray content, String mimeType = "application/octet-stream")
        {
            return MultipartPart{std::move(fieldName), std::move(fileName), std::move(mimeType), std::move(content)};
        }

        static MultipartPart
        file(String fieldName, const String& filePath, String mimeType = "application/octet-stream")
        {
            File f(filePath);
            ByteArray content;
            if (f.open(File::ReadOnly))
                content = f.readBytes();
            return MultipartPart{
                std::move(fieldName), FileInfo(filePath).fileName(), std::move(mimeType), std::move(content)};
        }
    };

    struct Multipart
    {
        List<MultipartPart> parts;

        Multipart(std::initializer_list<MultipartPart> list) : parts(list.begin(), list.end()) {}
    };

    struct Cookies
    {
        List<Pair<String, String>> values;

        Cookies() = default;
        Cookies(std::initializer_list<Pair<String, String>> list) : values(list.begin(), list.end()) {}
        explicit Cookies(std::span<const Pair<String, String>> items) : values(items) {}

        explicit Cookies(const std::map<std::string, std::string>& items)
        {
            values.reserve(items.size());
            for (const auto& [k, v] : items)
                values.emplace_back(String(k), String(v));
        }

        explicit Cookies(const std::unordered_map<std::string, std::string>& items)
        {
            values.reserve(items.size());
            for (const auto& [k, v] : items)
                values.emplace_back(String(k), String(v));
        }
    };

    enum class AuthType
    {
        Basic,
        Digest
    };

    struct Authentication
    {
        String username;
        String password;
        AuthType type = AuthType::Basic;

        Authentication() = default;

        Authentication(String user, String pass, AuthType authType = AuthType::Basic)
            : username(std::move(user)), password(std::move(pass)), type(authType)
        {
        }
    };

    struct Bearer
    {
        String token;

        explicit Bearer(String bearerToken) : token(std::move(bearerToken)) {}
    };

    struct UserAgent
    {
        String value;

        explicit UserAgent(String userAgent) : value(std::move(userAgent)) {}
    };

    struct VerifySsl
    {
        bool enabled = true;

        constexpr explicit VerifySsl(bool verify) noexcept : enabled(verify) {}
    };

    struct CaCertificate
    {
        String filePath;

        explicit CaCertificate(String path) : filePath(std::move(path)) {}
    };

    struct FollowRedirects
    {
        bool enabled = true;

        constexpr explicit FollowRedirects(bool follow) noexcept : enabled(follow) {}
    };

    struct MaxRedirects
    {
        int count = 5;

        constexpr explicit MaxRedirects(int maxCount) noexcept : count(maxCount) {}
    };

    struct RetryPolicy
    {
        int maxRetries = 0;
        int64 baseDelayMs = 200;
        int64 maxDelayMs = 10000;
        double backoffMultiplier = 2.0;
        bool jitter = true;
        bool retryNetworkErrors = true;
        bool respectRetryAfter = true;
        List<int> retryableStatusCodes = {429, 502, 503, 504};

        RetryPolicy() = default;

        explicit RetryPolicy(int retries, int64 baseMs = 200, int64 maxMs = 10000, double multiplier = 2.0)
            : maxRetries(retries < 0 ? 0 : retries),
              baseDelayMs(baseMs < 0 ? 0 : baseMs),
              maxDelayMs(maxMs < 0 ? 0 : maxMs),
              backoffMultiplier(multiplier < 1.0 ? 1.0 : multiplier)
        {
        }

        static RetryPolicy none()
        {
            return RetryPolicy{};
        }

        static RetryPolicy exponential(
            int retries,
            int64 baseMs = 200,
            int64 maxMs = 10000,
            double multiplier = 2.0,
            bool withJitter = true
        )
        {
            RetryPolicy p(retries, baseMs, maxMs, multiplier);
            p.jitter = withJitter;
            return p;
        }

        bool shouldRetryStatus(int statusCode) const noexcept
        {
            for (sizetype i = 0; i < retryableStatusCodes.size(); ++i)
            {
                if (retryableStatusCodes[i] == statusCode)
                    return true;
            }
            return false;
        }
    };

    struct OnResponse
    {
        ClientResponseCallback callback;

        explicit OnResponse(ClientResponseCallback cb) : callback(std::move(cb)) {}
    };

    struct DownloadTo
    {
        String filePath;

        explicit DownloadTo(String path) : filePath(std::move(path)) {}
    };

    struct OnProgress
    {
        HttpProgressCallback callback;

        explicit OnProgress(HttpProgressCallback cb) : callback(std::move(cb)) {}
    };

    struct OnUploadProgress
    {
        HttpProgressCallback callback;

        explicit OnUploadProgress(HttpProgressCallback cb) : callback(std::move(cb)) {}
    };

    struct UploadFrom
    {
        String filePath;
        String contentType = "application/octet-stream";

        explicit UploadFrom(String path, String mimeType = "application/octet-stream")
            : filePath(std::move(path)), contentType(std::move(mimeType))
        {
        }
    };

    struct Proxy
    {
        Url url;
        String username;
        String password;
        bool enabled = false;

        Proxy() = default;

        explicit Proxy(Url proxyUrl, String user = {}, String pass = {})
            : url(std::move(proxyUrl)), username(std::move(user)), password(std::move(pass)), enabled(true)
        {
            if (username.isEmpty() && !url.userName().isEmpty())
                username = url.userName();
            if (password.isEmpty() && !url.password().isEmpty())
                password = url.password();
        }

        explicit Proxy(const String& proxyUrlStr, String user = {}, String pass = {})
            : Proxy(Url(proxyUrlStr), std::move(user), std::move(pass))
        {
        }

        explicit Proxy(const char* proxyUrlStr, String user = {}, String pass = {})
            : Proxy(Url(proxyUrlStr ? proxyUrlStr : ""), std::move(user), std::move(pass))
        {
        }

        bool isValid() const noexcept
        {
            return enabled && url.isValid() && !url.host().isEmpty();
        }
    };

    namespace HttpClient
    {
        namespace Detail
        {
            inline Mutex& proxyMutex()
            {
                static Mutex mtx;
                return mtx;
            }

            inline Proxy& appProxyStorage()
            {
                static Proxy p;
                return p;
            }

            inline bool& useSystemProxyStorage() noexcept
            {
                static bool enabled = false;
                return enabled;
            }

            inline bool hostMatchesNoProxy(StringView host, StringView noProxyList)
            {
                if (host.isEmpty() || noProxyList.isEmpty())
                    return false;

                for (StringView rawEntry : noProxyList.splitView(',', String::SkipEmptyParts))
                {
                    String entry = rawEntry.trimmed().toLower();
                    if (entry.isEmpty())
                        continue;
                    if (entry == "*")
                        return true;
                    if (entry.startsWith("."))
                        entry = entry.mid(1);

                    const String lowerHost = host.toLower();
                    const String dotSuffix = "." + entry;
                    if (lowerHost == entry || lowerHost.endsWith(dotSuffix))
                        return true;
                }
                return false;
            }

            inline Proxy resolveSystemProxyFor(const Url& targetUrl)
            {
                const String noProxy = Env::get("NO_PROXY");
                if (!noProxy.isEmpty() && hostMatchesNoProxy(targetUrl.host().view(), noProxy.view()))
                    return {};
                const String noProxyLow = Env::get("no_proxy");
                if (!noProxyLow.isEmpty() && hostMatchesNoProxy(targetUrl.host().view(), noProxyLow.view()))
                    return {};

                const bool isHttps = (targetUrl.scheme() == "https");
                const char* candidatesHttps[] = {
                    "HTTPS_PROXY", "https_proxy", "ALL_PROXY", "all_proxy", "HTTP_PROXY", "http_proxy"};
                const char* candidatesHttp[] = {"HTTP_PROXY", "http_proxy", "ALL_PROXY", "all_proxy"};

                if (isHttps)
                {
                    for (const char* envName : candidatesHttps)
                    {
                        const String val = Env::get(envName);
                        if (!val.isEmpty())
                            return Proxy(val);
                    }
                }
                else
                {
                    for (const char* envName : candidatesHttp)
                    {
                        const String val = Env::get(envName);
                        if (!val.isEmpty())
                            return Proxy(val);
                    }
                }
                return {};
            }
        } // namespace Detail

        inline void setApplicationProxy(Proxy proxy)
        {
            MutexLocker lock(Detail::proxyMutex());
            Detail::appProxyStorage() = std::move(proxy);
        }

        inline Proxy applicationProxy()
        {
            MutexLocker lock(Detail::proxyMutex());
            return Detail::appProxyStorage();
        }

        inline void setUseSystemProxy(bool enabled)
        {
            MutexLocker lock(Detail::proxyMutex());
            Detail::useSystemProxyStorage() = enabled;
        }

        inline bool useSystemProxy()
        {
            MutexLocker lock(Detail::proxyMutex());
            return Detail::useSystemProxyStorage();
        }
    } // namespace HttpClient

    enum class HttpErrorCode
    {
        None = 0,
        InvalidUrl,
        ConnectionFailed,
        Timeout,
        SslError,
        ProxyError,
        SendFailed,
        ReceiveFailed,
        EmptyResponse,
        TooManyRedirects,
        UnsupportedProtocol,
        FileError,
        Canceled,
        Unknown
    };

    struct HttpError
    {
        HttpErrorCode code = HttpErrorCode::None;
        String message;

        explicit operator bool() const noexcept
        {
            return code != HttpErrorCode::None;
        }

        bool operator==(bool rhs) const noexcept
        {
            return static_cast<bool>(*this) == rhs;
        }

        bool operator!=(bool rhs) const noexcept
        {
            return static_cast<bool>(*this) != rhs;
        }

        StringView codeName() const noexcept
        {
            switch (code)
            {
                case HttpErrorCode::None: return "None";
                case HttpErrorCode::InvalidUrl: return "InvalidUrl";
                case HttpErrorCode::ConnectionFailed: return "ConnectionFailed";
                case HttpErrorCode::Timeout: return "Timeout";
                case HttpErrorCode::SslError: return "SslError";
                case HttpErrorCode::ProxyError: return "ProxyError";
                case HttpErrorCode::SendFailed: return "SendFailed";
                case HttpErrorCode::ReceiveFailed: return "ReceiveFailed";
                case HttpErrorCode::EmptyResponse: return "EmptyResponse";
                case HttpErrorCode::TooManyRedirects: return "TooManyRedirects";
                case HttpErrorCode::UnsupportedProtocol: return "UnsupportedProtocol";
                case HttpErrorCode::FileError: return "FileError";
                case HttpErrorCode::Canceled: return "Canceled";
                default: return "Unknown";
            }
        }

        String toString() const
        {
            if (code == HttpErrorCode::None)
                return "None";
            if (message.isEmpty())
                return String(codeName());
            return String(codeName()) + ": " + message;
        }
    };

    struct ClientResponse
    {
        using HeaderList = List<Pair<String, String>>;

        int statusCode = 0;
        String reasonPhrase;
        ByteArray body;
        String text;
        HeaderList headers;
        HeaderList cookies;
        Url effectiveUrl;
        HttpError error;
        String errorMessage;
        int64 elapsed = 0;
        int64 downloadedBytes = 0;

        void setError(HttpErrorCode errCode, String msg)
        {
            if (errCode != HttpErrorCode::None && errCode != HttpErrorCode::Timeout &&
                (msg.toLower().contains("timed out") || msg.toLower().contains("timeout")))
            {
                errCode = HttpErrorCode::Timeout;
            }
            error.code = errCode;
            error.message = msg;
            errorMessage = std::move(msg);
        }

        String statusString() const
        {
            if (statusCode <= 0)
                return {};
            String phrase = reasonPhrase;
            if (phrase.isEmpty())
            {
                switch (statusCode)
                {
                    case 200: phrase = "OK"; break;
                    case 201: phrase = "Created"; break;
                    case 204: phrase = "No Content"; break;
                    case 301: phrase = "Moved Permanently"; break;
                    case 302: phrase = "Found"; break;
                    case 304: phrase = "Not Modified"; break;
                    case 400: phrase = "Bad Request"; break;
                    case 401: phrase = "Unauthorized"; break;
                    case 403: phrase = "Forbidden"; break;
                    case 404: phrase = "Not Found"; break;
                    case 405: phrase = "Method Not Allowed"; break;
                    case 408: phrase = "Request Timeout"; break;
                    case 429: phrase = "Too Many Requests"; break;
                    case 500: phrase = "Internal Server Error"; break;
                    case 502: phrase = "Bad Gateway"; break;
                    case 503: phrase = "Service Unavailable"; break;
                    case 504: phrase = "Gateway Timeout"; break;
                    default: break;
                }
            }
            return phrase.isEmpty() ? String::number(statusCode) : String::number(statusCode) + " " + phrase;
        }

        String summary() const
        {
            const String timeSuffix = " (" + String::number(elapsed) + " ms)";
            if (error)
                return error.toString() + timeSuffix;
            const String st = statusString();
            return (st.isEmpty() ? String("No response") : st) + timeSuffix;
        }

        JsonDocument json(JsonParseError* parseError = nullptr) const
        {
            return JsonDocument::fromJson(body, parseError);
        }

        JsonDocument json(JsonParseError& parseError) const
        {
            return JsonDocument::fromJson(body, parseError);
        }

        XmlDocument xml(XmlParseError* parseError = nullptr) const
        {
            return XmlDocument::fromXml(body, parseError);
        }

        XmlDocument xml(XmlParseError& parseError) const
        {
            return XmlDocument::fromXml(body, parseError);
        }

        explicit operator bool() const noexcept
        {
            return !error && statusCode > 0;
        }

        bool ok() const noexcept
        {
            return !error && statusCode >= 200 && statusCode < 300;
        }

        bool isHttpError() const noexcept
        {
            return !error && statusCode >= 400;
        }

        bool isClientError() const noexcept
        {
            return !error && statusCode >= 400 && statusCode < 500;
        }

        bool isServerError() const noexcept
        {
            return !error && statusCode >= 500 && statusCode < 600;
        }

        String header(StringView name, const String& defaultValue = {}) const
        {
            for (const auto& item : headers)
            {
                if (equalsIgnoreCase(item.first, name))
                    return item.second;
            }
            return defaultValue;
        }

        StringList allHeaders(StringView name) const
        {
            StringList result;
            for (const auto& item : headers)
            {
                if (equalsIgnoreCase(item.first, name))
                    result.append(item.second);
            }
            return result;
        }

        std::span<const uint8> bodySpan() const noexcept
        {
            return body.toStdSpan();
        }

        std::string_view textView() const noexcept
        {
            return text.toStdStringView();
        }

        std::map<String, String> headersStdMap() const
        {
            std::map<String, String> out;
            for (const auto& item : headers)
                out[item.first] = item.second;
            return out;
        }

        static bool equalsIgnoreCase(StringView a, StringView b) noexcept
        {
            return String::equalsIgnoreCase(a, b);
        }
    };

    namespace HttpClientDetail
    {
        struct RequestSpec
        {
            String method = "GET";
            Url url;
            List<Pair<String, String>> headers;
            List<Pair<String, String>> parameters;
            List<Pair<String, String>> payload;
            List<MultipartPart> multipart;
            List<Pair<String, String>> cookies;
            ByteArray body;
            String bodyContentType;
            String uploadFilePath;
            String uploadContentType;
            Authentication auth;
            String bearerToken;
            Proxy proxy;
            int timeoutMs = 30000;
            bool hasBody = false;
            bool hasPayload = false;
            bool hasMultipart = false;
            bool hasUploadFile = false;
            bool hasAuth = false;
            bool hasBearer = false;
            bool hasProxy = false;
            String downloadPath;
            String caCertificatePath;
            HttpProgressCallback progressCallback;
            HttpProgressCallback uploadProgressCallback;
            CancelToken cancelToken = CancelToken::none();
            bool verifySsl = true;
            bool followRedirects = true;
            int maxRedirects = 5;
            RetryPolicy retryPolicy;
            bool hasRetryPolicy = false;
        };

        inline void applyOption(RequestSpec& req, const Timeout& opt)
        {
            if (opt.milliseconds < 0)
                throw std::invalid_argument("Timeout cannot be negative");
            req.timeoutMs = opt.milliseconds;
        }

        inline void applyOption(RequestSpec& req, const Header& opt)
        {
            req.headers.insert(req.headers.end(), opt.values.begin(), opt.values.end());
        }

        inline void applyOption(RequestSpec& req, Header&& opt)
        {
            req.headers.reserve(req.headers.size() + opt.values.size());
            for (auto& kv : opt.values)
                req.headers.emplace_back(std::move(kv));
        }

        inline void applyOption(RequestSpec& req, const Parameters& opt)
        {
            req.parameters.insert(req.parameters.end(), opt.values.begin(), opt.values.end());
        }

        inline void applyOption(RequestSpec& req, Parameters&& opt)
        {
            req.parameters.reserve(req.parameters.size() + opt.values.size());
            for (auto& kv : opt.values)
                req.parameters.emplace_back(std::move(kv));
        }

        inline void applyOption(RequestSpec& req, const Payload& opt)
        {
            req.payload.insert(req.payload.end(), opt.values.begin(), opt.values.end());
            req.hasPayload = true;
        }

        inline void applyOption(RequestSpec& req, Payload&& opt)
        {
            req.payload.reserve(req.payload.size() + opt.values.size());
            for (auto& kv : opt.values)
                req.payload.emplace_back(std::move(kv));
            req.hasPayload = true;
        }

        inline void applyOption(RequestSpec& req, const Multipart& opt)
        {
            req.multipart.insert(req.multipart.end(), opt.parts.begin(), opt.parts.end());
            req.hasMultipart = true;
        }

        inline void applyOption(RequestSpec& req, Multipart&& opt)
        {
            req.multipart.reserve(req.multipart.size() + opt.parts.size());
            for (auto& part : opt.parts)
                req.multipart.emplace_back(std::move(part));
            req.hasMultipart = true;
        }

        inline void applyOption(RequestSpec& req, const Body& opt)
        {
            req.body = opt.value;
            req.bodyContentType = opt.contentType;
            req.hasBody = true;
        }

        inline void applyOption(RequestSpec& req, Body&& opt)
        {
            req.body = std::move(opt.value);
            req.bodyContentType = std::move(opt.contentType);
            req.hasBody = true;
        }

        inline void applyOption(RequestSpec& req, const Cookies& opt)
        {
            req.cookies.insert(req.cookies.end(), opt.values.begin(), opt.values.end());
        }

        inline void applyOption(RequestSpec& req, Cookies&& opt)
        {
            req.cookies.reserve(req.cookies.size() + opt.values.size());
            for (auto& kv : opt.values)
                req.cookies.emplace_back(std::move(kv));
        }

        inline void applyOption(RequestSpec& req, const CancelToken& opt) noexcept
        {
            req.cancelToken = opt;
        }

        inline void applyOption(RequestSpec& req, const Authentication& opt)
        {
            req.auth = opt;
            req.hasAuth = true;
        }

        inline void applyOption(RequestSpec& req, const Bearer& opt)
        {
            req.bearerToken = opt.token;
            req.hasBearer = true;
        }

        inline void applyOption(RequestSpec& req, const UserAgent& opt)
        {
            for (auto& kv : req.headers)
            {
                if (ClientResponse::equalsIgnoreCase(kv.first.view(), "User-Agent"))
                {
                    kv.second = opt.value;
                    return;
                }
            }
            req.headers.emplace_back("User-Agent", opt.value);
        }

        inline void applyOption(RequestSpec& req, const VerifySsl& opt) noexcept
        {
            req.verifySsl = opt.enabled;
        }

        inline void applyOption(RequestSpec& req, const CaCertificate& opt)
        {
            req.caCertificatePath = opt.filePath;
        }

        inline void applyOption(RequestSpec& req, const FollowRedirects& opt) noexcept
        {
            req.followRedirects = opt.enabled;
        }

        inline void applyOption(RequestSpec& req, const MaxRedirects& opt) noexcept
        {
            req.maxRedirects = opt.count < 0 ? 0 : opt.count;
        }

        inline void applyOption(RequestSpec& req, const DownloadTo& opt)
        {
            req.downloadPath = opt.filePath;
        }

        inline void applyOption(RequestSpec& req, const OnProgress& opt)
        {
            req.progressCallback = opt.callback;
        }

        inline void applyOption(RequestSpec& req, const OnUploadProgress& opt)
        {
            req.uploadProgressCallback = opt.callback;
        }

        inline void applyOption(RequestSpec& req, const UploadFrom& opt)
        {
            req.uploadFilePath = opt.filePath;
            req.uploadContentType = opt.contentType;
            req.hasUploadFile = true;
        }

        inline void applyOption(RequestSpec& req, const Proxy& opt)
        {
            req.proxy = opt;
            req.hasProxy = true;
        }

        inline void applyOption(RequestSpec& req, const RetryPolicy& opt)
        {
            req.retryPolicy = opt;
            req.hasRetryPolicy = true;
        }

        inline void applyOption(RequestSpec& req, RetryPolicy&& opt)
        {
            req.retryPolicy = std::move(opt);
            req.hasRetryPolicy = true;
        }

        inline void applyOptions(RequestSpec&) noexcept {}
    } // namespace HttpClientDetail

    template <typename T>
    concept HttpRequestOption = requires(HttpClientDetail::RequestSpec& req, T&& opt)
    {
        HttpClientDetail::applyOption(req, std::forward<T>(opt));
    };

    namespace HttpClientDetail
    {

        template <typename First, typename... Rest>
        void applyOptions(RequestSpec& req, First&& first, Rest&&... rest)
        {
            applyOption(req, std::forward<First>(first));
            applyOptions(req, std::forward<Rest>(rest)...);
        }

        inline String md5Hex(StringView data)
        {
            // clang-format off
            static constexpr Array<uint32, 64> k{{
                0xd76aa478u, 0xe8c7b756u, 0x242070dbu, 0xc1bdceeeu, 0xf57c0fafu, 0x4787c62au, 0xa8304613u, 0xfd469501u,
                0x698098d8u, 0x8b44f7afu, 0xffff5bb1u, 0x895cd7beu, 0x6b901122u, 0xfd987193u, 0xa679438eu, 0x49b40821u,
                0xf61e2562u, 0xc040b340u, 0x265e5a51u, 0xe9b6c7aau, 0xd62f105du, 0x02441453u, 0xd8a1e681u, 0xe7d3fbc8u,
                0x21e1cde6u, 0xc33707d6u, 0xf4d50d87u, 0x455a14edu, 0xa9e3e905u, 0xfcefa3f8u, 0x676f02d9u, 0x8d2a4c8au,
                0xfffa3942u, 0x8771f681u, 0x6d9d6122u, 0xfde5380cu, 0xa4beea44u, 0x4bdecfa9u, 0xf6bb4b60u, 0xbebfbc70u,
                0x289b7ec6u, 0xeaa127fau, 0xd4ef3085u, 0x04881d05u, 0xd9d4d039u, 0xe6db99e5u, 0x1fa27cf8u, 0xc4ac5665u,
                0xf4292244u, 0x432aff97u, 0xab9423a7u, 0xfc93a039u, 0x655b59c3u, 0x8f0ccc92u, 0xffeff47du, 0x85845dd1u,
                0x6fa87e4fu, 0xfe2ce6e0u, 0xa3014314u, 0x4e0811a1u, 0xf7537e82u, 0xbd3af235u, 0x2ad7d2bbu, 0xeb86d391u
            }};
            static constexpr Array<uint32, 64> r{{
                7, 12, 17, 22,  7, 12, 17, 22,  7, 12, 17, 22,  7, 12, 17, 22,
                5,  9, 14, 20,  5,  9, 14, 20,  5,  9, 14, 20,  5,  9, 14, 20,
                4, 11, 16, 23,  4, 11, 16, 23,  4, 11, 16, 23,  4, 11, 16, 23,
                6, 10, 15, 21,  6, 10, 15, 21,  6, 10, 15, 21,  6, 10, 15, 21
            }};
            // clang-format on

            uint32 h0 = 0x67452301u, h1 = 0xefcdab89u, h2 = 0x98badcfeu, h3 = 0x10325476u;
            List<uint8> msg(data.begin(), data.end());
            const uint64 bitLen = msg.size() * 8u;
            msg.append(0x80u);
            while ((msg.size() % 64u) != 56u)
                msg.append(0x00u);
            for (int i = 0; i < 8; ++i)
                msg.append(static_cast<uint8>((bitLen >> (i * 8)) & 0xFFu));

            auto rotl = [](uint32 x, uint32 c) noexcept
            {
                return (x << c) | (x >> (32u - c));
            };

            for (sizetype off = 0; off < msg.size(); off += 64u)
            {
                Array<uint32, 16> w{};
                for (sizetype i = 0; i < 16u; ++i)
                {
                    w[i] = static_cast<uint32>(msg[off + i * 4u]) | (static_cast<uint32>(msg[off + i * 4u + 1u]) << 8) |
                           (static_cast<uint32>(msg[off + i * 4u + 2u]) << 16) |
                           (static_cast<uint32>(msg[off + i * 4u + 3u]) << 24);
                }
                uint32 a = h0, b = h1, c = h2, d = h3;
                for (uint32 i = 0; i < 64u; ++i)
                {
                    uint32 f = 0, g = 0;
                    if (i < 16u)
                    {
                        f = (b & c) | ((~b) & d);
                        g = i;
                    }
                    else if (i < 32u)
                    {
                        f = (d & b) | ((~d) & c);
                        g = (5u * i + 1u) % 16u;
                    }
                    else if (i < 48u)
                    {
                        f = b ^ c ^ d;
                        g = (3u * i + 5u) % 16u;
                    }
                    else
                    {
                        f = c ^ (b | (~d));
                        g = (7u * i) % 16u;
                    }

                    const uint32 temp = d;
                    d = c;
                    c = b;
                    b = b + rotl(a + f + k[i] + w[g], r[i]);
                    a = temp;
                }
                h0 += a;
                h1 += b;
                h2 += c;
                h3 += d;
            }

            const Array<uint32, 4> hs{h0, h1, h2, h3};
            Array<char, 33> hex{};
            for (std::size_t i = 0; i < 4u; ++i)
            {
                std::snprintf(
                    hex.data() + i * 8u,
                    9,
                    "%02x%02x%02x%02x",
                    hs[i] & 0xFFu,
                    (hs[i] >> 8) & 0xFFu,
                    (hs[i] >> 16) & 0xFFu,
                    (hs[i] >> 24) & 0xFFu
                );
            }
            return String(hex.data());
        }

        inline String extractDigestParam(StringView header, StringView key)
        {
            const String needle = String(key) + "=";
            auto pos = header.indexOf(needle);
            if (pos == StringView::npos)
                return {};
            pos += needle.size();
            if (pos >= header.size())
                return {};
            if (header[pos] == '"')
            {
                ++pos;
                const auto end = header.indexOf('"', pos);
                return end == StringView::npos ? String() : String(header.sliced(pos, end - pos));
            }
            const auto end = header.indexOf(',', pos);
            return (end == StringView::npos ? header.sliced(pos) : header.sliced(pos, end - pos)).trimmed().toString();
        }

        inline String buildDigestAuthHeader(
            const String& wwwAuth,
            const Authentication& auth,
            const String& method,
            const String& uri,
            uint32& nonceCount
        )
        {
            const String realm = extractDigestParam(wwwAuth, "realm");
            const String nonce = extractDigestParam(wwwAuth, "nonce");
            const String qop = extractDigestParam(wwwAuth, "qop");
            const String opaque = extractDigestParam(wwwAuth, "opaque");

            const String ha1 = md5Hex(auth.username + ":" + realm + ":" + auth.password);
            const String ha2 = md5Hex(method + ":" + uri);

            String responseHash;
            String extra;
            if (!qop.isEmpty())
            {
                ++nonceCount;
                Array<char, 16> ncBuf{};
                std::snprintf(ncBuf.data(), ncBuf.size(), "%08x", nonceCount);
                const String nc(ncBuf.data());
                const String cnonce = "0a4f113b";
                const String chosenQop = qop.contains("auth") ? String("auth") : qop.view().splitView(',').first().trimmed().toString();
                responseHash = md5Hex(ha1 + ":" + nonce + ":" + nc + ":" + cnonce + ":" + chosenQop + ":" + ha2);
                extra = ", qop=" + chosenQop + ", nc=" + nc + ", cnonce=\"" + cnonce + "\"";
            }
            else
            {
                responseHash = md5Hex(ha1 + ":" + nonce + ":" + ha2);
            }

            String header = "Digest username=\"" + auth.username + "\", realm=\"" + realm + "\", nonce=\"" + nonce +
                            "\", uri=\"" + uri + "\", response=\"" + responseHash + "\"" + extra;

            if (!opaque.isEmpty())
                header.append(", opaque=\"" + opaque + "\"");

            return header;
        }

        inline ByteArray decodeChunked(StringView chunked)
        {
            ByteArray out;
            out.reserve(chunked.size());
            sizetype pos = 0;
            while (pos < chunked.size())
            {
                const auto lineEnd = chunked.indexOf("\r\n", pos);
                if (lineEnd == StringView::npos)
                    break;

                String hexSize(chunked.sliced(pos, lineEnd - pos));
                const auto semi = hexSize.indexOf(';');
                if (semi != String::npos)
                    hexSize.resize(semi);

                const sizetype len = std::strtoull(hexSize.c_str(), nullptr, 16);
                pos = lineEnd + 2;
                if (len == 0)
                    break;
                if (pos + len > chunked.size())
                {
                    const auto tail = chunked.sliced(pos);
                    out.append(tail.data(), tail.size());
                    break;
                }

                out.append(chunked.sliced(pos, len).data(), len);
                pos += len + 2;
            }
            return out;
        }

        inline bool isChunkedBodyComplete(StringView chunked) noexcept
        {
            sizetype pos = 0;
            while (pos < chunked.size())
            {
                const auto lineEnd = chunked.indexOf("\r\n", pos);
                if (lineEnd == StringView::npos)
                    return false;

                String hexSize(chunked.sliced(pos, lineEnd - pos));
                const auto semi = hexSize.indexOf(';');
                if (semi != String::npos)
                    hexSize.resize(semi);

                const sizetype len = std::strtoull(hexSize.c_str(), nullptr, 16);
                pos = lineEnd + 2;
                if (len == 0)
                    return chunked.indexOf("\r\n", pos) != StringView::npos;
                if (pos + len + 2 > chunked.size())
                    return false;
                pos += len + 2;
            }
            return false;
        }

        inline void buildFinalBodyAndType(const RequestSpec& spec, ByteArray& outBody, String& outContentType)
        {
            if (spec.hasPayload)
            {
                String encoded;
                for (sizetype i = 0; i < spec.payload.size(); ++i)
                {
                    if (i > 0)
                        encoded.append('&');
                    encoded.append(Url::percentEncode(spec.payload[i].first, true));
                    encoded.append('=');
                    encoded.append(Url::percentEncode(spec.payload[i].second, true));
                }
                outBody = ByteArray(encoded.view());
                outContentType = "application/x-www-form-urlencoded";
                return;
            }

            if (spec.hasMultipart)
            {
                auto sanitizeParam = [](StringView s)
                {
                    String clean;
                    clean.reserve(s.size());
                    for (char c : s)
                    {
                        if (c == '\r' || c == '\n' || c == '\0')
                            continue;
                        if (c == '"' || c == '\\')
                            clean.append('_');
                        else
                            clean.append(c);
                    }
                    return clean;
                };

                const String boundary = "----KiteHttpBoundary" + Uuid::createUuid().toString(Uuid::Id128);

                sizetype estimatedSize = boundary.size() + 6;
                for (const auto& part : spec.multipart)
                {
                    estimatedSize += boundary.size() + part.name.size() + part.filename.size() +
                                     part.contentType.size() + part.data.size() + 96;
                }

                ByteArray raw;
                raw.reserve(estimatedSize);
                for (const auto& part : spec.multipart)
                {
                    raw.append("--");
                    raw.append(boundary.view());
                    raw.append("\r\nContent-Disposition: form-data; name=\"");
                    raw.append(sanitizeParam(part.name).view());
                    raw.append('"');
                    if (!part.filename.isEmpty())
                    {
                        raw.append("; filename=\"");
                        raw.append(sanitizeParam(part.filename).view());
                        raw.append('"');
                    }
                    raw.append("\r\n");
                    if (!part.contentType.isEmpty())
                    {
                        String cleanMime;
                        for (char c : part.contentType)
                        {
                            if (c != '\r' && c != '\n' && c != '\0')
                                cleanMime.append(c);
                        }
                        if (!cleanMime.isEmpty())
                        {
                            raw.append("Content-Type: ");
                            raw.append(cleanMime.view());
                            raw.append("\r\n");
                        }
                    }
                    raw.append("\r\n");
                    if (!part.data.isEmpty())
                        raw.append(part.data);
                    raw.append("\r\n");
                }
                raw.append("--");
                raw.append(boundary.view());
                raw.append("--\r\n");

                outBody = std::move(raw);
                outContentType = "multipart/form-data; boundary=" + boundary;
                return;
            }

            outBody = spec.body;
            outContentType = spec.bodyContentType;
        }

        inline void buildFinalBodyAndType(RequestSpec&& spec, ByteArray& outBody, String& outContentType)
        {
            if (spec.hasPayload || spec.hasMultipart)
            {
                buildFinalBodyAndType(static_cast<const RequestSpec&>(spec), outBody, outContentType);
                return;
            }
            outBody = std::move(spec.body);
            outContentType = std::move(spec.bodyContentType);
        }

        inline ClientResponse
        parseRawHttpResponse(const ByteArray& raw, bool isHead, const Url& effectiveUrl, int64 elapsedMs)
        {
            ClientResponse resp;
            resp.effectiveUrl = effectiveUrl;
            resp.elapsed = elapsedMs;

            const auto msgCut = raw.toStringView().splitOnce("\r\n\r\n");
            if (!msgCut)
            {
                resp.setError(
                    raw.isEmpty() ? HttpErrorCode::EmptyResponse : HttpErrorCode::ReceiveFailed,
                    "Incomplete HTTP response"
                );
                return resp;
            }

            const StringView headerBlock = msgCut.first;
            const StringView rawBody = msgCut.second;

            const auto [statusLine, headerLines] = headerBlock.splitOnce("\r\n");
            const auto protoCut = statusLine.splitOnce(' ');
            if (!protoCut)
            {
                resp.setError(HttpErrorCode::ReceiveFailed, "Invalid HTTP status line");
                return resp;
            }

            const auto [codeStr, reasonView] = protoCut.second.trimmed().splitOnce(' ');
            resp.statusCode = codeStr.toInt();
            if (resp.statusCode <= 0)
            {
                resp.setError(HttpErrorCode::ReceiveFailed, "Invalid HTTP status code");
                return resp;
            }
            if (!reasonView.isEmpty())
                resp.reasonPhrase = reasonView.trimmed().toString();

            for (StringView line : headerLines.lineViews(String::SkipEmptyParts))
            {
                if (const auto hdrCut = line.splitOnce(':'))
                {
                    String key = hdrCut.first.trimmed().toString();
                    String val = hdrCut.second.trimmed().toString();
                    if (ClientResponse::equalsIgnoreCase(key, "Set-Cookie"))
                    {
                        const StringView kv = hdrCut.second.splitOnce(';').first;
                        if (const auto eqCut = kv.splitOnce('='))
                        {
                            resp.cookies.emplace_back(
                                eqCut.first.trimmed().toString(), eqCut.second.trimmed().toString()
                            );
                        }
                    }
                    resp.headers.emplace_back(std::move(key), std::move(val));
                }
            }

            if (!isHead)
            {
                if (resp.header("Transfer-Encoding").toLower().contains("chunked"))
                    resp.body = decodeChunked(rawBody);
                else
                    resp.body = ByteArray(rawBody.data(), rawBody.size());

                const String contentEnc = resp.header("Content-Encoding").trimmed().toLower();
                if (!resp.body.isEmpty() && (contentEnc == "gzip" || contentEnc == "x-gzip" || contentEnc == "deflate"))
                {
                    constexpr std::size_t kMaxDecompressedBodyBytes = 128u * 1024u * 1024u;
                    const CompressionFormat fmt = (contentEnc == "deflate") ? CompressionFormat::Auto
                                                                            : CompressionFormat::Gzip;
                    ByteArray decoded = resp.body.uncompressed(fmt, kMaxDecompressedBodyBytes);
                    if (decoded.isEmpty())
                    {
                        resp.setError(
                            HttpErrorCode::ReceiveFailed,
                            "Failed to decompress HTTP response or size exceeds 128 MB limit"
                        );
                        resp.body.clear();
                        return resp;
                    }
                    resp.body = std::move(decoded);
                }

                resp.downloadedBytes = resp.body.size();
                resp.text = resp.body.toString();
            }

            return resp;
        }

        inline int remainingTimeoutMs(const ElapsedTimer& timer, int timeoutMs) noexcept
        {
            if (timeoutMs < 0)
                return -1;
            const int64 elapsed = timer.elapsed();
            if (elapsed >= timeoutMs)
                return 0;
            return static_cast<int>(timeoutMs - elapsed);
        }

        template <typename ReadFn, typename TimedOutFn>
        ClientResponse receiveHttpResponseStream(
            ReadFn&& readChunk,
            TimedOutFn&& isSocketTimedOut,
            bool isHead,
            const Url& targetUrl,
            const String& downloadPath,
            const HttpProgressCallback& progressCallback,
            bool allowFileStream,
            ElapsedTimer& timer,
            int64 elapsedBase,
            int timeoutMs,
            const CancelToken& cancelToken
        )
        {
            auto isCanceled = [&]() noexcept -> bool { return cancelToken.isCanceled(); };
            auto makeCanceledResp = [&]() -> ClientResponse
            {
                ClientResponse errResp;
                errResp.effectiveUrl = targetUrl;
                errResp.setError(HttpErrorCode::Canceled, "HTTP request canceled");
                errResp.elapsed = elapsedBase + timer.elapsed();
                return errResp;
            };
            auto makeTimeoutResp = [&]() -> ClientResponse
            {
                ClientResponse errResp;
                errResp.effectiveUrl = targetUrl;
                errResp.setError(HttpErrorCode::Timeout, "HTTP request timed out");
                errResp.elapsed = elapsedBase + timer.elapsed();
                return errResp;
            };

            ByteArray headerBuf;
            sizetype sep = ByteArray::npos;

            auto calcPollSlice = [&](int rem) noexcept -> int
            {
                if (!cancelToken.isValid())
                    return rem;
                return (rem < 0) ? 25 : std::min(rem, 25);
            };

            constexpr sizetype kMaxResponseHeaderBytes = 64u * 1024u;
            while (sep == ByteArray::npos)
            {
                if (isCanceled())
                    return makeCanceledResp();
                const int rem = remainingTimeoutMs(timer, timeoutMs);
                if (timeoutMs >= 0 && rem <= 0)
                    return makeTimeoutResp();

                const int sliceMs = calcPollSlice(rem);
                ByteArray chunk = readChunk(sliceMs);
                if (chunk.isEmpty())
                {
                    if (isCanceled())
                        return makeCanceledResp();
                    const int remAfter = remainingTimeoutMs(timer, timeoutMs);
                    if (timeoutMs >= 0 && remAfter <= 0)
                        return makeTimeoutResp();
                    if (isSocketTimedOut())
                    {
                        if (timeoutMs < 0 || sliceMs < rem)
                            continue;
                        return makeTimeoutResp();
                    }
                    break;
                }
                headerBuf.append(chunk);
                sep = headerBuf.indexOf("\r\n\r\n");
                if (sep == ByteArray::npos && headerBuf.size() > kMaxResponseHeaderBytes)
                {
                    ClientResponse errResp;
                    errResp.effectiveUrl = targetUrl;
                    errResp.setError(HttpErrorCode::ReceiveFailed, "HTTP response headers exceed 64 KB safety limit");
                    errResp.elapsed = elapsedBase + timer.elapsed();
                    return errResp;
                }
            }

            if (sep == ByteArray::npos)
            {
                return parseRawHttpResponse(headerBuf, isHead, targetUrl, elapsedBase + timer.elapsed());
            }

            const ByteArray headerOnly = headerBuf.left(sep + 4);
            const ByteArray initialBody = headerBuf.mid(sep + 4);

            ClientResponse meta = parseRawHttpResponse(headerOnly, true, targetUrl, elapsedBase + timer.elapsed());
            if (meta.error)
                return meta;

            const int code = meta.statusCode;
            const bool isRedirect = (code == 301 || code == 302 || code == 303 || code == 307 || code == 308);
            const bool isChunked = meta.header("Transfer-Encoding").toLower().contains("chunked");
            const String clRaw = meta.header("Content-Length");
            const StringView clView = clRaw.trimmedView();
            bool clOk = false;
            const int64 clParsed = clView.toLongLong(&clOk);
            const int64 totalBytes = (!clView.isEmpty() && clOk) ? clParsed : -1;

            const bool streamToFile = allowFileStream && !isHead && !isRedirect && code != 401 &&
                                      !downloadPath.isEmpty() && !isChunked;

            if (streamToFile)
            {
                File outFile(downloadPath);
                if (!outFile.open(File::WriteOnly))
                {
                    meta.setError(HttpErrorCode::FileError, "Cannot open download target file: " + downloadPath);
                    meta.elapsed = elapsedBase + timer.elapsed();
                    return meta;
                }

                int64 received = 0;
                auto writeSlice = [&](const ByteArray& slice) -> bool
                {
                    if (slice.isEmpty())
                        return true;
                    if (!outFile.writeBytes(slice))
                        return false;
                    received += slice.size();
                    if (progressCallback)
                        progressCallback(received, totalBytes);
                    return true;
                };

                if (!writeSlice(initialBody))
                {
                    meta.setError(HttpErrorCode::FileError, "Failed writing to download file: " + downloadPath);
                    meta.elapsed = elapsedBase + timer.elapsed();
                    return meta;
                }

                while (totalBytes < 0 || received < totalBytes)
                {
                    if (isCanceled())
                    {
                        outFile.close();
                        return makeCanceledResp();
                    }
                    const int rem = remainingTimeoutMs(timer, timeoutMs);
                    if (timeoutMs >= 0 && rem <= 0)
                    {
                        outFile.close();
                        return makeTimeoutResp();
                    }
                    const int sliceMs = calcPollSlice(rem);
                    ByteArray chunk = readChunk(sliceMs);
                    if (chunk.isEmpty())
                    {
                        if (isCanceled())
                        {
                            outFile.close();
                            return makeCanceledResp();
                        }
                        const int remAfter = remainingTimeoutMs(timer, timeoutMs);
                        if (timeoutMs >= 0 && remAfter <= 0)
                        {
                            outFile.close();
                            return makeTimeoutResp();
                        }
                        if (isSocketTimedOut())
                        {
                            if (timeoutMs < 0 || sliceMs < rem)
                                continue;
                            outFile.close();
                            return makeTimeoutResp();
                        }
                        break;
                    }
                    if (!writeSlice(chunk))
                    {
                        meta.setError(HttpErrorCode::FileError, "Failed writing to download file: " + downloadPath);
                        meta.elapsed = elapsedBase + timer.elapsed();
                        return meta;
                    }
                }

                outFile.flush();
                outFile.close();
                if (!isHead && totalBytes >= 0 && received < totalBytes)
                {
                    meta.setError(
                        HttpErrorCode::ReceiveFailed,
                        "Incomplete HTTP download body (connection closed prematurely)"
                    );
                    meta.elapsed = elapsedBase + timer.elapsed();
                    return meta;
                }
                meta.downloadedBytes = received;
                meta.elapsed = elapsedBase + timer.elapsed();
                return meta;
            }

            constexpr int64 kMaxBufferedBodyBytes = 128LL * 1024LL * 1024LL;
            if (!isHead && totalBytes > kMaxBufferedBodyBytes)
            {
                meta.setError(
                    HttpErrorCode::ReceiveFailed,
                    "HTTP response body exceeds 128 MB memory limit (use DownloadTo for large files)"
                );
                meta.elapsed = elapsedBase + timer.elapsed();
                return meta;
            }

            const sizetype headerLen = sep + 4;
            ByteArray fullRaw;
            if (!isHead && totalBytes > 0)
                fullRaw.reserve(headerLen + static_cast<sizetype>(totalBytes));
            fullRaw.append(headerOnly);
            fullRaw.append(initialBody);
            int64 received = initialBody.size();
            if (!isHead && progressCallback && received > 0)
                progressCallback(received, totalBytes);

            while (true)
            {
                if (isHead)
                    break;
                if (totalBytes >= 0 && received >= totalBytes)
                    break;
                if (isChunked && isChunkedBodyComplete(ByteArrayView(fullRaw).sliced(headerLen)))
                    break;
                if (isCanceled())
                    return makeCanceledResp();

                const int rem = remainingTimeoutMs(timer, timeoutMs);
                if (timeoutMs >= 0 && rem <= 0)
                    return makeTimeoutResp();

                const int sliceMs = calcPollSlice(rem);
                ByteArray chunk = readChunk(sliceMs);
                if (chunk.isEmpty())
                {
                    if (isCanceled())
                        return makeCanceledResp();
                    const int remAfter = remainingTimeoutMs(timer, timeoutMs);
                    if (timeoutMs >= 0 && remAfter <= 0)
                        return makeTimeoutResp();
                    if (isSocketTimedOut())
                    {
                        if (timeoutMs < 0 || sliceMs < rem)
                            continue;
                        return makeTimeoutResp();
                    }
                    break;
                }
                fullRaw.append(chunk);
                received += chunk.size();
                if (received > kMaxBufferedBodyBytes)
                {
                    meta.setError(
                        HttpErrorCode::ReceiveFailed,
                        "HTTP response body exceeds 128 MB memory limit (use DownloadTo for large files)"
                    );
                    meta.elapsed = elapsedBase + timer.elapsed();
                    return meta;
                }
                if (progressCallback)
                    progressCallback(received, totalBytes);
            }

            if (!isHead && totalBytes >= 0 && received < totalBytes)
            {
                meta.setError(
                    HttpErrorCode::ReceiveFailed,
                    "Incomplete HTTP response body (connection closed prematurely)"
                );
                meta.elapsed = elapsedBase + timer.elapsed();
                return meta;
            }
            if (!isHead && isChunked && !isChunkedBodyComplete(ByteArrayView(fullRaw).sliced(headerLen)))
            {
                meta.setError(
                    HttpErrorCode::ReceiveFailed,
                    "Incomplete chunked HTTP response body (connection closed prematurely)"
                );
                meta.elapsed = elapsedBase + timer.elapsed();
                return meta;
            }

            ClientResponse parsed = parseRawHttpResponse(fullRaw, isHead, targetUrl, elapsedBase + timer.elapsed());

            if (!parsed.error && !isHead && !isRedirect && code != 401 && !downloadPath.isEmpty())
            {
                File outFile(downloadPath);
                if (!outFile.open(File::WriteOnly) || !outFile.writeBytes(parsed.body))
                {
                    parsed.setError(HttpErrorCode::FileError, "Failed writing to download file: " + downloadPath);
                    return parsed;
                }
                outFile.flush();
                outFile.close();
                parsed.downloadedBytes = parsed.body.size();
                parsed.body.clear();
                parsed.text.clear();
            }

            return parsed;
        }

        inline String buildProxyAuthHeader(const Proxy& proxy)
        {
            if (proxy.username.isEmpty() && proxy.password.isEmpty())
                return {};
            const String creds = proxy.username + ":" + proxy.password;
            return "Basic " + ByteArray(creds.view()).toBase64();
        }

        template <typename SocketType>
        inline bool streamUploadFileToSocket(
            SocketType& socket,
            File& uploadFile,
            int64 totalBytes,
            int timeoutMs,
            const HttpProgressCallback& uploadProgressCallback,
            String& outError,
            const CancelToken& cancelToken = CancelToken::none(),
            bool* outCanceled = nullptr
        )
        {
            int64 sentTotal = 0;
            if (uploadProgressCallback)
                uploadProgressCallback(0, totalBytes);

            while (true)
            {
                if (cancelToken.isCanceled())
                {
                    if (outCanceled)
                        *outCanceled = true;
                    outError = "HTTP request canceled";
                    return false;
                }

                const ByteArray chunk = uploadFile.readBytes(16384);
                if (chunk.isEmpty())
                    break;

                if (socket.write(chunk, timeoutMs) < 0)
                {
                    outError = socket.errorString().isEmpty() ? String("Failed while streaming upload file")
                                                              : socket.errorString();
                    return false;
                }
                sentTotal += chunk.size();
                if (uploadProgressCallback)
                    uploadProgressCallback(sentTotal, totalBytes);
            }
            return true;
        }

        inline bool isValidWireToken(StringView s) noexcept
        {
            if (s.isEmpty())
                return false;
            for (unsigned char c : s)
            {
                if (c <= 0x20 || c >= 0x7F || c == ':')
                    return false;
            }
            return true;
        }

        inline String sanitizeWireValue(StringView s)
        {
            String out;
            out.reserve(s.size());
            for (char c : s)
            {
                if (c != '\r' && c != '\n' && c != '\0')
                    out.append(c);
            }
            return out;
        }

        inline bool establishHttpConnectTunnel(
            TcpSocket& sock,
            const String& targetHost,
            int targetPort,
            const Proxy& proxy,
            int timeoutMs,
            String& outError
        )
        {
            if (targetHost.isEmpty() || targetHost.contains('\r') || targetHost.contains('\n') ||
                targetHost.contains(' ') || targetHost.contains('\0'))
            {
                outError = "Invalid target host for CONNECT tunnel";
                return false;
            }
            const String authority = targetHost + ":" + String::number(targetPort);
            String connectReq;
            connectReq.append("CONNECT ");
            connectReq.append(authority);
            connectReq.append(" HTTP/1.1\r\nHost: ");
            connectReq.append(authority);
            connectReq.append("\r\n");

            const String proxyAuth = buildProxyAuthHeader(proxy);
            if (!proxyAuth.isEmpty())
            {
                connectReq.append("Proxy-Authorization: ");
                connectReq.append(proxyAuth);
                connectReq.append("\r\n");
            }
            connectReq.append("Proxy-Connection: Keep-Alive\r\n\r\n");

            if (sock.write(connectReq.view(), timeoutMs) < 0)
            {
                outError = sock.errorString().isEmpty() ? String("Proxy CONNECT write failed") : sock.errorString();
                return false;
            }

            ByteArray rawResp;
            while (rawResp.indexOf("\r\n\r\n") == ByteArray::npos)
            {
                const ByteArray chunk = sock.read(1024, timeoutMs);
                if (chunk.isEmpty())
                {
                    outError = "Incomplete proxy CONNECT response";
                    return false;
                }
                rawResp.append(chunk);
                if (rawResp.size() > 32768)
                {
                    outError = "Proxy CONNECT response header too large";
                    return false;
                }
            }

            const StringView statusLine = rawResp.toStringView().splitOnce("\r\n").first;
            const auto protoCut = statusLine.splitOnce(' ');
            if (!protoCut)
            {
                outError = "Invalid proxy CONNECT status line";
                return false;
            }
            const int statusCode = protoCut.second.trimmed().splitOnce(' ').first.toInt();
            if (statusCode < 200 || statusCode >= 300)
            {
                outError = "Proxy CONNECT tunnel rejected (HTTP " + String::number(statusCode) + ")";
                return false;
            }
            return true;
        }

        inline ClientResponse executeSingleWire(
            const String& method,
            const Url& targetUrl,
            const List<Pair<String, String>>& headers,
            const List<Pair<String, String>>& cookies,
            const ByteArray& body,
            const String& contentType,
            const String& uploadFilePath,
            const String& authHeader,
            const Proxy& proxy,
            int timeoutMs,
            bool verifySsl,
            const String& downloadPath,
            const HttpProgressCallback& progressCallback,
            const HttpProgressCallback& uploadProgressCallback,
            bool allowFileStream,
            int64 elapsedBase,
            const CancelToken& cancelToken = CancelToken::none(),
            const String& caCertificatePath = {}
        )
        {
            (void)verifySsl;
            (void)caCertificatePath;
            ClientResponse resp;
            resp.effectiveUrl = targetUrl;
            if (cancelToken.isCanceled())
            {
                resp.setError(HttpErrorCode::Canceled, "HTTP request canceled");
                resp.elapsed = elapsedBase;
                return resp;
            }

            const bool isHttps = (targetUrl.scheme() == "https");
            const int port = targetUrl.port(isHttps ? 443 : 80);
            const bool useProxy = proxy.isValid();

            File uploadFile(uploadFilePath);
            int64 uploadFileSize = 0;
            if (!uploadFilePath.isEmpty())
            {
                if (!uploadFile.exists() || !uploadFile.open(File::ReadOnly))
                {
                    resp.setError(HttpErrorCode::FileError, "Cannot open upload file: " + uploadFilePath);
                    resp.elapsed = elapsedBase;
                    return resp;
                }
                uploadFileSize = uploadFile.size();
            }

            String requestTarget = targetUrl.pathWithQuery();
            if (!isHttps && useProxy)
            {
                requestTarget = targetUrl.scheme() + "://" + targetUrl.host();
                if (port != 80)
                    requestTarget += ":" + String::number(port);
                requestTarget += targetUrl.pathWithQuery();
            }

            const bool inlineBodyInWire = (!body.isEmpty() && body.size() <= 4096);
            ByteArray wire;
            wire.reserve(256 + (inlineBodyInWire ? body.size() : 0));
            wire.append(method.view());
            wire.append(' ');
            wire.append(requestTarget.view());
            wire.append(" HTTP/1.1\r\n");

            bool hasHost = false;
            bool hasUserAgent = false;
            bool hasContentType = false;
            bool hasConnection = false;
            bool hasAuth = false;
            bool hasProxyAuth = false;
            bool hasAcceptEncoding = false;

            for (const auto& kv : headers)
            {
                if (!isValidWireToken(kv.first))
                    continue;
                if (ClientResponse::equalsIgnoreCase(kv.first, "Host"))
                    hasHost = true;
                else if (ClientResponse::equalsIgnoreCase(kv.first, "User-Agent"))
                    hasUserAgent = true;
                else if (ClientResponse::equalsIgnoreCase(kv.first, "Content-Type"))
                    hasContentType = true;
                else if (ClientResponse::equalsIgnoreCase(kv.first, "Connection"))
                    hasConnection = true;
                else if (ClientResponse::equalsIgnoreCase(kv.first, "Authorization"))
                    hasAuth = true;
                else if (ClientResponse::equalsIgnoreCase(kv.first, "Proxy-Authorization"))
                    hasProxyAuth = true;
                else if (ClientResponse::equalsIgnoreCase(kv.first, "Accept-Encoding"))
                    hasAcceptEncoding = true;

                wire.append(kv.first.view());
                wire.append(": ");
                wire.append(sanitizeWireValue(kv.second).view());
                wire.append("\r\n");
            }

            if (!hasHost)
            {
                wire.append("Host: ");
                wire.append(targetUrl.host().view());
                if ((!isHttps && port != 80) || (isHttps && port != 443))
                {
                    wire.append(':');
                    wire.append(String::number(port).view());
                }
                wire.append("\r\n");
            }

            if (!hasUserAgent)
                wire.append("User-Agent: KiteHttp/1.0\r\n");

            if (!hasAcceptEncoding)
                wire.append("Accept-Encoding: gzip, deflate\r\n");

            if (!hasAuth && !authHeader.isEmpty())
            {
                wire.append("Authorization: ");
                wire.append(authHeader.view());
                wire.append("\r\n");
            }

            if (!isHttps && useProxy && !hasProxyAuth)
            {
                const String proxyAuth = buildProxyAuthHeader(proxy);
                if (!proxyAuth.isEmpty())
                {
                    wire.append("Proxy-Authorization: ");
                    wire.append(proxyAuth.view());
                    wire.append("\r\n");
                }
            }

            if (!cookies.isEmpty())
            {
                String cookieLine;
                for (const auto& ck : cookies)
                {
                    const String cleanName = sanitizeWireValue(ck.first);
                    if (cleanName.isEmpty() || cleanName.contains(';') || cleanName.contains('='))
                        continue;
                    if (!cookieLine.isEmpty())
                        cookieLine.append("; ");
                    cookieLine.append(cleanName);
                    cookieLine.append('=');
                    cookieLine.append(sanitizeWireValue(ck.second));
                }
                if (!cookieLine.isEmpty())
                {
                    wire.append("Cookie: ");
                    wire.append(cookieLine.view());
                    wire.append("\r\n");
                }
            }

            if (!hasContentType && !contentType.isEmpty())
            {
                wire.append("Content-Type: ");
                wire.append(contentType.view());
                wire.append("\r\n");
            }

            const int64 totalContentLength = !uploadFilePath.isEmpty() ? uploadFileSize
                                                                       : static_cast<int64>(body.size());

            if (totalContentLength > 0 || method == "POST" || method == "PUT" || method == "PATCH")
            {
                wire.append("Content-Length: ");
                wire.append(String::number(totalContentLength).view());
                wire.append("\r\n");
            }

            if (!hasConnection)
            {
                if (!isHttps && useProxy)
                    wire.append("Proxy-Connection: close\r\n");
                wire.append("Connection: close\r\n");
            }

            wire.append("\r\n");
            if (inlineBodyInWire)
                wire.append(body);

            ElapsedTimer timer;
            timer.start();
            const bool isHead = (method == "HEAD");

            if (isHttps)
            {
#ifdef KITE_ENABLE_SSL
                SslSocket ssl;
                ssl.setPeerVerifyMode(verifySsl ? SslSocket::VerifyPeer : SslSocket::VerifyNone);
                if (!caCertificatePath.isEmpty())
                    ssl.setCaCertificates(caCertificatePath);
                ssl.setCancelToken(cancelToken);
                ssl.setServerName(targetUrl.host());

                if (useProxy)
                {
                    const int proxyPort = proxy.url.port(8080);
                    if (!ssl.connectToHost(proxy.url.host(), static_cast<uint16>(proxyPort), timeoutMs))
                    {
                        resp.setError(
                            cancelToken.isCanceled() ? HttpErrorCode::Canceled : HttpErrorCode::ProxyError,
                            ssl.errorString().isEmpty() ? String("Proxy connection failed") : ssl.errorString()
                        );
                        resp.elapsed = elapsedBase + timer.elapsed();
                        return resp;
                    }
                    String tunnelErr;
                    if (!establishHttpConnectTunnel(ssl, targetUrl.host(), port, proxy, timeoutMs, tunnelErr))
                    {
                        ssl.disconnectFromHost();
                        resp.setError(
                            cancelToken.isCanceled() ? HttpErrorCode::Canceled : HttpErrorCode::ProxyError,
                            tunnelErr
                        );
                        resp.elapsed = elapsedBase + timer.elapsed();
                        return resp;
                    }
                    if (!ssl.startClientEncryption(timeoutMs))
                    {
                        const TcpSocket::SocketError sockErr = ssl.error();
                        const String errMsg = ssl.errorString();
                        ssl.disconnectFromHost();
                        if (cancelToken.isCanceled())
                            resp.setError(HttpErrorCode::Canceled, "HTTP request canceled");
                        else if (sockErr == TcpSocket::SocketTimeoutError)
                            resp.setError(HttpErrorCode::Timeout, errMsg.isEmpty() ? String("TLS handshake timed out") : errMsg);
                        else
                            resp.setError(
                                HttpErrorCode::SslError,
                                errMsg.isEmpty() ? String("TLS handshake over proxy failed") : errMsg
                            );
                        resp.elapsed = elapsedBase + timer.elapsed();
                        return resp;
                    }
                }
                else if (!ssl.connectToHostEncrypted(targetUrl.host(), static_cast<uint16>(port), timeoutMs))
                {
                    const TcpSocket::SocketError sockErr = ssl.error();
                    const String errMsg = ssl.errorString();
                    ssl.disconnectFromHost();
                    if (cancelToken.isCanceled())
                        resp.setError(HttpErrorCode::Canceled, "HTTP request canceled");
                    else if (sockErr == TcpSocket::SocketTimeoutError)
                        resp.setError(HttpErrorCode::Timeout, errMsg.isEmpty() ? String("HTTPS handshake timed out") : errMsg);
                    else
                        resp.setError(
                            HttpErrorCode::SslError,
                            errMsg.isEmpty() ? String("HTTPS connection failed") : errMsg
                        );
                    resp.elapsed = elapsedBase + timer.elapsed();
                    return resp;
                }

                if (ssl.write(wire, remainingTimeoutMs(timer, timeoutMs)) < 0 ||
                    (!inlineBodyInWire && !body.isEmpty() && ssl.write(body, remainingTimeoutMs(timer, timeoutMs)) < 0))
                {
                    ssl.disconnectFromHost();
                    resp.setError(
                        cancelToken.isCanceled() ? HttpErrorCode::Canceled : HttpErrorCode::SendFailed,
                        ssl.errorString().isEmpty() ? String("HTTPS write failed") : ssl.errorString()
                    );
                    resp.elapsed = elapsedBase + timer.elapsed();
                    return resp;
                }
                if (!uploadFilePath.isEmpty())
                {
                    String streamErr;
                    bool uploadCanceled = false;
                    if (!streamUploadFileToSocket(
                            ssl,
                            uploadFile,
                            uploadFileSize,
                            remainingTimeoutMs(timer, timeoutMs),
                            uploadProgressCallback,
                            streamErr,
                            cancelToken,
                            &uploadCanceled
                        ))
                    {
                        ssl.disconnectFromHost();
                        resp.setError(uploadCanceled ? HttpErrorCode::Canceled : HttpErrorCode::SendFailed, streamErr);
                        resp.elapsed = elapsedBase + timer.elapsed();
                        return resp;
                    }
                }
                ClientResponse out = receiveHttpResponseStream(
                    [&](int remMs) { return ssl.read(8192, remMs); },
                    [&]() noexcept { return ssl.error() == TcpSocket::SocketTimeoutError; },
                    isHead,
                    targetUrl,
                    downloadPath,
                    progressCallback,
                    allowFileStream,
                    timer,
                    elapsedBase,
                    timeoutMs,
                    cancelToken
                );
                ssl.disconnectFromHost();
                return out;
#else
                resp.setError(HttpErrorCode::UnsupportedProtocol, "HTTPS requires KITE_ENABLE_SSL (OpenSSL)");
                resp.elapsed = elapsedBase;
                return resp;
#endif
            }

            const String connectHost = useProxy ? proxy.url.host() : targetUrl.host();
            const int connectPort = useProxy ? proxy.url.port(8080) : port;

            TcpSocket sock;
            sock.setCancelToken(cancelToken);
            if (!sock.connectToHost(connectHost, static_cast<uint16>(connectPort), timeoutMs))
            {
                resp.setError(
                    cancelToken.isCanceled()
                        ? HttpErrorCode::Canceled
                        : (useProxy ? HttpErrorCode::ProxyError : HttpErrorCode::ConnectionFailed),
                    sock.errorString().isEmpty() ? String("HTTP connection failed") : sock.errorString()
                );
                resp.elapsed = elapsedBase + timer.elapsed();
                return resp;
            }
            if (sock.write(wire, remainingTimeoutMs(timer, timeoutMs)) < 0 ||
                (!inlineBodyInWire && !body.isEmpty() && sock.write(body, remainingTimeoutMs(timer, timeoutMs)) < 0))
            {
                sock.disconnectFromHost();
                resp.setError(
                    cancelToken.isCanceled() ? HttpErrorCode::Canceled : HttpErrorCode::SendFailed,
                    sock.errorString().isEmpty() ? String("HTTP write failed") : sock.errorString()
                );
                resp.elapsed = elapsedBase + timer.elapsed();
                return resp;
            }
            if (!uploadFilePath.isEmpty())
            {
                String streamErr;
                bool uploadCanceled = false;
                if (!streamUploadFileToSocket(
                        sock,
                        uploadFile,
                        uploadFileSize,
                        remainingTimeoutMs(timer, timeoutMs),
                        uploadProgressCallback,
                        streamErr,
                        cancelToken,
                        &uploadCanceled
                    ))
                {
                    sock.disconnectFromHost();
                    resp.setError(uploadCanceled ? HttpErrorCode::Canceled : HttpErrorCode::SendFailed, streamErr);
                    resp.elapsed = elapsedBase + timer.elapsed();
                    return resp;
                }
            }
            ClientResponse out = receiveHttpResponseStream(
                [&](int remMs) { return sock.read(8192, remMs); },
                [&]() noexcept { return sock.error() == TcpSocket::SocketTimeoutError; },
                isHead,
                targetUrl,
                downloadPath,
                progressCallback,
                allowFileStream,
                timer,
                elapsedBase,
                timeoutMs,
                cancelToken
            );
            sock.disconnectFromHost();
            return out;
        }

        inline ClientResponse
        executeRequest(RequestSpec spec, String* cachedDigestHeader = nullptr, uint32* digestNc = nullptr)
        {
            const int bodyModes = (spec.hasBody ? 1 : 0) + (spec.hasPayload ? 1 : 0) + (spec.hasMultipart ? 1 : 0) +
                                  (spec.hasUploadFile ? 1 : 0);
            if (bodyModes > 1)
                throw std::invalid_argument("Body, Payload, Multipart and UploadFrom cannot be used together");

            if (!spec.url.isValid() || spec.url.isEmpty())
                throw std::invalid_argument("Invalid URL");

            if (spec.url.scheme() != "http" && spec.url.scheme() != "https")
                throw std::invalid_argument("Only HTTP and HTTPS are supported");

            if (spec.hasAuth && spec.auth.username.isEmpty())
                throw std::invalid_argument("Authentication username cannot be empty");

            Url currentUrl = spec.url;
            for (const auto& param : spec.parameters)
                currentUrl.addQueryItem(param.first, param.second);

            String currentMethod = spec.method.toUpper();
            ByteArray finalBody;
            String finalContentType;
            String finalUploadFile = spec.uploadFilePath;
            if (spec.hasUploadFile)
                finalContentType = std::move(spec.uploadContentType);
            else
                buildFinalBodyAndType(std::move(spec), finalBody, finalContentType);

            Proxy effectiveProxy = spec.proxy;
            if (!spec.hasProxy)
            {
                const Proxy appProxy = HttpClient::applicationProxy();
                if (appProxy.isValid())
                    effectiveProxy = appProxy;
                else if (HttpClient::useSystemProxy())
                    effectiveProxy = HttpClient::Detail::resolveSystemProxyFor(currentUrl);
            }

            String authHeader;
            uint32 localNc = 0;
            uint32& ncRef = digestNc ? *digestNc : localNc;

            if (spec.hasBearer)
            {
                authHeader = "Bearer " + spec.bearerToken;
            }
            else if (spec.hasAuth)
            {
                if (spec.auth.type == AuthType::Basic)
                {
                    const String creds = spec.auth.username + ":" + spec.auth.password;
                    authHeader = "Basic " + ByteArray(creds.view()).toBase64();
                }
                else if (spec.auth.type == AuthType::Digest && cachedDigestHeader && !cachedDigestHeader->isEmpty())
                {
                    authHeader = buildDigestAuthHeader(
                        *cachedDigestHeader, spec.auth, currentMethod, currentUrl.pathWithQuery(), ncRef
                    );
                }
            }

            auto computeRetryDelayMs = [&](const RetryPolicy& pol, int attemptIdx, const ClientResponse& r) -> int64
            {
                if (pol.respectRetryAfter && !r.error)
                {
                    const String hdr = r.header("Retry-After").trimmed();
                    if (!hdr.isEmpty())
                    {
                        bool ok = false;
                        const int64 secs = hdr.toLongLong(&ok);
                        if (ok && secs >= 0)
                        {
                            const int64 ms = secs * 1000;
                            return (pol.maxDelayMs > 0 && ms > pol.maxDelayMs) ? pol.maxDelayMs : ms;
                        }
                    }
                }
                double d = static_cast<double>(pol.baseDelayMs < 0 ? 0 : pol.baseDelayMs);
                const double m = pol.backoffMultiplier >= 1.0 ? pol.backoffMultiplier : 1.0;
                for (int i = 0; i < attemptIdx; ++i)
                {
                    d *= m;
                    if (pol.maxDelayMs > 0 && d >= static_cast<double>(pol.maxDelayMs))
                    {
                        d = static_cast<double>(pol.maxDelayMs);
                        break;
                    }
                }
                int64 delayMs = static_cast<int64>(d);
                if (pol.maxDelayMs > 0 && delayMs > pol.maxDelayMs)
                    delayMs = pol.maxDelayMs;
                if (pol.jitter && delayMs > 1)
                {
                    const uint32 span = static_cast<uint32>(delayMs / 2) + 1u;
                    delayMs = (delayMs / 2) + static_cast<int64>(RandomGenerator::global()->bounded(span));
                }
                return delayMs < 0 ? 0 : delayMs;
            };

            auto waitRetry = [&](int64 delayMs, ClientResponse& r) -> bool
            {
                if (delayMs <= 0)
                    return !spec.cancelToken.isCanceled();
                ElapsedTimer t;
                t.start();
                while (t.elapsed() < delayMs)
                {
                    if (spec.cancelToken.isCanceled())
                    {
                        r.setError(HttpErrorCode::Canceled, "Request cancelled during retry backoff");
                        return false;
                    }
                    const int64 rem = delayMs - t.elapsed();
                    if (rem <= 0)
                        break;
                    Thread::msleep(static_cast<unsigned long>(rem > 10 ? 10 : rem));
                }
                return !spec.cancelToken.isCanceled();
            };

            int64 totalElapsed = 0;
            int redirectsLeft = spec.followRedirects ? spec.maxRedirects : 0;
            int retryAttempt = 0;
            const int maxRetries = spec.hasRetryPolicy && spec.retryPolicy.maxRetries > 0 ? spec.retryPolicy.maxRetries : 0;

            while (true)
            {
                ClientResponse resp = executeSingleWire(
                    currentMethod,
                    currentUrl,
                    spec.headers,
                    spec.cookies,
                    finalBody,
                    finalContentType,
                    finalUploadFile,
                    authHeader,
                    effectiveProxy,
                    spec.timeoutMs,
                    spec.verifySsl,
                    spec.downloadPath,
                    spec.progressCallback,
                    spec.uploadProgressCallback,
                    true,
                    totalElapsed,
                    spec.cancelToken,
                    spec.caCertificatePath
                );
                totalElapsed = resp.elapsed;
                if (resp.error)
                {
                    if (retryAttempt < maxRetries && resp.error.code != HttpErrorCode::Canceled &&
                        spec.retryPolicy.retryNetworkErrors)
                    {
                        const int64 delayMs = computeRetryDelayMs(spec.retryPolicy, retryAttempt, resp);
                        ++retryAttempt;
                        if (!waitRetry(delayMs, resp))
                            return resp;
                        continue;
                    }
                    return resp;
                }

                if (resp.statusCode == 401 && spec.hasAuth && spec.auth.type == AuthType::Digest)
                {
                    const String wwwAuth = resp.header("WWW-Authenticate").trimmed();
                    if (wwwAuth.toLower().startsWith("digest"))
                    {
                        if (cachedDigestHeader)
                            *cachedDigestHeader = wwwAuth;
                        ncRef = 0;
                        const String digestAuth = buildDigestAuthHeader(
                            wwwAuth, spec.auth, currentMethod, currentUrl.pathWithQuery(), ncRef
                        );
                        resp = executeSingleWire(
                            currentMethod,
                            currentUrl,
                            spec.headers,
                            spec.cookies,
                            finalBody,
                            finalContentType,
                            finalUploadFile,
                            digestAuth,
                            effectiveProxy,
                            spec.timeoutMs,
                            spec.verifySsl,
                            spec.downloadPath,
                            spec.progressCallback,
                            spec.uploadProgressCallback,
                            true,
                            totalElapsed,
                            spec.cancelToken,
                            spec.caCertificatePath
                        );
                        totalElapsed = resp.elapsed;
                        if (resp.error)
                            return resp;
                    }
                }

                const int code = resp.statusCode;
                if (redirectsLeft > 0 && (code == 301 || code == 302 || code == 303 || code == 307 || code == 308))
                {
                    const String location = resp.header("Location").trimmed();
                    if (location.isEmpty())
                        return resp;

                    const Url nextUrl = currentUrl.resolved(Url(location));
                    if (!nextUrl.isValid() || (nextUrl.scheme() != "http" && nextUrl.scheme() != "https"))
                    {
                        resp.setError(
                            HttpErrorCode::UnsupportedProtocol, "Redirect to unsupported or invalid URL scheme blocked"
                        );
                        return resp;
                    }
                    if (currentUrl.scheme() == "https" && nextUrl.scheme() == "http")
                    {
                        resp.setError(HttpErrorCode::UnsupportedProtocol, "Insecure HTTPS-to-HTTP redirect blocked");
                        return resp;
                    }

                    const int prevPort = currentUrl.port(currentUrl.scheme() == "https" ? 443 : 80);
                    const int nextPort = nextUrl.port(nextUrl.scheme() == "https" ? 443 : 80);
                    const bool sameOrigin =
                        ClientResponse::equalsIgnoreCase(currentUrl.scheme().view(), nextUrl.scheme().view()) &&
                        ClientResponse::equalsIgnoreCase(currentUrl.host().view(), nextUrl.host().view()) &&
                        prevPort == nextPort;

                    if (sameOrigin)
                    {
                        for (const auto& sc : resp.cookies)
                            spec.cookies.push_back(sc);
                    }
                    else
                    {
                        // Strip sensitive credentials and cookies when crossing origins (RFC 9110)
                        authHeader.clear();
                        spec.cookies.clear();
                        spec.headers.removeIf(
                            [](const auto& kv)
                            {
                                return ClientResponse::equalsIgnoreCase(kv.first, "Authorization") ||
                                       ClientResponse::equalsIgnoreCase(kv.first, "Proxy-Authorization") ||
                                       ClientResponse::equalsIgnoreCase(kv.first, "Cookie");
                            }
                        );
                    }

                    currentUrl = nextUrl;
                    if (!spec.hasProxy && !HttpClient::applicationProxy().isValid() && HttpClient::useSystemProxy())
                        effectiveProxy = HttpClient::Detail::resolveSystemProxyFor(currentUrl);

                    if (code == 303 ||
                        ((code == 301 || code == 302) && currentMethod != "GET" && currentMethod != "HEAD"))
                    {
                        currentMethod = "GET";
                        finalBody.clear();
                        finalContentType.clear();
                        finalUploadFile.clear();
                    }
                    --redirectsLeft;
                    continue;
                }

                if (retryAttempt < maxRetries && spec.retryPolicy.shouldRetryStatus(code))
                {
                    const int64 delayMs = computeRetryDelayMs(spec.retryPolicy, retryAttempt, resp);
                    ++retryAttempt;
                    if (!waitRetry(delayMs, resp))
                        return resp;
                    continue;
                }

                return resp;
            }
        }

        template <typename... Options> RequestSpec makeSpec(String method, const Url& url, Options&&... options)
        {
            RequestSpec spec;
            spec.method = std::move(method);
            spec.url = url;
            applyOptions(spec, std::forward<Options>(options)...);
            return spec;
        }
    } // namespace HttpClientDetail

    /// @brief Stateful HTTP/HTTPS client session sharing base URL, headers, cookies, and auth.
    ///
    /// @code
    /// HttpSession api(Url{"https://example.com"});
    /// api.setBearerToken("my-token");
    /// auto res = api.get("/v1/status");
    /// @endcode
    class HttpSession
    {
    public:
        HttpSession() = default;

        explicit HttpSession(Url baseUrl) : m_baseUrl(std::move(baseUrl)) {}

        void setBaseUrl(Url url)
        {
            m_baseUrl = std::move(url);
        }

        const Url& baseUrl() const noexcept
        {
            return m_baseUrl;
        }

        void setTimeout(int ms)
        {
            m_timeoutMs = ms;
        }

        void setVerifySsl(bool verify) noexcept
        {
            m_verifySsl = verify;
        }

        void setFollowRedirects(bool follow, int maxRedirects = 5) noexcept
        {
            m_followRedirects = follow;
            m_maxRedirects = maxRedirects < 0 ? 0 : maxRedirects;
        }

        void setHeader(StringView key, StringView value)
        {
            for (auto& kv : m_headers)
            {
                if (ClientResponse::equalsIgnoreCase(kv.first.view(), key))
                {
                    kv.second = String(value);
                    return;
                }
            }
            m_headers.emplace_back(String(key), String(value));
        }

        void setCookie(StringView name, StringView value)
        {
            for (auto& kv : m_cookies)
            {
                if (kv.first.view() == name)
                {
                    kv.second = String(value);
                    return;
                }
            }
            m_cookies.emplace_back(String(name), String(value));
        }

        void setAuthentication(Authentication auth)
        {
            m_auth = std::move(auth);
            m_hasAuth = true;
            m_cachedDigest.clear();
            m_digestNc = 0;
        }

        void setBearerToken(String token)
        {
            m_bearer = std::move(token);
            m_hasBearer = true;
        }

        void setUserAgent(const String& userAgent)
        {
            setHeader("User-Agent", userAgent);
        }

        void setProxy(Proxy proxy)
        {
            m_proxy = std::move(proxy);
            m_hasProxy = true;
        }

        Proxy proxy() const
        {
            return m_proxy;
        }

        void setRetryPolicy(RetryPolicy policy)
        {
            m_retryPolicy = std::move(policy);
            m_hasRetryPolicy = true;
        }

        const RetryPolicy& retryPolicy() const noexcept
        {
            return m_retryPolicy;
        }

        template <HttpRequestOption... Options> ClientResponse get(const Url& url, Options&&... options)
        {
            return send("GET", url, std::forward<Options>(options)...);
        }

        template <HttpRequestOption... Options> ClientResponse post(const Url& url, Options&&... options)
        {
            return send("POST", url, std::forward<Options>(options)...);
        }

        template <HttpRequestOption... Options> ClientResponse put(const Url& url, Options&&... options)
        {
            return send("PUT", url, std::forward<Options>(options)...);
        }

        template <HttpRequestOption... Options> ClientResponse patch(const Url& url, Options&&... options)
        {
            return send("PATCH", url, std::forward<Options>(options)...);
        }

        template <HttpRequestOption... Options> ClientResponse del(const Url& url, Options&&... options)
        {
            return send("DELETE", url, std::forward<Options>(options)...);
        }

        template <HttpRequestOption... Options>
        ClientResponse send(const String& method, const Url& url, Options&&... options)
        {
            HttpClientDetail::RequestSpec spec;
            spec.method = method;
            spec.url = m_baseUrl.isEmpty() ? url : m_baseUrl.resolved(url);
            spec.headers = m_headers;
            spec.cookies = m_cookies;
            spec.timeoutMs = m_timeoutMs;
            spec.verifySsl = m_verifySsl;
            spec.followRedirects = m_followRedirects;
            spec.maxRedirects = m_maxRedirects;
            if (m_hasAuth)
            {
                spec.auth = m_auth;
                spec.hasAuth = true;
            }
            if (m_hasBearer)
            {
                spec.bearerToken = m_bearer;
                spec.hasBearer = true;
            }
            if (m_hasProxy)
            {
                spec.proxy = m_proxy;
                spec.hasProxy = true;
            }
            if (m_hasRetryPolicy)
            {
                spec.retryPolicy = m_retryPolicy;
                spec.hasRetryPolicy = true;
            }

            HttpClientDetail::applyOptions(spec, std::forward<Options>(options)...);
            ClientResponse resp = HttpClientDetail::executeRequest(std::move(spec), &m_cachedDigest, &m_digestNc);
            for (const auto& sc : resp.cookies)
                setCookie(sc.first, sc.second);
            return resp;
        }

    private:
        Url m_baseUrl;
        List<Pair<String, String>> m_headers;
        List<Pair<String, String>> m_cookies;
        Authentication m_auth;
        String m_bearer;
        Proxy m_proxy;
        String m_cachedDigest;
        uint32 m_digestNc = 0;
        int m_timeoutMs = 30000;
        bool m_verifySsl = true;
        bool m_followRedirects = true;
        int m_maxRedirects = 5;
        RetryPolicy m_retryPolicy;
        bool m_hasAuth = false;
        bool m_hasBearer = false;
        bool m_hasProxy = false;
        bool m_hasRetryPolicy = false;
    };

    namespace HttpClientDetail
    {
        inline std::future<ClientResponse> dispatchAsync(RequestSpec spec)
        {
            auto promise = std::make_shared<std::promise<ClientResponse>>();
            std::future<ClientResponse> fut = promise->get_future();
            ThreadPool::globalInstance()->start(
                [spec = std::move(spec), promise]() mutable
                {
                    try
                    {
                        promise->set_value(executeRequest(std::move(spec)));
                    }
                    catch (...)
                    {
                        promise->set_exception(std::current_exception());
                    }
                }
            );
            return fut;
        }

        inline void dispatchAsyncCallback(RequestSpec spec, ClientResponseCallback callback)
        {
            if (!callback)
                throw std::invalid_argument("Callback cannot be empty");
            ThreadPool::globalInstance()->start([spec = std::move(spec), cb = std::move(callback)]() mutable
                                                { cb(executeRequest(std::move(spec))); });
        }
    } // namespace HttpClientDetail

    /// @brief Sends an HTTP/HTTPS GET request with declarative options (Timeout, Header, Bearer, Proxy).
    ///
    /// @code
    /// auto res = Get(Url{"http://localhost:8080/api/health"}, Timeout{2000});
    /// if (res.ok())
    ///     println("{}", res.text());
    /// @endcode
    template <HttpRequestOption... Options> ClientResponse Get(const Url& url, Options&&... options)
    {
        return HttpClientDetail::executeRequest(
            HttpClientDetail::makeSpec("GET", url, std::forward<Options>(options)...)
        );
    }

    /// @brief Sends an HTTP/HTTPS POST request with JSON, form payload, raw body, or multipart files.
    ///
    /// @code
    /// auto res = Post(Url{"http://localhost:8080/api/login"}, Payload{{"user", "admin"}});
    /// @endcode
    template <HttpRequestOption... Options> ClientResponse Post(const Url& url, Options&&... options)
    {
        return HttpClientDetail::executeRequest(
            HttpClientDetail::makeSpec("POST", url, std::forward<Options>(options)...)
        );
    }

    template <HttpRequestOption... Options> ClientResponse Put(const Url& url, Options&&... options)
    {
        return HttpClientDetail::executeRequest(
            HttpClientDetail::makeSpec("PUT", url, std::forward<Options>(options)...)
        );
    }

    template <HttpRequestOption... Options> ClientResponse Patch(const Url& url, Options&&... options)
    {
        return HttpClientDetail::executeRequest(
            HttpClientDetail::makeSpec("PATCH", url, std::forward<Options>(options)...)
        );
    }

    template <HttpRequestOption... Options> ClientResponse Delete(const Url& url, Options&&... options)
    {
        return HttpClientDetail::executeRequest(
            HttpClientDetail::makeSpec("DELETE", url, std::forward<Options>(options)...)
        );
    }

    template <HttpRequestOption... Options> ClientResponse Head(const Url& url, Options&&... options)
    {
        return HttpClientDetail::executeRequest(
            HttpClientDetail::makeSpec("HEAD", url, std::forward<Options>(options)...)
        );
    }

    template <HttpRequestOption... Opts> ClientResponse Options(const Url& url, Opts&&... options)
    {
        return HttpClientDetail::executeRequest(
            HttpClientDetail::makeSpec("OPTIONS", url, std::forward<Opts>(options)...)
        );
    }

    template <HttpRequestOption... Opts> std::future<ClientResponse> GetAsync(const Url& url, Opts&&... options)
    {
        return HttpClientDetail::dispatchAsync(
            HttpClientDetail::makeSpec("GET", url, std::forward<Opts>(options)...)
        );
    }

    template <HttpRequestOption... Opts> std::future<ClientResponse> PostAsync(const Url& url, Opts&&... options)
    {
        return HttpClientDetail::dispatchAsync(
            HttpClientDetail::makeSpec("POST", url, std::forward<Opts>(options)...)
        );
    }

    template <HttpRequestOption... Opts> std::future<ClientResponse> PutAsync(const Url& url, Opts&&... options)
    {
        return HttpClientDetail::dispatchAsync(
            HttpClientDetail::makeSpec("PUT", url, std::forward<Opts>(options)...)
        );
    }

    template <HttpRequestOption... Opts> std::future<ClientResponse> PatchAsync(const Url& url, Opts&&... options)
    {
        return HttpClientDetail::dispatchAsync(
            HttpClientDetail::makeSpec("PATCH", url, std::forward<Opts>(options)...)
        );
    }

    template <HttpRequestOption... Opts> std::future<ClientResponse> DeleteAsync(const Url& url, Opts&&... options)
    {
        return HttpClientDetail::dispatchAsync(
            HttpClientDetail::makeSpec("DELETE", url, std::forward<Opts>(options)...)
        );
    }

    template <HttpRequestOption... Opts>
    void GetAsync(const Url& url, const OnResponse& onResponse, Opts&&... options)
    {
        HttpClientDetail::dispatchAsyncCallback(
            HttpClientDetail::makeSpec("GET", url, std::forward<Opts>(options)...), onResponse.callback
        );
    }

    template <HttpRequestOption... Opts>
    void PostAsync(const Url& url, const OnResponse& onResponse, Opts&&... options)
    {
        HttpClientDetail::dispatchAsyncCallback(
            HttpClientDetail::makeSpec("POST", url, std::forward<Opts>(options)...), onResponse.callback
        );
    }

    template <HttpRequestOption... Opts>
    void PutAsync(const Url& url, const OnResponse& onResponse, Opts&&... options)
    {
        HttpClientDetail::dispatchAsyncCallback(
            HttpClientDetail::makeSpec("PUT", url, std::forward<Opts>(options)...), onResponse.callback
        );
    }

    template <HttpRequestOption... Opts>
    void PatchAsync(const Url& url, const OnResponse& onResponse, Opts&&... options)
    {
        HttpClientDetail::dispatchAsyncCallback(
            HttpClientDetail::makeSpec("PATCH", url, std::forward<Opts>(options)...), onResponse.callback
        );
    }

    template <HttpRequestOption... Opts>
    void DeleteAsync(const Url& url, const OnResponse& onResponse, Opts&&... options)
    {
        HttpClientDetail::dispatchAsyncCallback(
            HttpClientDetail::makeSpec("DELETE", url, std::forward<Opts>(options)...), onResponse.callback
        );
    }
} // namespace Kite
