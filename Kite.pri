!contains(CONFIG, c\+\+[2-9][0-9a-z]):!contains(CONFIG, kite_no_cxx_std) {
    CONFIG += c++20
}

!contains(CONFIG, kite_no_cxx_std):!contains(QMAKE_CXXFLAGS, ".*(-std=(c|gnu)\+\+2|/std:c\+\+2).*") {
    win32-msvc*: QMAKE_CXXFLAGS += /std:c++20
    else: QMAKE_CXXFLAGS += -std=c++20
}

INCLUDEPATH += $$PWD/include
DEPENDPATH  += $$PWD/include

HEADERS += $$files($$PWD/include/Kite/*.h, true) \
           $$files($$PWD/include/Kite/*.ipp, true)

kite_compiled {
    DEFINES += KITE_COMPILED_LIB
    SOURCES += $$PWD/src/Compression.cpp \
               $$PWD/src/Archive.cpp \
               $$PWD/src/Sql.cpp \
               $$PWD/src/SslSocket.cpp \
               $$PWD/src/Crypto.cpp
}

unix:!macx {
    LIBS += -lpthread -ldl -lrt
}

win32 {
    LIBS += -lws2_32 -lcrypt32
}

kite_ssl {
    DEFINES += KITE_ENABLE_SSL
    LIBS += -lssl -lcrypto
}

kite_zlib {
    DEFINES += KITE_ENABLE_ZLIB
    LIBS += -lz
}

kite_libarchive {
    DEFINES += KITE_ENABLE_LIBARCHIVE
    LIBS += -larchive
}

kite_static_sql {
    DEFINES += KITE_STATIC_SQL_DRIVERS
}

kite_sqlite {
    DEFINES += KITE_ENABLE_SQLITE
    kite_static_sql: LIBS += -lsqlite3
}

kite_mysql {
    DEFINES += KITE_ENABLE_MYSQL
    kite_static_sql: LIBS += -lmysqlclient
}

kite_mariadb {
    DEFINES += KITE_ENABLE_MYSQL
    kite_static_sql: LIBS += -lmariadb
}

kite_postgres {
    DEFINES += KITE_ENABLE_POSTGRES
    kite_static_sql: LIBS += -lpq
}

kite_opencv {
    unix:packagesExist(opencv4) {
        CONFIG += link_pkgconfig
        PKGCONFIG += opencv4
    } else {
        LIBS += -lopencv_core
    }
}
