// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "ByteArray.h"
#include "Containers.h"
#include "DateTime.h"
#include "File.h"
#include "FileInfo.h"
#include "String.h"
#include "Thread.h"
#include "Timer.h"
#include "Uuid.h"

#ifdef KITE_ENABLE_SSL
#include "SslSocket.h"
#else
#include "Network.h"
#endif

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <random>
#include <utility>

namespace Kite
{
    namespace SmtpDetail
    {
        inline String detectMimeType(const String& fileName)
        {
            const String ext = FileInfo(fileName).suffix().toLower();
            if (ext == "png")
                return "image/png";
            if (ext == "jpg" || ext == "jpeg")
                return "image/jpeg";
            if (ext == "gif")
                return "image/gif";
            if (ext == "webp")
                return "image/webp";
            if (ext == "svg")
                return "image/svg+xml";
            if (ext == "bmp")
                return "image/bmp";
            if (ext == "pdf")
                return "application/pdf";
            if (ext == "txt" || ext == "log")
                return "text/plain; charset=utf-8";
            if (ext == "html" || ext == "htm")
                return "text/html; charset=utf-8";
            if (ext == "csv")
                return "text/csv; charset=utf-8";
            if (ext == "json")
                return "application/json";
            if (ext == "zip")
                return "application/zip";
            return "application/octet-stream";
        }

        inline String encodeRfc2047Utf8(const String& text)
        {
            if (text.isEmpty())
                return {};

            bool hasNonAscii = false;
            for (unsigned char ch : text.view())
            {
                if (ch >= 0x80 || ch == '\r' || ch == '\n')
                {
                    hasNonAscii = true;
                    break;
                }
            }
            if (!hasNonAscii)
                return text;

            const String b64 = ByteArrayView(text).toBase64();
            return "=?UTF-8?B?" + b64 + "?=";
        }

        inline String wrapBase64(ByteArrayView raw)
        {
            const String b64 = raw.toBase64();
            const StringView sv(b64);
            String out;
            out.reserve(sv.size() + (sv.size() / 76) * 2 + 4);
            for (std::size_t i = 0; i < sv.size(); i += 76)
            {
                out.append(sv.sliced(i, 76));
                out += "\r\n";
            }
            return out;
        }

        inline String makeBoundary(const char* prefix)
        {
            return String("----=_Core_") + prefix + "_" + Uuid::createUuid().toString(Uuid::Id128);
        }

        inline String dotStuffSmtpBody(StringView mimeData)
        {
            String out;
            out.reserve(mimeData.size() + 32);
            bool atLineStart = true;
            for (std::size_t i = 0; i < mimeData.size(); ++i)
            {
                const char c = mimeData[i];
                if (atLineStart && c == '.')
                    out.append('.');
                out.append(c);
                atLineStart = (c == '\n');
            }
            if (!out.isEmpty() && out.last() != '\n')
                out += "\r\n";
            return out;
        }

        inline bool isValidEmailAddress(StringView addr) noexcept
        {
            if (addr.isEmpty() || addr.size() > 320)
                return false;
            std::size_t atPos = StringView::npos;
            for (std::size_t i = 0; i < addr.size(); ++i)
            {
                const unsigned char c = static_cast<unsigned char>(addr[i]);
                if (c <= 0x20 || c >= 0x7F || c == '<' || c == '>' || c == ',' || c == ';' || c == '"' || c == '\\')
                    return false;
                if (c == '@')
                {
                    if (atPos != StringView::npos)
                        return false;
                    atPos = i;
                }
            }
            if (atPos == StringView::npos || atPos == 0 || atPos + 1 >= addr.size())
                return false;
            return addr.sliced(atPos + 1).indexOf('.') != StringView::npos;
        }

        inline String sanitizeMimeParam(StringView raw, bool stripAngleBrackets = false)
        {
            String out;
            out.reserve(raw.size());
            for (char c : raw)
            {
                if (c == '\r' || c == '\n' || c == '\0' || c == '"')
                    continue;
                if (stripAngleBrackets && (c == '<' || c == '>'))
                    continue;
                out.append(c);
            }
            return out;
        }
    } // namespace SmtpDetail

    struct MailAddress
    {
        String address;
        String displayName;

        MailAddress() = default;

        MailAddress(String addr, String name = {}) : address(std::move(addr)), displayName(std::move(name)) {}

        MailAddress(const char* addr, const char* name = nullptr)
            : address(addr ? addr : ""), displayName(name ? name : "")
        {
        }

        String formatted() const
        {
            const String cleanAddr = address.trimmed();
            if (displayName.trimmedView().isEmpty())
                return cleanAddr;
            return SmtpDetail::encodeRfc2047Utf8(displayName.trimmed()) + String(" <") + cleanAddr + String(">");
        }
    };

    struct MailAttachment
    {
        String fileName;
        ByteArray data;
        String mimeType;
        String contentId; // Non-empty => inline image/resource (cid:...)
        bool inlineDisposition = false;
    };

    class MailMessage
    {
    public:
        MailMessage() = default;

        void setFrom(String email, String displayName = {})
        {
            sender = MailAddress(std::move(email), std::move(displayName));
        }

        void setFrom(const char* email, const char* displayName = nullptr)
        {
            sender = MailAddress(email, displayName);
        }

        void setFrom(MailAddress address)
        {
            sender = std::move(address);
        }

        const MailAddress& from() const noexcept
        {
            return sender;
        }

        void clearRecipients()
        {
            toList.clear();
            ccList.clear();
            bccList.clear();
        }

        void addTo(String email, String displayName = {})
        {
            if (!email.trimmed().isEmpty())
                toList.emplace_back(std::move(email), std::move(displayName));
        }

        void setTo(const StringList& recipients)
        {
            toList.clear();
            for (const auto& a : recipients)
                addTo(a);
        }

        void addCc(String email, String displayName = {})
        {
            if (!email.trimmed().isEmpty())
                ccList.emplace_back(std::move(email), std::move(displayName));
        }

        void addBcc(String email, String displayName = {})
        {
            if (!email.trimmed().isEmpty())
                bccList.emplace_back(std::move(email), std::move(displayName));
        }

        const List<MailAddress>& to() const noexcept
        {
            return toList;
        }

        const List<MailAddress>& cc() const noexcept
        {
            return ccList;
        }

        const List<MailAddress>& bcc() const noexcept
        {
            return bccList;
        }

        void setSubject(String subjectText)
        {
            subj = std::move(subjectText);
        }

        const String& subject() const noexcept
        {
            return subj;
        }

        void setText(String plainText)
        {
            textBody = std::move(plainText);
        }

        const String& text() const noexcept
        {
            return textBody;
        }

        void setHtml(String htmlText)
        {
            htmlBody = std::move(htmlText);
        }

        const String& html() const noexcept
        {
            return htmlBody;
        }

        bool attachFile(StringView filePath, String mimeType = {})
        {
            File f(filePath);
            if (!f.open(File::ReadOnly))
                return false;

            MailAttachment att;
            att.fileName = FileInfo(filePath).fileName();
            att.data = f.readBytes();
            att.mimeType = mimeType.isEmpty() ? SmtpDetail::detectMimeType(att.fileName) : std::move(mimeType);
            attachments.push_back(std::move(att));
            return true;
        }

        void attachData(String fileName, ByteArray data, String mimeType = {})
        {
            MailAttachment att;
            att.fileName = std::move(fileName);
            att.data = std::move(data);
            att.mimeType = mimeType.isEmpty() ? SmtpDetail::detectMimeType(att.fileName) : std::move(mimeType);
            attachments.push_back(std::move(att));
        }

        bool attachInlineFile(String contentId, StringView filePath, String mimeType = {})
        {
            File f(filePath);
            if (!f.open(File::ReadOnly))
                return false;

            MailAttachment att;
            att.fileName = FileInfo(filePath).fileName();
            att.data = f.readBytes();
            att.mimeType = mimeType.isEmpty() ? SmtpDetail::detectMimeType(att.fileName) : std::move(mimeType);
            att.contentId = std::move(contentId);
            att.inlineDisposition = true;
            attachments.push_back(std::move(att));
            return true;
        }

        void attachInlineData(
            String contentId,
            ByteArray data,
            String fileName = "image.png",
            String mimeType = {}
        )
        {
            MailAttachment att;
            att.fileName = std::move(fileName);
            att.data = std::move(data);
            att.mimeType = mimeType.isEmpty() ? SmtpDetail::detectMimeType(att.fileName) : std::move(mimeType);
            att.contentId = std::move(contentId);
            att.inlineDisposition = true;
            attachments.push_back(std::move(att));
        }

        bool attachInlineImages(const StringList& imagePaths)
        {
            std::size_t index = 0;
            for (const auto& att : attachments)
                if (att.inlineDisposition)
                    ++index;

            bool allOk = true;
            for (const auto& imgPath : imagePaths)
            {
                if (imgPath.trimmed().isEmpty())
                    continue;
                const String cid = String("image_") + String(std::to_string(index++));
                if (!attachInlineFile(cid, imgPath))
                    allOk = false;
            }
            return allOk;
        }

        StringList allEnvelopeRecipients() const
        {
            StringList list;
            for (const auto& a : toList)
                list.append(a.address.trimmed());
            for (const auto& a : ccList)
                list.append(a.address.trimmed());
            for (const auto& a : bccList)
                list.append(a.address.trimmed());
            return list;
        }

        String buildMimeMessage() const
        {
            String mime;
            mime.reserve(1024 + textBody.size() + htmlBody.size());

            mime += "From: ";
            mime.append(sender.formatted());
            mime += "\r\n";

            if (!toList.isEmpty())
            {
                mime += "To: ";
                appendAddressList(mime, toList);
                mime += "\r\n";
            }
            if (!ccList.isEmpty())
            {
                mime += "Cc: ";
                appendAddressList(mime, ccList);
                mime += "\r\n";
            }

            mime += "Subject: ";
            mime.append(SmtpDetail::encodeRfc2047Utf8(subj));
            mime += "\r\n";

            mime += "Date: ";
            mime.append(DateTime::now().toString("%a, %d %b %Y %H:%M:%S %z"));
            mime += "\r\n";
            mime += "MIME-Version: 1.0\r\n";

            List<const MailAttachment*> inlineAtts;
            List<const MailAttachment*> regularAtts;
            for (const auto& att : attachments)
            {
                if (att.inlineDisposition)
                    inlineAtts.append(&att);
                else
                    regularAtts.append(&att);
            }

            const String bodyPart = buildBodyAndRelatedPart(inlineAtts);
            if (regularAtts.isEmpty())
            {
                mime += bodyPart;
            }
            else
            {
                const String mixedBoundary = SmtpDetail::makeBoundary("MIXED");
                mime += "Content-Type: multipart/mixed; boundary=\"" + mixedBoundary + "\"\r\n\r\n";
                mime += "--" + mixedBoundary + "\r\n";
                mime += bodyPart;
                if (!mime.isEmpty() && mime.last() != '\n')
                    mime += "\r\n";

                for (const auto* att : regularAtts)
                {
                    mime += "--" + mixedBoundary + "\r\n";
                    appendAttachmentPart(mime, *att);
                }
                mime += "--" + mixedBoundary + "--\r\n";
            }

            return mime;
        }

    private:
        static void appendAddressList(String& out, const List<MailAddress>& list)
        {
            for (std::size_t i = 0; i < list.size(); ++i)
            {
                if (i > 0)
                    out += ", ";
                out.append(list[i].formatted());
            }
        }

        String buildAlternativeOrSingleBody() const
        {
            const bool hasText = !textBody.isEmpty();
            const bool hasHtml = !htmlBody.isEmpty();

            if (hasText && hasHtml)
            {
                const String altBoundary = SmtpDetail::makeBoundary("ALT");
                String out;
                out += "Content-Type: multipart/alternative; boundary=\"" + altBoundary + "\"\r\n\r\n";
                out += "--" + altBoundary + "\r\n";
                out += "Content-Type: text/plain; charset=utf-8\r\nContent-Transfer-Encoding: base64\r\n\r\n";
                out += SmtpDetail::wrapBase64(ByteArray(textBody.view()));
                out += "--" + altBoundary + "\r\n";
                out += "Content-Type: text/html; charset=utf-8\r\nContent-Transfer-Encoding: base64\r\n\r\n";
                out += SmtpDetail::wrapBase64(ByteArray(htmlBody.view()));
                out += "--" + altBoundary + "--\r\n";
                return out;
            }

            if (hasHtml)
            {
                String out = "Content-Type: text/html; charset=utf-8\r\nContent-Transfer-Encoding: base64\r\n\r\n";
                out += SmtpDetail::wrapBase64(ByteArray(htmlBody.view()));
                return out;
            }

            String out = "Content-Type: text/plain; charset=utf-8\r\nContent-Transfer-Encoding: base64\r\n\r\n";
            out += SmtpDetail::wrapBase64(ByteArray(textBody.view()));
            return out;
        }

        String buildBodyAndRelatedPart(const List<const MailAttachment*>& inlineAtts) const
        {
            const String textOrHtml = buildAlternativeOrSingleBody();
            if (inlineAtts.isEmpty())
                return textOrHtml;

            const String relBoundary = SmtpDetail::makeBoundary("REL");
            String out;
            out += "Content-Type: multipart/related; boundary=\"" + relBoundary + "\"\r\n\r\n";
            out += "--" + relBoundary + "\r\n";
            out += textOrHtml;
            if (!out.isEmpty() && out.last() != '\n')
                out += "\r\n";

            for (const auto* att : inlineAtts)
            {
                out += "--" + relBoundary + "\r\n";
                appendAttachmentPart(out, *att);
            }
            out += "--" + relBoundary + "--\r\n";
            return out;
        }

        static void appendAttachmentPart(String& out, const MailAttachment& att)
        {
            const String cleanMime = SmtpDetail::sanitizeMimeParam(att.mimeType);
            const String effectiveMime = cleanMime.isEmpty() ? String("application/octet-stream") : cleanMime;
            const String encodedName = SmtpDetail::encodeRfc2047Utf8(att.fileName);
            const String safeName = SmtpDetail::sanitizeMimeParam(encodedName);

            out += "Content-Type: ";
            out.append(effectiveMime);
            out += "; name=\"";
            out.append(safeName);
            out += "\"\r\nContent-Transfer-Encoding: base64\r\n";

            if (att.inlineDisposition)
            {
                out += "Content-Disposition: inline; filename=\"";
                out.append(safeName);
                out += "\"\r\n";
                if (!att.contentId.isEmpty())
                {
                    const String safeCid = SmtpDetail::sanitizeMimeParam(att.contentId, true);
                    out += "Content-ID: <";
                    out.append(safeCid);
                    out += ">\r\n";
                }
            }
            else
            {
                out += "Content-Disposition: attachment; filename=\"";
                out.append(safeName);
                out += "\"\r\n";
            }

            out += "\r\n";
            out += SmtpDetail::wrapBase64(att.data);
        }

        MailAddress sender;
        List<MailAddress> toList;
        List<MailAddress> ccList;
        List<MailAddress> bccList;
        String subj;
        String textBody;
        String htmlBody;
        List<MailAttachment> attachments;
    };

    /// @brief Reusable SMTP client supporting STARTTLS, Implicit TLS, AUTH, and MIME attachments.
    ///
    /// @code
    /// SmtpClient smtp;
    /// smtp.setHost("https://example.com");
    /// smtp.setPort(587);
    /// smtp.setEncryptionMode(SmtpClient::StartTls);
    /// @endcode
    class SmtpClient
    {
    public:
        enum EncryptionMode
        {
            None = 0,
            SslTls = 1,
            StartTls = 2
        };

        enum AuthMethod
        {
            AutoPassword = 0,
            XOAuth2 = 1
        };

        SmtpClient() = default;

        SmtpClient(String hostName, uint16 port = 587, EncryptionMode mode = StartTls)
            : host(std::move(hostName)), portNum(port), encMode(mode)
        {
        }

        void setHost(const String& hostName)
        {
            host = hostName;
        }

        String hostName() const noexcept
        {
            return host;
        }

        void setPort(uint16 port) noexcept
        {
            portNum = port;
        }

        uint16 port() const noexcept
        {
            return portNum;
        }

        void setEncryptionMode(EncryptionMode mode) noexcept
        {
            encMode = mode;
        }

        EncryptionMode encryptionMode() const noexcept
        {
            return encMode;
        }

        void setCredentials(const String& userName, const String& password)
        {
            user = userName;
            pass = password;
            authMode = AutoPassword;
        }

        void setOAuth2Credentials(const String& userName, const String& accessToken)
        {
            user = userName;
            pass = accessToken;
            authMode = XOAuth2;
        }

        AuthMethod authMethod() const noexcept
        {
            return authMode;
        }

        void setDefaultFrom(const String& email, const String& displayName = {})
        {
            defaultSender = MailAddress(email, displayName);
        }

        void setTimeout(int timeoutMs) noexcept
        {
            ioTimeoutMs = timeoutMs;
        }

        int timeout() const noexcept
        {
            return ioTimeoutMs;
        }

        void setVerifyPeer(bool verify) noexcept
        {
            verifyPeerCert = verify;
        }

        bool verifyPeer() const noexcept
        {
            return verifyPeerCert;
        }

        void setCaCertificates(StringView caFilePath)
        {
            caCertPath = String(caFilePath);
        }

        const String& caCertificates() const noexcept
        {
            return caCertPath;
        }

        void setAllowInsecureAuth(bool allow) noexcept
        {
            allowInsecureAuth = allow;
        }

        bool isInsecureAuthAllowed() const noexcept
        {
            return allowInsecureAuth;
        }

        void setCancelToken(CancelToken token) noexcept
        {
            cancelTok = std::move(token);
        }

        CancelToken cancelToken() const noexcept
        {
            return cancelTok;
        }

        bool isCanceled() const noexcept
        {
            return wasCanceled || cancelTok.isCanceled();
        }

        String errorString() const
        {
            return lastErrString;
        }

        int lastResponseCode() const noexcept
        {
            return lastCode;
        }

        bool send(const MailMessage& message)
        {
            lastCode = 0;
            lastErrString.clear();
            wasCanceled = false;

            if (checkCanceled())
                return false;

            const String fromAddr = message.from().address.trimmed();
            if (!SmtpDetail::isValidEmailAddress(fromAddr.view()))
            {
                lastErrString = "Invalid or empty sender address (From)";
                return false;
            }

            const StringList recipients = message.allEnvelopeRecipients();
            if (recipients.isEmpty())
            {
                lastErrString = "Recipient list is empty";
                return false;
            }
            for (const auto& rcpt : recipients)
            {
                if (!SmtpDetail::isValidEmailAddress(rcpt.view()))
                {
                    lastErrString = "Invalid recipient email address: " + rcpt;
                    return false;
                }
            }

            if (encMode == None && (!user.isEmpty() || !pass.isEmpty()) && !allowInsecureAuth)
            {
                lastErrString = "Refusing plaintext SMTP authentication over unencrypted connection (use "
                                "StartTls/SslTls or setAllowInsecureAuth(true))";
                return false;
            }

            if (host.trimmed().isEmpty() || portNum == 0)
            {
                lastErrString = "SMTP host or port is not configured";
                return false;
            }

#ifdef KITE_ENABLE_SSL
            auto socket = std::make_unique<SslSocket>();
            socket->setPeerVerifyMode(verifyPeerCert ? SslSocket::VerifyPeer : SslSocket::VerifyNone);
            socket->setServerName(host.trimmed());
            if (!caCertPath.isEmpty())
                socket->setCaCertificates(caCertPath);

            if (encMode == SslTls)
            {
                if (!socket->connectToHostEncrypted(host.trimmed(), portNum, ioTimeoutMs))
                {
                    lastErrString = socket->errorString();
                    return false;
                }
            }
            else
            {
                if (!socket->connectToHost(host.trimmed(), portNum, ioTimeoutMs))
                {
                    lastErrString = socket->errorString();
                    return false;
                }
            }
#else
            if (encMode != None)
            {
                lastErrString = "TLS/SSL support is disabled (KITE_ENABLE_SSL is OFF)";
                return false;
            }
            auto socket = std::make_unique<TcpSocket>();
            if (!socket->connectToHost(host.trimmed(), portNum, ioTimeoutMs))
            {
                lastErrString = socket->errorString();
                return false;
            }
#endif

            String ehloLines;
            if (!expectReply(*socket, 220, ehloLines))
                return false;

            if (!sendCommand(*socket, "EHLO localhost", 250, ehloLines))
                return false;

#ifdef KITE_ENABLE_SSL
            if (encMode == StartTls)
            {
                if (!sendCommand(*socket, "STARTTLS", 220, ehloLines))
                    return false;
                if (!socket->startClientEncryption(ioTimeoutMs))
                {
                    lastErrString = socket->errorString();
                    return false;
                }
                if (!sendCommand(*socket, "EHLO localhost", 250, ehloLines))
                    return false;
            }
#endif

            if (!user.isEmpty() || !pass.isEmpty())
            {
                if (!authenticate(*socket, ehloLines))
                    return false;
            }

            String reply;
            if (!sendCommand(*socket, "MAIL FROM:<" + fromAddr + ">", 250, reply))
                return false;

            for (const auto& rcpt : recipients)
            {
                if (!sendCommand(*socket, "RCPT TO:<" + rcpt + ">", 250, reply))
                    return false;
            }

            if (!sendCommand(*socket, "DATA", 354, reply))
                return false;

            if (checkCanceled())
                return false;

            const String stuffedBody = SmtpDetail::dotStuffSmtpBody(message.buildMimeMessage()) + ".\r\n";
            constexpr sizetype kWriteChunk = 32768;
            sizetype written = 0;
            while (written < stuffedBody.size())
            {
                if (checkCanceled())
                {
                    socket->disconnectFromHost();
                    return false;
                }
                const sizetype remaining = stuffedBody.size() - written;
                const sizetype chunk = remaining < kWriteChunk ? remaining : kWriteChunk;
                if (socket->write(stuffedBody.data() + written, chunk, ioTimeoutMs) < 0)
                {
                    lastErrString = socket->errorString();
                    return false;
                }
                written += chunk;
            }

            if (!expectReply(*socket, 250, reply))
                return false;

            String quitReply;
            sendCommand(*socket, "QUIT", 221, quitReply);
            socket->disconnectFromHost();
            return true;
        }

        // Compact send helper (recipients, subject, html, optional plain text, and list of inline image paths ->
        // cid:image_0...)
        bool send(
            const StringList& recipients,
            const String& subject,
            const String& html,
            const String& text = {},
            const StringList& inlineImages = {}
        )
        {
            MailMessage msg;
            if (!defaultSender.address.isEmpty())
                msg.setFrom(defaultSender);
            else if (!user.isEmpty())
                msg.setFrom(user);

            msg.setTo(recipients);
            msg.setSubject(subject);
            msg.setHtml(html);
            msg.setText(text);
            if (!inlineImages.isEmpty() && !msg.attachInlineImages(inlineImages))
            {
                lastErrString = "Failed to load one or more inline images";
                return false;
            }
            return send(msg);
        }

    private:
        bool checkCanceled()
        {
            if (cancelTok.isCanceled())
            {
                wasCanceled = true;
                lastErrString = "SMTP operation canceled";
                return true;
            }
            return false;
        }

        bool sendCommand(TcpSocket& socket, const String& command, int expectedCode, String& fullReply)
        {
            if (checkCanceled())
                return false;
            const String line = command + "\r\n";
            if (socket.write(line.data(), line.size(), ioTimeoutMs) < 0)
            {
                lastErrString = socket.errorString();
                return false;
            }
            return expectReply(socket, expectedCode, fullReply);
        }

        bool expectReply(TcpSocket& socket, int expectedCode, String& fullReply)
        {
            constexpr std::size_t kMaxSmtpReplyBytes = 64u * 1024u;
            fullReply.clear();
            while (true)
            {
                if (checkCanceled())
                    return false;
                const ByteArray rawLine = socket.readLine(4096, ioTimeoutMs);
                if (rawLine.isEmpty())
                {
                    if (checkCanceled())
                        return false;
                    lastErrString = socket.errorString().isEmpty()
                                        ? String("SMTP server closed connection or timed out")
                                        : socket.errorString();
                    return false;
                }

                const String line = rawLine.toString();
                if (fullReply.size() + line.size() > kMaxSmtpReplyBytes)
                {
                    lastErrString = "SMTP server response exceeded 64 KB safety limit";
                    return false;
                }
                fullReply += line;

                if (line.size() < 3 || !std::isdigit(static_cast<unsigned char>(line.at(0))) ||
                    !std::isdigit(static_cast<unsigned char>(line.at(1))) ||
                    !std::isdigit(static_cast<unsigned char>(line.at(2))))
                {
                    lastErrString = "Malformed SMTP response: " + line;
                    return false;
                }

                lastCode = line.left(3).toInt();
                const bool isContinuation = (line.size() >= 4 && line.at(3) == '-');
                if (!isContinuation)
                    break;
            }

            if (lastCode != expectedCode)
            {
                lastErrString = "SMTP error (expected " + String::number(expectedCode) + ", got " +
                                String::number(lastCode) + "): " + fullReply.trimmed();
                return false;
            }

            return true;
        }

        bool authenticate(TcpSocket& socket, const String& ehloCapabilities)
        {
            String reply;
            if (authMode == XOAuth2)
            {
                String rawAuth;
                rawAuth.reserve(user.size() + pass.size() + 24);
                rawAuth.append("user=");
                rawAuth.append(user);
                rawAuth.append('\x01');
                rawAuth.append("auth=Bearer ");
                rawAuth.append(pass);
                rawAuth.append("\x01\x01", 2);

                const String b64 = ByteArrayView(rawAuth).toBase64();
                volatile char* wipePtr = rawAuth.data();
                for (sizetype i = 0; i < rawAuth.size(); ++i)
                    wipePtr[i] = '\0';
                rawAuth.clear();

                if (!sendCommand(socket, "AUTH XOAUTH2 " + b64, 235, reply))
                {
                    if (lastCode == 334)
                    {
                        String errReply;
                        sendCommand(socket, "", 535, errReply);
                    }
                    return false;
                }
                return true;
            }

            const bool supportsLoginOnly =
                (ehloCapabilities.contains("AUTH") && !ehloCapabilities.contains("PLAIN") &&
                 ehloCapabilities.contains("LOGIN"));

            if (!supportsLoginOnly)
            {
                String rawAuth;
                rawAuth.append('\0');
                rawAuth.append(user);
                rawAuth.append('\0');
                rawAuth.append(pass);
                const String b64 = ByteArrayView(rawAuth).toBase64();
                volatile char* wipePtr = rawAuth.data();
                for (sizetype i = 0; i < rawAuth.size(); ++i)
                    wipePtr[i] = '\0';
                rawAuth.clear();
                return sendCommand(socket, "AUTH PLAIN " + b64, 235, reply);
            }

            if (!sendCommand(socket, "AUTH LOGIN", 334, reply))
                return false;

            const String userB64 = ByteArrayView(user).toBase64();
            if (!sendCommand(socket, userB64, 334, reply))
                return false;

            const String passB64 = ByteArrayView(pass).toBase64();
            return sendCommand(socket, passB64, 235, reply);
        }

        String host;
        uint16 portNum = 587;
        EncryptionMode encMode = StartTls;
        AuthMethod authMode = AutoPassword;
        String user;
        String pass;
        MailAddress defaultSender;
        String caCertPath;
        int ioTimeoutMs = 10000;
        bool verifyPeerCert = true;
        bool allowInsecureAuth = false;
        int lastCode = 0;
        String lastErrString;
        CancelToken cancelTok = CancelToken::none();
        bool wasCanceled = false;
    };

    struct SmtpHost
    {
        String value;

        explicit SmtpHost(String h) : value(std::move(h)) {}

        explicit SmtpHost(const char* h) : value(h ? h : "") {}
    };

    struct SmtpPort
    {
        uint16 value = 587;

        explicit constexpr SmtpPort(uint16 p) noexcept : value(p) {}
    };

    struct SmtpAuth
    {
        String username;
        String password;
        SmtpAuth() = default;

        SmtpAuth(String u, String p) : username(std::move(u)), password(std::move(p)) {}

        SmtpAuth(const char* u, const char* p) : username(u ? u : ""), password(p ? p : "") {}
    };

    struct SmtpOAuth2
    {
        String username;
        String accessToken;
        SmtpOAuth2() = default;

        SmtpOAuth2(String u, String token) : username(std::move(u)), accessToken(std::move(token)) {}

        SmtpOAuth2(const char* u, const char* token)
            : username(u ? u : ""), accessToken(token ? token : "")
        {
        }
    };

    struct From
    {
        MailAddress address;

        From(String email, String displayName = {}) : address(std::move(email), std::move(displayName)) {}

        From(const char* email, const char* displayName = nullptr) : address(email, displayName) {}

        explicit From(MailAddress addr) : address(std::move(addr)) {}
    };

    struct To
    {
        List<MailAddress> addresses;

        To(String email, String displayName = {})
        {
            addresses.emplace_back(std::move(email), std::move(displayName));
        }

        To(const char* email, const char* displayName = nullptr)
        {
            addresses.emplace_back(email, displayName);
        }

        explicit To(const StringList& emails)
        {
            for (const auto& e : emails)
                addresses.emplace_back(e);
        }

        To(std::initializer_list<String> emails)
        {
            for (const auto& e : emails)
                addresses.emplace_back(e);
        }
    };

    struct Cc
    {
        List<MailAddress> addresses;

        Cc(String email, String displayName = {})
        {
            addresses.emplace_back(std::move(email), std::move(displayName));
        }

        Cc(const char* email, const char* displayName = nullptr)
        {
            addresses.emplace_back(email, displayName);
        }

        explicit Cc(const StringList& emails)
        {
            for (const auto& e : emails)
                addresses.emplace_back(e);
        }
    };

    struct Bcc
    {
        List<MailAddress> addresses;

        Bcc(String email, String displayName = {})
        {
            addresses.emplace_back(std::move(email), std::move(displayName));
        }

        Bcc(const char* email, const char* displayName = nullptr)
        {
            addresses.emplace_back(email, displayName);
        }

        explicit Bcc(const StringList& emails)
        {
            for (const auto& e : emails)
                addresses.emplace_back(e);
        }
    };

    struct Subject
    {
        String value;

        explicit Subject(String s) : value(std::move(s)) {}

        explicit Subject(const char* s) : value(s ? s : "") {}
    };

    struct TextBody
    {
        String value;

        explicit TextBody(String s) : value(std::move(s)) {}

        explicit TextBody(const char* s) : value(s ? s : "") {}
    };

    struct HtmlBody
    {
        String value;

        explicit HtmlBody(String s) : value(std::move(s)) {}

        explicit HtmlBody(const char* s) : value(s ? s : "") {}
    };

    struct Attachment
    {
        String filePath;
        String fileName;
        ByteArray data;
        String mimeType;
        bool isMemoryData = false;

        explicit Attachment(String path, String mime = {})
            : filePath(std::move(path)), mimeType(std::move(mime)), isMemoryData(false)
        {
        }

        Attachment(String name, ByteArray bytes, String mime = {})
            : fileName(std::move(name)), data(std::move(bytes)), mimeType(std::move(mime)), isMemoryData(true)
        {
        }
    };

    using SmtpTimeout = Timeout;

    struct AllowInsecureAuth
    {
        bool allowed = true;

        explicit constexpr AllowInsecureAuth(bool allow = true) noexcept : allowed(allow) {}
    };

    struct SmtpCaCertificate
    {
        String filePath;

        explicit SmtpCaCertificate(String path) : filePath(std::move(path)) {}
    };

    struct MailResult
    {
        bool sent = false;
        bool canceled = false;
        int responseCode = 0;
        String errorString;

        bool ok() const noexcept
        {
            return sent;
        }

        explicit operator bool() const noexcept
        {
            return ok();
        }
    };

    namespace SmtpDetail
    {
        struct SendMailOptions
        {
            String host;
            uint16 port = 587;
            SmtpClient::EncryptionMode mode = SmtpClient::StartTls;
            SmtpClient::AuthMethod authMethod = SmtpClient::AutoPassword;
            String username;
            String password;
            int timeoutMs = 10000;
            bool verifyPeer = true;
            bool allowInsecureAuth = false;
            String caCertPath;
            MailMessage message;
            String attachmentError;
            CancelToken cancelToken = CancelToken::none();
        };

        inline void applyMailOption(SendMailOptions& opts, SmtpHost&& v)
        {
            opts.host = std::move(v.value);
        }

        inline void applyMailOption(SendMailOptions& opts, const SmtpHost& v)
        {
            opts.host = v.value;
        }

        inline void applyMailOption(SendMailOptions& opts, SmtpPort v) noexcept
        {
            opts.port = v.value;
        }

        inline void applyMailOption(SendMailOptions& opts, SmtpClient::EncryptionMode m) noexcept
        {
            opts.mode = m;
        }

        inline void applyMailOption(SendMailOptions& opts, SmtpAuth&& v)
        {
            opts.authMethod = SmtpClient::AutoPassword;
            opts.username = std::move(v.username);
            opts.password = std::move(v.password);
        }

        inline void applyMailOption(SendMailOptions& opts, const SmtpAuth& v)
        {
            opts.authMethod = SmtpClient::AutoPassword;
            opts.username = v.username;
            opts.password = v.password;
        }

        inline void applyMailOption(SendMailOptions& opts, SmtpOAuth2&& v)
        {
            opts.authMethod = SmtpClient::XOAuth2;
            opts.username = std::move(v.username);
            opts.password = std::move(v.accessToken);
        }

        inline void applyMailOption(SendMailOptions& opts, const SmtpOAuth2& v)
        {
            opts.authMethod = SmtpClient::XOAuth2;
            opts.username = v.username;
            opts.password = v.accessToken;
        }

        inline void applyMailOption(SendMailOptions& opts, From&& v)
        {
            opts.message.setFrom(std::move(v.address));
        }

        inline void applyMailOption(SendMailOptions& opts, const From& v)
        {
            opts.message.setFrom(v.address);
        }

        inline void applyMailOption(SendMailOptions& opts, const To& v)
        {
            for (const auto& a : v.addresses)
                opts.message.addTo(a.address, a.displayName);
        }

        inline void applyMailOption(SendMailOptions& opts, const Cc& v)
        {
            for (const auto& a : v.addresses)
                opts.message.addCc(a.address, a.displayName);
        }

        inline void applyMailOption(SendMailOptions& opts, const Bcc& v)
        {
            for (const auto& a : v.addresses)
                opts.message.addBcc(a.address, a.displayName);
        }

        inline void applyMailOption(SendMailOptions& opts, Subject&& v)
        {
            opts.message.setSubject(std::move(v.value));
        }

        inline void applyMailOption(SendMailOptions& opts, const Subject& v)
        {
            opts.message.setSubject(v.value);
        }

        inline void applyMailOption(SendMailOptions& opts, TextBody&& v)
        {
            opts.message.setText(std::move(v.value));
        }

        inline void applyMailOption(SendMailOptions& opts, const TextBody& v)
        {
            opts.message.setText(v.value);
        }

        inline void applyMailOption(SendMailOptions& opts, HtmlBody&& v)
        {
            opts.message.setHtml(std::move(v.value));
        }

        inline void applyMailOption(SendMailOptions& opts, const HtmlBody& v)
        {
            opts.message.setHtml(v.value);
        }

        inline void applyMailOption(SendMailOptions& opts, const Attachment& att)
        {
            if (att.isMemoryData)
            {
                opts.message.attachData(att.fileName, att.data, att.mimeType);
            }
            else if (!opts.message.attachFile(att.filePath, att.mimeType))
            {
                opts.attachmentError = "Cannot attach file: " + att.filePath;
            }
        }

        inline void applyMailOption(SendMailOptions& opts, Timeout v) noexcept
        {
            opts.timeoutMs = v.milliseconds;
        }

        inline void applyMailOption(SendMailOptions& opts, AllowInsecureAuth v) noexcept
        {
            opts.allowInsecureAuth = v.allowed;
        }

        inline void applyMailOption(SendMailOptions& opts, SmtpCaCertificate&& v)
        {
            opts.caCertPath = std::move(v.filePath);
        }

        inline void applyMailOption(SendMailOptions& opts, const SmtpCaCertificate& v)
        {
            opts.caCertPath = v.filePath;
        }

        inline void applyMailOption(SendMailOptions& opts, const CancelToken& token) noexcept
        {
            opts.cancelToken = token;
        }
    } // namespace SmtpDetail

    /// @brief Declaratively sends an email over SMTP/STARTTLS/TLS in a single function call.
    ///
    /// @code
    /// auto res = SendMail(SmtpHost{"localhost"}, SmtpPort{2525},
    ///                     From{"noreply@example.com"}, To{"user@example.com"},
    ///                     Subject{"Report"}, Attachment{"report.pdf"});
    /// @endcode
    template <typename... Opts> inline MailResult SendMail(Opts&&... opts)
    {
        SmtpDetail::SendMailOptions parsed;
        (SmtpDetail::applyMailOption(parsed, std::forward<Opts>(opts)), ...);

        MailResult res;
        if (parsed.cancelToken.isCanceled())
        {
            res.canceled = true;
            res.errorString = "SMTP operation canceled";
            return res;
        }

        if (!parsed.attachmentError.isEmpty())
        {
            res.errorString = parsed.attachmentError;
            return res;
        }

        SmtpClient client(parsed.host, parsed.port, parsed.mode);
        if (!parsed.username.isEmpty() || !parsed.password.isEmpty())
        {
            if (parsed.authMethod == SmtpClient::XOAuth2)
                client.setOAuth2Credentials(parsed.username, parsed.password);
            else
                client.setCredentials(parsed.username, parsed.password);
        }
        client.setTimeout(parsed.timeoutMs);
        client.setVerifyPeer(parsed.verifyPeer);
        if (!parsed.caCertPath.isEmpty())
            client.setCaCertificates(parsed.caCertPath);
        client.setAllowInsecureAuth(parsed.allowInsecureAuth);
        client.setCancelToken(parsed.cancelToken);

        res.sent = client.send(parsed.message);
        res.canceled = client.isCanceled();
        res.responseCode = client.lastResponseCode();
        res.errorString = client.errorString();
        return res;
    }
} // namespace Kite
