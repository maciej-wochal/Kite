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

int runWebServerAuthAndVhostTests(
    const String& tmpRoot,
    const String& mainConfPath,
    HttpServer& backend,
    WebServer& edge,
    const String& edgeBase
)
{
    auto writeText = [](StringView p, StringView txt) {
        File f(p, File::WriteOnly);
        f.write(txt);
    };
    String semErr;
    // 5) Shared-port virtual hosting (`server_name` exact, wildcard `*.media.kite.local`, and `default_server`)
    writeText(
        mainConfPath,
        "http {\n"
        "    server {\n"
        "        listen 80 default_server;\n"
        "        server_name _;\n"
        "        location /whoami {\n"
        "            return 200 vhost-default;\n"
        "        }\n"
        "    }\n"
        "    server {\n"
        "        listen 80;\n"
        "        server_name app.kite.local;\n"
        "        location /whoami {\n"
        "            return 200 vhost-app;\n"
        "        }\n"
        "    }\n"
        "    server {\n"
        "        listen 80;\n"
        "        server_name *.media.kite.local;\n"
        "        location /whoami {\n"
        "            return 200 vhost-media-wildcard;\n"
        "        }\n"
        "    }\n"
        "}\n"
    );
    CHECK(edge.loadAllFromFile(mainConfPath));

    const auto rApp = Kite::Get(edgeBase + "/whoami", Header{{"Host", "app.kite.local"}});
    CHECK(rApp.statusCode == 200);
    CHECK(rApp.body == "vhost-app");

    const auto rMedia = Kite::Get(edgeBase + "/whoami", Header{{"Host", "edge1.media.kite.local:8080"}});
    CHECK(rMedia.statusCode == 200);
    CHECK(rMedia.body == "vhost-media-wildcard");

    const auto rFallback = Kite::Get(edgeBase + "/whoami", Header{{"Host", "unknown.other.org"}});
    CHECK(rFallback.statusCode == 200);
    CHECK(rFallback.body == "vhost-default");

    // Duplicate server_name on the same port must be rejected by validateSemantics
    const String dupVhost = tmpRoot + "/dup_vhost.conf";
    writeText(
        dupVhost,
        "http {\n"
        "    server { listen 80; server_name app.kite.local; location / { return 200 a; } }\n"
        "    server { listen 80; server_name app.kite.local; location / { return 200 b; } }\n"
        "}\n"
    );
    CHECK(!WebServerConfig::validateFile(dupVhost, &semErr));
    CHECK(semErr.contains("Duplicate server_name"));

    // 6) Full `add_header` (including `always` flag) + automatic CORS `OPTIONS` preflight (204 No Content)
    writeText(
        mainConfPath,
        "http {\n"
        "    map $http_origin $cors_allow {\n"
        "        default \"\";\n"
        "        ~^https://(app\\.)?kite\\.local$ $http_origin;\n"
        "    }\n"
        "    server {\n"
        "        listen 80;\n"
        "        location /api/ {\n"
        "            add_header Access-Control-Allow-Origin $cors_allow always;\n"
        "            add_header X-Edge-Cache MISS;\n"
        "            proxy_pass http://127.0.0.1:" + String::number(backend.serverPort()) + "/;\n"
        "        }\n"
        "    }\n"
        "}\n"
    );
    CHECK(edge.loadAllFromFile(mainConfPath));

    const auto preflightResp = Kite::HttpOptions(
        edgeBase + "/api/info",
        Header{{"Origin", "https://kite.local"}}
    );
    CHECK(preflightResp.statusCode == 204);
    CHECK(preflightResp.header("Access-Control-Allow-Origin") == "https://kite.local");
    CHECK(preflightResp.header("Access-Control-Allow-Methods").contains("GET"));

    const auto proxiedCors = Kite::Get(
        edgeBase + "/api/info",
        Header{{"Origin", "https://kite.local"}, {"Accept-Language", "pl"}}
    );
    CHECK(proxiedCors.statusCode == 200);
    CHECK(proxiedCors.header("Access-Control-Allow-Origin") == "https://kite.local");
    CHECK(proxiedCors.header("X-Edge-Cache") == "MISS");

#ifdef KITE_ENABLE_SSL
    // 7) auth_basic (.htpasswd with {SHA256}), auth_jwt (HS256), and access_log + log_format
    const String htpasswdPath = tmpRoot + "/.htpasswd";
    const String passSha256B64 = Kite::Hash::hash(ByteArrayView("s3cr3t!"), Kite::Hash::Sha256).toBase64();
    writeText(htpasswdPath, "alice:{SHA256}" + passSha256B64 + "\n");

    const String jwtSecret = "super-secret-jwt-hmac-key-2026";
    auto makeJwtHs256 = [&](int64 expEpoch, StringView sub, StringView iss, StringView alg = "HS256") -> String {
        auto toB64Url = [](const ByteArray& raw) -> String {
            String b64 = raw.toBase64();
            String out;
            out.reserve(b64.size());
            for (sizetype i = 0; i < b64.size(); ++i)
            {
                const char c = b64[i];
                if (c == '+')
                    out.append('-');
                else if (c == '/')
                    out.append('_');
                else if (c != '=')
                    out.append(c);
            }
            return out;
        };
        const String hdrJson = "{\"alg\":\"" + String(alg) + "\",\"typ\":\"JWT\"}";
        const String payJson = "{\"sub\":\"" + String(sub) + "\",\"iss\":\"" + String(iss) +
                               "\",\"exp\":" + String::number(expEpoch) + "}";
        const String hPart = toB64Url(ByteArray(hdrJson.view()));
        const String pPart = toB64Url(ByteArray(payJson.view()));
        const String signingInput = hPart + "." + pPart;
        const ByteArray mac = Kite::Hash::hmacSha256(
            ByteArrayView(jwtSecret.data(), jwtSecret.size()),
            ByteArrayView(signingInput.data(), signingInput.size())
        );
        return signingInput + "." + toB64Url(mac);
    };

    const String accessLogPath = tmpRoot + "/logs/access.log";
    writeText(
        mainConfPath,
        "http {\n"
        "    log_format audit '$remote_addr $remote_user \"$request\" $status $body_bytes_sent $request_time';\n"
        "    access_log " + accessLogPath + " audit;\n"
        "    server {\n"
        "        listen 80;\n"
        "        location /admin/ {\n"
        "            auth_basic \"Admin Area\";\n"
        "            auth_basic_user_file " + htpasswdPath + ";\n"
        "            proxy_pass http://127.0.0.1:" + String::number(backend.serverPort()) + "/;\n"
        "        }\n"
        "        location /jwt/ {\n"
        "            auth_jwt \"API Area\";\n"
        "            auth_jwt_secret \"" + jwtSecret + "\";\n"
        "            auth_jwt_issuer \"kite-auth\";\n"
        "            proxy_pass http://127.0.0.1:" + String::number(backend.serverPort()) + "/;\n"
        "        }\n"
        "    }\n"
        "}\n"
    );
    CHECK(edge.loadAllFromFile(mainConfPath));

    const auto basicUnauth = Kite::Get(edgeBase + "/admin/info");
    CHECK(basicUnauth.statusCode == 401);
    CHECK(basicUnauth.header("WWW-Authenticate").contains("Basic realm=\"Admin Area\""));

    const String badCredsB64 = ByteArray("alice:wrongpass").toBase64();
    const auto basicBad = Kite::Get(edgeBase + "/admin/info", Header{{"Authorization", "Basic " + badCredsB64}});
    CHECK(basicBad.statusCode == 401);

    const String goodCredsB64 = ByteArray("alice:s3cr3t!").toBase64();
    const auto basicOk = Kite::Get(edgeBase + "/admin/info", Header{{"Authorization", "Basic " + goodCredsB64}});
    CHECK(basicOk.statusCode == 200);

    const int64 nowSec = Kite::DateTime::currentDateTimeUtc().toSecsSinceEpoch();
    const String validJwt = makeJwtHs256(nowSec + 300, "bob@kite", "kite-auth", "HS256");
    const auto jwtOk = Kite::Get(edgeBase + "/jwt/info", Header{{"Authorization", "Bearer " + validJwt}});
    CHECK(jwtOk.statusCode == 200);

    const String expiredJwt = makeJwtHs256(nowSec - 60, "bob@kite", "kite-auth", "HS256");
    const auto jwtExpired = Kite::Get(edgeBase + "/jwt/info", Header{{"Authorization", "Bearer " + expiredJwt}});
    CHECK(jwtExpired.statusCode == 401);
    CHECK(jwtExpired.header("WWW-Authenticate").contains("Bearer realm=\"API Area\""));

    const String noneAlgJwt = makeJwtHs256(nowSec + 300, "bob@kite", "kite-auth", "none");
    const auto jwtNone = Kite::Get(edgeBase + "/jwt/info", Header{{"Authorization", "Bearer " + noneAlgJwt}});
    CHECK(jwtNone.statusCode == 401);

    edge.flushAccessLogs();
    File logFile(accessLogPath);
    CHECK(logFile.open(File::ReadOnly));
    const String logContents = logFile.readAll();
    logFile.close();
    CHECK(logContents.contains("alice \"GET /admin/info HTTP/1.1\" 200"));
    CHECK(logContents.contains("bob@kite \"GET /jwt/info HTTP/1.1\" 200"));
    CHECK(logContents.contains("\"GET /jwt/info HTTP/1.1\" 401"));

    const String badAuthConf = tmpRoot + "/bad_auth.conf";
    writeText(
        badAuthConf,
        "http {\n"
        "    server {\n"
        "        listen 80;\n"
        "        location / {\n"
        "            auth_basic \"Restricted\";\n"
        "            return 200 \"ok\";\n"
        "        }\n"
        "    }\n"
        "}\n"
    );
    String authErr;
    CHECK(!WebServerConfig::validateFile(badAuthConf, &authErr));
    CHECK(authErr.contains("auth_basic_user_file"));
#endif

    const String badLogFmtConf = tmpRoot + "/bad_logfmt.conf";
    writeText(
        badLogFmtConf,
        "http {\n"
        "    access_log /tmp/test.log nonexistent_fmt;\n"
        "    server { listen 80; location / { return 200 \"ok\"; } }\n"
        "}\n"
    );
    String logFmtErr;
    CHECK(!WebServerConfig::validateFile(badLogFmtConf, &logFmtErr));
    CHECK(logFmtErr.contains("Undefined log_format"));

#ifdef KITE_ENABLE_SSL
    // 8) Asymmetric JWT (RS256 & ES256) via JwtSigner + JwtVerifier + auth_jwt_public_key_file
    auto generatePemPair = [](bool isEc) -> Pair<String, String> {
        const PrivateKey priv = isEc ? PrivateKey::generateEc("prime256v1") : PrivateKey::generateRsa(2048);
        if (!priv.isValid())
            return {};
        return {priv.toPEM(), priv.toPublicKey().toPEM()};
    };

    const auto rsaKeys = generatePemPair(false);
    CHECK(!rsaKeys.first.isEmpty() && !rsaKeys.second.isEmpty());
    const String rsaPubPath = tmpRoot + "/rsa_public.pem";
    writeText(rsaPubPath, rsaKeys.second);

    Kite::JwtSigner rsSigner;
    CHECK(rsSigner.configurePemPrivateKey(Kite::JwtAlgorithm::RS256, rsaKeys.first.view()));
    Kite::JsonObject extraClaims;
    extraClaims.insert("room", "studio-1");
    const String rsToken = rsSigner.signToken("streamer-42", 300, "kite-idp", extraClaims);
    CHECK(!rsToken.isEmpty());

    Kite::JwtVerifier rsVerifier;
    CHECK(rsVerifier.loadPublicKeyFromFile(rsaPubPath.view(), "kite-idp"));
    String verifiedSub;
    Kite::JsonObject verifiedClaims;
    CHECK(rsVerifier.verifyToken(rsToken.view(), &verifiedSub, &verifiedClaims));
    CHECK(verifiedSub == "streamer-42");
    CHECK(verifiedClaims.value("room").toString() == "studio-1");

    // Algorithm confusion defense: HS256 token signed with public key PEM must be rejected by RS256 verifier
    Kite::JwtSigner confusedSigner;
    confusedSigner.configureHs256(rsaKeys.second.view());
    const String confusedToken = confusedSigner.signToken("attacker", 300, "kite-idp");
    CHECK(!rsVerifier.verifyToken(confusedToken.view()));

    // ES256 (ECDSA P-256) round-trip
    const auto ecKeys = generatePemPair(true);
    CHECK(!ecKeys.first.isEmpty() && !ecKeys.second.isEmpty());
    Kite::JwtSigner esSigner;
    CHECK(esSigner.configurePemPrivateKey(Kite::JwtAlgorithm::ES256, ecKeys.first.view()));
    const String esToken = esSigner.signToken("ec-client", 300, "kite-idp");
    Kite::JwtVerifier esVerifier;
    CHECK(esVerifier.configurePublicKeyPem(ecKeys.second.view(), "kite-idp"));
    String ecSub;
    CHECK(esVerifier.verifyToken(esToken.view(), &ecSub));
    CHECK(ecSub == "ec-client");

    // Edge integration with auth_jwt_public_key_file
    writeText(
        mainConfPath,
        "http {\n"
        "    server {\n"
        "        listen 80;\n"
        "        location /oidc/ {\n"
        "            auth_jwt \"OIDC Realm\";\n"
        "            auth_jwt_public_key_file " + rsaPubPath + ";\n"
        "            auth_jwt_issuer \"kite-idp\";\n"
        "            proxy_pass http://127.0.0.1:" + String::number(backend.serverPort()) + "/;\n"
        "        }\n"
        "    }\n"
        "}\n"
    );
    CHECK(edge.loadAllFromFile(mainConfPath));
    const auto oidcOk = Kite::Get(edgeBase + "/oidc/info", Header{{"Authorization", "Bearer " + rsToken}});
    CHECK(oidcOk.statusCode == 200);
    const auto oidcConfused = Kite::Get(edgeBase + "/oidc/info", Header{{"Authorization", "Bearer " + confusedToken}});
    CHECK(oidcConfused.statusCode == 401);
#endif

    return 0;
}


