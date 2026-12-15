# Security Policy

## Supported Versions

Only the latest release in the `0.x` series is actively maintained with security updates.

| Version | Supported          |
| ------- | ------------------ |
| 0.1.x   | :white_check_mark: |

## Reporting a Vulnerability

If you discover a security vulnerability in **Kite** (for example in `HttpServer`, `HttpClient`, `WebSocket`, `Crypto`, `SslSocket`, `Archive`, `SharedMemory`, `LocalServer`, or any file/data parser), please **do not open a public GitHub issue**.

Instead, report it privately via **GitHub Security Advisories** (*Security -> Advisories -> Report a vulnerability* in this repository) or by contacting the maintainer directly.

Please include:
1. A clear description of the vulnerability and affected header(s) (`include/Kite/...`).
2. Steps to reproduce or a minimal proof-of-concept (`main.cpp`).
3. Potential impact (e.g., buffer overflow, path traversal, denial of service, secret leakage).

You can expect an initial response within **72 hours**, and we will coordinate a fix and advisory disclosure with you once verified.
