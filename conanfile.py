from conan import ConanFile
from conan.tools.cmake import CMake, CMakeDeps, CMakeToolchain, cmake_layout
from conan.tools.files import copy
import os


class KiteCppConan(ConanFile):
    name = "kite-cpp"
    version = "0.1.0"
    package_type = "header-library"
    license = "Apache-2.0"
    homepage = "https://github.com/maciej-wochal/Kite"
    url = "https://github.com/maciej-wochal/Kite"
    description = (
        "Lightweight C++20 header-only utility library with Qt-inspired ergonomics "
        "and zero required dependencies."
    )
    topics = ("cpp20", "header-only", "utility", "networking", "json", "sql", "qt-inspired")

    settings = "os", "compiler", "build_type", "arch"
    options = {
        "enable_ssl": [True, False],
        "enable_zlib": [True, False],
        "enable_libarchive": [True, False],
        "enable_sqlite": [True, False],
    }
    default_options = {
        "enable_ssl": False,
        "enable_zlib": False,
        "enable_libarchive": False,
        "enable_sqlite": False,
    }

    exports_sources = (
        "CMakeLists.txt",
        "LICENSE",
        "NOTICE",
        "README.md",
        "cmake/*",
        "include/*",
        "tools/*",
    )
    no_copy_source = True

    def layout(self):
        cmake_layout(self)

    def requirements(self):
        if self.options.enable_ssl:
            self.requires("openssl/[>=3.0 <4]")
        if self.options.enable_zlib:
            self.requires("zlib/[>=1.2.13 <2]")
        if self.options.enable_libarchive:
            self.requires("libarchive/[>=3.6 <4]")
        if self.options.enable_sqlite:
            self.requires("sqlite3/[>=3.40 <4]")

    def package_id(self):
        self.info.clear()

    def generate(self):
        deps = CMakeDeps(self)
        deps.generate()

        tc = CMakeToolchain(self)
        tc.variables["KITE_BUILD_TESTS"] = False
        tc.variables["KITE_BUILD_EXAMPLES"] = False
        tc.variables["KITE_BUILD_QT_PARITY_TESTS"] = False
        tc.variables["KITE_ENABLE_SSL"] = bool(self.options.enable_ssl)
        tc.variables["KITE_ENABLE_ZLIB"] = bool(self.options.enable_zlib)
        tc.variables["KITE_ENABLE_LIBARCHIVE"] = bool(self.options.enable_libarchive)
        tc.variables["KITE_ENABLE_SQLITE"] = bool(self.options.enable_sqlite)
        tc.variables["KITE_ENABLE_MYSQL"] = False
        tc.variables["KITE_ENABLE_POSTGRES"] = False
        tc.generate()

    def build(self):
        cmake = CMake(self)
        cmake.configure()
        cmake.build()

    def package(self):
        copy(self, "LICENSE", src=self.source_folder, dst=os.path.join(self.package_folder, "licenses"))
        copy(self, "NOTICE", src=self.source_folder, dst=os.path.join(self.package_folder, "licenses"))
        cmake = CMake(self)
        cmake.install()

    def package_info(self):
        self.cpp_info.set_property("cmake_file_name", "Kite")
        self.cpp_info.set_property("cmake_target_name", "Kite::Kite")

        self.cpp_info.bindirs = []
        self.cpp_info.libdirs = []

        self.cpp_info.components["Core"].set_property("cmake_target_name", "Kite::Core")
        self.cpp_info.components["Core"].bindirs = []
        self.cpp_info.components["Core"].libdirs = []

        if self.settings.os in ["Linux", "FreeBSD"]:
            self.cpp_info.components["Core"].system_libs.extend(["pthread", "dl", "rt"])
        elif self.settings.os == "Windows":
            self.cpp_info.components["Core"].system_libs.extend(["advapi32", "shell32", "ole32"])

        if self.options.enable_zlib:
            self.cpp_info.components["Core"].defines.append("KITE_ENABLE_ZLIB")
            self.cpp_info.components["Core"].requires.append("zlib::zlib")
        if self.options.enable_libarchive:
            self.cpp_info.components["Core"].defines.append("KITE_ENABLE_LIBARCHIVE")
            self.cpp_info.components["Core"].requires.append("libarchive::libarchive")
        if self.options.enable_sqlite:
            self.cpp_info.components["Core"].defines.append("KITE_ENABLE_SQLITE")
            self.cpp_info.components["Core"].requires.append("sqlite3::sqlite3")

        self.cpp_info.components["Network"].set_property("cmake_target_name", "Kite::Network")
        self.cpp_info.components["Network"].bindirs = []
        self.cpp_info.components["Network"].libdirs = []
        self.cpp_info.components["Network"].requires = ["Core"]
        if self.settings.os == "Windows":
            self.cpp_info.components["Network"].system_libs.append("ws2_32")
        if self.options.enable_ssl:
            self.cpp_info.components["Network"].defines.append("KITE_ENABLE_SSL")
            self.cpp_info.components["Network"].requires.append("openssl::openssl")
            if self.settings.os == "Windows":
                self.cpp_info.components["Network"].system_libs.append("crypt32")

        self.cpp_info.components["SerialPort"].set_property("cmake_target_name", "Kite::SerialPort")
        self.cpp_info.components["SerialPort"].bindirs = []
        self.cpp_info.components["SerialPort"].libdirs = []
        self.cpp_info.components["SerialPort"].requires = ["Core"]

        self.cpp_info.components["Kite"].set_property("cmake_target_name", "Kite::Kite")
        self.cpp_info.components["Kite"].bindirs = []
        self.cpp_info.components["Kite"].libdirs = []
        self.cpp_info.components["Kite"].requires = ["Core", "Network", "SerialPort"]
