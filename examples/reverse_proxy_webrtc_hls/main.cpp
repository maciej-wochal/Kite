#include <Kite/Kite.h>

#if defined(__linux__) && defined(__GLIBC__)
#    include <malloc.h>
#endif

namespace
{
    struct MemSnapshot
    {
        int64 rssKb = 0;
        int64 threads = 0;
        std::size_t heapUsedKb = 0;
        std::size_t heapFreeKb = 0;
        std::size_t tunnels = 0;
    };

    MemSnapshot readMemSnapshot(const HttpProxy& proxy)
    {
        MemSnapshot snap;
        snap.tunnels = proxy.activeTunnelCount();
#if defined(__linux__)
        const String status = File::readText("/proc/self/status");
        for (const auto& line : status.split('\n'))
        {
            if (line.startsWith("VmRSS:"))
                snap.rssKb = String(line.mid(6).trimmed().view().splitOnce(' ').first).trimmed().toLongLong();
            else if (line.startsWith("Threads:"))
                snap.threads = line.mid(8).trimmed().toLongLong();
        }
#    if defined(__GLIBC__)
        const struct mallinfo2 mi = ::mallinfo2();
        snap.heapUsedKb = mi.uordblks / 1024u;
        snap.heapFreeKb = mi.fordblks / 1024u;
#    endif
#endif
        return snap;
    }
} // namespace

int main(int argc, char** argv)
{
    CommandLineParser cli;
    cli.setApplicationDescription("Kite full nginx replacement: static root + /index.html, /api/, /webrtc/, /hls/, /player/.");
    cli.addHelpOption();
    cli.option("-c,--config", "Optional path to kite-edge.conf (enables FileSystemWatcher auto-reload + SIGHUP/systemctl reload).", "");
    cli.option("--test-config", "Validate the specified configuration file (syntax, includes, TLS paths) and exit (0 = ok, 1 = error).", "");
    cli.option("--test-include", "Validate a staged include .tmp file in context of --config and --target-include, then exit.", "");
    cli.option("--target-include", "Target include file path being replaced when using --test-include.", "");
    cli.flag("--no-auto-reload", "Disable automatic FileSystemWatcher reload (reload only via SIGHUP / systemctl reload).");
    cli.option("-p,--port", "Public HTTP listen port (default: 40000).", "40000");
    cli.option("--ssl-port", "Public HTTPS listen port when --ssl-cert and --ssl-key are set (default: 40443).", "40443");
    cli.option("--ssl-cert", "Path to PEM certificate chain (e.g. Certbot fullchain.pem).", "");
    cli.option("--ssl-key", "Path to PEM private key (e.g. Certbot privkey.pem).", "");
    cli.flag("--redirect-http-to-https", "Redirect all HTTP requests with 301 to https://$host$request_uri.");
    cli.option("-t,--threads", "Worker thread pool size (default: 64).", "64");
    cli.option("-r,--root", "Static web root directory (default: /var/www/html).", "/var/www/html");
    cli.option("--app-upstream", "Upstream for /index.html and /api/ (default: http://127.0.0.1:8080).", "http://127.0.0.1:8080");
    cli.option("--webrtc-upstream", "Upstream for /webrtc/ (default: http://127.0.0.1:8889).", "http://127.0.0.1:8889");
    cli.option("--hls-upstream", "Upstream for /hls/ (default: http://127.0.0.1:8888).", "http://127.0.0.1:8888");
    cli.option("--player-upstream", "Upstream for /player/ (default: http://127.0.0.1:9996).", "http://127.0.0.1:9996");

    if (not cli.parse(argc, argv))
        return 1;

    const String testIncludePath = cli.value("test-include");
    if (not testIncludePath.isEmpty())
    {
        const String mainCfg = cli.value("config");
        const String targetInc = cli.value("target-include");
        if (mainCfg.isEmpty() or targetInc.isEmpty())
        {
            eprintln("kite-edge: --test-include requires --config <main.conf> and --target-include <target.conf>");
            return 1;
        }
        String err;
        if (not WebServerConfig::validateIncludeFile(mainCfg, targetInc, testIncludePath, &err))
        {
            eprintln("kite-edge: include snippet {} test failed: {}", testIncludePath, err);
            return 1;
        }
        println("kite-edge: include snippet {} test is ok", testIncludePath);
        return 0;
    }

    const String testConfigPath = cli.value("test-config");
    if (not testConfigPath.isEmpty())
    {
        String err;
        if (not WebServerConfig::validateFile(testConfigPath, &err))
        {
            eprintln("kite-edge: configuration file {} test failed: {}", testConfigPath, err);
            return 1;
        }
        println("kite-edge: configuration file {} syntax is ok", testConfigPath);
        return 0;
    }

    const String configPath = cli.value("config");
    if (not configPath.isEmpty())
    {
        const bool enableWatcher = not cli.isSet("no-auto-reload");
        WebServerConfig probeCfg;
        if (not probeCfg.loadFromFile(configPath))
        {
            eprintln("Failed to parse {}: {}", configPath, probeCfg.errorString());
            return 1;
        }
        if (probeCfg.servers.isEmpty())
        {
            eprintln("No 'server {{ ... }}' blocks found in {}", configPath);
            return 1;
        }

        const int64 rawThreads = cli.intValue("threads", 64);
        const sizetype threadCount = static_cast<sizetype>(rawThreads > 0 ? rawThreads : 1);
        const bool hasPortOverride = cli.isSet("port");
        const uint16 overridePort = static_cast<uint16>(cli.intValue("port", 40000));

        List<uint16> boundPorts;
        List<std::unique_ptr<WebServer>> edges;
        for (sizetype idx = 0; idx < probeCfg.servers.size(); ++idx)
        {
            const auto& srvCfg = probeCfg.servers[idx];
            bool wantsSsl = false;
            uint16 bindPort = hasPortOverride ? overridePort : 80;
            if (not srvCfg.listens.isEmpty())
            {
                wantsSsl = srvCfg.listens[0].ssl;
                if (not hasPortOverride)
                    bindPort = srvCfg.listens[0].port;
            }
            if (boundPorts.contains(bindPort))
                continue;
            boundPorts.append(bindPort);

            auto edge = std::make_unique<WebServer>();
            edge->httpServer().setThreadPoolSize(threadCount);
            edge->onReloaded([bindPort, configPath](bool ok, const String& err) {
                if (ok)
                    println("[reload] listener :{} reloaded all vhosts from {} & TLS SNI certificates", bindPort, configPath);
                else
                    eprintln("[reload] listener :{} failed (keeping active config): {}", bindPort, err);
            });
            if (not edge->loadAllFromFile(configPath))
            {
                eprintln("Failed to apply vhosts from {}: {}", configPath, edge->errorString());
                return 1;
            }
            if (enableWatcher)
                edge->enableAutoReload(true, 150);
            edge->enableSignalReload(true);

            String defaultCert = srvCfg.sslCertificate;
            String defaultKey = srvCfg.sslCertificateKey;
            if (wantsSsl and (defaultCert.isEmpty() or defaultKey.isEmpty()))
            {
                for (const auto& s : edge->configuration().servers)
                {
                    if (not s.sslCertificate.isEmpty() and not s.sslCertificateKey.isEmpty())
                    {
                        defaultCert = s.sslCertificate;
                        defaultKey = s.sslCertificateKey;
                        break;
                    }
                }
            }

            if (wantsSsl and not defaultCert.isEmpty() and not defaultKey.isEmpty())
            {
                if (not edge->listenSsl(HostAddress::Any, bindPort, defaultCert, defaultKey))
                {
                    eprintln("Failed to listen HTTPS on port {}: {}", bindPort, edge->httpServer().errorString());
                    return 1;
                }
                println("Kite Edge Server listening on https://0.0.0.0:{} (SNI + server_name vhosts)", edge->serverPort());
            }
            else
            {
                if (not edge->listen(HostAddress::Any, bindPort))
                {
                    eprintln("Failed to listen HTTP on port {}: {}", bindPort, edge->httpServer().errorString());
                    return 1;
                }
                println("Kite Edge Server listening on http://0.0.0.0:{} (server_name vhosts)", edge->serverPort());
            }
            edges.append(std::move(edge));
        }

        println(
            "FileSystemWatcher auto-reload: {}, SIGHUP (systemctl reload): on for {}",
            enableWatcher ? "on" : "off",
            configPath
        );
        while (not edges.isEmpty() and edges[0]->httpServer().isListening())
            Thread::msleep(250);
        return 0;
    }

    const uint16 listenPort = static_cast<uint16>(cli.intValue("port", 40000));
    const uint16 sslPort = static_cast<uint16>(cli.intValue("ssl-port", 40443));
    const String sslCert = cli.value("ssl-cert");
    const String sslKey = cli.value("ssl-key");
    const bool hasSsl = not sslCert.isEmpty() and not sslKey.isEmpty();
    const bool redirectToHttps = hasSsl and cli.isSet("redirect-http-to-https");

    const int64 rawThreads = cli.intValue("threads", 64);
    const sizetype threadCount = static_cast<sizetype>(rawThreads > 0 ? rawThreads : 1);
    String webRoot = cli.value("root");
    while (webRoot.size() > 1 and webRoot.endsWith("/"))
        webRoot = webRoot.left(webRoot.size() - 1);

    HttpServer server;
    server.setThreadPoolSize(threadCount);

    HttpServer httpsServer;
    httpsServer.setThreadPoolSize(threadCount);

    HttpProxy proxy;

    // 1. location /index.html { proxy_pass http://127.0.0.1:8080; }
    // 2. location /api/       { proxy_pass http://127.0.0.1:8080; }
    ProxyOptions keepPrefixOpts;
    keepPrefixOpts.stripPrefix = false;
    keepPrefixOpts.rewriteLocationRedirects = false;
    proxy.route("/index.html", cli.value("app-upstream"), keepPrefixOpts);
    proxy.route("/api/*", cli.value("app-upstream"), keepPrefixOpts);

    // 3. location /webrtc/ { proxy_pass http://127.0.0.1:8889/; proxy_redirect / /webrtc/; }
    // 4. location /hls/    { proxy_pass http://127.0.0.1:8888/; proxy_redirect / /hls/; }
    ProxyOptions stripAndRedirectOpts;
    stripAndRedirectOpts.stripPrefix = true;
    stripAndRedirectOpts.rewriteLocationRedirects = true;
    proxy.route("/webrtc/*", cli.value("webrtc-upstream"), stripAndRedirectOpts);
    proxy.route("/hls/*", cli.value("hls-upstream"), stripAndRedirectOpts);

    // 5. location /player/ { proxy_pass http://127.0.0.1:9996/; }
    ProxyOptions stripOnlyOpts;
    stripOnlyOpts.stripPrefix = true;
    stripOnlyOpts.rewriteLocationRedirects = false;
    proxy.route("/player/*", cli.value("player-upstream"), stripOnlyOpts);

    proxy.setAccessLogger([](const String& method, const String& clientPath, const String& upstreamTarget, int status)
    {
        println("[proxy] {} {} -> {} [HTTP {}]", method, clientPath, upstreamTarget, status);
    });

    auto staticRawFallback = [webRoot](const HttpRequest& req, TcpSocket& socket)
    {
        HttpServer::serveStaticDirectory(req, socket, webRoot);
    };

    if (hasSsl)
    {
        proxy.attachTo(httpsServer);
        httpsServer.setRawNotFoundHandler(staticRawFallback);
        if (not httpsServer.listenSsl(HostAddress::Any, sslPort, sslCert, sslKey))
        {
            eprintln("Failed to listen HTTPS on port {}: {}", sslPort, httpsServer.errorString());
            return 1;
        }
    }

    if (redirectToHttps)
    {
        server.setNotFoundHandler([sslPort](const HttpRequest& req) -> HttpResponse
        {
            String host = req.header("Host");
            if (host.isEmpty())
                host = "localhost";
            const auto colonCut = host.view().splitOnce(':');
            const String hostOnly = colonCut ? String(colonCut.first) : host;
            const String portSuffix = (sslPort == 443) ? String() : (":" + String::number(sslPort));

            HttpResponse resp(301, "Moved Permanently");
            resp.setHeader("Location", "https://" + hostOnly + portSuffix + req.rawTarget());
            return resp;
        });
    }
    else
    {
        proxy.attachTo(server);
        server.setRawNotFoundHandler(staticRawFallback);
    }

    if (not server.listen(HostAddress::Any, listenPort))
    {
        eprintln("Failed to listen on port {}: {}", listenPort, server.errorString());
        return 1;
    }

    println(
        "Kite Edge Server listening on http://0.0.0.0:{} (threads: {}, redirect_https: {})",
        server.serverPort(), threadCount, redirectToHttps ? "on" : "off"
    );
    if (hasSsl)
        println("Kite Edge Server listening on https://0.0.0:{}", httpsServer.serverPort());
    println("  root            -> {} (try_files $uri $uri/ =404)", webRoot);
    println("  /index.html     -> {} (keep path)", cli.value("app-upstream"));
    println("  /api/*          -> {} (keep path)", cli.value("app-upstream"));
    println("  /webrtc/*       -> {} (strip prefix + proxy_redirect)", cli.value("webrtc-upstream"));
    println("  /hls/*          -> {} (strip prefix + proxy_redirect)", cli.value("hls-upstream"));
    println("  /player/*       -> {} (strip prefix)", cli.value("player-upstream"));

    MemSnapshot lastSnap = readMemSnapshot(proxy);
    println(
        "[mem] VmRSS={} KiB | heap_used={} KiB | heap_free={} KiB | threads={} | tunnels={}",
        lastSnap.rssKb, lastSnap.heapUsedKb, lastSnap.heapFreeKb, lastSnap.threads, lastSnap.tunnels
    );

    int tick = 0;
    while (server.isListening())
    {
        Thread::msleep(250);
        if (++tick >= 12)
        {
            tick = 0;
            const MemSnapshot cur = readMemSnapshot(proxy);
            const int64 rssDiff = cur.rssKb > lastSnap.rssKb ? (cur.rssKb - lastSnap.rssKb) : (lastSnap.rssKb - cur.rssKb);
            if (rssDiff >= 128 or cur.threads != lastSnap.threads or cur.tunnels != lastSnap.tunnels)
            {
                println(
                    "[mem] VmRSS={} KiB | heap_used={} KiB | heap_free={} KiB | threads={} | tunnels={}",
                    cur.rssKb, cur.heapUsedKb, cur.heapFreeKb, cur.threads, cur.tunnels
                );
                lastSnap = cur;
            }
        }
    }

    return 0;
}
