#pragma once

#include <Kite/Kite.h>
#include <cstdint>

struct DiscoveredCamera
{
    String ipAddress;
    uint16 port = 80;
    String xaddr;
    String hardwareName;
    StringList scopes;
};

class OnvifDiscovery
{
public:
    static List<DiscoveredCamera> discover(int timeoutMs = 1500, bool debugMode = false);

private:
    static String buildProbeXml();
    static String extractHardwareFromScopes(const StringList& scopes);
};
