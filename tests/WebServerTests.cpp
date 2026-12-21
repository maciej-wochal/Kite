// SPDX-License-Identifier: Apache-2.0
#include <Kite/Dir.h>
#include <Kite/File.h>
#include <Kite/Format.h>
#include <Kite/HttpClient.h>
#include <Kite/WebServer.h>
#include <Kite/StandardPaths.h>

using namespace Kite;

#define CHECK(expr)                                                                                                    \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(expr))                                                                                                   \
        {                                                                                                              \
            eprintln("CHECK failed at {}:{} -> {}", __FILE__, __LINE__, #expr);                                        \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (false)

int main()
{
    const String tmpRoot = StandardPaths::writableLocation(StandardPaths::TempLocation) + "/kite_webserver_test";
    Dir(tmpRoot).removeRecursively();
    Dir().mkpath(tmpRoot + "/conf.d");
    Dir().mkpath(tmpRoot + "/www");
    auto writeText = [](StringView p, StringView txt) {
        File f(p, File::WriteOnly);
        f.write(txt);
    };

    writeText(tmpRoot + "/www/index.html", "<html>SPA_INDEX</html>");

    // 1. Cycle detection in include directives
    {
        const String cycA = tmpRoot + "/cyc_a.conf";
        const String cycB = tmpRoot + "/cyc_b.conf";
        writeText(cycA, "include cyc_b.conf;\n");
        writeText(cycB, "include cyc_a.conf;\n");

        WebServerConfig badCfg;
        CHECK(!badCfg.loadFromFile(cycA));
        CHECK(badCfg.errorString().contains("Cyclic include"));
    }

    // 2. Backend server + full nginx.conf with include, map, upstream least_conn, proxy_set_header, return 301, try_files, and hot reload()
    HttpServer backend;
    backend.setThreadPoolSize(2);
    backend.get("/info", [](const HttpRequest& req) {
        const String payload = req.header("X-Lang") + "|" + req.header("X-Client-IP") + "|" + req.header("X-Forwarded-Proto");
        return HttpResponse::ok(payload);
    });
    CHECK(backend.listen(HostAddress::LocalHost, 0));

    const String upstreamSnippet =
        "upstream app_backend {\n"
        "    least_conn;\n"
        "    server 127.0.0.1:" + String::number(backend.serverPort()) + " max_fails=2 fail_timeout=5s;\n"
        "}\n";
    writeText(tmpRoot + "/conf.d/upstream.conf", upstreamSnippet);

    const String mainConfPath = tmpRoot + "/nginx.conf";
    const String nginxConfV1 =
        "events { worker_connections 1024; }\n"
        "http {\n"
        "    include conf.d/*.conf;\n"
        "    map $http_accept_language $lang {\n"
        "        default en;\n"
        "        ~*pl pl;\n"
        "        ~*de de;\n"
        "    }\n"
        "    server {\n"
        "        listen 80;\n"
        "        listen [::]:80;\n"
        "        server_name example.com;\n"
        "        gzip on;\n"
        "        gzip_min_length 512;\n"
        "        root " + tmpRoot + "/www;\n"
        "        location /redirect-https {\n"
        "            return 301 https://$host$request_uri;\n"
        "        }\n"
        "        location /api/ {\n"
        "            proxy_pass http://app_backend/;\n"
        "            proxy_set_header X-Lang $lang;\n"
        "            proxy_set_header X-Client-IP $remote_addr;\n"
        "        }\n"
        "        location / {\n"
        "            try_files $uri $uri/ /index.html;\n"
        "        }\n"
        "    }\n"
        "}\n";
    writeText(mainConfPath, nginxConfV1);

    WebServer edge;
    CHECK(edge.loadFromFile(mainConfPath));
    CHECK(edge.listen(HostAddress::LocalHost, 0));
    const uint16 edgePort = edge.serverPort();
    const String edgeBase = "http://127.0.0.1:" + String::number(edgePort);

    // Verify map regex ($http_accept_language -> $lang) + proxy_set_header ($remote_addr) + upstream
    const auto apiPl = Kite::Get(edgeBase + "/api/info", Header{{"Accept-Language", "pl-PL,pl;q=0.9"}});
    CHECK(apiPl.statusCode == 200);
    CHECK(apiPl.body == "pl|127.0.0.1|http");

    const auto apiDefault = Kite::Get(edgeBase + "/api/info", Header{{"Accept-Language", "fr-FR"}});
    CHECK(apiDefault.statusCode == 200);
    CHECK(apiDefault.body == "en|127.0.0.1|http");

    // Verify return 301 https://$host$request_uri;
    const auto redir = Kite::Get(
        edgeBase + "/redirect-https?cam=1",
        Header{{"Host", "kite-edge.local"}},
        FollowRedirects{false}
    );
    CHECK(redir.statusCode == 301);
    CHECK(redir.header("Location") == (String("https://kite-edge.local") + "/redirect-https?cam=1"));

    // Verify try_files $uri $uri/ /index.html; SPA fallback
    const auto spa = Kite::Get(edgeBase + "/dashboard/cameras");
    CHECK(spa.statusCode == 200);
    CHECK(spa.body == "<html>SPA_INDEX</html>");

    // Verify hot reload() updates routes & ACL live without dropping the listening port
    const String nginxConfV2 =
        "http {\n"
        "    server {\n"
        "        listen 80;\n"
        "        location /status {\n"
        "            return 200 reloaded-ok;\n"
        "        }\n"
        "        location /blocked {\n"
        "            deny 127.0.0.0/8;\n"
        "            return 200 never;\n"
        "        }\n"
        "    }\n"
        "}\n";
    writeText(mainConfPath, nginxConfV2);
    CHECK(edge.reload());
    CHECK(edge.serverPort() == edgePort);

    const auto postReload = Kite::Get(edgeBase + "/status");
    CHECK(postReload.statusCode == 200);
    CHECK(postReload.body == "reloaded-ok");

    const auto postAcl = Kite::Get(edgeBase + "/blocked");
    CHECK(postAcl.statusCode == 403);

    // Verify automatic FileSystemWatcher reload when nginx.conf is modified on disk (no manual reload() call)
    edge.enableAutoReload(true, 60);
    const uint64 reloadsBeforeWatch = edge.reloadCount();
    const String nginxConfV3 =
        "http {\n"
        "    server {\n"
        "        listen 80;\n"
        "        location /status {\n"
        "            return 200 auto-watched-ok;\n"
        "        }\n"
        "    }\n"
        "}\n";
    Thread::msleep(80);
    writeText(mainConfPath, nginxConfV3);

    for (int i = 0; i < 40 && edge.reloadCount() == reloadsBeforeWatch; ++i)
        Thread::msleep(50);
    CHECK(edge.reloadCount() > reloadsBeforeWatch);

    const auto postAutoWatch = Kite::Get(edgeBase + "/status");
    CHECK(postAutoWatch.statusCode == 200);
    CHECK(postAutoWatch.body == "auto-watched-ok");
    edge.enableAutoReload(false);

#if !defined(_WIN32)
    // Verify SIGHUP signal reload (used by `systemctl reload` with ExecReload=/bin/kill -HUP $MAINPID)
    edge.enableSignalReload(true);
    const uint64 reloadsBeforeSig = edge.reloadCount();
    const String nginxConfV4 =
        "http {\n"
        "    server {\n"
        "        listen 80;\n"
        "        location /status {\n"
        "            return 200 sighup-reloaded-ok;\n"
        "        }\n"
        "    }\n"
        "}\n";
    writeText(mainConfPath, nginxConfV4);
    ::raise(SIGHUP);

    for (int i = 0; i < 40 && edge.reloadCount() == reloadsBeforeSig; ++i)
        Thread::msleep(50);
    CHECK(edge.reloadCount() > reloadsBeforeSig);

    const auto postSighup = Kite::Get(edgeBase + "/status");
    CHECK(postSighup.statusCode == 200);
    CHECK(postSighup.body == "sighup-reloaded-ok");
#endif

    // Verify staged deployConfigFromFile(tmpPath, targetPath):
    // 1) Invalid staged file is rejected and leaves active config + target file untouched
    const String stagedBad = tmpRoot + "/kite-edge.conf.tmp";
    writeText(stagedBad, "http { server { listen 80; invalid_unclosed_block { }\n");
    const uint64 reloadsBeforeBadDeploy = edge.reloadCount();
    CHECK(!edge.deployConfigFromFile(stagedBad, mainConfPath));
    CHECK(edge.reloadCount() == reloadsBeforeBadDeploy);

    const auto stillAlive = Kite::Get(edgeBase + "/status");
    CHECK(stillAlive.statusCode == 200);

    // 2) Valid staged file atomically replaces target and reloads live
    const String stagedGood = tmpRoot + "/kite-edge.conf.tmp";
    writeText(
        stagedGood,
        "http {\n"
        "    server {\n"
        "        listen 80;\n"
        "        location /status {\n"
        "            return 200 staged-atomic-deploy-ok;\n"
        "        }\n"
        "    }\n"
        "}\n"
    );
    CHECK(edge.deployConfigFromFile(stagedGood, mainConfPath));
    CHECK(!File::exists(stagedGood));

    const auto postAtomicDeploy = Kite::Get(edgeBase + "/status");
    CHECK(postAtomicDeploy.statusCode == 200);
    CHECK(postAtomicDeploy.body == "staged-atomic-deploy-ok");

    // 3) Staged include snippet with `location ^~ /storage/ { alias "..."; autoindex off; }`
    Dir().mkpath(tmpRoot + "/storage_data");
    Dir().mkpath(tmpRoot + "/sites.d");
    writeText(tmpRoot + "/storage_data/clip.txt", "RECORDED_CLIP_PAYLOAD");
    writeText(
        mainConfPath,
        "http {\n"
        "    server {\n"
        "        listen 80;\n"
        "        include sites.d/*.conf;\n"
        "        location /status {\n"
        "            return 200 ok;\n"
        "        }\n"
        "    }\n"
        "}\n"
    );
    CHECK(edge.reload());

    const String stagedInc = tmpRoot + "/sites.d/storage.conf.tmp";
    const String targetInc = tmpRoot + "/sites.d/storage.conf";
    writeText(
        stagedInc,
        "location ^~ /storage/ {\n"
        "    alias \"" + tmpRoot + "/storage_data/\";\n"
        "    autoindex off;\n"
        "}\n"
    );
    CHECK(edge.deployIncludeFile(stagedInc, targetInc));
    CHECK(!File::exists(stagedInc));
    CHECK(File::exists(targetInc));

    const auto storageFile = Kite::Get(edgeBase + "/storage/clip.txt");
    CHECK(storageFile.statusCode == 200);
    CHECK(storageFile.body == "RECORDED_CLIP_PAYLOAD");

    const auto storageDir = Kite::Get(edgeBase + "/storage/");
    CHECK(storageDir.statusCode == 403);

    // 4) Semantic validation checks:
    // 4a) Typo in directive (`proxi_pass`) is rejected before deployment
    String semErr;
    const String badTypo = tmpRoot + "/bad_typo.conf";
    writeText(badTypo, "http { server { listen 80; location /api/ { proxi_pass http://127.0.0.1:8080; } } }\n");
    CHECK(!WebServerConfig::validateFile(badTypo, &semErr));
    CHECK(semErr.contains("proxi_pass"));

    // 4b) Undefined upstream in `proxy_pass` is rejected
    const String badUpstream = tmpRoot + "/bad_upstream.conf";
    writeText(badUpstream, "http { server { listen 80; location /api/ { proxy_pass http://missing_cluster; } } }\n");
    CHECK(!WebServerConfig::validateFile(badUpstream, &semErr));
    CHECK(semErr.contains("missing_cluster"));

    // 4c) Undefined `$variable` in `proxy_set_header` is rejected, while standard + map variables pass
    const String badVar = tmpRoot + "/bad_var.conf";
    writeText(badVar, "http { server { listen 80; location /api/ { proxy_pass http://127.0.0.1:8080; proxy_set_header X-Bad $does_not_exist; } } }\n");
    CHECK(!WebServerConfig::validateFile(badVar, &semErr));
    CHECK(semErr.contains("does_not_exist"));

    const String goodHeaders = tmpRoot + "/good_headers.conf";
    writeText(
        goodHeaders,
        "http {\n"
        "    map $http_accept_language $lang { default en; ~*pl pl; }\n"
        "    server {\n"
        "        listen 80;\n"
        "        location /api/ {\n"
        "            proxy_pass http://127.0.0.1:8080;\n"
        "            proxy_set_header Host $host;\n"
        "            proxy_set_header X-Real-IP $remote_addr;\n"
        "            proxy_set_header X-Forwarded-For $proxy_add_x_forwarded_for;\n"
        "            proxy_set_header X-Forwarded-Proto $scheme;\n"
        "            proxy_set_header Upgrade $http_upgrade;\n"
        "            proxy_set_header Connection $http_connection;\n"
        "            proxy_set_header X-Lang $lang;\n"
        "        }\n"
        "    }\n"
        "}\n"
    );
    CHECK(WebServerConfig::validateFile(goodHeaders, &semErr));

    // 4d) Invalid CIDR mask in `allow` is rejected
    const String badCidr = tmpRoot + "/bad_cidr.conf";
    writeText(badCidr, "http { server { listen 80; location / { allow 192.168.1.999/33; deny all; root /tmp; } } }\n");
    CHECK(!WebServerConfig::validateFile(badCidr, &semErr));
    CHECK(semErr.contains("CIDR"));

#ifdef KITE_ENABLE_SSL
    // 4e) Mismatched TLS certificate and private key PEM files are rejected
    const String badCert = tmpRoot + "/bad_cert.pem";
    const String badKey = tmpRoot + "/bad_key.pem";
    writeText(badCert, "-----BEGIN CERTIFICATE-----\nINVALID\n-----END CERTIFICATE-----\n");
    writeText(badKey, "-----BEGIN PRIVATE KEY-----\nINVALID\n-----END PRIVATE KEY-----\n");
    const String badTls = tmpRoot + "/bad_tls.conf";
    writeText(
        badTls,
        "http { server { listen 443 ssl; ssl_certificate \"" + badCert + "\"; ssl_certificate_key \"" + badKey + "\"; location / { return 200 ok; } } }\n"
    );
    CHECK(!WebServerConfig::validateFile(badTls, &semErr));
#endif

    // 4f) Undefined `limit_req zone=...` is rejected, while valid `limit_req_zone` + `limit_req` enforces 429 rate limiting
    const String badRateZone = tmpRoot + "/bad_rate_zone.conf";
    writeText(
        badRateZone,
        "http {\n"
        "    limit_req_zone $binary_remote_addr zone=api_zone:10m rate=10r/s;\n"
        "    server {\n"
        "        listen 80;\n"
        "        location /api/ {\n"
        "            limit_req zone=nonexistent_zone burst=5 nodelay;\n"
        "            proxy_pass http://127.0.0.1:" + String::number(backend.serverPort()) + ";\n"
        "        }\n"
        "    }\n"
        "}\n"
    );
    CHECK(!WebServerConfig::validateFile(badRateZone, &semErr));
    CHECK(semErr.contains("nonexistent_zone"));

    writeText(
        mainConfPath,
        "http {\n"
        "    limit_req_zone $binary_remote_addr zone=api_zone:10m rate=1r/s;\n"
        "    server {\n"
        "        listen 80;\n"
        "        location /api/ {\n"
        "            limit_req zone=api_zone burst=2 nodelay;\n"
        "            limit_req_status 429;\n"
        "            proxy_pass http://127.0.0.1:" + String::number(backend.serverPort()) + "/;\n"
        "        }\n"
        "    }\n"
        "}\n"
    );
    CHECK(edge.reload());
    CHECK(Kite::Get(edgeBase + "/api/info").statusCode == 200);
    CHECK(Kite::Get(edgeBase + "/api/info").statusCode == 200);
    CHECK(Kite::Get(edgeBase + "/api/info").statusCode == 429);

    int runWebServerAuthAndVhostTests(
        const String& tmpRoot,
        const String& mainConfPath,
        HttpServer& backend,
        WebServer& edge,
        const String& edgeBase
    );
    const int rc = runWebServerAuthAndVhostTests(tmpRoot, mainConfPath, backend, edge, edgeBase);
    if (rc != 0)
        return rc;

    // 7. Native in-memory C++ routes (`get`, `post`, `setFallbackHandler`) persisting across `reload()`
    {
        edge.get("/native/health", [](const HttpRequest&) {
            return HttpResponse::ok("NATIVE_OK");
        });
        edge.post("/native/echo", [](const HttpRequest& req) {
            return HttpResponse::ok("ECHO:" + req.bodyText());
        });
        edge.setFallbackHandler([](const HttpRequest& req) {
            return HttpResponse::ok("FALLBACK:" + req.path());
        });

        writeText(
            mainConfPath,
            "http {\n"
            "    server {\n"
            "        listen " + String::number(edge.serverPort()) + ";\n"
            "        server_name _;\n"
            "        location = /blocked {\n"
            "            return 403 \"CONF_BLOCKED\";\n"
            "        }\n"
            "        location /api/ {\n"
            "            proxy_pass http://127.0.0.1:" + String::number(backend.serverPort()) + "/;\n"
            "        }\n"
            "    }\n"
            "}\n"
        );
        CHECK(edge.reload());

        const auto nativeGet = Kite::Get(edgeBase + "/native/health");
        CHECK(nativeGet.statusCode == 200);
        CHECK(nativeGet.text == "NATIVE_OK");

        const auto nativePost = Kite::Post(edgeBase + "/native/echo", "hello");
        CHECK(nativePost.statusCode == 200);
        CHECK(nativePost.text == "ECHO:hello");

        const auto blockedRes = Kite::Get(edgeBase + "/blocked");
        CHECK(blockedRes.statusCode == 403);
        CHECK(blockedRes.text == "CONF_BLOCKED");

        const auto proxiedRes = Kite::Get(edgeBase + "/api/info");
        CHECK(proxiedRes.statusCode == 200);

        const auto fallbackRes = Kite::Get(edgeBase + "/unconfigured/dynamic/route");
        CHECK(fallbackRes.statusCode == 200);
        CHECK(fallbackRes.text == "FALLBACK:/unconfigured/dynamic/route");

        // Trigger another reload() and confirm native routes & fallback survive
        CHECK(edge.reload());
        CHECK(Kite::Get(edgeBase + "/native/health").text == "NATIVE_OK");
        CHECK(Kite::Get(edgeBase + "/still/fallback").text == "FALLBACK:/still/fallback");

        edge.clearRoutes();
        edge.setFallbackHandler(nullptr);
    }

    // 8. Programmatic C++ configuration via `WebServer::loadConfig(WebServerConfig)`
    {
        WebServer progServer;
        progServer.get("/prog/ping", [](const HttpRequest&) {
            return HttpResponse::ok("PROG_PONG");
        });

        // 8a. Invalid configuration must be rejected by validateSemantics()
        WebServerConfig badProgCfg;
        WebServerVirtualHost badVhost;
        badVhost.listens.append({"127.0.0.1", 8080, false, false, true});
        WebServerLocationConfig badLoc;
        badLoc.path = "/api/";
        badLoc.proxyPass = "http://non_existent_upstream/";
        badVhost.locations.append(std::move(badLoc));
        badProgCfg.servers.append(std::move(badVhost));

        CHECK(!progServer.loadConfig(std::move(badProgCfg)));
        CHECK(progServer.errorString().contains("non_existent_upstream"));

        // 8b. Valid programmatic configuration with upstream + location + native route
        WebServerConfig goodProgCfg;

        UpstreamGroup pool;
        pool.name = "prog_backend";
        pool.servers.append({"http://127.0.0.1:" + String::number(backend.serverPort()), 1});
        goodProgCfg.upstreams.append(std::move(pool));

        WebServerVirtualHost vhost;
        vhost.listens.append({"127.0.0.1", 8080, false, false, true});
        vhost.serverNames = {"_"};

        WebServerLocationConfig returnLoc;
        returnLoc.path = "/status";
        returnLoc.exactMatch = true;
        returnLoc.hasReturn = true;
        returnLoc.returnCode = 200;
        returnLoc.returnTarget = "PROG_STATUS_OK";
        vhost.locations.append(std::move(returnLoc));

        WebServerLocationConfig proxyLoc;
        proxyLoc.path = "/api/";
        proxyLoc.proxyPass = "http://prog_backend/";
        vhost.locations.append(std::move(proxyLoc));

        goodProgCfg.servers.append(std::move(vhost));

        CHECK(progServer.loadConfig(std::move(goodProgCfg)));
        CHECK(progServer.listen(HostAddress::LocalHost, 0));

        const String progBase = "http://127.0.0.1:" + String::number(progServer.serverPort());
        CHECK(Kite::Get(progBase + "/prog/ping").text == "PROG_PONG");
        CHECK(Kite::Get(progBase + "/status").text == "PROG_STATUS_OK");
        CHECK(Kite::Get(progBase + "/api/info").statusCode == 200);

        progServer.stop();
    }

    edge.stop();
    backend.stop();
    Dir(tmpRoot).removeRecursively();
    return rc;
}


