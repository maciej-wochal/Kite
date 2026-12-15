# HTTP / HTTPS Proxy Example (HttpProxyExample)

Demonstrates routing HTTP requests and encrypted HTTPS tunnels (`CONNECT`) through a proxy server using `Kite::Proxy`.

## Running

### 1. Quick Local Test Without an External Proxy
Starts an embedded local proxy server on `127.0.0.1` and sends a request with `Proxy-Authorization`:

    ./build/examples/http_proxy_demo/HttpProxyExample

### 2. Testing with mitmproxy (e.g., on port 8080)
In the first terminal, start `mitmdump`:

    mitmdump -p 8080 --proxyauth user:pass

In the second terminal, run the example (`-k` skips TLS verification for `mitmproxy`'s local CA):

    ./build/examples/http_proxy_demo/HttpProxyExample -p http://127.0.0.1:8080 -u user -w pass -k https://httpbin.org

### 3. Testing with tinyproxy / Squid (Full HTTPS CONNECT Tunnel with TLS Verification)

    ./build/examples/http_proxy_demo/HttpProxyExample -p http://127.0.0.1:8888 https://github.com

### 4. Testing with Environment Variables (HTTPS_PROXY / HTTP_PROXY)

    HTTPS_PROXY="http://127.0.0.1:8888" ./build/examples/http_proxy_demo/HttpProxyExample -s -k https://httpbin.org
