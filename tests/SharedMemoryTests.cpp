#include <Kite/Core.h>
#ifdef KITE_HAS_OPENCV_TESTS
#include <Kite/OpenCV.h>
#endif

#include "TestAssert.h"
#include <cstdint>

using Kite::int64;
using Kite::uint64;

struct TelemetrySample
{
    uint64_t seq = 0;
    double temp = 0.0;
    int code = 0;
};

int main(int argc, char** argv)
{
    if (argc >= 3 && StringView(argv[1]) == "--child-hold-lock")
    {
        SystemSemaphore sem(String(argv[2]), 1, SystemSemaphore::Open, SystemSemaphore::AutoUndo);
        assert(sem.isValid());
        assert(sem.acquire(2000));
        Thread::msleep(10000);
        return 0;
    }

    if (argc >= 3 && StringView(argv[1]) == "--child-produce")
    {
        SharedMemory shm{String(argv[2])};
        assert(shm.attach());
        assert(shm.write(TelemetrySample{777, 42.5, 99}, "SensorA"));
        assert(shm.write(ByteArray("FrameFromChildProcess"), "Cam1"));
        return 0;
    }

    const String uniqueSuffix = Uuid::createUuid().toString(Uuid::Id128);

    // 1. SystemSemaphore: tryLock, RAII LockGuard i automatyczne zwolnienie po SIGKILL (SEM_UNDO)
    {
        const String lockKey = "kite_test_lock_" + uniqueSuffix;
        SystemSemaphore::remove(lockKey);
        SystemSemaphore sem1(lockKey, 1, SystemSemaphore::Create);
        assert(sem1.isValid());

        {
            auto guard = sem1.tryLock();
            assert(guard.isLocked());
            SystemSemaphore sem2(lockKey, 1, SystemSemaphore::Open);
            assert(sem2.isValid());
            bool acquiredInOtherThread = true;
            auto probeThr = Thread::create([&](Thread&) { acquiredInOtherThread = sem2.acquire(0); });
            probeThr->start();
            probeThr->wait();
            assert(!acquiredInOtherThread);
        }

        Process child;
        assert(child.start(String(argv[0]), {"--child-hold-lock", lockKey}));
        assert(child.waitForStarted(3000));

        ElapsedTimer waitChild;
        waitChild.start();
        while (sem1.acquire(0))
        {
            sem1.release();
            assert(!waitChild.hasExpired(3000));
            Thread::msleep(10);
        }

        child.kill();
        assert(child.waitForFinished(3000));
        assert(sem1.acquire(500));
        sem1.release();

        // Getters, LockGuard move, withLock, timeout > 0, and error paths
        assert(sem1.key() == lockKey);
        assert(!sem1.nativeKey().isEmpty());
        assert(sem1.error() == SystemSemaphore::NoError);
        assert(sem1.errorString().isEmpty());

        {
            SystemSemaphore::LockGuard emptyGuard;
            assert(!emptyGuard);
            assert(!emptyGuard.isLocked());

            auto g1 = sem1.lock(200);
            assert(static_cast<bool>(g1));
            assert(g1.isLocked());
            g1.unlock();
            g1.unlock();
            assert(!g1.isLocked());

            auto g2 = sem1.lock(200);
            assert(static_cast<bool>(g2));
            assert(g2.isLocked());

            bool contenderOk = false;
            auto contenderThr = Thread::create(
                [&](Thread&)
                {
                    SystemSemaphore contender(lockKey, 1, SystemSemaphore::Open, SystemSemaphore::NoUndo);
                    if (!contender.isValid())
                        return;
                    if (contender.acquire(25))
                        return;
                    if (contender.error() != SystemSemaphore::TimedOut)
                        return;
                    if (contender.errorString().isEmpty())
                        return;
                    if (contender.withLock(15, []() {}))
                        return;
                    contenderOk = true;
                }
            );
            contenderThr->start();
            contenderThr->wait();
            assert(contenderOk);
        }

        bool ranCallback = false;
        assert(sem1.withLock([&ranCallback]() { ranCallback = true; }));
        assert(ranCallback);
        assert(sem1.release(0));

        // LockGuard move semantics, destructor with active lock (AutoUndo), and initialValue < 0
        {
            auto gSrc = sem1.lock();
            assert(gSrc.isLocked());
            SystemSemaphore::LockGuard gMoved(std::move(gSrc));
            assert(!gSrc.isLocked());
            assert(gMoved.isLocked());

            SystemSemaphore::LockGuard gAssigned;
            gAssigned = std::move(gMoved);
            assert(!gMoved.isLocked());
            assert(gAssigned.isLocked());
        }
        {
            SystemSemaphore autoReleaseSem(lockKey, 1, SystemSemaphore::Open, SystemSemaphore::AutoUndo);
            assert(autoReleaseSem.isValid());
            assert(autoReleaseSem.acquire(200));
            // The autoReleaseSem destructor releases the held semaphore
        }
        assert(sem1.acquire(200));
        sem1.release();

        // Attempt release/acquire on a semaphore after invalidating or closing its handle
        {
            const String transientKey = "kite_transient_" + uniqueSuffix;
            SystemSemaphore::remove(transientKey);
            SystemSemaphore holder(transientKey, 1, SystemSemaphore::Create, SystemSemaphore::NoUndo);
            SystemSemaphore observer(transientKey, 1, SystemSemaphore::Open, SystemSemaphore::NoUndo);
            assert(holder.isValid() && observer.isValid());
#ifdef _WIN32
            observer.setKey(String());
            assert(!observer.isValid());
            assert(!observer.acquire(10));
            assert(observer.error() == SystemSemaphore::KeyError);
            assert(!observer.errorString().isEmpty());
            assert(!observer.release(1));
            assert(observer.error() == SystemSemaphore::KeyError);
#else
            assert(SystemSemaphore::remove(transientKey));
            assert(!observer.acquire(10));
            assert(observer.error() != SystemSemaphore::NoError);
            assert(!observer.release(1));
            assert(observer.error() != SystemSemaphore::NoError);
#endif
        }

        {
            SystemSemaphore negInit("kite_neg_" + uniqueSuffix, -1, SystemSemaphore::Create);
            assert(!negInit.isValid());
            assert(negInit.error() == SystemSemaphore::KeyError);
            assert(!negInit.errorString().isEmpty());
        }

        // Create on existing -> AlreadyExists; CreateOrOpen -> success
        {
            SystemSemaphore dup(lockKey, 1, SystemSemaphore::Create);
            assert(!dup.isValid());
            assert(dup.error() == SystemSemaphore::AlreadyExists);

            SystemSemaphore reopened(lockKey, 1, SystemSemaphore::CreateOrOpen);
            assert(reopened.isValid());
        }

        SystemSemaphore::remove(lockKey);

        // Uninitialized semaphore, invalid keys, and NotFound
        {
            SystemSemaphore uninit;
            assert(!uninit.isValid());
            assert(!uninit.acquire(0));
            assert(uninit.error() == SystemSemaphore::KeyError);
            assert(!uninit.release(1));
            assert(uninit.error() == SystemSemaphore::KeyError);
            assert(!uninit.setKey(""));
            assert(uninit.error() == SystemSemaphore::KeyError);
            assert(!uninit.setKey(String("bad\0key", 7)));
            assert(uninit.error() == SystemSemaphore::KeyError);

            const String missingKey = "kite_test_missing_" + uniqueSuffix;
            SystemSemaphore::remove(missingKey);
            SystemSemaphore missing(missingKey, 1, SystemSemaphore::Open);
            assert(!missing.isValid());
            assert(missing.error() == SystemSemaphore::NotFound);

            assert(!SystemSemaphore::remove(""));
            assert(!SystemSemaphore::remove(StringView("bad\0key", 7)));
        }
    }

    // 2. SharedMemory: multi-channel ("Cam1", "Cam2"), skip unmodified, and maxAgeMs
    {
        const String shmKey = "kite_test_shm_" + uniqueSuffix;
        SharedMemory::remove(shmKey);

        SharedMemory writer(shmKey);
        assert(writer.create(65536));
        SharedMemory reader(shmKey);
        assert(reader.attach(SharedMemory::ReadOnly));

        assert(writer.write(TelemetrySample{1, 21.5, 200}, "Telemetry"));
        assert(writer.write(ByteArray("JPEG_FRAME_001"), "Cam1"));

        TelemetrySample outTel{};
        assert(reader.read(outTel, "Telemetry"));
        assert(outTel.seq == 1 && outTel.code == 200);
        assert(!reader.read(outTel, "Telemetry"));
        assert(reader.read(outTel, "Telemetry", SkipUnmodified{false}));

        ByteArray anyData;
        String anyChannel;
        assert(reader.readAny(anyData, anyChannel));
        assert(anyChannel == "Cam1" && anyData == ByteArray("JPEG_FRAME_001"));
        assert(!reader.readAny(anyData, anyChannel));

        assert(writer.write(ByteArray("OLD_FRAME"), "Cam2"));
        Thread::msleep(60);
        ByteArray staleBuf;
        assert(!reader.read(staleBuf, "Cam2", Timeout{0}, MaxAge{20}));
        assert(reader.read(staleBuf, "Cam2", Timeout{0}, MaxAge{5000}));
        assert(staleBuf == ByteArray("OLD_FRAME"));

        reader.detach();
        writer.detach();
        SharedMemory::remove(shmKey);
    }

    // 3. Inter-process communication (IPC) with child process
    {
        const String ipcKey = "kite_test_ipc_" + uniqueSuffix;
        SharedMemory::remove(ipcKey);

        SharedMemory hostShm(ipcKey);
        assert(hostShm.create(65536));

        Process producer;
        assert(producer.start(String(argv[0]), {"--child-produce", ipcKey}));
        assert(producer.waitForFinished(5000));
        assert(producer.exitCode() == 0);

        TelemetrySample recvSample{};
        assert(hostShm.read(recvSample, "SensorA", 1000));
        assert(recvSample.seq == 777 && recvSample.code == 99);

        ByteArray recvCam;
        assert(hostShm.read(recvCam, "Cam1", 1000));
        assert(recvCam == ByteArray("FrameFromChildProcess"));

        hostShm.detach();
        SharedMemory::remove(ipcKey);
    }

    // 4. SharedMemory: getters, createOrAttach, data/bytes/as, withLock, resetReadState, ageMs, errors
    {
        const String keyA = "kite_test_cov_a_" + uniqueSuffix;
        const String keyB = "kite_test_cov_b_" + uniqueSuffix;
        SharedMemory::remove(keyA);
        SharedMemory::remove(keyB);

        SharedMemory unattached;
        assert(!unattached.isAttached());
        assert(unattached.data() == nullptr);
        assert(unattached.constData() == nullptr);
        assert(unattached.bytes().empty());
        assert(unattached.constBytes().empty());
        assert(unattached.as<TelemetrySample>() == nullptr);
        assert(!unattached.withLock([](auto) {}));
        assert(unattached.lastModifiedMs("Telemetry") == 0);
        assert(unattached.ageMs("Telemetry") == -1);

        const String keyPod = "kite_test_cov_pod_" + uniqueSuffix;
        SharedMemory::remove(keyPod);
        {
            SharedMemory podSeg(keyPod);
            assert(podSeg.createOrAttach<TelemetrySample>());
            assert(podSeg.isAttached());
            podSeg.detach();
            SharedMemory::remove(keyPod);
        }

        SharedMemory seg(keyA);
        assert(seg.createOrAttach(4096));
        assert(seg.isAttached());
        assert(seg.key() == keyA);
        assert(!seg.nativeKey().isEmpty());
        assert(seg.size() >= sizeof(TelemetrySample));
        assert(seg.error() == SharedMemory::NoError);
        assert(seg.errorString().isEmpty());
        assert(seg.data() != nullptr);
        assert(static_cast<const SharedMemory&>(seg).data() != nullptr);
        assert(seg.as<TelemetrySample>() != nullptr);
        assert(static_cast<const SharedMemory&>(seg).as<TelemetrySample>() != nullptr);
        assert(!seg.bytes().empty());
        assert(!seg.constBytes().empty());
        assert(seg.withLock([](auto buf) { assert(!buf.empty()); }));

        // Write via Span<const std::byte> and create<POD>()
        {
            const std::byte rawSpan[3] = {std::byte{0x11}, std::byte{0x22}, std::byte{0x33}};
            assert(seg.write(Kite::Span<const std::byte>(rawSpan, 3), "SpanCh"));
            ByteArray spanOut;
            assert(seg.read(spanOut, "SpanCh", Timeout(20), MaxAge(5000), SkipUnmodified(false)));
            assert(spanOut.size() == 3);

            const String keyTyped = "kite_typed_" + uniqueSuffix;
            SharedMemory::remove(keyTyped);
            SharedMemory typedShm(keyTyped);
            assert(typedShm.create<TelemetrySample>());
            assert(typedShm.write(TelemetrySample{11, 22.5, 33}));
            TelemetrySample outTyped{};
            assert(typedShm.read(outTyped));
            assert(outTyped.seq == 11 && outTyped.code == 33);
            typedShm.detach();
            SharedMemory::remove(keyTyped);
        }

        // create on existing -> AlreadyExists; createOrAttach attaches to existing
        SharedMemory peer(keyA);
        assert(!peer.create(4096));
        assert(peer.error() == SharedMemory::AlreadyExists);
        assert(!peer.errorString().isEmpty());
        assert(peer.createOrAttach(4096, SharedMemory::ReadOnly));
        assert(peer.data() == nullptr);
        assert(peer.constData() != nullptr);
        assert(!peer.write(ByteArray("nope"), "Ch"));

        assert(seg.write(TelemetrySample{9, 12.5, 7}, "Ch"));
        assert(seg.lastModifiedMs("Ch") > 0);
        assert(seg.ageMs("Ch") >= 0);

        TelemetrySample readBack{};
        assert(peer.read(readBack, "Ch"));
        assert(!peer.read(readBack, "Ch"));
        peer.resetReadState("Ch");
        assert(peer.read(readBack, "Ch"));
        peer.resetReadState();
        assert(peer.read(readBack, "Ch"));

        // readAny (ByteArray and POD), SharedTimeout/MaxAge/SkipUnmodified options, channels, and errors
        assert(seg.write(ByteArray("ANY_PAYLOAD_1"), "ChanOne"));
        ByteArray anyBytes;
        String anyChan;
        assert(peer.readAny(anyBytes, anyChan));
        assert(anyChan == "ChanOne");
        assert(anyBytes == ByteArray("ANY_PAYLOAD_1"));
        assert(peer.readAny(anyBytes, anyChan));
        assert(anyChan == "SpanCh");
        assert(!peer.readAny(anyBytes, anyChan, 15));

        assert(seg.write(TelemetrySample{55, 19.25, 3}, "ChanPod"));
        TelemetrySample anyPod{};
        assert(peer.readAny(anyPod, anyChan, 50, 5000, true));
        assert(anyChan == "ChanPod");
        assert(anyPod.seq == 55);

        assert(peer.read(readBack, "Ch", Timeout(20), MaxAge(5000), SkipUnmodified(false)));
        assert(readBack.seq == 9);
        Thread::msleep(15);
        assert(!peer.read(readBack, "Ch", Timeout(10), MaxAge(1), SkipUnmodified(false)));
        assert(!peer.read(readBack, "MissingChannel", 10));

        // Ring buffer wrap-around in a 4096B segment
        const ByteArray chunk2k(2200, 'W');
        assert(seg.write(chunk2k, "RingCh"));
        assert(seg.write(chunk2k, "RingCh"));
        ByteArray ringOut;
        assert(peer.read(ringOut, "RingCh"));
        assert(ringOut.size() == 2200);

        // readAny waiting (timeoutMs > 0) for publication from another thread
        auto asyncPub = Thread::create([&seg]()
        {
            Thread::msleep(20);
            seg.write(ByteArray("ASYNC_ANY"), "AsyncCh");
        });
        asyncPub->start();
        assert(peer.readAny(anyBytes, anyChan, 500));
        asyncPub->wait();
        assert(anyChan == "AsyncCh");
        assert(anyBytes == ByteArray("ASYNC_ANY"));

        // Invalid channel name (> 63 chars), buffer overflow, and operations on a detached segment
        const String tooLongChan(70, 'x');
        assert(!seg.write(ByteArray("x"), tooLongChan));
        assert(seg.error() != SharedMemory::NoError);
        const ByteArray tooBigPayload(5000, 'Z');
        assert(!seg.write(tooBigPayload, "BigChan"));
        assert(seg.error() == SharedMemory::InvalidSize);

        // setKey on an attached segment automatically detaches
        seg.setKey(keyB);
        assert(!seg.isAttached());
        assert(seg.key() == keyB);
        assert(!seg.attach(SharedMemory::ReadOnly));
        assert(seg.error() != SharedMemory::NoError);

        // readAny, SharedTimeout / MaxAge / SkipUnmodified options, and size/unattached segment errors
        {
            SharedMemory invalidShm;
            assert(!invalidShm.create(64));
            assert(invalidShm.error() == SharedMemory::KeyError);
            assert(!invalidShm.attach());
            assert(invalidShm.error() == SharedMemory::KeyError);
            ByteArray dummyBytes;
            String dummyChan;
            assert(!invalidShm.read(dummyBytes, "Ch"));
            assert(!invalidShm.readAny(dummyBytes, dummyChan));
            assert(!invalidShm.write(ByteArray("x"), "Ch"));

            SharedMemory zeroSizeShm(keyB);
            assert(!zeroSizeShm.create(0));
            assert(zeroSizeShm.error() == SharedMemory::InvalidSize);

            peer.detach();
            const String keyFresh = keyA + "_fresh";
            SharedMemory::remove(keyFresh);
            SharedMemory segWrite(keyFresh);
            assert(segWrite.create(4096));
            SharedMemory peerFresh(keyFresh);
            assert(peerFresh.attach(SharedMemory::ReadOnly));
            assert(segWrite.write(TelemetrySample{9, 12.5, 7}, "Ch"));
            assert(peerFresh.read(readBack, "Ch", Timeout(20), MaxAge(5000), SkipUnmodified(false)));
            assert(readBack.seq == 9);

            Thread::msleep(15);
            assert(!peerFresh.read(readBack, "Ch", Timeout(10), MaxAge(1), SkipUnmodified(false)));

            // Default channel {}, read(ByteArray&), readAny with skipUnmodified=false, and double detach()
            assert(segWrite.write(ByteArray("DEFAULT_CH")));
            ByteArray defBytes;
            assert(peerFresh.read(defBytes));
            assert(defBytes == ByteArray("DEFAULT_CH"));
            assert(!peerFresh.read(defBytes));

            String anyCh2;
            assert(peerFresh.readAny(defBytes, anyCh2, 0, 0, false));
            peerFresh.resetReadState("Ch");
            assert(peerFresh.lastModifiedMs("Missing") == 0);
            assert(peerFresh.ageMs("Missing") == -1);
            assert(peerFresh.detach());
            assert(!peerFresh.detach());

            SystemSemaphore defaultArgsSem;
            const String defSemKey = "kite_def_sem_" + uniqueSuffix;
            SystemSemaphore::remove(defSemKey);
            assert(defaultArgsSem.setKey(defSemKey));
            assert(defaultArgsSem.acquire());
            assert(defaultArgsSem.release());
            SystemSemaphore::remove(defSemKey);

            // Overflow of 64 channels in SharedMemory (OutOfResources)
            const String keyMany = "kite_many_" + uniqueSuffix;
            SharedMemory::remove(keyMany);
            SharedMemory manyShm(keyMany);
            assert(manyShm.create(8192));
            for (int c = 0; c < 64; ++c)
                assert(manyShm.write(ByteArray("v"), "ch_" + String::number(c)));
            assert(!manyShm.write(ByteArray("v"), "ch_overflow_65"));
            assert(manyShm.error() == SharedMemory::OutOfResources);
            manyShm.detach();
            SharedMemory::remove(keyMany);
        }

        // Overflow of 64-channel limit (OutOfResources) and special characters in key
        {
            const String keyMany = "cute/shm:many*" + uniqueSuffix;
            SharedMemory::remove(keyMany);
            SharedMemory manyShm(keyMany);
            assert(manyShm.create(8192));
            for (int idx = 0; idx < 64; ++idx)
                assert(manyShm.write(ByteArray("v"), "ch_" + String::number(idx)));
            assert(!manyShm.write(ByteArray("v"), "ch_overflow"));
            assert(manyShm.error() == SharedMemory::OutOfResources);

            SharedMemory manyPeer(keyMany);
            assert(manyPeer.attach(SharedMemory::ReadOnly));
            ByteArray optOut;
            String optChan;
            assert(manyPeer.readAny(optOut, optChan, 20, 5000, true));
            assert(!optChan.isEmpty());
            assert(!manyPeer.read(optOut, "missing_ch", 15));
            manyPeer.detach();
            manyShm.detach();
            SharedMemory::remove(keyMany);
        }

        assert(!SharedMemory::remove(""));
        assert(!SharedMemory::remove(StringView("bad\0key", 7)));

#if defined(__linux__)
        // POSIX segment too small (< sizeof(SegmentHeader)) and with corrupted magic header
        if (Kite::Dir("/dev/shm").exists())
        {
            const String corruptKey = "kite_corrupt_" + uniqueSuffix;
            SharedMemory::remove(corruptKey);

            SharedMemory corruptShm(corruptKey);
            assert(corruptShm.create(4096));
            const String nativeName = corruptShm.nativeKey();
            corruptShm.detach();
            const String shmFilePath = nativeName.startsWith('/') ? ("/dev/shm" + nativeName) : ("/dev/shm/" + nativeName);

            Kite::File::remove(shmFilePath);
            {
                Kite::File shmFile(shmFilePath);
                assert(shmFile.open(Kite::File::WriteOnly));
                assert(shmFile.writeBytes(ByteArray("tiny")));
            }
            assert(!corruptShm.attach());
            assert(corruptShm.error() == SharedMemory::InvalidSize);
            assert(!corruptShm.errorString().isEmpty());

            Kite::File::remove(shmFilePath);
            {
                Kite::File shmFile(shmFilePath);
                assert(shmFile.open(Kite::File::WriteOnly));
                assert(shmFile.writeBytes(ByteArray(65536, '\0')));
            }
            assert(!corruptShm.attach());
            assert(corruptShm.error() == SharedMemory::InvalidSize);
            assert(!corruptShm.errorString().isEmpty());

            Kite::File::remove(shmFilePath);
            assert(!corruptShm.attach());
            assert(corruptShm.error() == SharedMemory::NotFound);
            SharedMemory::remove(corruptKey);

            // Corrupted slot bounds in read and readAny
            const String boundsKey = "kite_bounds_corrupt_" + uniqueSuffix;
            SharedMemory::remove(boundsKey);
            SharedMemory boundsWriter(boundsKey);
            assert(boundsWriter.create(4096));
            assert(boundsWriter.write(ByteArray("BOUND_TEST"), "BoundCh"));
            const String boundsNative = boundsWriter.nativeKey();
            boundsWriter.detach();

            const String boundsPath =
                boundsNative.startsWith('/') ? ("/dev/shm" + boundsNative) : ("/dev/shm/" + boundsNative);
            ByteArray rawShm;
            {
                Kite::File rf(boundsPath, Kite::File::ReadOnly);
                if (rf.isOpen())
                    rawShm = rf.readAllBytes();
            }
            if (rawShm.size() >= 64)
            {
                // Offset 40 = SegmentHeader(32B) + ChannelSlot::dataOffset(8B); set dataOffset = 0x01000000
                rawShm[43] = 0x01;
                assert(Kite::File::write(boundsPath, rawShm));

                SharedMemory boundsReader(boundsKey);
                assert(boundsReader.attach(SharedMemory::ReadOnly));
                ByteArray outCorrupt;
                String outCh;
                assert(!boundsReader.read(outCorrupt, "BoundCh", 10));
                assert(boundsReader.error() == SharedMemory::InvalidSize);
                assert(!boundsReader.readAny(outCorrupt, outCh, 10));
                assert(boundsReader.error() == SharedMemory::InvalidSize);
                boundsReader.detach();
            }
            SharedMemory::remove(boundsKey);
        }
#endif

        // Corrupted slot bounds in ring buffer (read)
        {
            const String slotCorruptKey = "kite_slot_corrupt_" + uniqueSuffix;
            SharedMemory::remove(slotCorruptKey);

            SharedMemory writerSlot(slotCorruptKey);
            assert(writerSlot.create(4096));
            assert(writerSlot.write(ByteArray("VALID_DATA"), "SlotCh"));

            SharedMemory readerSlot(slotCorruptKey);
            assert(readerSlot.attach(SharedMemory::ReadOnly));

            TelemetrySample wrongSizePod{};
            String dummyAnyCh;
            assert(!readerSlot.read(wrongSizePod, "MissingPodSlot", 10));
            assert(!readerSlot.readAny(wrongSizePod, dummyAnyCh, 10));
            assert(!readerSlot.read(wrongSizePod, "SlotCh", 10));

            readerSlot.detach();
            writerSlot.detach();
            SharedMemory::remove(slotCorruptKey);
        }

        peer.detach();
        SharedMemory::remove(keyA);
        SharedMemory::remove(keyB);
    }

#ifdef KITE_HAS_OPENCV_TESTS
    // 5. Optional OpenCV integration via <Kite/OpenCV.h>
    {
        const String uniqueSuffix = String::number(DateTime::now().toMSecsSinceEpoch());
        const String keyCv = "kite_test_cv_" + uniqueSuffix;
        SharedMemory::remove(keyCv);

        SharedMemory writer(keyCv);
        assert(writer.create(65536));
        assert(writer.isAttached());

        SharedMemory reader(keyCv);
        assert(reader.attach(SharedMemory::ReadOnly));

        // Contiguous 8x12 CV_8UC3 matrix + zero-copy views Span / Span2D / ByteArrayView
        cv::Mat frame(8, 12, CV_8UC3);
        for (int r = 0; r < frame.rows; ++r)
        {
            for (int c = 0; c < frame.cols; ++c)
            {
                frame.at<cv::Vec3b>(r, c) = cv::Vec3b(
                    static_cast<unsigned char>(r * 10 + c),
                    static_cast<unsigned char>(r + c * 5),
                    static_cast<unsigned char>(255 - r - c)
                );
            }
        }
        assert(toSpan(frame).size() == 8 * 12 * 3);
        assert(toByteArrayView(frame).size() == 8 * 12 * 3);
        const auto view2d = toSpan2D(frame);
        assert(view2d.width() == 12 * 3 && view2d.height() == 8);

        assert(writeMat(writer, frame, "CameraFront"));

        cv::Mat received;
        assert(readMat(reader, received, "CameraFront", Timeout(50), SkipUnmodified(false)));
        assert(!received.empty());
        assert(received.rows == 8 && received.cols == 12 && received.type() == CV_8UC3);
        for (int r = 0; r < frame.rows; ++r)
        {
            for (int c = 0; c < frame.cols; ++c)
            {
                assert(received.at<cv::Vec3b>(r, c) == frame.at<cv::Vec3b>(r, c));
            }
        }

        // Non-contiguous ROI slice (!isContinuous()) + Span2D / matFromSpan2D
        cv::Mat roi = frame(cv::Rect(2, 1, 5, 4));
        assert(!roi.isContinuous());
        assert(toSpan(roi).empty());
        assert(toByteArrayView(roi).isEmpty());
        const auto roiSpan2d = toSpan2D(roi);
        assert(roiSpan2d.width() == 5 * 3 && roiSpan2d.height() == 4);
        cv::Mat wrappedRoi = matFromSpan2D(roiSpan2d, 4, 5, CV_8UC3);
        assert(wrappedRoi.at<cv::Vec3b>(2, 3) == roi.at<cv::Vec3b>(2, 3));

        assert(writeMat(writer, roi, "CameraRoi"));

        cv::Mat receivedRoi;
        String outChan;
        assert(readAnyMat(reader, receivedRoi, outChan, Timeout(50)));
        assert(outChan == "CameraRoi");
        assert(receivedRoi.rows == 4 && receivedRoi.cols == 5 && receivedRoi.type() == CV_8UC3);
        for (int r = 0; r < roi.rows; ++r)
        {
            for (int c = 0; c < roi.cols; ++c)
            {
                assert(receivedRoi.at<cv::Vec3b>(r, c) == roi.at<cv::Vec3b>(r, c));
            }
        }

        // Empty cv::Mat() matrix and wrapping ByteArray in matFromBuffer()
        assert(writeMat(writer, cv::Mat(), "CameraEmpty"));
        cv::Mat emptied = received.clone();
        assert(readMat(reader, emptied, "CameraEmpty"));
        assert(emptied.empty());

        ByteArray rawBuf(4 * 6 * 3, static_cast<char>(0x2A));
        cv::Mat fromBuf = matFromBuffer(rawBuf, 4, 6, CV_8UC3);
        assert(!fromBuf.empty());
        assert(fromBuf.at<cv::Vec3b>(1, 2) == cv::Vec3b(0x2A, 0x2A, 0x2A));
        const ByteArray copiedRoi = toByteArray(roi);
        assert(copiedRoi.size() == 4 * 5 * 3);

        // Attempting to read POD data as cv::Mat must return false
        assert(writer.write(TelemetrySample{77, 1.5, 3}, "PodChan"));
        cv::Mat wrongKind;
        assert(!readMat(reader, wrongKind, "PodChan"));

        reader.detach();
        writer.detach();
        SharedMemory::remove(keyCv);
    }
#endif

    return 0;
}
