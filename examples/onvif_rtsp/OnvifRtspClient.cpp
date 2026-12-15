#include "OnvifRtspClient.h"

#include <Kite/Kite.h>

OnvifRtspClient::OnvifRtspClient(String host, uint16 port, String user, String pass)
    : username(std::move(user)), password(std::move(pass))
{
    Url base;
    base.setScheme("http");
    base.setHost(host);
    base.setPort(port);
    session.setBaseUrl(std::move(base));
    session.setTimeout(4000);
    if (not username.isEmpty())
        session.setAuthentication(Authentication{username, password, AuthType::Digest});
}

SoapEnvelope OnvifRtspClient::sendSoap(const String& path, const SoapEnvelope& envelope, const String& action)
{
    lastErr.clear();
    const String xmlBody = envelope.toXml(XmlDocument::Compact, true);
    const String ctype = envelope.contentType(action);

    if (debugMode)
        eprintln("[DEBUG] >>> POST {} ({})\n{}", path, ctype, xmlBody);

    const ClientResponse resp = session.post(path, Body{xmlBody, ctype});
    if (resp.error)
    {
        lastErr = "HTTP error: " + resp.errorMessage;
        return SoapEnvelope();
    }

    if (debugMode)
        eprintln("[DEBUG] <<< HTTP {} ({} B)\n{}", resp.statusCode, resp.body.size(), resp.text);

    if (resp.text.isEmpty())
    {
        lastErr = "Empty HTTP response (status " + String::number(resp.statusCode) + ")";
        return SoapEnvelope();
    }

    XmlParseError xmlErr;
    SoapEnvelope parsed = SoapEnvelope::fromXml(resp.text, xmlErr);
    if (xmlErr)
    {
        lastErr = "XML response parse error: " + xmlErr.message;
        return SoapEnvelope();
    }
    return parsed;
}

List<RtspStreamInfo> OnvifRtspClient::fetchRtspStreams(bool usePasswordDigest)
{
    lastErr.clear();

    const int64 clockOffset = fetchClockOffsetSeconds();
    const String mediaPath = resolveMediaServicePath(false, clockOffset);
    const String nsMedia("http:"
                         "//www.onvif.org/ver10/media/wsdl");

    auto sendGetProfiles = [&](bool digestMode) -> SoapEnvelope
    {
        SoapEnvelope profReq(SoapEnvelope::Soap12, "s");
        profReq.addNamespace("trt", nsMedia);
        if (not username.isEmpty())
            profReq.addWsSecurity(username, password, digestMode, clockOffset);
        profReq.addBodyElement("trt:GetProfiles");
        return sendSoap(mediaPath, profReq, nsMedia + "/GetProfiles");
    };

    bool activeDigest = usePasswordDigest;
    SoapEnvelope profResp = sendGetProfiles(activeDigest);
    if (not profResp.isValid())
        return {};

    if (profResp.hasFault() and activeDigest and not username.isEmpty() and
        profResp.faultCode().toLower().contains("notauthorized"))
    {
        activeDigest = false;
        profResp = sendGetProfiles(false);
        if (not profResp.isValid())
            return {};
    }

    if (profResp.hasFault())
    {
        lastErr = "SOAP Fault (GetProfiles): " + profResp.faultCode() + " - " + profResp.faultReason();
        return {};
    }

    List<RtspStreamInfo> results;
    for (const XmlElement* prof : profResp.body()->findAll("Profiles"))
    {
        const String token = prof->attribute("token");
        if (token.isEmpty())
            continue;

        const String uri = fetchProfileStreamUri(mediaPath, token, activeDigest, clockOffset);
        if (not uri.isEmpty())
        {
            RtspStreamInfo info;
            info.profileToken = token;
            info.profileName = prof->findText("Name", token);
            info.rtspUri = injectCredentialsIfMissing(uri);
            results.push_back(std::move(info));
        }
    }

    return results;
}

int64 OnvifRtspClient::fetchClockOffsetSeconds()
{
    const String nsDevice("http:"
                          "//www.onvif.org/ver10/device/wsdl");

    SoapEnvelope req(SoapEnvelope::Soap12, "s");
    req.addNamespace("tds", nsDevice);
    req.addBodyElement("tds:GetSystemDateAndTime");

    const SoapEnvelope resp = sendSoap("/onvif/device_service", req, nsDevice + "/GetSystemDateAndTime");
    if (not resp.isValid() or resp.hasFault())
        return 0;

    const XmlElement* utc = resp.body()->findFirst("UTCDateTime");
    const XmlElement* dtNode = utc ? utc : resp.body()->findFirst("LocalDateTime");
    if (not dtNode)
        return 0;

    const XmlElement* dateEl = dtNode->firstChild("Date");
    const XmlElement* timeEl = dtNode->firstChild("Time");
    if (not dateEl or not timeEl)
        return 0;

    const int year = dateEl->findText("Year").toInt();
    const int month = dateEl->findText("Month").toInt();
    const int day = dateEl->findText("Day").toInt();
    const int hour = timeEl->findText("Hour").toInt();
    const int min = timeEl->findText("Minute").toInt();
    const int sec = timeEl->findText("Second").toInt();

    const DateTime camDt = utc ? DateTime::fromUtcComponents(year, month, day, hour, min, sec)
                               : DateTime::fromComponents(year, month, day, hour, min, sec);

    return camDt.isValid() ? (camDt.toUnixTimestamp() - DateTime::now().toUnixTimestamp()) : 0;
}

String OnvifRtspClient::resolveMediaServicePath(bool usePasswordDigest, int64 clockOffset)
{
    const String nsDevice("http:"
                          "//www.onvif.org/ver10/device/wsdl");

    SoapEnvelope capReq(SoapEnvelope::Soap12, "s");
    capReq.addNamespace("tds", nsDevice);
    if (usePasswordDigest and not username.isEmpty())
        capReq.addWsSecurity(username, password, true, clockOffset);

    XmlElement getCap("tds:GetCapabilities");
    getCap.addChild("tds:Category", "Media");
    capReq.addBodyElement(std::move(getCap));

    const SoapEnvelope capResp = sendSoap("/onvif/device_service", capReq, nsDevice + "/GetCapabilities");
    if (capResp.isValid() and not capResp.hasFault())
    {
        if (const XmlElement* mediaEl = capResp.body()->findFirst("Media"))
        {
            const Url mediaUrl(mediaEl->findText("XAddr"));
            if (mediaUrl.isValid() and not mediaUrl.path().isEmpty())
                return mediaUrl.pathWithQuery();
        }
    }
    return "/onvif/device_service";
}

String OnvifRtspClient::fetchProfileStreamUri(
    const String& mediaPath, const String& profileToken, bool usePasswordDigest, int64 clockOffset
)
{
    const String nsMedia("http:"
                         "//www.onvif.org/ver10/media/wsdl");
    const String nsSchema("http:"
                          "//www.onvif.org/ver10/schema");

    SoapEnvelope uriReq(SoapEnvelope::Soap12, "s");
    uriReq.addNamespace("trt", nsMedia);
    uriReq.addNamespace("tt", nsSchema);
    if (not username.isEmpty())
        uriReq.addWsSecurity(username, password, usePasswordDigest, clockOffset);

    XmlElement getUri("trt:GetStreamUri");
    XmlElement setup("trt:StreamSetup");
    setup.addChild("tt:Stream", "RTP-Unicast");
    XmlElement tr("tt:Transport");
    tr.addChild("tt:Protocol", "RTSP");
    setup.addChild(std::move(tr));
    getUri.addChild(std::move(setup));
    getUri.addChild("trt:ProfileToken", profileToken);
    uriReq.addBodyElement(std::move(getUri));

    const SoapEnvelope uriResp = sendSoap(mediaPath, uriReq, nsMedia + "/GetStreamUri");
    if (not uriResp.isValid() or uriResp.hasFault())
        return {};
    return uriResp.body()->findText("Uri");
}

String OnvifRtspClient::injectCredentialsIfMissing(const String& uri) const
{
    if (username.isEmpty())
        return uri;
    Url parsed(uri);
    if (not parsed.isValid() or parsed.scheme() != "rtsp" or not parsed.userName().isEmpty())
        return uri;
    parsed.setUserName(username);
    parsed.setPassword(password);
    return parsed.toString();
}
