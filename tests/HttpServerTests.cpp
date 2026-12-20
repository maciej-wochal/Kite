#include <Kite/Compression.h>
#include <Kite/Debug.h>
#include <Kite/Dir.h>
#include <Kite/File.h>
#include <Kite/HttpClient.h>
#include <Kite/HttpServer.h>
#include <Kite/Json.h>
#include <Kite/Thread.h>
#include <Kite/Url.h>
#include <Kite/Xml.h>

#include <cstdint>
#include <cstdlib>
#include <functional>
#include <stdexcept>

using Kite::ByteArray;
using Kite::ByteArrayView;
using Kite::Dir;
using Kite::File;
using Kite::HostAddress;
using Kite::HttpRequest;
using Kite::HttpResponse;
using Kite::HttpServer;
using Kite::sizetype;
using Kite::String;
using Kite::StringList;
using Kite::TcpSocket;

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            cCritical() << "Test failed at line" << __LINE__ << ":" << #condition;                                     \
            return __LINE__;                                                                                           \
        }                                                                                                              \
    } while (false)

static ByteArray sendRawHttpBytes(uint16_t port, ByteArrayView rawRequest, int readTimeoutMs = 500)
{
    TcpSocket client;
    if (!client.connectToHost(HostAddress::LocalHost, port, 1000))
        return {};
    client.write(rawRequest);
    ByteArray response;
    while (client.waitForReadyRead(readTimeoutMs))
    {
        ByteArray chunk = client.readAll(0);
        if (chunk.isEmpty())
            break;
        response.append(chunk);
    }
    return response;
}

static String sendRawHttp(uint16_t port, const String& rawRequest, int readTimeoutMs = 500)
{
    return sendRawHttpBytes(port, rawRequest.view(), readTimeoutMs).toString();
}

// Middleware / filter wrapping a route handler (e.g., authentication, CORS/audit headers, 405 method validation)
using HttpMiddleware = std::function<HttpResponse(const HttpRequest&, HttpServer::Handler)>;

static HttpServer::Handler applyMiddleware(HttpServer::Handler handler, HttpMiddleware middleware)
{
    return [h = std::move(handler), mw = std::move(middleware)](const HttpRequest& req) -> HttpResponse
    {
        return mw(req, h);
    };
}

static int testConfigurationAndResponseBuilders()
{
    // 1. HttpServer limits and thread pool configuration
    {
        HttpServer cfgServer;
        cfgServer.setThreadPoolSize(0);
        CHECK(cfgServer.threadPoolSize() == 1);
        cfgServer.setThreadPoolSize(3);
        CHECK(cfgServer.threadPoolSize() == 3);

        cfgServer.setMaxHeaderCount(0);
        CHECK(cfgServer.getMaxHeaderCount() == 1);
        cfgServer.setMaxHeaderCount(64);
        CHECK(cfgServer.getMaxHeaderCount() == 64);

        cfgServer.setMaxHeaderBytes(128);
        CHECK(cfgServer.getMaxHeaderBytes() == 1024);
        cfgServer.setMaxHeaderBytes(16384);
        CHECK(cfgServer.getMaxHeaderBytes() == 16384);

        cfgServer.setMaxBodySize(2048);
        CHECK(cfgServer.getMaxBodySize() == 2048);

        cfgServer.setMaxPendingConnections(0);
        CHECK(cfgServer.getMaxPendingConnections() == 1);
        cfgServer.setMaxPendingConnections(32);
        CHECK(cfgServer.getMaxPendingConnections() == 32);

        cfgServer.setSslCertificate("cert.pem", "key.pem");
        CHECK(!cfgServer.isListening());
        CHECK(!cfgServer.listen(HostAddress::LocalHost, -1));
        CHECK(!cfgServer.listen(HostAddress::LocalHost, 70000));
    }

    // 2. HttpResponse constructors, mutators, compression, cookies, headers, and serialization
    {
        HttpResponse defRes;
        CHECK(defRes.statusCode() == 200);
        CHECK(defRes.body().isEmpty());
        defRes.setStatusCode(201);
        CHECK(defRes.statusCode() == 201);

        defRes.setBody(Kite::StringView("abc"));
        CHECK(defRes.body().toString() == "abc");
        const ByteArray rawBytes("\x01\x02\x03", 3);
        defRes.setBody(rawBytes.view());
        CHECK(defRes.body() == rawBytes);
        defRes.setBody(ByteArray("xyz"));
        CHECK(defRes.body().toString() == "xyz");

        // JSON & XML w HttpResponse
        Kite::JsonDocument jdoc = Kite::JsonDocument::fromJson("{\"k\":42}");
        defRes.setJson(jdoc);
        CHECK(defRes.body().toString() == "{\"k\":42}");

        Kite::XmlDocument xdoc = Kite::XmlDocument::fromXml("<root><v>7</v></root>");
        defRes.setXml(xdoc);
        CHECK(defRes.body().toString().contains("<v>7</v>"));

        // Kompresja Gzip, Deflate (Zlib) oraz brak kompresji (CompressionFormat::None)
        HttpResponse gzRes;
        gzRes.setCompressedBody(ByteArrayView("hello compressed world"), "text/plain", Kite::CompressionFormat::Gzip);
        const String gzSerialized = gzRes.serialize().toString();
        CHECK(gzSerialized.contains("Content-Encoding: gzip"));
        CHECK(Kite::uncompress(gzRes.body().view(), Kite::CompressionFormat::Gzip).toString() == "hello compressed world");

        HttpResponse zlibRes;
        zlibRes.setCompressedBody(ByteArrayView("deflate payload"), "text/plain", Kite::CompressionFormat::Zlib);
        CHECK(zlibRes.serialize().toString().contains("Content-Encoding: deflate"));
        CHECK(Kite::uncompress(zlibRes.body().view(), Kite::CompressionFormat::Zlib).toString() == "deflate payload");

        HttpResponse rawCompRes;
        rawCompRes.setCompressedBody(ByteArrayView("plain payload"), "text/plain", Kite::CompressionFormat::Deflate);
        CHECK(!rawCompRes.serialize().toString().contains("Content-Encoding:"));
        CHECK(rawCompRes.body().toString() == "plain payload");

        // Header name validation and value sanitization (CRLF injection)
        HttpResponse hdrRes = HttpResponse::html("<h1>Hi</h1>");
        CHECK(hdrRes.serialize().toString().contains("text/html; charset=utf-8"));
        hdrRes.setHeader("", "ignored");
        hdrRes.setHeader("Bad Header", "ignored");
        hdrRes.setHeader("Bad:Header", "ignored");
        hdrRes.addHeader("Bad\nHeader", "ignored");
        hdrRes.setHeader("X-Custom", "v1\r\nInjected: 1");
        hdrRes.setHeader("x-custom", "v2"); // nadpisanie case-insensitive
        hdrRes.addHeader("X-Multi", "m1");
        hdrRes.addHeader("X-Multi", "m2");
        hdrRes.setCookie("", "bad");
        hdrRes.setCookie("bad;name", "val");
        hdrRes.setCookie("bad=name", "val");
        hdrRes.setCookie("session", "tok123", 600, "/app", true, true);
        const String serHdr = hdrRes.serialize().toString();
        CHECK(!serHdr.contains("Injected: 1"));
        CHECK(!serHdr.contains("X-Custom: v1"));
        CHECK(serHdr.contains("X-Custom: v2"));
        CHECK(serHdr.contains("X-Multi: m1"));
        CHECK(serHdr.contains("X-Multi: m2"));
        CHECK(serHdr.contains("Set-Cookie: session=tok123; Path=/app; Max-Age=600; HttpOnly; Secure"));

        // Fabryki JSON, badRequest, notFound, redirect i kody statusu reasonPhrase
        const HttpResponse initRes = HttpResponse::json({{"status", "ok"}, {"port", 8080}});
        CHECK(initRes.statusCode() == 200);
        CHECK(initRes.body().toString().contains("\"status\":\"ok\""));
        CHECK(initRes.body().toString().contains("\"port\":8080"));

        const HttpResponse objRes = HttpResponse::json(Kite::JsonObject{{"status", "ok"}, {"port", 8080}});
        CHECK(objRes.statusCode() == 200);
        CHECK(objRes.body().toString().contains("\"status\":\"ok\""));

        const HttpResponse arrRes = HttpResponse::json(Kite::JsonArray{1, 2, 3});
        CHECK(arrRes.statusCode() == 200);
        CHECK(arrRes.body().toString() == "[1,2,3]");

        const HttpResponse jsonTxt = HttpResponse::json("{\"raw\":true}");
        CHECK(jsonTxt.body().toString() == "{\"raw\":true}");

        CHECK(HttpResponse::badRequest("bad").serialize().startsWith("HTTP/1.1 400 Bad Request"));
        CHECK(HttpResponse::notFound("miss").serialize().startsWith("HTTP/1.1 404 Not Found"));
        CHECK(HttpResponse::redirect("/next", 301).serialize().startsWith("HTTP/1.1 301 Moved Permanently"));
        CHECK(HttpResponse(204, ByteArray{}).serialize().startsWith("HTTP/1.1 204 No Content"));
        CHECK(HttpResponse(304, ByteArray{}).serialize().startsWith("HTTP/1.1 304 Not Modified"));
        CHECK(HttpResponse(401, "unauth").serialize().startsWith("HTTP/1.1 401 Unauthorized"));
        CHECK(HttpResponse(403, "forbid").serialize().startsWith("HTTP/1.1 403 Forbidden"));
        CHECK(HttpResponse(405, "no").serialize().startsWith("HTTP/1.1 405 Method Not Allowed"));
        CHECK(HttpResponse(500, "err").serialize().startsWith("HTTP/1.1 500 Internal Server Error"));
        CHECK(HttpResponse(503, "busy").serialize().startsWith("HTTP/1.1 503 Service Unavailable"));
        CHECK(HttpResponse(418, "teapot").serialize().startsWith("HTTP/1.1 418 OK"));
    }

    return 0;
}
static int testRoutingAndHttpMethods()
{
    HttpServer server;
    server.setThreadPoolSize(4);

    // Multiple path patterns (initializer_list) for GET, POST, PUT, DELETE, ANY
    server.get({"/", "/index.html"}, [](const HttpRequest& req) { return HttpResponse::ok(String("GET:") + req.path()); });
    server.post({"/items", "/items/create"}, [](const HttpRequest& req) { return HttpResponse(201, String("POST:") + req.bodyText()); });
    server.put({"/items/1", "/items/2"}, [](const HttpRequest& req) { return HttpResponse::ok(String("PUT:") + req.path()); });
    server.del({"/items/1", "/items/2"}, [](const HttpRequest& req) { return HttpResponse::ok(String("DEL:") + req.path()); });
    server.any({"/ping", "/health"}, [](const HttpRequest& req) { return HttpResponse::ok(String("ANY:") + req.method()); });

    // Single path patterns for GET/POST/PUT/DELETE and PATCH, OPTIONS, HEAD via route()
    server.get("/single-get", [](const HttpRequest&) { return HttpResponse::ok("SINGLE_GET"); });
    server.post("/single-post", [](const HttpRequest& req) { return HttpResponse::ok(req.bodyText()); });
    server.put("/single-put", [](const HttpRequest& req) { return HttpResponse::ok(req.bodyText()); });
    server.del("/single-del", [](const HttpRequest&) { return HttpResponse::ok("SINGLE_DEL"); });

    server.route({"PATCH"}, {"/resource/*"}, [](const HttpRequest& req) {
        return HttpResponse::ok(String("PATCH:") + req.subPath() + ":" + req.bodyText());
    });
    server.route({"OPTIONS"}, {"/resource/*"}, [](const HttpRequest&) {
        HttpResponse res(204, ByteArray{});
        res.setHeader("Allow", "GET, POST, PUT, PATCH, DELETE, OPTIONS, HEAD");
        return res;
    });
    server.route({"HEAD"}, {"/resource/*"}, [](const HttpRequest& req) {
        HttpResponse res(200, ByteArray{});
        res.setHeader("X-Head-Subpath", req.subPath());
        return res;
    });

    // Simulate 405 Method Not Allowed for a protected route allowing only GET/POST
    server.route({"GET", "POST"}, {"/only-get-post"}, [](const HttpRequest& req) {
        return HttpResponse::ok(String("ALLOWED:") + req.method());
    });
    server.any("/only-get-post", [](const HttpRequest&) {
        HttpResponse res(405, "Method Not Allowed");
        res.setHeader("Allow", "GET, POST");
        return res;
    });

    // Prefix "/files/*" with empty and non-empty subPath() and /users/* path parameters
    server.get("/files/*", [](const HttpRequest& req) {
        return HttpResponse::ok(String("FILES:[") + req.subPath() + "]");
    });

    // Chained middleware / filter (authorization + response header injection)
    HttpMiddleware authAndTraceMiddleware = [](const HttpRequest& req, HttpServer::Handler next) -> HttpResponse
    {
        if (!req.hasHeader("Authorization") || req.header("Authorization") != "Bearer secret-token")
        {
            HttpResponse unauth(401, "Unauthorized");
            unauth.setHeader("WWW-Authenticate", "Bearer");
            return unauth;
        }
        HttpResponse res = next(req);
        res.setHeader("X-Middleware-Applied", "1");
        return res;
    };

    server.get(
        "/secure/*",
        applyMiddleware(
            [](const HttpRequest& req) {
                return HttpResponse::ok(String("SECRET_PATH:") + req.subPath());
            },
            authAndTraceMiddleware
        )
    );

    CHECK(server.listen(HostAddress::LocalHost, 0));
    const uint16_t port = server.serverPort();
    CHECK(port > 0);
    CHECK(server.isListening());

    // GET / POST / PUT / DELETE (w tym initializer_list)
    CHECK(sendRawHttp(port, "GET / HTTP/1.1\r\nHost: localhost\r\n\r\n").endsWith("GET:/"));
    CHECK(sendRawHttp(port, "GET /index.html HTTP/1.1\r\nHost: localhost\r\n\r\n").endsWith("GET:/index.html"));
    CHECK(sendRawHttp(port, "GET /single-get HTTP/1.1\r\nHost: localhost\r\n\r\n").endsWith("SINGLE_GET"));

    const String postItems = sendRawHttp(port, "POST /items HTTP/1.1\r\nHost: localhost\r\nContent-Length: 3\r\n\r\nfoo");
    CHECK(postItems.startsWith("HTTP/1.1 201 Created"));
    CHECK(postItems.endsWith("POST:foo"));
    CHECK(sendRawHttp(port, "POST /items/create HTTP/1.1\r\nHost: localhost\r\nContent-Length: 3\r\n\r\nbar").endsWith("POST:bar"));
    CHECK(sendRawHttp(port, "POST /single-post HTTP/1.1\r\nHost: localhost\r\nContent-Length: 2\r\n\r\nok").endsWith("ok"));

    CHECK(sendRawHttp(port, "PUT /items/1 HTTP/1.1\r\nHost: localhost\r\nContent-Length: 0\r\n\r\n").endsWith("PUT:/items/1"));
    CHECK(sendRawHttp(port, "PUT /items/2 HTTP/1.1\r\nHost: localhost\r\nContent-Length: 0\r\n\r\n").endsWith("PUT:/items/2"));
    CHECK(sendRawHttp(port, "PUT /single-put HTTP/1.1\r\nHost: localhost\r\nContent-Length: 4\r\n\r\ndata").endsWith("data"));

    CHECK(sendRawHttp(port, "DELETE /items/1 HTTP/1.1\r\nHost: localhost\r\n\r\n").endsWith("DEL:/items/1"));
    CHECK(sendRawHttp(port, "DELETE /items/2 HTTP/1.1\r\nHost: localhost\r\n\r\n").endsWith("DEL:/items/2"));
    CHECK(sendRawHttp(port, "DELETE /single-del HTTP/1.1\r\nHost: localhost\r\n\r\n").endsWith("SINGLE_DEL"));

    // PATCH, OPTIONS, HEAD
    CHECK(sendRawHttp(port, "PATCH /resource/42/profile HTTP/1.1\r\nHost: localhost\r\nContent-Length: 4\r\n\r\nname")
              .endsWith("PATCH:42/profile:name"));
    const String optResp = sendRawHttp(port, "OPTIONS /resource/42 HTTP/1.1\r\nHost: localhost\r\n\r\n");
    CHECK(optResp.startsWith("HTTP/1.1 204 No Content"));
    CHECK(optResp.contains("Allow: GET, POST, PUT, PATCH, DELETE, OPTIONS, HEAD"));

    const String headResp = sendRawHttp(port, "HEAD /resource/doc.pdf HTTP/1.1\r\nHost: localhost\r\n\r\n");
    CHECK(headResp.startsWith("HTTP/1.1 200 OK"));
    CHECK(headResp.contains("X-Head-Subpath: doc.pdf"));

    // ANY i 405 Method Not Allowed
    CHECK(sendRawHttp(port, "PATCH /health HTTP/1.1\r\nHost: localhost\r\n\r\n").endsWith("ANY:PATCH"));
    CHECK(sendRawHttp(port, "GET /only-get-post HTTP/1.1\r\nHost: localhost\r\n\r\n").endsWith("ALLOWED:GET"));
    const String notAllowedResp = sendRawHttp(port, "DELETE /only-get-post HTTP/1.1\r\nHost: localhost\r\n\r\n");
    CHECK(notAllowedResp.startsWith("HTTP/1.1 405 Method Not Allowed"));
    CHECK(notAllowedResp.contains("Allow: GET, POST"));

    // Prefiks bez ogona "/files" oraz z ogonem "/files/a/b"
    CHECK(sendRawHttp(port, "GET /files HTTP/1.1\r\nHost: localhost\r\n\r\n").endsWith("FILES:[]"));
    CHECK(sendRawHttp(port, "GET /files/a/b.txt HTTP/1.1\r\nHost: localhost\r\n\r\n").endsWith("FILES:[a/b.txt]"));

    // Middleware: missing token -> 401, valid token -> 200 + header injected by middleware
    CHECK(sendRawHttp(port, "GET /secure/admin HTTP/1.1\r\nHost: localhost\r\n\r\n").startsWith("HTTP/1.1 401 Unauthorized"));
    const String secOk = sendRawHttp(
        port, "GET /secure/admin/panel HTTP/1.1\r\nHost: localhost\r\nAuthorization: Bearer secret-token\r\n\r\n"
    );
    CHECK(secOk.startsWith("HTTP/1.1 200 OK"));
    CHECK(secOk.contains("X-Middleware-Applied: 1"));
    CHECK(secOk.endsWith("SECRET_PATH:admin/panel"));

    server.stop();
    return 0;
}
static int testQueryHeadersCookiesAndBodies()
{
    HttpServer server;
    server.setThreadPoolSize(4);

    // 1. Query string, request/response headers, cookies, peerAddress/peerPort, rawTarget, httpVersion
    server.get("/inspect", [](const HttpRequest& req) -> HttpResponse {
        if (req.httpVersion() != "HTTP/1.1" || !req.rawTarget().startsWith("/inspect?") || req.peerPort() == 0 ||
            req.peerAddress().isNull())
            return HttpResponse::badRequest("Invalid metadata");

        if (!req.hasParam("user") || req.hasParam("nonexistent") || req.param("nonexistent", "fallback") != "fallback" ||
            !req.hasParam("flag") || req.param("flag") != "")
            return HttpResponse::badRequest("Invalid query params");

        if (!req.hasHeader("x-custom-in") || req.hasHeader("x-missing-in") ||
            req.header("x-missing-in", "def") != "def" || req.userAgent() != "KiteTestAgent/1.0")
            return HttpResponse::badRequest("Invalid headers");

        if (!req.hasCookie("sid") || req.hasCookie("no_cookie") || req.cookie("no_cookie", "none") != "none" ||
            !req.hasCookie("empty_cookie") || req.cookie("empty_cookie") != "")
            return HttpResponse::badRequest("Invalid cookies");

        sizetype pCount = 0;
        for (const auto& kv : req.params())
        {
            (void)kv;
            ++pCount;
        }
        sizetype hCount = 0;
        for (const auto& kv : req.headers())
        {
            (void)kv;
            ++hCount;
        }
        sizetype cCount = 0;
        for (const auto& kv : req.cookies())
        {
            (void)kv;
            ++cCount;
        }

        HttpResponse res = HttpResponse::ok(
            req.param("user") + "|" + req.param("encoded") + "|" + req.header("X-Custom-In") + "|" +
            req.cookie("sid") + "|" + req.cookie("theme") + "|" + String::number(pCount) + ":" +
            String::number(hCount) + ":" + String::number(cCount)
        );
        res.setCookie("sid", "refreshed_tok", 3600);
        res.setHeader("X-Server-Tag", "KiteHttp");
        return res;
    });

    // 2. Body JSON (req.json() + JsonParseError) oraz XML (req.xml())
    server.post("/api/json", [](const HttpRequest& req) {
        Kite::JsonParseError err;
        const Kite::JsonDocument doc = req.json(&err);
        if (err.error != Kite::JsonParseError::NoError || !doc.isObject())
            return HttpResponse::badRequest("Invalid JSON");

        const Kite::JsonObject inObj = doc.object();
        const String name = inObj["name"].toString();
        const int count = inObj["count"].toInt();

        Kite::JsonObject outObj;
        outObj["receivedName"] = name;
        outObj["doubled"] = count * 2;
        return HttpResponse::json(outObj);
    });

    server.post("/api/xml", [](const HttpRequest& req) {
        Kite::XmlParseError err;
        const Kite::XmlDocument doc = req.xml(&err);
        if (err.hasError)
            return HttpResponse::badRequest("Invalid XML");
        HttpResponse res(200);
        res.setXml(doc);
        return res;
    });

    // 3. Body application/x-www-form-urlencoded
    server.post("/api/form", [](const HttpRequest& req) {
        const auto formFields = Kite::HttpDetail::parseQueryString(req.bodyText().view());
        String userVal;
        String noteVal;
        for (const auto& kv : formFields)
        {
            if (kv.first == "username")
                userVal = kv.second;
            else if (kv.first == "note")
                noteVal = kv.second;
        }
        return HttpResponse::ok(String("FORM:") + userVal + ":" + noteVal);
    });

    // 4. Binary body (all byte values 0x00..0xFF)
    server.post("/api/binary", [](const HttpRequest& req) {
        HttpResponse res(200, req.body(), "application/octet-stream");
        res.setHeader("X-Byte-Count", String::number(req.body().size()));
        return res;
    });

    CHECK(server.listen(HostAddress::LocalHost, 0));
    const uint16_t port = server.serverPort();
    CHECK(port > 0);

    // Verify query string (including %20, +, valueless flags) + headers + cookies
    const String respInspect = sendRawHttp(
        port,
        "GET /inspect?user=Jan+Kowalski&encoded=a%2Bb%3Dc&flag&&empty= HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "User-Agent: KiteTestAgent/1.0\r\n"
        "X-Custom-In: hello-hdr\r\n"
        "Cookie: sid=abc123; theme=dark; empty_cookie\r\n\r\n"
    );
    CHECK(respInspect.startsWith("HTTP/1.1 200 OK"));
    CHECK(respInspect.contains("Set-Cookie: sid=refreshed_tok; Path=/; Max-Age=3600; HttpOnly"));
    CHECK(respInspect.contains("X-Server-Tag: KiteHttp"));
    CHECK(respInspect.endsWith("Jan Kowalski|a+b=c|hello-hdr|abc123|dark|4:4:3"));

    // Verify JSON payload (valid and malformed -> 400)
    const String jsonBody = "{\"name\":\"Alice\",\"count\":21}";
    const String respJsonOk = sendRawHttp(
        port,
        "POST /api/json HTTP/1.1\r\nHost: localhost\r\nContent-Type: application/json\r\nContent-Length: " +
            String::number(jsonBody.size()) + "\r\n\r\n" + jsonBody
    );
    CHECK(respJsonOk.startsWith("HTTP/1.1 200 OK"));
    CHECK(respJsonOk.contains("\"receivedName\":\"Alice\""));
    CHECK(respJsonOk.contains("\"doubled\":42"));

    CHECK(sendRawHttp(port, "POST /api/json HTTP/1.1\r\nHost: localhost\r\nContent-Length: 3\r\n\r\n{bad")
              .startsWith("HTTP/1.1 400 Bad Request"));

    // Verify XML payload
    const String xmlBody = "<order><id>99</id></order>";
    const String respXmlOk = sendRawHttp(
        port,
        "POST /api/xml HTTP/1.1\r\nHost: localhost\r\nContent-Type: application/xml\r\nContent-Length: " +
            String::number(xmlBody.size()) + "\r\n\r\n" + xmlBody
    );
    CHECK(respXmlOk.startsWith("HTTP/1.1 200 OK"));
    CHECK(respXmlOk.contains("application/xml"));
    CHECK(respXmlOk.contains("<id>99</id>"));

    // Verify application/x-www-form-urlencoded payload
    const String formBody = "username=jan_nowak&note=Zażółć%20gęślą+jaźń";
    const String respForm = sendRawHttp(
        port,
        "POST /api/form HTTP/1.1\r\nHost: localhost\r\nContent-Type: application/x-www-form-urlencoded\r\nContent-Length: " +
            String::number(formBody.size()) + "\r\n\r\n" + formBody
    );
    CHECK(respForm.startsWith("HTTP/1.1 200 OK"));
    CHECK(respForm.endsWith("FORM:jan_nowak:Zażółć gęślą jaźń"));

    // Verify binary body (0x00..0xFF including NUL and \r\n)
    ByteArray binPayload;
    binPayload.reserve(256);
    for (int b = 0; b < 256; ++b)
        binPayload.append(static_cast<char>(b));

    ByteArray rawBinReq;
    const String binHeader = "POST /api/binary HTTP/1.1\r\nHost: localhost\r\nContent-Type: application/octet-stream\r\nContent-Length: 256\r\n\r\n";
    rawBinReq.append(binHeader.view());
    rawBinReq.append(binPayload);

    const ByteArray rawBinResp = sendRawHttpBytes(port, rawBinReq.view(), 1000);
    CHECK(rawBinResp.toString().startsWith("HTTP/1.1 200 OK"));
    CHECK(rawBinResp.toString().contains("X-Byte-Count: 256"));
    CHECK(rawBinResp.endsWith(binPayload));

    server.stop();
    return 0;
}
static int testErrorsLimitsTimeoutsAndChunked()
{
    HttpServer server;
    server.setThreadPoolSize(4);

    server.post("/echo", [](const HttpRequest& req) { return HttpResponse::ok(req.bodyText()); });
    server.get("/ok", [](const HttpRequest&) { return HttpResponse::ok("OK"); });

    // Per-route policies: MaxBodySize and RouteTimeout (for GET, POST, PUT, DELETE, ANY, route, and initializer_list)
    server.post("/strict-body", Kite::MaxBodySize{16}, [](const HttpRequest& req) {
        return HttpResponse::ok(String("OK:") + String::number(req.body().size()));
    });
    server.put({"/put-limit-a", "/put-limit-b"}, Kite::MaxBodySize{8}, [](const HttpRequest& req) {
        return HttpResponse::ok(req.bodyText());
    });
    server.del({"/del-timeout"}, Kite::RouteTimeout{1000}, [](const HttpRequest&) {
        return HttpResponse::ok("DEL_OK");
    });
    server.any({"/any-limit"}, Kite::MaxBodySize{10}, Kite::RouteTimeout{1000}, [](const HttpRequest& req) {
        return HttpResponse::ok(req.bodyText());
    });
    server.route({"PATCH"}, {"/patch-limit"}, Kite::MaxBodySize{6}, [](const HttpRequest& req) {
        return HttpResponse::ok(req.bodyText());
    });

    server.post("/chunk-limit", Kite::MaxBodySize{10}, [](const HttpRequest& req) {
        return HttpResponse::ok(req.bodyText());
    });
    server.post("/fast-timeout", Kite::RouteTimeout{60}, [](const HttpRequest&) {
        return HttpResponse::ok("SHOULD_NOT_REACH");
    });
    server.post("/chunk-timeout", Kite::RouteTimeout{60}, [](const HttpRequest&) {
        return HttpResponse::ok("SHOULD_NOT_REACH");
    });

    // 500 Internal Server Error on handler exception (std::exception and non-std exception)
    server.get("/boom", [](const HttpRequest&) -> HttpResponse { throw std::runtime_error("handler crash"); });
    server.get("/boom-int", [](const HttpRequest&) -> HttpResponse { throw 42; });

    CHECK(server.listen(HostAddress::LocalHost, 0));
    const uint16_t port = server.serverPort();
    CHECK(port > 0);

    // 404 Not Found (default) and custom setNotFoundHandler (including exception in notFoundHandler -> 500)
    CHECK(sendRawHttp(port, "GET /does-not-exist HTTP/1.1\r\nHost: localhost\r\n\r\n")
              .startsWith("HTTP/1.1 404 Not Found"));

    server.setNotFoundHandler([](const HttpRequest& req) -> HttpResponse {
        if (req.param("throw") == "1")
            throw std::runtime_error("not found crash");
        return HttpResponse(404, String("CUSTOM_404:") + req.path() + ":" + req.param("q"));
    });
    CHECK(sendRawHttp(port, "GET /missing?q=abc HTTP/1.1\r\nHost: localhost\r\n\r\n")
              .endsWith("CUSTOM_404:/missing:abc"));
    CHECK(sendRawHttp(port, "GET /missing?throw=1 HTTP/1.1\r\nHost: localhost\r\n\r\n")
              .startsWith("HTTP/1.1 500 Internal Server Error"));

    // 500 Internal Server Error from route handlers
    CHECK(sendRawHttp(port, "GET /boom HTTP/1.1\r\nHost: localhost\r\n\r\n")
              .startsWith("HTTP/1.1 500 Internal Server Error"));
    CHECK(sendRawHttp(port, "GET /boom-int HTTP/1.1\r\nHost: localhost\r\n\r\n")
              .startsWith("HTTP/1.1 500 Internal Server Error"));

    // 400 Bad Request: malformed request line, path traversal, invalid headers, and smuggling
    CHECK(sendRawHttp(port, "INVALID_REQUEST_LINE\r\n\r\n").startsWith("HTTP/1.1 400 Bad Request"));
    CHECK(sendRawHttp(port, "GET relative/no/slash HTTP/1.1\r\nHost: localhost\r\n\r\n")
              .startsWith("HTTP/1.1 400 Bad Request"));
    CHECK(sendRawHttp(port, "GET /files/../../etc/passwd HTTP/1.1\r\nHost: localhost\r\n\r\n")
              .startsWith("HTTP/1.1 400 Bad Request"));
    CHECK(sendRawHttp(port, "GET /files/%2e%2e/secret.txt HTTP/1.1\r\nHost: localhost\r\n\r\n")
              .startsWith("HTTP/1.1 400 Bad Request"));
    CHECK(sendRawHttp(port, "GET /files/sub\\..\\secret HTTP/1.1\r\nHost: localhost\r\n\r\n")
              .startsWith("HTTP/1.1 400 Bad Request"));
    CHECK(sendRawHttp(port, "GET /ok HTTP/1.1\r\nMalformedHeaderNoColon\r\n\r\n")
              .startsWith("HTTP/1.1 400 Bad Request"));
    CHECK(sendRawHttp(port, "GET /ok HTTP/1.1\r\nBad Header: val\r\n\r\n")
              .startsWith("HTTP/1.1 400 Bad Request"));
    CHECK(sendRawHttp(
              port, "POST /echo HTTP/1.1\r\nHost: localhost\r\nContent-Length: 4\r\nContent-Length: 8\r\n\r\n12345678"
          )
              .startsWith("HTTP/1.1 400 Bad Request"));
    CHECK(sendRawHttp(port, "POST /echo HTTP/1.1\r\nHost: localhost\r\nContent-Length: 4abc\r\n\r\n1234")
              .startsWith("HTTP/1.1 400 Bad Request"));
    CHECK(sendRawHttp(
              port,
              "POST /echo HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\nContent-Length: 5\r\n\r\n0\r\n\r\n"
          )
              .startsWith("HTTP/1.1 400 Bad Request"));
    CHECK(sendRawHttp(port, "POST /echo HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: gzip\r\n\r\n0\r\n\r\n")
              .startsWith("HTTP/1.1 501"));

    // Chunked transfer-encoding: valid, invalid size, bad CRLF after chunk, MaxBodySize exceeded -> 413
    CHECK(sendRawHttp(
              port,
              "POST /echo HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\n\r\n"
              "5;ext=1\r\nhello\r\n6\r\n world\r\n0\r\nX-Trailer: ok\r\n\r\n"
          )
              .endsWith("hello world"));
    CHECK(sendRawHttp(port, "POST /echo HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\n\r\nZZ\r\n")
              .startsWith("HTTP/1.1 400"));
    CHECK(sendRawHttp(
              port,
              "POST /echo HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nabcXX\r\n0\r\n\r\n"
          )
              .startsWith("HTTP/1.1 400"));
    CHECK(sendRawHttp(
              port,
              "POST /chunk-limit HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\n\r\n"
              "6\r\n123456\r\n6\r\n789012\r\n0\r\n\r\n"
          )
              .startsWith("HTTP/1.1 413"));

    // 431 Request Header Fields Too Large (maxHeaderCount oraz maxHeaderBytes)
    server.setMaxHeaderCount(5);
    CHECK(sendRawHttp(port, "GET /ok HTTP/1.1\r\nHost: localhost\r\nH1: 1\r\nH2: 2\r\nH3: 3\r\nH4: 4\r\nH5: 5\r\n\r\n")
              .startsWith("HTTP/1.1 431"));
    server.setMaxHeaderCount(100);

    server.setMaxHeaderBytes(1024);
    const String hugeHdr(1100, 'X');
    CHECK(sendRawHttp(port, "GET /ok HTTP/1.1\r\nHost: localhost\r\nX-Big: " + hugeHdr + "\r\n\r\n")
              .startsWith("HTTP/1.1 431"));
    server.setMaxHeaderBytes(64u * 1024u);

    // 413 Payload Too Large: polityka per-trasa oraz globalny setMaxBodySize
    CHECK(sendRawHttp(port, "POST /strict-body HTTP/1.1\r\nHost: localhost\r\nContent-Length: 16\r\n\r\n0123456789abcdef")
              .endsWith("OK:16"));
    CHECK(sendRawHttp(
              port, "POST /strict-body HTTP/1.1\r\nHost: localhost\r\nContent-Length: 17\r\n\r\n0123456789abcdefX"
          )
              .startsWith("HTTP/1.1 413"));
    CHECK(sendRawHttp(port, "PUT /put-limit-a HTTP/1.1\r\nHost: localhost\r\nContent-Length: 9\r\n\r\n123456789")
              .startsWith("HTTP/1.1 413"));
    CHECK(sendRawHttp(port, "PATCH /patch-limit HTTP/1.1\r\nHost: localhost\r\nContent-Length: 7\r\n\r\n1234567")
              .startsWith("HTTP/1.1 413"));

    server.setMaxBodySize(64);
    server.post(
        "/upload-large",
        Kite::MaxBodySize{4096},
        Kite::RouteTimeout{2000},
        [](const HttpRequest& req) { return HttpResponse::ok(String("UPLOADED:") + String::number(req.body().size())); }
    );
    const String bigPayload(512, 'A');
    CHECK(sendRawHttp(port, String("POST /echo HTTP/1.1\r\nHost: localhost\r\nContent-Length: 512\r\n\r\n") + bigPayload)
              .startsWith("HTTP/1.1 413"));
    CHECK(sendRawHttp(
              port, String("POST /upload-large HTTP/1.1\r\nHost: localhost\r\nContent-Length: 512\r\n\r\n") + bigPayload
          )
              .endsWith("UPLOADED:512"));
    server.setMaxBodySize(16u * 1024u * 1024u);

    // 408 Request Timeout dla Content-Length oraz dla chunked
    {
        TcpSocket slowClient;
        CHECK(slowClient.connectToHost(HostAddress::LocalHost, port, 3000));
        slowClient.write("POST /fast-timeout HTTP/1.1\r\nHost: localhost\r\nContent-Length: 100\r\n\r\npartial");
        ByteArray timeoutResp;
        while (slowClient.waitForReadyRead(5000))
        {
            ByteArray chunk = slowClient.readAll(0);
            if (chunk.isEmpty())
                break;
            timeoutResp.append(chunk);
        }
        CHECK(timeoutResp.toString().startsWith("HTTP/1.1 408"));
    }
    {
        TcpSocket slowChunkClient;
        CHECK(slowChunkClient.connectToHost(HostAddress::LocalHost, port, 3000));
        slowChunkClient.write("POST /chunk-timeout HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nab");
        ByteArray timeoutResp;
        while (slowChunkClient.waitForReadyRead(5000))
        {
            ByteArray chunk = slowChunkClient.readAll(0);
            if (chunk.isEmpty())
                break;
            timeoutResp.append(chunk);
        }
        CHECK(timeoutResp.toString().startsWith("HTTP/1.1 408"));
    }

    server.stop();
    return 0;
}
static int testKeepAliveLargePayloadAndConcurrency()
{
    HttpServer server;
    server.setThreadPoolSize(4);

    server.get("/files/*", [](const HttpRequest& req) {
        return HttpResponse::ok(String("SUB:") + req.subPath());
    });
    server.post("/big-body", [](const HttpRequest& req) {
        return HttpResponse::ok(String("LEN:") + String::number(req.body().size()));
    });
    server.any("/echo-method", [](const HttpRequest& req) {
        return HttpResponse::ok(req.method() + ":" + req.param("id") + ":" + req.bodyText());
    });

    CHECK(server.listen(HostAddress::LocalHost, 0));
    const uint16_t port = server.serverPort();
    CHECK(port > 0);

    // 1. Multiple pipelined requests over a single Connection: keep-alive socket
    {
        TcpSocket kaSock;
        CHECK(kaSock.connectToHost(HostAddress::LocalHost, port, 1000));
        for (int i = 0; i < 4; ++i)
        {
            const bool isLast = (i == 3);
            const String req = String("GET /files/item_") + String::number(i) + " HTTP/1.1\r\nHost: localhost\r\n" +
                               (isLast ? "Connection: close\r\n\r\n" : "Connection: keep-alive\r\n\r\n");
            CHECK(kaSock.write(req.view(), 1000) == static_cast<Kite::int64>(req.size()));
            CHECK(kaSock.waitForReadyRead(1000));
            const String partResp = kaSock.readAll(150).toString();
            CHECK(partResp.contains(String("SUB:item_") + String::number(i)));
            if (!isLast)
                CHECK(partResp.contains("Connection: keep-alive"));
        }
        kaSock.disconnectFromHost();
    }

    // 2. Large 1 MB payload
    {
        const ByteArray payload(1024 * 1024, 'Z');
        TcpSocket c;
        CHECK(c.connectToHost(HostAddress::LocalHost, port, 2000));
        const String hdr = "POST /big-body HTTP/1.1\r\nHost: localhost\r\nContent-Length: " +
                           String::number(payload.size()) + "\r\n\r\n";
        CHECK(c.write(hdr.view(), 2000) == static_cast<Kite::int64>(hdr.size()));
        CHECK(c.write(payload.view(), 5000) == static_cast<Kite::int64>(payload.size()));
        ByteArray resp;
        while (c.waitForReadyRead(2000))
        {
            ByteArray ch = c.readAll(0);
            if (ch.isEmpty())
                break;
            resp.append(ch);
        }
        CHECK(resp.toString().endsWith("LEN:1048576"));
    }

    // 3. Concurrent multi-threaded requests via raw TcpSocket (48 parallel clients)
    {
        Kite::AtomicInt burstOk{0};
        Kite::ThreadGroup<> burstClients;
        for (int i = 0; i < 48; ++i)
        {
            burstClients.add([port, i, &burstOk](Kite::Thread&) {
                const String r = sendRawHttp(
                    port,
                    "GET /files/worker_" + String::number(i) + " HTTP/1.1\r\nHost: localhost\r\n\r\n"
                );
                if (r.endsWith("SUB:worker_" + String::number(i)))
                    burstOk.fetch_add(1);
            });
        }
        burstClients.startAll();
        burstClients.waitAll();
        CHECK(burstOk.load() == 48);
    }

    // 4. Concurrent Kite::HttpClient requests (GET, POST, PUT, DELETE in parallel)
    {
        Kite::AtomicInt httpClientOk{0};
        Kite::ThreadGroup<> httpClients;
        const String baseUrl = String("http://127.0.0.1:") + String::number(port);
        for (int i = 0; i < 24; ++i)
        {
            httpClients.add([&baseUrl, i, &httpClientOk](Kite::Thread&) {
                const String idStr = String::number(i);
                const String url = baseUrl + "/echo-method?id=" + idStr;
                Kite::ClientResponse res;
                String expected;
                if (i % 4 == 0)
                {
                    res = Kite::Get(url);
                    expected = "GET:" + idStr + ":";
                }
                else if (i % 4 == 1)
                {
                    res = Kite::Post(url, Kite::Body("p" + idStr));
                    expected = "POST:" + idStr + ":p" + idStr;
                }
                else if (i % 4 == 2)
                {
                    res = Kite::Put(url, Kite::Body("u" + idStr));
                    expected = "PUT:" + idStr + ":u" + idStr;
                }
                else
                {
                    res = Kite::Delete(url);
                    expected = "DELETE:" + idStr + ":";
                }
                if (res.ok() && res.body.toString() == expected)
                    httpClientOk.fetch_add(1);
            });
        }
        httpClients.startAll();
        httpClients.waitAll();
        CHECK(httpClientOk.load() == 24);
    }

    // 5. Bezpieczny restart serwera stop() -> listen() -> stop()
    server.stop();
    CHECK(!server.isListening());
    CHECK(server.listen(HostAddress::LocalHost, 0));
    const uint16_t restartedPort = server.serverPort();
    CHECK(restartedPort > 0);
    CHECK(sendRawHttp(restartedPort, "GET /files/after_restart HTTP/1.1\r\nHost: localhost\r\n\r\n")
              .endsWith("SUB:after_restart"));

    server.stop();
    CHECK(!server.isListening());
    return 0;
}

int main()
{
    int rc = testConfigurationAndResponseBuilders();
    if (rc != 0)
        return rc;

    rc = testRoutingAndHttpMethods();
    if (rc != 0)
        return rc;

    rc = testQueryHeadersCookiesAndBodies();
    if (rc != 0)
        return rc;

    rc = testErrorsLimitsTimeoutsAndChunked();
    if (rc != 0)
        return rc;

    rc = testKeepAliveLargePayloadAndConcurrency();
    if (rc != 0)
        return rc;

    {
        const String tmpRoot = Dir::tempPath() + "/kite_http_static_range_test";
        Dir().mkpath(tmpRoot);
        const String indexFile = tmpRoot + "/index.html";
        const String mediaFile = tmpRoot + "/clip.bin";

        CHECK(File::writeText(indexFile, "<h1>Index OK</h1>"));

        ByteArray payload;
        payload.resizeUninitialized(100000);
        for (sizetype i = 0; i < payload.size(); ++i)
            payload[i] = static_cast<char>('A' + (i % 26));
        CHECK(File::writeBytes(mediaFile, payload));

        HttpServer staticServer;
        staticServer.setThreadPoolSize(2);
        staticServer.setRawNotFoundHandler([tmpRoot](const HttpRequest& req, TcpSocket& socket) {
            HttpServer::serveStaticDirectory(req, socket, tmpRoot);
        });
        CHECK(staticServer.listen(HostAddress::LocalHost, 0));
        const uint16_t sPort = staticServer.serverPort();

        // 1. Directory index resolution + ETag + Last-Modified
        const String idxResp = sendRawHttp(sPort, "GET / HTTP/1.1\r\nHost: localhost\r\n\r\n");
        CHECK(idxResp.startsWith("HTTP/1.1 200 OK"));
        CHECK(idxResp.contains("Accept-Ranges: bytes"));
        CHECK(idxResp.contains("ETag: \""));
        CHECK(idxResp.contains("Last-Modified: "));
        CHECK(idxResp.endsWith("<h1>Index OK</h1>"));

        // Extract ETag from response
        const auto etagPos = idxResp.indexOf("ETag: ");
        CHECK(etagPos != String::npos);
        const auto etagEnd = idxResp.indexOf("\r\n", etagPos + 6);
        const String etagVal = idxResp.mid(etagPos + 6, etagEnd - (etagPos + 6));

        // 2. Conditional GET -> 304 Not Modified
        const String notModResp = sendRawHttp(
            sPort,
            "GET / HTTP/1.1\r\nHost: localhost\r\nIf-None-Match: " + etagVal + "\r\n\r\n"
        );
        CHECK(notModResp.startsWith("HTTP/1.1 304 Not Modified"));
        CHECK(notModResp.endsWith("\r\n\r\n"));

        // 3. HEAD request -> 200 OK with full Content-Length and empty body
        const String headResp = sendRawHttp(sPort, "HEAD /clip.bin HTTP/1.1\r\nHost: localhost\r\n\r\n");
        CHECK(headResp.startsWith("HTTP/1.1 200 OK"));
        CHECK(headResp.contains("Content-Length: 100000\r\n"));
        CHECK(headResp.endsWith("\r\n\r\n"));

        // 4. Single byte range -> 206 Partial Content across multi-chunk boundary
        const String rangeResp = sendRawHttp(
            sPort,
            "GET /clip.bin HTTP/1.1\r\nHost: localhost\r\nRange: bytes=10-40009\r\n\r\n"
        );
        CHECK(rangeResp.startsWith("HTTP/1.1 206 Partial Content"));
        CHECK(rangeResp.contains("Content-Range: bytes 10-40009/100000\r\n"));
        CHECK(rangeResp.contains("Content-Length: 40000\r\n"));
        const auto bodySep = rangeResp.indexOf("\r\n\r\n");
        CHECK(bodySep != String::npos);
        const String rangeBody = rangeResp.mid(bodySep + 4);
        CHECK(rangeBody.size() == 40000);
        CHECK(rangeBody[0] == static_cast<char>('A' + (10 % 26)));
        CHECK(rangeBody[39999] == static_cast<char>('A' + (40009 % 26)));

        // 5. Suffix byte range -> last 5 bytes
        const String suffixResp = sendRawHttp(
            sPort,
            "GET /clip.bin HTTP/1.1\r\nHost: localhost\r\nRange: bytes=-5\r\n\r\n"
        );
        CHECK(suffixResp.startsWith("HTTP/1.1 206 Partial Content"));
        CHECK(suffixResp.contains("Content-Range: bytes 99995-99999/100000\r\n"));

        // 6. Unsatisfiable byte range -> 416 Range Not Satisfiable
        const String badRangeResp = sendRawHttp(
            sPort,
            "GET /clip.bin HTTP/1.1\r\nHost: localhost\r\nRange: bytes=200000-200010\r\n\r\n"
        );
        CHECK(badRangeResp.startsWith("HTTP/1.1 416 Range Not Satisfiable"));
        CHECK(badRangeResp.contains("Content-Range: bytes */100000\r\n"));

        // 7. Path traversal protection
        const String traversalResp = sendRawHttp(sPort, "GET /../secret.txt HTTP/1.1\r\nHost: localhost\r\n\r\n");
        CHECK(traversalResp.startsWith("HTTP/1.1 400 ") || traversalResp.startsWith("HTTP/1.1 404 "));

        staticServer.stop();
        File::remove(indexFile);
        File::remove(mediaFile);
        Dir(tmpRoot).removeRecursively();
    }

    // Auto-gzip negotiation tests
    {
        HttpServer gzServer;
        gzServer.setThreadPoolSize(2);
        gzServer.setGzipEnabled(true);
        gzServer.setGzipMinLength(512);

        String largeJson = "{\"items\":[";
        for (int i = 0; i < 60; ++i)
        {
            if (i > 0)
                largeJson += ",";
            largeJson += "{\"id\":" + String::number(i) + ",\"status\":\"active_stream_ok\"}";
        }
        largeJson += "]}";

        gzServer.get("/api/large.json", [largeJson](const HttpRequest&) {
            return HttpResponse::json(largeJson);
        });
        gzServer.get("/api/small.json", [](const HttpRequest&) {
            return HttpResponse::json("{\"ok\":true}");
        });

        CHECK(gzServer.listen(HostAddress::LocalHost, 0));
        const uint16_t gzPort = gzServer.serverPort();

        const auto gzResp = Kite::Get(
            "http://127.0.0.1:" + String::number(gzPort) + "/api/large.json",
            Kite::Header{{"Accept-Encoding", "gzip, deflate"}}
        );
        CHECK(gzResp.statusCode == 200);
        CHECK(gzResp.body == largeJson);

        const String rawGz = sendRawHttp(
            gzPort,
            "GET /api/large.json HTTP/1.1\r\nHost: localhost\r\nAccept-Encoding: gzip\r\n\r\n"
        );
        CHECK(rawGz.contains("Content-Encoding: gzip\r\n"));
        CHECK(rawGz.contains("Vary: Accept-Encoding\r\n"));

        const String rawSmall = sendRawHttp(
            gzPort,
            "GET /api/small.json HTTP/1.1\r\nHost: localhost\r\nAccept-Encoding: gzip\r\n\r\n"
        );
        CHECK(!rawSmall.contains("Content-Encoding: gzip"));

        gzServer.stop();
    }

    return 0;
}
