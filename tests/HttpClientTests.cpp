#include <Kite/Kite.h>

#include "TestAssert.h"
#include <cstdint>

#ifdef KITE_ENABLE_SSL
#include <openssl/pem.h>
#include <openssl/rsa.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

static bool generateTestTlsCert(const String& certFile, const String& keyFile, const char* commonName, const char* sanList)
{
    EVP_PKEY* pkey = ::EVP_RSA_gen(2048);
    if (!pkey)
        return false;

    X509* x509 = ::X509_new();
    ::X509_set_version(x509, 2);
    ::ASN1_INTEGER_set(::X509_get_serialNumber(x509), 1);
    ::X509_gmtime_adj(::X509_getm_notBefore(x509), 0);
    ::X509_gmtime_adj(::X509_getm_notAfter(x509), 3600);
    ::X509_set_pubkey(x509, pkey);

    X509_NAME* name = ::X509_get_subject_name(x509);
    ::X509_NAME_add_entry_by_txt(
        name, "CN", MBSTRING_ASC, reinterpret_cast<const unsigned char*>(commonName), -1, -1, 0
    );
    ::X509_set_issuer_name(x509, name);

    if (sanList && sanList[0] != '\0')
    {
        X509V3_CTX ctx;
        X509V3_set_ctx_nodb(&ctx);
        ::X509V3_set_ctx(&ctx, x509, x509, nullptr, nullptr, 0);
        X509_EXTENSION* ext = ::X509V3_EXT_conf_nid(nullptr, &ctx, NID_subject_alt_name, sanList);
        if (ext)
        {
            ::X509_add_ext(x509, ext, -1);
            ::X509_EXTENSION_free(ext);
        }
    }

    ::X509_sign(x509, pkey, ::EVP_sha256());

    BIO* keyBio = ::BIO_new(::BIO_s_mem());
    BIO* certBio = ::BIO_new(::BIO_s_mem());
    bool ok = keyBio && certBio && ::PEM_write_bio_PrivateKey(keyBio, pkey, nullptr, nullptr, 0, nullptr, nullptr) == 1 &&
              ::PEM_write_bio_X509(certBio, x509) == 1;
    if (ok)
    {
        char* kData = nullptr;
        const long kLen = ::BIO_get_mem_data(keyBio, &kData);
        char* cData = nullptr;
        const long cLen = ::BIO_get_mem_data(certBio, &cData);
        File kf(keyFile);
        File cf(certFile);
        ok = kf.open(File::WriteOnly) && kf.writeBytes(Kite::ByteArrayView(kData, static_cast<Kite::sizetype>(kLen))) &&
             cf.open(File::WriteOnly) && cf.writeBytes(Kite::ByteArrayView(cData, static_cast<Kite::sizetype>(cLen)));
    }
    if (keyBio)
        ::BIO_free(keyBio);
    if (certBio)
        ::BIO_free(certBio);
    ::X509_free(x509);
    ::EVP_PKEY_free(pkey);
    return ok;
}
#endif

int main()
{
    HttpServer server;

    server.get(
        "/hello",
        [](const HttpRequest& req)
        {
            const String who = req.param("name", "World");
            const String hdr = req.header("X-Custom");
            return HttpResponse(200, "Hello " + who + "|" + hdr);
        }
    );

    server.get("/ua", [](const HttpRequest& req) { return HttpResponse(200, req.userAgent()); });

    server.post(
        "/echo",
        [](const HttpRequest& req)
        { return HttpResponse(200, req.header("Content-Type") + "|" + req.body().toString()); }
    );

    server.get(
        "/redirect",
        [](const HttpRequest&)
        {
            HttpResponse res(302, "Redirecting");
            res.setHeader("Location", "/hello?name=Redirected");
            return res;
        }
    );

    server.get(
        "/login",
        [](const HttpRequest&)
        {
            HttpResponse res(200, "logged-in");
            res.setCookie("sid", "abc987");
            return res;
        }
    );

    server.get("/me", [](const HttpRequest& req) { return HttpResponse(200, "sid=" + req.cookie("sid")); });

    server.get(
        "/basic",
        [](const HttpRequest& req)
        {
            if (req.header("Authorization") == "Basic YWRtaW46MTIzNA==")
                return HttpResponse(200, "basic-ok");
            return HttpResponse(401, "Unauthorized");
        }
    );

    server.get(
        "/digest",
        [](const HttpRequest& req)
        {
            const String auth = req.header("Authorization");
            if (auth.startsWith("Digest ") && auth.contains("username=\"admin\"") && auth.contains("response="))
                return HttpResponse(200, "digest-ok");
            HttpResponse res(401, "Unauthorized");
            res.setHeader(
                "WWW-Authenticate",
                "Digest realm=\"KiteRealm\", nonce=\"dcd98b7102dd2f0e8b11d0f600bfb0c093\", qop=\"auth\""
            );
            return res;
        }
    );

    assert(server.listen(HostAddress::LocalHost, 0));
    const String base = String("http://") + "127.0.0.1:" + String::number(server.serverPort());

    // 1. GET + Parameters + Header + UserAgent + Timeout + statusString() / summary()
    {
        auto r = Get(base + "/hello", Parameters{{"name", "Kite C++"}}, Header{{"X-Custom", "42"}}, Timeout{3000});
        assert(r.ok());
        assert(r.text == "Hello Kite C++|42");
        assert(r.statusString() == "200 OK");
        assert(r.summary().startsWith("200 OK ("));

        auto rUa = Get(base + "/ua", UserAgent{"KiteClient/1.0"});
        assert(rUa.ok());
        assert(rUa.text == "KiteClient/1.0");
    }

    // 2. POST Payload (x-www-form-urlencoded) i Multipart
    {
        auto rForm = Post(base + "/echo", Payload{{"user", "jan kowalski"}, {"role", "dev"}});
        assert(rForm.ok());
        assert(rForm.text.startsWith("application/x-www-form-urlencoded|"));
        assert(rForm.text.contains("user=jan+kowalski&role=dev"));

        auto rMulti = Post(
            base + "/echo",
            Multipart{
                MultipartPart::text("title", "raport"),
                MultipartPart::bytes("file", "test.txt", ByteArray("ABC"), "text/plain")}
        );
        assert(rMulti.ok());
        assert(rMulti.text.contains("multipart/form-data; boundary="));
        assert(rMulti.text.contains("filename=\"test.txt\""));
    }

    // 3. Przekierowanie 302
    {
        auto r = Get(base + "/redirect", FollowRedirects{true});
        assert(r.ok());
        assert(r.text == "Hello Redirected|");
    }

    // 4. HttpSession + Cookies
    {
        HttpSession session{Url(base)};
        auto r1 = session.get("/login");
        assert(r1.ok());
        auto r2 = session.get("/me");
        assert(r2.ok());
        assert(r2.text == "sid=abc987");
    }

    // 5. Basic & Digest Auth
    {
        auto rBasic = Get(base + "/basic", Authentication{"admin", "1234", AuthType::Basic});
        assert(rBasic.ok());
        assert(rBasic.text == "basic-ok");

        auto rDigest = Get(base + "/digest", Authentication{"admin", "1234", AuthType::Digest});
        assert(rDigest.ok());
        assert(rDigest.text == "digest-ok");
    }

    // 6. GetAsync (std::future + OnResponse)
    {
        auto fut = GetAsync(base + "/hello", Parameters{{"name", "Future"}});
        auto rFut = fut.get();
        assert(rFut.ok());
        assert(rFut.text == "Hello Future|");

        AtomicBool done{false};
        GetAsync(
            base + "/hello",
            OnResponse{[&](const ClientResponse& rCb)
                       {
                           assert(rCb.ok());
                           assert(rCb.text == "Hello Callback|");
                           done.store(true);
                       }},
            Parameters{{"name", "Callback"}}
        );
        ThreadPool::globalInstance()->waitForDone(3000);
        assert(done.load());
    }

    // 7. Pobieranie strumieniowe na dysk (DownloadTo + OnProgress)
    {
        const String tmpPath = Dir::tempPath() + "/kite_http_download_test.bin";
        File(tmpPath).remove();

        int64_t lastRx = 0;
        int64_t lastTotal = -1;
        auto rDown = Get(
            base + "/hello",
            Parameters{{"name", "StreamFile"}},
            DownloadTo{tmpPath},
            OnProgress{[&](int64_t rx, int64_t total)
                       {
                           lastRx = rx;
                           lastTotal = total;
                       }}
        );
        assert(rDown.ok());
        assert(rDown.downloadedBytes == 17);
        assert(rDown.body.isEmpty());
        assert(lastRx == 17);
        assert(lastTotal == 17);

        File checkFile(tmpPath);
        assert(checkFile.open(File::ReadOnly));
        assert(checkFile.readAll() == "Hello StreamFile|");
        checkFile.close();
        checkFile.remove();
    }

    // 8. Streaming upload from file (UploadFrom + OnUploadProgress)
    {
        const String uploadSrcPath = Dir::tempPath() + "/kite_http_upload_src.txt";
        {
            File f(uploadSrcPath);
            assert(f.open(File::WriteOnly));
            f.write("StreamingUploadPayload12345");
            f.close();
        }

        int64_t lastTx = 0;
        int64_t totalTx = -1;
        auto rUp = Kite::Post(
            base + "/echo",
            Kite::UploadFrom{uploadSrcPath, "text/plain"},
            Kite::OnUploadProgress{[&](int64_t sent, int64_t total)
                                   {
                                       lastTx = sent;
                                       totalTx = total;
                                   }}
        );
        File(uploadSrcPath).remove();
        assert(rUp.ok());
        assert(rUp.text == "text/plain|StreamingUploadPayload12345");
        assert(lastTx == 27);
        assert(totalTx == 27);
    }

    // 9. Proxy support (per-request and global)
    {
        TcpServer proxyMock;
        assert(proxyMock.listen(HostAddress::LocalHost, 0));
        const uint16_t proxyPort = proxyMock.serverPort();

        String capturedProxyRequest;
        auto proxyWorker = Thread::create(
            [&](Thread&)
            {
                if (proxyMock.waitForNewConnection(3000))
                {
                    if (auto client = proxyMock.nextPendingConnection())
                    {
                        const ByteArray req = client->read(4096, 2000);
                        capturedProxyRequest = req.toString();
                        const String reply = "HTTP/1.1 200 OK\r\n"
                                             "Content-Type: text/plain\r\n"
                                             "Content-Length: 8\r\n"
                                             "Connection: close\r\n\r\n"
                                             "viaProxy";
                        client->write(reply.view(), 2000);
                        client->disconnectFromHost();
                    }
                }
            }
        );
        proxyWorker->start();

        const String proxyUrl = "http://127.0.0.1:" + String::number(proxyPort);
        auto rProxied = Kite::Get(Url{"http://example.test"}, Kite::Proxy{proxyUrl, "puser", "ppass"});
        proxyWorker->wait();
        proxyMock.close();

        assert(rProxied.ok());
        assert(rProxied.text == "viaProxy");
        assert(capturedProxyRequest.startsWith("GET http://"));
        assert(capturedProxyRequest.contains("example.test"));
        assert(capturedProxyRequest.contains("Proxy-Authorization: Basic cHVzZXI6cHBhc3M="));

        // Verify global setApplicationProxy and HttpSession::setProxy
        Kite::HttpClient::setApplicationProxy(Kite::Proxy{proxyUrl});
        assert(Kite::HttpClient::applicationProxy().isValid());
        Kite::HttpClient::setApplicationProxy(Kite::Proxy{});
        assert(!Kite::HttpClient::applicationProxy().isValid());

        HttpSession proxiedSession;
        proxiedSession.setProxy(Kite::Proxy{proxyUrl, "suser", "spass"});
        assert(proxiedSession.proxy().isValid());
    }

    // HttpClient security tests: preventing Authorization/Cookie leaks on cross-origin redirects,
    // blocking unsupported Location schemes (e.g., file://), and header sanitization against CRLF injection
    {
        HttpServer thirdPartyServer;
        String leakedAuth;
        String leakedCookie;
        thirdPartyServer.get(
            "/target",
            [&](const HttpRequest& req)
            {
                leakedAuth = req.header("Authorization");
                leakedCookie = req.header("Cookie");
                return HttpResponse(200, "third-party-ok");
            }
        );
        assert(thirdPartyServer.listen(HostAddress::LocalHost, 0));
        const uint16_t thirdPort = thirdPartyServer.serverPort();

        server.get(
            "/cross-redirect",
            [thirdPort](const HttpRequest&)
            { return HttpResponse::redirect("http://127.0.0.1:" + String::number(thirdPort) + "/target"); }
        );
        server.get(
            "/evil-scheme-redirect", [](const HttpRequest&) { return HttpResponse::redirect("file:///etc/passwd"); }
        );

        auto rCross = Get(
            base + "/cross-redirect",
            Bearer{"super-secret-token"},
            Cookies{{"session", "secret_cookie"}},
            Header{{"X-Inject", "val\r\nEvil: 1"}}
        );
        assert(rCross.ok());
        assert(rCross.text == "third-party-ok");
        assert(leakedAuth.isEmpty());
        assert(leakedCookie.isEmpty());

        auto rEvilScheme = Get(base + "/evil-scheme-redirect");
        assert(rEvilScheme.error);
        assert(rEvilScheme.error.code == Kite::HttpErrorCode::UnsupportedProtocol);
        assert(rEvilScheme.error.toString().startsWith("UnsupportedProtocol:"));
        assert(rEvilScheme.summary().startsWith("UnsupportedProtocol:"));

        // Protection against corrupted or oversized compressed HTTP responses (Content-Encoding: gzip)
        server.get(
            "/bad-gzip",
            [](const HttpRequest&)
            {
                HttpResponse bad(200, ByteArray("not-a-valid-gzip-stream"), "text/plain");
                bad.setHeader("Content-Encoding", "gzip");
                return bad;
            }
        );
        auto rBadGzip = Get(base + "/bad-gzip");
        assert(rBadGzip.error);
        assert(rBadGzip.error.code == Kite::HttpErrorCode::ReceiveFailed);
        assert(rBadGzip.error.toString().startsWith("ReceiveFailed:"));

        thirdPartyServer.stop();
    }

    // 5. Large Body (move), Multipart (1 MB), DownloadTo, and in-flight CancelToken
    {
        server.post(
            "/large-echo",
            [](const HttpRequest& req) { return HttpResponse(200, ByteArray(req.body()), "application/octet-stream"); }
        );
        AtomicBool slowEntered{false};
        server.get(
            "/slow-cancel",
            [&](const HttpRequest&)
            {
                slowEntered.store(true);
                for (int i = 0; i < 100; ++i)
                    Thread::msleep(10);
                return HttpResponse(200, "too-late");
            }
        );

        ByteArray bigBody(1536 * 1024, '\xAB');
        auto rBig = Post(base + "/large-echo", Body(std::move(bigBody), "application/octet-stream"));
        assert(rBig.ok());
        assert(rBig.body.size() == 1536 * 1024);

        ByteArray bigAttachment(1024 * 1024, '\x5C');
        auto rBigMulti = Post(
            base + "/echo",
            Multipart{
                MultipartPart::text("meta", "batch-1"),
                MultipartPart::bytes("blob", "data.bin", std::move(bigAttachment), "application/octet-stream")}
        );
        assert(rBigMulti.ok());
        assert(rBigMulti.body.size() > 1024 * 1024);

        const String tmpDownload = Dir::tempPath() + "/kite_http_audit_dl.bin";
        File::remove(tmpDownload);
        AtomicInt progressCalls{0};
        auto rDl = Post(
            base + "/large-echo",
            Body(ByteArray(512 * 1024, '\x33'), "application/octet-stream"),
            DownloadTo{tmpDownload},
            OnProgress{[&](Kite::int64, Kite::int64) { progressCalls.fetch_add(1); }}
        );
        assert(rDl.ok());
        assert(rDl.downloadedBytes == 512 * 1024);
        assert(progressCalls.load() >= 1);
        assert(FileInfo(tmpDownload).size() == 512 * 1024);
        File::remove(tmpDownload);

        Kite::CancelToken token;
        auto fut = GetAsync(base + "/slow-cancel", token, Timeout{5000});
        for (int i = 0; i < 200 && !slowEntered.load(); ++i)
            Thread::msleep(5);
        token.cancel();
        assert(token.isCanceled());
        ClientResponse canceledResp = fut.get();
        assert(canceledResp.error);
        assert(canceledResp.error.code == Kite::HttpErrorCode::Canceled);
    }

    server.stop();

#ifdef KITE_ENABLE_SSL
    // 6. Comprehensive HTTPS tests (local TLS server + custom certificates)
    {
        const String tmpDir = Dir::tempPath();
        const String trustedCert = tmpDir + "/kite_https_trusted_cert.pem";
        const String trustedKey = tmpDir + "/kite_https_trusted_key.pem";
        const String untrustedCert = tmpDir + "/kite_https_untrusted_cert.pem";
        const String untrustedKey = tmpDir + "/kite_https_untrusted_key.pem";
        const String wrongHostCert = tmpDir + "/kite_https_wronghost_cert.pem";
        const String wrongHostKey = tmpDir + "/kite_https_wronghost_key.pem";

        assert(generateTestTlsCert(trustedCert, trustedKey, "localhost", "DNS:localhost,IP:127.0.0.1"));
        assert(generateTestTlsCert(untrustedCert, untrustedKey, "localhost", "DNS:localhost,IP:127.0.0.1"));
        assert(generateTestTlsCert(wrongHostCert, wrongHostKey, "other.invalid", "DNS:other.invalid"));

        // 6a. Valid certificate verification + large responses and DownloadTo
        {
            HttpServer httpsSrv;
            httpsSrv.setSslCertificate(trustedCert, trustedKey);
            httpsSrv.get("/secure-hello", [](const HttpRequest&) { return HttpResponse(200, "tls-verified-ok"); });
            httpsSrv.get(
                "/secure-large",
                [](const HttpRequest&)
                {
                    ByteArray payload(1536 * 1024, '\x5A');
                    return HttpResponse(200, std::move(payload), "application/octet-stream");
                }
            );
            assert(httpsSrv.listen(HostAddress::LocalHost, 0));
            const Kite::uint16 httpsPort = httpsSrv.serverPort();
            const String httpsBase = "https://localhost:" + String::number(httpsPort);

            auto okDns = Get(httpsBase + "/secure-hello", CaCertificate{trustedCert});
            assert(okDns.ok());
            assert(okDns.statusCode == 200);
            assert(okDns.text == "tls-verified-ok");

            auto okIp = Get("https://127.0.0.1:" + String::number(httpsPort) + "/secure-hello", CaCertificate{trustedCert});
            assert(okIp.ok());
            assert(okIp.text == "tls-verified-ok");

            const String tmpHttpsDl = tmpDir + "/kite_https_large_dl.bin";
            File::remove(tmpHttpsDl);
            AtomicInt dlProgress{0};
            auto rLarge = Get(
                httpsBase + "/secure-large",
                CaCertificate{trustedCert},
                DownloadTo{tmpHttpsDl},
                OnProgress{[&](Kite::int64, Kite::int64) { dlProgress.fetch_add(1); }}
            );
            assert(rLarge.ok());
            assert(rLarge.downloadedBytes == 1536 * 1024);
            assert(dlProgress.load() >= 1);
            assert(FileInfo(tmpHttpsDl).size() == 1536 * 1024);
            File::remove(tmpHttpsDl);

            httpsSrv.stop();
        }

        // 6b. Rejecting untrusted certificates and certificates with mismatched hostnames
        {
            HttpServer untrustedSrv;
            untrustedSrv.setSslCertificate(untrustedCert, untrustedKey);
            untrustedSrv.get("/secret", [](const HttpRequest&) { return HttpResponse(200, "should-not-trust"); });
            assert(untrustedSrv.listen(HostAddress::LocalHost, 0));
            const Kite::uint16 badPort = untrustedSrv.serverPort();

            auto rejected = Get("https://localhost:" + String::number(badPort) + "/secret", CaCertificate{trustedCert});
            assert(!rejected.ok());
            assert(rejected.error);
            assert(rejected.error.code == Kite::HttpErrorCode::SslError);

            auto bypassed = Get("https://localhost:" + String::number(badPort) + "/secret", VerifySsl{false});
            assert(bypassed.ok());
            assert(bypassed.text == "should-not-trust");
            untrustedSrv.stop();

            HttpServer wrongHostSrv;
            wrongHostSrv.setSslCertificate(wrongHostCert, wrongHostKey);
            wrongHostSrv.get("/host", [](const HttpRequest&) { return HttpResponse(200, "wrong-host"); });
            assert(wrongHostSrv.listen(HostAddress::LocalHost, 0));
            const Kite::uint16 whPort = wrongHostSrv.serverPort();

            auto rejectedHost = Get("https://localhost:" + String::number(whPort) + "/host", CaCertificate{wrongHostCert});
            assert(!rejectedHost.ok());
            assert(rejectedHost.error.code == Kite::HttpErrorCode::SslError);
            wrongHostSrv.stop();
        }

        // 6c. Timeout podczas handshake TLS
        {
            TcpServer stallTlsSrv;
            assert(stallTlsSrv.listen(HostAddress::LocalHost, 0));
            const Kite::uint16 stallPort = stallTlsSrv.serverPort();
            AtomicBool stopStall{false};

            auto stallThread = Thread::create(
                [&](Thread&)
                {
                    if (!stallTlsSrv.waitForNewConnection(2000))
                        return;
                    auto raw = stallTlsSrv.nextPendingConnection();
                    if (!raw)
                        return;
                    for (int i = 0; i < 100 && !stopStall.load(); ++i)
                        Thread::msleep(10);
                    raw->disconnectFromHost();
                }
            );
            stallThread->start();

            auto timeoutRes = Get(
                "https://127.0.0.1:" + String::number(stallPort) + "/stall-tls",
                CaCertificate{trustedCert},
                Timeout{120}
            );
            assert(!timeoutRes.ok());
            assert(timeoutRes.error);
            assert(timeoutRes.error.code == Kite::HttpErrorCode::Timeout);

            stopStall.store(true);
            stallThread->wait();
            stallTlsSrv.close();
        }

        // 6d. Canceling request during TLS handshake
        {
            TcpServer cancelTlsSrv;
            assert(cancelTlsSrv.listen(HostAddress::LocalHost, 0));
            const Kite::uint16 cancelPort = cancelTlsSrv.serverPort();
            AtomicBool tcpAccepted{false};
            AtomicBool stopCancelSrv{false};

            auto cancelThread = Thread::create(
                [&](Thread&)
                {
                    if (!cancelTlsSrv.waitForNewConnection(2000))
                        return;
                    auto raw = cancelTlsSrv.nextPendingConnection();
                    if (!raw)
                        return;
                    tcpAccepted.store(true);
                    for (int i = 0; i < 200 && !stopCancelSrv.load(); ++i)
                        Thread::msleep(10);
                    raw->disconnectFromHost();
                }
            );
            cancelThread->start();

            Kite::CancelToken cancelToken;
            ElapsedTimer cancelTimer;
            cancelTimer.start();
            auto fut = GetAsync(
                "https://127.0.0.1:" + String::number(cancelPort) + "/cancel-tls",
                cancelToken,
                CaCertificate{trustedCert},
                Timeout{5000}
            );
            for (int i = 0; i < 200 && !tcpAccepted.load(); ++i)
                Thread::msleep(5);
            assert(tcpAccepted.load());
            Thread::msleep(15);
            cancelToken.cancel();

            ClientResponse cancelRes = fut.get();
            const Kite::int64 cancelElapsed = cancelTimer.elapsed();
            assert(!cancelRes.ok());
            assert(cancelRes.error);
            assert(cancelRes.error.code == Kite::HttpErrorCode::Canceled);
            assert(cancelElapsed < 1000);

            stopCancelSrv.store(true);
            cancelThread->wait();
            cancelTlsSrv.close();
        }

        // 6e. Connection close during HTTPS transfer
        {
            TcpServer dropTlsSrv;
            assert(dropTlsSrv.listen(HostAddress::LocalHost, 0));
            const Kite::uint16 dropPort = dropTlsSrv.serverPort();

            auto dropThread = Thread::create(
                [&](Thread&)
                {
                    if (!dropTlsSrv.waitForNewConnection(2000))
                        return;
                    auto raw = dropTlsSrv.nextPendingConnection();
                    if (!raw)
                        return;
                    const Kite::Detail::SocketHandle fd = raw->releaseSocketDescriptor();
                    Kite::SslSocket srvSsl(fd);
                    srvSsl.setLocalCertificate(trustedCert);
                    srvSsl.setPrivateKey(trustedKey);
                    if (!srvSsl.startServerEncryption(2000))
                        return;
                    (void)srvSsl.read(4096, 1000);
                    srvSsl.write("HTTP/1.1 200 OK\r\nContent-Length: 524288\r\nConnection: close\r\n\r\n", 1000);
                    ByteArray partial(8192, '\x77');
                    srvSsl.write(partial, 1000);
                    srvSsl.disconnectFromHost();
                }
            );
            dropThread->start();

            auto dropRes = Get(
                "https://localhost:" + String::number(dropPort) + "/truncated-stream",
                CaCertificate{trustedCert},
                Timeout{2000}
            );
            assert(!dropRes.ok());
            assert(dropRes.error);
            assert(dropRes.error.code == Kite::HttpErrorCode::ReceiveFailed);

            dropThread->wait();
            dropTlsSrv.close();
        }

        File::remove(trustedCert);
        File::remove(trustedKey);
        File::remove(untrustedCert);
        File::remove(untrustedKey);
        File::remove(wrongHostCert);
        File::remove(wrongHostKey);
    }
#endif

    // 7. HttpError, ClientResponse helpery, proxy/no_proxy, metody HTTP, *Async oraz HttpSession
    {
        const Kite::HttpErrorCode allCodes[] = {
            Kite::HttpErrorCode::None,
            Kite::HttpErrorCode::InvalidUrl,
            Kite::HttpErrorCode::ConnectionFailed,
            Kite::HttpErrorCode::Timeout,
            Kite::HttpErrorCode::SslError,
            Kite::HttpErrorCode::ProxyError,
            Kite::HttpErrorCode::SendFailed,
            Kite::HttpErrorCode::ReceiveFailed,
            Kite::HttpErrorCode::EmptyResponse,
            Kite::HttpErrorCode::TooManyRedirects,
            Kite::HttpErrorCode::UnsupportedProtocol,
            Kite::HttpErrorCode::FileError,
            Kite::HttpErrorCode::Canceled,
        };
        for (const auto code : allCodes)
        {
            Kite::HttpError err{code, "detail"};
            assert(!err.codeName().isEmpty());
            assert(!err.toString().isEmpty());
        }
        assert((Kite::HttpError{Kite::HttpErrorCode::None, "ignored"}.toString() == "None"));
        assert((Kite::HttpError{Kite::HttpErrorCode::Timeout, ""}.toString() == "Timeout"));

        ClientResponse synth;
        assert(synth.statusString().isEmpty());
        assert(synth.summary().startsWith("No response"));
        for (int st : {200, 201, 204, 301, 302, 304, 400, 401, 403, 404, 405, 408, 429, 500, 502, 503, 504, 418})
        {
            synth.statusCode = st;
            synth.reasonPhrase.clear();
            assert(!synth.statusString().isEmpty());
        }
        synth.statusCode = 404;
        assert(synth.isHttpError() && synth.isClientError() && !synth.isServerError());
        synth.statusCode = 503;
        assert(synth.isHttpError() && !synth.isClientError() && synth.isServerError());
        synth.body = ByteArray("<root><val>42</val></root>");
        synth.text = "<root><val>42</val></root>";
        assert(!synth.bodySpan().empty());
        assert(synth.textView() == "<root><val>42</val></root>");
        assert(synth.xml().root().tagName() == "root");
        Kite::XmlParseError xmlErr;
        assert(synth.xml(xmlErr).root().tagName() == "root");
        synth.headers.emplace_back("X-Multi", "a");
        synth.headers.emplace_back("x-multi", "b");
        assert(synth.allHeaders("X-MULTI").size() == 2);
        assert(!synth.headersStdMap().empty());
        synth.setError(Kite::HttpErrorCode::ReceiveFailed, "socket timed out");
        assert(synth.error.code == Kite::HttpErrorCode::Timeout);
        assert(synth.summary().startsWith("Timeout:"));

        assert(!Kite::HttpClient::Detail::hostMatchesNoProxy("", "localhost"));
        assert(Kite::HttpClient::Detail::hostMatchesNoProxy("api.local", "*"));
        assert(Kite::HttpClient::Detail::hostMatchesNoProxy("api.localdomain", ".localdomain"));
        assert(!Kite::HttpClient::Detail::hostMatchesNoProxy("other.org", "example.com"));

        const Proxy prevAppProxy = Kite::HttpClient::applicationProxy();
        const bool prevUseSysProxy = Kite::HttpClient::useSystemProxy();
        Kite::HttpClient::setApplicationProxy(Proxy("http://127.0.0.1:8888"));
        assert(Kite::HttpClient::applicationProxy().isValid());
        Kite::HttpClient::setUseSystemProxy(false);
        assert(!Kite::HttpClient::useSystemProxy());
        Kite::HttpClient::setApplicationProxy(prevAppProxy);
        Kite::HttpClient::setUseSystemProxy(prevUseSysProxy);

        (void)Kite::HttpClient::Detail::resolveSystemProxyFor(Url("http://127.0.0"));
        (void)Kite::HttpClient::Detail::resolveSystemProxyFor(Url("https://127.0.0"));

        HttpServer verbSrv;
        verbSrv.route(
            {"GET", "POST", "PUT", "PATCH", "DELETE", "HEAD", "OPTIONS"},
            {"/verb"},
            [](const HttpRequest& req)
            {
                HttpResponse r(200, req.method());
                r.setHeader("X-Verb", req.method());
                return r;
            }
        );
        assert(verbSrv.listen(HostAddress::LocalHost, 0));
        const String verbUrl = "http://127.0.0.1:" + String::number(verbSrv.serverPort()) + "/verb";

        assert(Head(verbUrl).header("X-Verb") == "HEAD");
        assert(Options(verbUrl).text == "OPTIONS");
        assert(Patch(verbUrl, Body("p")).text == "PATCH");
        assert(Delete(verbUrl).text == "DELETE");

        assert(GetAsync(verbUrl).get().text == "GET");
        assert(PostAsync(verbUrl, Body("a")).get().text == "POST");
        assert(PutAsync(verbUrl, Body("b")).get().text == "PUT");
        assert(PatchAsync(verbUrl, Body("c")).get().text == "PATCH");
        assert(DeleteAsync(verbUrl).get().text == "DELETE");

        Mutex cbMutex;
        WaitCondition cbDone;
        String cbGet, cbPost, cbPut, cbPatch, cbDel;
        int cbCount = 0;
        auto recordCb = [&](String& slot, ClientResponse r)
        {
            MutexLocker lock(cbMutex);
            slot = r.text;
            ++cbCount;
            cbDone.wakeAll();
        };

        GetAsync(verbUrl, OnResponse{[&](ClientResponse r) { recordCb(cbGet, r); }});
        PostAsync(verbUrl, OnResponse{[&](ClientResponse r) { recordCb(cbPost, r); }}, Body("a"));
        PutAsync(verbUrl, OnResponse{[&](ClientResponse r) { recordCb(cbPut, r); }}, Body("b"));
        PatchAsync(verbUrl, OnResponse{[&](ClientResponse r) { recordCb(cbPatch, r); }}, Body("c"));
        DeleteAsync(verbUrl, OnResponse{[&](ClientResponse r) { recordCb(cbDel, r); }});

        {
            MutexLocker lock(cbMutex);
            assert(cbDone.wait(cbMutex, 5000UL, [&] { return cbCount >= 5; }));
        }
        assert(cbGet == "GET");
        assert(cbPost == "POST");
        assert(cbPut == "PUT");
        assert(cbPatch == "PATCH");
        assert(cbDel == "DELETE");

        HttpSession sess(Url("http://127.0.0.1:" + String::number(verbSrv.serverPort())));
        sess.setUserAgent("KiteTestAgent/1.0");
        sess.setProxy(Proxy{});
        assert(!sess.proxy().isValid());
        assert(sess.put(Url("/verb"), Body("x")).text == "PUT");
        assert(sess.patch(Url("/verb"), Body("y")).text == "PATCH");
        assert(sess.del(Url("/verb")).text == "DELETE");

        verbSrv.stop();
    }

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
