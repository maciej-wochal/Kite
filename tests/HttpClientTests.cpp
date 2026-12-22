#include <Kite/Dir.h>
#include <Kite/HttpClient.h>
#include <Kite/HttpServer.h>

#include "TestAssert.h"
#include <cstdint>

using namespace Kite;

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
                    Thread::msleep(25);
                    srvSsl.disconnectFromHost();
                }
            );
            dropThread->start();

            auto dropRes = Get(
                "https://localhost:" + String::number(dropPort) + "/truncated-stream",
                CaCertificate{trustedCert},
                Timeout{2000},
                Kite::RetryPolicy::none()
            );
            assert(!dropRes.ok());
            assert(dropRes.error);
            assert(
                dropRes.error.code == Kite::HttpErrorCode::ReceiveFailed ||
                dropRes.error.code == Kite::HttpErrorCode::EmptyResponse
            );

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
        assert(HttpOptions(verbUrl).text == "OPTIONS");
        assert(SendRequest("OPTIONS", verbUrl).text == "OPTIONS");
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

    extern int runHttpClientExtendedTests();
    return runHttpClientExtendedTests();
}

