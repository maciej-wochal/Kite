# `Kite::WebServer` — Production HTTP/HTTPS Server & Reverse Proxy

`Kite::WebServer` (`#include <Kite/WebServer.h>` or `#include <Kite/Kite.h>`) is Kite's high-level, production-grade HTTP/HTTPS web server, reverse proxy, and edge gateway.

It unifies **three complementary configuration models** inside a single multi-threaded server:

1. **Declarative Configuration Files (`loadFromFile` / `loadAllFromFile`):** Familiar NGINX-inspired blocks (`http`, `upstream`, `map`, `server`, `location`, `include`) with strict semantic validation and zero-downtime live hot-reload (`FileSystemWatcher`, `SIGHUP`, `SIGUSR1`).
2. **Programmatic C++ Configuration (`loadConfig(WebServerConfig)`):** Strongly typed C++20 structs (`WebServerConfig`, `UpstreamGroup`, `WebServerVirtualHost`, `WebServerLocationConfig`) validated with the exact same semantic rules—no text parsing required.
3. **Direct In-Memory C++ Routes & Fallback Handlers (`get`, `post`, `put`, `patch`, `del`, `any`, `route`, `setFallbackHandler`):** Zero-overhead C++ handlers invoked directly in memory (no localhost TCP loop) that automatically persist across every `reload()`.

---

## Table of Contents

- [Architecture & Request Precedence](#architecture--request-precedence)
- [Quick Start Examples](#quick-start-examples)
  - [1. File-Driven Server + In-Memory C++ Routes + Fallback](#1-file-driven-server--in-memory-c-routes--fallback)
  - [2. Pure C++ Programmatic Configuration (`loadConfig`)](#2-pure-c-programmatic-configuration-loadconfig)
  - [3. Multi-Domain Virtual Hosting & TLS SNI](#3-multi-domain-virtual-hosting--tls-sni)
  - [4. Authentication (`auth_basic` & `auth_jwt`), Rate Limiting & CORS](#4-authentication-auth_basic--auth_jwt-rate-limiting--cors)
  - [5. Variable Mapping (`map`) & Dynamic Routing](#5-variable-mapping-map--dynamic-routing)
  - [6. Safe Atomic Config Deployment & Live Reload (`systemd` / Certbot)](#6-safe-atomic-config-deployment--live-reload-systemd--certbot)
- [Supported Configuration Directives Reference](#supported-configuration-directives-reference)
- [Supported Built-in Variables](#supported-built-in-variables)
- [Semantic Validation Rules](#semantic-validation-rules)

---

## Architecture & Request Precedence

Unlike `HttpServer` (which is a lightweight low-level HTTP router), `WebServer` uses **composition** around `HttpServer` and `HttpProxy`:

- Each `server { ... }` block compiles into an isolated `VhostRuntime` with its own route table, ACLs, rate limiters, auth verifiers, access loggers, and upstream connection pool.
- During `reload()`, `WebServer` parses and validates the new configuration off-thread, constructs the new `VhostRuntime` list, re-attaches all in-memory C++ routes and fallback handlers, and swaps the active vhost table atomically without dropping the listening socket.

### Request Evaluation Order

When an HTTP/HTTPS request arrives, `WebServer` evaluates it in the following deterministic order:

1. **TLS SNI & `Host` Virtual-Host Selection:**
   - Matches the `Host` header (or TLS SNI server name when `Host` is absent) against `server_name` entries: exact match -> longest leading wildcard (`*.example.com`) -> `default_server` -> `_` wildcard -> first `server` block.
2. **Explicit Config `return` Directives (`location ... { return ...; }`):**
   - Evaluated first so operators can enforce emergency blocks (`return 403;`), maintenance pages (`return 503;`), or canonical redirects (`return 301 https://$host$request_uri;`) from the config file without recompiling.
3. **In-Memory C++ Routes (`web.get(...)`, `web.post(...)`, `web.route(...)`, `*ForHost(...)`):**
   - Invoked directly in memory with zero TCP loopback overhead. These routes persist across every `reload()`.
4. **Declarative `location` Rules (`proxy_pass`, `root` / `alias` / `try_files`):**
   - Ordered by exact match (`=`) first, then longest path prefix (`^~` / prefix), with `location /` acting as the config catch-all.
5. **In-Memory C++ Fallback Handler (`web.setFallbackHandler(...)` / `web.setNotFoundHandler(...)`):**
   - Invoked for any path not matched by the config file or explicit C++ routes (instead of returning a default `404 Not Found`). Also persists across `reload()`.

---

## Quick Start Examples

### 1. File-Driven Server + In-Memory C++ Routes + Fallback

Keep deployment settings (upstreams, rate limits, static roots, TLS certs) in an external `server.conf` file while handling application endpoints directly in C++ memory:

**`server.conf`**
```nginx
limit_req_zone $remote_addr zone=api_limit:10m rate=20r/s;

upstream worker_pool {
    least_conn;
    server 127.0.0.1:9001 weight=2;
    server 127.0.0.1:9002 backup;
}

server {
    listen 8080;
    server_name example.com default_server;
    gzip on;

    # Emergency administrative block from config
    location = /admin {
        return 403 "Forbidden";
    }

    # Reverse proxy to upstream pool with leaky-bucket rate limiting
    location /worker/ {
        limit_req zone=api_limit burst=40 nodelay;
        proxy_pass http://worker_pool/;
        proxy_set_header X-Forwarded-Proto $scheme;
        proxy_set_header X-Real-IP $remote_addr;
    }

    # Static assets
    location /assets/ {
        root /var/www/app;
        try_files $uri =404;
    }
}
```

**`main.cpp`**
```cpp
#include <Kite/Kite.h>

int main(int argc, char* argv[])
{
    Application app(argc, argv);

    WebServer web;
    web.enableAutoReload(true);   // Watches server.conf, includes & TLS certs on disk
    web.enableSignalReload(true); // Reloads on SIGHUP; reopens access logs on SIGUSR1
    web.onReloaded([](bool ok, const String& err) {
        if (ok)
            println("WebServer configuration reloaded");
        else
            eprintln("Reload rejected (keeping active config): {}", err);
    });

    // Direct in-memory C++ routes (zero TCP overhead, survive every reload())
    web.get("/api/health", [](const HttpRequest&) {
        return HttpResponse::json(R"({"status":"ok"})");
    });

    web.post("/api/echo", [](const HttpRequest& req) {
        return HttpResponse::ok(req.bodyText());
    });

    // Catch-all C++ handler for any path not matched by server.conf or explicit routes
    web.setFallbackHandler([](const HttpRequest& req) {
        return HttpResponse::json(format(R"({{"dynamic_path":"{}"}})", req.path()));
    });

    if (!web.loadFromFile("server.conf") || !web.listen(HostAddress::Any, 8080))
    {
        eprintln("Startup failed: {}", web.errorString());
        return 1;
    }

    println("WebServer listening on :{}", web.serverPort());
    return app.exec();
}
```

---

### 2. Pure C++ Programmatic Configuration (`loadConfig`)

If you prefer strongly typed C++20 structs without external config files or string parsing, build a `WebServerConfig` object and pass it to `web.loadConfig(...)` (which runs full semantic validation before applying):

```cpp
#include <Kite/Kite.h>

int main()
{
    WebServerConfig cfg;

    // 1. Define rate-limit zone
    cfg.limitReqZones.append({"api_zone", "$remote_addr", 30.0, true});

    // 2. Define upstream pool
    Kite::UpstreamGroup pool;
    pool.name = "backend_pool";
    pool.policy = Kite::LoadBalancePolicy::LeastConnections;
    pool.servers.append({"http://127.0.0.1:9001", 2});
    pool.servers.append({"http://127.0.0.1:9002", 1, 3, 10000, true}); // backup
    cfg.upstreams.append(std::move(pool));

    // 3. Configure virtual host and locations
    Kite::WebServerVirtualHost vhost;
    vhost.listens.append({"0.0.0.0", 8080, false, false, true});
    vhost.serverNames = {"_"};
    vhost.gzipEnabled = true;

    Kite::WebServerLocationConfig apiLoc;
    apiLoc.path = "/api/";
    apiLoc.proxyPass = "http://backend_pool/";
    apiLoc.hasLimitReq = true;
    apiLoc.limitReq = {"api_zone", 60.0, true};
    apiLoc.proxySetHeaders.emplace_back("X-Forwarded-Proto", "$scheme");
    vhost.locations.append(std::move(apiLoc));

    Kite::WebServerLocationConfig spaLoc;
    spaLoc.path = "/";
    spaLoc.root = "/var/www/spa";
    spaLoc.tryFiles = {"$uri", "$uri/", "/index.html"};
    vhost.locations.append(std::move(spaLoc));

    cfg.servers.append(std::move(vhost));

    WebServer web;
    web.get("/health", [](const HttpRequest&) {
        return HttpResponse::ok("OK");
    });

    if (web.loadConfig(std::move(cfg)) && web.listen(HostAddress::Any, 8080))
    {
        println("Programmatic WebServer running on :{}", web.serverPort());
    }
    return 0;
}
```

---

### 3. Multi-Domain Virtual Hosting & TLS SNI

Use `loadAllFromFile(...)` (or `loadAllFromString(...)`) to serve multiple domains on a single shared port with automatic TLS SNI certificate selection and HTTP-to-HTTPS redirects:

```nginx
http {
    # Shared HTTP -> HTTPS redirect for all domains
    server {
        listen 80 default_server;
        server_name _;
        location / {
            return 301 https://hostrequest_uri;
        }
    }

    # Primary web application
    server {
        listen 443 ssl default_server;
        server_name example.com;
        ssl_certificate /etc/letsencrypt/live/https://example.com;
        ssl_certificate_key /etc/letsencrypt/live/https://example.com;

        location / {
            root /var/www/app;
            try_files uri uri/ /index.html;
        }
    }

    # Wildcard tenant subdomains with dedicated TLS cert
    server {
        listen 443 ssl;
        server_name *.tenants.example.com;
        ssl_certificate /etc/letsencrypt/live/https://example.com;
        ssl_certificate_key /etc/letsencrypt/live/https://example.com;

        location / {
            proxy_pass http://127.0.0.1:9100;
            proxy_set_header X-Tenant-Host \$host;
        }
    }
}
```

```cpp
int main()
{
    WebServer web;
    web.getForHost("example.com", "/api/version", [](const HttpRequest&) {
        return HttpResponse::json(R"({"app":"main","v":1})");
    });
    web.loadAllFromFile("/etc/kite/edge.conf");
    web.listenSsl(HostAddress::Any, 443,
                  "/etc/letsencrypt/live/https://example.com",
                  "/etc/letsencrypt/live/https://example.com");
    return 0;
}
```

---

### 4. Authentication (`auth_basic` & `auth_jwt`), Rate Limiting & CORS

`WebServer` natively supports `.htpasswd` Basic authentication (`apr1`, `bcrypt`, `SHA-256`/`512`, `SSHA`, plaintext), Bearer JWT verification (`HS256`, `RS256`, `ES256`), IP CIDR ACLs, automatic CORS `OPTIONS` preflight responses, and structured access logs:

```nginx
log_format main '$remote_addr - $remote_user [$time_local] "$request" $status $body_bytes_sent';

server {
    listen 8080;
    server_name example.com;
    access_log /var/log/kite/access.log main;

    # CORS headers inherited by all locations
    add_header Access-Control-Allow-Origin * always;
    cors_preflight on;

    # IP allow-list + HTTP Basic Auth for metrics
    location /metrics {
        allow 10.0.0.0/8;
        allow 127.0.0.1;
        deny all;

        auth_basic "Internal Metrics";
        auth_basic_user_file /etc/kite/.htpasswd;
        proxy_pass http://127.0.0.1:9090;
    }

    # Asymmetric RS256/ES256 JWT protection for REST API
    location /v1/ {
        auth_jwt "Customer API";
        auth_jwt_public_key_file /etc/kite/jwt_public.pem;
        auth_jwt_issuer https://example.com;

        proxy_pass http://127.0.0.1:8081;
    }
}
```

---

### 5. Variable Mapping (`map`) & Dynamic Routing

`map` blocks evaluate source variables (`$http_origin`, `$uri`, `$http_x_api_version`, etc.) using exact strings or PCRE regular expressions (`~` case-sensitive, `~*` case-insensitive) and expose the result as `$target_var`:

```nginx
map $http_origin $cors_origin {
    default                     "";
    "https://example.com"       "https://example.com";
    ~^https://.*\.example\.com$ $http_origin;
}

map $http_x_env $backend_port {
    default 9001;
    staging 9002;
    canary  9003;
}

server {
    listen 8080;
    add_header Access-Control-Allow-Origin $cors_origin always;

    location /api/ {
        proxy_pass http://127.0.0.1:9001;
    }
}
```

---

### 6. Safe Atomic Config Deployment & Live Reload (`systemd` / Certbot)

Before replacing a live configuration file or included snippet (for example from a Certbot deploy hook or CI/CD pipeline), validate and atomically swap it via `deployConfigFromFile` / `deployIncludeFile`:

```cpp
// Validate a staged file against the active base directory, swap atomically, and hot-reload
if (!web.deployConfigFromFile("/tmp/server.conf.staged", "/etc/kite/server.conf"))
{
    eprintln("Config validation failed: {}", web.errorString());
}

// Or validate & deploy a single included virtual-host file in full context
if (!web.deployIncludeFile("/tmp/tenant.conf.staged", "/etc/kite/conf.d/tenant.conf"))
{
    eprintln("Include validation failed: {}", web.errorString());
}
```

---

## Supported Configuration Directives Reference

### Global & `http` Scope Directives

| Directive | Arguments | Description |
| :--- | :--- | :--- |
| `http { ... }` | Block | Optional outer HTTP block; global directives are accepted both inside `http { ... }` and at top level. |
| `include` | `<path_or_glob>;` | Includes external config files (supports wildcard globs such as `conf.d/*.conf` and detects include cycles). |
| `gzip` | `<on\|off>;` | Enables or disables default Gzip response compression across all virtual hosts. |
| `gzip_min_length` | `<bytes>;` | Minimum response payload size in bytes eligible for Gzip compression (default `256`). |
| `add_header` | `<Name> <Value> [always];` | Adds a global response header (for 2xx/3xx by default, or all status codes with `always`). |
| `cors_preflight` | `<on\|off>;` | Enables automatic `204` responses to `OPTIONS` preflight requests globally. |
| `allow` / `deny` | `<IPv4\|IPv6\|CIDR\|all>;` | Global client IP access control rules evaluated in order. |

| `limit_req_zone` | `<$key> zone=<name>:<size> rate=<N>r/s\|r/m;` | Defines a leaky-bucket rate-limiting zone (for example `$remote_addr zone=api:10m rate=20r/s`). |
| `log_format` | `<name> <pattern...>;` | Defines a named access log template using built-in variables. |
| `access_log` | `<path\|stdout\|stderr\|off> [format];` | Configures global buffered access logging (`SIGUSR1` triggers `reopenAccessLogs()`). |
| `auth_basic` / `auth_basic_user_file` | `<"Realm"\|off>;` / `<path>;` | Global HTTP Basic authentication settings (can be overridden or disabled per `server`/`location`). |
| `auth_jwt` / `auth_jwt_secret` / `auth_jwt_secret_file` / `auth_jwt_public_key_file` / `auth_jwt_issuer` | See `location` table | Global JWT Bearer authentication settings (`HS256`, `RS256`, `ES256`). |

---

### `upstream` Block Directives

| Directive | Arguments | Description |
| :--- | :--- | :--- |
| `upstream <name> { ... }` | Block | Declares a named backend pool referenced via `proxy_pass http://<name>;`. |
| `server` | `<host[:port]> [weight=N] [max_fails=N] [fail_timeout=10s] [backup];` | Registers a backend node with load-balancing weight, passive health-check failure thresholds, and backup fallback. |
| `least_conn` | `;` | Routes requests to the healthy backend with the fewest active connections (default is weighted round-robin). |

---

### `map` Block Directives

| Directive | Arguments | Description |
| :--- | :--- | :--- |
| `map <$src_var> <$dst_var> { ... }` | Block | Maps source variable values to `<$dst_var>` for use in headers, redirects, and proxy targets. |
| `default` | `<value>;` | Fallback value when no rule inside the `map` block matches. |
| `<exact_key>` | `<value>;` | Exact string match against `$src_var`. |
| `~<regex>` | `<value>;` | Case-sensitive regular expression match against `$src_var`. |
| `~*<regex>` | `<value>;` | Case-insensitive regular expression match against `$src_var`. |
@@END_REPLACE_LINES@@
@@REPLACE_LINES: docs/WEB_SERVER.md:427-449@@
## Supported Built-in Variables

| Variable | Value |
| :--- | :--- |
| `$host` | Normalized `Host` header (port stripped), or matched `server_name` if `Host` is empty. |
| `$http_host` | Raw `Host` header sent by the client (including `:port` if present). |
| `$scheme` | `"https"` on TLS connections, `"http"` on plaintext connections. |
| `$remote_addr` | Client IPv4 or IPv6 address. |
| `$remote_port` | Client source TCP port. |
| `$server_port` | Local server port on which the connection was accepted. |
| `$request_method` | HTTP method (`GET`, `POST`, `PUT`, `PATCH`, `DELETE`, `OPTIONS`, etc.). |
| `$request_uri` | Full raw request target including query string (e.g., `/items?page=2`). |
| `$uri` | Normalized request path without query string (e.g., `/items`). |
| `$args` / `$query_string` | Raw query string without leading `?` (e.g., `page=2`). |
| `$http_<name>` | Any incoming request header with lowercase name and `-` converted to `_` (e.g., `$http_user_agent`, `$http_x_forwarded_for`, `$http_upgrade`). |
| `$<map_target>` | Any variable produced by a `map` block. |

---

## Semantic Validation Rules

`WebServerConfig::validateSemantics()` (invoked automatically by `loadFromFile()`, `loadFromString()`, `loadConfig()`, `reload()`, `validateFile()`, and `deployConfigFromFile()`) verifies:

- **Directive & Block Integrity:** Rejects misspelled or unknown directives with actionable suggestions (e.g., `Unknown or misspelled directive 'proxy_pas' (did you mean 'proxy_pass'?)`).
- **Port & Address Validation:** Ensures `listen` ports are in `1..65535` and detects duplicate bind endpoints within the same `server` block.
- **Upstream & Zone References:** Verifies that every `proxy_pass http://<name>` references an existing non-empty `upstream` and every `limit_req zone=<name>` references a defined `limit_req_zone`.
- **Variable Reference Checking:** Rejects undefined `$variable` names inside `proxy_set_header`, `add_header`, `return`, `try_files`, `access_log`, and `map` blocks.
- **CIDR & Status Code Validation:** Validates IPv4/IPv6 CIDR prefix lengths and HTTP status codes (`100..599` for `return`, `400..599` for `limit_req_status`).
- **TLS Certificate & Key Verification (`KITE_ENABLE_SSL`):** Confirms that `ssl_certificate` and `ssl_certificate_key` are paired, readable PEM files whose public and private keys match.
- **Authentication Configuration Validation:** Verifies that `auth_basic` has a readable `.htpasswd` file and `auth_jwt` has a valid `HS256` secret or `RS256`/`ES256` PEM public key.

### `server` Block Directives

| Directive | Arguments | Description |
| :--- | :--- | :--- |
| `listen` | `<port\|addr:port> [ssl] [default_server] [ipv6only=on\|off];` | Configures bind endpoint, TLS flag, and `default_server` fallback selection. |
| `server_name` | `<name1> [name2 ...];` | Virtual host names matched against `Host` header and TLS SNI (exact, `*.domain.tld`, or `_`). |
| `ssl_certificate` | `<path/to/fullchain.pem>;` | PEM server certificate path (validated with OpenSSL during `validateSemantics()`). |
| `ssl_certificate_key` | `<path/to/privkey.pem>;` | PEM private key path (verified to match `ssl_certificate`). |
| `root` | `<directory>;` | Default document root for static locations in this virtual host. |
| `try_files` | `<cand1> [cand2 ...] <=code>;` | Default `try_files` sequence inherited by static locations without their own `try_files`. |
| `gzip` / `gzip_min_length` | `<on\|off>;` / `<bytes>;` | Overrides Gzip settings for this virtual host. |
| `add_header` / `cors_preflight` | See `http` table | Virtual-host response headers and CORS preflight settings (inherited by `location`s). |
| `allow` / `deny` | `<IPv4\|IPv6\|CIDR\|all>;` | Virtual-host client IP access control rules. |
| `limit_req` / `limit_req_status` | `zone=<name> [burst=N] [nodelay];` / `<code>;` | Virtual-host rate limit applied unless overridden in `location`. |
| `auth_basic*` / `auth_jwt*` | See `location` table | Virtual-host authentication policy (can be disabled per `location` with `off`). |
| `access_log` | `<path\|stdout\|stderr\|off> [format];` | Virtual-host access log destination and format. |
| `include` | `<path_or_glob>;` | Includes additional directives or `location` blocks inside `server`. |

---

### `location` Block Directives

| Directive | Arguments | Description |
| :--- | :--- | :--- |
| `location [= \| ^~] <path> { ... }` | Block | Matches URI path: `=` for exact match, `^~` for priority prefix, or longest prefix match. |
| `proxy_pass` | `<http[s]://upstream_or_host[:port][/path]>;` | Forwards matching requests to an `upstream` pool or direct backend URL (trailing `/` strips matched prefix). |
| `proxy_set_header` | `<Name> <Value>;` | Sets or overrides an upstream HTTP header with variable expansion. |
| `proxy_redirect` | `<off \| from to>;` | Rewrites `Location` redirect headers returned by the upstream backend, or disables rewriting with `off`. |
| `proxy_ssl_verify` | `<on\|off>;` | Enables or disables TLS certificate verification for `https://` upstream backends. |
| `proxy_connect_timeout` | `<duration>;` | Upstream connection timeout (e.g., `5s`, `2500ms`). |
| `proxy_read_timeout` | `<duration>;` | Upstream response read timeout (e.g., `15s`, `30000ms`). |
| `root` | `<directory>;` | Document root for static file serving (appends request URI to `root`). |
| `alias` | `<directory>;` | Replaces the matched `location` prefix with `<directory>` on disk. |
| `try_files` | `<cand1> [cand2 ...] <=code>;` | Tests candidate files in order (e.g., `uri uri/ /index.html`) or returns `=404` / `=503`. |
| `autoindex` | `<on\|off>;` | Enables or disables directory index listings when `index.html` is absent. |
| `return` | `<status_code> [url_or_body];` | Immediately returns `<status_code>` (`Location` header for 3xx, or response body otherwise). |
| `add_header` / `cors_preflight` | See `http` table | Location-level response headers and CORS `OPTIONS` handling. |
| `gzip` | `<on\|off>;` | Location-level Gzip override. |
| `allow` / `deny` | `<IPv4\|IPv6\|CIDR\|all>;` | Location-level IP CIDR access control rules. |
| `limit_req` / `limit_req_status` | `zone=<name> [burst=N] [nodelay];` / `<code>;` | Location-level leaky-bucket rate limit and rejection status code (default `429`). |
| `auth_basic` / `auth_basic_user_file` | `<"Realm"\|off>;` / `<path>;` | Location-level HTTP Basic Auth (`off` disables inherited auth). |
| `auth_jwt*` | `auth_jwt <"Realm"\|off>;`, `auth_jwt_secret`, `auth_jwt_secret_file`, `auth_jwt_public_key_file`, `auth_jwt_issuer` | Location-level JWT Bearer verification (`off` disables inherited JWT auth). |
| `access_log` | `<path\|stdout\|stderr\|off> [format];` | Location-level access log override (`access_log off;` silences noisy health checks). |

---

## Supported Built-in Variables

| Variable | Value |
| :--- | :--- |
| `$host` | Normalized `Host` header (port stripped), or matched `server_name` if `Host` is empty. |
| `$http_host` | Raw `Host` header sent by the client (including `:port` if present). |
| `$scheme` | `"https"` on TLS connections, `"http"` on plaintext connections. |
| `$remote_addr` | Client IPv4 or IPv6 address. |
| `$remote_port` | Client source TCP port. |
| `$server_port` | Local server port on which the connection was accepted. |
| `$request_method` | HTTP method (`GET`, `POST`, `PUT`, `PATCH`, `DELETE`, `OPTIONS`, etc.). |
| `$request_uri` | Full raw request target including query string (e.g., `/items?page=2`). |
| `$uri` | Normalized request path without query string (e.g., `/items`). |
| `$args` / `$query_string` | Raw query string without leading `?` (e.g., `page=2`). |
| `$http_<name>` | Any incoming request header with lowercase name and `-` converted to `_` (e.g., `$http_user_agent`, `$http_x_forwarded_for`, `$http_upgrade`). |
| `$<map_target>` | Any variable produced by a `map` block. |

---

## Semantic Validation Rules

`WebServerConfig::validateSemantics()` (invoked automatically by `loadFromFile()`, `loadFromString()`, `loadConfig()`, `reload()`, `validateFile()`, and `deployConfigFromFile()`) verifies:

- **Directive & Block Integrity:** Rejects misspelled or unknown directives with actionable suggestions (e.g., `Unknown or misspelled directive 'proxy_pas' (did you mean 'proxy_pass'?)`).
- **Port & Address Validation:** Ensures `listen` ports are in `1..65535` and detects duplicate bind endpoints within the same `server` block.
- **Upstream & Zone References:** Verifies that every `proxy_pass http://<name>` references an existing non-empty `upstream` and every `limit_req zone=<name>` references a defined `limit_req_zone`.
- **Variable Reference Checking:** Rejects undefined `$variable` names inside `proxy_set_header`, `add_header`, `return`, `try_files`, `access_log`, and `map` blocks.
- **CIDR & Status Code Validation:** Validates IPv4/IPv6 CIDR prefix lengths and HTTP status codes (`100..599` for `return`, `400..599` for `limit_req_status`).
- **TLS Certificate & Key Verification (`KITE_ENABLE_SSL`):** Confirms that `ssl_certificate` and `ssl_certificate_key` are paired, readable PEM files whose public and private keys match.
- **Authentication Configuration Validation:** Verifies that `auth_basic` has a readable `.htpasswd` file and `auth_jwt` has a valid `HS256` secret or `RS256`/`ES256` PEM public key.
