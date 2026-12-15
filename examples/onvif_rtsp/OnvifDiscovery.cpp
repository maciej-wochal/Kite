#include "OnvifDiscovery.h"

#include <Kite/Kite.h>

List<DiscoveredCamera> OnvifDiscovery::discover(int timeoutMs, bool debugMode)
{
    List<DiscoveredCamera> cameras;
    Set<String> seenXAddrs;

    UdpSocket udp;
    if (not udp.bind(HostAddress::AnyIPv4, 0))
        return cameras;

    const String probeXml = buildProbeXml();
    const ByteArray probeBytes(probeXml.view());
    const HostAddress mcastAddr("239.255.255.250");

    if (debugMode)
        eprintln("[DEBUG] >>> WS-Discovery Probe (239.255.255.250:3702):\n{}", probeXml);

    udp.writeDatagram(probeBytes, mcastAddr, 3702);
    ElapsedTimer timer;
    timer.start();

    bool secondProbeSent = false;
    while (not timer.hasExpired(timeoutMs))
    {
        const int64 remaining = timeoutMs - timer.elapsed();
        if (remaining <= 0)
            break;

        const int waitStep = static_cast<int>(remaining > 120 ? 120 : remaining);
        if (udp.waitForReadyRead(waitStep))
        {
            while (udp.hasPendingDatagrams())
            {
                HostAddress sender;
                uint16 senderPort = 0;
                const ByteArray datagram = udp.readDatagram(sender, senderPort);
                if (datagram.isEmpty())
                    continue;

                const String xmlText = datagram.toString();
                if (debugMode)
                    eprintln("[DEBUG] <<< WS-Discovery Response from {}:{}\n{}", sender.toString(), senderPort, xmlText);

                SoapEnvelope resp = SoapEnvelope::fromXml(xmlText);
                if (not resp.isValid() or not resp.body())
                    continue;

                for (const XmlElement* match : resp.body()->findAll("ProbeMatch"))
                {
                    const StringList xaddrList = match->findText("XAddrs").trimmed().split(' ', String::SkipEmptyParts);
                    String chosenXAddr;
                    for (const auto& candidate : xaddrList)
                    {
                        chosenXAddr = candidate;
                        if (candidate.startsWith("http://"))
                            break;
                    }

                    if (chosenXAddr.isEmpty() or seenXAddrs.count(chosenXAddr) > 0)
                        continue;
                    seenXAddrs.insert(chosenXAddr);

                    const Url endpoint(chosenXAddr);
                    DiscoveredCamera cam;
                    cam.xaddr = chosenXAddr;
                    cam.ipAddress = endpoint.host().isEmpty() ? sender.toString() : endpoint.host();
                    cam.port = static_cast<uint16>(endpoint.port(80));
                    cam.scopes = match->findText("Scopes").trimmed().split(' ', String::SkipEmptyParts);
                    cam.hardwareName = extractHardwareFromScopes(cam.scopes);
                    cameras.push_back(std::move(cam));
                }
            }
        }

        if (not secondProbeSent and timer.elapsed() >= 150)
        {
            udp.writeDatagram(probeBytes, mcastAddr, 3702);
            secondProbeSent = true;
        }
    }

    return cameras;
}

String OnvifDiscovery::buildProbeXml()
{
    SoapEnvelope env(SoapEnvelope::Soap12, "s");
    env.addNamespace(
        "a",
        "http:"
        "//schemas.xmlsoap.org/ws/2004/08/addressing"
    );
    env.addNamespace(
        "d",
        "http:"
        "//schemas.xmlsoap.org/ws/2005/04/discovery"
    );
    env.addNamespace(
        "dn",
        "http:"
        "//www.onvif.org/ver10/network/wsdl"
    );

    XmlElement& hdr = env.ensureHeader();
    XmlElement action(
        "a:Action",
        "http:"
        "//schemas.xmlsoap.org/ws/2005/04/discovery/Probe"
    );
    action.setAttribute("s:mustUnderstand", "1");
    hdr.addChild(std::move(action));
    hdr.addChild("a:MessageID", "urn:uuid:" + Uuid::createUuid().toString());
    hdr.addChild("a:To", "urn:schemas-xmlsoap-org:ws:2005:04:discovery");

    XmlElement probe("d:Probe");
    probe.addChild("d:Types", "dn:NetworkVideoTransmitter");
    env.addBodyElement(std::move(probe));

    return env.toXml(XmlDocument::Compact, true);
}

String OnvifDiscovery::extractHardwareFromScopes(const StringList& scopes)
{
    String name;
    String hardware;
    for (const auto& sc : scopes)
    {
        const StringView sv(sc);
        if (const auto pos = sv.indexOf("/name/"); pos != StringView::npos)
            name = Url::percentDecode(sv.sliced(pos + 6), false);
        else if (const auto posHw = sv.indexOf("/hardware/"); posHw != StringView::npos)
            hardware = Url::percentDecode(sv.sliced(posHw + 10), false);
    }
    if (not name.isEmpty() and not hardware.isEmpty() and name != hardware)
        return name + " (" + hardware + ")";
    return not name.isEmpty() ? name : hardware;
}
