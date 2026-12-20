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

    HttpResponse serveStaticTryFiles(const HttpRequest& req, const String& webRoot)
    {
        // Ochrona przed wyjściem poza katalog root (path traversal)
        String relPath = req.path();
        if (relPath.isEmpty() or not relPath.startsWith("/") or relPath.contains(".."))
            return HttpResponse::notFound("404 Not Found");

        String candidate = webRoot + relPath;
        const FileInfo info(candidate);
        if (info.isDir())
        {
            if (not candidate.endsWith("/"))
                candidate += "/";

            const StringList indexFiles = {"index.html", "index.htm", "index.nginx-debian.html"};
            bool foundIndex = false;
            for (const auto& idx : indexFiles)
            {
                if (FileInfo(candidate + idx).isFile())
                {
                    candidate += idx;
                    foundIndex = true;
                    break;
                }
            }
            if (not foundIndex)
                return HttpResponse::notFound("404 Not Found");
        }
        else if (not info.isFile())
        {
            return HttpResponse::notFound("404 Not Found");
        }

        const ByteArray content = File::readBytes(candidate);
        const String mime = MimeDatabase().mimeTypeForFile(candidate).name();
        return HttpResponse(200, content, mime.isEmpty() ? String("application/octet-stream") : mime);
    }
} // namespace

int main(int argc, char** argv)
{
    CommandLineParser cli;
    cli.setApplicationDescription("Kite full nginx replacement: static root + /index.html, /api/, /webrtc/, /hls/, /player/.");
    cli.addHelpOption();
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

    auto staticFallback = [webRoot](const HttpRequest& req) -> HttpResponse
    {
        return serveStaticTryFiles(req, webRoot);
    };

    if (hasSsl)
    {
        proxy.attachTo(httpsServer);
        httpsServer.setNotFoundHandler(staticFallback);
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
        server.setNotFoundHandler(staticFallback);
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
