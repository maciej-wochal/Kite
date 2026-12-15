#pragma once

#include <Kite/Kite.h>
#include <Kite/HttpClient.h>
#include <Kite/Xml.h>
#include <cstdint>

struct RtspStreamInfo
{
    String profileToken;
    String profileName;
    String rtspUri;
};

class OnvifRtspClient
{
public:
    OnvifRtspClient(String host, uint16 port = 80, String user = {}, String pass = {});

    void setDebug(bool enabled) noexcept
    {
        debugMode = enabled;
    }

    List<RtspStreamInfo> fetchRtspStreams(bool usePasswordDigest = true);

    String errorString() const
    {
        return lastErr;
    }

private:
    SoapEnvelope sendSoap(const String& path, const SoapEnvelope& envelope, const String& action);
    int64 fetchClockOffsetSeconds();
    String resolveMediaServicePath(bool usePasswordDigest, int64 clockOffset);
    String fetchProfileStreamUri(
        const String& mediaPath, const String& profileToken, bool usePasswordDigest, int64 clockOffset
    );
    String injectCredentialsIfMissing(const String& uri) const;

    HttpSession session;
    String username;
    String password;
    String lastErr;
    bool debugMode = false;
};
