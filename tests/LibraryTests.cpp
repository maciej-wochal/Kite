#include <Kite/Core.h>

#include "TestAssert.h"
#include <utility>

#ifndef KITE_TEST_PLUGIN_PATH
#error "KITE_TEST_PLUGIN_PATH must be defined by CMake"
#endif

namespace
{
    void testIsLibraryAndInitialState()
    {
        Library def;
        assert(!def.isLoaded());
        assert(def.fileName().isEmpty());
        assert(def.errorString().isEmpty());
        assert(!def.unload());

        assert(!Library::isLibrary(""));
        assert(!Library::isLibrary("   \t  "));
        assert(!Library::isLibrary("/usr/lib/"));
        assert(!Library::isLibrary("C:\\plugins\\"));

#ifdef _WIN32
        assert(Library::isLibrary("myplugin.dll"));
        assert(Library::isLibrary("C:\\plugins\\MYPLUGIN.DLL"));
        assert(!Library::isLibrary("readme.txt"));
#elif defined(__APPLE__)
        assert(Library::isLibrary("libmyplugin.dylib"));
        assert(Library::isLibrary("/usr/local/lib/plugin.bundle"));
        assert(!Library::isLibrary("readme.txt"));
#else
        assert(Library::isLibrary("libmyplugin.so"));
        assert(Library::isLibrary("/usr/lib/libcrypto.so.3"));
        assert(!Library::isLibrary("libmyplugin.so."));
        assert(!Library::isLibrary("readme.txt"));
#endif
    }

    void testLoadResolveUnloadAndSetFileName()
    {
        Library plugin;
        plugin.setFileName(KITE_TEST_PLUGIN_PATH);
        assert(!plugin.isLoaded());
        assert(plugin.fileName() == KITE_TEST_PLUGIN_PATH);

        // Lazy loading during resolve(String)
        using AddFn = int (*)(int, int);
        using GreetFn = const char* (*)();

        const String addSym("kite_plugin_add");
        auto addFn = plugin.resolve<AddFn>(addSym);
        assert(addFn != nullptr);
        assert(plugin.isLoaded());
        assert(addFn(19, 23) == 42);
        assert(plugin.errorString().isEmpty());
        assert(!plugin.fileName().isEmpty());

        // Calling load() again on an already loaded library returns true
        assert(plugin.load());

        // Base resolve(const char*) overload returning FunctionPointer
        Library::FunctionPointer rawGreet = plugin.resolve("kite_plugin_greeting");
        assert(rawGreet != nullptr);
        auto greetFn = reinterpret_cast<GreetFn>(rawGreet);
        assert(String(greetFn()) == "Hello from KiteTestPlugin!");

        // Non-existent symbol and empty/NUL symbol
        assert(plugin.resolve("non_existent_symbol_xyz") == nullptr);
        assert(!plugin.errorString().isEmpty());

        assert(plugin.resolve(static_cast<const char*>(nullptr)) == nullptr);
        assert(plugin.errorString().contains("empty"));

        assert(plugin.resolve("") == nullptr);
        assert(plugin.errorString().contains("empty"));

        String nulSym("kite_plugin_add");
        nulSym.append('\0');
        nulSym.append("bad");
        assert(plugin.resolve(nulSym) == nullptr);
        assert(plugin.errorString().contains("NUL"));

        // Changing fileName on a loaded library automatically unloads it
        plugin.setFileName("another_unloaded_lib");
        assert(!plugin.isLoaded());
        assert(plugin.fileName() == "another_unloaded_lib");
        assert(plugin.errorString().isEmpty());

        // Versioned constructors and setFileNameAndVersion
        Library verInt("nonexistent_ver_lib", 3);
        assert(!verInt.load());
        assert(!verInt.errorString().isEmpty());

        Library verStr("nonexistent_ver_lib.so", String("1.2"));
        assert(!verStr.load());
        assert(!verStr.errorString().isEmpty());

        verStr.setFileNameAndVersion(KITE_TEST_PLUGIN_PATH, -1);
        assert(verStr.load());
        assert(verStr.isLoaded());
        assert(verStr.unload());
        assert(!verStr.isLoaded());
        assert(!verStr.unload());
    }

    void testMoveSemantics()
    {
        Library src(KITE_TEST_PLUGIN_PATH);
        assert(src.load());
        assert(src.isLoaded());

        // Move constructor
        Library movedCtor(std::move(src));
        assert(!src.isLoaded());
        assert(movedCtor.isLoaded());

        using AddFn = int (*)(int, int);
        auto addFn = movedCtor.resolve<AddFn>("kite_plugin_add");
        assert(addFn != nullptr);
        assert(addFn(10, 5) == 15);

        // Move assignment operator (including self-move and overwriting an already loaded instance)
        Library dst(KITE_TEST_PLUGIN_PATH);
        assert(dst.load());
        assert(dst.isLoaded());

        dst = std::move(movedCtor);
        assert(!movedCtor.isLoaded());
        assert(dst.isLoaded());

        auto addFn2 = dst.resolve<AddFn>("kite_plugin_add");
        assert(addFn2 != nullptr);
        assert(addFn2(7, 8) == 15);

        Library& selfRef = dst;
        dst = std::move(selfRef);
        assert(dst.isLoaded());
        assert(dst.unload());
    }

    void testStaticResolveAndErrors()
    {
        using AddFn = int (*)(int, int);
        // First call loads into static resolve cache, second call hits the cache
        auto fn1 = Library::resolve<AddFn>(KITE_TEST_PLUGIN_PATH, "kite_plugin_add");
        assert(fn1 != nullptr);
        assert(fn1(20, 22) == 42);

        auto fn2 = Library::resolve<AddFn>(KITE_TEST_PLUGIN_PATH, "kite_plugin_add");
        assert(fn2 == fn1);

        // Static overloads with int version and StringView
        assert(Library::resolve<AddFn>("definitely_missing_static_lib", 1, "sym") == nullptr);
        assert(Library::resolve<AddFn>("definitely_missing_static_lib", -1, "sym") == nullptr);
        assert(Library::resolve<AddFn>("definitely_missing_static_lib", StringView("2.0"), "sym") == nullptr);

#ifdef _WIN32
        using CosFn = double (*)(double);
        auto cosFn = Library::resolve<CosFn>("ucrtbase", "cos");
#else
        using CosFn = double (*)(double);
        auto cosFn = Library::resolve<CosFn>("m", "cos");
#endif
        if (cosFn != nullptr)
        {
            const double diff = cosFn(0.0) - 1.0;
            assert(diff > -1e-9 && diff < 1e-9);
        }

        // Loading errors: empty path, whitespace-only path, non-existent file, NUL byte
        Library emptyLib;
        assert(!emptyLib.load());
        assert(emptyLib.errorString().contains("empty"));
        assert(emptyLib.resolve("sym") == nullptr);

        Library spacesLib("   \t ");
        assert(!spacesLib.load());
        assert(spacesLib.errorString().contains("empty"));

        Library missing("definitely_nonexistent_kite_library_12345");
        assert(!missing.load());
        assert(!missing.isLoaded());
        assert(!missing.errorString().isEmpty());

        String nulPath("m");
        nulPath.append('\0');
        nulPath.append("evil");
        Library nulLib(nulPath);
        assert(!nulLib.load());
        assert(nulLib.errorString().contains("NUL"));

        Library nulVer;
        String badVer("1");
        badVer.append('\0');
        nulVer.setFileNameAndVersion("m", badVer);
        assert(!nulVer.load());
        assert(nulVer.errorString().contains("NUL"));
    }

    void testErgonomicFunctionSignaturesAndHelpers()
    {
        Library plugin(KITE_TEST_PLUGIN_PATH);

        // Natural function signature without pointer syntax int(*)(int, int)
        auto addFn = plugin.resolve<int(int, int)>("kite_plugin_add");
        assert(addFn != nullptr);
        assert(addFn(15, 27) == 42);

        auto greetFn = plugin.resolve<const char*()>(String("kite_plugin_greeting"));
        assert(greetFn != nullptr);
        assert(String(greetFn()) == "Hello from KiteTestPlugin!");

        // bind() without repeating the type inside template brackets
        int (*boundAdd)(int, int) = nullptr;
        assert(plugin.bind(boundAdd, "kite_plugin_add"));
        assert(boundAdd != nullptr && boundAdd(2, 3) == 5);
        assert(!plugin.bind(boundAdd, "missing_symbol_abc"));
        assert(boundAdd == nullptr);

        // hasSymbol() i resolveFirst()
        assert(plugin.hasSymbol("kite_plugin_add"));
        assert(!plugin.hasSymbol("missing_symbol_abc"));

        auto fallbackAdd = plugin.resolveFirst<int(int, int)>({"kite_plugin_add_v2", "kite_plugin_add"});
        assert(fallbackAdd != nullptr && fallbackAdd(10, 11) == 21);
        assert(plugin.resolveFirst<int(int, int)>({"missing_1", "missing_2"}) == nullptr);

        // Statyczne resolve<Sig> oraz tryCall<Sig>
        auto staticAdd = Library::resolve<int(int, int)>(KITE_TEST_PLUGIN_PATH, "kite_plugin_add");
        assert(staticAdd != nullptr && staticAdd(8, 9) == 17);

        auto callOk = Library::tryCall<int(int, int)>(KITE_TEST_PLUGIN_PATH, "kite_plugin_add", 20, 22);
        assert(callOk.hasValue() && *callOk == 42);

        auto callMissingSym = Library::tryCall<int(int, int)>(KITE_TEST_PLUGIN_PATH, "missing_sym", 1, 2);
        assert(!callMissingSym.hasValue() && !callMissingSym.error().message.isEmpty());

        auto callMissingLib = Library::tryCall<int(int, int)>("missing_lib_xyz", "kite_plugin_add", 1, 2);
        assert(!callMissingLib.hasValue() && !callMissingLib.error().message.isEmpty());
    }
} // namespace

int main()
{
    testIsLibraryAndInitialState();
    testLoadResolveUnloadAndSetFileName();
    testMoveSemantics();
    testStaticResolveAndErrors();
    testErgonomicFunctionSignaturesAndHelpers();
    return 0;
}
