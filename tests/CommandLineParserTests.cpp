#include <Kite/Core.h>

#include "TestAssert.h"

int main()
{
    const char* argv[] = {
        "myapp", "-d", "--timeout=2500", "-t", "3000", "--tag", "alpha", "--tag=beta", "192.168.1.50", "8080"};
    Application app(10, const_cast<char**>(argv));

    CommandLineParser parser;
    parser.setApplicationDescription("Testowa aplikacja");
    parser.addHelpOption();
    parser.addVersionOption();

    const CommandLineOption debugOpt({"d", "debug"}, "Tryb debugowania");
    const CommandLineOption timeoutOpt({"t", "timeout"}, "Timeout w ms", "ms", "1500");
    const CommandLineOption tagOpt("tag", "Tagi", "name");
    const CommandLineOption unusedOpt("unused", "Nieużywana", "val", "domyslna");

    assert(parser.addOptions({debugOpt, timeoutOpt, tagOpt, unusedOpt}));
    parser.addPositionalArgument("host", "Adres hosta");
    parser.addPositionalArgument("port", "Numer portu");

    assert(parser.parse(app.arguments()));
    assert(parser.isSet(debugOpt));
    assert(parser.isSet("debug"));
    assert(parser.value(timeoutOpt) == "3000");
    assert(parser.values(tagOpt) == (StringList{"alpha", "beta"}));
    assert(parser.value(unusedOpt) == "domyslna");
    assert(parser.positionalArguments() == (StringList{"192.168.1.50", "8080"}));
    assert(parser.helpText().contains("--timeout <ms>"));

    // Unknown option error
    assert(!parser.parse(StringList{"myapp", "--nieznana"}));
    assert(!parser.errorText().isEmpty());
    assert(parser.unknownOptionNames() == (StringList{"nieznana"}));

    // Git/Docker-style CLI subcommands (global options + per-subcommand options/positionals + nesting)
    {
        CommandLineParser cli;
        cli.setApplicationDescription("Narzędzie do zarządzania urządzeniami");
        cli.addHelpOption();
        cli.addVersionOption();

        const CommandLineOption verboseOpt({"v", "verbose"}, "Tryb szczegółowy");
        cli.addOption(verboseOpt);

        auto& scanCmd = cli.addSubcommand("scan", "Skanuje sieć w poszukiwaniu urządzeń");
        const CommandLineOption ifaceOpt({"i", "interface"}, "Interfejs sieciowy", "iface", "eth0");
        scanCmd.addOption(ifaceOpt);

        auto& remoteCmd = cli.addSubcommand("remote", "Zarządza zdalnymi węzłami");
        auto& remoteAddCmd = remoteCmd.addSubcommand("add", "Dodaje nowy węzeł");
        const CommandLineOption tlsOpt("tls", "Wymuś połączenie TLS");
        remoteAddCmd.addOption(tlsOpt);
        remoteAddCmd.addPositionalArgument("name", "Nazwa węzła");
        remoteAddCmd.addPositionalArgument("url", "Adres URL");

        assert(cli.hasSubcommands());
        assert(cli.subcommandNames() == (StringList{"scan", "remote"}));
        assert(cli.helpText().contains("Commands:"));
        assert(cli.helpText().contains("scan"));
        assert(cli.helpText().contains("remote"));

        assert(cli.parse(StringList{"devctl", "-v", "scan"}));
        assert(cli.isSet(verboseOpt));
        assert(cli.selectedSubcommand() == "scan");
        assert(scanCmd.value(ifaceOpt) == "eth0");

        assert(cli.parse(StringList{"devctl", "remote", "add", "--tls", "prod", "https://10.0.0.1"}));
        assert(!cli.isSet(verboseOpt));
        assert(cli.selectedSubcommand() == "remote");
        assert(remoteCmd.selectedSubcommand() == "add");
        assert(remoteAddCmd.isSet(tlsOpt));
        assert(remoteAddCmd.positionalArguments() == (StringList{"prod", "https://10.0.0.1"}));
        assert(remoteAddCmd.helpText().contains("Usage: devctl remote add"));

        assert(cli.parse(StringList{"devctl", "scan", "--help"}));
        assert(cli.selectedSubcommand() == "scan");
        assert(scanCmd.isSet("help"));
        assert(scanCmd.helpText().contains("--interface <iface>"));

        assert(!cli.parse(StringList{"devctl", "deploy"}));
        assert(cli.errorText().contains("Unknown command 'deploy'"));

        assert(!cli.parse(StringList{"devctl", "scan", "--bad-flag"}));
        assert(cli.selectedSubcommand() == "scan");
        assert(cli.unknownOptionNames() == (StringList{"bad-flag"}));
    }

    // Direct option binding to variables, range validation, and required options/arguments
    {
        CommandLineParser boundParser;
        boundParser.addHelpOption();

        CommandLineOption hostOpt({"H", "host"}, "Adres serwera", "host");
        hostOpt.setRequired(true);
        const CommandLineOption portOpt({"p", "port"}, "Port TCP", "port", "8080");
        const CommandLineOption tlsOpt("tls", "Włącz TLS");

        bool useTls = false;
        String host;
        int port = 0;
        String targetEnv;
        int workers = 1;

        boundParser.addOptions({hostOpt, portOpt, tlsOpt});
        boundParser.addRequiredPositionalArgument("env", "Środowisko docelowe");
        boundParser.addPositionalArgument("workers", "Liczba wątków");

        boundParser.bind(tlsOpt, useTls);
        boundParser.bind(hostOpt, host);
        boundParser.bind(portOpt, port, 1, 65535);
        boundParser.bindPositional(0, targetEnv);
        boundParser.bindPositional(1, workers, 1, 64);

        assert(boundParser.parse(StringList{"srv", "--host", "10.0.0.5", "--port", "9443", "--tls", "prod", "8"}));
        assert(useTls);
        assert(host == "10.0.0.5");
        assert(port == 9443);
        assert(targetEnv == "prod");
        assert(workers == 8);

        assert(!boundParser.parse(StringList{"srv", "prod"}));
        assert(boundParser.errorText().contains("Missing required option '-H'"));

        assert(!boundParser.parse(StringList{"srv", "--host", "10.0.0.5"}));
        assert(boundParser.errorText().contains("Missing required argument 'env'"));

        assert(!boundParser.parse(StringList{"srv", "--host", "10.0.0.5", "--port", "70000", "prod"}));
        assert(boundParser.errorText().contains("Invalid integer value for '-p'"));

        assert(boundParser.parse(StringList{"srv", "--help"}));
        assert(boundParser.isSet("help"));
    }

    // 4. One-liner addOption(..., target) and addRequiredArg(..., target) without intermediate variables
    {
        bool verbose = false;
        String brokerUrl = "mqtt://localhost:1883";
        int qos = 1;
        String topic;

        CommandLineParser cli;
        cli.addHelpOption();
        cli.addOption({"v", "verbose"}, "Enable verbose logging", verbose);

        auto& pub = cli.addSubcommand("publish", "Publish message");
        pub.addOption({"b", "broker"}, "MQTT broker URL", brokerUrl);
        pub.addOption("-q,--qos", "MQTT QoS level", qos, 0, 2);
        pub.addRequiredArg("topic", "MQTT topic", topic);

        assert(cli.parse(StringList{"plant-cli", "-v", "publish", "-b", "mqtt://10.0.0.5:1883", "--qos", "2", "factory/line1/reset"}));
        assert(verbose);
        assert(cli.selectedSubcommand() == "publish");
        assert(brokerUrl == "mqtt://10.0.0.5:1883");
        assert(qos == 2);
        assert(topic == "factory/line1/reset");

        assert(!cli.parse(StringList{"plant-cli", "publish"}));
        assert(cli.errorText().contains("Missing required argument 'topic'"));
    }

    // 5. CommandLineOption mutators, ParseAsLongOptions mode, bundled options (-dv, -t2000), "--", and syntax errors
    {
        CommandLineOption mutOpt("m");
        mutOpt.setDescription("Opis opcji M");
        mutOpt.setValueName("val");
        mutOpt.setDefaultValue("def1");
        assert(mutOpt.description() == "Opis opcji M");
        assert(mutOpt.valueName() == "val");
        assert(mutOpt.defaultValues() == (StringList{"def1"}));
        mutOpt.setDefaultValues(StringList{"a", "b"});
        assert(mutOpt.defaultValues() == (StringList{"a", "b"}));
        assert(!mutOpt.isRequired());

        CommandLineParser p;
        p.setApplicationDescription("Opis aplikacji");
        assert(p.applicationDescription() == "Opis aplikacji");
        assert(!p.addOption(CommandLineOption(StringList{})));

        bool flagA = false;
        bool flagB = false;
        bool boolWithVal = false;
        int count = 0;
        String modeStr;
        String posText;
        int posNum = 0;

        p.addOption("a", "Flaga A", flagA);
        p.addOption("b", "Flaga B", flagB);
        p.addOption("c", "Liczba C", count, 0, 100);
        p.addOption("mode", "Tryb pracy", modeStr);

        CommandLineOption boolValOpt("enabled", "Włączony", "bool");
        p.addOption(boolValOpt);
        p.bind(boolValOpt, boolWithVal);

        p.addArg("dummy", "Tymczasowy", posText);
        p.clearPositionalArguments();
        p.addArg("text", "Tekst pozycyjny", posText);
        p.addRequiredArg("num", "Liczba pozycyjna", posNum, 1, 50);

        // Bundled options (-ab, -c42), bool values ("yes", "off"), and "--" separator
        assert(p.parse(StringList{"tool", "-ab", "-c42", "--mode=fast", "--enabled", "yes", "--", "--literal-arg", "25"}));
        assert(flagA && flagB);
        assert(count == 42);
        assert(modeStr == "fast");
        assert(boolWithVal);
        assert(posText == "--literal-arg");
        assert(posNum == 25);

        assert(p.parse(StringList{"tool", "--enabled=off", "item", "10"}));
        assert(!boolWithVal);

        // Parse errors: invalid bool, missing value, value for flag, unknown short option
        assert(!p.parse(StringList{"tool", "--enabled=maybe", "item", "10"}));
        assert(p.errorText().contains("Invalid boolean value"));

        assert(!p.parse(StringList{"tool", "--mode"}));
        assert(p.errorText().contains("Missing value after '--mode'"));

        assert(!p.parse(StringList{"tool", "--a=1"}));
        assert(p.errorText().contains("does not take a value"));

        assert(!p.parse(StringList{"tool", "-c"}));
        assert(p.errorText().contains("Missing value after '-c'"));

        assert(!p.parse(StringList{"tool", "-az"}));
        assert(p.unknownOptionNames() == (StringList{"z"}));

        // ParseAsLongOptions mode for single-dash options (-mode fast)
        p.setSingleDashWordOptionMode(CommandLineParser::ParseAsLongOptions);
        assert(p.parse(StringList{"tool", "-mode", "turbo", "item", "7"}));
        assert(modeStr == "turbo");
        assert(posNum == 7);

        assert(!p.parse(StringList{"tool", "-mode"}));
        assert(p.errorText().contains("Missing value after '-mode'"));
    }

    // 6. Direct parse(argc, argv), declarative flag()/option(), and typed getters (intValue, doubleValue, boolValue, valueOr)
    {
        CommandLineParser quick;
        quick.flag("-d,--debug", "Tryb debug");
        quick.option("-p,--port", "Port serwera", "8080").setRequired(true);
        quick.option("-r,--ratio", "Współczynnik", "1.5");
        quick.option("-l,--limit", "Limit bajtów", "1024");
        quick.option("--tls", "Włącz TLS", "false");
        quick.option("--host", "Adres hosta");
        quick.addPositionalArgument("target", "Cel");

        const char* rawArgv[] = {"quickapp", "-d", "--port", "9000", "--ratio=2.75", "--limit", "5000000000", "--tls=yes", "prod-eu"};
        assert(quick.parse(9, rawArgv));

        bool ok = false;
        assert(quick.boolValue("debug", false, &ok) && ok);
        assert(quick.boolValue("tls", false, &ok) && ok);
        assert(quick.intValue("port", 80, &ok) == 9000 && ok);
        assert(quick.int64Value("limit", 0, &ok) == 5000000000LL && ok);
        const double ratio = quick.doubleValue("ratio", 1.0, &ok);
        assert(ok && ratio > 2.74 && ratio < 2.76);
        assert(quick.valueOr("host", "127.0.0.1") == "127.0.0.1");
        assert(quick.positionalValue(0) == "prod-eu");
        assert(quick.positionalValue(1, "fallback") == "fallback");

        // Invalid type conversion in intValue / boolValue sets ok = false and returns default value
        const char* badTypesArgv[] = {"quickapp", "--port", "not_a_number", "--tls", "maybe"};
        assert(quick.parse(5, badTypesArgv));
        assert(quick.intValue("port", 8080, &ok) == 8080 && !ok);
        assert(!quick.boolValue("tls", false, &ok) && !ok);
    }

    return 0;
}
