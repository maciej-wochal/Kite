#ifdef _WIN32
#define KITE_PLUGIN_EXPORT extern "C" __declspec(dllexport)
#else
#define KITE_PLUGIN_EXPORT extern "C" __attribute__((visibility("default")))
#endif

KITE_PLUGIN_EXPORT int kite_plugin_add(int a, int b)
{
    return a + b;
}

KITE_PLUGIN_EXPORT const char* kite_plugin_greeting()
{
    return "Hello from KiteTestPlugin!";
}
