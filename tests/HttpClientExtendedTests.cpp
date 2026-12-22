#include <Kite/Dir.h>
#include <Kite/HttpClient.h>
#include <Kite/HttpServer.h>

#include "TestAssert.h"
#include <cstdint>

using namespace Kite;

int runHttpClientExtendedTests()
{
    // Testy RetryPolicy (503/429, Retry-After, 400 bez retry, HttpSession, CancelToken)
    {
        HttpServer retrySrv;
        AtomicInt attempts503{0};
        AtomicInt attempts429{0};
        AtomicInt attempts400{0};

        retrySrv.route(
            {"GET"},
            {"/flaky503"},
            [&](const HttpRequest&) -> HttpResponse
            {
                const int n = attempts503.fetch_add(1) + 1;
                if (n < 3)
                    return HttpResponse(503, StringView("unavailable"));
                return HttpResponse(200, StringView("recovered"));
            }
        );

        retrySrv.route(
            {"GET"},
            {"/rate429"},
            [&](const HttpRequest&) -> HttpResponse
            {
                const int n = attempts429.fetch_add(1) + 1;
                if (n == 1)
                {
                    HttpResponse r(429, StringView("rate limited"));
                    r.setHeader("Retry-After", "0");
                    return r;
                }
                return HttpResponse(200, StringView("ok-429"));
            }
        );

        retrySrv.route(
            {"GET"},
            {"/bad400"},
            [&](const HttpRequest&) -> HttpResponse
            {
                attempts400.fetch_add(1);
                return HttpResponse(400, StringView("bad request"));
            }
        );

        assert(retrySrv.listen(HostAddress::LocalHost, 0));
        const String retryBase = "http://127.0.0.1:" + String::number(retrySrv.serverPort());

        // 1) 503 -> retry until success (3rd attempt)
        ClientResponse r1 = Get(Url(retryBase + "/flaky503"), RetryPolicy::exponential(3, 10, 50, 2.0, false));
        assert(r1.ok());
        assert(r1.text == "recovered");
        assert(attempts503.load() == 3);

        // 2) 429 z Retry-After -> sukces
        ClientResponse r2 = Get(Url(retryBase + "/rate429"), RetryPolicy(2, 10, 100));
        assert(r2.ok());
        assert(r2.text == "ok-429");
        assert(attempts429.load() == 2);

        // 3) 400 nie jest ponawiane
        ClientResponse r3 = Get(Url(retryBase + "/bad400"), RetryPolicy(3, 10, 50));
        assert(r3.statusCode == 400);
        assert(attempts400.load() == 1);

        // 4) HttpSession::setRetryPolicy
        attempts503.store(0);
        HttpSession retrySess{Url(retryBase)};
        retrySess.setRetryPolicy(RetryPolicy(3, 10, 50));
        ClientResponse r4 = retrySess.get("/flaky503");
        assert(r4.ok());
        assert(r4.text == "recovered");
        assert(attempts503.load() == 3);

        // 5) Anulowanie podczas backoffu przez CancelToken
        attempts503.store(0);
        CancelToken tok;
        tok.cancel();
        ClientResponse r5 = Get(Url(retryBase + "/flaky503"), RetryPolicy(3, 500, 1000), tok);
        assert(r5.error.code == HttpErrorCode::Canceled);

        retrySrv.stop();
    }

    // 11. Comprehensive redirect tests (301, 307, redirect chains, MaxRedirects, FollowRedirects disabled),
    //     Bearer auth, gzip/deflate compression, 4xx/5xx status codes, connection/timeout errors, and HTTP sessions
    {
        HttpServer advSrv;

        advSrv.get(
            "/r301",
            [](const HttpRequest&)
            {
                HttpResponse res(301, "Moved");
                res.setHeader("Location", "/target");
                return res;
            }
        );
        advSrv.post(
            "/r307-post",
            [](const HttpRequest&)
            {
                HttpResponse res(307, "Temporary Redirect");
                res.setHeader("Location", "/echo-method-body");
                return res;
            }
        );
        advSrv.post(
            "/r302-post",
            [](const HttpRequest&)
            {
                HttpResponse res(302, "Found");
                res.setHeader("Location", "/echo-method-body");
                return res;
            }
        );
        advSrv.route(
            {"GET", "POST"},
            {"/echo-method-body"},
            [](const HttpRequest& req)
            { return HttpResponse(200, req.method() + ":" + req.body().toString()); }
        );
        advSrv.get("/target", [](const HttpRequest&) { return HttpResponse(200, "arrived-301"); });

        advSrv.get(
            "/hop1",
            [](const HttpRequest&)
            {
                HttpResponse res(302, "");
                res.setHeader("Location", "/hop2");
                return res;
            }
        );
        advSrv.get(
            "/hop2",
            [](const HttpRequest&)
            {
                HttpResponse res(302, "");
                res.setHeader("Location", "/hop3");
                return res;
            }
        );
        advSrv.get("/hop3", [](const HttpRequest&) { return HttpResponse(200, "hop3-ok"); });

        advSrv.get(
            "/bearer",
            [](const HttpRequest& req)
            {
                if (req.header("Authorization") == "Bearer secret-jwt-token")
                    return HttpResponse(200, "bearer-ok");
                return HttpResponse(401, "missing-bearer");
            }
        );

        advSrv.get(
            "/gzip",
            [](const HttpRequest&)
            {
                const ByteArray raw("Compressed GZIP response body repeated 1234567890!");
                HttpResponse res(200, raw.compressed(Kite::CompressionFormat::Gzip), "text/plain");
                res.setHeader("Content-Encoding", "gzip");
                return res;
            }
        );
        advSrv.get(
            "/deflate",
            [](const HttpRequest&)
            {
                const ByteArray raw("Compressed DEFLATE response body 9876543210!");
                HttpResponse res(200, raw.compressed(Kite::CompressionFormat::Zlib), "text/plain");
                res.setHeader("Content-Encoding", "deflate");
                return res;
            }
        );
        advSrv.get(
            "/bad-gzip",
            [](const HttpRequest&)
            {
                HttpResponse res(200, ByteArray("not-valid-gzip-stream"), "text/plain");
                res.setHeader("Content-Encoding", "gzip");
                return res;
            }
        );

        advSrv.get("/not-found", [](const HttpRequest&) { return HttpResponse(404, "missing-resource"); });
        advSrv.get("/server-err", [](const HttpRequest&) { return HttpResponse(500, "internal-failure"); });
        advSrv.get(
            "/slow-body",
            [](const HttpRequest&)
            {
                Thread::msleep(450);
                return HttpResponse(200, "too-late");
            }
        );

        assert(advSrv.listen(HostAddress::LocalHost, 0));
        const String advBase = "http://127.0.0.1:" + String::number(advSrv.serverPort());

        // 301 GET redirect and disabling FollowRedirects{false}
        auto r301 = Get(advBase + "/r301");
        assert(r301.ok() && r301.text == "arrived-301");
        auto rNoFollow = Get(advBase + "/r301", FollowRedirects{false});
        assert(!rNoFollow.ok() && rNoFollow.statusCode == 301 && rNoFollow.header("Location") == "/target");

        // 307 preserves POST method and request body, whereas 302 converts POST to GET
        auto r307 = Post(advBase + "/r307-post", Body("payload-307"));
        assert(r307.ok() && r307.text == "POST:payload-307");
        auto r302 = Post(advBase + "/r302-post", Body("payload-302"));
        assert(r302.ok() && r302.text == "GET:");

        // MaxRedirects limit (2 hops: hop1 -> hop2 -> hop3)
        auto rMax1 = Get(advBase + "/hop1", MaxRedirects{1});
        assert(!rMax1.ok() && rMax1.statusCode == 302 && rMax1.header("Location") == "/hop3");
        auto rMax2 = Get(advBase + "/hop1", MaxRedirects{2});
        assert(rMax2.ok() && rMax2.text == "hop3-ok");

        // Bearer token (per-request and in HttpSession)
        auto rBearer = Get(advBase + "/bearer", Bearer{"secret-jwt-token"});
        assert(rBearer.ok() && rBearer.text == "bearer-ok");

        // gzip and deflate response decompression + corrupted gzip stream handling
        auto rGzip = Get(advBase + "/gzip");
        assert(rGzip.ok() && rGzip.text == "Compressed GZIP response body repeated 1234567890!");
        auto rDeflate = Get(advBase + "/deflate");
        assert(rDeflate.ok() && rDeflate.text == "Compressed DEFLATE response body 9876543210!");
        auto rBadGzip = Get(advBase + "/bad-gzip");
        assert(!rBadGzip.ok() && rBadGzip.error.code == HttpErrorCode::ReceiveFailed);

        // Kody statusu 4xx i 5xx (isClientError / isServerError / isHttpError / ok)
        auto r404 = Get(advBase + "/not-found");
        assert(!r404.ok() && static_cast<bool>(r404) && r404.statusCode == 404);
        assert(r404.isClientError() && !r404.isServerError() && r404.isHttpError());
        auto r500 = Get(advBase + "/server-err");
        assert(!r500.ok() && r500.statusCode == 500);
        assert(r500.isServerError() && !r500.isClientError() && r500.isHttpError());

        // HTTP request timeout
        auto rTimeout = Get(advBase + "/slow-body", Timeout{120});
        assert(!rTimeout.ok() && rTimeout.error && rTimeout.error.code == HttpErrorCode::Timeout);

        // HttpSession: setBaseUrl, setBearerToken, setHeader, setCookie, setTimeout, setFollowRedirects, Cookies{...}
        HttpSession advSess;
        advSess.setBaseUrl(Url(advBase));
        assert(advSess.baseUrl() == Url(advBase));
        advSess.setBearerToken("secret-jwt-token");
        advSess.setHeader("X-Session", "s1");
        advSess.setCookie("pref", "dark");
        advSess.setTimeout(3000);
        advSess.setFollowRedirects(true, 3);
        assert(advSess.get("/bearer").text == "bearer-ok");
        assert(advSess.get("/hop1", Cookies{{"extra", "1"}}).text == "hop3-ok");

        // File error when UploadFrom uses a nonexistent path and DownloadTo targets a nonexistent directory
        auto rMissingUpload = Post(advBase + "/echo-method-body", UploadFrom{"/nonexistent_kite_upload_xyz.bin"});
        assert(!rMissingUpload.ok() && rMissingUpload.error.code == HttpErrorCode::FileError);
        auto rBadDownload = Get(advBase + "/not-found", DownloadTo{"/nonexistent_kite_dir_xyz/out.bin"});
        assert(!rBadDownload.ok() && rBadDownload.error.code == HttpErrorCode::FileError);

        advSrv.stop();
    }

    // 12. Connection error (closed port) and invalid URL / protocol validation
    {
        TcpServer unusedPortSrv;
        assert(unusedPortSrv.listen(HostAddress::LocalHost, 0));
        const uint16_t closedPort = unusedPortSrv.serverPort();
        unusedPortSrv.close();

        auto rConnRefused =
            Get("http://127.0.0.1:" + String::number(closedPort) + "/unreachable", Proxy{}, Timeout{500});
        assert(!rConnRefused.ok() && rConnRefused.error);
        assert(
            rConnRefused.error.code == HttpErrorCode::ConnectionFailed ||
            rConnRefused.error.code == HttpErrorCode::Timeout
        );
        assert(!rConnRefused.error.codeName().isEmpty());
        assert(!rConnRefused.error.toString().isEmpty());

        auto rBadProxy = Get(
            "http://example.invalid", Proxy("http://127.0.0.1:" + String::number(closedPort)), Timeout{500}
        );
        assert(!rBadProxy.ok() && rBadProxy.error);
        assert(
            rBadProxy.error.code == HttpErrorCode::ProxyError || rBadProxy.error.code == HttpErrorCode::Timeout
        );

        bool threwInvalidProto = false;
        try
        {
            (void)Get("ftp://127.0.0.1/file.txt");
        }
        catch (const std::invalid_argument&)
        {
            threwInvalidProto = true;
        }
        assert(threwInvalidProto);

        bool threwNegativeTimeout = false;
        try
        {
            (void)Get("http://127.0.0", Timeout{-1});
        }
        catch (const std::invalid_argument&)
        {
            threwNegativeTimeout = true;
        }
        assert(threwNegativeTimeout);
    }

    // 13. Transfer-Encoding: chunked, raw HTTP protocol errors, UserAgent, URL credentials, and NO_PROXY
    {
        TcpServer rawHttpSrv;
        assert(rawHttpSrv.listen(HostAddress::LocalHost, 0));
        const uint16_t rawHttpPort = rawHttpSrv.serverPort();

        auto rawHttpThread = Thread::create(
            [&](Thread&)
            {
                for (int reqIdx = 0; reqIdx < 6; ++reqIdx)
                {
                    if (!rawHttpSrv.waitForNewConnection(2000))
                        return;
                    auto cli = rawHttpSrv.nextPendingConnection();
                    if (!cli)
                        return;

                    ByteArray reqBuf;
                    while (reqBuf.indexOf("\r\n\r\n") == ByteArray::npos)
                    {
                        const ByteArray part = cli->read(1024, 500);
                        if (part.isEmpty())
                            break;
                        reqBuf.append(part);
                    }
                    const String reqText = reqBuf.toString();

                    if (reqText.startsWith("GET /chunked "))
                    {
                        const String resp =
                            "HTTP/1.1 200 OK\r\n"
                            "Transfer-Encoding: chunked\r\n"
                            "Content-Type: text/plain\r\n"
                            "\r\n"
                            "5;ext=1\r\nHello\r\n"
                            "6\r\n World\r\n"
                            "0\r\n\r\n";
                        cli->write(resp.view(), 1000);
                    }
                    else if (reqText.startsWith("GET /bad-chunked "))
                    {
                        const String resp =
                            "HTTP/1.1 200 OK\r\n"
                            "Transfer-Encoding: chunked\r\n"
                            "\r\n"
                            "5\r\nHel";
                        cli->write(resp.view(), 1000);
                    }
                    else if (reqText.startsWith("GET /empty "))
                    {
                        // immediate connection close
                    }
                    else if (reqText.startsWith("GET /bad-status-line "))
                    {
                        cli->write(StringView("GARBAGE_LINE\r\n\r\n"), 1000);
                    }
                    else if (reqText.startsWith("GET /bad-status-code "))
                    {
                        cli->write(StringView("HTTP/1.1 XYZ Bad\r\n\r\n"), 1000);
                    }
                    else if (reqText.startsWith("GET /huge-headers "))
                    {
                        ByteArray huge("HTTP/1.1 200 OK\r\nX-Pad: ");
                        huge.append(ByteArray(70000, 'A'));
                        cli->write(huge, 1000);
                    }
                    Thread::msleep(15);
                    cli->disconnectFromHost();
                }
            }
        );
        rawHttpThread->start();

        const String rawBase = "http://127.0.0.1:" + String::number(rawHttpPort);

        // 1. Poprawne chunked encoding z ProgressCallback oraz nadpisaniem UserAgent
        int64 progressCalls = 0;
        auto rChunked = Get(
            rawBase + "/chunked",
            UserAgent{"KiteCustomAgent/2.0"},
            OnProgress{[&](int64 received, int64) {
                if (received > 0)
                    ++progressCalls;
            }}
        );
        assert(rChunked.ok() && rChunked.text == "Hello World");
        assert(progressCalls > 0);

        // 2. Incomplete chunked stream -> ReceiveFailed
        auto rBadChunked = Get(rawBase + "/bad-chunked");
        assert(!rBadChunked.ok() && rBadChunked.error.code == HttpErrorCode::ReceiveFailed);

        // 3. Empty response -> EmptyResponse
        auto rEmpty = Get(rawBase + "/empty");
        assert(!rEmpty.ok() && rEmpty.error.code == HttpErrorCode::EmptyResponse);

        // 4. Malformed status line -> ReceiveFailed
        auto rBadLine = Get(rawBase + "/bad-status-line");
        assert(!rBadLine.ok() && rBadLine.error.code == HttpErrorCode::ReceiveFailed);

        // 5. Invalid status code -> ReceiveFailed
        auto rBadCode = Get(rawBase + "/bad-status-code");
        assert(!rBadCode.ok() && rBadCode.error.code == HttpErrorCode::ReceiveFailed);

        // 6. Exceeding 64 KB header limit -> ReceiveFailed
        auto rHugeHdrs = Get(rawBase + "/huge-headers");
        assert(!rHugeHdrs.ok() && rHugeHdrs.error.code == HttpErrorCode::ReceiveFailed);

        rawHttpThread->wait();
        rawHttpSrv.close();

        // 7. URL credentials (user:pass@host) and NO_PROXY from environment
        HttpServer authUrlSrv;
        authUrlSrv.get(
            "/url-auth",
            [](const HttpRequest& req)
            {
                const String auth = req.header("Authorization");
                if (auth.startsWith("Basic "))
                    return HttpResponse(200, "url-auth-ok");
                HttpResponse challenge(401, "missing");
                challenge.setHeader("WWW-Authenticate", "Basic realm=\"cute\"");
                return challenge;
            }
        );
        assert(authUrlSrv.listen(HostAddress::LocalHost, 0));
        const uint16_t authPort = authUrlSrv.serverPort();

        Url credUrl("http://127.0.0.1:8888");
        credUrl.setUserName("alice");
        credUrl.setPassword("wonderland");
        const Proxy credProxy(credUrl);
        assert(credProxy.isValid() && credProxy.username == "alice" && credProxy.password == "wonderland");

        const String prevHttpProxy = Kite::Env::get("http_proxy");
        const String prevNoProxy = Kite::Env::get("NO_PROXY");
        Kite::Env::set("http_proxy", "http://127.0.0.1:1");
        Kite::Env::set("NO_PROXY", "127.0.0.1,.local");
        Kite::HttpClient::setUseSystemProxy(true);

        auto rUrlAuth = Get(
            "http://127.0.0.1:" + String::number(authPort) + "/url-auth",
            Authentication{"alice", "wonderland", AuthType::Basic}
        );
        assert(rUrlAuth.ok() && rUrlAuth.text == "url-auth-ok");

        // Lowercase no_proxy variant with an empty list entry
        Kite::Env::unset("NO_PROXY");
        const String prevNoProxyLow = Kite::Env::get("no_proxy");
        Kite::Env::set("no_proxy", ",127.0.0.1,");
        auto rLowNoProxy = Get(
            "http://127.0.0.1:" + String::number(authPort) + "/url-auth",
            Authentication{"alice", "wonderland", AuthType::Basic}
        );
        assert(rLowNoProxy.ok() && rLowNoProxy.text == "url-auth-ok");

        Kite::HttpClient::setUseSystemProxy(false);
        Kite::Env::set("http_proxy", prevHttpProxy);
        Kite::Env::set("NO_PROXY", prevNoProxy);
        if (prevNoProxyLow.isEmpty())
            Kite::Env::unset("no_proxy");
        else
            Kite::Env::set("no_proxy", prevNoProxyLow);
        authUrlSrv.stop();

        // 8. Digest Auth bez qop + z opaque, HEAD request oraz sanitizacja nazwy pliku w Multipart
        HttpServer extraSrv;
        extraSrv.get(
            "/digest-no-qop",
            [](const HttpRequest& req)
            {
                const String auth = req.header("Authorization");
                if (auth.startsWith("Digest ") && auth.contains("opaque=\"op123\""))
                    return HttpResponse(200, "digest-opaque-ok");
                HttpResponse ch(401, "auth-required");
                ch.setHeader("WWW-Authenticate", "Digest realm=\"r1\", nonce=\"n1\", opaque=\"op123\"");
                return ch;
            }
        );
        extraSrv.route({"HEAD"}, {"/head-only"}, [](const HttpRequest&) { return HttpResponse(204, ""); });
        extraSrv.post(
            "/multipart-sanitized",
            [](const HttpRequest& req)
            {
                const String bodyStr = req.body().toString();
                const bool safeName = !bodyStr.contains("\r\nname.txt") && bodyStr.contains("name.txt");
                return HttpResponse(200, safeName ? "sanitized-ok" : "unsafe");
            }
        );
        assert(extraSrv.listen(HostAddress::LocalHost, 0));
        const String extraBase = "http://127.0.0.1:" + String::number(extraSrv.serverPort());

        auto rDigOpaque = Get(
            extraBase + "/digest-no-qop",
            Authentication{"admin", "pass", AuthType::Digest}
        );
        assert(rDigOpaque.ok() && rDigOpaque.text == "digest-opaque-ok");

        auto rHead = Head(extraBase + "/head-only");
        assert(rHead.ok() && rHead.statusCode == 204 && rHead.body.isEmpty());

        Multipart mp{MultipartPart::bytes("upload", "bad\"\r\nname.txt", ByteArray("file-bytes"), "application/octet-stream")};
        auto rMp = Post(extraBase + "/multipart-sanitized", std::move(mp));
        assert(rMp.ok() && rMp.text == "sanitized-ok");

        extraSrv.stop();
    }

    // 9. HTTP CONNECT tunnel for HTTPS over Proxy, DownloadTo + write errors, UserAgent override, and HTTPS_PROXY
    {
        HttpServer dlSrv;
        dlSrv.get("/download-file", [](const HttpRequest&) { return HttpResponse(200, "DOWNLOADED_FILE_PAYLOAD"); });
        dlSrv.get("/echo-ua", [](const HttpRequest& req) { return HttpResponse(200, req.header("User-Agent")); });
        dlSrv.get(
            "/digest-unquoted",
            [](const HttpRequest& req)
            {
                const String auth = req.header("Authorization");
                if (auth.startsWith("Digest ") && auth.contains("realm=\"r1\""))
                    return HttpResponse(200, "digest-unquoted-ok");
                HttpResponse ch(401, "auth-required");
                ch.setHeader("WWW-Authenticate", "Digest realm=r1, nonce=\"n1\", opaque=\"op\"");
                return ch;
            }
        );
        assert(dlSrv.listen(HostAddress::LocalHost, 0));
        const String dlBase = "http://127.0.0.1:" + String::number(dlSrv.serverPort());

        // a) DownloadTo successful write and error opening/writing to a directory
        const String dlTarget = Dir::tempPath() + "/kite_http_dl_target.txt";
        File::remove(dlTarget);
        auto rDlOk = Get(dlBase + "/download-file", DownloadTo{dlTarget});
        assert(rDlOk.ok() && rDlOk.downloadedBytes == 23 && rDlOk.body.isEmpty());
        assert(File::readText(dlTarget) == "DOWNLOADED_FILE_PAYLOAD");
        File::remove(dlTarget);

        auto rDlErr = Get(dlBase + "/download-file", DownloadTo{Dir::tempPath()});
        assert(!rDlErr.ok() && rDlErr.error.code == HttpErrorCode::FileError);

        // b) Overriding existing User-Agent with UserAgent{...} option
        auto rUaOverride = Get(dlBase + "/echo-ua", Header{{"User-Agent", "OldAgent"}}, UserAgent{"NewAgent"});
        assert(rUaOverride.ok() && rUaOverride.text == "NewAgent");

        // c) Digest Auth with an unquoted parameter before a comma (realm=r1,)
        auto rDigComma = Get(dlBase + "/digest-unquoted", Authentication{"admin", "pass", AuthType::Digest});
        assert(rDigComma.ok() && rDigComma.text == "digest-unquoted-ok");

        dlSrv.stop();

        // d) HTTP CONNECT Proxy simulator for HTTPS (407, invalid status, truncated response, 200 Connection Established + HTTPS_PROXY)
#ifdef KITE_ENABLE_SSL
        TcpServer proxySrv;
        assert(proxySrv.listen(HostAddress::LocalHost, 0));
        const uint16 proxyPort = proxySrv.serverPort();

        Kite::AtomicBool proxyStop{false};
        auto proxyThr = Thread::create(
            [&](Thread&)
            {
                while (!proxyStop.load())
                {
                    if (!proxySrv.waitForNewConnection(100))
                        continue;
                    auto cli = proxySrv.nextPendingConnection();
                    if (!cli)
                        continue;
                    ByteArray req;
                    while (req.indexOf("\r\n\r\n") == ByteArray::npos)
                    {
                        const ByteArray part = cli->read(1024, 1000);
                        if (part.isEmpty())
                            break;
                        req.append(part);
                    }
                    const String reqStr = req.toString();
                    if (reqStr.contains("CONNECT p1.example:443"))
                    {
                        assert(reqStr.contains("Proxy-Authorization: Basic "));
                        cli->write("HTTP/1.1 407 Proxy Authentication Required\r\n\r\n");
                    }
                    else if (reqStr.contains("CONNECT p2.example:443"))
                    {
                        cli->write("MALFORMED_LINE\r\n\r\n");
                    }
                    else if (reqStr.contains("CONNECT p3.example:443"))
                    {
                        cli->write("HTTP/1.1 200 Partial");
                    }
                    else if (reqStr.contains("CONNECT p4.example:443"))
                    {
                        cli->write("HTTP/1.1 200 Connection Established\r\n\r\n");
                    }
                    else
                    {
                        cli->write("HTTP/1.1 502 Bad Gateway\r\n\r\n");
                    }
                    cli->disconnectFromHost();
                }
            }
        );
        proxyThr->start();

        const String proxyBaseUrl = "http://127.0.0.1:" + String::number(proxyPort);
        const Proxy authProxy(proxyBaseUrl, "alice", "secret");
        auto rProxy407 = Get("https://p1.example", authProxy, Timeout{1000});
        assert(!rProxy407.ok() && rProxy407.error.message.contains("407"));

        auto rProxyBadLine = Get("https://p2.example", authProxy, Timeout{1000});
        assert(!rProxyBadLine.ok() && rProxyBadLine.error.message.contains("Invalid proxy CONNECT status line"));

        auto rProxyTrunc = Get("https://p3.example", authProxy, Timeout{1000});
        assert(!rProxyTrunc.ok() && rProxyTrunc.error.message.contains("Incomplete proxy CONNECT response"));

        auto rProxy200 = Get("https://p4.example", authProxy, Timeout{1000});
        assert(!rProxy200.ok());

        const String prevHttpsProxy = Kite::Env::get("HTTPS_PROXY");
        Kite::Env::set("HTTPS_PROXY", proxyBaseUrl);
        Kite::HttpClient::setUseSystemProxy(true);
        auto rSysHttpsProxy = Get("https://p5.example", Timeout{1000});
        assert(!rSysHttpsProxy.ok() && rSysHttpsProxy.error.message.contains("502"));
        Kite::HttpClient::setUseSystemProxy(false);
        if (prevHttpsProxy.isEmpty())
            Kite::Env::unset("HTTPS_PROXY");
        else
            Kite::Env::set("HTTPS_PROXY", prevHttpsProxy);

        proxyStop.store(true);
        proxyThr->wait();
        proxySrv.close();
#else
        const String proxyBaseUrl = "http://127.0.0.1:8080";
        const Proxy authProxy(proxyBaseUrl, "alice", "secret");
        auto rHttpsNoSsl = Get("https://p1.example", authProxy, Timeout{500});
        assert(!rHttpsNoSsl.ok() && rHttpsNoSsl.error.code == HttpErrorCode::UnsupportedProtocol);
#endif

        const String prevHttpProxy = Kite::Env::get("HTTP_PROXY");
        const String prevNoProxy = Kite::Env::get("NO_PROXY");
        Kite::Env::set("NO_PROXY", " , .bypass.local");
        Kite::Env::set("HTTP_PROXY", proxyBaseUrl);
        const Proxy httpSysProxy = Kite::HttpClient::Detail::resolveSystemProxyFor(Url("http://target.example"));
        assert(httpSysProxy.isValid());
        const Proxy bypassedProxy =
            Kite::HttpClient::Detail::resolveSystemProxyFor(Url("http://bypass.local"));
        assert(!bypassedProxy.isValid());
        if (prevHttpProxy.isEmpty())
            Kite::Env::unset("HTTP_PROXY");
        else
            Kite::Env::set("HTTP_PROXY", prevHttpProxy);
        if (prevNoProxy.isEmpty())
            Kite::Env::unset("NO_PROXY");
        else
            Kite::Env::set("NO_PROXY", prevNoProxy);
    }

    // Closing validation, chunked, HttpSession, applicationProxy, and header override branches
    {
        HttpError unknownErr;
        unknownErr.code = static_cast<HttpErrorCode>(999);
        assert(unknownErr.codeName() == "Unknown");

        const ByteArray partialChunk = Kite::HttpClientDetail::decodeChunked("5\r\nabc");
        assert(partialChunk == ByteArray("abc"));
        assert(!Kite::HttpClientDetail::isChunkedBodyComplete("3\r\nabc\r\n"));

        bool threwConflict = false;
        try
        {
            (void)Post("http://127.0.0", Body("raw"), Payload{{"a", "1"}});
        }
        catch (const std::invalid_argument&)
        {
            threwConflict = true;
        }
        assert(threwConflict);

        bool threwBadUrl = false;
        try
        {
            (void)Get("not a valid url");
        }
        catch (const std::invalid_argument&)
        {
            threwBadUrl = true;
        }
        assert(threwBadUrl);

        bool threwEmptyUser = false;
        try
        {
            (void)Get("http://127.0.0", Authentication("", "secret"));
        }
        catch (const std::invalid_argument&)
        {
            threwEmptyUser = true;
        }
        assert(threwEmptyUser);

        bool threwEmptyCb = false;
        try
        {
            GetAsync("http://127.0.0", OnResponse{nullptr});
        }
        catch (const std::invalid_argument&)
        {
            threwEmptyCb = true;
        }
        assert(threwEmptyCb);

        TcpServer wireSrv;
        assert(wireSrv.listen(HostAddress::LocalHost, 0));
        const uint16 wirePort = wireSrv.serverPort();
        String capturedReq;
        auto wireThr = Thread::create(
            [&wireSrv, &capturedReq](Thread&)
            {
                if (!wireSrv.waitForNewConnection(2000))
                    return;
                auto cli = wireSrv.nextPendingConnection();
                if (!cli)
                    return;
                ByteArray buf;
                while (buf.size() < 4096)
                {
                    const ByteArray part = cli->read(1024, 150);
                    if (part.isEmpty())
                        break;
                    buf.append(part);
                    if (buf.toString().contains("\r\n\r\n"))
                        break;
                }
                capturedReq = buf.toString();
                cli->write("HTTP/1.1 200 OK\r\nContent-Length: 2\r\nConnection: close\r\n\r\nok");
                cli->disconnectFromHost();
            }
        );
        wireThr->start();

        const String wireBase = "http://127.0.0.1:" + String::number(wirePort);
        HttpSession session(wireBase);
        session.setHeader("X-Custom", "first");
        session.setHeader("x-custom", "second");
        session.setCookie("sid", "one");
        session.setCookie("sid", "two");
        session.setAuthentication(Authentication("bob", "pw"));

        auto wireResp = session.get(
            "/echo",
            Header{
                {"Bad Name", "ignored"},
                {"Host", "custom.host"},
                {"Content-Type", "text/plain"},
                {"Connection", "close"},
                {"Authorization", "Bearer override"},
                {"Proxy-Authorization", "Basic override"},
                {"Accept-Encoding", "identity"}
            },
            Timeout{1500}
        );
        wireThr->wait();
        wireSrv.close();

        assert(wireResp.ok());
        assert(capturedReq.contains("X-Custom: second"));
        assert(!capturedReq.contains("X-Custom: first"));
        assert(capturedReq.contains("Host: custom.host"));
        assert(capturedReq.contains("Proxy-Authorization: Basic override"));
        assert(!capturedReq.contains("Bad Name:"));

        // DownloadTo into a nonexistent directory -> FileError
        TcpServer dlSrv;
        assert(dlSrv.listen(HostAddress::LocalHost, 0));
        const uint16 dlPort = dlSrv.serverPort();
        auto dlThr = Thread::create(
            [&dlSrv](Thread&)
            {
                if (!dlSrv.waitForNewConnection(2000))
                    return;
                auto cli = dlSrv.nextPendingConnection();
                if (!cli)
                    return;
                (void)cli->read(1024, 200);
                cli->write("HTTP/1.1 200 OK\r\nContent-Length: 5\r\nConnection: close\r\n\r\nhello");
                cli->disconnectFromHost();
            }
        );
        dlThr->start();

        auto dlFail = Get(
            "http://127.0.0.1:" + String::number(dlPort) + "/file",
            DownloadTo{"/nonexistent_kite_dir_xyz/out.bin"},
            Timeout{1500}
        );
        dlThr->wait();
        dlSrv.close();
        assert(!dlFail.ok());
        assert(dlFail.error.code == HttpErrorCode::FileError);

        // applicationProxy path in executeRequest
        Kite::HttpClient::setApplicationProxy(Proxy("http://127.0.0.1:1"));
        auto appProxyResp = Get("http://example.invalid", Timeout{300});
        Kite::HttpClient::setApplicationProxy(Proxy{});
        assert(!appProxyResp.ok());
    }

    return 0;
}
