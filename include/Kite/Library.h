// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "Containers.h"
#include "Result.h"
#include "String.h"
#include "Thread.h"

#include <initializer_list>
#include <memory>
#include <type_traits>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#ifdef max
#undef max
#endif
#ifdef min
#undef min
#endif
#else
#include <dlfcn.h>
#endif

namespace Kite
{
    class Library
    {
    public:
        using FunctionPointer = void (*)();

        Library() = default;

        explicit Library(String fileName, int version = -1)
        {
            setFileNameAndVersion(std::move(fileName), version);
        }

        Library(String fileName, String version)
        {
            setFileNameAndVersion(std::move(fileName), std::move(version));
        }

        Library(const Library&) = delete;
        Library& operator=(const Library&) = delete;

        Library(Library&& other) noexcept
            : m_fileName(std::move(other.m_fileName)), m_version(std::move(other.m_version)),
              m_loadedPath(std::move(other.m_loadedPath)), m_errorString(std::move(other.m_errorString)),
              m_handle(std::exchange(other.m_handle, nullptr))
        {
        }

        Library& operator=(Library&& other) noexcept
        {
            if (this != &other)
            {
                unload();
                m_fileName = std::move(other.m_fileName);
                m_version = std::move(other.m_version);
                m_loadedPath = std::move(other.m_loadedPath);
                m_errorString = std::move(other.m_errorString);
                m_handle = std::exchange(other.m_handle, nullptr);
            }
            return *this;
        }

        ~Library()
        {
            unload();
        }

        void setFileName(String fileName)
        {
            if (isLoaded())
                unload();
            m_fileName = std::move(fileName);
            m_version.clear();
            m_loadedPath.clear();
            m_errorString.clear();
        }

        String fileName() const
        {
            return m_loadedPath.isEmpty() ? m_fileName : m_loadedPath;
        }

        void setFileNameAndVersion(String fileName, int version)
        {
            setFileName(std::move(fileName));
            if (version >= 0)
                m_version = String::number(version);
        }

        void setFileNameAndVersion(String fileName, StringView version)
        {
            setFileName(std::move(fileName));
            m_version = version.trimmed().toString();
        }

        bool load()
        {
            if (isLoaded())
                return true;

            m_errorString.clear();
            if (m_fileName.trimmed().isEmpty())
            {
                m_errorString = "Library file name is empty";
                return false;
            }
            if (m_fileName.contains('\0') || m_version.contains('\0'))
            {
                m_errorString = "Library name or version contains invalid NUL byte";
                return false;
            }

            const StringList candidates = buildCandidatePaths(m_fileName, m_version);
            String lastError;

            for (const auto& candidate : candidates)
            {
                void* handle = nativeLoad(candidate, lastError);
                if (handle)
                {
                    m_handle = handle;
                    m_loadedPath = candidate;
                    m_errorString.clear();
                    return true;
                }
            }

            m_errorString = lastError.isEmpty() ? ("Failed to load library: " + m_fileName) : lastError;
            return false;
        }

        bool isLoaded() const noexcept
        {
            return m_handle != nullptr;
        }

        bool unload()
        {
            if (!m_handle)
                return false;

            String err;
            const bool ok = nativeUnload(m_handle, err);
            m_handle = nullptr;
            m_loadedPath.clear();
            if (!ok)
                m_errorString = err;
            return ok;
        }

        FunctionPointer resolve(const char* symbol)
        {
            if (!symbol || *symbol == '\0')
            {
                m_errorString = "Symbol name is empty";
                return nullptr;
            }

            if (!isLoaded() && !load())
                return nullptr;

            String err;
            FunctionPointer fn = nativeResolve(m_handle, symbol, err);
            if (!fn)
                m_errorString = err.isEmpty() ? ("Symbol not found: " + String(symbol)) : err;
            else
                m_errorString.clear();
            return fn;
        }

        FunctionPointer resolve(const String& symbol)
        {
            if (symbol.contains('\0'))
            {
                m_errorString = "Symbol name contains invalid NUL byte";
                return nullptr;
            }
            return resolve(symbol.c_str());
        }

        template <typename Func>
        using ResolvedFuncPtr = std::conditional_t<std::is_function_v<Func>, Func*, Func>;

        template <typename Func> ResolvedFuncPtr<Func> resolve(const char* symbol)
        {
            return reinterpret_cast<ResolvedFuncPtr<Func>>(resolve(symbol));
        }

        template <typename Func> ResolvedFuncPtr<Func> resolve(const String& symbol)
        {
            return reinterpret_cast<ResolvedFuncPtr<Func>>(resolve(symbol));
        }

        template <typename FuncPtr>
        requires std::is_pointer_v<FuncPtr> && std::is_function_v<std::remove_pointer_t<FuncPtr>>
        bool bind(FuncPtr& outFunc, const char* symbol)
        {
            outFunc = reinterpret_cast<FuncPtr>(resolve(symbol));
            return outFunc != nullptr;
        }

        template <typename FuncPtr>
        requires std::is_pointer_v<FuncPtr> && std::is_function_v<std::remove_pointer_t<FuncPtr>>
        bool bind(FuncPtr& outFunc, StringView symbol)
        {
            outFunc = reinterpret_cast<FuncPtr>(resolve(symbol));
            return outFunc != nullptr;
        }

        bool hasSymbol(const char* symbol)
        {
            return resolve(symbol) != nullptr;
        }

        bool hasSymbol(StringView symbol)
        {
            return resolve(symbol) != nullptr;
        }

        template <typename Func>
        ResolvedFuncPtr<Func> resolveFirst(std::initializer_list<const char*> symbols)
        {
            for (const char* sym : symbols)
            {
                if (auto fn = resolve<Func>(sym))
                    return fn;
            }
            return nullptr;
        }

        static FunctionPointer resolve(StringView fileName, const char* symbol)
        {
            return resolveStaticImpl(fileName, StringView(), symbol);
        }

        static FunctionPointer resolve(StringView fileName, int version, const char* symbol)
        {
            return resolveStaticImpl(fileName, version >= 0 ? String::number(version) : String(), symbol);
        }

        static FunctionPointer resolve(StringView fileName, StringView version, const char* symbol)
        {
            return resolveStaticImpl(fileName, version, symbol);
        }

        template <typename Func> static ResolvedFuncPtr<Func> resolve(StringView fileName, const char* symbol)
        {
            return reinterpret_cast<ResolvedFuncPtr<Func>>(resolve(fileName, symbol));
        }

        template <typename Func> static ResolvedFuncPtr<Func> resolve(StringView fileName, int version, const char* symbol)
        {
            return reinterpret_cast<ResolvedFuncPtr<Func>>(resolve(fileName, version, symbol));
        }

        template <typename Func> static ResolvedFuncPtr<Func> resolve(StringView fileName, StringView version, const char* symbol)
        {
            return reinterpret_cast<ResolvedFuncPtr<Func>>(resolve(fileName, version, symbol));
        }

        template <typename Func, typename... Args>
        static auto tryCall(StringView fileName, const char* symbol, Args&&... args)
        {
            using FnPtr = ResolvedFuncPtr<Func>;
            using Ret = std::invoke_result_t<FnPtr, Args...>;
            Library lib(fileName.toString());
            FnPtr fn = lib.resolve<Func>(symbol);
            if constexpr (std::is_void_v<Ret>)
            {
                if (!fn)
                    return Result<void>::err(Error{1, lib.errorString(), String("Library")});
                fn(std::forward<Args>(args)...);
                return Result<void>::ok();
            }
            else
            {
                if (!fn)
                    return Result<Ret>::err(Error{1, lib.errorString(), String("Library")});
                return Result<Ret>::ok(fn(std::forward<Args>(args)...));
            }
        }

        static bool isLibrary(StringView fileName)
        {
            const String trimmed = fileName.trimmed().toString();
            if (trimmed.isEmpty())
                return false;

            const auto slashPos = trimmed.lastIndexOf("/");
            const auto bslashPos = trimmed.lastIndexOf("\\");
            std::size_t nameStart = 0;
            if (slashPos != String::npos)
                nameStart = std::max(nameStart, slashPos + 1);
            if (bslashPos != String::npos)
                nameStart = std::max(nameStart, bslashPos + 1);

            const String base = trimmed.mid(nameStart);
            if (base.isEmpty())
                return false;

#ifdef _WIN32
            return base.toLower().endsWith(".dll");
#elif defined(__APPLE__)
            const String lower = base.toLower();
            return lower.endsWith(".dylib") || lower.endsWith(".bundle") || lower.endsWith(".so");
#else
            if (base.endsWith(".so"))
                return true;
            const auto soPos = base.indexOf(".so.");
            return soPos != String::npos && soPos + 4 < base.size();
#endif
        }

        String errorString() const
        {
            return m_errorString;
        }

    private:
        static FunctionPointer resolveStaticImpl(StringView fileName, StringView version, const char* symbol)
        {
            static Mutex registryMutex;
            static List<std::unique_ptr<Library>> persistentLibs;

            MutexLocker lock(registryMutex);
            for (const auto& existing : persistentLibs)
            {
                if (existing->m_fileName == fileName && existing->m_version == version)
                    return existing->resolve(symbol);
            }

            auto lib = std::make_unique<Library>();
            lib->setFileNameAndVersion(String(fileName), version);
            if (!lib->load())
                return nullptr;

            FunctionPointer fn = lib->resolve(symbol);
            persistentLibs.append(std::move(lib));
            return fn;
        }

        static StringList buildCandidatePaths(StringView rawName, StringView version)
        {
            (void)version;
            StringList list;
            const String name(rawName.trimmed());
            if (name.isEmpty())
                return list;

            auto addUnique = [&](const String& candidate)
            {
                if (!candidate.isEmpty() && !list.contains(candidate))
                    list.append(candidate);
            };

            const auto slashPos = name.lastIndexOf("/");
            const auto bslashPos = name.lastIndexOf("\\");
            std::size_t dirEnd = String::npos;
            if (slashPos != String::npos)
                dirEnd = slashPos;
            if (bslashPos != String::npos && (dirEnd == String::npos || bslashPos > dirEnd))
                dirEnd = bslashPos;

            const String dirPrefix = (dirEnd == String::npos) ? String() : name.left(dirEnd + 1);
            const String baseName = (dirEnd == String::npos) ? name : name.mid(dirEnd + 1);

#ifdef _WIN32
            addUnique(name);
            if (!baseName.toLower().endsWith(".dll"))
                addUnique(dirPrefix + baseName + ".dll");
#elif defined(__APPLE__)
            addUnique(name);
            if (!isLibrary(baseName))
            {
                const String stem = baseName.startsWith("lib") ? baseName : ("lib" + baseName);
                if (!version.isEmpty())
                    addUnique(dirPrefix + stem + "." + version + ".dylib");
                addUnique(dirPrefix + stem + ".dylib");
                addUnique(dirPrefix + stem + ".so");
            }
#else
            if (!version.isEmpty() && baseName.endsWith(".so"))
                addUnique(name + "." + version);

            addUnique(name);

            if (!isLibrary(baseName))
            {
                const String stem = baseName.startsWith("lib") ? baseName : ("lib" + baseName);
                if (!version.isEmpty())
                    addUnique(dirPrefix + stem + ".so." + version);
                addUnique(dirPrefix + stem + ".so");
                if (!version.isEmpty())
                    addUnique(dirPrefix + baseName + ".so." + version);
                addUnique(dirPrefix + baseName + ".so");
            }
#endif
            return list;
        }

        static void* nativeLoad(StringView path, String& outError)
        {
            const String pathStr(path);
#ifdef _WIN32
            const std::wstring wpath = utf8ToWide(pathStr);
            const bool hasDirSep = (wpath.find(L'/') != std::wstring::npos || wpath.find(L'\\') != std::wstring::npos);
            const DWORD flags = hasDirSep ? LOAD_WITH_ALTERED_SEARCH_PATH : LOAD_LIBRARY_SEARCH_DEFAULT_DIRS;
            HMODULE mod = ::LoadLibraryExW(wpath.c_str(), nullptr, flags);
            if (!mod && !hasDirSep)
                mod = ::LoadLibraryW(wpath.c_str());
            if (!mod)
            {
                outError = formatWin32Error(::GetLastError());
                return nullptr;
            }
            return static_cast<void*>(mod);
#else
            ::dlerror();
            void* handle = ::dlopen(pathStr.c_str(), RTLD_LAZY | RTLD_LOCAL);
            if (!handle)
            {
                const char* err = ::dlerror();
                outError = err ? String(err) : ("dlopen failed for " + pathStr);
                return nullptr;
            }
            return handle;
#endif
        }

        static bool nativeUnload(void* handle, String& outError)
        {
#ifdef _WIN32
            if (!::FreeLibrary(static_cast<HMODULE>(handle)))
            {
                outError = formatWin32Error(::GetLastError());
                return false;
            }
            return true;
#else
            ::dlerror();
            if (::dlclose(handle) != 0)
            {
                const char* err = ::dlerror();
                outError = err ? String(err) : String("dlclose failed");
                return false;
            }
            return true;
#endif
        }

        static FunctionPointer nativeResolve(void* handle, const char* symbol, String& outError)
        {
#ifdef _WIN32
            FARPROC proc = ::GetProcAddress(static_cast<HMODULE>(handle), symbol);
            if (!proc)
            {
                outError = formatWin32Error(::GetLastError());
                return nullptr;
            }
            return reinterpret_cast<FunctionPointer>(proc);
#else
            ::dlerror();
            void* sym = ::dlsym(handle, symbol);
            const char* err = ::dlerror();
            if (err != nullptr)
            {
                outError = String(err);
                return nullptr;
            }
            return reinterpret_cast<FunctionPointer>(sym);
#endif
        }

#ifdef _WIN32
        static std::wstring utf8ToWide(StringView s)
        {
            if (s.isEmpty())
                return {};
            const int needed = ::MultiByteToWideChar(
                CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0
            );
            if (needed <= 0)
                return {};
            std::wstring out(static_cast<std::size_t>(needed), L'\0');
            ::MultiByteToWideChar(
                CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), needed
            );
            return out;
        }

        static String wideToUtf8(const wchar_t* wstr, int len)
        {
            if (!wstr || len <= 0)
                return {};
            const int needed = ::WideCharToMultiByte(
                CP_UTF8, 0, wstr, len, nullptr, 0, nullptr, nullptr
            );
            if (needed <= 0)
                return {};
            String out(static_cast<sizetype>(needed), '\0');
            ::WideCharToMultiByte(
                CP_UTF8, 0, wstr, len, out.data(), needed, nullptr, nullptr
            );
            return out;
        }

        static String formatWin32Error(DWORD code)
        {
            if (code == 0)
                return {};
            LPWSTR buf = nullptr;
            const DWORD len = ::FormatMessageW(
                FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                nullptr,
                code,
                MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
                reinterpret_cast<LPWSTR>(&buf),
                0,
                nullptr
            );
            String msg;
            if (len > 0 && buf)
            {
                msg = wideToUtf8(buf, static_cast<int>(len)).trimmed();
                ::LocalFree(buf);
            }
            return msg.isEmpty() ? ("Win32 error " + String::number(static_cast<int>(code))) : msg;
        }
#endif

        String m_fileName;
        String m_version;
        String m_loadedPath;
        String m_errorString;
        void* m_handle = nullptr;
    };
} // namespace Kite
