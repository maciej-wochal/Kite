#include <Kite/Debug.h>
#include <Kite/Dir.h>
#include <Kite/Environment.h>
#include <Kite/File.h>
#include <Kite/Process.h>

#if !defined(_WIN32)
#include <cerrno>
#include <signal.h>
#include <sys/resource.h>
#endif

using Kite::AtomicInt;
using Kite::ByteArray;
using Kite::ByteArrayView;
using Kite::CancelToken;
using Kite::Dir;
using Kite::ElapsedTimer;
using Kite::Env;
using Kite::File;
using Kite::Map;
using Kite::Mutex;
using Kite::MutexLocker;
using Kite::Process;
using Kite::ProcessResult;
using Kite::String;
using Kite::StringList;
using Kite::StringView;
using Kite::Thread;

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            cCritical() << "Test failed at line" << __LINE__ << ":" << #condition;                                     \
            return __LINE__;                                                                                           \
        }                                                                                                              \
    } while (false)

namespace
{
    int testGettersAndDefaults()
    {
        Process proc;
        CHECK(proc.state() == Process::NotRunning);
        CHECK(proc.exitCode() == 0);
        CHECK(proc.exitStatus() == Process::NormalExit);
        CHECK(proc.processId() == 0);
        CHECK(proc.errorString().isEmpty());
        CHECK(proc.program().isEmpty());
        CHECK(proc.arguments().isEmpty());
        CHECK(proc.workingDirectory().isEmpty());
        CHECK(proc.processChannelMode() == Process::SeparateChannels);
        CHECK(proc.standardOutputProcess() == nullptr);
        CHECK(proc.maxOutputBufferSize() == 64u * 1024u * 1024u);
        CHECK(!proc.isCanceled());

        proc.setProgram("/bin/echo");
        CHECK(proc.program() == "/bin/echo");

        const StringList args{"-n", "abc"};
        proc.setArguments(args);
        CHECK(proc.arguments().size() == 2);
        CHECK(proc.arguments().at(0) == "-n");
        CHECK(proc.arguments().at(1) == "abc");

        proc.setWorkingDirectory("/tmp");
        CHECK(proc.workingDirectory() == "/tmp");

        proc.setProcessChannelMode(Process::MergedChannels);
        CHECK(proc.processChannelMode() == Process::MergedChannels);
        proc.setProcessChannelMode(Process::SeparateChannels);
        CHECK(proc.processChannelMode() == Process::SeparateChannels);

        proc.setMaxOutputBufferSize(1024);
        CHECK(proc.maxOutputBufferSize() == 1024);

        proc.setStandardOutputProcess(&proc);
        CHECK(proc.standardOutputProcess() == nullptr);

        CHECK(!proc.waitForStarted(10));
        CHECK(proc.waitForFinished(10));
        CHECK(proc.write("ignored") == -1);
        proc.closeWriteChannel();
        proc.terminate();
        proc.kill();
        CHECK(proc.readAllStandardOutput().isEmpty());
        CHECK(proc.readAllStandardError().isEmpty());

        return 0;
    }

    int testBasicExecutionAndReuse()
    {
        Process proc;
#ifdef _WIN32
        CHECK(proc.start("cmd", {"/c", "echo", "hello", "core"}));
        CHECK(proc.waitForFinished(5000));
        CHECK(proc.state() == Process::NotRunning);
        CHECK(proc.exitStatus() == Process::NormalExit);
        CHECK(proc.exitCode() == 0);
        CHECK(proc.readAllStandardOutput().toString().trimmed() == "hello core");
        CHECK(proc.readAllStandardOutput().isEmpty());

        CHECK(proc.start("cmd", {"/c", "<nul set /p=reused_ok& exit /b 3"}));
        CHECK(proc.waitForFinished(5000));
        CHECK(proc.state() == Process::NotRunning);
        CHECK(proc.exitStatus() == Process::NormalExit);
        CHECK(proc.exitCode() == 3);
        CHECK(proc.readAllStandardOutput().toString() == "reused_ok");

        CHECK(Process::execute("cmd", {"/c", "exit /b 0"}) == 0);
        CHECK(Process::execute("cmd", {"/c", "exit /b 1"}) == 1);
        CHECK(Process::execute("cmd", {"/c", "exit /b 42"}) == 42);
        CHECK(Process::execute("C:/nonexistent_core_binary_xyz.exe") == -2);
        CHECK(Process::execute("") == -2);
#else
        CHECK(proc.start("/bin/echo", {"hello", "core"}));
        CHECK(proc.waitForFinished(5000));
        CHECK(proc.state() == Process::NotRunning);
        CHECK(proc.exitStatus() == Process::NormalExit);
        CHECK(proc.exitCode() == 0);
        CHECK(proc.readAllStandardOutput().toString().trimmed() == "hello core");
        CHECK(proc.readAllStandardOutput().isEmpty());

        CHECK(proc.start("/bin/sh", {"-c", "printf 'reused_ok'; exit 3"}));
        CHECK(proc.waitForFinished(5000));
        CHECK(proc.state() == Process::NotRunning);
        CHECK(proc.exitStatus() == Process::NormalExit);
        CHECK(proc.exitCode() == 3);
        CHECK(proc.readAllStandardOutput().toString() == "reused_ok");

        CHECK(Process::execute("/bin/true") == 0);
        CHECK(Process::execute("/bin/false") == 1);
        CHECK(Process::execute("/bin/sh", {"-c", "exit 42"}) == 42);
        CHECK(Process::execute("/nonexistent_core_binary_xyz") == -2);
        CHECK(Process::execute("") == -2);
#endif

        return 0;
    }

    int testWorkingDirectory()
    {
        const String baseTemp = Dir::tempPath() + "/kite_process_wd_test";
        Dir::removeRecursively(baseTemp);
        CHECK(Dir::makePath(baseTemp));

        Process proc;
        proc.setWorkingDirectory(baseTemp);
        CHECK(proc.workingDirectory() == baseTemp);
#ifdef _WIN32
        CHECK(proc.start("cmd", {"/c", "cd"}));
#else
        CHECK(proc.start("/bin/pwd"));
#endif
        CHECK(proc.waitForFinished(5000));
        CHECK(proc.exitCode() == 0);

        const String reportedWd = proc.readAllStandardOutput().toString().trimmed();
        CHECK(reportedWd.endsWith("kite_process_wd_test"));

        Process badWdProc;
        badWdProc.setWorkingDirectory("/nonexistent_kite_working_dir_987654");
#ifdef _WIN32
        CHECK(!badWdProc.start("cmd", {"/c", "cd"}));
#else
        CHECK(!badWdProc.start("/bin/pwd"));
#endif
        CHECK(badWdProc.state() == Process::NotRunning);
        CHECK(!badWdProc.errorString().isEmpty());

        Dir::removeRecursively(baseTemp);
        return 0;
    }

    int testEnvironment()
    {
        Map<String, String> envMap = Env::systemEnvironment();
        envMap.insert("KITE_PROC_TEST_VAR", "custom_value_777");
        envMap.insert("KITE_PROC_EMPTY_VAR", "");

        Process proc;
        proc.setEnvironment(envMap);
#ifdef _WIN32
        CHECK(proc.start("cmd", {"/c", "if defined KITE_PROC_TEST_VAR (echo %KITE_PROC_TEST_VAR%) else (echo unset)"}));
        CHECK(proc.waitForFinished(5000));
        CHECK(proc.exitCode() == 0);
        CHECK(proc.readAllStandardOutput().toString().trimmed() == "custom_value_777");

        proc.clearEnvironment();
        CHECK(proc.start("cmd", {"/c", "if defined KITE_PROC_TEST_VAR (echo %KITE_PROC_TEST_VAR%) else (echo unset)"}));
        CHECK(proc.waitForFinished(5000));
        CHECK(proc.exitCode() == 0);
        CHECK(proc.readAllStandardOutput().toString().trimmed() == "unset");
#else
        CHECK(proc.start("/bin/sh", {"-c", "printf '%s|%s' \"$KITE_PROC_TEST_VAR\" \"${KITE_PROC_EMPTY_VAR:-empty}\""})
        );
        CHECK(proc.waitForFinished(5000));
        CHECK(proc.exitCode() == 0);
        CHECK(proc.readAllStandardOutput().toString() == "custom_value_777|empty");

        proc.clearEnvironment();
        CHECK(proc.start("/bin/sh", {"-c", "printf '%s' \"${KITE_PROC_TEST_VAR:-unset}\""}));
        CHECK(proc.waitForFinished(5000));
        CHECK(proc.exitCode() == 0);
        CHECK(proc.readAllStandardOutput().toString() == "unset");
#endif

        return 0;
    }

    int testStdinWritesAndCloseChannel()
    {
#if !defined(_WIN32)
        Process catProc;
        CHECK(catProc.start("/bin/cat"));
        CHECK(catProc.state() == Process::Running);
        CHECK(catProc.processId() > 0);

        CHECK(catProc.write(nullptr, 0) == 0);
        CHECK(catProc.write(ByteArrayView{}) == 0);

        CHECK(catProc.writeLine("linia_1") == 8);
        CHECK(catProc.writeLine() == 1);
        CHECK(catProc.write("cstr_") == 5);
        CHECK(catProc.write(String("str_")) == 4);
        CHECK(catProc.write(StringView("sv_")) == 3);
        const ByteArray ba("ba_");
        CHECK(catProc.write(ba) == 3);
        CHECK(catProc.writeBytes(ByteArrayView("bytes")) == 5);

        catProc.closeWriteChannel();
        catProc.closeWriteChannel();
        CHECK(catProc.write("after_close") == -1);

        CHECK(catProc.waitForFinished(5000));
        CHECK(catProc.exitCode() == 0);
        CHECK(catProc.readAllStandardOutput().toString() == "linia_1\n\ncstr_str_sv_ba_bytes");

        Process binCat;
        CHECK(binCat.start("/bin/cat"));
        const ByteArray rawChunk{0x41, 0x42, 0x43, 0x44};
        CHECK(binCat.write(rawChunk.view().sliced(1, 2)) == 2);
        binCat.closeWriteChannel();
        CHECK(binCat.waitForFinished(5000));
        CHECK(binCat.readAllStandardOutput() == (ByteArray{0x42, 0x43}));
#else
        Process echoStdin;
        CHECK(echoStdin.start("findstr", {".*"}));
        CHECK(echoStdin.state() == Process::Running);
        CHECK(echoStdin.processId() > 0);
        CHECK(echoStdin.write(nullptr, 0) == 0);
        CHECK(echoStdin.write(ByteArrayView{}) == 0);
        CHECK(echoStdin.writeLine("linia_win_1") == 12);
        echoStdin.closeWriteChannel();
        echoStdin.closeWriteChannel();
        CHECK(echoStdin.write("after_close") == -1);
        CHECK(echoStdin.waitForFinished(5000));
        CHECK(echoStdin.exitCode() == 0);
        CHECK(echoStdin.readAllStandardOutput().toString().trimmed() == "linia_win_1");
#endif

        return 0;
    }

    int testStdoutStderrAndMergedChannels()
    {
        Process errProc;
#ifdef _WIN32
        CHECK(errProc.start("cmd", {"/c", "echo out_msg& echo err_msg 1>&2& exit /b 7"}));
#else
        CHECK(errProc.start("/bin/sh", {"-c", "echo out_msg; echo err_msg >&2; exit 7"}));
#endif
        CHECK(errProc.waitForFinished(5000));
        CHECK(errProc.exitCode() == 7);
        CHECK(errProc.exitStatus() == Process::NormalExit);
        CHECK(errProc.readAllStandardOutput().toString().trimmed() == "out_msg");
        CHECK(errProc.readAllStandardError().toString().trimmed() == "err_msg");
        CHECK(errProc.readAllStandardError().isEmpty());

        Process mergedProc;
        mergedProc.setProcessChannelMode(Process::MergedChannels);
#ifdef _WIN32
        CHECK(mergedProc.start("cmd", {"/c", "echo first& echo second 1>&2"}));
#else
        CHECK(mergedProc.start("/bin/sh", {"-c", "echo first; echo second >&2"}));
#endif
        CHECK(mergedProc.waitForFinished(5000));
        const String combined = mergedProc.readAllStandardOutput().toString();
        CHECK(combined.contains("first"));
        CHECK(combined.contains("second"));
        CHECK(mergedProc.readAllStandardError().isEmpty());

        return 0;
    }

    int testTerminateAndKill()
    {
#if !defined(_WIN32)
        Process termProc;
        CHECK(termProc.start("/bin/sleep", {"30"}));
        CHECK(termProc.waitForStarted(2000));
        CHECK(termProc.state() == Process::Running);
        CHECK(termProc.processId() > 0);
        termProc.terminate();
        CHECK(termProc.waitForFinished(5000));
        CHECK(termProc.state() == Process::NotRunning);
        CHECK(termProc.exitStatus() == Process::CrashExit);
        CHECK(termProc.exitCode() == 128 + SIGTERM);

        Process killProc;
        CHECK(killProc.start("/bin/sleep", {"30"}));
        CHECK(killProc.waitForStarted(2000));
        CHECK(killProc.state() == Process::Running);
        killProc.kill();
        CHECK(killProc.waitForFinished(5000));
        CHECK(killProc.state() == Process::NotRunning);
        CHECK(killProc.exitStatus() == Process::CrashExit);
        CHECK(killProc.exitCode() == 128 + SIGKILL);
#endif
        return 0;
    }

    int testTimeoutsAndRunningGuard()
    {
        Process slowProc;
#ifdef _WIN32
        CHECK(slowProc.start("ping", {"-n", "11", "127.0.0.1"}));
#else
        CHECK(slowProc.start("/bin/sleep", {"10"}));
#endif
        CHECK(slowProc.waitForStarted(2000));
        CHECK(slowProc.state() == Process::Running);

#ifdef _WIN32
        CHECK(!slowProc.start("cmd", {"/c", "exit", "0"}));
#else
        CHECK(!slowProc.start("/bin/true"));
#endif
        CHECK(slowProc.errorString() == "Process is already running");

        CHECK(!slowProc.waitForFinished(50));
        CHECK(slowProc.state() == Process::Running);
        CHECK(slowProc.errorString().contains("Timed out"));

        slowProc.kill();
        CHECK(slowProc.waitForFinished(3000));
        CHECK(slowProc.state() == Process::NotRunning);

        ElapsedTimer execTimer;
        execTimer.start();
#ifdef _WIN32
        CHECK(Process::execute("ping", {"-n", "11", "127.0.0.1"}, 50) == -1);
#else
        CHECK(Process::execute("/bin/sleep", {"10"}, 50) == -1);
#endif
        CHECK(execTimer.elapsed() < 2000);

        return 0;
    }

    int testErrorHandlingAndValidation()
    {
        Process emptyProc;
        CHECK(!emptyProc.start());
        CHECK(emptyProc.errorString() == "Program name is empty");
        CHECK(!emptyProc.start(""));
        CHECK(emptyProc.errorString() == "Program name is empty");

        Process badProc;
        CHECK(!badProc.start("/nonexistent_core_binary_xyz"));
        CHECK(badProc.state() == Process::NotRunning);
        CHECK(!badProc.errorString().isEmpty());

        {
            Process p;
            String badProg(StringView("/bin/echo\0evil", 14));
            CHECK(!p.start(badProg));
            CHECK(p.errorString().contains("NUL"));
        }

        {
            Process p;
            String nulArg(StringView("safe\0--evil", 11));
            CHECK(!p.start("/bin/echo", {nulArg}));
            CHECK(p.errorString().contains("NUL"));
        }

        {
            Process p;
            String nulDir(StringView("/tmp\0evil", 9));
            p.setWorkingDirectory(nulDir);
            CHECK(!p.start("/bin/echo", {"ok"}));
            CHECK(p.errorString().contains("NUL"));
        }

        {
            Process p;
            Map<String, String> badEnv;
            badEnv.insert(String(StringView("KEY\0BAD", 7)), "val");
            p.setEnvironment(badEnv);
            CHECK(!p.start("/bin/echo", {"ok"}));
            CHECK(p.errorString().contains("NUL"));
        }
        {
            Process p;
            Map<String, String> badEnv;
            badEnv.insert("GOOD_KEY", String(StringView("VAL\0BAD", 7)));
            p.setEnvironment(badEnv);
            CHECK(!p.start("/bin/echo", {"ok"}));
            CHECK(p.errorString().contains("NUL"));
        }

        return 0;
    }

    int testOutputBufferLimitAndStreamingCallbacks()
    {
        Process capProc;
        capProc.setMaxOutputBufferSize(10);
        CHECK(capProc.maxOutputBufferSize() == 10);
#ifdef _WIN32
        CHECK(capProc.start("cmd", {"/c", "echo 0123456789ABCDEFGHIJ"}));
#else
        CHECK(capProc.start("/bin/sh", {"-c", "printf '0123456789ABCDEFGHIJ'"}));
#endif
        CHECK(capProc.waitForFinished(5000));
        CHECK(capProc.exitCode() == 0);
        CHECK(capProc.readAllStandardOutput().toString() == "0123456789");

        Mutex cbMutex;
        ByteArray streamedOut;
        ByteArray streamedErr;
        AtomicInt outChunks{0};
        AtomicInt errChunks{0};

        Process streamProc;
        streamProc.onReadyReadStandardOutput(
            [&](ByteArrayView chunk)
            {
                MutexLocker lock(cbMutex);
                streamedOut.append(chunk);
                outChunks.fetch_add(1);
            }
        );
        streamProc.onReadyReadStandardError(
            [&](ByteArrayView chunk)
            {
                MutexLocker lock(cbMutex);
                streamedErr.append(chunk);
                errChunks.fetch_add(1);
            }
        );
#ifdef _WIN32
        CHECK(streamProc.start("cmd", {"/c", "echo part1-& echo part2& echo err1 1>&2"}));
        CHECK(streamProc.waitForFinished(5000));
        CHECK(outChunks.load() >= 1);
        CHECK(errChunks.load() >= 1);
        {
            MutexLocker lock(cbMutex);
            const String outStr = streamedOut.toString();
            CHECK(outStr.contains("part1-") && outStr.contains("part2"));
            CHECK(streamedErr.toString().trimmed() == "err1");
        }
#else
        CHECK(streamProc.start("/bin/sh", {"-c", "printf 'part1-'; sleep 0.04; printf 'part2'; printf 'err1' >&2"}));
        CHECK(streamProc.waitForFinished(5000));
        CHECK(outChunks.load() >= 1);
        CHECK(errChunks.load() >= 1);
        {
            MutexLocker lock(cbMutex);
            CHECK(streamedOut == ByteArray("part1-part2"));
            CHECK(streamedErr == ByteArray("err1"));
        }
#endif

        return 0;
    }

    int testProcessPiping()
    {
#ifdef _WIN32
        {
            Process producer;
            Process consumer;
            producer.setStandardOutputProcess(&consumer);
            CHECK(producer.standardOutputProcess() == &consumer);
            CHECK(consumer.start("findstr", {"pipe"}));
            CHECK(producer.start("cmd", {"/c", "echo hello pipe"}));
            CHECK(producer.waitForFinished(5000));
            CHECK(consumer.waitForFinished(5000));
            CHECK(producer.readAllStandardOutput().isEmpty());
            CHECK(consumer.readAllStandardOutput().trimmed() == ByteArray("hello pipe"));
        }

        {
            Process stage1;
            Process stage2;
            Process stage3;
            stage1.setStandardOutputProcess(&stage2);
            stage2.setStandardOutputProcess(&stage3);

            CHECK(stage3.start("findstr", {"alpha_two"}));
            CHECK(stage2.start("findstr", {"alpha"}));
            CHECK(stage1.start("cmd", {"/c", "(echo alpha&echo beta&echo alpha_two)"}));

            CHECK(stage1.waitForFinished(5000));
            CHECK(stage2.waitForFinished(5000));
            CHECK(stage3.waitForFinished(5000));
            CHECK(stage3.exitCode() == 0);
            CHECK(stage3.readAllStandardOutput().toString().trimmed() == "alpha_two");
        }
#else
        {
            Process producer;
            Process consumer;
            producer.setStandardOutputProcess(&consumer);
            CHECK(producer.standardOutputProcess() == &consumer);
            CHECK(consumer.start("/usr/bin/tr", {"a-z", "A-Z"}));
            CHECK(producer.start("/bin/sh", {"-c", "printf 'hello pipe\\n'"}));
            CHECK(producer.waitForFinished(5000));
            CHECK(consumer.waitForFinished(5000));
            CHECK(producer.readAllStandardOutput().isEmpty());
            CHECK(consumer.readAllStandardOutput().trimmed() == ByteArray("HELLO PIPE"));
        }

        {
            Process stage1;
            Process stage2;
            Process stage3;
            stage1.setStandardOutputProcess(&stage2);
            stage2.setStandardOutputProcess(&stage3);

            CHECK(stage3.start("/usr/bin/grep", {"ALPHA"}));
            CHECK(stage2.start("/usr/bin/tr", {"a-z", "A-Z"}));
            CHECK(stage1.start("/bin/sh", {"-c", "printf 'alpha\\nbeta\\nalpha_two\\n'"}));

            CHECK(stage1.waitForFinished(5000));
            CHECK(stage2.waitForFinished(5000));
            CHECK(stage3.waitForFinished(5000));
            CHECK(stage3.exitCode() == 0);
            CHECK(stage3.readAllStandardOutput().toString() == "ALPHA\nALPHA_TWO\n");
        }
#endif

        return 0;
    }

    int testStartDetached()
    {
        CHECK(!Process::startDetached(""));
        CHECK(!Process::startDetached(StringView("/bin/echo\0bad", 13)));

        const String baseTemp = Dir::tempPath() + "/kite_process_detached_test";
        Dir::removeRecursively(baseTemp);
        CHECK(Dir::makePath(baseTemp));

        const String markerFile = baseTemp + "/detached_marker.txt";
#ifdef _WIN32
        CHECK(Process::startDetached("cmd", {"/c", "echo detached_ok> detached_marker.txt"}, baseTemp));
#else
        CHECK(Process::startDetached("/bin/sh", {"-c", "printf 'detached_ok' > detached_marker.txt"}, baseTemp));
#endif

        ElapsedTimer waitTimer;
        waitTimer.start();
        bool created = false;
        while (!waitTimer.hasExpired(3000))
        {
            if (File::exists(markerFile) && File::readText(markerFile).trimmed() == "detached_ok")
            {
                created = true;
                break;
            }
            Thread::msleep(20);
        }
        CHECK(created);

        Dir::removeRecursively(baseTemp);
        return 0;
    }

    int testDirectCancelToken()
    {
        CancelToken token;
        Process proc;
        proc.setCancelToken(token);
        CHECK(!proc.isCanceled());
        CHECK(!proc.cancelToken().isCanceled());

        auto canceler = Thread::create(
            [token]()
            {
                Thread::msleep(40);
                token.cancel();
            }
        );
        canceler->start();

        ElapsedTimer timer;
        timer.start();
#ifdef _WIN32
        CHECK(proc.start("ping", {"-n", "11", "127.0.0.1"}));
#else
        CHECK(proc.start("/bin/sleep", {"10"}));
#endif
        CHECK(!proc.waitForFinished(5000));
        canceler->wait();

        CHECK(proc.isCanceled());
        CHECK(proc.errorString() == "Process canceled");
        proc.waitForFinished(1000);
        CHECK(proc.state() == Process::NotRunning);
        CHECK(timer.elapsed() < 2000);

        return 0;
    }

    int testDeclarativeRun()
    {
        const String tmpDir = Dir::tempPath();
#ifdef _WIN32
        const ProcessResult res = Kite::Run(
            "cmd",
            Kite::Args{"/c", "set /p line=& call echo GOT:%line%:%CUSTOM_VAR%"},
            Kite::StdIn{"hello_cute\r\n"},
            Kite::Env{{{"CUSTOM_VAR", "42"}}},
            Kite::WorkDir{tmpDir},
            Kite::Timeout{5000}
        );
        CHECK(res.ok());
        CHECK(static_cast<bool>(res));
        CHECK(res.started);
        CHECK(!res.timedOut);
        CHECK(!res.canceled);
        CHECK(res.exitCode == 0);
        CHECK(res.outputText().trimmed() == "GOT:hello_cute:42");
        CHECK(res.errorText().isEmpty());

        const ProcessResult mergedRes = Kite::Run(
            "cmd",
            Kite::Args{"/c", "set /p line=& call echo %line%& echo err_joined 1>&2"},
            Kite::StdIn{ByteArray("in_joined_\r\n")},
            Kite::WorkingDir{tmpDir},
            Kite::ExecTimeout{5000},
            Process::MergedChannels
        );
        CHECK(mergedRes.ok());
        CHECK(mergedRes.outputText().contains("in_joined_"));
        CHECK(mergedRes.outputText().contains("err_joined"));
        CHECK(mergedRes.errorText().isEmpty());

        const ProcessResult failCodeRes = Kite::Run("cmd", Kite::Args{"/c", "echo fail_err 1>&2&exit /b 9"});
        CHECK(!failCodeRes.ok());
        CHECK(!static_cast<bool>(failCodeRes));
        CHECK(failCodeRes.started);
        CHECK(!failCodeRes.timedOut);
        CHECK(!failCodeRes.canceled);
        CHECK(failCodeRes.exitCode == 9);
        CHECK(failCodeRes.errorText().trimmed() == "fail_err");

        const ProcessResult missingRes = Kite::Run("/nonexistent_kite_run_binary_xyz");
        CHECK(!missingRes.ok());
        CHECK(!missingRes.started);
        CHECK(missingRes.exitCode == -2);
        CHECK(!missingRes.errorString.isEmpty());

        const ProcessResult timeoutRes = Kite::Run("ping", Kite::Args{"-n", "6", "127.0.0.1"}, Kite::Timeout{60});
        CHECK(!timeoutRes);
        CHECK(timeoutRes.started);
        CHECK(timeoutRes.timedOut);
        CHECK(!timeoutRes.canceled);
        CHECK(timeoutRes.exitCode == -1);

        CancelToken preCanceled;
        preCanceled.cancel();
        const ProcessResult preRes = Kite::Run("ping", Kite::Args{"-n", "6", "127.0.0.1"}, preCanceled);
        CHECK(!preRes);
        CHECK(!preRes.started);
        CHECK(preRes.canceled);
        CHECK(preRes.exitCode == -1);

        CancelToken liveToken;
        auto killer = Thread::create(
            [liveToken]()
            {
                Thread::msleep(40);
                liveToken.cancel();
            }
        );
        killer->start();

        ElapsedTimer cancelTimer;
        cancelTimer.start();
        const ProcessResult liveRes =
            Kite::Run("ping", Kite::Args{"-n", "11", "127.0.0.1"}, Kite::Timeout{10000}, liveToken);
        killer->wait();

        CHECK(!liveRes);
        CHECK(liveRes.started);
        CHECK(liveRes.canceled);
        CHECK(!liveRes.timedOut);
        CHECK(cancelTimer.elapsed() < 2000);
#else
        const ProcessResult res = Kite::Run(
            "/bin/sh",
            Kite::Args{"-c", "read line; echo \"GOT:$line:$CUSTOM_VAR\""},
            Kite::StdIn{"hello_cute\n"},
            Kite::Env{{{"CUSTOM_VAR", "42"}}},
            Kite::WorkDir{tmpDir},
            Kite::Timeout{5000}
        );
        CHECK(res.ok());
        CHECK(static_cast<bool>(res));
        CHECK(res.started);
        CHECK(!res.timedOut);
        CHECK(!res.canceled);
        CHECK(res.exitCode == 0);
        CHECK(res.outputText().trimmed() == "GOT:hello_cute:42");
        CHECK(res.errorText().isEmpty());

        const ProcessResult mergedRes = Kite::Run(
            "/bin/sh",
            Kite::Args{"-c", "cat; echo err_joined >&2"},
            Kite::StdIn{ByteArray("in_joined_")},
            Kite::WorkingDir{tmpDir},
            Kite::ExecTimeout{5000},
            Process::MergedChannels
        );
        CHECK(mergedRes.ok());
        CHECK(mergedRes.outputText().contains("in_joined_"));
        CHECK(mergedRes.outputText().contains("err_joined"));
        CHECK(mergedRes.errorText().isEmpty());

        const ProcessResult failCodeRes = Kite::Run("/bin/sh", Kite::Args{"-c", "echo fail_err >&2; exit 9"});
        CHECK(!failCodeRes.ok());
        CHECK(!static_cast<bool>(failCodeRes));
        CHECK(failCodeRes.started);
        CHECK(!failCodeRes.timedOut);
        CHECK(!failCodeRes.canceled);
        CHECK(failCodeRes.exitCode == 9);
        CHECK(failCodeRes.errorText().trimmed() == "fail_err");

        const ProcessResult missingRes = Kite::Run("/nonexistent_kite_run_binary_xyz");
        CHECK(!missingRes.ok());
        CHECK(!missingRes.started);
        CHECK(missingRes.exitCode == -2);
        CHECK(!missingRes.errorString.isEmpty());

        const ProcessResult timeoutRes = Kite::Run("/bin/sleep", Kite::Args{"5"}, Kite::Timeout{60});
        CHECK(!timeoutRes);
        CHECK(timeoutRes.started);
        CHECK(timeoutRes.timedOut);
        CHECK(!timeoutRes.canceled);
        CHECK(timeoutRes.exitCode == -1);

        CancelToken preCanceled;
        preCanceled.cancel();
        const ProcessResult preRes = Kite::Run("/bin/sleep", Kite::Args{"5"}, preCanceled);
        CHECK(!preRes);
        CHECK(!preRes.started);
        CHECK(preRes.canceled);
        CHECK(preRes.exitCode == -1);

        CancelToken liveToken;
        auto killer = Thread::create(
            [liveToken]()
            {
                Thread::msleep(40);
                liveToken.cancel();
            }
        );
        killer->start();

        ElapsedTimer cancelTimer;
        cancelTimer.start();
        const ProcessResult liveRes = Kite::Run("/bin/sleep", Kite::Args{"10"}, Kite::Timeout{10000}, liveToken);
        killer->wait();

        CHECK(!liveRes);
        CHECK(liveRes.started);
        CHECK(liveRes.canceled);
        CHECK(!liveRes.timedOut);
        CHECK(cancelTimer.elapsed() < 2000);
#endif

        return 0;
    }

    int testDestructorEdgeCasesAndRunOptions()
    {
#ifdef _WIN32
        // ~Process() kills a still-running child process
        {
            Process autoKilled;
            CHECK(autoKilled.start("ping", {"-n", "31", "127.0.0.1"}));
            CHECK(autoKilled.waitForStarted(2000));
            CHECK(autoKilled.state() == Process::Running);
        }

        // Stderr buffer limit and unlimited buffer (0)
        {
            Process errCap;
            errCap.setMaxOutputBufferSize(6);
            CHECK(errCap.start("cmd", {"/c", "echo ERR_OVERFLOW_DATA 1>&2"}));
            CHECK(errCap.waitForFinished(5000));
            CHECK(errCap.readAllStandardError().toString() == "ERR_OV");

            Process unlimited;
            unlimited.setMaxOutputBufferSize(0);
            CHECK(unlimited.maxOutputBufferSize() == 0);
            CHECK(unlimited.start("cmd", {"/c", "echo unlimited_ok"}));
            CHECK(unlimited.waitForFinished(5000));
            CHECK(unlimited.readAllStandardOutput().toString().trimmed() == "unlimited_ok");
        }

        // startDetached without working directory
        CHECK(Process::startDetached("cmd", {"/c", "exit", "0"}));
#else
        {
            Process autoKilled;
            CHECK(autoKilled.start("/bin/sleep", {"30"}));
            CHECK(autoKilled.waitForStarted(2000));
            CHECK(autoKilled.state() == Process::Running);
        }

        {
            Process errCap;
            errCap.setMaxOutputBufferSize(6);
            CHECK(errCap.start("/bin/sh", {"-c", "printf 'ERR_OVERFLOW_DATA' >&2"}));
            CHECK(errCap.waitForFinished(5000));
            CHECK(errCap.readAllStandardError().toString() == "ERR_OV");

            Process unlimited;
            unlimited.setMaxOutputBufferSize(0);
            CHECK(unlimited.maxOutputBufferSize() == 0);
            CHECK(unlimited.start("/bin/sh", {"-c", "printf 'unlimited_ok'"}));
            CHECK(unlimited.waitForFinished(5000));
            CHECK(unlimited.readAllStandardOutput().toString() == "unlimited_ok");
        }

        CHECK(Process::startDetached("/bin/true"));
#endif

#ifdef _WIN32
        const StringList argList{"/c", "set /p line=& call echo %line%:%LV_VAR%"};
        const Kite::Args lvalArgs(argList);
        const Kite::WorkDir lvalDir(Dir::tempPath());
        Kite::Env rawEnv;
        rawEnv.insert("LV_VAR", "ok_lv");
        const Kite::Env lvalEnv = rawEnv;
        const Kite::StdIn lvalIn("stdin_from_cstr\r\n");

        const ProcessResult lvRes = Kite::Run("cmd", lvalArgs, lvalDir, lvalEnv, lvalIn);
        CHECK(lvRes.ok());
        CHECK(lvRes.outputText().trimmed() == "stdin_from_cstr:ok_lv");

        const Kite::StdIn emptyStdIn;
        const Kite::StdIn nullStdIn(static_cast<const char*>(nullptr));
        const Kite::StdIn svStdIn(StringView("sv_input\r\n"));
        const Kite::Args defaultArgs{StringList{"/c", "findstr", ".*"}};
        const ProcessResult svRes = Kite::Run("cmd", defaultArgs, emptyStdIn, nullStdIn, svStdIn);
        CHECK(svRes.ok());
        CHECK(svRes.outputText().trimmed() == "sv_input");

        const ProcessResult badDirRun =
            Kite::Run("cmd", Kite::Args{"/c", "cd"}, Kite::WorkDir{"/nonexistent_kite_run_dir_987654"});
        CHECK(!badDirRun.ok() && !badDirRun.started && badDirRun.exitCode == -2);

        {
            Process mergedMissing;
            mergedMissing.setProcessChannelMode(Process::MergedChannels);
            CHECK(!mergedMissing.start("/nonexistent_kite_merged_xyz"));
            CHECK(!mergedMissing.errorString().isEmpty());

            Process emptyWriteProc;
            CHECK(emptyWriteProc.start("findstr", {".*"}));
            CHECK(emptyWriteProc.write(ByteArray{}) == 0);
            CHECK(emptyWriteProc.write(String{}) == 0);
            CHECK(emptyWriteProc.write(StringView{}) == 0);
            CHECK(emptyWriteProc.write(static_cast<const char*>(nullptr)) == 0);
            emptyWriteProc.closeWriteChannel();
            CHECK(emptyWriteProc.waitForFinished(5000));
        }
#else
        const StringList argList{"-c", "cat; printf ':%s:%s' \"$LV_VAR\" \"$(basename \"$PWD\")\""};
        const Kite::Args lvalArgs(argList);
        const Kite::WorkDir lvalDir(String("/tmp"));
        Kite::Env rawEnv;
        rawEnv.insert("LV_VAR", "ok_lv");
        const Kite::Env lvalEnv = rawEnv;
        const Kite::StdIn lvalIn("stdin_from_cstr");

        const ProcessResult lvRes = Kite::Run("/bin/sh", lvalArgs, lvalDir, lvalEnv, lvalIn);
        CHECK(lvRes.ok());
        CHECK(lvRes.outputText() == "stdin_from_cstr:ok_lv:tmp");

        const Kite::StdIn emptyStdIn;
        const Kite::StdIn nullStdIn(static_cast<const char*>(nullptr));
        const Kite::StdIn svStdIn(StringView("sv_input"));
        const Kite::Args defaultArgs;
        const ProcessResult svRes = Kite::Run("/bin/cat", defaultArgs, emptyStdIn, nullStdIn, svStdIn);
        CHECK(svRes.ok());
        CHECK(svRes.outputText() == "sv_input");

        const ProcessResult badDirRun = Kite::Run("/bin/pwd", Kite::WorkDir{"/nonexistent_kite_run_dir_987654"});
        CHECK(!badDirRun.ok() && !badDirRun.started && badDirRun.exitCode == -2);

        {
            Process closedFdsProc;
            CHECK(closedFdsProc.start("/bin/sh", {"-c", "exec >&- 2>&-; sleep 0.06"}));
            CHECK(closedFdsProc.waitForFinished(-1));
            CHECK(closedFdsProc.exitCode() == 0);
        }

        {
            Process mergedMissing;
            mergedMissing.setProcessChannelMode(Process::MergedChannels);
            CHECK(!mergedMissing.start("/nonexistent_kite_merged_xyz"));
            CHECK(!mergedMissing.errorString().isEmpty());

            Process emptyWriteProc;
            CHECK(emptyWriteProc.start("/bin/cat"));
            CHECK(emptyWriteProc.write(ByteArray{}) == 0);
            CHECK(emptyWriteProc.write(String{}) == 0);
            CHECK(emptyWriteProc.write(StringView{}) == 0);
            CHECK(emptyWriteProc.write(static_cast<const char*>(nullptr)) == 0);
            emptyWriteProc.closeWriteChannel();
            CHECK(emptyWriteProc.waitForFinished(5000));
        }
#endif

        // Failed write() to closed stdin of child process (EPIPE with ignored SIGPIPE)
#if !defined(_WIN32)
        {
            auto prevSig = ::signal(SIGPIPE, SIG_IGN);
            Process brokenPipeProc;
            CHECK(brokenPipeProc.start("/bin/sh", {"-c", "exec <&-; sleep 0.08"}));
            Thread::msleep(30);
            const ByteArray bigChunk(65536, 'Z');
            const auto written = brokenPipeProc.write(bigChunk);
            CHECK(written == -1 || written < static_cast<Kite::int64>(bigChunk.size()));
            CHECK(brokenPipeProc.waitForFinished(5000));
            ::signal(SIGPIPE, prevSig);
        }
#else
        // Write to closed stdin of child process (ERROR_BROKEN_PIPE on Windows)
        {
            Process brokenPipeProc;
            CHECK(brokenPipeProc.start("cmd", {"/c", "exit", "0"}));
            CHECK(brokenPipeProc.waitForFinished(5000));
            const ByteArray bigChunk(65536, 'Z');
            const auto written = brokenPipeProc.write(bigChunk);
            CHECK(written == -1 || written < static_cast<Kite::int64>(bigChunk.size()));
        }
#endif

#ifdef _WIN32
        {
            const Kite::WorkDir nullWorkDir(static_cast<const char*>(nullptr));
            const Kite::StdIn lvalueNonEmptyIn(ByteArray("abc\r\n"));
            const String chunk64A(64, 'A');
            const String chunk64B(64, 'B');
            const ProcessResult bigOutRes = Kite::Run(
                "cmd",
                Kite::Args{
                    "/c",
                    "for /L %i in (1,1,300) do @echo " + chunk64A +
                    "& for /L %i in (1,1,150) do @echo " + chunk64B + " 1>&2"
                },
                nullWorkDir,
                lvalueNonEmptyIn,
                Process::SeparateChannels
            );
            CHECK(bigOutRes.ok());
            CHECK(bigOutRes.stdOut.size() >= 16384);
            CHECK(bigOutRes.stdErr.size() >= 8192);
        }

        CHECK(!Process::startDetached("cmd", {String(StringView("a\0b", 3))}));
        CHECK(!Process::startDetached("cmd", {}, StringView("C:/tmp\0bad", 10)));
        CHECK(Process::execute("cmd", {"/c", "exit", "0"}, -1) == 0);

        {
            Process badEnvKey1;
            Map<String, String> envEmptyKey;
            envEmptyKey.insert("", "val");
            badEnvKey1.setEnvironment(envEmptyKey);
            CHECK(!badEnvKey1.start("cmd", {"/c", "exit", "0"}));
            CHECK(badEnvKey1.errorString().contains("invalid"));

            Process badEnvKey2;
            Map<String, String> envEqKey;
            envEqKey.insert("BAD=KEY", "val");
            badEnvKey2.setEnvironment(envEqKey);
            CHECK(!badEnvKey2.start("cmd", {"/c", "exit", "0"}));
            CHECK(badEnvKey2.errorString().contains("invalid"));
        }

        {
            Process zeroTimeoutProc;
            Process dummyTarget;
            zeroTimeoutProc.setStandardOutputProcess(&dummyTarget);
            CHECK(zeroTimeoutProc.standardOutputProcess() == &dummyTarget);
            zeroTimeoutProc.setStandardOutputProcess(nullptr);
            CHECK(zeroTimeoutProc.standardOutputProcess() == nullptr);

            CHECK(zeroTimeoutProc.start("ping", {"-n", "6", "127.0.0.1"}));
            CHECK(!zeroTimeoutProc.waitForFinished(0));
            zeroTimeoutProc.kill();
            CHECK(zeroTimeoutProc.waitForFinished(3000));
        }
#else
        {
            const Kite::WorkDir nullWorkDir(static_cast<const char*>(nullptr));
            const Kite::StdIn lvalueNonEmptyIn(ByteArray("abc"));
            const ProcessResult bigOutRes = Kite::Run(
                "/bin/sh",
                Kite::Args{"-c", "head -c 16384 /dev/zero | tr '\\0' 'A'; head -c 8192 /dev/zero | tr '\\0' 'B' >&2"},
                nullWorkDir,
                lvalueNonEmptyIn,
                Process::SeparateChannels
            );
            CHECK(bigOutRes.ok());
            CHECK(bigOutRes.stdOut.size() == 16384);
            CHECK(bigOutRes.stdErr.size() == 8192);
        }

        CHECK(!Process::startDetached("/bin/echo", {String(StringView("a\0b", 3))}));
        CHECK(!Process::startDetached("/bin/echo", {}, StringView("/tmp\0bad", 8)));
        CHECK(Process::execute("/bin/true", {}, -1) == 0);

        {
            Process badEnvKey1;
            Map<String, String> envEmptyKey;
            envEmptyKey.insert("", "val");
            badEnvKey1.setEnvironment(envEmptyKey);
            CHECK(!badEnvKey1.start("/bin/true"));
            CHECK(badEnvKey1.errorString().contains("invalid"));

            Process badEnvKey2;
            Map<String, String> envEqKey;
            envEqKey.insert("BAD=KEY", "val");
            badEnvKey2.setEnvironment(envEqKey);
            CHECK(!badEnvKey2.start("/bin/true"));
            CHECK(badEnvKey2.errorString().contains("invalid"));
        }

        {
            Process bgHolder;
            CHECK(bgHolder.start("/bin/sh", {"-c", "(sleep 0.1) & exit 0"}));
            CHECK(bgHolder.waitForFinished(3000));
            CHECK(bgHolder.exitCode() == 0);
        }

        {
            Process zeroTimeoutProc;
            Process dummyTarget;
            zeroTimeoutProc.setStandardOutputProcess(&dummyTarget);
            CHECK(zeroTimeoutProc.standardOutputProcess() == &dummyTarget);
            zeroTimeoutProc.setStandardOutputProcess(nullptr);
            CHECK(zeroTimeoutProc.standardOutputProcess() == nullptr);

            CHECK(zeroTimeoutProc.start("/bin/sleep", {"5"}));
            CHECK(!zeroTimeoutProc.waitForFinished(0));
            zeroTimeoutProc.kill();
            CHECK(zeroTimeoutProc.waitForFinished(3000));
        }
#endif

        // pipe() call failures under a low RLIMIT_NOFILE descriptor limit (POSIX)
#if !defined(_WIN32)
        {
            struct rlimit origLim{};
            if (::getrlimit(RLIMIT_NOFILE, &origLim) == 0 && origLim.rlim_cur > 16)
            {
                for (rlim_t softLim : {rlim_t(3), rlim_t(5), rlim_t(7), rlim_t(9), rlim_t(11), rlim_t(13)})
                {
                    struct rlimit tightLim = origLim;
                    tightLim.rlim_cur = softLim;
                    if (::setrlimit(RLIMIT_NOFILE, &tightLim) == 0)
                    {
                        Process pipeFailProc;
                        const bool started = pipeFailProc.start("/bin/true");
                        ::setrlimit(RLIMIT_NOFILE, &origLim);
                        if (started)
                        {
                            CHECK(pipeFailProc.waitForFinished(3000));
                        }
                        else
                        {
                            CHECK(pipeFailProc.state() == Process::NotRunning);
                            CHECK(!pipeFailProc.errorString().isEmpty());
                        }
                    }
                }
            }
        }
#endif

#ifdef _WIN32
        {
            Process unstartedProc;
            CHECK(!unstartedProc.waitForStarted(10));
            CHECK(unstartedProc.write(nullptr, 8) == 0);
            CHECK(unstartedProc.write("abc", 0) == 0);
            CHECK(unstartedProc.write("abc", 3) == -1);

            const ProcessResult timedOutRes =
                Kite::Run("ping", Kite::Args{"-n", "6", "127.0.0.1"}, Kite::Timeout{Kite::Milliseconds(30)});
            CHECK(timedOutRes.timedOut);
            CHECK(!timedOutRes.canceled);
            CHECK(!timedOutRes.ok());
            CHECK(!static_cast<bool>(timedOutRes));
            CHECK(timedOutRes.exitCode == -1);
            CHECK(!timedOutRes.errorString.isEmpty());

            Kite::Args lvArgs{"/c", "echo %KITE_LV_ENV%"};
            Kite::WorkDir lvDir{Dir::tempPath()};
            Map<String, String> envMap;
            envMap.insert("KITE_LV_ENV", "ok42");
            Kite::Env lvEnv{envMap};
            Kite::StdIn lvIn{"+stdin"};
            CancelToken activeToken;

            const ProcessResult lbRes = Kite::Run(
                "cmd",
                lvArgs,
                lvDir,
                lvEnv,
                lvIn,
                Process::SeparateChannels,
                Kite::Timeout{Kite::Milliseconds(3000)},
                activeToken
            );
            CHECK(lbRes.ok());
            CHECK(static_cast<bool>(lbRes));
            CHECK(lbRes.outputText().trimmed() == "ok42");
            CHECK(lbRes.errorText().isEmpty());

            CancelToken canceledToken;
            canceledToken.cancel();
            const ProcessResult preCanceled = Kite::Run("cmd", Kite::Args{"/c", "exit", "0"}, canceledToken);
            CHECK(preCanceled.canceled);
            CHECK(!preCanceled.started);
            CHECK(preCanceled.exitCode == -1);

            const ProcessResult missingProg = Kite::Run("/nonexistent/kite_missing_binary_xyz");
            CHECK(!missingProg.started);
            CHECK(missingProg.exitCode == -2);
            CHECK(!missingProg.errorString.isEmpty());

            Process badInput;
            const String nulProg("cmd\0x", 5);
            CHECK(!badInput.start(nulProg));

            badInput.setWorkingDirectory(String("C:/tmp\0x", 8));
            CHECK(!badInput.start("cmd", {"/c", "exit", "0"}));
            badInput.setWorkingDirectory(String());

            CHECK(!badInput.start("cmd", StringList{String("a\0b", 3)}));

            Map<String, String> badEnvEmptyKey;
            badEnvEmptyKey.insert("", "val");
            badInput.setEnvironment(badEnvEmptyKey);
            CHECK(!badInput.start("cmd", {"/c", "exit", "0"}));

            Map<String, String> badEnvEqKey;
            badEnvEqKey.insert("A=B", "val");
            badInput.setEnvironment(badEnvEqKey);
            CHECK(!badInput.start("cmd", {"/c", "exit", "0"}));

            Map<String, String> badEnvNulVal;
            badEnvNulVal.insert("GOOD_KEY", String("v\0z", 3));
            badInput.setEnvironment(badEnvNulVal);
            CHECK(!badInput.start("cmd", {"/c", "exit", "0"}));
        }
#else
        {
            Process unstartedProc;
            CHECK(!unstartedProc.waitForStarted(10));
            CHECK(unstartedProc.write(nullptr, 8) == 0);
            CHECK(unstartedProc.write("abc", 0) == 0);
            CHECK(unstartedProc.write("abc", 3) == -1);

            const ProcessResult timedOutRes =
                Kite::Run("/bin/sleep", Kite::Args{"5"}, Kite::Timeout{Kite::Milliseconds(30)});
            CHECK(timedOutRes.timedOut);
            CHECK(!timedOutRes.canceled);
            CHECK(!timedOutRes.ok());
            CHECK(!static_cast<bool>(timedOutRes));
            CHECK(timedOutRes.exitCode == -1);
            CHECK(!timedOutRes.errorString.isEmpty());

            Kite::Args lvArgs{"-c", "printf '%s:%s' \"$KITE_LV_ENV\" \"$(pwd -P)\"; cat"};
            Kite::WorkDir lvDir{"/tmp"};
            Map<String, String> envMap;
            envMap.insert("KITE_LV_ENV", "ok42");
            Kite::Env lvEnv{envMap};
            Kite::StdIn lvIn{"+stdin"};
            CancelToken activeToken;

            const ProcessResult lbRes = Kite::Run(
                "/bin/sh",
                lvArgs,
                lvDir,
                lvEnv,
                lvIn,
                Process::SeparateChannels,
                Kite::Timeout{Kite::Milliseconds(3000)},
                activeToken
            );
            CHECK(lbRes.ok());
            CHECK(static_cast<bool>(lbRes));
            CHECK(lbRes.outputText().contains("ok42:"));
            CHECK(lbRes.outputText().endsWith("+stdin"));
            CHECK(lbRes.errorText().isEmpty());

            CancelToken canceledToken;
            canceledToken.cancel();
            const ProcessResult preCanceled = Kite::Run("/bin/true", canceledToken);
            CHECK(preCanceled.canceled);
            CHECK(!preCanceled.started);
            CHECK(preCanceled.exitCode == -1);

            const ProcessResult missingProg = Kite::Run("/nonexistent/kite_missing_binary_xyz");
            CHECK(!missingProg.started);
            CHECK(missingProg.exitCode == -2);
            CHECK(!missingProg.errorString.isEmpty());

            Process badInput;
            const String nulProg("/bin/echo\0x", 11);
            CHECK(!badInput.start(nulProg));

            badInput.setWorkingDirectory(String("/tmp\0x", 6));
            CHECK(!badInput.start("/bin/true"));
            badInput.setWorkingDirectory(String());

            CHECK(!badInput.start("/bin/echo", StringList{String("a\0b", 3)}));

            Map<String, String> badEnvEmptyKey;
            badEnvEmptyKey.insert("", "val");
            badInput.setEnvironment(badEnvEmptyKey);
            CHECK(!badInput.start("/bin/true"));

            Map<String, String> badEnvEqKey;
            badEnvEqKey.insert("A=B", "val");
            badInput.setEnvironment(badEnvEqKey);
            CHECK(!badInput.start("/bin/true"));

            Map<String, String> badEnvNulVal;
            badEnvNulVal.insert("GOOD_KEY", String("v\0z", 3));
            badInput.setEnvironment(badEnvNulVal);
            CHECK(!badInput.start("/bin/true"));
        }
#endif

        return 0;
    }

    int testPipeToAndNullDevice()
    {
        Process producer;
        Process consumer;
        producer.pipeTo(consumer);
        CHECK(producer.standardOutputProcess() == &consumer);
#ifdef _WIN32
        CHECK(consumer.start("findstr", {"pipe_to_ok"}));
        CHECK(producer.start("cmd", {"/c", "echo pipe_to_ok"}));
        CHECK(producer.waitForFinished(5000));
        CHECK(consumer.waitForFinished(5000));
        CHECK(consumer.readAllStandardOutput().trimmed() == ByteArray("pipe_to_ok"));
#else
        CHECK(consumer.start("/usr/bin/tr", {"a-z", "A-Z"}));
        CHECK(producer.start("/bin/sh", {"-c", "printf 'pipe_to_ok\\n'"}));
        CHECK(producer.waitForFinished(5000));
        CHECK(consumer.waitForFinished(5000));
        CHECK(consumer.readAllStandardOutput().trimmed() == ByteArray("PIPE_TO_OK"));
#endif

        const String devNull = Process::nullDevice();
#ifdef _WIN32
        CHECK(devNull == "NUL");
#else
        CHECK(devNull == "/dev/null");
#endif

        Process sinkProc;
        sinkProc.setStandardInputFile(devNull);
        sinkProc.setStandardOutputFile(devNull);
        sinkProc.setStandardErrorFile(devNull);
        CHECK(sinkProc.standardInputFile() == devNull);
        CHECK(sinkProc.standardOutputFile() == devNull);
        CHECK(sinkProc.standardErrorFile() == devNull);
#ifdef _WIN32
        CHECK(sinkProc.start("cmd", {"/c", "echo discarded 1>&2"}));
#else
        CHECK(sinkProc.start("/bin/sh", {"-c", "cat; printf 'discarded' >&2"}));
#endif
        CHECK(sinkProc.waitForFinished(5000));
        CHECK(sinkProc.exitCode() == 0);
        CHECK(sinkProc.readAllStandardOutput().isEmpty());
        CHECK(sinkProc.readAllStandardError().isEmpty());

        return 0;
    }

    int testFileRedirections()
    {
        const String baseTemp = Dir::tempPath() + "/kite_process_redir_test";
        Dir::removeRecursively(baseTemp);
        CHECK(Dir::makePath(baseTemp));

        const String inPath = baseTemp + "/input.txt";
        const String outPath = baseTemp + "/output.txt";
        const String errPath = baseTemp + "/error.txt";

        {
            File inFile(inPath);
            CHECK(inFile.open(File::WriteOnly));
            inFile.write("line_one\nline_two\n");
            inFile.close();
        }

        Process proc;
        CHECK(proc.standardInputFile().isEmpty());
        CHECK(proc.standardOutputFile().isEmpty());
        CHECK(proc.standardErrorFile().isEmpty());
        CHECK(!proc.isStandardOutputFileAppended());
        CHECK(!proc.isStandardErrorFileAppended());

        proc.setStandardInputFile(inPath);
        proc.setStandardOutputFile(outPath, false);
        proc.setStandardErrorFile(errPath, false);
        CHECK(proc.standardInputFile() == inPath);
        CHECK(proc.standardOutputFile() == outPath);
        CHECK(proc.standardErrorFile() == errPath);
        CHECK(!proc.isStandardOutputFileAppended());
        CHECK(!proc.isStandardErrorFileAppended());

#ifdef _WIN32
        CHECK(proc.start("cmd", {"/c", "more&echo err_1 1>&2"}));
        CHECK(proc.waitForFinished(5000));
        CHECK(proc.exitCode() == 0);
        CHECK(proc.readAllStandardOutput().isEmpty());
        CHECK(proc.readAllStandardError().isEmpty());

        proc.setStandardInputFile(String());
        proc.setStandardOutputFile(outPath, true);
        proc.setStandardErrorFile(errPath, true);
        CHECK(proc.isStandardOutputFileAppended());
        CHECK(proc.isStandardErrorFileAppended());
        CHECK(proc.start("cmd", {"/c", "echo APPENDED_OUT&echo err_2 1>&2"}));
        CHECK(proc.waitForFinished(5000));
        CHECK(proc.exitCode() == 0);

        {
            File outFile(outPath);
            CHECK(outFile.open(File::ReadOnly));
            const String outTxt = outFile.readAll();
            CHECK(outTxt.contains("line_one") && outTxt.contains("line_two") && outTxt.contains("APPENDED_OUT"));
        }
        {
            File errFile(errPath);
            CHECK(errFile.open(File::ReadOnly));
            const String errTxt = errFile.readAll();
            CHECK(errTxt.contains("err_1") && errTxt.contains("err_2"));
        }

        const String mergedPath = baseTemp + "/merged.txt";
        Process mergedProc;
        mergedProc.setProcessChannelMode(Process::MergedChannels);
        mergedProc.setStandardOutputFile(mergedPath, false);
        CHECK(mergedProc.start("cmd", {"/c", "echo out_m&echo err_m 1>&2"}));
        CHECK(mergedProc.waitForFinished(5000));
        CHECK(mergedProc.exitCode() == 0);
        {
            File mergedFile(mergedPath);
            CHECK(mergedFile.open(File::ReadOnly));
            const String mergedTxt = mergedFile.readAll();
            CHECK(mergedTxt.contains("out_m") && mergedTxt.contains("err_m"));
        }

        Process missingIn;
        missingIn.setStandardInputFile(baseTemp + "/does_not_exist.txt");
        CHECK(!missingIn.start("cmd", {"/c", "exit", "0"}));
        CHECK(missingIn.state() == Process::NotRunning);
        CHECK(!missingIn.errorString().isEmpty());

        Process nulRedir;
        nulRedir.setStandardOutputFile(String("C:/tmp/bad\0out", 14));
        CHECK(!nulRedir.start("cmd", {"/c", "exit", "0"}));
        CHECK(!nulRedir.errorString().isEmpty());
#else
        CHECK(proc.start("/bin/sh", {"-c", "tr 'a-z' 'A-Z'; printf 'err_1\\n' >&2"}));
        CHECK(proc.waitForFinished(5000));
        CHECK(proc.exitCode() == 0);
        CHECK(proc.readAllStandardOutput().isEmpty());
        CHECK(proc.readAllStandardError().isEmpty());

        proc.setStandardInputFile(String());
        proc.setStandardOutputFile(outPath, true);
        proc.setStandardErrorFile(errPath, true);
        CHECK(proc.isStandardOutputFileAppended());
        CHECK(proc.isStandardErrorFileAppended());
        CHECK(proc.start("/bin/sh", {"-c", "printf 'APPENDED_OUT\\n'; printf 'err_2\\n' >&2"}));
        CHECK(proc.waitForFinished(5000));
        CHECK(proc.exitCode() == 0);

        {
            File outFile(outPath);
            CHECK(outFile.open(File::ReadOnly));
            CHECK(outFile.readAll() == "LINE_ONE\nLINE_TWO\nAPPENDED_OUT\n");
        }
        {
            File errFile(errPath);
            CHECK(errFile.open(File::ReadOnly));
            CHECK(errFile.readAll() == "err_1\nerr_2\n");
        }

        const String mergedPath = baseTemp + "/merged.txt";
        Process mergedProc;
        mergedProc.setProcessChannelMode(Process::MergedChannels);
        mergedProc.setStandardOutputFile(mergedPath, false);
        CHECK(mergedProc.start("/bin/sh", {"-c", "printf 'out_m '; printf 'err_m' >&2"}));
        CHECK(mergedProc.waitForFinished(5000));
        CHECK(mergedProc.exitCode() == 0);
        {
            File mergedFile(mergedPath);
            CHECK(mergedFile.open(File::ReadOnly));
            CHECK(mergedFile.readAll() == "out_m err_m");
        }

        Process missingIn;
        missingIn.setStandardInputFile(baseTemp + "/does_not_exist.txt");
        CHECK(!missingIn.start("/bin/cat"));
        CHECK(missingIn.state() == Process::NotRunning);
        CHECK(!missingIn.errorString().isEmpty());

        Process nulRedir;
        nulRedir.setStandardOutputFile(String("/tmp/bad\0out", 12));
        CHECK(!nulRedir.start("/bin/true"));
        CHECK(!nulRedir.errorString().isEmpty());
#endif

        Dir::removeRecursively(baseTemp);
        return 0;
    }

    int testSplitCommand()
    {
        CHECK(Process::splitCommand("").isEmpty());
        CHECK(Process::splitCommand("   \t\n\r  ").isEmpty());

        const StringList simple = Process::splitCommand("  /usr/bin/env   -i   FOO=bar  ");
        CHECK(simple.size() == 3);
        CHECK(simple.at(0) == "/usr/bin/env");
        CHECK(simple.at(1) == "-i");
        CHECK(simple.at(2) == "FOO=bar");

        const StringList quoted = Process::splitCommand(R"(cmd "arg with spaces" 'single quoted' "" '')");
        CHECK(quoted.size() == 5);
        CHECK(quoted.at(0) == "cmd");
        CHECK(quoted.at(1) == "arg with spaces");
        CHECK(quoted.at(2) == "single quoted");
        CHECK(quoted.at(3) == "");
        CHECK(quoted.at(4) == "");

        const StringList escaped = Process::splitCommand(R"(a\ b "say \"hi\" \\" 'no\escape' pre"mid space"'post')");
        CHECK(escaped.size() == 4);
        CHECK(escaped.at(0) == "a b");
        CHECK(escaped.at(1) == "say \"hi\" \\");
        CHECK(escaped.at(2) == "no\\escape");
        CHECK(escaped.at(3) == "premid spacepost");

        const StringList trailingSlash = Process::splitCommand("arg\\");
        CHECK(trailingSlash.size() == 1);
        CHECK(trailingSlash.at(0) == "arg\\");

        return 0;
    }

    int testKillProcessTree()
    {
        Process idleProc;
        CHECK(!idleProc.killProcessTree());

#if !defined(_WIN32)
        const String baseTemp = Dir::tempPath() + "/kite_process_tree_test";
        Dir::removeRecursively(baseTemp);
        CHECK(Dir::makePath(baseTemp));
        const String childPidFile = baseTemp + "/child.pid";

        Process treeProc;
        CHECK(treeProc.start(
            "/bin/sh", {"-c", "sleep 30 & echo $! > \"" + childPidFile + "\"; wait"}
        ));

        pid_t childPid = 0;
        ElapsedTimer timer;
        timer.start();
        while (!timer.hasExpired(3000))
        {
            if (File::exists(childPidFile))
            {
                File f(childPidFile);
                if (f.open(File::ReadOnly))
                {
                    const String txt = f.readAll().trimmed();
                    if (!txt.isEmpty())
                    {
                        childPid = static_cast<pid_t>(txt.toInt());
                        if (childPid > 0)
                            break;
                    }
                }
            }
            Thread::msleep(10);
        }

        CHECK(childPid > 0);
        CHECK(::kill(childPid, 0) == 0);

        CHECK(treeProc.killProcessTree());
        CHECK(treeProc.waitForFinished(5000));
        CHECK(treeProc.state() == Process::NotRunning);

        bool childDead = false;
        ElapsedTimer deadTimer;
        deadTimer.start();
        while (!deadTimer.hasExpired(2000))
        {
            if (::kill(childPid, 0) != 0 && errno == ESRCH)
            {
                childDead = true;
                break;
            }
            Thread::msleep(10);
        }
        CHECK(childDead);

        Dir::removeRecursively(baseTemp);
#endif
        return 0;
    }
} // namespace

int main()
{
    int rc = 0;
    if ((rc = testGettersAndDefaults()) != 0)
        return rc;
    if ((rc = testBasicExecutionAndReuse()) != 0)
        return rc;
    if ((rc = testWorkingDirectory()) != 0)
        return rc;
    if ((rc = testEnvironment()) != 0)
        return rc;
    if ((rc = testStdinWritesAndCloseChannel()) != 0)
        return rc;
    if ((rc = testStdoutStderrAndMergedChannels()) != 0)
        return rc;
    if ((rc = testTerminateAndKill()) != 0)
        return rc;
    if ((rc = testTimeoutsAndRunningGuard()) != 0)
        return rc;
    if ((rc = testErrorHandlingAndValidation()) != 0)
        return rc;
    if ((rc = testOutputBufferLimitAndStreamingCallbacks()) != 0)
        return rc;
    if ((rc = testProcessPiping()) != 0)
        return rc;
    if ((rc = testStartDetached()) != 0)
        return rc;
    if ((rc = testDirectCancelToken()) != 0)
        return rc;
    if ((rc = testDeclarativeRun()) != 0)
        return rc;
    if ((rc = testDestructorEdgeCasesAndRunOptions()) != 0)
        return rc;
    if ((rc = testPipeToAndNullDevice()) != 0)
        return rc;
    if ((rc = testFileRedirections()) != 0)
        return rc;
    if ((rc = testSplitCommand()) != 0)
        return rc;
    if ((rc = testKillProcessTree()) != 0)
        return rc;

    return 0;
}
