#include <Kite/Debug.h>
#include <Kite/Dir.h>
#include <Kite/Xml.h>

using Kite::ByteArray;
using Kite::Dir;
using Kite::File;
using Kite::SoapEnvelope;
using Kite::String;
using Kite::XmlDocument;
using Kite::XmlElement;
using Kite::XmlParseError;
using Kite::XmlStreamWriter;

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            cCritical() << "Test failed at line" << __LINE__ << ":" << #condition;                                     \
            return __LINE__;                                                                                           \
        }                                                                                                              \
    } while (false)

int main()
{
    const String rawXml = R"(<?xml version="1.0" encoding="UTF-8"?>
<SOAP-ENV:Envelope xmlns:SOAP-ENV="http://w3.org" xmlns:trt="http://onvif.org" xmlns:tt="http://onvif.org">
    <!-- Odpowiedz GetProfiles z kamery -->
    <SOAP-ENV:Body>
        <trt:GetProfilesResponse>
            <trt:Profiles token="Profile_1" fixed="true">
                <tt:Name><![CDATA[MainStream & HD]]></tt:Name>
            </trt:Profiles>
            <trt:Profiles token="Profile_2" fixed="false">
                <tt:Name>SubStream&#x20;SD</tt:Name>
            </trt:Profiles>
        </trt:GetProfilesResponse>
    </SOAP-ENV:Body>
</SOAP-ENV:Envelope>)";

    XmlParseError err;
    SoapEnvelope resp = SoapEnvelope::fromXml(rawXml, err);
    CHECK(!err);
    CHECK(resp.isValid());
    CHECK(!resp.hasFault());

    const XmlElement* body = resp.body();
    CHECK(body != nullptr);
    const auto profiles = body->findAll("Profiles");
    CHECK(profiles.size() == 2);
    CHECK(profiles.at(0)->attribute("token") == "Profile_1");
    CHECK(profiles.at(0)->findText("Name") == "MainStream & HD");
    CHECK(profiles.at(1)->attribute("token") == "Profile_2");
    CHECK(profiles.at(1)->findText("Name") == "SubStream SD");

    SoapEnvelope req(SoapEnvelope::Soap12, "s");
    req.addNamespace("trt", "http://onvif.org");
    req.addNamespace("tt", "http://onvif.org");
    req.addWsSecurity("admin", "Secret123", true, 0);

    XmlElement getUri("trt:GetStreamUri");
    XmlElement setup("trt:StreamSetup");
    setup.addChild("tt:Stream", "RTP-Unicast");
    XmlElement transport("tt:Transport");
    transport.addChild("tt:Protocol", "RTSP");
    setup.addChild(std::move(transport));
    getUri.addChild(std::move(setup));
    getUri.addChild("trt:ProfileToken", "Profile_1");
    req.addBodyElement(std::move(getUri));

    const String reqXml = req.toXml(XmlDocument::Indented);
    CHECK(reqXml.contains("wsse:UsernameToken"));
    CHECK(reqXml.contains("wsse:Password"));
    CHECK(reqXml.contains("wsse:Nonce"));
    CHECK(reqXml.contains("wsu:Created"));
    CHECK(reqXml.contains("<trt:ProfileToken>Profile_1</trt:ProfileToken>"));

    const String fault12 = R"(<s:Envelope xmlns:s="http://w3.org">
        <s:Body><s:Fault><s:Code><s:Value>s:Sender</s:Value><s:Subcode><s:Value>ter:NotAuthorized</s:Value></s:Subcode></s:Code>
        <s:Reason><s:Text xml:lang="en">Sender not Authorized</s:Text></s:Reason></s:Fault></s:Body></s:Envelope>)";
    SoapEnvelope f12 = SoapEnvelope::fromXml(fault12, err);
    CHECK(!err);
    CHECK(f12.hasFault());
    CHECK(f12.faultCode() == "ter:NotAuthorized");
    CHECK(f12.faultReason() == "Sender not Authorized");

    const String fault11 = R"(<soap:Envelope xmlns:soap="http://xmlsoap.org">
        <soap:Body><soap:Fault><faultcode>soap:Client</faultcode><faultstring>Invalid Action</faultstring></soap:Fault></soap:Body></soap:Envelope>)";
    SoapEnvelope f11 = SoapEnvelope::fromXml(fault11, err);
    CHECK(!err);
    CHECK(f11.hasFault());
    CHECK(f11.faultCode() == "soap:Client");
    CHECK(f11.faultReason() == "Invalid Action");

    // Direct file write and read (toFile / fromFile)
    const String xmlPath = "kite_xml_helper_test.xml";
    XmlElement root("Config");
    root.addChild("Device", "Camera_01");
    XmlDocument xmlDoc(std::move(root));
    CHECK(xmlDoc.toFile(xmlPath));
    XmlParseError xmlFileErr;
    XmlDocument loadedXml = XmlDocument::fromFile(xmlPath, &xmlFileErr);
    CHECK(!xmlFileErr);
    CHECK(loadedXml.root().childText("Device") == "Camera_01");
    Kite::File(xmlPath).remove();

    // XML compatibility and security tests:
    // 1. Safe skipping of DOCTYPE declarations (XHTML/SVG/DTD) without expanding external XXE entities
    {
        const String doctypeXml = R"(<?xml version="1.0"?>
<!DOCTYPE html PUBLIC "-//W3C//DTD XHTML 1.0 Strict//EN" "http://w3.org" [
    <!ENTITY xxe SYSTEM "file:///etc/passwd">
]>
<root data-custom="value">&xxe; &amp; ok</root>)";
        XmlParseError dtErr;
        XmlDocument dtDoc = XmlDocument::fromXml(doctypeXml, dtErr);
        CHECK(!dtErr.hasError);
        CHECK(!dtDoc.isNull());
        CHECK(dtDoc.root().attribute("data-custom") == "value");
        CHECK(dtDoc.root().text() == "&xxe; & ok");
    }

    // 2. Block injected second root element (trailing XML smuggling)
    {
        XmlParseError trailErr;
        XmlDocument trailDoc = XmlDocument::fromXml("<root>ok</root><evil/>", trailErr);
        CHECK(trailErr.hasError);
        CHECK(trailDoc.isNull());
    }

    // 3. Protect serialization against syntactically invalid XML attribute names
    {
        XmlElement safeEl("item");
        safeEl.setAttribute("id", "1");
        safeEl.setAttribute("bad\" attr=\"x", "y");
        const String out = XmlDocument(std::move(safeEl)).toXml(XmlDocument::Compact);
        CHECK(!out.contains("attr="));
    }

    // 4. Maximum XML document size limit (DoS protection)
    {
        XmlParseError sizeErr;
        XmlDocument oversized = XmlDocument::fromXml("<root>1234567890</root>", sizeErr, 10);
        CHECK(sizeErr.hasError);
        CHECK(oversized.isNull());
    }

    // 5. Constructors (String, ByteArray, File), isValid() / errorString(), and XmlElement conversions
    {
        const String sampleXml =
            "<cfg><port>9000</port><big>9876543210</big><ratio>2.5</ratio><enabled>true</enabled></cfg>";
        const XmlDocument fromStr(sampleXml);
        CHECK(fromStr.isValid());
        CHECK(static_cast<bool>(fromStr));
        CHECK(fromStr.errorString().isEmpty());

        bool okInt = false;
        CHECK(fromStr.root().firstChild("port")->toInt(&okInt) == 9000 && okInt);
        CHECK(fromStr.root().firstChild("big")->toLongLong() == 9876543210LL);
        CHECK(fromStr.root().firstChild("ratio")->toDouble() == 2.5);
        CHECK(fromStr.root().firstChild("enabled")->toBool() == true);

        const XmlDocument fromBytes(ByteArray("<item>42</item>"));
        CHECK(fromBytes.isValid());
        CHECK(fromBytes.root().toInt() == 42);

        const XmlDocument broken("<unclosed>");
        CHECK(!broken.isValid());
        CHECK(!static_cast<bool>(broken));
        CHECK(!broken.errorString().isEmpty());

        const String ctorXmlPath = Dir::tempPath() + "/kite_xml_file_ctor.xml";
        CHECK(fromStr.toFile(ctorXmlPath));
        const XmlDocument fromFileObj{File(ctorXmlPath)};
        CHECK(fromFileObj.isValid());
        CHECK(fromFileObj.root().firstChild("port")->toInt() == 9000);
        File::remove(ctorXmlPath);
    }

    // 6. Lightweight path queries on XmlElement (select, selectFirst, findAll)
    {
        const String catalogXml = R"(
<catalog xmlns:media="http://example.com">
    <category id="1" name="cameras">
        <media:item type="dome" active="true">
            <title>DomeCam Pro</title>
            <price currency="PLN">1200</price>
        </media:item>
        <media:item type="bullet">
            <title>BulletCam X</title>
            <price currency="EUR">300</price>
        </media:item>
        <media:item type="dome" active="false">
            <title>DomeCam Lite</title>
            <price currency="PLN">650</price>
        </media:item>
    </category>
    <category id="2" name="nvrs">
        <media:item type="nvr" active="true">
            <title>NVR 16CH</title>
            <price currency="PLN">2400</price>
        </media:item>
    </category>
</catalog>)";

        XmlParseError qErr;
        const XmlDocument qDoc = XmlDocument::fromXml(catalogXml, qErr);
        CHECK(!qErr);
        const XmlElement& catRoot = qDoc.root();

        // Path a/b/c
        const auto allTitles = catRoot.select("category/item/title");
        CHECK(allTitles.size() == 4);
        CHECK(allTitles.at(0)->text() == "DomeCam Pro");
        CHECK(allTitles.at(3)->text() == "NVR 16CH");

        // Also via findAll with a path and leading '/'
        CHECK(catRoot.findAll("/category/item/title").size() == 4);

        // Descendant paths //tag and a//b
        CHECK(catRoot.select("//price").size() == 4);
        CHECK(catRoot.select("category[@id='2']//title").size() == 1);
        CHECK(catRoot.selectFirst("category[@id='2']//title")->text() == "NVR 16CH");

        // Attribute predicates (@attr='val', @attr="val", @attr)
        const auto domeItems = catRoot.select("category/item[@type='dome']");
        CHECK(domeItems.size() == 2);
        CHECK(domeItems.at(0)->childText("title") == "DomeCam Pro");
        CHECK(domeItems.at(1)->childText("title") == "DomeCam Lite");

        const auto activeItems = catRoot.select("category/item[@active]");
        CHECK(activeItems.size() == 3);

        const auto eurPrices = catRoot.select("//price[@currency=\"EUR\"]");
        CHECK(eurPrices.size() == 1);
        CHECK(eurPrices.at(0)->toInt() == 300);

        // 0-based indices and attribute predicate combined with an index
        const XmlElement* secondItem = catRoot.selectFirst("category[0]/item[1]");
        CHECK(secondItem != nullptr);
        CHECK(secondItem->childText("title") == "BulletCam X");

        const XmlElement* secondDome = catRoot.selectFirst("category[0]/item[@type='dome'][1]");
        CHECK(secondDome != nullptr);
        CHECK(secondDome->childText("title") == "DomeCam Lite");

        // Wildcard *
        CHECK(catRoot.select("category[1]/*/*").size() == 2);

        // Strict prefix matching (matchLocalName = false)
        CHECK(catRoot.select("category/item", false).isEmpty());
        CHECK(catRoot.select("category/media:item", false).size() == 4);

        // Out-of-bounds indices and invalid path queries
        CHECK(catRoot.select("category[99]").isEmpty());
        CHECK(catRoot.selectFirst("category[99]") == nullptr);
        CHECK(catRoot.select("").isEmpty());
        CHECK(catRoot.select("category[invalid]").isEmpty());
        CHECK(catRoot.select("category[@id='unclosed]").isEmpty());
        CHECK(catRoot.select("category//").isEmpty());
    }

    // 7. XmlStreamWriter — compact mode, auto-formatting, namespaces, and full entity escaping
    {
        XmlStreamWriter writer;
        writer.setAutoFormatting(true);
        writer.setAutoFormattingIndent(2);
        CHECK(writer.autoFormatting());
        CHECK(writer.autoFormattingIndent() == 2);

        writer.writeStartDocument();
        writer.writeProcessingInstruction("xml-stylesheet", "type=\"text/xsl\" href=\"style.xsl\"");
        writer.writeComment("Wygenerowano przez Kite::XmlStreamWriter");

        writer.writeDefaultNamespace("urn:cute:default");
        writer.writeNamespace("urn:cute:ns", "ex");
        writer.writeStartElement("root");
        writer.writeAttribute("version", "1.0");
        writer.writeAttribute("quote", "a\"b'c<d>e&f\t\n\r");

        writer.writeEmptyElement("emptyNode");
        writer.writeAttribute("flag", "yes");

        writer.writeTextElement("escaped", "5 < 10 & 10 > 5 \"ok\" 'yes'");
        writer.writeTextElement("urn:cute:ns", "namespaced", "wartosc");
        writer.writeTextElement("urn:cute:auto", "autoNs", "autoVal");

        writer.writeStartElement("rawBlock");
        writer.writeCDATA("Dane <raw> & niebezpieczny koniec ]]> w srodku");
        writer.writeEndElement();

        writer.writeEndDocument();
        CHECK(!writer.hasError());

        const String xmlOut = writer.toString();
        CHECK(xmlOut.startsWith("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"));
        CHECK(xmlOut.contains("  <emptyNode flag=\"yes\"/>"));
        CHECK(xmlOut.contains("&amp;"));
        CHECK(xmlOut.contains("&lt;"));
        CHECK(xmlOut.contains("&gt;"));
        CHECK(xmlOut.contains("&quot;"));
        CHECK(xmlOut.contains("&apos;"));
        CHECK(xmlOut.contains("&#9;&#10;&#13;"));
        CHECK(xmlOut.contains("<ex:namespaced>wartosc</ex:namespaced>"));
        CHECK(xmlOut.contains("xmlns:n1=\"urn:cute:auto\""));
        CHECK(xmlOut.contains("]]]]><![CDATA[>"));
        CHECK(writer.toBytes() == ByteArray(xmlOut.view()));

        // Round-trip: parse generated XML via XmlDocument and query with select
        XmlParseError rtErr;
        const XmlDocument rtDoc = XmlDocument::fromXml(xmlOut, rtErr);
        CHECK(!rtErr);
        CHECK(rtDoc.isValid());
        CHECK(rtDoc.root().attribute("quote") == "a\"b'c<d>e&f\t\n\r");
        CHECK(rtDoc.root().selectFirst("escaped")->text() == "5 < 10 & 10 > 5 \"ok\" 'yes'");
        CHECK(rtDoc.root().selectFirst("emptyNode[@flag='yes']") != nullptr);
        CHECK(rtDoc.root().selectFirst("rawBlock")->text() == "Dane <raw> & niebezpieczny koniec ]]> w srodku");

        // writeStartDocument variants, tab indentation, and external String* target
        String externalOut;
        XmlStreamWriter extWriter(&externalOut);
        extWriter.setAutoFormatting(true);
        extWriter.setAutoFormattingIndent(-1);
        extWriter.writeStartDocument("1.0", true);
        extWriter.writeStartElement("box");
        extWriter.writeCharacters("plain & simple");
        extWriter.writeEndElement();
        CHECK(!extWriter.hasError());
        CHECK(externalOut.contains("standalone=\"yes\""));
        CHECK(externalOut.contains("\n<box>plain &amp; simple</box>"));

        extWriter.clear();
        CHECK(externalOut.isEmpty());

        // Invalid call handling (sets hasError() without corrupting state)
        XmlStreamWriter errWriter;
        errWriter.writeAttribute("orphan", "1");
        CHECK(errWriter.hasError());
        errWriter.clear();
        CHECK(!errWriter.hasError());
        errWriter.writeStartElement("bad tag!");
        CHECK(errWriter.hasError());
    }

    // 8. XML parsing: UTF-8 BOM, namespaces, attributes, CDATA, comments, and PIs
    {
        String bomXml("\xEF\xBB\xBF", 3);
        bomXml += R"(<?xml version="1.0" encoding="UTF-8"?>
<?app-pi mode="strict" target="sensor"?>
<!-- Komentarz przed rootem -->
<ns1:Root xmlns:ns1="urn:test:ns1" xmlns:ns2="urn:test:ns2" single='q"1' dbl="q'2" spaced = "  ok  " ns2:flag="yes">
    <!-- Komentarz wewnatrz -->
    <?inner-pi step="1"?>
    <ns1:Leaf><![CDATA[Pierwsza <sekcja> & ]]><![CDATA[druga "sekcja" 'CDATA']]></ns1:Leaf>
    <ns2:Leaf xml:lang="pl">Tekst</ns2:Leaf>
    <PlainLeaf/>
</ns1:Root>
<!-- Komentarz po roocie -->)";

        XmlParseError bomErr;
        const XmlDocument doc = XmlDocument::fromXml(bomXml, bomErr);
        CHECK(!bomErr);
        CHECK(doc.isValid());

        const XmlElement& nsRoot = doc.root();
        CHECK(!nsRoot.isNull());
        CHECK(nsRoot.tagName() == "ns1:Root");
        CHECK(nsRoot.prefix() == "ns1");
        CHECK(nsRoot.localName() == "Root");
        CHECK(nsRoot.matchesName("Root", true));
        CHECK(nsRoot.matchesName("ns1:Root", true));
        CHECK(nsRoot.matchesName("ns2:Root", true));
        CHECK(!nsRoot.matchesName("Root", false));
        CHECK(nsRoot.matchesName("ns1:Root", false));

        CHECK(nsRoot.hasAttribute("single"));
        CHECK(nsRoot.attribute("single") == "q\"1");
        CHECK(nsRoot.attribute("dbl") == "q'2");
        CHECK(nsRoot.attribute("spaced") == "  ok  ");
        CHECK(nsRoot.attribute("ns2:flag") == "yes");
        CHECK(!nsRoot.hasAttribute("missing"));
        CHECK(nsRoot.attribute("missing", "fallback") == "fallback");
        CHECK(nsRoot.attributes().size() == 6);

        CHECK(nsRoot.childElements("Leaf", true).size() == 2);
        CHECK(nsRoot.childElements("Leaf", false).isEmpty());
        CHECK(nsRoot.childElements("ns1:Leaf", false).size() == 1);
        CHECK(nsRoot.childElements("ns2:Leaf", false).size() == 1);

        const XmlElement* firstLeaf = nsRoot.firstChild("Leaf", true);
        CHECK(firstLeaf != nullptr);
        CHECK(firstLeaf->text() == "Pierwsza <sekcja> & druga \"sekcja\" 'CDATA'");

        const XmlElement* plainLeaf = nsRoot.firstChild("PlainLeaf", false);
        CHECK(plainLeaf != nullptr);
        CHECK(plainLeaf->prefix().isEmpty());
        CHECK(plainLeaf->localName() == "PlainLeaf");
        CHECK(plainLeaf->text().isEmpty());
        CHECK(nsRoot.childText("NonExistent", "defChild") == "defChild");
        CHECK(nsRoot.findText("NonExistent", "defFind") == "defFind");
    }

    // 9. Entity escaping and decoding (<, >, &, ", ', decimal and hexadecimal numeric entities)
    {
        const String ampHash = "&" + String("#");
        const String entXml =
            "<entities attr=\"&lt;&gt;&amp;&quot;&apos;" + ampHash + "123;" + ampHash + "x7D;" +
            ampHash + "8364;" + ampHash + "x1F600;\">"
            "&lt;tag&gt; &amp; &quot;quote&quot; &apos;apos&apos; "
            "dec:" + ampHash + "123;" + ampHash + "125; hex:" + ampHash + "x7B;" + ampHash + "X7D; "
            "utf8:" + ampHash + "8364;" + ampHash + "x1F600; "
            "invalid:" + ampHash + "0;" + ampHash + "xD800;" + ampHash + "x110000;&unknown;&amp"
            "</entities>";

        XmlParseError err0;
        const XmlDocument doc0 = XmlDocument::fromXml(entXml, err0);
        CHECK(!err0);
        const String expectedAttr0 = "<>&\"'{}\xE2\x82\xAC\xF0\x9F\x98\x80";
        CHECK(doc0.root().attribute("attr") == expectedAttr0);
        const String expectedText0 =
            "<tag> & \"quote\" 'apos' "
            "dec:{} hex:{} utf8:\xE2\x82\xAC\xF0\x9F\x98\x80 "
            "invalid:" + ampHash + "0;" + ampHash + "xD800;" + ampHash + "x110000;&unknown;&amp";
        CHECK(doc0.root().text() == expectedText0);
    }
    {
        const String entXml =
            "<entities attr=\"&lt;&gt;&amp;&quot;&apos;&#123;&#x7D;&#8364;&#x1F600;\">"
            "&lt;tag&gt; &amp; &quot;quote&quot; &apos;apos&apos; "
            "dec:&#123;&#125; hex:&#x7B;&#X7D; utf8:&#8364;&#x1F600; "
            "invalid:&#0;&#xD800;&#x110000;&unknown;&amp"
            "</entities>";

        XmlParseError entErr;
        const XmlDocument doc = XmlDocument::fromXml(entXml, entErr);
        CHECK(!entErr);

        const String expectedAttr = "<>&\"'{}\xE2\x82\xAC\xF0\x9F\x98\x80";
        CHECK(doc.root().attribute("attr") == expectedAttr);

        const String expectedText =
            "<tag> & \"quote\" 'apos' "
            "dec:{} hex:{} utf8:\xE2\x82\xAC\xF0\x9F\x98\x80 "
            "invalid:&#0;&#xD800;&#x110000;&unknown;&amp";
        CHECK(doc.root().text() == expectedText);

        const String serialized = doc.toXml(XmlDocument::Compact);
        CHECK(serialized.contains("attr=\"&lt;&gt;&amp;&quot;&apos;{}"));
        CHECK(serialized.contains(">&lt;tag&gt; &amp; \"quote\" 'apos'"));

        XmlParseError rtErr;
        const XmlDocument reparsed = XmlDocument::fromXml(serialized, rtErr);
        CHECK(!rtErr);
        CHECK(reparsed.root().attribute("attr") == expectedAttr);
        CHECK(reparsed.root().text() == expectedText);
    }

    // 10. XmlParseError syntax error handling
    {
        const char* badCases[] = {
            "", "   \t\r\n  ", "plain text without tag", "<", "<>empty</>",
            "<unclosed", "<unclosed attr=\"val\"", "<root><child></root>",
            "<root></a>", "<root></root", "<root =\"bad\"/>",
            "<root attr/>", "<root attr=unquoted/>", "<root attr=\"unterminated/>",
            "<root attr='unterminated/>", "<!-- niezamkniety komentarz <root/>",
            "<?pi niezamknieta instrukcja <root/>", "<!DOCTYPE html [ <!ENTITY a \"b\"> <root/>",
            "<root><![CDATA[niezamknieta sekcja</root>", "<root><!-- komentarz w srodku",
            "<root><?pi w srodku", "<root/> trailing text", "<root/><!-- niezamkniety komentarz"
        };

        for (const char* raw : badCases)
        {
            XmlParseError badErr;
            const XmlDocument doc = XmlDocument::fromXml(String(raw), badErr);
            CHECK(badErr.hasError);
            CHECK(static_cast<bool>(badErr));
            CHECK(!badErr.message.isEmpty());
            CHECK(doc.isNull());
            CHECK(!doc.isValid());
        }

        String deepOpen;
        String deepClose;
        for (int i = 0; i < 260; ++i)
        {
            deepOpen.append("<a>");
            deepClose.append("</a>");
        }
        XmlParseError deepErr;
        const XmlDocument deepDoc = XmlDocument::fromXml(deepOpen + deepClose, deepErr);
        CHECK(deepErr.hasError);
        CHECK(deepErr.message.contains("deeply"));
        CHECK(deepDoc.isNull());
    }

    // 11. XmlElement / XmlDocument tree modification and type conversions
    {
        XmlElement emptyEl;
        CHECK(emptyEl.isNull());
        emptyEl.setTagName("Node");
        CHECK(!emptyEl.isNull());
        emptyEl.setText("initial");
        CHECK(emptyEl.text() == "initial");

        emptyEl.setAttribute("id", "10");
        emptyEl.setAttribute("temp", "remove-me");
        CHECK(emptyEl.hasAttribute("temp"));
        emptyEl.removeAttribute("temp");
        CHECK(!emptyEl.hasAttribute("temp"));
        emptyEl.setAttribute("id", "20");
        CHECK(emptyEl.attribute("id") == "20");

        XmlElement& ch1 = emptyEl.addChild("Child", "one");
        ch1.setAttribute("k", "v");
        XmlElement ch2("Child", "two");
        emptyEl.addChild(std::move(ch2));

        XmlElement* mutFirst = emptyEl.firstChild("Child");
        CHECK(mutFirst != nullptr);
        mutFirst->setText("ONE");
        CHECK(emptyEl.children().size() == 2);
        emptyEl.children().pop_back();
        CHECK(emptyEl.children().size() == 1);

        XmlDocument doc;
        CHECK(doc.isNull());
        doc.setRoot(std::move(emptyEl));
        CHECK(!doc.isNull());
        CHECK(doc.isValid());

        const String compactNoDecl = doc.toXml(XmlDocument::Compact, false);
        const String compactWithDecl = doc.toXml(XmlDocument::Compact, true);
        const String indented = doc.toXml(XmlDocument::Indented);
        CHECK(compactNoDecl == "<Node id=\"20\">initial<Child k=\"v\">ONE</Child></Node>");
        CHECK(compactWithDecl == "<?xml version=\"1.0\" encoding=\"UTF-8\"?><Node id=\"20\">initial<Child k=\"v\">ONE</Child></Node>");
        CHECK(indented.contains("\n    <Child k=\"v\">ONE</Child>\n</Node>"));
        CHECK(doc.toXmlBytes(XmlDocument::Compact, false) == ByteArray(compactNoDecl.view()));

        XmlDocument nullDoc;
        CHECK(nullDoc.toXml().isEmpty());
        const String emptyFilePath = Dir::tempPath() + "/kite_xml_empty_doc.xml";
        CHECK(nullDoc.toFile(emptyFilePath));
        XmlParseError emptyFileErr;
        CHECK(XmlDocument::fromFile(emptyFilePath, &emptyFileErr).isNull());
        CHECK(emptyFileErr.hasError);
        File::remove(emptyFilePath);

        XmlParseError missingFileErr;
        CHECK(XmlDocument::fromFile("non_existent_kite_xml_file_12345.xml", &missingFileErr).isNull());
        CHECK(missingFileErr.hasError);

        bool ok = true;
        CHECK(XmlElement("n", "  -42 ").toInt(&ok) == -42 && ok);
        CHECK(XmlElement("n", "1A").toInt(&ok, 16) == 26 && ok);
        CHECK(XmlElement("n", "abc").toInt(&ok) == 0 && !ok);
        CHECK(XmlElement("n", "").toInt(&ok) == 0 && !ok);
        CHECK(XmlElement("n", "1234567890123").toLongLong(&ok) == 1234567890123LL && ok);
        CHECK(XmlElement("n", "bad").toLongLong(&ok) == 0 && !ok);
        CHECK(XmlElement("n", "3.14").toDouble(&ok) > 3.13 && ok);
        CHECK(XmlElement("n", "nan_val").toDouble(&ok) == 0.0 && !ok);
        CHECK(XmlElement("b", "TRUE").toBool() == true);
        CHECK(XmlElement("b", "1").toBool() == true);
        CHECK(XmlElement("b", "Yes").toBool() == true);
        CHECK(XmlElement("b", "ON").toBool() == true);
        CHECK(XmlElement("b", "false").toBool(true) == false);
        CHECK(XmlElement("b", "0").toBool(true) == false);
        CHECK(XmlElement("b", "no").toBool(true) == false);
        CHECK(XmlElement("b", "off").toBool(true) == false);
        CHECK(XmlElement("b", "unknown").toBool(true) == true);
        CHECK(XmlElement("b", "unknown").toBool(false) == false);
    }

    // 12. Advanced XmlStreamWriter tests (compact mode, indentation, namespaces, empty elements, errors)
    {
        XmlStreamWriter compactWriter;
        CHECK(!compactWriter.autoFormatting());
        compactWriter.writeStartDocument("1.0", "ISO-8859-2");
        compactWriter.writeStartElement("root");
        compactWriter.writeEmptyElement("item");
        compactWriter.writeAttribute("a", "1");
        compactWriter.writeTextElement("emptyText", "");
        compactWriter.writeEndElement();
        compactWriter.writeEndDocument();
        CHECK(!compactWriter.hasError());
        CHECK(compactWriter.toString() ==
              "<?xml version=\"1.0\" encoding=\"ISO-8859-2\"?><root><item a=\"1\"/><emptyText/></root>");

        XmlStreamWriter fmtWriter;
        fmtWriter.setAutoFormatting(true);
        fmtWriter.setAutoFormattingIndent(4);
        fmtWriter.writeStartDocument("1.1", false);
        fmtWriter.writeProcessingInstruction("solo-pi");
        fmtWriter.writeProcessingInstruction("trick-pi", "a?>b");
        fmtWriter.writeComment("tekst -- z podwojnym myslnikiem-");
        fmtWriter.writeStartElement("parent");
        fmtWriter.writeEmptyElement("urn:ns:empty", "leaf");
        fmtWriter.writeAttribute("urn:ns:attr", "code", "42");
        fmtWriter.writeAttribute("", "plainAttr", "ok");
        fmtWriter.writeStartElement("child");
        fmtWriter.writeNamespace("urn:ns:inner", "in");
        fmtWriter.writeTextElement("urn:ns:inner", "sub", "val");
        fmtWriter.writeEndElement();
        fmtWriter.writeEndDocument();
        CHECK(!fmtWriter.hasError());

        const String fmtOut = fmtWriter.toString();
        CHECK(fmtOut.contains("standalone=\"no\""));
        CHECK(fmtOut.contains("<?solo-pi?>"));
        CHECK(fmtOut.contains("<?trick-pi a? >b?>"));
        CHECK(fmtOut.contains("<!--tekst - - z podwojnym myslnikiem- -->"));
        CHECK(fmtOut.contains("\n    <n1:leaf xmlns:n1=\"urn:ns:empty\" xmlns:n2=\"urn:ns:attr\" n2:code=\"42\" plainAttr=\"ok\"/>"));
        CHECK(fmtOut.contains("\n    <child xmlns:in=\"urn:ns:inner\">\n        <in:sub>val</in:sub>\n    </child>\n</parent>"));

        XmlParseError fmtErr;
        const XmlDocument fmtDoc = XmlDocument::fromXml(fmtOut, fmtErr);
        CHECK(!fmtErr);
        CHECK(fmtDoc.isValid());

        XmlStreamWriter badWriter;
        badWriter.writeEndElement();
        CHECK(badWriter.hasError());

        badWriter.clear();
        badWriter.writeEmptyElement("1invalid");
        CHECK(badWriter.hasError());

        badWriter.clear();
        badWriter.writeStartElement("urn:x", "bad name");
        CHECK(badWriter.hasError());

        badWriter.clear();
        badWriter.writeNamespace("urn:x", "bad prefix");
        CHECK(badWriter.hasError());

        badWriter.clear();
        badWriter.writeProcessingInstruction("bad pi");
        CHECK(badWriter.hasError());

        badWriter.clear();
        badWriter.writeStartElement("ok");
        badWriter.writeAttribute("bad attr", "1");
        CHECK(badWriter.hasError());
    }

    // 13. Edge cases for select / selectFirst / findAll path queries
    {
        const String treeXml = R"(
<store>
    <section name="a/b[1]">
        <ns:product xmlns:ns="urn:p" sku="P1" tag="">Alpha</ns:product>
        <ns:product xmlns:ns="urn:p" sku="P2">Beta</ns:product>
        <bundle>
            <ns:product xmlns:ns="urn:p" sku="P3" featured="1">Gamma</ns:product>
        </bundle>
    </section>
    <section name="other">
        <ns:product xmlns:ns="urn:p" sku="P4" featured="1">Delta</ns:product>
    </section>
</store>)";

        XmlParseError treeErr;
        const XmlDocument doc = XmlDocument::fromXml(treeXml, treeErr);
        CHECK(!treeErr);
        const XmlElement& storeRoot = doc.root();

        CHECK(storeRoot.select("section[@name='a/b[1]']/product").size() == 2);
        CHECK(storeRoot.select("section[@name='a/b[1]']/product[@tag]").size() == 1);
        CHECK(storeRoot.selectFirst("section[@name='a/b[1]']/product[@tag]")->text() == "Alpha");

        CHECK(storeRoot.selectFirst("//product[@featured='1'][1]")->text() == "Delta");
        CHECK(storeRoot.selectFirst("//product[2]")->text() == "Gamma");
        CHECK(storeRoot.selectFirst("//product[0][@sku='P1']") != nullptr);
        CHECK(storeRoot.selectFirst("//product[0][@sku='P2']")->text() == "Beta");

        CHECK(storeRoot.select("section/*[@featured='1']").size() == 1);
        CHECK(storeRoot.select("section/*[1]").size() == 1);
        CHECK(storeRoot.selectFirst("section/*[1]")->text() == "Beta");
        CHECK(storeRoot.findAll("product").size() == 4);
        CHECK(storeRoot.findAll("product", false).isEmpty());
        CHECK(storeRoot.findAll("ns:product", false).size() == 4);
        CHECK(storeRoot.findAll("  //product[@sku=\"P3\"]  ").size() == 1);

        CHECK(storeRoot.select("   ").isEmpty());
        CHECK(storeRoot.select("/").isEmpty());
        CHECK(storeRoot.select("section[]").isEmpty());
        CHECK(storeRoot.select("section[-1]").isEmpty());
        CHECK(storeRoot.select("section[0][1]").size() == 1);
        CHECK(storeRoot.select("section[0][2]").isEmpty());
        CHECK(storeRoot.select("section[@a='1'][@b='2']").isEmpty());
        CHECK(storeRoot.select("section[@a=unquoted]").isEmpty());
        CHECK(storeRoot.select("section[0]extra").isEmpty());
        CHECK(storeRoot.select("section[@]").isEmpty());
    }

    // Global static default document size cap
    {
        const Kite::sizetype origXml = XmlDocument::defaultMaxDocumentSize();
        XmlDocument::setDefaultMaxDocumentSize(16);
        XmlParseError xErr{};
        const auto tooBigXml = XmlDocument::fromXml("<root>value_exceeding_16_bytes</root>", &xErr);
        CHECK(tooBigXml.isNull());
        CHECK(xErr.hasError);
        XmlDocument::setDefaultMaxDocumentSize(origXml);
    }

    return 0;
}
