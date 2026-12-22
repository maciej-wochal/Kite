#!/usr/bin/env bash
set -euo pipefail

DOMAIN="${1:-example.com}"
EMAIL="${2:-admin@example.com}"
APP_BIN="${3:-./build/ReverseProxyWebRtcHlsExample}"
CONFIG_DIR="/etc/kite"
WEBROOT_DIR="/var/www/certbot"
LOG_DIR="/var/log/kite"

echo "[1/5] Preparing directories..."
sudo mkdir -p "${CONFIG_DIR}/conf.d" "${WEBROOT_DIR}/.well-known/acme-challenge" "${LOG_DIR}"
sudo install -m 0755 "${APP_BIN}" /usr/local/bin/ReverseProxyWebRtcHlsExample
if [ ! -f "${CONFIG_DIR}/kite-edge.conf" ]; then
    sudo install -m 0644 examples/reverse_proxy_webrtc_hls/kite-edge.conf "${CONFIG_DIR}/kite-edge.conf"
    sudo sed -i "s/example\.com/${DOMAIN}/g" "${CONFIG_DIR}/kite-edge.conf"
fi

echo "[2/5] Validating configuration..."
/usr/local/bin/ReverseProxyWebRtcHlsExample --test-config "${CONFIG_DIR}/kite-edge.conf"

echo "[3/5] Installing systemd service & logrotate rule..."
sudo install -m 0644 examples/reverse_proxy_webrtc_hls/kite-edge.service /etc/systemd/system/kite-edge.service
sudo tee /etc/logrotate.d/kite-edge >/dev/null <<'EOF'
/var/log/kite/*.log {
    daily
    rotate 14
    compress
    delaycompress
    missingok
    notifempty
    sharedscripts
    postrotate
        systemctl kill -s USR1 kite-edge.service >/dev/null 2>&1 || true
    endscript
}
EOF
sudo systemctl daemon-reload
sudo systemctl enable --now kite-edge.service

echo "[4/5] Requesting Let's Encrypt certificate via Certbot webroot..."
sudo certbot certonly --webroot \
    -w "${WEBROOT_DIR}" \
    -d "${DOMAIN}" \
    --email "${EMAIL}" \
    --agree-tos \
    --non-interactive \
    --deploy-hook "systemctl reload kite-edge.service"

echo "[5/5] Done! Enable the HTTPS server block in ${CONFIG_DIR}/kite-edge.conf and run: sudo systemctl reload kite-edge"
