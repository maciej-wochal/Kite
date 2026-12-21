# Zero-Copy OpenCV Interop & Multi-Camera Frame IPC (`Kite/OpenCV.h`)

`#include <Kite/OpenCV.h>` is an **opt-in, standalone header** (never pulled in automatically by `<Kite/Kite.h>` or `<Kite/Core.h>`) that bridges `cv::Mat` with Kite's zero-copy views (`Span<T>`, `Span2D<T>`, `ByteArrayView`) and multi-channel `SharedMemory` inter-process frame transport.

It is designed for real-time computer-vision pipelines (such as multi-lane License Plate Recognition, industrial inspection, and multi-camera analytics) where copying or encoding/decoding 4K frames over sockets would waste CPU and memory bandwidth.

---

## 1. Zero-Copy `cv::Mat` $\leftrightarrow$ `Span` / `Span2D` / `ByteArrayView` Views

When a `cv::Mat` is contiguous (`mat.isContinuous()`), `toSpan`, `toSpan2D`, and `toByteArrayView` wrap its pixel buffer in-place with **zero allocations and zero `memcpy`**. Conversely, `matFromBuffer` and `matFromSpan2D` construct a `cv::Mat` header directly over Kite-owned memory buffers:

```cpp
#include <Kite/Kite.h>
#include <Kite/OpenCV.h>

int main()
{
    // 1. Wrap a contiguous cv::Mat as a 1D Span<uint8> or 2D Span2D<uint8> (zero-copy)
    cv::Mat gray(1080, 1920, CV_8UC1, cv::Scalar(128));

    Span<uint8> flatPixels = Kite::toSpan<uint8>(gray);
    Span2D<uint8> gridPixels = Kite::toSpan2D<uint8>(gray);
    gridPixels(540, 960) = 255; // Mutates cv::Mat pixel directly in place

    // 2. Wrap a cv::Mat as a read-only ByteArrayView (e.g. for hashing or direct socket/file I/O)
    ByteArrayView rawView = Kite::toByteArrayView(gray);
    const String frameHash = Crypto::sha256(rawView).toHex();
    println("Frame SHA-256: {}", frameHash);

    // 3. Construct a cv::Mat header directly over a Kite ByteArray buffer (zero-copy)
    ByteArray kiteBuffer(1080 * 1920, 0);
    cv::Mat wrappedMat = Kite::matFromBuffer(kiteBuffer, 1080, 1920, CV_8UC1);
    cv::circle(wrappedMat, {960, 540}, 120, cv::Scalar(200), 3);

    return 0;
}
```

---

## 2. Multi-Camera `SharedMemory` Frame Streaming (`writeMat` / `readMat` / `readAnyMat`)

`Kite::writeMat` and `Kite::readMat` / `Kite::readAnyMat` store frame dimensions (`rows`, `cols`), OpenCV element type (`cvType`), monotonic sequence numbers, and timestamps inside named channels of a `SharedMemory` segment:

- **Non-continuous ROI handling:** If a producer passes a non-continuous sub-matrix (e.g., `frame(roiRect)`), `writeMat` automatically clones it into a contiguous layout before copying pixels into shared memory.
- **Duplicate skipping (`SkipUnmodified{true}`):** Consumers skip frames they have already processed without polling locks.
- **Staleness protection (`MaxAge{100_ms}`):** Consumers automatically ignore frames older than the configured age threshold if an analytics worker stalls temporarily.

### Camera Capture Producer Process

```cpp
#include <Kite/Kite.h>
#include <Kite/OpenCV.h>
using namespace Kite::Literals;

int main()
{
    SharedMemory shm("plant_cameras");
    if (!shm.createOrAttach(32 * MB))
    {
        eprintln("SharedMemory error: {}", shm.errorString());
        return 1;
    }

    cv::Mat gateCam(1080, 1920, CV_8UC3, cv::Scalar(40, 80, 120));
    cv::Mat laneCam(1080, 1920, CV_8UC3, cv::Scalar(20, 110, 60));

    // Publish frames to named channels inside the same SharedMemory segment
    Kite::writeMat(shm, gateCam, "gate_north");
    Kite::writeMat(shm, laneCam, "highway_lane_1");

    return 0;
}
```

### Analytics / LPR Consumer Process (`readMat` & `readAnyMat`)

```cpp
#include <Kite/Kite.h>
#include <Kite/OpenCV.h>
using namespace Kite::Literals;

int main()
{
    SharedMemory shm("plant_cameras");
    if (!shm.attach())
    {
        eprintln("Waiting for camera producer: {}", shm.errorString());
        return 1;
    }

    // 1. Read from a specific camera channel with declarative Timeout, MaxAge, and SkipUnmodified
    cv::Mat gateFrame;
    if (Kite::readMat(shm, gateFrame, "gate_north", Timeout{50_ms}, MaxAge{200_ms}, SkipUnmodified{true}))
    {
        println("Gate frame: {}x{} type={}", gateFrame.cols, gateFrame.rows, gateFrame.type());
    }

    // 2. Or consume the next fresh frame across ALL camera channels in one loop
    cv::Mat nextFrame;
    String activeChannel;
    while (Kite::readAnyMat(shm, nextFrame, activeChannel, /*timeoutMs=*/50, /*maxAgeMs=*/200, /*skipUnmodified=*/true))
    {
        println("Processing fresh frame from [{}]: {}x{}", activeChannel, nextFrame.cols, nextFrame.rows);
    }

    return 0;
}
```

---

## 3. Enabling `<Kite/OpenCV.h>` in CMake or qmake

Because `<Kite/OpenCV.h>` is opt-in, your core project never links against OpenCV unless you explicitly include `<Kite/OpenCV.h>`:

```cmake
find_package(Kite REQUIRED)
find_package(OpenCV REQUIRED COMPONENTS core imgproc)

add_executable(vision_worker main.cpp)
target_link_libraries(vision_worker PRIVATE Kite::Kite \${OpenCV_LIBS})
target_include_directories(vision_worker PRIVATE \${OpenCV_INCLUDE_DIRS})
```
