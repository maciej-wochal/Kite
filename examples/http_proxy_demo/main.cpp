#include <Kite/Kite.h>

namespace
{
    int runBuiltInLocalProxyDemo()
    {
        println("No --proxy specified — running local demo with an embedded Proxy server...");

        TcpServer proxyServer;
        if (not proxyServer.listen(HostAddress::LocalHost, 0))
        {
            eprintln("Failed to start local proxy server.");
            return 1;
        }
        const uint16 proxyPort = proxyServer.serverPort();

        auto worker = Thread::create(
            [&](Thread&)
            {
                if (proxyServer.waitForNewConnection(3000))
                {
                    if (auto client = proxyServer.nextPendingConnection())
                    {
                        const ByteArray rawReq = client->read(4096, 2000);
                        println(
                            "\n--- Proxy received request ---\n{}\n------------------------------",
                            rawReq.toString().trimmed()
                        );

                        const String body = R"({"origin":"127.0.0.1","proxied":true})";
                        const String reply = format(
                            "HTTP/1.1 200 OK\r\n"
                            "Content-Type: application/json\r\n"
                            "Content-Length: {}\r\n"
                            "Connection: close\r\n\r\n{}",
                            body.size(),
                            body
                        );
                        client->write(reply.view(), 2000);
                        client->disconnectFromHost();
                    }
                }
            }
        );
        worker->start();

        const String proxyUrl = format("http://127.0.0.1:{}", proxyPort);
        const auto res = Get(
            Url{"http://httpbin.org"}, Proxy{proxyUrl, "demo_user", "demo_pass"}, Timeout{3000}
        );

        worker->wait();
        proxyServer.close();

        if (not res.ok())
        {
            eprintln("Proxy request error: {}", res.errorMessage);
            return 1;
        }

        println("Status: {} ({} ms)", res.statusCode, res.elapsed);
        println("Response: {}", res.text);
        return 0;
    }
} // namespace

int main(int argc, char** argv)
{
    CommandLineParser cli;
    cli.setApplicationDescription(
        "Example demonstrating HTTP and HTTPS requests routed through a Proxy server (mitmproxy, tinyproxy, Squid)."
    );
    cli.addHelpOption();
    cli.option("-p,--proxy", "Proxy server URL (e.g. http://127.0.0.1:8080).");
    cli.option("-u,--user", "Proxy username.");
    cli.option("-w,--pass", "Proxy password.");
    cli.flag("-s,--system-proxy", "Use HTTP_PROXY / HTTPS_PROXY environment variables.");
    cli.flag("-k,--insecure", "Disable TLS certificate verification (useful for mitmproxy).");
    cli.option("-t,--timeout", "Request timeout in milliseconds (default: 5000).", "5000");
    cli.addPositionalArgument("url", "Target URL (default: https://httpbin.org).", "[url]");

    if (not cli.parse(argc, argv))
        return 1;

    const bool hasExplicitProxy = cli.isSet("proxy");
    const bool useSystemProxy = cli.boolValue("system-proxy");

    if (not hasExplicitProxy and not useSystemProxy)
        return runBuiltInLocalProxyDemo();

    const StringList posArgs = cli.positionalArguments();
    const String targetUrl = posArgs.isEmpty() ? String("https://httpbin.org") : posArgs.first();
    const int timeoutMs = cli.intValue("timeout", 5000);
    const bool verifySsl = not cli.boolValue("insecure");

    if (useSystemProxy)
    {
        HttpClient::setUseSystemProxy(true);
        println("System proxy mode (HTTP_PROXY / HTTPS_PROXY) enabled.");
    }

    ClientResponse res =
        hasExplicitProxy ? Get(
                               Url{targetUrl},
                               Proxy{cli.value("proxy"), cli.value("user"), cli.value("pass")},
                               VerifySsl{verifySsl},
                               Timeout{timeoutMs > 0 ? timeoutMs : 5000}
                           )
                         : Get(Url{targetUrl}, VerifySsl{verifySsl}, Timeout{timeoutMs > 0 ? timeoutMs : 5000});

    if (not res.ok())
    {
        eprintln("Request failed ({}): {}", res.statusCode, res.errorMessage);
        return 1;
    }

    println(
        "Success! HTTP {} ({} ms, received {} bytes, Content-Type: {})",
        res.statusCode,
        res.elapsed,
        res.downloadedBytes,
        res.header("Content-Type", "none")
    );
    println("Response body:\n{}", res.text);
    return 0;
}
