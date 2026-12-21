// SPDX-License-Identifier: Apache-2.0
#include <Kite/Format.h>
#include <Kite/Network.h>
#include <Kite/OAuth2.h>
#include <Kite/SmtpClient.h>

using namespace Kite;

#define CHECK(expr)                                                                                                    \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(expr))                                                                                                   \
        {                                                                                                              \
            eprintln("CHECK failed at {}:{} -> {}", __FILE__, __LINE__, #expr);                                        \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (false)

static int testPresetsAndTokenPersistence()
{
    const OAuth2Config gmailCfg = OAuth2Provider::gmail("client-123", "secret-456");
    CHECK(gmailCfg.authorizationEndpoint == (String("https://accounts.google") + ".com/o/oauth2/v2/auth"));
    CHECK(gmailCfg.tokenEndpoint == (String("https://oauth2.googleapis") + ".com/token"));
    CHECK(gmailCfg.scope == (String("https://mail.google") + ".com/"));
    CHECK(gmailCfg.usePkce);

    const OAuth2Config outlookCfg = OAuth2Provider::outlook("ms-client-789");
    CHECK(outlookCfg.authorizationEndpoint == (String("https://login.microsoftonline") + ".com/common/oauth2/v2.0/authorize"));
    CHECK(outlookCfg.scope.contains("SMTP.Send"));

    const OAuth2MailProfile gmailAuto = OAuth2AutoDiscovery::discoverForEmail("Jan.Kowalski@Gmail.com", "cid-1");
    CHECK(gmailAuto.isValid());
    CHECK(gmailAuto.providerId == "gmail");
    CHECK(gmailAuto.smtpHost == (String("smtp.gmail") + ".com"));
    CHECK(gmailAuto.smtpPort == 587);
    CHECK(gmailAuto.oauth.loginHint == "Jan.Kowalski@Gmail.com");

    const OAuth2MailProfile outlookAuto = OAuth2AutoDiscovery::discoverForEmail("anna@hotmail.com", "cid-2");
    CHECK(outlookAuto.isValid());
    CHECK(outlookAuto.providerId == "outlook");
    CHECK(outlookAuto.smtpHost == (String("smtp.office365") + ".com"));

    const OAuth2MailProfile yahooAuto = OAuth2AutoDiscovery::discoverForEmail("piotr@yahoo.com", "cid-3");
    CHECK(yahooAuto.isValid());
    CHECK(yahooAuto.providerId == "yahoo");
    CHECK(yahooAuto.smtpHost == (String("smtp.mail.yahoo") + ".com"));

    const OAuth2MailProfile unknownAuto = OAuth2AutoDiscovery::discoverForEmail("user@unknown-domain.local", "cid-4");
    CHECK(!unknownAuto.isValid());

    OAuth2Token tok;
    CHECK(!tok.isValid());
    CHECK(tok.isExpired());

    tok.accessToken = "ya29.test_access_token";
    tok.refreshToken = "1//0g_test_refresh_token";
    tok.scope = String("https://mail.google") + ".com/";
    tok.clientId = "persisted-client-id";
    tok.expiresAtEpochSec = DateTime::nowUtc().toSecsSinceEpoch() + 3600;
    CHECK(tok.isValid());
    CHECK(!tok.isExpired());

    const JsonObject json = tok.toJson();
    const OAuth2Token restored = OAuth2Token::fromJson(json);
    CHECK(restored.accessToken == tok.accessToken);
    CHECK(restored.refreshToken == tok.refreshToken);
    CHECK(restored.clientId == "persisted-client-id");
    CHECK(restored.tokenType == "Bearer");
    CHECK(restored.expiresAtEpochSec == tok.expiresAtEpochSec);

    CHECK(restored.isExpired(4000));
    OAuth2Token expiredTok = restored;
    expiredTok.expiresAtEpochSec = DateTime::nowUtc().toSecsSinceEpoch() - 10;
    CHECK(expiredTok.isExpired());

    return 0;
}

static int testInteractivePkceAndReverseProxyFlow()
{
    HttpServer providerSrv;
    providerSrv.setThreadPoolSize(2);

    String capturedChallenge;
    String capturedMethod;
    String capturedRedirectUri;
    String capturedVerifier;
    String capturedGrant;

    providerSrv.get("/authorize", [&](const HttpRequest& req) -> HttpResponse
    {
        capturedChallenge = req.param("code_challenge");
        capturedMethod = req.param("code_challenge_method");
        capturedRedirectUri = req.param("redirect_uri");
        const String state = req.param("state");

        Url cb(capturedRedirectUri);
        cb.addQueryItem("code", "auth_code_999");
        cb.addQueryItem("state", state);

        const auto cbRes = Kite::Get(Url{cb.toString()});
        JsonObject out;
        out.insert("callback_status", cbRes.statusCode);
        return HttpResponse::json(out);
    });

    providerSrv.post("/token", [&](const HttpRequest& req) -> HttpResponse
    {
        const String body = req.bodyText();
        Url helper("http://localhost/?" + body);
        capturedGrant = helper.queryItemValue("grant_type");
        if (capturedGrant == "authorization_code")
            capturedVerifier = helper.queryItemValue("code_verifier");

        JsonObject tok;
        tok.insert("access_token", capturedGrant == "refresh_token" ? "access_refreshed_2" : "access_initial_1");
        if (capturedGrant == "authorization_code")
            tok.insert("refresh_token", "refresh_persistent_xyz");
        tok.insert("token_type", "Bearer");
        tok.insert("expires_in", 3600);
        return HttpResponse::json(tok);
    });

    CHECK(providerSrv.listen(HostAddress::LocalHost, 0));
    const uint16 providerPort = providerSrv.serverPort();
    const String providerBase = "http://127.0.0.1:" + String::number(providerPort);

    // 1. Standard loopback flow (Thunderbird style, random local port)
    OAuth2Config cfg;
    cfg.authorizationEndpoint = providerBase + "/authorize";
    cfg.tokenEndpoint = providerBase + "/token";
    cfg.clientId = "kite-desktop-app";
    cfg.scope = String("https://mail.google") + ".com/";

    Thread::Ptr browserThread;
    const OAuth2Result authRes = OAuth2Client::authorizeInteractive(
        cfg,
        [&](const String& authUrl)
        {
            browserThread = Thread::create([authUrl](Thread&) { Kite::Get(Url{authUrl}); });
            browserThread->start();
        },
        5000);

    if (browserThread)
        browserThread->wait();

    CHECK(authRes.ok());
    CHECK(authRes.token.accessToken == "access_initial_1");
    CHECK(authRes.token.refreshToken == "refresh_persistent_xyz");
    CHECK(!authRes.token.isExpired());
#ifdef KITE_ENABLE_SSL
    CHECK(capturedMethod == "S256");
#else
    CHECK(capturedMethod == "plain");
#endif
    CHECK(!capturedChallenge.isEmpty());
    CHECK(!capturedVerifier.isEmpty());
    CHECK(capturedRedirectUri.startsWith("http://127.0.0.1:"));

    // 2. Refresh token flow
    const OAuth2Result refRes = OAuth2Client::refresh(cfg, authRes.token.refreshToken);
    CHECK(refRes.ok());
    CHECK(refRes.token.accessToken == "access_refreshed_2");
    CHECK(refRes.token.refreshToken == "refresh_persistent_xyz");

    // 3. Reverse proxy (nginx) flow with fixed local listen port and public redirectUri
    TcpServer probe;
    CHECK(probe.listen(HostAddress::LocalHost, 0));
    const uint16 fixedLocalPort = probe.serverPort();
    probe.close();

    OAuth2Config proxyCfg = cfg;
    proxyCfg.listenPort = fixedLocalPort;
    proxyCfg.callbackPath = "/oauth/callback";
    proxyCfg.redirectUri = "http://127.0.0.1:" + String::number(fixedLocalPort) + "/oauth/callback";

    Thread::Ptr proxyBrowserThread;
    const OAuth2Result proxyRes = OAuth2Client::authorizeInteractive(
        proxyCfg,
        [&](const String& authUrl)
        {
            proxyBrowserThread = Thread::create([authUrl](Thread&) { Kite::Get(Url{authUrl}); });
            proxyBrowserThread->start();
        },
        5000);

    if (proxyBrowserThread)
        proxyBrowserThread->wait();

    providerSrv.stop();

    CHECK(proxyRes.ok());
    CHECK(capturedRedirectUri == proxyCfg.redirectUri);
    return 0;
}

static int testSmtpXOAuth2WireProtocol()
{
    TcpServer smtpSrv;
    CHECK(smtpSrv.listen(HostAddress::LocalHost, 0));
    const uint16 port = smtpSrv.serverPort();

    String capturedAuthLine;
    auto srvThread = Thread::create([&](Thread&)
    {
        if (!smtpSrv.waitForNewConnection(3000))
            return;
        auto client = smtpSrv.nextPendingConnection();
        if (!client)
            return;
        client->write("220 smtp.example.test ESMTP\r\n");
        client->readLine(256, 1000); // EHLO
        client->write("250-smtp.example.test\r\n250 AUTH XOAUTH2\r\n");

        capturedAuthLine = client->readLine(1024, 1000).toString().trimmed();
        client->write("235 2.7.0 Accepted\r\n");

        client->readLine(256, 1000); // MAIL FROM
        client->write("250 OK\r\n");
        client->readLine(256, 1000); // RCPT TO
        client->write("250 OK\r\n");
        client->readLine(256, 1000); // DATA
        client->write("354 End data\r\n");
        while (true)
        {
            const ByteArray line = client->readLine(1024, 1000);
            if (line.isEmpty() || line == ".\r\n")
                break;
        }
        client->write("250 Queued\r\n");
        client->readLine(256, 1000); // QUIT
        client->write("221 Bye\r\n");
        client->disconnectFromHost();
    });
    srvThread->start();

    const MailResult res = SendMail(
        SmtpHost{"127.0.0.1"},
        SmtpPort{port},
        SmtpClient::None,
        AllowInsecureAuth{true},
        SmtpOAuth2{"jan.kowalski@gmail.com", "ya29.mock_bearer_token"},
        From{"jan.kowalski@gmail.com"},
        To{"odbiorca@example.com"},
        Subject{"Test XOAUTH2"},
        TextBody{"Wiadomosc wyslana przez OAuth2"},
        SmtpTimeout{3000});

    srvThread->wait();
    smtpSrv.close();

    CHECK(res.sent);
    CHECK(capturedAuthLine.startsWith("AUTH XOAUTH2 "));

    const String b64Part = capturedAuthLine.mid(13);
    const ByteArray decoded = ByteArray::fromBase64(b64Part.view());
    String expectedSasl = "user=jan.kowalski@gmail.com";
    expectedSasl.append('\x01');
    expectedSasl.append("auth=Bearer ya29.mock_bearer_token");
    expectedSasl.append('\x01');
    expectedSasl.append('\x01');
    CHECK(decoded.view() == expectedSasl.view());

    return 0;
}

int main()
{
    int rc = testPresetsAndTokenPersistence();
    if (rc != 0)
        return rc;

    rc = testInteractivePkceAndReverseProxyFlow();
    if (rc != 0)
        return rc;

    rc = testSmtpXOAuth2WireProtocol();
    if (rc != 0)
        return rc;

    return 0;
}
