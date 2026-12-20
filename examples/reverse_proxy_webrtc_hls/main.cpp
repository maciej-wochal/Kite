#include <Kite/Kite.h>

namespace
{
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
    cli.option("-p,--port", "Public listen port (default: 40000).", "40000");
    cli.option("-t,--threads", "Worker thread pool size (default: 64).", "64");
    cli.option("-r,--root", "Static web root directory (default: /var/www/html).", "/var/www/html");
    cli.option("--app-upstream", "Upstream for /index.html and /api/ (default: http://127.0.0.1:8080).", "http://127.0.0.1:8080");
    cli.option("--webrtc-upstream", "Upstream for /webrtc/ (default: http://127.0.0.1:8889).", "http://127.0.0.1:8889");
    cli.option("--hls-upstream", "Upstream for /hls/ (default: http://127.0.0.1:8888).", "http://127.0.0.1:8888");
    cli.option("--player-upstream", "Upstream for /player/ (default: http://127.0.0.1:9996).", "http://127.0.0.1:9996");

    if (not cli.parse(argc, argv))
        return 1;

    const uint16 listenPort = static_cast<uint16>(cli.intValue("port", 40000));
    const int64 rawThreads = cli.intValue("threads", 64);
    const sizetype threadCount = static_cast<sizetype>(rawThreads > 0 ? rawThreads : 1);
    String webRoot = cli.value("root");
    while (webRoot.size() > 1 and webRoot.endsWith("/"))
        webRoot = webRoot.left(webRoot.size() - 1);

    HttpServer server;
    server.setThreadPoolSize(threadCount);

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
    proxy.attachTo(server);

    // 6. location / { try_files $uri $uri/ =404; }
    server.setNotFoundHandler([webRoot](const HttpRequest& req) -> HttpResponse
    {
        return serveStaticTryFiles(req, webRoot);
    });

    if (not server.listen(HostAddress::Any, listenPort))
    {
        eprintln("Failed to listen on port {}: {}", listenPort, server.errorString());
        return 1;
    }

    println("Kite Edge Server listening on http://0.0.0:{} (threads: {})", server.serverPort(), threadCount);
    println("  root            -> {} (try_files $uri $uri/ =404)", webRoot);
    println("  /index.html     -> {} (keep path)", cli.value("app-upstream"));
    println("  /api/*          -> {} (keep path)", cli.value("app-upstream"));
    println("  /webrtc/*       -> {} (strip prefix + proxy_redirect)", cli.value("webrtc-upstream"));
    println("  /hls/*          -> {} (strip prefix + proxy_redirect)", cli.value("hls-upstream"));
    println("  /player/*       -> {} (strip prefix)", cli.value("player-upstream"));

    while (server.isListening())
        Thread::msleep(250);

    return 0;
}
