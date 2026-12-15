#include <Kite/Url.h>

#include "TestAssert.h"

using Kite::String;
using Kite::StringView;
using Kite::Url;

namespace
{
    String makeUrl(StringView scheme, StringView rest)
    {
        String s(scheme);
        s.append(':');
        s.append('/');
        s.append('/');
        s.append(rest);
        return s;
    }

    void testBasicParsingAndComponents()
    {
        Url empty;
        assert(empty.isEmpty());
        assert(!empty.isValid());
        assert(!empty.isLocalFile());
        assert(!empty.hasQuery());
        assert(!empty.hasFragment());
        assert(empty.fileName().isEmpty());
        assert(empty.port() == -1);
        assert(empty.port(80) == 80);
        assert(empty.pathWithQuery() == "/");
        assert(empty.toString().isEmpty());

        Url u(makeUrl("https", "admin:tajne%21@cam.local:8443/onvif/device_service?page=2&q=hello+world#sec1"));
        assert(u.isValid());
        assert(!u.isEmpty());
        assert(u.scheme() == "https");
        assert(u.userName() == "admin");
        assert(u.password() == "tajne!");
        assert(u.host() == "cam.local");
        assert(u.port() == 8443);
        assert(u.port(443) == 8443);
        assert(u.path() == "/onvif/device_service");
        assert(u.fileName() == "device_service");
        assert(u.hasQuery());
        assert(u.hasFragment());
        assert(u.fragment() == "sec1");
        assert(u.pathWithQuery() == "/onvif/device_service?page=2&q=hello+world");
        assert(u.toString() == makeUrl("https", "admin:tajne%21@cam.local:8443/onvif/device_service?page=2&q=hello+world#sec1"));
        assert(u.toString(true) == makeUrl("https", "admin:***@cam.local:8443/onvif/device_service?page=2&q=hello+world#sec1"));

        Url userOnly(makeUrl("FTP", "User%40One@files.example.org/dir/archive.tar.gz"));
        assert(userOnly.isValid());
        assert(userOnly.scheme() == "ftp");
        assert(userOnly.userName() == "User@One");
        assert(userOnly.password().isEmpty());
        assert(userOnly.host() == "files.example.org");
        assert(userOnly.port() == -1);
        assert(userOnly.port(21) == 21);
        assert(userOnly.fileName() == "archive.tar.gz");
        assert(userOnly.toString() == makeUrl("ftp", "User%40One@files.example.org/dir/archive.tar.gz"));

        Url noSlashPath(makeUrl("http", "host.test?a=1"));
        assert(noSlashPath.isValid());
        assert(noSlashPath.host() == "host.test");
        assert(noSlashPath.path().isEmpty());
        assert(noSlashPath.fileName().isEmpty());
        assert(noSlashPath.pathWithQuery() == "/?a=1");
        assert(noSlashPath.toString() == makeUrl("http", "host.test?a=1"));

        Url trimmedUrl(String("   ") + makeUrl("HTTP", "Host.Test:80") + "   ");
        assert(trimmedUrl.isValid());
        assert(trimmedUrl.scheme() == "http");
        assert(trimmedUrl.host() == "Host.Test");
        assert(trimmedUrl.port() == 80);
        assert(!Url(String("\t") + makeUrl("http", "host.test")).isValid());
        assert(!Url(makeUrl("http", "host.test") + "\n").isValid());

        Url bareFile("readme.md");
        assert(bareFile.isValid());
        assert(bareFile.fileName() == "readme.md");
    }
} // namespace
namespace
{
    void testSettersIpv6AndComparison()
    {
        Url built;
        built.setScheme("HTTPS");
        built.setUserName("alice");
        built.setPassword("s3cr#t");
        built.setHost("api.example.org");
        built.setPort(8443);
        built.setPath("v1/items");
        built.setFragment("top");
        assert(built.isValid());
        assert(built.toString() == makeUrl("https", "alice:s3cr%23t@api.example.org:8443/v1/items#top"));

        built.setPort(0);
        assert(built.port() == -1);
        built.setPort(65536);
        assert(built.port() == -1);

        Url copy(built.toString());
        assert(built == copy);
        assert(!(built != copy));
        copy.setFragment("bottom");
        assert(built != copy);

        Url v6(makeUrl("http", "[::1]:8080/api/status"));
        assert(v6.isValid());
        assert(v6.host() == "::1");
        assert(v6.port() == 8080);
        assert(v6.path() == "/api/status");
        assert(v6.toString() == makeUrl("http", "[::1]:8080/api/status"));

        Url v6NoPort(makeUrl("https", "[2001:db8::42]/home"));
        assert(v6NoPort.isValid());
        assert(v6NoPort.host() == "2001:db8::42");
        assert(v6NoPort.port() == -1);
        assert(v6NoPort.toString() == makeUrl("https", "[2001:db8::42]/home"));

        Url v6Built;
        v6Built.setScheme("http");
        v6Built.setHost("fe80::1");
        v6Built.setPort(9000);
        v6Built.setPath("/metrics");
        assert(v6Built.toString() == makeUrl("http", "[fe80::1]:9000/metrics"));
    }

    void testRelativeAndResolved()
    {
        Url base(makeUrl("https", "cam.local/api/v1/users?old=1#init"));

        assert(base.resolved(Url("/login")).toString() == makeUrl("https", "cam.local/login"));
        assert(base.resolved(Url("profile?full=1")).toString() == makeUrl("https", "cam.local/api/v1/profile?full=1"));
        assert(base.resolved(Url(makeUrl("http", "media.local/test"))).toString() == makeUrl("http", "media.local/test"));

        Url netRef;
        netRef.setHost("cdn.local");
        netRef.setPort(8443);
        netRef.setPath("/bundle.js");
        netRef.setFragment("v2");
        assert(base.resolved(netRef).toString() == makeUrl("https", "cdn.local:8443/bundle.js#v2"));

        assert(base.resolved(Url("#section")).toString() == makeUrl("https", "cam.local/api/v1/users?old=1#section"));
        assert(base.resolved(Url("?fresh=1#f2")).toString() == makeUrl("https", "cam.local/api/v1/users?fresh=1#f2"));

        Url baseNoSlash;
        baseNoSlash.setScheme("https");
        baseNoSlash.setHost("host.local");
        baseNoSlash.setPath("root");
        assert(baseNoSlash.resolved(Url("leaf")).toString() == makeUrl("https", "host.local/leaf"));
    }
} // namespace
namespace
{
    void testQueryAndPercentEncoding()
    {
        const String raw = "a b+c/d?e=f&g~1_2-3.4";
        const String enc = Url::percentEncode(raw, false);
        assert(enc == "a%20b%2Bc%2Fd%3Fe%3Df%26g~1_2-3.4");
        assert(Url::percentDecode(enc, false) == raw);

        const String encPlus = Url::percentEncode("hello world+more", true);
        assert(encPlus == "hello+world%2Bmore");
        assert(Url::percentDecode(encPlus, true) == "hello world+more");
        assert(Url::percentDecode("hello+world", false) == "hello+world");
        assert(Url::percentDecode("100% ok %2 %ZZ %2G %af%AF", false) == "100% ok %2 %ZZ %2G \xaf\xaf");

        Url qUrl;
        qUrl.setScheme("https");
        qUrl.setHost("api.host.test");
        qUrl.setPath("/search");
        assert(!qUrl.hasQuery());
        assert(qUrl.queryItems().empty());

        qUrl.addQueryItem("q", "cute framework");
        qUrl.addQueryItem("tag", "c++20");
        qUrl.addQueryItem("tag", "qt");
        assert(qUrl.hasQuery());
        assert(qUrl.queryItems().size() == 3);
        assert(qUrl.hasQueryItem("q"));
        assert(qUrl.hasQueryItem("tag"));
        assert(!qUrl.hasQueryItem("missing"));
        assert(qUrl.queryItemValue("tag") == "c++20");
        assert(qUrl.queryItemValue("missing", "def") == "def");
        assert(qUrl.query(true) == "q=cute+framework&tag=c%2B%2B20&tag=qt");
        assert(qUrl.query(false) == "q=cute framework&tag=c++20&tag=qt");

        Url::QueryList items;
        items.emplace_back(String("k1"), String("v1"));
        items.emplace_back(String("k2"), String("v 2"));
        qUrl.setQueryItems(items);
        assert(qUrl.queryItems().size() == 2);
        assert(!qUrl.hasQueryItem("q"));
        assert(qUrl.queryItemValue("k2") == "v 2");

        qUrl.clearQuery();
        assert(!qUrl.hasQuery());
        assert(qUrl.query().isEmpty());

        Url flagUrl(makeUrl("https", "host.test/path?flag&&key=val&empty="));
        assert(flagUrl.isValid());
        assert(flagUrl.queryItems().size() == 3);
        assert(flagUrl.hasQueryItem("flag"));
        assert(flagUrl.queryItemValue("flag", "fallback") == "");
        assert(flagUrl.queryItemValue("key") == "val");
        assert(flagUrl.queryItemValue("empty") == "");
    }

    void testLocalFilesAndInvalidUrls()
    {
        assert(!Url::fromLocalFile("").isValid());
        assert(!Url::fromLocalFile(StringView("/tmp/bad\0path", 13)).isValid());

        const Url posixFile = Url::fromLocalFile("/var/log/cute/app.log");
        assert(posixFile.isValid());
        assert(posixFile.isLocalFile());
        assert(posixFile.scheme() == "file");
        assert(posixFile.path() == "/var/log/cute/app.log");
        assert(posixFile.fileName() == "app.log");
        assert(posixFile.toLocalFile() == "/var/log/cute/app.log");

        const Url parsedFileUrl(makeUrl("file", "/tmp/demo%20file.txt"));
        assert(parsedFileUrl.isValid());
        assert(parsedFileUrl.isLocalFile());
        assert(parsedFileUrl.path() == "/tmp/demo%20file.txt");
        assert(parsedFileUrl.toLocalFile() == "/tmp/demo%20file.txt");

        const Url winFile = Url::fromLocalFile("C:\\Users\\Alice\\report.pdf");
        assert(winFile.isValid());
        assert(winFile.isLocalFile());
        assert(winFile.path() == "/C:/Users/Alice/report.pdf");
        assert(winFile.toLocalFile() == "C:/Users/Alice/report.pdf");

        const Url uncFile = Url::fromLocalFile("\\\\fileserver\\share\\data.bin");
        assert(uncFile.isValid());
        assert(uncFile.isLocalFile());
        assert(uncFile.host() == "fileserver");
        assert(uncFile.path() == "/share/data.bin");
        assert(uncFile.toLocalFile() == "//fileserver/share/data.bin");

        const Url uncHostOnly = Url::fromLocalFile("//fileserver");
        assert(uncHostOnly.isValid());
        assert(uncHostOnly.host() == "fileserver");
        assert(uncHostOnly.path() == "/");
        assert(uncHostOnly.toLocalFile() == "//fileserver/");

        Url uncManual;
        uncManual.setScheme("file");
        uncManual.setHost("nas");
        uncManual.setPath("media");
        assert(uncManual.toLocalFile() == "//nas/media");

        // Invalid URLs and security validation
        assert(!Url("://broken").isValid());
        assert(!Url(makeUrl("http", "")).isValid());
        assert(!Url(makeUrl("http", "/no-host")).isValid());
        assert(!Url(makeUrl("http", "user@")).isValid());
        assert(!Url(makeUrl("http", "[unclosed")).isValid());
        assert(!Url(makeUrl("http", "[::1]extra/path")).isValid());
        assert(!Url(makeUrl("http", "[::1]:99999/path")).isValid());
        assert(!Url(makeUrl("http", "[::1]:0/path")).isValid());
        assert(!Url(makeUrl("http", "[::1]:123456/path")).isValid());
        assert(!Url(makeUrl("http", "host.test:8080abc/test")).isValid());
        assert(!Url(makeUrl("http", "host.test:0/test")).isValid());
        assert(!Url(makeUrl("http", "host.test:65536/test")).isValid());
        assert(!Url(makeUrl("http", "host.test:/test")).isValid());
        assert(!Url(makeUrl("http", "[]/test")).isValid());
        assert(!Url(makeUrl("http", "host.test\r\nX-Injected: 1")).isValid());
        assert(!Url(makeUrl("http", "host.test/\x7f")).isValid());
        String nulUrl = makeUrl("http", "host.test");
        nulUrl.append('\0');
        nulUrl.append('@');
        nulUrl.append(makeUrl("", "evil.test"));
        assert(!Url(StringView(nulUrl.data(), nulUrl.size())).isValid());

        Url u1(makeUrl("https", "host.test/ok"));
        u1.setScheme("http\n");
        assert(!u1.isValid());

        Url u2(makeUrl("https", "host.test/ok"));
        u2.setHost("bad\rhost");
        assert(!u2.isValid());

        Url u3(makeUrl("https", "host.test/ok"));
        u3.setPath("/bad\x01path");
        assert(!u3.isValid());
    }

    void testFormattingUserInputHierarchyAndTld()
    {
        // isRelative()
        assert(Url("/relative/path").isRelative());
        assert(Url("sub/page.html").isRelative());
        assert(!Url(makeUrl("https", "example.com")).isRelative());
        assert(!Url::fromLocalFile("/tmp/file.txt").isRelative());

        // topLevelDomain()
        assert(Url(makeUrl("https", "example.com")).topLevelDomain() == ".com");
        assert(Url(makeUrl("https", "SUB.KITE.PL/docs")).topLevelDomain() == ".pl");
        assert(Url(makeUrl("https", "example.org.")).topLevelDomain() == ".org");
        assert(Url(makeUrl("http", "localhost:8080")).topLevelDomain().isEmpty());
        assert(Url(makeUrl("http", "127.0.0.1:8080")).topLevelDomain().isEmpty());
        assert(Url(makeUrl("http", "[::1]:8080")).topLevelDomain().isEmpty());
        assert(Url("/only/path").topLevelDomain().isEmpty());

        const String hostEx("example.com");

        // adjusted(FormattingOptions)
        const Url rawAdj(makeUrl("https", hostEx + "/a/b/../c/./file.txt/"));
        assert(rawAdj.adjusted(Url::None) == rawAdj);
        assert(rawAdj.adjusted(Url::StripTrailingSlash).path() == "/a/b/../c/./file.txt");
        assert(rawAdj.adjusted(Url::NormalizePathSegments).path() == "/a/c/file.txt/");
        assert(
            rawAdj.adjusted(Url::NormalizePathSegments | Url::StripTrailingSlash).path() == "/a/c/file.txt"
        );
        assert(
            rawAdj.adjusted(Url::NormalizePathSegments | Url::StripTrailingSlash | Url::RemoveFilename).path()
            == "/a/c/file.txt"
        );
        const Url rawFileUrl(makeUrl("https", hostEx + "/a/b/../c/./file.txt"));
        assert(
            rawFileUrl.adjusted(Url::NormalizePathSegments | Url::RemoveFilename | Url::StripTrailingSlash).path()
            == "/a/c"
        );
        assert(Url(makeUrl("https", hostEx + "/")).adjusted(Url::StripTrailingSlash).path() == "/");

        // isParentOf()
        const Url parentRoot(makeUrl("https", hostEx + "/docs"));
        const Url parentSlash(makeUrl("https", hostEx + "/docs/"));
        const Url childPage(makeUrl("https", hostEx + "/docs/api/url.html"));
        const Url siblingPage(makeUrl("https", hostEx + "/docs2/index.html"));
        const Url otherHost(makeUrl("https", String("other.com") + "/docs/api/url.html"));
        const Url otherPort(makeUrl("https", hostEx + ":8443/docs/api/url.html"));

        assert(parentRoot.isParentOf(childPage));
        assert(parentSlash.isParentOf(childPage));
        assert(!parentRoot.isParentOf(parentRoot));
        assert(!parentRoot.isParentOf(parentSlash));
        assert(!parentRoot.isParentOf(siblingPage));
        assert(!parentRoot.isParentOf(otherHost));
        assert(!parentRoot.isParentOf(otherPort));
        assert(!Url().isParentOf(childPage));

        // fromUserInput()
        assert(!Url::fromUserInput("").isValid());
        assert(!Url::fromUserInput("   ").isValid());
        assert(!Url::fromUserInput(StringView("bad\0input", 9)).isValid());

        const Url uiDomain = Url::fromUserInput("  " + hostEx + "/test?q=1  ");
        assert(uiDomain.isValid());
        assert(uiDomain.scheme() == "http");
        assert(uiDomain.host() == "example.com");
        assert(uiDomain.path() == "/test");
        assert(uiDomain.queryItemValue("q") == "1");

        const Url uiHttps = Url::fromUserInput(makeUrl("https", "kite.dev/docs"));
        assert(uiHttps.isValid());
        assert(uiHttps.scheme() == "https");
        assert(uiHttps.host() == "kite.dev");

        const Url uiAbsLocal = Url::fromUserInput("/var/tmp/report.txt");
        assert(uiAbsLocal.isValid());
        assert(uiAbsLocal.isLocalFile());
        assert(uiAbsLocal.toLocalFile() == "/var/tmp/report.txt");

        const Url uiRelLocal = Url::fromUserInput("./notes/todo.md", "/home/alice/project");
        assert(uiRelLocal.isValid());
        assert(uiRelLocal.isLocalFile());
        assert(uiRelLocal.toLocalFile() == "/home/alice/project/./notes/todo.md");

        const Url uiWinLocal = Url::fromUserInput("C:\\Users\\Alice\\file.txt");
        assert(uiWinLocal.isValid());
        assert(uiWinLocal.isLocalFile());
        assert(uiWinLocal.toLocalFile() == "C:/Users/Alice/file.txt");
    }
} // namespace

int main()
{
    testBasicParsingAndComponents();
    testSettersIpv6AndComparison();
    testRelativeAndResolved();
    testQueryAndPercentEncoding();
    testLocalFilesAndInvalidUrls();
    testFormattingUserInputHierarchyAndTld();
    return 0;
}
