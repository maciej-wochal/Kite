#include <Kite/Debug.h>
#include <Kite/Dir.h>
#include <Kite/File.h>
#include <Kite/SmtpClient.h>
#include <Kite/Thread.h>

#include <cstdint>
#ifdef KITE_ENABLE_SSL
#include <openssl/bio.h>
#include <openssl/pem.h>
#include <openssl/rsa.h>
#include <openssl/x509.h>
#endif

using Kite::ByteArray;
using Kite::ByteArrayView;
using Kite::CancelToken;
using Kite::Dir;
using Kite::File;
using Kite::HostAddress;
using Kite::MailAddress;
using Kite::MailAttachment;
using Kite::MailMessage;
using Kite::SmtpClient;
using Kite::String;
using Kite::StringList;
using Kite::TcpServer;
using Kite::Thread;

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            cCritical() << "Test failed at line" << __LINE__ << ":" << #condition;                                     \
            return __LINE__;                                                                                           \
        }                                                                                                              \
    } while (false)

#ifdef KITE_ENABLE_SSL
static bool generateLocalSmtpCert(const String& certFile, const String& keyFile)
{
    EVP_PKEY* pkey = ::EVP_RSA_gen(2048);
    if (!pkey)
        return false;
    X509* x509 = ::X509_new();
    ::ASN1_INTEGER_set(::X509_get_serialNumber(x509), 1);
    ::X509_gmtime_adj(::X509_getm_notBefore(x509), 0);
    ::X509_gmtime_adj(::X509_getm_notAfter(x509), 3600);
    ::X509_set_pubkey(x509, pkey);
    X509_NAME* name = ::X509_get_subject_name(x509);
    ::X509_NAME_add_entry_by_txt(
        name, "CN", MBSTRING_ASC, reinterpret_cast<const unsigned char*>("localhost"), -1, -1, 0
    );
    ::X509_set_issuer_name(x509, name);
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
        ok = kf.open(File::WriteOnly) && kf.writeBytes(ByteArrayView(kData, static_cast<Kite::sizetype>(kLen))) &&
             cf.open(File::WriteOnly) && cf.writeBytes(ByteArrayView(cData, static_cast<Kite::sizetype>(cLen)));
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

static int testMailMessageAndMimeBuilders()
{
    // 1. MIME type detection and SmtpDetail helpers
    CHECK(Kite::SmtpDetail::detectMimeType("photo.PNG") == "image/png");
    CHECK(Kite::SmtpDetail::detectMimeType("pic.jpeg") == "image/jpeg");
    CHECK(Kite::SmtpDetail::detectMimeType("anim.gif") == "image/gif");
    CHECK(Kite::SmtpDetail::detectMimeType("modern.webp") == "image/webp");
    CHECK(Kite::SmtpDetail::detectMimeType("vector.svg") == "image/svg+xml");
    CHECK(Kite::SmtpDetail::detectMimeType("bitmap.bmp") == "image/bmp");
    CHECK(Kite::SmtpDetail::detectMimeType("doc.pdf") == "application/pdf");
    CHECK(Kite::SmtpDetail::detectMimeType("notes.log") == "text/plain; charset=utf-8");
    CHECK(Kite::SmtpDetail::detectMimeType("page.htm") == "text/html; charset=utf-8");
    CHECK(Kite::SmtpDetail::detectMimeType("sheet.csv") == "text/csv; charset=utf-8");
    CHECK(Kite::SmtpDetail::detectMimeType("data.json") == "application/json");
    CHECK(Kite::SmtpDetail::detectMimeType("archive.zip") == "application/zip");
    CHECK(Kite::SmtpDetail::detectMimeType("binary.unknown") == "application/octet-stream");

    // 2. Email address validation and RFC 2047 UTF-8 encoding
    CHECK(Kite::SmtpDetail::isValidEmailAddress("jan.kowalski@example.com"));
    CHECK(!Kite::SmtpDetail::isValidEmailAddress(""));
    CHECK(!Kite::SmtpDetail::isValidEmailAddress("https://example.com"));
    CHECK(!Kite::SmtpDetail::isValidEmailAddress("@example.com"));
    CHECK(!Kite::SmtpDetail::isValidEmailAddress("a@b@example.com"));
    CHECK(!Kite::SmtpDetail::isValidEmailAddress("jan@localhost"));
    CHECK(!Kite::SmtpDetail::isValidEmailAddress("jan@example.com\r\n"));

    CHECK(Kite::SmtpDetail::encodeRfc2047Utf8("").isEmpty());
    CHECK(Kite::SmtpDetail::encodeRfc2047Utf8("Plain ASCII Subject") == "Plain ASCII Subject");
    CHECK(Kite::SmtpDetail::encodeRfc2047Utf8("Zażółć gęślą jaźń").startsWith("=?UTF-8?B?"));

    // 3. Dot-stuffing per RFC 5321
    const String stuffed = Kite::SmtpDetail::dotStuffSmtpBody("Line 1\r\n.DotAtStart\r\n..TwoDots\r\nNoTrailingNewline");
    CHECK(stuffed.contains("\r\n..DotAtStart\r\n...TwoDots\r\n"));
    CHECK(stuffed.endsWith("NoTrailingNewline\r\n"));

    // 4. MailAddress::formatted() with ASCII, UTF-8, and special characters
    CHECK(MailAddress("a@b.pl").formatted() == "a@b.pl");
    CHECK(MailAddress("a@b.pl", "Jan Kowalski").formatted() == "Jan Kowalski <a@b.pl>");
    CHECK(MailAddress("a@b.pl", "Łukasz Świątek").formatted().startsWith("=?UTF-8?B?"));
    CHECK(MailAddress("a@b.pl", "Łukasz Świątek").formatted().endsWith(" <a@b.pl>"));

    // 5. Building MailMessage: sender, To/Cc/Bcc, clearRecipients, UTF-8, text, html, attachments
    const String tmpPdf = Dir::tempPath() + "/kite_smtp_test_doc.pdf";
    const String tmpPng = Dir::tempPath() + "/kite_smtp_test_logo.png";
    {
        File f1(tmpPdf);
        CHECK(f1.open(File::WriteOnly));
        f1.write("%PDF-1.4\nFAKE_PDF_CONTENT");
        f1.close();

        File f2(tmpPng);
        CHECK(f2.open(File::WriteOnly));
        f2.write("\x89PNG\r\n\x1a\nFAKE_PNG");
        f2.close();
    }

    MailMessage msg;
    msg.setFrom(MailAddress("nadawca@firma.pl", "Dział Księgowości"));
    CHECK(msg.from().address == "nadawca@firma.pl");
    msg.setFrom("nadawca2@firma.pl", "Biuro Obsługi");
    CHECK(msg.from().address == "nadawca2@firma.pl");

    msg.addTo("temp@example.com");
    msg.clearRecipients();
    CHECK(msg.allEnvelopeRecipients().isEmpty());

    msg.addTo("anna@example.com", "Anna Nowak");
    msg.addTo("piotr@example.com", "Piotr Zieliński");
    msg.addCc("kierownik@example.com", "Kierownik Działu");
    msg.addCc("audyt@example.com");
    msg.addBcc("archiwum@example.com", "Archiwum");
    msg.addBcc("ukryty@example.com");

    CHECK(msg.to().size() == 2);
    CHECK(msg.cc().size() == 2);
    CHECK(msg.bcc().size() == 2);
    CHECK(msg.allEnvelopeRecipients().size() == 6);

    msg.setSubject("Faktura VAT nr 12/2026 — płatność za usługi");
    CHECK(msg.subject().contains("Faktura VAT"));
    msg.setText("Dzień dobry,\nW załączniku przesyłamy fakturę.\n.Linia z kropką");
    CHECK(msg.text().contains("Dzień dobry"));
    msg.setHtml("<html><body><h1>Faktura</h1><img src=\"cid:logo_cid\"><img src=\"cid:inline_mem\"></body></html>");
    CHECK(msg.html().contains("<h1>Faktura</h1>"));

    CHECK(!msg.attachFile("/nieistniejacy_plik_smtp_12345.pdf"));
    CHECK(msg.attachFile(tmpPdf));

    ByteArray binData(128, '\0');
    for (int i = 0; i < 128; ++i)
        binData[i] = static_cast<char>(i ^ 0xA5);
    msg.attachData("dane_binarne.bin", binData);

    CHECK(!msg.attachInlineFile("bad_cid", "/nieistniejacy_obrazek_12345.png"));
    CHECK(msg.attachInlineFile("logo_cid", tmpPng));
    msg.attachInlineData("inline_mem", ByteArray("INLINE_BYTES"), "ikona.png");

    const String fullMime = msg.buildMimeMessage();
    CHECK(fullMime.contains("From: =?UTF-8?B?"));
    CHECK(fullMime.contains("To: Anna Nowak <anna@example.com>, =?UTF-8?B?"));
    CHECK(fullMime.contains("Cc: =?UTF-8?B?"));
    CHECK(!fullMime.contains("Bcc:"));
    CHECK(!fullMime.contains("archiwum@example.com"));
    CHECK(!fullMime.contains("ukryty@example.com"));
    CHECK(fullMime.contains("Subject: =?UTF-8?B?"));
    CHECK(fullMime.contains("multipart/mixed"));
    CHECK(fullMime.contains("multipart/related"));
    CHECK(fullMime.contains("multipart/alternative"));
    CHECK(fullMime.contains("Content-Type: application/pdf; name=\"kite_smtp_test_doc.pdf\""));
    CHECK(fullMime.contains("Content-Type: application/octet-stream; name=\"dane_binarne.bin\""));
    CHECK(fullMime.contains("Content-ID: <logo_cid>"));
    CHECK(fullMime.contains("Content-ID: <inline_mem>"));

    // Plain-text-only and HTML-only variants
    MailMessage textOnly;
    textOnly.setFrom("a@example.com");
    textOnly.addTo("b@example.com");
    textOnly.setSubject("Only Text");
    textOnly.setText("Tylko tekst");
    const String textOnlyMime = textOnly.buildMimeMessage();
    CHECK(textOnlyMime.contains("Content-Type: text/plain; charset=utf-8"));
    CHECK(!textOnlyMime.contains("multipart/"));

    MailMessage htmlOnly;
    htmlOnly.setFrom("a@example.com");
    htmlOnly.addTo("b@example.com");
    htmlOnly.setSubject("Only HTML");
    htmlOnly.setHtml("<p>Tylko HTML</p>");
    const String htmlOnlyMime = htmlOnly.buildMimeMessage();
    CHECK(htmlOnlyMime.contains("Content-Type: text/html; charset=utf-8"));
    CHECK(!htmlOnlyMime.contains("multipart/"));

    File(tmpPdf).remove();
    File(tmpPng).remove();
    return 0;
}
static int testSmtpClientConfigurationAndValidation()
{
    SmtpClient client;
    client.setHost("smtp.example.org");
    CHECK(client.hostName() == "smtp.example.org");

    client.setPort(465);
    CHECK(client.port() == 465);

    client.setEncryptionMode(SmtpClient::SslTls);
    CHECK(client.encryptionMode() == SmtpClient::SslTls);

    client.setTimeout(2500);
    CHECK(client.timeout() == 2500);

    client.setVerifyPeer(false);
    CHECK(!client.verifyPeer());

    client.setCaCertificates("/tmp/ca.pem");
    CHECK(client.caCertificates() == "/tmp/ca.pem");

    client.setAllowInsecureAuth(true);
    CHECK(client.isInsecureAuthAllowed());

    CancelToken tok;
    client.setCancelToken(tok);
    CHECK(!client.isCanceled());

    // Pre-connection validations
    MailMessage noFrom;
    noFrom.addTo("user@example.com");
    CHECK(!client.send(noFrom));
    CHECK(client.errorString().contains("sender"));

    MailMessage badFrom;
    badFrom.setFrom("bad_sender_no_domain");
    badFrom.addTo("user@example.com");
    CHECK(!client.send(badFrom));
    CHECK(client.errorString().contains("Invalid or empty sender"));

    MailMessage noRcpt;
    noRcpt.setFrom("ok@example.com");
    CHECK(!client.send(noRcpt));
    CHECK(client.errorString().contains("Recipient"));

    MailMessage badRcpt;
    badRcpt.setFrom("ok@example.com");
    badRcpt.addTo("anna@example.com>\r\nRCPT TO:<evil@attacker.com");
    CHECK(!client.send(badRcpt));
    CHECK(client.errorString().contains("Invalid recipient"));

    // Default blocking of plaintext AUTH without TLS
    SmtpClient insecureClient("127.0.0.1", 2525, SmtpClient::None);
    insecureClient.setDefaultFrom("noreply@test.pl");
    insecureClient.setCredentials("user", "pass");
    CHECK(!insecureClient.send(StringList{"anna@example.com"}, "Test", "Body"));
    CHECK(insecureClient.errorString().contains("unencrypted"));

    // Missing host / port configuration
    SmtpClient noHostClient("", 0, SmtpClient::None);
    noHostClient.setDefaultFrom("noreply@test.pl");
    CHECK(!noHostClient.send(StringList{"anna@example.com"}, "Test", "Body"));
    CHECK(noHostClient.errorString().contains("not configured"));

    // Inline image loading failure in compact send()
    SmtpClient badImgClient("127.0.0.1", 2525, SmtpClient::None);
    badImgClient.setDefaultFrom("noreply@test.pl");
    CHECK(!badImgClient.send(
        StringList{"anna@example.com"}, "Subj", "<p>Hi</p>", "Hi", StringList{"/nieistniejacy_obraz_inline.png"}
    ));
    CHECK(badImgClient.errorString().contains("inline images"));

    // Canceling delivery via CancelToken before start
    CancelToken preCanceled;
    preCanceled.cancel();
    SmtpClient canceledClient("127.0.0.1", 2525, SmtpClient::None);
    canceledClient.setDefaultFrom("noreply@test.pl");
    canceledClient.setCancelToken(preCanceled);
    CHECK(!canceledClient.send(StringList{"anna@example.com"}, "Subj", "Body"));
    CHECK(canceledClient.isCanceled());

    return 0;
}
static int testMockSmtpProtocolAuthAndErrors()
{
    const String tmpImg = Dir::tempPath() + "/core_smtp_inline_test.png";
    {
        File f(tmpImg);
        CHECK(f.open(File::WriteOnly));
        f.write("PNG_FAKE_BYTES");
        f.close();
    }

    // 1. Full session: EHLO + AUTH PLAIN + MAIL FROM + RCPT TO + DATA + dot-stuffing + QUIT
    {
        TcpServer mockSmtp;
        CHECK(mockSmtp.listen(HostAddress::LocalHost, 0));
        const uint16_t port = mockSmtp.serverPort();

        String receivedData;
        StringList rcptCommands;
        bool authPlainOk = false;
        bool serverOk = false;

        auto serverThread = Thread::create([&](Thread&) {
            if (!mockSmtp.waitForNewConnection(2000))
                return;
            auto conn = mockSmtp.nextPendingConnection();
            if (!conn)
                return;

            conn->write("220 mock.smtp.local ESMTP\r\n");
            if (!conn->readLine(256, 1000).toString().startsWith("EHLO"))
                return;
            conn->write("250-mock.smtp.local\r\n250-AUTH PLAIN LOGIN\r\n250 OK\r\n");

            if (conn->readLine(256, 1000).toString().startsWith("AUTH PLAIN "))
                authPlainOk = true;
            else
                return;
            conn->write("235 Authentication successful\r\n");

            if (!conn->readLine(256, 1000).toString().startsWith("MAIL FROM:<noreply@test.pl>"))
                return;
            conn->write("250 OK\r\n");

            while (true)
            {
                const String cmd = conn->readLine(256, 1000).toString().trimmed();
                if (cmd.startsWith("RCPT TO:"))
                {
                    rcptCommands.append(cmd);
                    conn->write("250 OK\r\n");
                }
                else if (cmd == "DATA")
                {
                    conn->write("354 End data with <CR><LF>.<CR><LF>\r\n");
                    break;
                }
                else
                {
                    return;
                }
            }

            while (true)
            {
                const String line = conn->readLine(4096, 1000).toString();
                if (line.isEmpty())
                    return;
                if (line == ".\r\n")
                    break;
                receivedData += line;
            }
            conn->write("250 Message accepted\r\n");

            if (conn->readLine(256, 1000).toString().startsWith("QUIT"))
                conn->write("221 Bye\r\n");

            serverOk = true;
        });
        serverThread->start();

        SmtpClient smtp("127.0.0.1", port, SmtpClient::None);
        smtp.setCredentials("noreply@test.pl", "tajneHaslo");
        smtp.setAllowInsecureAuth(true);

        const bool sent = smtp.send(
            {"anna@example.com", "piotr@example.com"},
            "Raport z polskimi znakami ąęść",
            "<p>Wykres:</p><img src=\"cid:image_0\">",
            "Wersja tekstowa raportu\n.Kropka na poczatku linii",
            {tmpImg}
        );

        serverThread->wait();
        mockSmtp.close();
        CHECK(sent);
        CHECK(serverOk);
        CHECK(authPlainOk);
        CHECK(smtp.lastResponseCode() == 221);
        CHECK(rcptCommands.size() == 2);
        CHECK(receivedData.contains("Subject: =?UTF-8?B?"));
        CHECK(receivedData.contains("multipart/related"));
        CHECK(receivedData.contains("multipart/alternative"));
        CHECK(receivedData.contains("Content-ID: <image_0>"));
        CHECK(receivedData.contains("image/png"));
    }

    // 2. AUTH LOGIN + 4xx/5xx error codes and invalid password (535, 451, 550, 554)
    {
        TcpServer errSrv;
        CHECK(errSrv.listen(HostAddress::LocalHost, 0));
        const uint16_t errPort = errSrv.serverPort();

        auto errThread = Thread::create([&](Thread&) {
            for (int scenario = 0; scenario < 4; ++scenario)
            {
                if (!errSrv.waitForNewConnection(2000))
                    return;
                auto c = errSrv.nextPendingConnection();
                if (!c)
                    return;

                c->write("220 localhost ESMTP\r\n");
                if (c->readLine(256, 1000).isEmpty())
                    continue;
                c->write("250-localhost\r\n250 AUTH LOGIN\r\n");

                if (c->readLine(256, 1000).toString().trimmed() != "AUTH LOGIN")
                    continue;
                c->write("334 VXNlcm5hbWU6\r\n");
                c->readLine(256, 1000);
                c->write("334 UGFzc3dvcmQ6\r\n");
                c->readLine(256, 1000);

                if (scenario == 0)
                {
                    c->write("535 5.7.8 Authentication credentials invalid\r\n");
                    c->disconnectFromHost();
                    continue;
                }
                c->write("235 2.7.0 OK\r\n");

                c->readLine(256, 1000); // MAIL FROM
                if (scenario == 1)
                {
                    c->write("451 4.3.0 Temporary server error\r\n");
                    c->disconnectFromHost();
                    continue;
                }
                c->write("250 OK\r\n");

                c->readLine(256, 1000); // RCPT TO
                if (scenario == 2)
                {
                    c->write("550 5.1.1 User unknown\r\n");
                    c->disconnectFromHost();
                    continue;
                }
                c->write("250 OK\r\n");

                c->readLine(256, 1000); // DATA
                c->write("354 Start mail input\r\n");
                while (c->readLine(4096, 1000).toString() != ".\r\n")
                {
                }
                c->write("554 5.7.1 Message rejected by policy\r\n");
                c->disconnectFromHost();
            }
        });
        errThread->start();

        const int expectedCodes[] = {535, 451, 550, 554};
        for (int s = 0; s < 4; ++s)
        {
            const auto res = Kite::SendMail(
                Kite::SmtpHost{"127.0.0.1"},
                Kite::SmtpPort{errPort},
                SmtpClient::None,
                Kite::AllowInsecureAuth{true},
                Kite::SmtpAuth{"user_login", s == 0 ? "wrong_pass" : "good_pass"},
                Kite::From{"noreply@test.pl"},
                Kite::To{"ok@example.com"},
                Kite::Subject{"Error Scenario"},
                Kite::TextBody{"Body"}
            );
            CHECK(!res.sent);
            CHECK(res.responseCode == expectedCodes[s]);
        }

        errThread->wait();
        errSrv.close();
    }

    // 3. Timeout while waiting for 220 greeting from SMTP server
    {
        TcpServer hangSrv;
        CHECK(hangSrv.listen(HostAddress::LocalHost, 0));
        const uint16_t hangPort = hangSrv.serverPort();

        auto hangThread = Thread::create([&](Thread&) {
            if (!hangSrv.waitForNewConnection(2000))
                return;
            auto c = hangSrv.nextPendingConnection();
            if (!c)
                return;
            Thread::msleep(250);
            c->disconnectFromHost();
        });
        hangThread->start();

        const auto timeoutRes = Kite::SendMail(
            Kite::SmtpHost{"127.0.0.1"},
            Kite::SmtpPort{hangPort},
            SmtpClient::None,
            Kite::SmtpTimeout{80},
            Kite::From{"noreply@test.pl"},
            Kite::To{"anna@example.com"},
            Kite::Subject{"Timeout test"},
            Kite::TextBody{"Body"}
        );
        CHECK(!timeoutRes.sent);
        CHECK(!timeoutRes.errorString.isEmpty());

        hangThread->wait();
        hangSrv.close();
    }

    // 4. Declarative SendMail: missing attachment and full option set (To, Cc, Bcc, HtmlBody, TextBody, Attachment)
    {
        const auto missingAttRes = Kite::SendMail(
            Kite::SmtpHost{"127.0.0.1"},
            Kite::SmtpPort{2525},
            SmtpClient::None,
            Kite::From{"noreply@test.pl"},
            Kite::To{"anna@example.com"},
            Kite::Subject{"Brak pliku"},
            Kite::TextBody{"Treść"},
            Kite::Attachment{"/nonexistent_smtp_attachment_xyz.pdf"}
        );
        CHECK(!missingAttRes);
        CHECK(!missingAttRes.ok());
        CHECK(missingAttRes.errorString.contains("Cannot attach"));

        const String tmpAttach = Dir::tempPath() + "/core_smtp_attach_test.pdf";
        {
            File fa(tmpAttach);
            CHECK(fa.open(File::WriteOnly));
            fa.write("%PDF-1.4\nTEST_DATA");
            fa.close();
        }

        TcpServer declSrv;
        CHECK(declSrv.listen(HostAddress::LocalHost, 0));
        const uint16_t declPort = declSrv.serverPort();
        StringList envelopeRcpts;
        String capturedMime;

        auto declThread = Thread::create([&](Thread&) {
            if (!declSrv.waitForNewConnection(2000))
                return;
            auto c = declSrv.nextPendingConnection();
            if (!c)
                return;
            c->write("220 decl.smtp.local ESMTP\r\n");
            c->readLine(256, 1000);
            c->write("250 OK\r\n");
            c->readLine(256, 1000);
            c->write("250 OK\r\n");
            while (true)
            {
                const String cmd = c->readLine(256, 1000).toString().trimmed();
                if (cmd.startsWith("RCPT TO:"))
                {
                    envelopeRcpts.append(cmd);
                    c->write("250 OK\r\n");
                }
                else if (cmd == "DATA")
                {
                    c->write("354 Go\r\n");
                    break;
                }
                else
                {
                    return;
                }
            }
            while (true)
            {
                const String dl = c->readLine(4096, 1000).toString();
                if (dl.isEmpty() || dl == ".\r\n")
                    break;
                capturedMime += dl;
            }
            c->write("250 Queued\r\n");
            c->readLine(256, 1000);
            c->write("221 Bye\r\n");
            c->disconnectFromHost();
        });
        declThread->start();

        const auto fullRes = Kite::SendMail(
            Kite::SmtpHost{"127.0.0.1"},
            Kite::SmtpPort{declPort},
            SmtpClient::None,
            Kite::From("noreply@test.pl", "System Raportów"),
            Kite::To("anna@example.com", "Anna"),
            Kite::Cc("cc@example.com", "Kopia"),
            Kite::Bcc{"bcc@example.com"},
            Kite::Subject{"Podsumowanie miesiąca — wrzesień"},
            Kite::TextBody{"Wersja tekstowa"},
            Kite::HtmlBody{"<p>Wersja HTML</p>"},
            Kite::Attachment{tmpAttach},
            Kite::Attachment{"raport.json", ByteArray("{\"ok\":true}"), "application/json"},
            Kite::SmtpTimeout{3000}
        );
        declThread->wait();
        declSrv.close();
        File(tmpAttach).remove();

        if (!fullRes.sent)
            cCritical() << "fullRes failed:" << fullRes.responseCode << fullRes.errorString;
        CHECK(fullRes.sent);
        CHECK(fullRes.responseCode == 221);
        CHECK(envelopeRcpts.size() == 3);
        CHECK(!capturedMime.contains("bcc@example.com"));
        CHECK(capturedMime.contains("core_smtp_attach_test.pdf"));
        CHECK(capturedMime.contains("raport.json"));
    }

    File(tmpImg).remove();
    return 0;
}

static int testTlsStartTlsAndMain()
{
#ifdef KITE_ENABLE_SSL
    // STARTTLS + CA certificate verification + 256 KB attachment
    {
        const String certPath = Dir::tempPath() + "/kite_smtp_audit_cert.pem";
        const String keyPath = Dir::tempPath() + "/kite_smtp_audit_key.pem";
        CHECK(generateLocalSmtpCert(certPath, keyPath));

        TcpServer stlsSrv;
        CHECK(stlsSrv.listen(HostAddress::LocalHost, 0));
        const uint16_t stlsPort = stlsSrv.serverPort();
        Kite::AtomicBool deliveredOverTls{false};

        auto stlsThread = Thread::create(
            [&](Thread&)
            {
                for (int attempt = 0; attempt < 2; ++attempt)
                {
                    if (!stlsSrv.waitForNewConnection(2000))
                        return;
                    auto raw = stlsSrv.nextPendingConnection();
                    if (!raw)
                        return;

                    Kite::SslSocket peer(raw->releaseSocketDescriptor());
                    peer.setLocalCertificate(certPath);
                    peer.setPrivateKey(keyPath);
                    peer.write("220 localhost ESMTP\r\n");
                    if (peer.readLine(256, 1000).isEmpty())
                        continue;
                    peer.write("250-localhost\r\n250 STARTTLS\r\n");
                    if (peer.readLine(256, 1000).toString().trimmed() != "STARTTLS")
                        continue;
                    peer.write("220 Ready to start TLS\r\n");
                    if (!peer.startServerEncryption(2000))
                    {
                        peer.abort();
                        continue;
                    }
                    if (peer.readLine(256, 1000).isEmpty())
                        continue;
                    peer.write("250-localhost\r\n250 AUTH PLAIN\r\n");
                    if (peer.readLine(256, 1000).isEmpty())
                        continue;
                    peer.write("235 Auth OK\r\n");
                    peer.readLine(256, 1000);
                    peer.write("250 OK\r\n");
                    peer.readLine(256, 1000);
                    peer.write("250 OK\r\n");
                    peer.readLine(256, 1000);
                    peer.write("354 Go\r\n");
                    ByteArray bodyAccum;
                    while (!bodyAccum.endsWith("\r\n.\r\n"))
                    {
                        ByteArray chunk = peer.read(65536, 5000);
                        if (chunk.isEmpty())
                            break;
                        bodyAccum.append(chunk);
                    }
                    peer.write("250 Delivered\r\n");
                    peer.readLine(256, 1000);
                    peer.write("221 Bye\r\n");
                    peer.disconnectFromHost();
                    if (bodyAccum.size() > 256 * 1024)
                        deliveredOverTls.store(true);
                }
            }
        );
        stlsThread->start();

        auto untrustedRes = Kite::SendMail(
            Kite::SmtpHost{"localhost"},
            Kite::SmtpPort{stlsPort},
            SmtpClient::StartTls,
            Kite::SmtpAuth{"user", "pass"},
            Kite::From{"noreply@test.pl"},
            Kite::To{"anna@example.com"},
            Kite::Subject{"Untrusted"},
            Kite::TextBody{"Blocked"}
        );
        CHECK(!untrustedRes.sent);

        ByteArray bigBin(256 * 1024, '\x5A');
        auto trustedRes = Kite::SendMail(
            Kite::SmtpHost{"localhost"},
            Kite::SmtpPort{stlsPort},
            SmtpClient::StartTls,
            Kite::SmtpCaCertificate{certPath},
            Kite::SmtpAuth{"user", "pass"},
            Kite::From{"noreply@test.pl"},
            Kite::To{"anna@example.com"},
            Kite::Subject{"STARTTLS Verified"},
            Kite::TextBody{"Line1\n.DotLine"},
            Kite::Attachment{"payload.bin", std::move(bigBin), "application/octet-stream"}
        );
        stlsThread->wait();
        stlsSrv.close();
        CHECK(trustedRes.sent);
        CHECK(trustedRes.responseCode == 221);
        CHECK(deliveredOverTls.load());

        File(certPath).remove();
        File(keyPath).remove();
    }
#endif
    return 0;
}

int main()
{
    int rc = testMailMessageAndMimeBuilders();
    if (rc != 0)
        return rc;

    rc = testSmtpClientConfigurationAndValidation();
    if (rc != 0)
        return rc;

    rc = testMockSmtpProtocolAuthAndErrors();
    if (rc != 0)
        return rc;

    rc = testTlsStartTlsAndMain();
    if (rc != 0)
        return rc;

    return 0;
}
