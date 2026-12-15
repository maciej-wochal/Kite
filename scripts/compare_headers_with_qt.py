# PY_QUERY
import os, re, glob

qt_roots = []
for base in ["/usr/include/x86_64-linux-gnu/qt6", "/usr/include/qt6", "/usr/include/x86_64-linux-gnu/qt5", "/usr/include/qt5"]:
    if os.path.isdir(base):
        qt_roots.append(base)
        break

print("Detected Qt headers:", qt_roots)

PAIRS = [
    ("QString", "qstring.h", "String", "String.h"),
    ("QStringView", "qstringview.h", "StringView", "String.h"),
    ("QByteArray", "qbytearray.h", "ByteArray", "ByteArray.h"),
    ("QByteArrayView", "qbytearrayview.h", "ByteArrayView", "ByteArray.h"),
    ("QList", "qlist.h", "List", "Containers.h"),
    ("QMap", "qmap.h", "Map", "Containers.h"),
    ("QHash", "qhash.h", "HashMap", "Containers.h"),
    ("QSet", "qset.h", "Set", "Containers.h"),
    ("QVariant", "qvariant.h", "Variant", "Variant.h"),
    ("QDate", "qdatetime.h", "Date", "Date.h"),
    ("QTime", "qdatetime.h", "Time", "Time.h"),
    ("QDateTime", "qdatetime.h", "DateTime", "DateTime.h"),
    ("QTimeZone", "qtimezone.h", "TimeZone", "TimeZone.h"),
    ("QUrl", "qurl.h", "Url", "Url.h"),
    ("QUuid", "quuid.h", "Uuid", "Uuid.h"),
    ("QDir", "qdir.h", "Dir", "Dir.h"),
    ("QFile", "qfile.h", "File", "File.h"),
    ("QFileInfo", "qfileinfo.h", "FileInfo", "FileInfo.h"),
    ("QSettings", "qsettings.h", "Settings", "Settings.h"),
    ("QProcess", "qprocess.h", "Process", "Process.h"),
    ("QTimer", "qtimer.h", "Timer", "Timer.h"),
    ("QLocale", "qlocale.h", "Locale", "Locale.h"),
    ("QRegularExpression", "qregularexpression.h", "RegularExpression", "RegularExpression.h"),
    ("QJsonDocument", "qjsondocument.h", "JsonDocument", "Json.h"),
    ("QJsonObject", "qjsonobject.h", "JsonObject", "Json.h"),
    ("QJsonArray", "qjsonarray.h", "JsonArray", "Json.h"),
    ("QJsonValue", "qjsonvalue.h", "JsonValue", "Json.h"),
    ("QTcpSocket", "qtcpsocket.h", "TcpSocket", "Network.h"),
    ("QTcpServer", "qtcpserver.h", "TcpServer", "Network.h"),
    ("QUdpSocket", "qudpsocket.h", "UdpSocket", "Network.h"),
    ("QSslSocket", "qsslsocket.h", "SslSocket", "SslSocket.h"),
    ("QSqlDatabase", "qsqldatabase.h", "SqlDatabase", "Sql.h"),
    ("QSqlQuery", "qsqlquery.h", "SqlQuery", "Sql.h"),
    ("QSqlRecord", "qsqlrecord.h", "SqlRecord", "Sql.h"),
]

NOISE = {
    "if", "for", "while", "switch", "return", "sizeof", "alignof", "decltype", "static_assert",
    "Q_OBJECT", "Q_GADGET", "Q_PROPERTY", "Q_ENUM", "Q_FLAG", "Q_DECLARE_FLAGS", "Q_DECLARE_OPERATORS_FOR_FLAGS",
    "Q_DISABLE_COPY", "Q_DISABLE_COPY_MOVE", "QT_DEPRECATED", "QT_DEPRECATED_X", "QT_DEPRECATED_VERSION_X_6_0",
    "QT_ASCII_CAST_WARN", "Q_CORE_EXPORT", "Q_NETWORK_EXPORT", "Q_SQL_EXPORT", "d_func", "q_func",
    "swap", "detach", "isDetached", "isSharedWith", "data_ptr", "squeeze", "constBegin", "constEnd",
    "cbegin", "cend", "rbegin", "rend", "crbegin", "crend", "keyBegin", "keyEnd", "keyValueBegin", "keyValueEnd",
    "constFind", "constKeyValueBegin", "constKeyValueEnd", "toStdMap", "toStdUnorderedMap", "toStdString",
    "toStdVector", "toStdList", "fromStdString", "fromStdVector", "fromStdList", "fromStdMap", "fromStdSet",
    "tr", "trUtf8", "metaObject", "qt_metacast", "qt_metacall", "staticMetaObject", "connect", "disconnect"
}

def extract_class_body(text, cls_name):
    m = re.search(rf'\b(?:class|struct)\s+(?:Q_[A-Z_]+_EXPORT\s+)?{re.escape(cls_name)}\b[^{{;]*\{{', text)
    if not m:
        return ""
    start = m.end()
    depth = 1
    i = start
    n = len(text)
    while i < n and depth > 0:
        c = text[i]
        if c == '{':
            depth += 1
        elif c == '}':
            depth -= 1
        i += 1
    return text[start:i-1]

def extract_public_methods(body, cls_name):
    # strip comments
    body = re.sub(r'//.*', '', body)
    body = re.sub(r'/\*.*?\*/', '', body, flags=re.S)
    # split by access specifiers at brace depth 0
    methods = set()
    access = "private" if "class " else "public"
    depth = 0
    for line in body.splitlines():
        s = line.strip()
        if depth == 0:
            if re.match(r'^public\s*(?:slots)?\s*:', s):
                access = "public"
                continue
            elif re.match(r'^(?:private|protected)\s*(?:slots)?\s*:', s):
                access = "private"
                continue
        if access == "public" and depth == 0:
            if not s.startswith("friend ") and not s.startswith("using ") and not s.startswith("typedef "):
                for m in re.finditer(r'\b([a-zA-Z_][a-zA-Z0-9_]*)\s*\(', s):
                    fn = m.group(1)
                    if fn != cls_name and not fn.startswith("~") and not fn.startswith("Q_") and not fn.startswith("QT_") and fn not in NOISE:
                        methods.add(fn)
        depth += s.count('{') - s.count('}')
    return methods

def find_qt_file(fname):
    for r in qt_roots:
        for sub in ["QtCore", "QtNetwork", "QtSql", "QtXml"]:
            p = os.path.join(r, sub, fname)
            if os.path.exists(p):
                return p
    return None

for qcls, qfile, kcls, kfile in PAIRS:
    qp = find_qt_file(qfile)
    kp = os.path.join("include/Kite", kfile)
    if not qp or not os.path.exists(kp):
        continue
    qtext = open(qp, errors="ignore").read()
    ktext = open(kp, errors="ignore").read()
    qbody = extract_class_body(qtext, qcls)
    kbody = extract_class_body(ktext, kcls)
    qmethods = extract_public_methods(qbody, qcls)
    kmethods = extract_public_methods(kbody, kcls)
    missing = sorted(m for m in (qmethods - kmethods) if not m.startswith("qt_") and not m.startswith("operator"))
    print(f"=== {qcls} -> Kite::{kcls} (Qt={len(qmethods)}, Kite={len(kmethods)}, missing={len(missing)}) ===")
    if missing:
        print("  ", ", ".join(missing))
# END_PY_QUERY

