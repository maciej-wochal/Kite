# Live MJPEG Streaming over WebSocket (WebSocketMjpegExample)

Combines `HttpServer` (serving an HTML5 `<canvas>` viewer) and `WebSocketServer` (broadcasting real-time binary JPEG frames).

## Key Features
* **Slow-Client Frame Dropping**: The server checks `client->bytesToWrite()` before sending a frame to avoid queueing stale images on congested links.
* **Automatic Browser Reconnect**: Client JavaScript automatically reconnects the WebSocket after server restarts or transient network drops with exponential backoff.
* **Built-in JPEG Encoder or Disk Directory**: Generates a live animated JPEG stream in pure C++ by default, or streams `.jpg` files from disk with `--dir`.

## Running

    ./build/examples/websocket_mjpeg/WebSocketMjpegExample
    # Then open in your browser: http://127.0.0.1:8080
