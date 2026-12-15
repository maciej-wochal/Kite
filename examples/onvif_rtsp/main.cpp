#include "OnvifDiscovery.h"
#include "OnvifRtspClient.h"

#include <Kite/Kite.h>

int main(int argc, char** argv)
{
    CommandLineParser cli;
    cli.setApplicationDescription("ONVIF camera scanner (WS-Discovery) and RTSP stream URI client.");
    cli.addHelpOption();
    cli.flag("-d,--discover", "Discover ONVIF cameras on the local network.");
    cli.option("-t,--timeout", "WS-Discovery timeout in ms.", "1500");
    cli.flag("--text", "Use WS-Security PasswordText instead of PasswordDigest.");
    cli.flag("--debug", "Enable verbose SOAP/RTSP packet logging.");
    cli.addPositionalArgument("host", "ONVIF camera IP address or hostname.", "[host]");
    cli.addPositionalArgument("port", "ONVIF service port (default: 80).", "[port]");
    cli.addPositionalArgument("user", "Camera username.", "[user]");
    cli.addPositionalArgument("password", "Camera password.", "[password]");

    if (not cli.parse(argc, argv))
        return 1;

    const bool debugMode = cli.boolValue("debug");
    const StringList posArgs = cli.positionalArguments();

    if (posArgs.isEmpty() or cli.boolValue("discover"))
    {
        int timeoutMs = cli.intValue("timeout", 1500);
        if (timeoutMs < 200)
            timeoutMs = 1500;

        // Backward-compatible invocation: OnvifRtspExample 2000
        if (posArgs.size() == 1 and posArgs.first().toInt() >= 200)
            timeoutMs = posArgs.first().toInt();

        println("Scanning local network (WS-Discovery, {} ms, locale: {})...", timeoutMs, Locale::system().name());
        const auto cameras = OnvifDiscovery::discover(timeoutMs, debugMode);
        if (cameras.empty())
        {
            println("No ONVIF cameras found on the local network.");
            println("\n{}", cli.helpText());
            return 0;
        }

        println("Cameras found: {}", cameras.size());
        for (uint i = 0; i < cameras.size(); ++i)
        {
            const auto& cam = cameras.at(i);
            const String label = cam.hardwareName.isEmpty() ? String("ONVIF Camera") : cam.hardwareName;
            println("  {}. {} -> {}:{} ({})", i + 1, label, cam.ipAddress, cam.port, cam.xaddr);
        }
        println("\nTo fetch RTSP stream URIs, run:");
        println("  {} {} {} <username> <password>", argv[0], cameras.front().ipAddress, cameras.front().port);
        return 0;
    }

    const String host = posArgs.at(0);
    const uint16 port = posArgs.size() >= 2 ? static_cast<uint16>(posArgs.at(1).toInt()) : 80;
    const String user = posArgs.size() >= 3 ? posArgs.at(2) : String();
    const String pass = posArgs.size() >= 4 ? posArgs.at(3) : String();
    const bool useDigest = not cli.boolValue("text");

    OnvifRtspClient client(host, port, user, pass);
    client.setDebug(debugMode);
    const auto streams = client.fetchRtspStreams(useDigest);

    if (streams.empty())
    {
        eprintln("Failed to fetch streams from {}:{}: {}", host, port, client.errorString());
        return 1;
    }

    for (const auto& s : streams)
        println("Profile [{}] ({}): {}", s.profileToken, s.profileName, s.rtspUri);

    return 0;
}
