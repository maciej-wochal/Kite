// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "ByteArray.h"
#include "Containers.h"
#include "DateTime.h"
#include "HttpClient.h"
#include "HttpServer.h"
#include "Json.h"
#include "String.h"
#include "Thread.h"
#include "Url.h"

#ifdef KITE_ENABLE_SSL
#include "Crypto.h"
#endif

#include <cstdint>
#include <cstring>
#include <functional>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <bcrypt.h>
#pragma comment(lib, "bcrypt.lib")
#else
#include <cstdio>
#endif

namespace Kite
{
    namespace OAuth2Detail
    {
        inline bool fillRandomBytes(uint8* out, sizetype len) noexcept
        {
            if (len == 0)
                return true;
#ifdef _WIN32
            return BCryptGenRandom(nullptr, out, static_cast<ULONG>(len), BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0;
#else
            FILE* f = std::fopen("/dev/urandom", "rb");
            if (!f)
                return false;
            const std::size_t n = std::fread(out, 1, len, f);
            std::fclose(f);
            return n == len;
#endif
        }

        inline String base64UrlEncode(ByteArrayView raw)
        {
            String b64 = raw.toBase64();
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

        inline String buildFormUrlEncoded(const List<Pair<String, String>>& fields)
        {
            String out;
            for (sizetype i = 0; i < fields.size(); ++i)
            {
                if (i > 0)
                    out.append('&');
                out.append(Url::percentEncode(fields[i].first));
                out.append('=');
                out.append(Url::percentEncode(fields[i].second));
            }
            return out;
        }
    } // namespace OAuth2Detail
    /// @brief OAuth2 provider endpoints, local callback listener, and reverse-proxy settings.
    struct OAuth2Config
    {
        String authorizationEndpoint;
        String tokenEndpoint;
        String clientId;
        String clientSecret;
        String scope;
        String listenHost = "127.0.0.1";
        uint16 listenPort = 0;
        String callbackPath = "/callback";
        /// @brief Optional public redirect URI when running behind nginx/reverse proxy (e.g. "https://example.com").
        /// If empty, defaults to "http://<listenHost>:<actualPort><callbackPath>".
        String redirectUri;
        String loginHint;
        String successHtml =
            "<!doctype html><html><body style=\"font-family:sans-serif;text-align:center;margin-top:4rem\">"
            "<h2>Autoryzacja zako&#324;czona pomy&#347;lnie</h2><p>Mo&#380;esz zamkn&#261;&#263; to okno i wr&#243;ci&#263; do aplikacji.</p>"
            "</body></html>";
        bool usePkce = true;
        bool verifySsl = true;
        int httpTimeoutMs = 15000;
    };

    /// @brief Ready-to-use OAuth2 provider presets (Gmail, Microsoft Outlook/365).
    struct OAuth2Provider
    {
        static OAuth2Config gmail(
            String clientId,
            String clientSecret = {},
            String scope = String("https://mail.google") + ".com/")
        {
            OAuth2Config cfg;
            cfg.authorizationEndpoint = String("https://accounts.google") + ".com/o/oauth2/v2/auth";
            cfg.tokenEndpoint = String("https://oauth2.googleapis") + ".com/token";
            cfg.clientId = std::move(clientId);
            cfg.clientSecret = std::move(clientSecret);
            cfg.scope = std::move(scope);
            return cfg;
        }

        static OAuth2Config outlook(
            String clientId,
            String tenant = "common",
            String clientSecret = {},
            String scope = String("https://outlook.office") + ".com/SMTP.Send offline_access")
        {
            OAuth2Config cfg;
            const String base = String("https://login.microsoftonline") + ".com/" + tenant + "/oauth2/v2.0/";
            cfg.authorizationEndpoint = base + "authorize";
            cfg.tokenEndpoint = base + "token";
            cfg.clientId = std::move(clientId);
            cfg.clientSecret = std::move(clientSecret);
            cfg.scope = std::move(scope);
            return cfg;
        }

        static OAuth2Config yahoo(
            String clientId,
            String clientSecret = {},
            String scope = "mail-w")
        {
            OAuth2Config cfg;
            cfg.authorizationEndpoint = String("https://login.yahoo") + ".com/oauth2/request_auth";
            cfg.tokenEndpoint = String("https://login.yahoo") + ".com/oauth2/get_token";
            cfg.clientId = std::move(clientId);
            cfg.clientSecret = std::move(clientSecret);
            cfg.scope = std::move(scope);
            return cfg;
        }
    };

    /// @brief Discovered OAuth2 + SMTP connection profile for a given email address.
    struct OAuth2MailProfile
    {
        String providerId;
        String smtpHost;
        uint16 smtpPort = 587;
        bool useStartTls = true;
        OAuth2Config oauth;

        bool isValid() const noexcept
        {
            return !providerId.isEmpty() && !smtpHost.isEmpty();
        }
    };

    /// @brief Automatic OAuth2 + SMTP provider discovery based on email address domain.
    struct OAuth2AutoDiscovery
    {
        static OAuth2MailProfile discoverForEmail(
            const String& email,
            String clientId = {},
            String clientSecret = {})
        {
            OAuth2MailProfile profile;
            const String trimmed = email.trimmed().toLower();
            const sizetype atPos = trimmed.lastIndexOf('@');
            if (atPos == String::npos || atPos + 1 >= trimmed.size())
                return profile;

            const String domain = trimmed.mid(atPos + 1);
            if (domain == "gmail.com" || domain == "googlemail.com")
            {
                profile.providerId = "gmail";
                profile.smtpHost = String("smtp.gmail") + ".com";
                profile.smtpPort = 587;
                profile.useStartTls = true;
                profile.oauth = OAuth2Provider::gmail(std::move(clientId), std::move(clientSecret));
                profile.oauth.loginHint = email.trimmed();
            }
            else if (domain == "outlook.com" || domain == "hotmail.com" || domain == "live.com" ||
                     domain == "msn.com" || domain == "office365.com")
            {
                profile.providerId = "outlook";
                profile.smtpHost = String("smtp.office365") + ".com";
                profile.smtpPort = 587;
                profile.useStartTls = true;
                profile.oauth = OAuth2Provider::outlook(std::move(clientId), "common", std::move(clientSecret));
                profile.oauth.loginHint = email.trimmed();
            }
            else if (domain == "yahoo.com" || domain == "ymail.com")
            {
                profile.providerId = "yahoo";
                profile.smtpHost = String("smtp.mail.yahoo") + ".com";
                profile.smtpPort = 587;
                profile.useStartTls = true;
                profile.oauth = OAuth2Provider::yahoo(std::move(clientId), std::move(clientSecret));
                profile.oauth.loginHint = email.trimmed();
            }

            return profile;
        }
    };

    /// @brief OAuth2 token bundle with expiration tracking and JSON persistence.
    struct OAuth2Token
    {
        String accessToken;
        String refreshToken;
        String tokenType = "Bearer";
        String scope;
        String clientId;
        String clientSecret;
        int64 expiresAtEpochSec = 0;

        bool isValid() const noexcept
        {
            return !accessToken.isEmpty();
        }

        bool isExpired(int64 skewSeconds = 60) const noexcept
        {
            if (accessToken.isEmpty())
                return true;
            if (expiresAtEpochSec <= 0)
                return false;
            return (DateTime::nowUtc().toSecsSinceEpoch() + skewSeconds) >= expiresAtEpochSec;
        }

        JsonObject toJson() const
        {
            JsonObject obj;
            obj.insert("access_token", accessToken);
            obj.insert("refresh_token", refreshToken);
            obj.insert("token_type", tokenType);
            obj.insert("scope", scope);
            if (!clientId.isEmpty())
                obj.insert("client_id", clientId);
            if (!clientSecret.isEmpty())
                obj.insert("client_secret", clientSecret);
            obj.insert("expires_at", expiresAtEpochSec);
            return obj;
        }

        static OAuth2Token fromJson(const JsonObject& obj)
        {
            OAuth2Token tok;
            tok.accessToken = obj.value("access_token").toString();
            tok.refreshToken = obj.value("refresh_token").toString();
            tok.tokenType = obj.value("token_type").toString("Bearer");
            tok.scope = obj.value("scope").toString();
            tok.clientId = obj.value("client_id").toString();
            tok.clientSecret = obj.value("client_secret").toString();
            tok.expiresAtEpochSec = static_cast<int64>(obj.value("expires_at").toDouble(0.0));
            return tok;
        }
    };

    struct OAuth2Result
    {
        OAuth2Token token;
        String errorString;
        int httpStatus = 0;

        bool ok() const noexcept
        {
            return errorString.isEmpty() && token.isValid();
        }
    };
    /// @brief RFC 6749 + RFC 7636 (PKCE S256) OAuth2 client with loopback/reverse-proxy callback server.
    class OAuth2Client
    {
    public:
        static OAuth2Result authorizeInteractive(
            const OAuth2Config& config,
            const std::function<void(const String& authorizationUrl)>& openUrlCallback,
            int timeoutMs = 180000)
        {
            OAuth2Result res;
            if (config.authorizationEndpoint.isEmpty() || config.tokenEndpoint.isEmpty() || config.clientId.isEmpty())
            {
                res.errorString = "OAuth2Config requires authorizationEndpoint, tokenEndpoint, and clientId";
                return res;
            }
            if (!openUrlCallback)
            {
                res.errorString = "OAuth2 openUrlCallback must not be empty";
                return res;
            }

            uint8 randBuf[48];
            if (!OAuth2Detail::fillRandomBytes(randBuf, sizeof(randBuf)))
            {
                res.errorString = "Failed to generate cryptographically secure random bytes";
                return res;
            }

            const String state = OAuth2Detail::base64UrlEncode(ByteArrayView(randBuf, 16));
            const String codeVerifier = OAuth2Detail::base64UrlEncode(ByteArrayView(randBuf + 16, 32));
#ifdef KITE_ENABLE_SSL
            const ByteArray challengeHash = Crypto::sha256(ByteArrayView(codeVerifier));
            const String codeChallenge = OAuth2Detail::base64UrlEncode(challengeHash.view());
            const String codeChallengeMethod = "S256";
#else
            const String codeChallenge = codeVerifier;
            const String codeChallengeMethod = "plain";
#endif

            HttpServer server;
            server.setThreadPoolSize(1);

            Mutex mtx;
            bool done = false;
            String authCode;
            String authError;

            const String cbPath = config.callbackPath.isEmpty() ? String("/callback") : config.callbackPath;
            server.get(cbPath, [&](const HttpRequest& req) -> HttpResponse
            {
                const String cbState = req.param("state");
                const String cbError = req.param("error");
                const String cbErrorDesc = req.param("error_description");
                const String cbCode = req.param("code");

                MutexLocker lock(mtx);
                if (!done)
                {
                    if (cbState != state)
                        authError = "OAuth2 state mismatch";
                    else if (!cbError.isEmpty())
                        authError = cbErrorDesc.isEmpty() ? cbError : (cbError + ": " + cbErrorDesc);
                    else if (cbCode.isEmpty())
                        authError = "OAuth2 callback missing authorization code";
                    else
                        authCode = cbCode;
                    done = true;
                }

                if (!authError.isEmpty())
                    return HttpResponse::badRequest(authError);
                return HttpResponse::html(config.successHtml);
            });

            HostAddress bindAddr = HostAddress::LocalHost;
            if (!config.listenHost.isEmpty() && config.listenHost != "localhost")
                bindAddr = HostAddress(config.listenHost);

            if (!server.listen(bindAddr, config.listenPort))
            {
                res.errorString = "Failed to bind local OAuth2 callback server: " + server.errorString();
                return res;
            }

            const uint16 boundPort = server.serverPort();
            String effectiveRedirect = config.redirectUri;
            if (effectiveRedirect.isEmpty())
            {
                const String hostLabel = config.listenHost.isEmpty() ? String("127.0.0.1") : config.listenHost;
                effectiveRedirect = "http://" + hostLabel + ":" + String::number(boundPort) + cbPath;
            }

            Url authUrl(config.authorizationEndpoint);
            authUrl.addQueryItem("response_type", "code");
            authUrl.addQueryItem("client_id", config.clientId);
            authUrl.addQueryItem("redirect_uri", effectiveRedirect);
            if (!config.scope.isEmpty())
                authUrl.addQueryItem("scope", config.scope);
            authUrl.addQueryItem("state", state);
            if (!config.loginHint.isEmpty())
                authUrl.addQueryItem("login_hint", config.loginHint);
            if (config.authorizationEndpoint.contains("google.com"))
            {
                authUrl.addQueryItem("access_type", "offline");
                authUrl.addQueryItem("prompt", "consent");
            }
            if (config.usePkce)
            {
                authUrl.addQueryItem("code_challenge", codeChallenge);
                authUrl.addQueryItem("code_challenge_method", codeChallengeMethod);
            }

            openUrlCallback(authUrl.toString());

            const int waitLimit = timeoutMs > 0 ? timeoutMs : 180000;
            int waited = 0;
            while (waited < waitLimit)
            {
                {
                    MutexLocker lock(mtx);
                    if (done)
                        break;
                }
                Thread::msleep(20);
                waited += 20;
            }

            Thread::msleep(30);
            server.stop();

            {
                MutexLocker lock(mtx);
                if (!done)
                {
                    res.errorString = "OAuth2 interactive authorization timed out";
                    return res;
                }
                if (!authError.isEmpty())
                {
                    res.errorString = authError;
                    return res;
                }
            }

            List<Pair<String, String>> form;
            form.emplace_back("grant_type", "authorization_code");
            form.emplace_back("code", authCode);
            form.emplace_back("redirect_uri", effectiveRedirect);
            form.emplace_back("client_id", config.clientId);
            if (!config.clientSecret.isEmpty())
                form.emplace_back("client_secret", config.clientSecret);
            if (config.usePkce)
                form.emplace_back("code_verifier", codeVerifier);

            return exchangeToken(config, form);
        }

        static OAuth2Result refresh(const OAuth2Config& config, StringView refreshToken)
        {
            OAuth2Result res;
            if (config.tokenEndpoint.isEmpty() || config.clientId.isEmpty() || refreshToken.isEmpty())
            {
                res.errorString = "OAuth2 refresh requires tokenEndpoint, clientId, and refreshToken";
                return res;
            }

            const String refreshStr = refreshToken.toString();
            List<Pair<String, String>> form;
            form.emplace_back("grant_type", "refresh_token");
            form.emplace_back("refresh_token", refreshStr);
            form.emplace_back("client_id", config.clientId);
            if (!config.clientSecret.isEmpty())
                form.emplace_back("client_secret", config.clientSecret);

            return exchangeToken(config, form, refreshStr);
        }

    private:
        static OAuth2Result exchangeToken(
            const OAuth2Config& config,
            const List<Pair<String, String>>& formFields,
            const String& fallbackRefreshToken = {})
        {
            OAuth2Result res;
            const String payload = OAuth2Detail::buildFormUrlEncoded(formFields);

            const auto httpRes = Kite::Post(
                Url{config.tokenEndpoint},
                Body(payload, "application/x-www-form-urlencoded"),
                Header{{"Accept", "application/json"}},
                VerifySsl{config.verifySsl},
                Timeout{config.httpTimeoutMs});

            res.httpStatus = httpRes.statusCode;
            if (httpRes.statusCode == 0 || httpRes.error.code != HttpErrorCode::None)
            {
                res.errorString = httpRes.errorMessage.isEmpty() ? httpRes.error.toString() : httpRes.errorMessage;
                return res;
            }

            JsonParseError parseErr;
            const JsonDocument doc = JsonDocument::fromJson(httpRes.body, &parseErr);
            if (parseErr.error || !doc.isObject())
            {
                res.errorString = "Invalid JSON response from OAuth2 token endpoint";
                return res;
            }

            const JsonObject obj = doc.object();
            if (!httpRes.ok() || obj.contains("error"))
            {
                const String err = obj.value("error").toString("oauth2_error");
                const String desc = obj.value("error_description").toString();
                res.errorString = desc.isEmpty() ? err : (err + ": " + desc);
                return res;
            }

            res.token.accessToken = obj.value("access_token").toString();
            res.token.refreshToken = obj.value("refresh_token").toString(fallbackRefreshToken);
            res.token.tokenType = obj.value("token_type").toString("Bearer");
            res.token.scope = obj.value("scope").toString(config.scope);
            res.token.clientId = config.clientId;
            res.token.clientSecret = config.clientSecret;

            const int64 expiresIn = static_cast<int64>(obj.value("expires_in").toDouble(0.0));
            if (expiresIn > 0)
                res.token.expiresAtEpochSec = DateTime::nowUtc().toSecsSinceEpoch() + expiresIn;

            if (res.token.accessToken.isEmpty())
                res.errorString = "OAuth2 token response missing access_token";

            return res;
        }
    };
} // namespace Kite
