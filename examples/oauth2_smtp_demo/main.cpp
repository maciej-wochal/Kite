#include <Kite/Kite.h>

namespace
{
    void printAuthorizationLink(const String& url)
    {
        println("\nKliknij ponizszy link w terminalu, aby zalogowac sie przez OAuth2:\n  {}\n", url);
    }

    int runBuiltInLocalDemo()
    {
        println("No --client-id specified — running built-in local OAuth2 PKCE + SMTP XOAUTH2 demo...");

        HttpServer mockOAuth;
        mockOAuth.setThreadPoolSize(2);

        mockOAuth.get("/authorize", [](const HttpRequest& req) -> HttpResponse
        {
            const String redirectUri = req.param("redirect_uri");
            const String state = req.param("state");
            Url cb(redirectUri);
            cb.addQueryItem("code", "demo_auth_code_2026");
            cb.addQueryItem("state", state);
            Get(Url{cb.toString()});
            return HttpResponse::ok("OK");
        });

        mockOAuth.post("/token", [](const HttpRequest& req) -> HttpResponse
        {
            Url form("http://localhost/?" + req.bodyText());
            const String grant = form.queryItemValue("grant_type");
            JsonObject tok;
            tok.insert("access_token", grant == "refresh_token" ? "demo_access_refreshed" : "demo_access_initial");
            if (grant == "authorization_code")
                tok.insert("refresh_token", "demo_refresh_token_xyz");
            tok.insert("token_type", "Bearer");
            tok.insert("expires_in", 3600);
            return HttpResponse::json(tok);
        });

        if (not mockOAuth.listen(HostAddress::LocalHost, 0))
        {
            eprintln("Failed to start mock OAuth2 server.");
            return 1;
        }
        const String oauthBase = format("http://127.0.0.1:{}", mockOAuth.serverPort());

        TcpServer mockSmtp;
        if (not mockSmtp.listen(HostAddress::LocalHost, 0))
        {
            eprintln("Failed to start mock SMTP server.");
            return 1;
        }
        const uint16 smtpPort = mockSmtp.serverPort();

        auto smtpThread = Thread::create([&](Thread&)
        {
            if (not mockSmtp.waitForNewConnection(3000))
                return;
            auto client = mockSmtp.nextPendingConnection();
            if (not client)
                return;
            client->write("220 localhost ESMTP KiteMock\r\n");
            client->readLine(256, 1000);
            client->write("250-localhost\r\n250 AUTH XOAUTH2\r\n");
            const String authCmd = client->readLine(1024, 1000).toString().trimmed();
            println("SMTP server received: {}", authCmd);
            client->write("235 2.7.0 Authentication successful\r\n");
            client->readLine(256, 1000);
            client->write("250 OK\r\n");
            client->readLine(256, 1000);
            client->write("250 OK\r\n");
            client->readLine(256, 1000);
            client->write("354 End data\r\n");
            while (true)
            {
                const ByteArray line = client->readLine(1024, 1000);
                if (line.isEmpty() or line == ".\r\n")
                    break;
            }
            client->write("250 2.0.0 Queued\r\n");
            client->readLine(256, 1000);
            client->write("221 Bye\r\n");
            client->disconnectFromHost();
        });
        smtpThread->start();

        OAuth2Config cfg;
        cfg.authorizationEndpoint = oauthBase + "/authorize";
        cfg.tokenEndpoint = oauthBase + "/token";
        cfg.clientId = "kite-demo-client";
        cfg.scope = String("https://mail.google") + ".com/";

        Thread::Ptr simulatedBrowser;
        const OAuth2Result authRes = OAuth2Client::authorizeInteractive(
            cfg,
            [&](const String& authUrl)
            {
                println("Authorization URL: {}", authUrl);
                simulatedBrowser = Thread::create([authUrl](Thread&) { Get(Url{authUrl}); });
                simulatedBrowser->start();
            },
            5000);
        if (simulatedBrowser)
            simulatedBrowser->wait();

        if (not authRes.ok())
        {
            eprintln("OAuth2 authorization failed: {}", authRes.errorString);
            mockOAuth.stop();
            mockSmtp.close();
            return 1;
        }

        const OAuth2Result refreshed = OAuth2Client::refresh(cfg, authRes.token.refreshToken);
        mockOAuth.stop();

        if (not refreshed.ok())
        {
            eprintln("OAuth2 refresh failed: {}", refreshed.errorString);
            mockSmtp.close();
            return 1;
        }

        const MailResult mailRes = SendMail(
            SmtpHost{"127.0.0.1"},
            SmtpPort{smtpPort},
            SmtpClient::None,
            AllowInsecureAuth{true},
            SmtpOAuth2{"user@example.com", refreshed.token.accessToken},
            From{"user@example.com", "Kite OAuth2 Demo"},
            To{"recipient@example.com"},
            Subject{"Hello from Kite OAuth2 + XOAUTH2"},
            TextBody{"Wiadomosc wyslana przy uzyciu OAuth2 (PKCE + XOAUTH2)."},
            Timeout{3000});

        smtpThread->wait();
        mockSmtp.close();

        if (not mailRes.sent)
        {
            eprintln("SMTP send failed: {}", mailRes.errorString);
            return 1;
        }

        println("Success! Email sent via SMTP XOAUTH2 (HTTP/SMTP code: {}).", mailRes.responseCode);
        return 0;
    }
} // namespace

int main(int argc, char** argv)
{
    CommandLineParser cli;
    cli.setApplicationDescription("Example demonstrating automatic OAuth2 discovery from email, PKCE login, and SMTP XOAUTH2 sending.");
    cli.addHelpOption();
    cli.option("-e,--email", "Sender email address (auto-detects Gmail, Outlook/Hotmail, Yahoo).");
    cli.option("-t,--to", "Recipient email address.");
    cli.option("-c,--client-id", "OAuth2 Client ID (required only on first login, then saved in token file).");
    cli.option("-s,--client-secret", "OAuth2 Client Secret (optional, saved in token file).");
    cli.option("-f,--token-file", "JSON file to persist OAuth2 tokens and client_id (default: oauth2_token.json).", "oauth2_token.json");
    cli.option("--listen-port", "Fixed local port for callback server (0 = random free port).", "0");
    cli.option("--redirect-uri", "Optional public redirect URI when running behind nginx/reverse proxy.");

    if (not cli.parse(argc, argv))
        return 1;

    const String senderEmail = cli.value("email");
    const String recipientEmail = cli.value("to");
    const String tokenFile = cli.value("token-file");

    OAuth2Token token;
    if (File::exists(tokenFile))
    {
        JsonParseError err;
        const JsonDocument doc = JsonDocument::fromJson(File::readText(tokenFile), &err);
        if (not err.error and doc.isObject())
            token = OAuth2Token::fromJson(doc.object());
    }

    const String clientId = cli.isSet("client-id") ? cli.value("client-id") : token.clientId;
    const String clientSecret = cli.isSet("client-secret") ? cli.value("client-secret") : token.clientSecret;

    if (senderEmail.isEmpty() and clientId.isEmpty())
        return runBuiltInLocalDemo();

    if (senderEmail.isEmpty() or recipientEmail.isEmpty() or clientId.isEmpty())
    {
        eprintln("--email, --to, and --client-id (on first login) are required.");
        return 1;
    }

    OAuth2MailProfile profile = OAuth2AutoDiscovery::discoverForEmail(senderEmail, clientId, clientSecret);
    if (not profile.isValid())
    {
        eprintln("Unsupported email domain for automatic OAuth2 discovery: {}", senderEmail);
        return 1;
    }

    println("Auto-detected provider '{}' -> SMTP {}:{}", profile.providerId, profile.smtpHost, profile.smtpPort);

    profile.oauth.listenPort = static_cast<uint16>(cli.intValue("listen-port", 0));
    if (cli.isSet("redirect-uri"))
        profile.oauth.redirectUri = cli.value("redirect-uri");

    if (token.isExpired())
    {
        OAuth2Result authRes = not token.refreshToken.isEmpty()
                                   ? OAuth2Client::refresh(profile.oauth, token.refreshToken)
                                   : OAuth2Client::authorizeInteractive(profile.oauth, printAuthorizationLink);
        if (not authRes.ok())
        {
            eprintln("OAuth2 authentication error: {}", authRes.errorString);
            return 1;
        }
        token = authRes.token;
        File::writeText(tokenFile, JsonDocument(token.toJson()).toJson());
        println("Saved OAuth2 token to {}", tokenFile);
    }

    const MailResult res = SendMail(
        SmtpHost{profile.smtpHost},
        SmtpPort{profile.smtpPort},
        profile.useStartTls ? SmtpClient::StartTls : SmtpClient::SslTls,
        SmtpOAuth2{senderEmail, token.accessToken},
        From{senderEmail},
        To{recipientEmail},
        Subject{"Test message from Kite OAuth2"},
        TextBody{"Sent automatically with Kite::OAuth2AutoDiscovery and SmtpOAuth2."});

    if (not res.sent)
    {
        eprintln("Failed to send email ({}): {}", res.responseCode, res.errorString);
        return 1;
    }

    println("Email sent successfully via {}!", profile.smtpHost);
    return 0;
}
