// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "Containers.h"

#include "Application.h"
#include "String.h"
#include "TextStream.h"

#include <cstdlib>
#include <functional>
#include <limits>
#include <memory>
#include <utility>

namespace Kite
{
    class CommandLineOption
    {
    public:
        CommandLineOption(
            StringView name,
            String description = {},
            String valueName = {},
            String defaultValue = {}
        )
            : CommandLineOption(StringList{String(name)}, std::move(description), std::move(valueName), std::move(defaultValue))
        {
        }

        CommandLineOption(
            const StringList& names,
            String description = {},
            String valueName = {},
            String defaultValue = {}
        )
            : m_description(std::move(description)), m_valueName(std::move(valueName))
        {
            for (const auto& n : names)
            {
                const String trimmed = n.trimmed();
                if (!trimmed.isEmpty())
                    m_names.append(trimmed);
            }
            if (!defaultValue.isEmpty())
                m_defaultValues.append(std::move(defaultValue));
        }

        StringList names() const
        {
            return m_names;
        }

        void setDescription(String description)
        {
            m_description = std::move(description);
        }

        String description() const
        {
            return m_description;
        }

        void setValueName(String name)
        {
            m_valueName = std::move(name);
        }

        String valueName() const
        {
            return m_valueName;
        }

        void setDefaultValue(StringView defaultValue)
        {
            m_defaultValues.clear();
            if (!defaultValue.isEmpty())
                m_defaultValues.append(String(defaultValue));
        }

        void setDefaultValues(const StringList& defaultValues)
        {
            m_defaultValues = defaultValues;
        }

        StringList defaultValues() const
        {
            return m_defaultValues;
        }

        CommandLineOption& setRequired(bool required = true) noexcept
        {
            m_required = required;
            return *this;
        }

        bool isRequired() const noexcept
        {
            return m_required;
        }

    private:
        StringList m_names;
        String m_description;
        String m_valueName;
        StringList m_defaultValues;
        bool m_required = false;
    };

    class CommandLineParser
    {
    public:
        enum SingleDashWordOptionMode
        {
            ParseAsCompactedShortOptions = 0,
            ParseAsLongOptions = 1
        };

        CommandLineParser() = default;

        void setSingleDashWordOptionMode(SingleDashWordOptionMode mode) noexcept
        {
            m_singleDashMode = mode;
        }

        void setApplicationDescription(String description)
        {
            m_appDescription = std::move(description);
        }

        String applicationDescription() const
        {
            return m_appDescription;
        }

        bool addOption(const CommandLineOption& option)
        {
            if (option.names().isEmpty())
                return false;
            m_options.push_back(option);
            return true;
        }

        bool addOptions(const List<CommandLineOption>& options)
        {
            bool allOk = true;
            for (const auto& opt : options)
                allOk = addOption(opt) && allOk;
            return allOk;
        }

        CommandLineOption& addOption(const StringList& names, String description, bool& target)
        {
            CommandLineOption opt(names, std::move(description));
            addOption(opt);
            bind(opt, target);
            return m_options.back();
        }

        CommandLineOption& addOption(StringView name, String description, bool& target)
        {
            return addOption(splitOptionNames(name), std::move(description), target);
        }

        CommandLineOption& addOption(
            const StringList& names,
            String description,
            int& target,
            int minVal = std::numeric_limits<int>::min(),
            int maxVal = std::numeric_limits<int>::max(),
            String valueName = {}
        )
        {
            String vName = valueName.isEmpty() ? inferValueName(names) : std::move(valueName);
            CommandLineOption opt(names, std::move(description), std::move(vName));
            addOption(opt);
            bind(opt, target, minVal, maxVal);
            return m_options.back();
        }

        CommandLineOption& addOption(
            StringView name,
            String description,
            int& target,
            int minVal = std::numeric_limits<int>::min(),
            int maxVal = std::numeric_limits<int>::max(),
            String valueName = {}
        )
        {
            return addOption(splitOptionNames(name), std::move(description), target, minVal, maxVal, std::move(valueName));
        }

        CommandLineOption& addOption(
            const StringList& names,
            String description,
            int64& target,
            int64 minVal = std::numeric_limits<int64>::min(),
            int64 maxVal = std::numeric_limits<int64>::max(),
            String valueName = {}
        )
        {
            String vName = valueName.isEmpty() ? inferValueName(names) : std::move(valueName);
            CommandLineOption opt(names, std::move(description), std::move(vName));
            addOption(opt);
            bind(opt, target, minVal, maxVal);
            return m_options.back();
        }

        CommandLineOption& addOption(
            const StringList& names,
            String description,
            double& target,
            double minVal = -std::numeric_limits<double>::infinity(),
            double maxVal = std::numeric_limits<double>::infinity(),
            String valueName = {}
        )
        {
            String vName = valueName.isEmpty() ? inferValueName(names) : std::move(valueName);
            CommandLineOption opt(names, std::move(description), std::move(vName));
            addOption(opt);
            bind(opt, target, minVal, maxVal);
            return m_options.back();
        }

        CommandLineOption& addOption(
            const StringList& names,
            String description,
            String& target,
            String valueName = {}
        )
        {
            String vName = valueName.isEmpty() ? inferValueName(names) : std::move(valueName);
            CommandLineOption opt(names, std::move(description), std::move(vName));
            addOption(opt);
            bind(opt, target);
            return m_options.back();
        }

        CommandLineOption& addOption(
            StringView name,
            String description,
            String& target,
            String valueName = {}
        )
        {
            return addOption(splitOptionNames(name), std::move(description), target, std::move(valueName));
        }

        CommandLineOption& flag(StringView nameSpec, String description = {})
        {
            CommandLineOption opt(splitOptionNames(nameSpec), std::move(description));
            addOption(opt);
            return m_options.back();
        }

        CommandLineOption& option(
            StringView nameSpec,
            String description = {},
            String defaultValue = {},
            String valueName = {}
        )
        {
            const StringList names = splitOptionNames(nameSpec);
            String vName = valueName.isEmpty() ? inferValueName(names) : std::move(valueName);
            CommandLineOption opt(names, std::move(description), std::move(vName), std::move(defaultValue));
            addOption(opt);
            return m_options.back();
        }

        CommandLineOption addHelpOption()
        {
            CommandLineOption opt({"h", "help"}, "Displays help on commandline options.");
            addOption(opt);
            m_hasHelpOption = true;
            return opt;
        }

        CommandLineOption addVersionOption()
        {
            CommandLineOption opt({"v", "version"}, "Displays version information.");
            addOption(opt);
            m_hasVersionOption = true;
            return opt;
        }

        void addPositionalArgument(String name, String description, String syntax = {}, bool required = false)
        {
            String effectiveSyntax = syntax.isEmpty() ? name : std::move(syntax);
            m_positionalDefs.push_back(
                PositionalDef{std::move(name), std::move(description), std::move(effectiveSyntax), required}
            );
        }

        void addRequiredPositionalArgument(String name, String description, String syntax = {})
        {
            addPositionalArgument(std::move(name), std::move(description), std::move(syntax), true);
        }

        void addArg(String name, String description, String& target, String syntax = {})
        {
            const sizetype idx = static_cast<sizetype>(m_positionalDefs.size());
            addPositionalArgument(std::move(name), std::move(description), std::move(syntax), false);
            bindPositional(idx, target);
        }

        void addArg(
            String name,
            String description,
            int& target,
            int minVal = std::numeric_limits<int>::min(),
            int maxVal = std::numeric_limits<int>::max(),
            String syntax = {}
        )
        {
            const sizetype idx = static_cast<sizetype>(m_positionalDefs.size());
            addPositionalArgument(std::move(name), std::move(description), std::move(syntax), false);
            bindPositional(idx, target, minVal, maxVal);
        }

        void addRequiredArg(String name, String description, String& target, String syntax = {})
        {
            const sizetype idx = static_cast<sizetype>(m_positionalDefs.size());
            addPositionalArgument(std::move(name), std::move(description), std::move(syntax), true);
            bindPositional(idx, target);
        }

        void addRequiredArg(
            String name,
            String description,
            int& target,
            int minVal = std::numeric_limits<int>::min(),
            int maxVal = std::numeric_limits<int>::max(),
            String syntax = {}
        )
        {
            const sizetype idx = static_cast<sizetype>(m_positionalDefs.size());
            addPositionalArgument(std::move(name), std::move(description), std::move(syntax), true);
            bindPositional(idx, target, minVal, maxVal);
        }

        void clearPositionalArguments()
        {
            m_positionalDefs.clear();
        }

        void bind(const CommandLineOption& option, bool& target)
        {
            m_bindings.push_back([option, &target](const CommandLineParser& p, String& err) -> bool {
                if (option.valueName().isEmpty())
                {
                    target = p.isSet(option);
                    return true;
                }
                const String val = p.value(option).trimmed().toLower();
                if (val == "1" || val == "true" || val == "yes" || val == "on")
                {
                    target = true;
                    return true;
                }
                if (val == "0" || val == "false" || val == "no" || val == "off")
                {
                    target = false;
                    return true;
                }
                if (!val.isEmpty())
                {
                    err = "Invalid boolean value for '" + formatOptionFlag(option) + "': '" + val + "'.";
                    return false;
                }
                return true;
            });
        }

        void bind(
            const CommandLineOption& option,
            int& target,
            int minVal = std::numeric_limits<int>::min(),
            int maxVal = std::numeric_limits<int>::max()
        )
        {
            m_bindings.push_back([option, &target, minVal, maxVal](const CommandLineParser& p, String& err) -> bool {
                const String raw = p.value(option).trimmed();
                if (raw.isEmpty())
                    return true;
                bool ok = false;
                const int parsed = raw.toInt(&ok);
                if (!ok || parsed < minVal || parsed > maxVal)
                {
                    err = "Invalid integer value for '" + formatOptionFlag(option) + "': '" + raw +
                          "' (expected " + String::number(minVal) + ".." + String::number(maxVal) + ").";
                    return false;
                }
                target = parsed;
                return true;
            });
        }

        void bind(
            const CommandLineOption& option,
            int64& target,
            int64 minVal = std::numeric_limits<int64>::min(),
            int64 maxVal = std::numeric_limits<int64>::max()
        )
        {
            m_bindings.push_back([option, &target, minVal, maxVal](const CommandLineParser& p, String& err) -> bool {
                const String raw = p.value(option).trimmed();
                if (raw.isEmpty())
                    return true;
                bool ok = false;
                const int64 parsed = raw.toLongLong(&ok);
                if (!ok || parsed < minVal || parsed > maxVal)
                {
                    err = "Invalid integer value for '" + formatOptionFlag(option) + "': '" + raw +
                          "' (expected " + String::number(minVal) + ".." + String::number(maxVal) + ").";
                    return false;
                }
                target = parsed;
                return true;
            });
        }

        void bind(
            const CommandLineOption& option,
            double& target,
            double minVal = -std::numeric_limits<double>::infinity(),
            double maxVal = std::numeric_limits<double>::infinity()
        )
        {
            m_bindings.push_back([option, &target, minVal, maxVal](const CommandLineParser& p, String& err) -> bool {
                const String raw = p.value(option).trimmed();
                if (raw.isEmpty())
                    return true;
                bool ok = false;
                const double parsed = raw.toDouble(&ok);
                if (!ok || parsed < minVal || parsed > maxVal)
                {
                    err = "Invalid floating-point value for '" + formatOptionFlag(option) + "': '" + raw + "'.";
                    return false;
                }
                target = parsed;
                return true;
            });
        }

        void bind(const CommandLineOption& option, String& target)
        {
            m_bindings.push_back([option, &target](const CommandLineParser& p, String&) -> bool {
                if (p.isSet(option) || !option.defaultValues().isEmpty())
                    target = p.value(option);
                return true;
            });
        }

        void bindPositional(sizetype index, String& target)
        {
            m_bindings.push_back([index, &target](const CommandLineParser& p, String&) -> bool {
                if (index < p.positionalArguments().size())
                    target = p.positionalArguments().at(index);
                return true;
            });
        }

        void bindPositional(
            sizetype index,
            int& target,
            int minVal = std::numeric_limits<int>::min(),
            int maxVal = std::numeric_limits<int>::max()
        )
        {
            m_bindings.push_back([index, &target, minVal, maxVal](const CommandLineParser& p, String& err) -> bool {
                if (index >= p.positionalArguments().size())
                    return true;
                const String raw = p.positionalArguments().at(index).trimmed();
                bool ok = false;
                const int parsed = raw.toInt(&ok);
                if (!ok || parsed < minVal || parsed > maxVal)
                {
                    err = "Invalid integer positional argument at index " + String::number(index) + ": '" + raw +
                          "' (expected " + String::number(minVal) + ".." + String::number(maxVal) + ").";
                    return false;
                }
                target = parsed;
                return true;
            });
        }

        CommandLineParser& addSubcommand(StringView name, String description = {})
        {
            const String cmdName = name.trimmed().toString();
            for (auto& entry : m_subcommands)
            {
                if (entry.first == cmdName)
                {
                    if (!description.isEmpty())
                        entry.second->setApplicationDescription(std::move(description));
                    return *entry.second;
                }
            }
            auto sub = std::make_shared<CommandLineParser>();
            sub->setSingleDashWordOptionMode(m_singleDashMode);
            if (!description.isEmpty())
                sub->setApplicationDescription(std::move(description));
            if (m_hasHelpOption)
                sub->addHelpOption();
            m_subcommands.emplace_back(cmdName, sub);
            return *sub;
        }

        bool hasSubcommands() const noexcept
        {
            return !m_subcommands.empty();
        }

        String selectedSubcommand() const
        {
            return m_selectedSubcommand;
        }

        CommandLineParser* subcommandParser(StringView name)
        {
            const String cmdName(name);
            for (auto& entry : m_subcommands)
            {
                if (entry.first == cmdName)
                    return entry.second.get();
            }
            return nullptr;
        }

        const CommandLineParser* subcommandParser(StringView name) const
        {
            const String cmdName(name);
            for (const auto& entry : m_subcommands)
            {
                if (entry.first == cmdName)
                    return entry.second.get();
            }
            return nullptr;
        }

        StringList subcommandNames() const
        {
            StringList names;
            for (const auto& entry : m_subcommands)
                names.append(entry.first);
            return names;
        }

        bool parse(int argc, const char* const* argv)
        {
            StringList args;
            if (argc > 0 && argv)
            {
                args.reserve(argc);
                for (int i = 0; i < argc; ++i)
                    args.append(argv[i] ? String(argv[i]) : String());
            }
            return parse(args);
        }

        bool parse(int argc, char* argv[])
        {
            return parse(argc, static_cast<const char* const*>(argv));
        }

        void process(int argc, const char* const* argv)
        {
            StringList args;
            if (argc > 0 && argv)
            {
                args.reserve(argc);
                for (int i = 0; i < argc; ++i)
                    args.append(argv[i] ? String(argv[i]) : String());
            }
            process(args);
        }

        void process(int argc, char* argv[])
        {
            process(argc, static_cast<const char* const*>(argv));
        }

        bool parse(const StringList& arguments)
        {
            m_errorText.clear();
            m_setOptions.clear();
            m_optionValues.clear();
            m_positionalArgs.clear();
            m_unknownOptions.clear();
            m_selectedSubcommand.clear();

            if (!arguments.isEmpty())
                m_programName = arguments.first();
            else
                m_programName = CoreApplication::applicationName();

            bool afterDoubleDash = false;
            for (sizetype i = 1; i < arguments.size(); ++i)
            {
                const String& arg = arguments.at(i);
                if (afterDoubleDash)
                {
                    m_positionalArgs.append(arg);
                    continue;
                }

                if (arg == "--")
                {
                    afterDoubleDash = true;
                    continue;
                }

                if (arg.startsWith("--"))
                {
                    const StringView body = arg.view().sliced(2);
                    const auto eqCut = body.splitOnce('=');
                    const StringView optName = eqCut.first;
                    const int optIdx = findOptionIndex(optName);
                    if (optIdx < 0)
                    {
                        const String optNameStr = optName.toString();
                        m_unknownOptions.append(optNameStr);
                        m_errorText = "Unknown option '" + optNameStr + "'.";
                        return false;
                    }

                    markOptionSet(optIdx);
                    const CommandLineOption& opt = m_options[static_cast<sizetype>(optIdx)];
                    if (!opt.valueName().isEmpty())
                    {
                        if (eqCut)
                        {
                            addOptionValue(optIdx, eqCut.second.toString());
                        }
                        else if (i + 1 < arguments.size())
                        {
                            addOptionValue(optIdx, arguments.at(++i));
                        }
                        else
                        {
                            m_errorText = "Missing value after '" + arg + "'.";
                            return false;
                        }
                    }
                    else if (eqCut)
                    {
                        m_errorText = "Option '" + optName + "' does not take a value.";
                        return false;
                    }
                    continue;
                }

                if (arg.startsWith("-") && arg.size() > 1)
                {
                    const StringView body = arg.view().sliced(1);
                    const auto eqCut = body.splitOnce('=');

                    if (m_singleDashMode == ParseAsLongOptions || body.size() == 1 || (eqCut && eqCut.first.size() == 1))
                    {
                        const StringView optName = eqCut.first;
                        const int optIdx = findOptionIndex(optName);
                        if (optIdx < 0)
                        {
                            const String optNameStr = optName.toString();
                            m_unknownOptions.append(optNameStr);
                            m_errorText = "Unknown option '" + optNameStr + "'.";
                            return false;
                        }

                        markOptionSet(optIdx);
                        const CommandLineOption& opt = m_options[static_cast<sizetype>(optIdx)];
                        if (!opt.valueName().isEmpty())
                        {
                            if (eqCut)
                            {
                                addOptionValue(optIdx, eqCut.second.toString());
                            }
                            else if (i + 1 < arguments.size())
                            {
                                addOptionValue(optIdx, arguments.at(++i));
                            }
                            else
                            {
                                m_errorText = "Missing value after '" + arg + "'.";
                                return false;
                            }
                        }
                        continue;
                    }

                    // Compacted short options: e.g. -dv or -t2000
                    for (sizetype c = 0; c < body.size(); ++c)
                    {
                        const StringView shortName = body.sliced(c, 1);
                        const int optIdx = findOptionIndex(shortName);
                        if (optIdx < 0)
                        {
                            const String shortNameStr = shortName.toString();
                            m_unknownOptions.append(shortNameStr);
                            m_errorText = "Unknown option '" + shortNameStr + "'.";
                            return false;
                        }

                        markOptionSet(optIdx);
                        const CommandLineOption& opt = m_options[static_cast<sizetype>(optIdx)];
                        if (!opt.valueName().isEmpty())
                        {
                            if (c + 1 < body.size())
                            {
                                addOptionValue(optIdx, body.sliced(c + 1).toString());
                            }
                            else if (i + 1 < arguments.size())
                            {
                                addOptionValue(optIdx, arguments.at(++i));
                            }
                            else
                            {
                                m_errorText = "Missing value after '-" + shortName + "'.";
                                return false;
                            }
                            break;
                        }
                    }
                    continue;
                }

                if (!m_subcommands.empty())
                {
                    CommandLineParser* sub = subcommandParser(arg);
                    if (!sub)
                    {
                        m_errorText = "Unknown command '" + arg + "'.";
                        return false;
                    }
                    m_selectedSubcommand = arg;
                    StringList subArgs;
                    subArgs.append(m_programName + " " + arg);
                    for (sizetype j = i + 1; j < arguments.size(); ++j)
                        subArgs.append(arguments.at(j));
                    if (!sub->parse(subArgs))
                    {
                        m_errorText = sub->errorText();
                        m_unknownOptions = sub->unknownOptionNames();
                        return false;
                    }
                    for (const auto& fn : m_bindings)
                    {
                        if (!fn(*this, m_errorText))
                            return false;
                    }
                    return true;
                }

                m_positionalArgs.append(arg);
            }

            const bool helpOrVersionRequested =
                (m_hasHelpOption && isSet("help")) || (m_hasVersionOption && isSet("version"));
            if (!helpOrVersionRequested)
            {
                for (sizetype i = 0; i < m_options.size(); ++i)
                {
                    if (m_options[i].isRequired() && !m_setOptions.contains(static_cast<int>(i)) &&
                        m_options[i].defaultValues().isEmpty())
                    {
                        const String firstName = m_options[i].names().first();
                        const String prefix = (firstName.size() == 1) ? "-" : "--";
                        m_errorText = "Missing required option '" + prefix + firstName + "'.";
                        return false;
                    }
                }
                for (sizetype i = 0; i < m_positionalDefs.size(); ++i)
                {
                    if (m_positionalDefs[i].required && i >= m_positionalArgs.size())
                    {
                        m_errorText = "Missing required argument '" + m_positionalDefs[i].name + "'.";
                        return false;
                    }
                }
                for (const auto& fn : m_bindings)
                {
                    if (!fn(*this, m_errorText))
                        return false;
                }
            }

            return true;
        }

        void process(const StringList& arguments)
        {
            if (!parse(arguments))
            {
                const CommandLineParser* activeSub =
                    m_selectedSubcommand.isEmpty() ? nullptr : subcommandParser(m_selectedSubcommand);
                const String help = activeSub ? activeSub->helpText() : helpText();
                eprintln("{}\n\n{}", m_errorText, help);
                std::exit(1);
            }
            if (!m_selectedSubcommand.isEmpty())
            {
                if (const CommandLineParser* activeSub = subcommandParser(m_selectedSubcommand))
                {
                    if (activeSub->m_hasHelpOption && activeSub->isSet("help"))
                        activeSub->showHelp(0);
                }
            }
            if (m_hasHelpOption && isSet("help"))
                showHelp(0);
            if (m_hasVersionOption && isSet("version"))
                showVersion();
        }

        void process(const CoreApplication& /*app*/)
        {
            process(CoreApplication::arguments());
        }

        String errorText() const
        {
            return m_errorText;
        }

        bool isSet(StringView name) const
        {
            const int idx = findOptionIndex(name);
            return idx >= 0 && std::find(m_setOptions.begin(), m_setOptions.end(), idx) != m_setOptions.end();
        }

        bool isSet(const CommandLineOption& option) const
        {
            for (const auto& name : option.names())
            {
                if (isSet(name))
                    return true;
            }
            return false;
        }

        String value(StringView optionName) const
        {
            const StringList vals = values(optionName);
            return vals.isEmpty() ? String() : vals.last();
        }

        String valueOr(StringView optionName, StringView defaultValue) const
        {
            const String raw = value(optionName);
            return raw.isEmpty() ? String(defaultValue) : raw;
        }

        int intValue(StringView optionName, int defaultValue = 0, bool* ok = nullptr) const
        {
            const String raw = value(optionName).trimmed();
            if (raw.isEmpty())
            {
                if (ok)
                    *ok = true;
                return defaultValue;
            }
            bool parsedOk = false;
            const int parsed = raw.toInt(&parsedOk);
            if (ok)
                *ok = parsedOk;
            return parsedOk ? parsed : defaultValue;
        }

        int64 int64Value(StringView optionName, int64 defaultValue = 0, bool* ok = nullptr) const
        {
            const String raw = value(optionName).trimmed();
            if (raw.isEmpty())
            {
                if (ok)
                    *ok = true;
                return defaultValue;
            }
            bool parsedOk = false;
            const int64 parsed = raw.toLongLong(&parsedOk);
            if (ok)
                *ok = parsedOk;
            return parsedOk ? parsed : defaultValue;
        }

        double doubleValue(StringView optionName, double defaultValue = 0.0, bool* ok = nullptr) const
        {
            const String raw = value(optionName).trimmed();
            if (raw.isEmpty())
            {
                if (ok)
                    *ok = true;
                return defaultValue;
            }
            bool parsedOk = false;
            const double parsed = raw.toDouble(&parsedOk);
            if (ok)
                *ok = parsedOk;
            return parsedOk ? parsed : defaultValue;
        }

        bool boolValue(StringView optionName, bool defaultValue = false, bool* ok = nullptr) const
        {
            const int idx = findOptionIndex(optionName);
            if (idx < 0)
            {
                if (ok)
                    *ok = false;
                return defaultValue;
            }
            if (m_options[static_cast<sizetype>(idx)].valueName().isEmpty())
            {
                if (ok)
                    *ok = true;
                return isSet(optionName);
            }
            const String raw = value(optionName).trimmed().toLower();
            if (raw.isEmpty())
            {
                if (ok)
                    *ok = true;
                return defaultValue;
            }
            if (raw == "1" || raw == "true" || raw == "yes" || raw == "on")
            {
                if (ok)
                    *ok = true;
                return true;
            }
            if (raw == "0" || raw == "false" || raw == "no" || raw == "off")
            {
                if (ok)
                    *ok = true;
                return false;
            }
            if (ok)
                *ok = false;
            return defaultValue;
        }

        String positionalValue(sizetype index, StringView defaultValue = {}) const
        {
            return index < m_positionalArgs.size() ? m_positionalArgs.at(index) : String(defaultValue);
        }

        String value(const CommandLineOption& option) const
        {
            for (const auto& name : option.names())
            {
                const int idx = findOptionIndex(name);
                if (idx >= 0)
                    return valueByIndex(idx);
            }
            return option.defaultValues().isEmpty() ? String() : option.defaultValues().last();
        }

        StringList values(StringView optionName) const
        {
            const int idx = findOptionIndex(optionName);
            if (idx < 0)
                return {};
            return valuesByIndex(idx);
        }

        StringList values(const CommandLineOption& option) const
        {
            for (const auto& name : option.names())
            {
                const int idx = findOptionIndex(name);
                if (idx >= 0)
                    return valuesByIndex(idx);
            }
            return option.defaultValues();
        }

        StringList positionalArguments() const
        {
            return m_positionalArgs;
        }

        StringList unknownOptionNames() const
        {
            return m_unknownOptions;
        }

        StringList optionNames() const
        {
            StringList result;
            for (int idx : m_setOptions)
            {
                if (idx >= 0 && static_cast<sizetype>(idx) < m_options.size())
                    result.append(m_options[static_cast<sizetype>(idx)].names().first());
            }
            return result;
        }

        String helpText() const
        {
            const String prog = m_programName.isEmpty() ? (CoreApplication::applicationName().isEmpty()
                                                               ? String("app")
                                                               : CoreApplication::applicationName())
                                                        : m_programName;

            String out = "Usage: " + prog;
            if (!m_options.empty())
                out += " [options]";
            if (!m_subcommands.empty())
                out += " <command> [command-options]";
            for (const auto& pos : m_positionalDefs)
                out += " " + pos.syntax;
            out += "\n";

            if (!m_appDescription.isEmpty())
                out += m_appDescription + "\n";

            if (!m_subcommands.empty())
            {
                out += "\nCommands:\n";
                for (const auto& entry : m_subcommands)
                {
                    out += "  " + entry.first;
                    if (!entry.second->applicationDescription().isEmpty())
                        out += "  " + entry.second->applicationDescription();
                    out += "\n";
                }
            }

            if (!m_options.empty())
            {
                out += "\nOptions:\n";
                for (const auto& opt : m_options)
                {
                    StringList formattedNames;
                    for (const auto& n : opt.names())
                    {
                        String entry = (n.size() == 1 ? "-" : "--") + n;
                        if (!opt.valueName().isEmpty())
                            entry += " <" + opt.valueName() + ">";
                        formattedNames.append(entry);
                    }
                    out += "  " + formattedNames.join(", ");
                    if (!opt.description().isEmpty())
                        out += "\n      " + opt.description();
                    out += "\n";
                }
            }

            if (!m_positionalDefs.empty())
            {
                out += "\nArguments:\n";
                for (const auto& pos : m_positionalDefs)
                {
                    out += "  " + pos.name;
                    if (!pos.description.isEmpty())
                        out += "  " + pos.description;
                    out += "\n";
                }
            }

            return out;
        }

        [[noreturn]] void showHelp(int exitCode = 0) const
        {
            print("{}", helpText());
            std::exit(exitCode);
        }

        [[noreturn]] void showVersion() const
        {
            const String name = CoreApplication::applicationName().isEmpty() ? m_programName
                                                                             : CoreApplication::applicationName();
            const String ver = CoreApplication::applicationVersion();
            println("{} {}", name, ver);
            std::exit(0);
        }

    private:
        static StringList splitOptionNames(StringView spec)
        {
            StringList result;
            const StringList parts = String(spec).split(',', Kite::SkipEmptyParts);
            for (const auto& part : parts)
            {
                String name = part.trimmed();
                while (name.startsWith('-'))
                    name = name.mid(1);
                if (!name.isEmpty())
                    result.append(std::move(name));
            }
            return result;
        }

        static String inferValueName(const StringList& names)
        {
            String best;
            for (const auto& n : names)
            {
                if (n.size() > best.size())
                    best = n;
            }
            return best.isEmpty() ? String("value") : best;
        }

        struct PositionalDef
        {
            String name;
            String description;
            String syntax;
            bool required = false;
        };

        static String formatOptionFlag(const CommandLineOption& opt)
        {
            const StringList names = opt.names();
            if (names.isEmpty())
                return {};
            const String& first = names.first();
            return (first.size() == 1 ? "-" : "--") + first;
        }

        int findOptionIndex(StringView name) const
        {
            const String nameStr(name);
            for (sizetype i = 0; i < m_options.size(); ++i)
            {
                if (m_options[i].names().contains(nameStr))
                    return static_cast<int>(i);
            }
            return -1;
        }

        void markOptionSet(int idx)
        {
            if (!m_setOptions.contains(idx))
                m_setOptions.append(idx);
        }

        void addOptionValue(int idx, const String& val)
        {
            for (auto& entry : m_optionValues)
            {
                if (entry.first == idx)
                {
                    entry.second.append(val);
                    return;
                }
            }
            m_optionValues.emplace_back(idx, StringList{val});
        }

        StringList valuesByIndex(int idx) const
        {
            for (const auto& entry : m_optionValues)
            {
                if (entry.first == idx)
                    return entry.second;
            }
            if (idx >= 0 && static_cast<sizetype>(idx) < m_options.size())
                return m_options[static_cast<sizetype>(idx)].defaultValues();
            return {};
        }

        String valueByIndex(int idx) const
        {
            const StringList vals = valuesByIndex(idx);
            return vals.isEmpty() ? String() : vals.last();
        }

        List<CommandLineOption> m_options;
        List<PositionalDef> m_positionalDefs;
        List<std::function<bool(const CommandLineParser&, String&)>> m_bindings;
        List<Pair<String, std::shared_ptr<CommandLineParser>>> m_subcommands;
        List<int> m_setOptions;
        List<Pair<int, StringList>> m_optionValues;
        StringList m_positionalArgs;
        StringList m_unknownOptions;
        String m_selectedSubcommand;
        String m_appDescription;
        String m_programName;
        String m_errorText;
        SingleDashWordOptionMode m_singleDashMode = ParseAsCompactedShortOptions;
        bool m_hasHelpOption = false;
        bool m_hasVersionOption = false;
    };
} // namespace Kite
