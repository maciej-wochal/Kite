# Reverse Proxy, Security Primitives & OAuth2 (`HttpProxy`, `HttpSecurity`, `OAuth2`)

Kite provides composable, production-ready building blocks for traffic routing, API protection, authentication, and OAuth2 authorization flows:

- **`Kite::HttpProxy`** (`#include <Kite/HttpProxy.h>`) — Embeddable HTTP/HTTPS reverse proxy with upstream load balancing, passive health-check failover, upstream keep-alive connection pooling, `X-Forwarded-*` header injection, and full-duplex WebSocket / HTTP CONNECT tunneling.
- **`Kite::HttpSecurity`** (`#include <Kite/HttpSecurity.h>`) — IPv4/IPv6 CIDR `AccessControlList`, per-key `LeakyBucketRateLimiter`, constant-time `HtpasswdVerifier`, and RFC 7519 `JwtSigner` / `JwtVerifier` (`HS256`, `RS256`, `ES256`).
- **`Kite::OAuth2`** (`#include <Kite/OAuth2.h>`) — RFC 7636 PKCE authorization code client with built-in local callback listener, token persistence/refresh, and automatic provider discovery for Gmail, Microsoft Outlook/365, and Yahoo (`XOAUTH2` SMTP).

> **Tip:** If you want these components wired together automatically via declarative configuration files (`server.conf`) or typed `WebServerConfig` structs with live hot-reload, see [`docs/WEB_SERVER.md`](WEB_SERVER.md). Use `HttpProxy` and `HttpSecurity` directly when you want fine-grained programmatic control inside an existing `HttpServer`.

---

## 1. Programmatic Reverse Proxy (`Kite::HttpProxy`)

`HttpProxy` attaches cleanly to any `Kite::HttpServer` instance (`proxy.attachTo(server)`). It forwards matching HTTP requests to single backends or named `UpstreamGroup` pools while transparently upgrading `Upgrade: websocket` and `CONNECT` connections into multiplexed full-duplex tunnels.

### Upstream Load Balancing & Failover

```cpp
#include <Kite/Kite.h>

int main()
{
    HttpServer server;
    HttpProxy proxy;

    // 1. Configure an upstream pool with weighted least-connections & backup failover
    Kite::UpstreamGroup apiPool;
    apiPool.name = "api_cluster";
    apiPool.policy = Kite::LoadBalancePolicy::LeastConnections;
    apiPool.servers.append(Kite::UpstreamServer{"http://10.0.1.10:8080", /*weight=*/3, /*maxFails=*/3, /*failTimeoutMs=*/10000, /*backup=*/false});
    apiPool.servers.append(Kite::UpstreamServer{"http://10.0.1.11:8080", /*weight=*/2, /*maxFails=*/3, /*failTimeoutMs=*/10000, /*backup=*/false});
    apiPool.servers.append(Kite::UpstreamServer{"http://10.0.1.99:8080", /*weight=*/1, /*maxFails=*/3, /*failTimeoutMs=*/10000, /*backup=*/true});
    proxy.addUpstream(std::move(apiPool));

    // 2. Global IP ACL and leaky-bucket rate limit (50 req/s, burst 100)
    proxy.allowIp("10.0.0.0/8");
    proxy.allowIp("127.0.0.1");
    proxy.setRateLimit(50.0, 100.0);

    // 3. Route /api/* to the upstream pool (strip "/api" prefix)
    ProxyOptions apiOpts;
    apiOpts.stripPrefix = "/api";
    apiOpts.connectTimeoutMs = 3000;
    apiOpts.ioTimeoutMs = 15000;
    proxy.routeToUpstream("/api/*", "api_cluster", apiOpts);

    // 4. Route WebSocket traffic directly to a real-time worker
    ProxyOptions wsOpts;
    wsOpts.allowWebSocketUpgrade = true;
    proxy.route("/ws/*", "http://10.0.1.20:9000", wsOpts);

    // 5. Optional access logger
    proxy.setAccessLogger([](const String& method, const String& path, const String& target, int status) {
        println("{} {} -> {} [{}]", method, path, target, status);
    });

    proxy.attachTo(server);
    server.listen(HostAddress::Any, 8080);

    println("Reverse proxy listening on :{}", server.serverPort());
    // ... run application loop ...
    server.stop();
    return 0;
}
```

### Key `ProxyOptions` Fields

| Option | Default | Description |
| :--- | :--- | :--- |
| `stripPrefix` | `""` | Prefix removed from the incoming path before forwarding to the upstream target. |
| `connectTimeoutMs` | `5000` | Maximum time in milliseconds to establish an upstream TCP/TLS connection. |
| `ioTimeoutMs` | `15000` | Maximum time in milliseconds to wait for upstream socket I/O. |
| `allowWebSocketUpgrade` | `true` | Automatically switches `Upgrade: websocket` requests into full-duplex multiplexed tunnels. |
| `verifyUpstreamSsl` | `true` | Verifies TLS certificates when proxying to `https://` upstreams. |
| `addForwardedHeaders` | `true` | Injects `X-Forwarded-For`, `X-Forwarded-Proto`, `X-Forwarded-Host`, and `X-Real-IP`. |
| `rateLimitPerSec` / `rateLimitBurst` | `0.0` | Per-route leaky-bucket rate limit (overrides global `setRateLimit` for that route). |
| `allowedCidrs` / `deniedCidrs` | empty | Per-route IPv4/IPv6 CIDR access control rules. |

---

## 2. Security Primitives (`Kite::HttpSecurity`)

All security primitives in `Kite/HttpSecurity.h` are thread-safe and can be used standalone inside custom `HttpServer` routes or middlewares.

### IPv4 & IPv6 CIDR Access Control (`AccessControlList`)

Rules are evaluated top-to-bottom (`first match wins`). If no rule matches, access is allowed unless an explicit `deny all` rule is added at the end:

```cpp
AccessControlList acl;
acl.addRule(AccessControlList::Action::Allow, "127.0.0.1");
acl.addRule(AccessControlList::Action::Allow, "10.0.0.0/8");
acl.addRule(AccessControlList::Action::Allow, "2001:db8::/32");
acl.addRule(AccessControlList::Action::Deny,  "all");

server.get("/internal", [&acl](const HttpRequest& req) {
    if (!acl.isAllowed(req.peerAddress().toString()))
        return HttpResponse(403, "Forbidden");
    return HttpResponse::ok("Allowed");
});
```

### Leaky-Bucket Rate Limiting (`LeakyBucketRateLimiter`)

`LeakyBucketRateLimiter` tracks token buckets per client key (for example client IP address or API key) in a thread-safe map with automatic stale-bucket eviction:

```cpp
// 10 requests/sec sustained rate, burst capacity of 25 requests
LeakyBucketRateLimiter limiter(10.0, 25.0);

server.get("/api/search", [&limiter](const HttpRequest& req) {
    if (!limiter.allow(req.peerAddress().toString()))
        return HttpResponse(429, "Too Many Requests");

    return HttpResponse::json(R"({"results":[]})");
});
```

### HTTP Basic Authentication (`HtpasswdVerifier`)

Supports standard `.htpasswd` entries generated by `htpasswd` (`$2y$`/`$2b$` bcrypt, `$apr1$` Apache MD5, `$5$`/`$6$` SHA-256/512 crypt, `{SHA}`, and plaintext) using constant-time comparison:

```cpp
HtpasswdVerifier htpasswd;
htpasswd.loadFromFile("/etc/kite/.htpasswd");

server.get("/admin", [&htpasswd](const HttpRequest& req) {
    String authenticatedUser;
    if (!htpasswd.verifyAuthorizationHeader(req.header("Authorization"), &authenticatedUser))
    {
        HttpResponse res(401, "Unauthorized");
        res.setHeader("WWW-Authenticate", R"(Basic realm="Admin Area")");
        return res;
    }
    return HttpResponse::ok("Welcome, " + authenticatedUser);
});
```

### JWT Signing & Verification (`JwtSigner` & `JwtVerifier`)

`JwtSigner` and `JwtVerifier` support symmetric **HS256** as well as asymmetric **RS256** and **ES256** tokens with strict algorithm enforcement (preventing `alg: none` or key-confusion attacks) and automatic `exp` / `nbf` / `iss` claim validation:

```cpp
// 1. Issue signed tokens (HS256 or RS256/ES256 PEM private key)
JwtSigner signer;
signer.configureHs256("super-secret-signing-key-at-least-32-bytes");
// Or asymmetric: signer.loadPrivateKeyFromFile(JwtAlgorithm::RS256, "/etc/kite/jwt_private.pem");

JsonObject extraClaims;
extraClaims.insert("role", "operator");
const String token = signer.signToken("user-42", /*ttlSeconds=*/3600, "https://example.com", extraClaims);

// 2. Verify incoming Bearer tokens
JwtVerifier verifier;
verifier.configure("super-secret-signing-key-at-least-32-bytes", "https://example.com");
// Or asymmetric: verifier.loadPublicKeyFromFile("/etc/kite/jwt_public.pem", "https://example.com");

server.get("/api/profile", [&verifier](const HttpRequest& req) {
    String subject;
    JsonObject claims;
    if (!verifier.verifyAuthorizationHeader(req.header("Authorization"), &subject, &claims))
        return HttpResponse(401, "Invalid or expired Bearer token");

    return HttpResponse::json(format(R"({{"user":"{}","role":"{}"}})", subject, claims.value("role").toString()));
});
```

---

## 3. OAuth2 PKCE & Mail Auto-Discovery (`Kite::OAuth2`)

`OAuth2Client` implements the RFC 7636 Authorization Code + PKCE flow with a built-in loopback HTTP callback server, automatic `state` CSRF verification, JSON token serialization, and token refresh.

### Interactive OAuth2 PKCE Flow + SMTP `XOAUTH2`

```cpp
#include <Kite/Kite.h>

int main()
{
    const String email = "alice@gmail.com";
    const String clientId = Kite::Env::get("OAUTH_CLIENT_ID");
    const String clientSecret = Kite::Env::get("OAUTH_CLIENT_SECRET");

    // 1. Auto-discover OAuth2 endpoints & SMTP server settings from email domain
    OAuth2MailProfile profile = OAuth2AutoDiscovery::discoverForEmail(email, clientId, clientSecret);
    if (!profile.isValid())
    {
        eprintln("Unsupported provider for {}", email);
        return 1;
    }

    // 2. Run PKCE authorization flow (starts temporary local listener on 127.0.0.1)
    OAuth2Result authRes = OAuth2Client::authorizeInteractive(
        profile.oauth,
        [](const String& authUrl) {
            println("Open this URL in your browser to authorize:\n{}", authUrl);
        },
        /*timeoutMs=*/120000
    );

    if (!authRes.ok())
    {
        eprintln("OAuth2 error: {}", authRes.errorString);
        return 1;
    }

    // Persist token (includes accessToken, refreshToken, expiresAtEpochSec)
    File::writeText("oauth_token.json", authRes.token.toJson().toString());

    // 3. Refresh expired token automatically before sending mail
    OAuth2Token token = OAuth2Token::fromJson(JsonDocument::fromJson(File::readText("oauth_token.json")).object());
    if (token.isExpired())
    {
        OAuth2Result refreshed = OAuth2Client::refresh(profile.oauth, token.refreshToken);
        if (refreshed.ok())
        {
            token = refreshed.token;
            File::writeText("oauth_token.json", token.toJson().toString());
        }
    }

    // 4. Send email via SmtpClient using XOAUTH2
    SmtpClient smtp;
    smtp.setHost(profile.smtpHost);
    smtp.setPort(profile.smtpPort);
    smtp.setEncryptionMode(profile.useStartTls ? SmtpClient::StartTls : SmtpClient::SslTls);
    smtp.setOAuth2Credentials(email, token.accessToken);

    MailMessage msg;
    msg.setFrom(email);
    msg.addTo("bob@example.com");
    msg.setSubject("Sent via Kite OAuth2 XOAUTH2");
    msg.setText("Authenticated with RFC 7636 PKCE and XOAUTH2.");

    if (smtp.send(msg))
        println("Email sent successfully!");
    return 0;
}
```
