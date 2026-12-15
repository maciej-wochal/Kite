#include <Kite/Core.h>

struct SensorPacket
{
    uint64 sequence = 0;
    double temperature = 0.0;
    double pressureHpa = 0.0;
};

int runProducerWorker(const String& busKey, const String& channel, int count)
{
    SharedMemory shm{busKey};
    if (not shm.attach())
    {
        kCritical() << "[Producer" << channel << "] attach() failed:" << shm.errorString();
        return 1;
    }

    const double baseTemp = (channel == "Cam1") ? 21.5 : (channel == "Cam2") ? 34.2 : 12.8;
    const double basePress = (channel == "Cam1") ? 1013.2 : (channel == "Cam2") ? 998.5 : 1024.0;

    for (int i = 1; i <= count; ++i)
    {
        const SensorPacket pkt{static_cast<uint64>(i), baseTemp + i * 0.3, basePress + i * 0.5};
        shm.write(pkt, channel);
        Thread::msleep(35);
    }
    return 0;
}

int main(int argc, char* argv[])
{
    CommandLineParser cli;
    cli.setApplicationDescription("Multi-process IPC bus demo (SharedMemory + SystemSemaphore + Process)");
    cli.addHelpOption();
    cli.option("--worker", "Run process as a producer for the given channel");
    cli.option("--bus", "Shared memory segment key", "kite_demo_ipc");
    if (not cli.parse(argc, argv))
        return 1;

    const String busKey = cli.value("bus");
    if (cli.isSet("worker"))
        return runProducerWorker(busKey, cli.value("worker"), 3);

    // 1. Single-instance supervisor guard (SEM_UNDO protects against SIGKILL)
    SystemSemaphore supervisorLock(busKey + "_supervisor");
    auto lockGuard = supervisorLock.tryLock();
    if (not lockGuard)
    {
        kWarning() << "Another supervisor instance is already running!";
        return 1;
    }

    SharedMemory::remove(busKey);
    SharedMemory bus{busKey};
    if (not bus.create(256 * 1024))
    {
        kCritical() << "Failed to create SharedMemory:" << bus.errorString();
        return 1;
    }

    // 2. Spawn 3 independent producer processes ("Cam1", "Cam2", "Lidar")
    const String selfExe = CoreApplication::applicationFilePath();
    Process procCam1, procCam2, procLidar;
    procCam1.start(selfExe, {"--bus", busKey, "--worker", "Cam1"});
    procCam2.start(selfExe, {"--bus", busKey, "--worker", "Cam2"});
    procLidar.start(selfExe, {"--bus", busKey, "--worker", "Lidar"});

    // 3. Read latest packets across any channel (readAny), skipping duplicates and samples older than 2000 ms
    StringList seenChannels;
    int receivedUpdates = 0;
    ElapsedTimer deadline;
    deadline.start();

    while (seenChannels.size() < 3 and not deadline.hasExpired(4000))
    {
        SensorPacket pkt{};
        String sourceChannel;
        if (bus.readAny(pkt, sourceChannel, 200, 2000))
        {
            ++receivedUpdates;
            if (not seenChannels.contains(sourceChannel))
                seenChannels.append(sourceChannel);
            println(
                "[Consumer] Channel: {:<6} | Seq: {:02d} | Temp: {:.1f} °C | Pressure: {:.1f} hPa",
                sourceChannel,
                pkt.sequence,
                pkt.temperature,
                pkt.pressureHpa
            );
        }
    }

    procCam1.waitForFinished(2000);
    procCam2.waitForFinished(2000);
    procLidar.waitForFinished(2000);
    bus.detach();
    SharedMemory::remove(busKey);

    println(
        "Received updates from {} channels ({} reads) across separate processes.", seenChannels.size(), receivedUpdates
    );
    return (seenChannels.size() == 3) ? 0 : 1;
}
