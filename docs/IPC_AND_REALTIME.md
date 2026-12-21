# Inter-Process Communication & Real-Time Messaging (`SharedMemory`, `LocalSocket`, `WebSocket`, `MqttClient`)

Kite provides two complementary communication layers with zero external dependencies:

1. **Same-Machine Inter-Process Communication (IPC):**
   - **`Kite::SharedMemory`** (`#include <Kite/SharedMemory.h>`) — Multi-channel shared memory (`shm_open` / `CreateFileMappingW`) with lock-free sequence counters, `SkipUnmodified` duplicate filtering, `MaxAge` staleness expiration, and `readAny()` polling across multiple channels.
   - **`Kite::SystemSemaphore`** (`#include <Kite/SharedMemory.h>`) — Named cross-process semaphore (`sem_open` / `CreateSemaphoreW`) with RAII `tryLock()` / `lock()` guards that the OS kernel automatically releases if a process crashes (`SIGKILL`).
   - **`Kite::LocalSocket` & `Kite::LocalServer`** (`#include <Kite/LocalSocket.h>`) — Cross-platform stream IPC over Unix domain sockets (Linux/macOS) and Named Pipes (Windows) with `CancelToken` support and line/framed helpers.
2. **Network Real-Time Protocols:**
   - **`Kite::WebSocket` & `Kite::WebSocketServer`** (`#include <Kite/WebSocket.h>`) — RFC 6455 WebSocket client (`ws://` and OpenSSL `wss://`) with automatic exponential-backoff reconnect, ping/pong latency measurement, and multi-client `WebSocketServer` broadcasting.
   - **`Kite::MqttClient`** (`#include <Kite/WebSocket.h>`) — Lightweight MQTT 3.1.1 client with QoS 0/1, topic wildcards (`+`, `#`), Last Will and Testament (`MqttWill`), auto-reconnect, and range-based `messages()` consumption.

---

## 1. Multi-Channel `SharedMemory` & `SystemSemaphore`

`SharedMemory` supports both raw byte buffers and **named multi-channel slots** inside a single shared segment. Each channel maintains its own monotonic sequence number and timestamp so consumers can skip already-seen frames (`SkipUnmodified{true}`) and ignore stale data (`MaxAge{100_ms}`):

```cpp
#include <Kite/Core.h>
using namespace Kite::Literals;

struct SensorSnapshot
{
    uint64 frameId = 0;
    double temperatureC = 0.0;
    double pressureBar = 0.0;
};

int main()
{
    // 1. Single-instance process guard (OS kernel releases lock even on SIGKILL)
    SystemSemaphore instanceLock("kite_sensor_hub");
    auto lockGuard = instanceLock.tryLock();
    if (!lockGuard)
    {
        kWarning() << "Another instance is already running";
        return 1;
    }

    // 2. Create or attach a 64 KiB multi-channel shared memory segment
    SharedMemory shm("industrial_telemetry");
    if (!shm.createOrAttach(64 * KB))
    {
        eprintln("SharedMemory error: {}", shm.errorString());
        return 1;
    }

    // 3. Producer writes typed snapshots to named channels ("line_a", "line_b")
    shm.write("line_a", SensorSnapshot{101, 42.5, 6.1});
    shm.write("line_b", SensorSnapshot{202, 39.8, 5.9});

    // 4. Consumer reads only fresh, unseen updates across any channel
    SensorSnapshot latest{};
    String channelName;
    while (shm.readAny(latest, &channelName, SkipUnmodified{true}, MaxAge{500_ms}))
    {
        println("[{}] frame={} temp={:.1f}C pressure={:.2f} bar",
                channelName, latest.frameId, latest.temperatureC, latest.pressureBar);
    }

    return 0;
}
```

---

## 2. Stream IPC with `LocalServer` & `LocalSocket`

Use `LocalServer` and `LocalSocket` for ordered command/response protocols, JSON-RPC, or control channels between a background daemon and CLI/GUI tools—2–3x faster than `127.0.0.1` TCP and invisible to external network interfaces:

```cpp
#include <Kite/Core.h>
using namespace Kite::Literals;

int main()
{
    LocalServer server;
    LocalServer::removeServer("kite_control_pipe");
    if (!server.listen("kite_control_pipe"))
    {
        eprintln("Listen failed: {}", server.errorString());
        return 1;
    }

    // Client connects by logical name (maps to /tmp/kite_control_pipe or \\.\pipe\kite_control_pipe)
    LocalSocket client;
    if (client.connectToServer("kite_control_pipe", 1000))
    {
        client.writeLine(R"({"cmd":"reload"})");

        if (server.waitForNewConnection(1000))
        {
            auto peer = server.nextPendingConnection();
            if (peer && peer->waitForReadyRead(1000))
            {
                String request = peer->readLine().trimmed();
                println("Daemon received: {}", request);
                peer->writeLine(R"({"status":"reloaded"})");
            }
        }

        if (client.waitForReadyRead(1000))
            println("Client reply: {}", client.readLine().trimmed());
    }

    server.close();
    return 0;
}
```

---

## 3. RFC 6455 `WebSocket` & `WebSocketServer`

`WebSocket` runs an internal non-blocking I/O pump thread with callback hooks (`onConnected`, `onTextMessage`, `onBinaryMessage`, `onDisconnected`), frame/message size limits, and optional `setAutoReconnect(true)`:

```cpp
#include <Kite/Kite.h>
using namespace Kite::Literals;

int main()
{
    // 1. Start a multi-client WebSocket server
    WebSocketServer wsServer("KiteRealtimeServer");
    wsServer.listen(HostAddress::LocalHost, 0);
    const uint16 port = wsServer.serverPort();

    // 2. Connect a WebSocket client with auto-reconnect
    WebSocket client;
    client.setAutoReconnect(true);
    client.onConnected([&client] {
        client.sendTextMessage(R"({"hello":"server"})");
    });
    client.onTextMessage([](const String& msg) {
        println("Client received: {}", msg);
    });

    client.open(Url{format("ws://127.0.0.1:{}/stream", port)});

    if (wsServer.waitForNewConnection(1000))
    {
        auto session = wsServer.nextPendingConnection();
        session->onTextMessage([&wsServer](const String& msg) {
            println("Server received: {}", msg);
            wsServer.broadcastText("Broadcast: " + msg);
        });
    }

    Thread::sleep(100_ms);
    client.close();
    wsServer.close();
    return 0;
}
```

---

## 4. `MqttClient` (MQTT 3.1.1 Telemetry & Wildcard Subscriptions)

`MqttClient` supports clean/persistent sessions, username/password authentication, TLS (`mqtts://`), Last Will and Testament (`MqttWill`), topic wildcard matching (`+` single-level, `#` multi-level), and either callback (`onMessage`) or pull-based (`messages()`) consumption:

```cpp
#include <Kite/Kite.h>
using namespace Kite::Literals;

int main()
{
    MqttConnectOptions opts;
    opts.clientId = "gateway-01";
    opts.cleanSession = true;
    opts.keepAliveSec = 30;
    opts.autoReconnect = true;
    opts.will = MqttWill{"devices/gateway-01/status", ByteArray("offline"), /*qos=*/1, /*retain=*/true};

    MqttClient mqtt;
    mqtt.onMessage([](const MqttMessage& msg) {
        println("[{}] {}", msg.topic, msg.payloadText());
    });

    if (mqtt.connect(Url{"mqtt://127.0.0.1:1883"}, opts))
    {
        mqtt.subscribe("devices/+/telemetry/#", /*qos=*/1);
        mqtt.publish("devices/gateway-01/status", "online", /*qos=*/1, /*retain=*/true);

        // ... application loop ...
        mqtt.disconnect();
    }

    return 0;
}
```
