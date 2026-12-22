// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "ByteArray.h"
#include "DateTime.h"
#include "File.h"
#include "String.h"
#include "Thread.h"
#include "Variant.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <concepts>
#include <cstdio>
#include <iomanip>
#include <locale>
#include <memory>
#include <sstream>
#include <type_traits>
#include <utility>

namespace Kite
{
    namespace TextFormatDetail
    {
        inline String stringifyArg(const String& v)
        {
            return v;
        }

        inline String stringifyArg(StringView v)
        {
            return String(v);
        }

        inline String stringifyArg(const char* v)
        {
            return v ? String(v) : String("(null)");
        }

        inline String stringifyArg(char v)
        {
            return String(1, v);
        }

        inline String stringifyArg(bool v)
        {
            return v ? "true" : "false";
        }

        inline String stringifyArg(const ByteArray& v)
        {
            return v.toString();
        }

        inline String stringifyArg(const DateTime& v)
        {
            return v.isValid() ? v.toIsoString() : String("Invalid");
        }

        inline String stringifyArg(const Variant& v)
        {
            return v.toString();
        }

        template <typename T> inline String stringifyArg(const T& v)
        {
            std::ostringstream oss;
            oss.imbue(std::locale::classic());
            oss << v;
            return String(oss.str());
        }

        struct FormatSpec
        {
            char fill = ' ';
            char align = '\0';
            bool altForm = false;
            bool zeroPad = false;
            int width = -1;
            int precision = -1;
            char type = '\0';
        };

        inline FormatSpec parseFormatSpec(StringView spec) noexcept
        {
            FormatSpec out;
            if (spec.startsWith(':'))
                spec = spec.sliced(1);
            if (spec.isEmpty())
                return out;

            sizetype i = 0;
            if (spec.size() >= 2 && (spec[1] == '<' || spec[1] == '>' || spec[1] == '^'))
            {
                out.fill = spec[0];
                out.align = spec[1];
                i = 2;
            }
            else if (spec[0] == '<' || spec[0] == '>' || spec[0] == '^')
            {
                out.align = spec[0];
                i = 1;
            }

            if (i < spec.size() && spec[i] == '#')
            {
                out.altForm = true;
                ++i;
            }

            if (i < spec.size() && spec[i] == '0')
            {
                out.zeroPad = true;
                if (out.align == '\0')
                {
                    out.fill = '0';
                    out.align = '>';
                }
                ++i;
            }

            if (i < spec.size() && std::isdigit(static_cast<unsigned char>(spec[i])))
            {
                int w = 0;
                while (i < spec.size() && std::isdigit(static_cast<unsigned char>(spec[i])))
                {
                    w = w * 10 + (spec[i] - '0');
                    ++i;
                }
                out.width = w;
            }

            if (i < spec.size() && spec[i] == '.')
            {
                ++i;
                int p = 0;
                while (i < spec.size() && std::isdigit(static_cast<unsigned char>(spec[i])))
                {
                    p = p * 10 + (spec[i] - '0');
                    ++i;
                }
                out.precision = p;
            }

            if (i < spec.size())
                out.type = spec[i];

            return out;
        }

        inline String applyAlignment(String text, const FormatSpec& spec, bool defaultRight)
        {
            if (spec.width <= 0 || text.count() >= spec.width)
                return text;

            const sizetype pad = static_cast<sizetype>(spec.width) - text.size();
            const char align = (spec.align != '\0') ? spec.align : (defaultRight ? '>' : '<');

            if (align == '>')
            {
                if (spec.zeroPad && !text.isEmpty() && (text[0] == '-' || text[0] == '+'))
                {
                    const char sign = text[0];
                    return String(1, sign) + String(pad, spec.fill) + text.sliced(1);
                }
                return String(pad, spec.fill) + text;
            }
            if (align == '^')
            {
                const sizetype leftPad = pad / 2;
                const sizetype rightPad = pad - leftPad;
                return String(leftPad, spec.fill) + text + String(rightPad, spec.fill);
            }
            return text + String(pad, spec.fill);
        }

        template <typename T> inline String formatArgWithSpec(const T& v, StringView rawSpec)
        {
            if (rawSpec.isEmpty())
                return stringifyArg(v);

            const FormatSpec spec = parseFormatSpec(rawSpec);
            using RawT = std::remove_cvref_t<T>;

            if constexpr (std::is_floating_point_v<RawT>)
            {
                std::ostringstream oss;
                oss.imbue(std::locale::classic());
                if (spec.type == 'f' || spec.type == 'F')
                    oss << std::fixed;
                else if (spec.type == 'e')
                    oss << std::scientific << std::nouppercase;
                else if (spec.type == 'E')
                    oss << std::scientific << std::uppercase;
                else if (spec.type == 'G')
                    oss << std::uppercase;

                if (spec.precision >= 0)
                    oss << std::setprecision(spec.precision);
                oss << v;
                return applyAlignment(String(oss.str()), spec, true);
            }
            else if constexpr (std::is_integral_v<RawT> && !std::is_same_v<RawT, bool> && !std::is_same_v<RawT, char>)
            {
                if (spec.type == 'b' || spec.type == 'B')
                {
                    using UnsignedT = std::make_unsigned_t<RawT>;
                    UnsignedT u = static_cast<UnsignedT>(v);
                    String bits;
                    do
                    {
                        bits.push_back((u & 1u) ? '1' : '0');
                        u >>= 1u;
                    } while (u != 0);
                    std::reverse(bits.begin(), bits.end());
                    if (spec.altForm)
                        bits.insert(0, spec.type == 'B' ? "0B" : "0b");
                    return applyAlignment(std::move(bits), spec, true);
                }

                std::ostringstream oss;
                oss.imbue(std::locale::classic());
                if (spec.altForm)
                    oss << std::showbase;
                if (spec.type == 'x')
                    oss << std::hex << std::nouppercase;
                else if (spec.type == 'X')
                    oss << std::hex << std::uppercase;
                else if (spec.type == 'o')
                    oss << std::oct;
                oss << v;
                return applyAlignment(String(oss.str()), spec, true);
            }
            else
            {
                String text = stringifyArg(v);
                if (spec.precision >= 0 && text.count() > spec.precision)
                    text.resize(static_cast<sizetype>(spec.precision));
                return applyAlignment(std::move(text), spec, false);
            }
        }

        inline void formatImpl(String& out, StringView fmt, sizetype pos)
        {
            while (pos < fmt.size())
            {
                if (fmt[pos] == '{' && pos + 1 < fmt.size() && fmt[pos + 1] == '{')
                {
                    out.append('{');
                    pos += 2;
                }
                else if (fmt[pos] == '}' && pos + 1 < fmt.size() && fmt[pos + 1] == '}')
                {
                    out.append('}');
                    pos += 2;
                }
                else
                {
                    out.append(fmt[pos]);
                    ++pos;
                }
            }
        }

        template <typename First, typename... Rest>
        inline void formatImpl(String& out, StringView fmt, sizetype pos, const First& first, const Rest&... rest)
        {
            while (pos < fmt.size())
            {
                if (fmt[pos] == '{' && pos + 1 < fmt.size() && fmt[pos + 1] == '{')
                {
                    out.append('{');
                    pos += 2;
                }
                else if (fmt[pos] == '}' && pos + 1 < fmt.size() && fmt[pos + 1] == '}')
                {
                    out.append('}');
                    pos += 2;
                }
                else if (fmt[pos] == '{')
                {
                    const sizetype closePos = fmt.indexOf('}', pos + 1);
                    if (closePos != StringView::npos)
                    {
                        const StringView spec = fmt.sliced(pos + 1, closePos - (pos + 1));
                        out.append(formatArgWithSpec(first, spec));
                        formatImpl(out, fmt, closePos + 1, rest...);
                        return;
                    }
                    out.append(fmt[pos]);
                    ++pos;
                }
                else
                {
                    out.append(fmt[pos]);
                    ++pos;
                }
            }
        }
    } // namespace TextFormatDetail

    template <typename... Args> inline String format(StringView fmt, const Args&... args)
    {
        String out;
        out.reserve(fmt.size() + sizeof...(Args) * 8);
        TextFormatDetail::formatImpl(out, fmt, 0, args...);
        return out;
    }

    template <typename... Args> inline void print(StringView fmt, const Args&... args)
    {
        const String text = format(fmt, args...);
        std::fwrite(text.constData(), 1, text.size(), stdout);
    }

    template <typename... Args> inline void println(StringView fmt, const Args&... args)
    {
        const String text = format(fmt, args...);
        std::fwrite(text.constData(), 1, text.size(), stdout);
        std::fputc('\n', stdout);
        std::fflush(stdout);
    }

    inline void println()
    {
        std::fputc('\n', stdout);
        std::fflush(stdout);
    }

    template <typename... Args> inline void eprint(StringView fmt, const Args&... args)
    {
        const String text = format(fmt, args...);
        std::fwrite(text.constData(), 1, text.size(), stderr);
    }

    template <typename... Args> inline void eprintln(StringView fmt, const Args&... args)
    {
        const String text = format(fmt, args...);
        std::fwrite(text.constData(), 1, text.size(), stderr);
        std::fputc('\n', stderr);
        std::fflush(stderr);
    }

    struct LineTimeout
    {
        int milliseconds = 3000;

        constexpr explicit LineTimeout(int ms) noexcept : milliseconds(ms) {}

        template <typename Rep, typename Period>
        constexpr explicit LineTimeout(std::chrono::duration<Rep, Period> d) noexcept
            : milliseconds(static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(d).count()))
        {
        }
    };

    template <typename T>
    concept TextStreamDevice = requires(T& dev, StringView text) {
        dev.write(text);
    };

    namespace TextStreamDetail
    {
        struct DeviceOps
        {
            virtual ~DeviceOps() = default;
            virtual bool isOpen() const = 0;
            virtual bool atEnd() const = 0;
            virtual void flush() = 0;
            virtual void write(StringView text) = 0;
            virtual TextLine readLine(int timeoutMs, bool& timedOut) = 0;
            virtual String readAll() = 0;
            virtual int getChar() = 0;
        };
    } // namespace TextStreamDetail

    class TextStream
    {
    public:
        static constexpr int UseDefaultTimeout = -2;
        static constexpr int NoTimeout = -1;

        TextStream() = default;

        explicit TextStream(File* device) noexcept : fileDevice(device) {}

        explicit TextStream(File& device) noexcept : fileDevice(&device) {}

        explicit TextStream(String* stringBuffer) noexcept : stringDevice(stringBuffer) {}

        explicit TextStream(String& stringBuffer) noexcept : stringDevice(&stringBuffer) {}

        explicit TextStream(std::FILE* cFile) noexcept : cFileDevice(cFile) {}

        template <TextStreamDevice Device>
            requires(!std::is_same_v<std::remove_cvref_t<Device>, File> &&
                     !std::is_same_v<std::remove_cvref_t<Device>, String> &&
                     !std::is_same_v<std::remove_cvref_t<Device>, TextStream>)
        explicit TextStream(Device& device);

        template <TextStreamDevice Device>
            requires(!std::is_same_v<std::remove_cvref_t<Device>, File> &&
                     !std::is_same_v<std::remove_cvref_t<Device>, String> &&
                     !std::is_same_v<std::remove_cvref_t<Device>, TextStream>)
        explicit TextStream(Device* device);

        template <TextStreamDevice Device>
        static TextStream fromOwnedDevice(std::shared_ptr<Device> ownedDevice);

        static TextStream fromStdin() noexcept { return TextStream(stdin); }
        static TextStream fromStdout() noexcept { return TextStream(stdout); }
        static TextStream fromStderr() noexcept { return TextStream(stderr); }

        bool isOpen() const noexcept
        {
            if (fileDevice)
                return fileDevice->isOpen();
            if (stringDevice || cFileDevice)
                return true;
            return customDevice ? customDevice->isOpen() : false;
        }

        explicit operator bool() const noexcept { return isOpen() && !isCanceled(); }

        void setLineTimeout(int timeoutMs) noexcept { defaultLineTimeoutMs = timeoutMs; }
        void setLineTimeout(LineTimeout timeout) noexcept { defaultLineTimeoutMs = timeout.milliseconds; }
        int lineTimeout() const noexcept { return defaultLineTimeoutMs; }
        bool timedOut() const noexcept { return lastTimedOut; }

        void setCancelToken(CancelToken token) noexcept { cancelTok = std::move(token); }
        CancelToken cancelToken() const noexcept { return cancelTok; }
        bool isCanceled() const noexcept { return cancelTok.isCanceled(); }

        void setDevice(File* device) noexcept
        {
            fileDevice = device;
            stringDevice = nullptr;
            cFileDevice = nullptr;
            customDevice.reset();
            readCursor = 0;
        }

        void setDevice(File& device) noexcept
        {
            setDevice(&device);
        }

        void setString(String* stringBuffer) noexcept
        {
            fileDevice = nullptr;
            stringDevice = stringBuffer;
            cFileDevice = nullptr;
            customDevice.reset();
            readCursor = 0;
        }

        void setString(String& stringBuffer) noexcept
        {
            setString(&stringBuffer);
        }

        void setFile(std::FILE* cFile) noexcept
        {
            fileDevice = nullptr;
            stringDevice = nullptr;
            cFileDevice = cFile;
            customDevice.reset();
            readCursor = 0;
        }

        bool atEnd() const
        {
            if (fileDevice)
                return fileDevice->atEnd();
            if (stringDevice)
                return readCursor >= stringDevice->size();
            if (cFileDevice)
                return std::feof(cFileDevice) != 0;
            if (customDevice)
                return customDevice->atEnd();
            return true;
        }

        void flush()
        {
            if (fileDevice)
                fileDevice->flush();
            else if (cFileDevice)
                std::fflush(cFileDevice);
            else if (customDevice)
                customDevice->flush();
        }

        TextLine readLine(LineTimeout timeout)
        {
            return readLine(timeout.milliseconds);
        }

        TextLine readLine(int timeoutMs = UseDefaultTimeout)
        {
            lastTimedOut = false;
            if (cancelTok.isCanceled())
                return {};
            const int effectiveTimeout = (timeoutMs == UseDefaultTimeout) ? defaultLineTimeoutMs : timeoutMs;

            if (fileDevice)
                return fileDevice->readLine();

            if (stringDevice)
            {
                const StringView view(*stringDevice);
                if (readCursor >= view.size())
                    return {};

                const sizetype nlPos = view.indexOf('\n', readCursor);
                StringView line;
                if (nlPos == StringView::npos)
                {
                    line = view.sliced(readCursor);
                    readCursor = view.size();
                }
                else
                {
                    line = view.sliced(readCursor, nlPos - readCursor);
                    readCursor = nlPos + 1;
                }

                if (!line.isEmpty() && line[line.size() - 1] == '\r')
                    line = line.sliced(0, line.size() - 1);
                return TextLine(String(line), true);
            }

            if (cFileDevice)
            {
                String line;
                int ch = 0;
                bool readAny = false;
                while ((ch = std::fgetc(cFileDevice)) != EOF)
                {
                    readAny = true;
                    if (ch == '\n')
                        break;
                    line.append(static_cast<char>(ch));
                }
                if (!readAny)
                    return {};
                if (!line.isEmpty() && line.endsWith('\r'))
                    line.chop(1);
                return TextLine(std::move(line), true);
            }

            if (customDevice)
                return customDevice->readLine(effectiveTimeout, lastTimedOut);

            return {};
        }

        String readAll()
        {
            if (fileDevice)
                return fileDevice->readAll();

            if (stringDevice)
            {
                const StringView rest = StringView(*stringDevice).sliced(readCursor);
                readCursor = stringDevice->size();
                return String(rest);
            }

            if (cFileDevice)
            {
                String all;
                char buf[4096];
                while (true)
                {
                    const sizetype n = std::fread(buf, 1, sizeof(buf), cFileDevice);
                    if (n > 0)
                        all.append(buf, n);
                    if (n < sizeof(buf))
                        break;
                }
                return all;
            }

            if (customDevice)
                return customDevice->readAll();

            return {};
        }

        template <typename... Args>
        TextStream& print(StringView fmt, const Args&... args)
        {
            writeRaw(format(fmt, args...));
            return *this;
        }

        template <typename... Args>
        TextStream& println(StringView fmt, const Args&... args)
        {
            writeRaw(format(fmt, args...));
            writeRaw("\n");
            return *this;
        }

        TextStream& println()
        {
            writeRaw("\n");
            return *this;
        }

        struct EndSentinel
        {
        };

        template <bool AsView>
        class BasicLineIterator
        {
        public:
            using value_type = std::conditional_t<AsView, StringView, String>;
            using difference_type = int64;

            BasicLineIterator() = default;

            explicit BasicLineIterator(TextStream* src, int timeoutMs = UseDefaultTimeout)
                : stream(src), lineTimeoutMs(timeoutMs)
            {
                advance();
            }

            decltype(auto) operator*() const noexcept
            {
                if constexpr (AsView)
                    return currentLine.view();
                else
                    return static_cast<const String&>(currentLine);
            }

            BasicLineIterator& operator++()
            {
                advance();
                return *this;
            }

            void operator++(int)
            {
                advance();
            }

            bool operator!=(EndSentinel) const noexcept
            {
                return active;
            }

            bool operator==(EndSentinel) const noexcept
            {
                return !active;
            }

        private:
            void advance()
            {
                if (!stream || !stream->isOpen() || stream->isCanceled() || stream->atEnd())
                {
                    active = false;
                    stream = nullptr;
                    return;
                }
                currentLine = stream->readLine(lineTimeoutMs);
                if (!currentLine)
                {
                    active = false;
                    stream = nullptr;
                    return;
                }
                active = true;
            }

            TextStream* stream = nullptr;
            TextLine currentLine;
            int lineTimeoutMs = UseDefaultTimeout;
            bool active = false;
        };

        using LineIterator = BasicLineIterator<false>;
        using LineViewIterator = BasicLineIterator<true>;

        template <bool AsView, bool Owning>
        class BasicLineRange
        {
        public:
            explicit BasicLineRange(TextStream* src, int timeoutMs = UseDefaultTimeout) noexcept
                requires(!Owning)
                : stream(src), lineTimeoutMs(timeoutMs)
            {
            }

            using OwnsLineBuffer = void;

            explicit BasicLineRange(TextStream&& src, int timeoutMs = UseDefaultTimeout) noexcept
                requires(Owning)
                : ownedStream(std::move(src)), lineTimeoutMs(timeoutMs)
            {
            }

            BasicLineIterator<AsView> begin()
            {
                if constexpr (Owning)
                    return BasicLineIterator<AsView>(&ownedStream, lineTimeoutMs);
                else
                    return BasicLineIterator<AsView>(stream, lineTimeoutMs);
            }

            EndSentinel end() const noexcept { return {}; }

            template <typename Pred>
                requires std::predicate<Pred, StringView> && AsView
            auto where(Pred pred) &&
            {
                return Detail::makeTextViewPipe(std::move(*this), std::move(pred));
            }

            template <typename Pred>
                requires std::predicate<Pred, StringView> && AsView && (!Owning)
            auto where(Pred pred) const&
            {
                return Detail::makeTextViewPipe(*this, std::move(pred));
            }

            auto trimmed() &&
                requires AsView
            {
                return Detail::TextViewPipe<BasicLineRange, Detail::AllTextPassPred, true>(
                    std::move(*this), Detail::AllTextPassPred{}
                );
            }

            auto trimmed() const&
                requires AsView && (!Owning)
            {
                return Detail::TextViewPipe<BasicLineRange, Detail::AllTextPassPred, true>(
                    *this, Detail::AllTextPassPred{}
                );
            }

            auto limit(sizetype maxCount) &&
                requires AsView
            {
                return Detail::TextViewPipe<BasicLineRange, Detail::AllTextPassPred, false>(
                    std::move(*this), Detail::AllTextPassPred{}, maxCount
                );
            }

            auto limit(sizetype maxCount) const&
                requires AsView && (!Owning)
            {
                return Detail::TextViewPipe<BasicLineRange, Detail::AllTextPassPred, false>(
                    *this, Detail::AllTextPassPred{}, maxCount
                );
            }

            auto first(sizetype maxCount) &&
                requires AsView
            {
                return std::move(*this).limit(maxCount);
            }

            auto first(sizetype maxCount) const&
                requires AsView && (!Owning)
            {
                return limit(maxCount);
            }

            template <typename WhilePred>
                requires std::predicate<WhilePred, StringView> && AsView
            auto takeWhile(WhilePred whilePred) &&
            {
                return Detail::makeTakeWhilePipe(std::move(*this), std::move(whilePred));
            }

            template <typename WhilePred>
                requires std::predicate<WhilePred, StringView> && AsView && (!Owning)
            auto takeWhile(WhilePred whilePred) const&
            {
                return Detail::makeTakeWhilePipe(*this, std::move(whilePred));
            }

            template <typename SkipPred>
                requires std::predicate<SkipPred, StringView> && AsView
            auto skipWhile(SkipPred skipPred) &&
            {
                return Detail::makeSkipWhilePipe(std::move(*this), std::move(skipPred));
            }

            template <typename SkipPred>
                requires std::predicate<SkipPred, StringView> && AsView && (!Owning)
            auto skipWhile(SkipPred skipPred) const&
            {
                return Detail::makeSkipWhilePipe(*this, std::move(skipPred));
            }

        private:
            std::conditional_t<Owning, TextStream, TextStream*> ownedStream{};
            TextStream* stream = nullptr;
            int lineTimeoutMs = UseDefaultTimeout;
        };

        using LineRange = BasicLineRange<false, false>;
        using OwnedLineRange = BasicLineRange<false, true>;
        using LineViewRange = BasicLineRange<true, false>;
        using OwnedLineViewRange = BasicLineRange<true, true>;

        LineIterator begin() { return LineIterator(this); }
        EndSentinel end() const noexcept { return {}; }
        LineRange lines(int timeoutMs = UseDefaultTimeout) & noexcept { return LineRange(this, timeoutMs); }
        LineRange lines(LineTimeout timeout) & noexcept { return LineRange(this, timeout.milliseconds); }
        OwnedLineRange lines(int timeoutMs = UseDefaultTimeout) && noexcept
        {
            return OwnedLineRange(std::move(*this), timeoutMs);
        }
        OwnedLineRange lines(LineTimeout timeout) && noexcept
        {
            return OwnedLineRange(std::move(*this), timeout.milliseconds);
        }
        LineViewRange lineViews(int timeoutMs = UseDefaultTimeout) & noexcept { return LineViewRange(this, timeoutMs); }
        LineViewRange lineViews(LineTimeout timeout) & noexcept { return LineViewRange(this, timeout.milliseconds); }
        OwnedLineViewRange lineViews(int timeoutMs = UseDefaultTimeout) && noexcept
        {
            return OwnedLineViewRange(std::move(*this), timeoutMs);
        }
        OwnedLineViewRange lineViews(LineTimeout timeout) && noexcept
        {
            return OwnedLineViewRange(std::move(*this), timeout.milliseconds);
        }

        TextStream& operator<<(TextStream& (*manip)(TextStream&))
        {
            return manip(*this);
        }

        template <typename T> TextStream& operator<<(const T& value)
        {
            writeRaw(TextFormatDetail::stringifyArg(value));
            return *this;
        }

        TextStream& operator>>(String& word)
        {
            word = readToken();
            return *this;
        }

        TextStream& operator>>(int& outVal)
        {
            const String tok = readToken();
            bool ok = false;
            const int parsed = tok.toInt(&ok);
            if (ok)
                outVal = parsed;
            return *this;
        }

        TextStream& operator>>(double& outVal)
        {
            const String tok = readToken();
            double parsed = 0.0;
            if (tok.toDouble(parsed))
                outVal = parsed;
            return *this;
        }

    private:
        void writeRaw(StringView text)
        {
            if (text.isEmpty())
                return;

            if (fileDevice)
            {
                fileDevice->write(text);
            }
            else if (stringDevice)
            {
                stringDevice->append(text);
            }
            else if (cFileDevice)
            {
                std::fwrite(text.data(), 1, text.size(), cFileDevice);
            }
            else if (customDevice)
            {
                customDevice->write(text);
            }
        }

        int getChar()
        {
            if (fileDevice)
            {
                const String ch = fileDevice->read(1);
                return ch.isEmpty() ? EOF : static_cast<unsigned char>(ch.view()[0]);
            }
            if (stringDevice)
            {
                if (readCursor >= stringDevice->size())
                    return EOF;
                return static_cast<unsigned char>(stringDevice->view()[readCursor++]);
            }
            if (cFileDevice)
            {
                return std::fgetc(cFileDevice);
            }
            if (customDevice)
            {
                return customDevice->getChar();
            }
            return EOF;
        }

        String readToken()
        {
            String tok;
            int ch = 0;
            while ((ch = getChar()) != EOF)
            {
                if (ch != ' ' && ch != '\t' && ch != '\n' && ch != '\r')
                {
                    tok.append(static_cast<char>(ch));
                    break;
                }
            }
            while ((ch = getChar()) != EOF)
            {
                if (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r')
                    break;
                tok.append(static_cast<char>(ch));
            }
            return tok;
        }

        File* fileDevice = nullptr;
        String* stringDevice = nullptr;
        std::FILE* cFileDevice = nullptr;
        std::shared_ptr<TextStreamDetail::DeviceOps> customDevice;
        sizetype readCursor = 0;
        int defaultLineTimeoutMs = 3000;
        bool lastTimedOut = false;
        CancelToken cancelTok = CancelToken::none();
    };

    namespace TextStreamDetail
    {
        template <typename DevPtr>
        class DeviceAdapter final : public DeviceOps
        {
        public:
            explicit DeviceAdapter(DevPtr ptr) : dev(std::move(ptr)) {}
            ~DeviceAdapter() override { if (dev) flush(); }

            bool isOpen() const override
            {
                if (!dev) return false;
                if constexpr (requires { dev->isOpen(); }) return dev->isOpen();
                else if constexpr (requires { dev->state(); }) return dev->state() != 0;
                else return true;
            }

            bool atEnd() const override
            {
                if (!dev) return true;
                if constexpr (requires { dev->atEnd(); }) return dev->atEnd();
                else if constexpr (requires { dev->bytesAvailable(); dev->state(); })
                    return dev->bytesAvailable() <= 0 && dev->state() == 0;
                else if constexpr (requires { dev->bytesAvailable(); })
                    return dev->bytesAvailable() <= 0;
                else if constexpr (requires { dev->readAllStandardOutput(); dev->state(); })
                    return pendingPos >= pendingBuf.size() && dev->state() == 0;
                else return true;
            }

            void flush() override
            {
                if (!dev) return;
                if constexpr (requires { dev->flush(); }) dev->flush();
                else if constexpr (requires { dev->waitForBytesWritten(1000); }) dev->waitForBytesWritten(1000);
            }

            void write(StringView text) override
            {
                if (dev && !text.isEmpty()) dev->write(text);
            }

            TextLine readLine(int timeoutMs, bool& timedOut) override
            {
                timedOut = false;
                if (!dev) return {};
                if constexpr (requires { dev->readLine(sizetype(8192), timeoutMs); })
                {
                    auto raw = dev->readLine(sizetype(8192), timeoutMs);
                    if constexpr (requires { dev->error(); })
                    {
                        if (static_cast<int>(dev->error()) == 5)
                            timedOut = true;
                    }
                    if (raw.isEmpty())
                        return {};
                    String line = raw.toString();
                    while (!line.isEmpty() && (line.endsWith('\n') || line.endsWith('\r')))
                        line.chop(1);
                    return TextLine(std::move(line), true);
                }
                else if constexpr (requires { dev->readLine(); })
                {
                    auto raw = dev->readLine();
                    if constexpr (std::is_same_v<decltype(raw), TextLine>) return raw;
                    else if constexpr (std::is_same_v<decltype(raw), String>) return TextLine(std::move(raw), !atEnd());
                    else
                    {
                        if (raw.isEmpty())
                            return {};
                        String line = raw.toString();
                        while (!line.isEmpty() && (line.endsWith('\n') || line.endsWith('\r')))
                            line.chop(1);
                        return TextLine(std::move(line), true);
                    }
                }
                else if constexpr (requires { dev->read(1, timeoutMs); })
                {
                    String line;
                    bool readAny = false;
                    ElapsedTimer timer;
                    timer.start();
                    while (true)
                    {
                        const int rem = timeoutMs < 0 ? -1 : static_cast<int>(std::max<int64>(0, timeoutMs - timer.elapsed()));
                        if (timeoutMs >= 0 && rem == 0 && readAny)
                        {
                            timedOut = true;
                            break;
                        }
                        const auto chunk = dev->read(1, rem);
                        if (chunk.isEmpty())
                        {
                            if (timeoutMs >= 0 && timer.elapsed() >= timeoutMs && isOpen())
                                timedOut = true;
                            break;
                        }
                        readAny = true;
                        const char ch = chunk.view()[0];
                        if (ch == '\n')
                            break;
                        line.append(ch);
                    }
                    if (!readAny || timedOut)
                        return {};
                    if (!line.isEmpty() && line.endsWith('\r'))
                        line.chop(1);
                    return TextLine(std::move(line), true);
                }
                else
                {
                    String line;
                    int ch = 0;
                    bool readAny = false;
                    while ((ch = getChar()) != EOF)
                    {
                        readAny = true;
                        if (ch == '\n') break;
                        line.append(static_cast<char>(ch));
                    }
                    if (!readAny)
                        return {};
                    if (!line.isEmpty() && line.endsWith('\r'))
                        line.chop(1);
                    return TextLine(std::move(line), true);
                }
            }

            String readAll() override
            {
                if (!dev) return {};
                if constexpr (requires { dev->readAll(); })
                {
                    auto raw = dev->readAll();
                    if constexpr (std::is_same_v<decltype(raw), String>) return raw;
                    else return raw.toString();
                }
                else if constexpr (requires { dev->readAllStandardOutput(); })
                {
                    return dev->readAllStandardOutput().toString();
                }
                else
                {
                    return {};
                }
            }

            int getChar() override
            {
                if (!dev) return EOF;
                if constexpr (requires { dev->read(1); })
                {
                    const auto chunk = dev->read(1);
                    if (chunk.isEmpty()) return EOF;
                    return static_cast<unsigned char>(chunk.view()[0]);
                }
                else if constexpr (requires { dev->readAllStandardOutput(); })
                {
                    while (pendingPos >= pendingBuf.size())
                    {
                        pendingBuf = dev->readAllStandardOutput();
                        pendingPos = 0;
                        if (!pendingBuf.isEmpty())
                            break;
                        if constexpr (requires { dev->state(); dev->waitForFinished(10); })
                        {
                            if (dev->state() == 0)
                                return EOF;
                            dev->waitForFinished(10);
                        }
                        else
                        {
                            return EOF;
                        }
                    }
                    return static_cast<unsigned char>(pendingBuf.view()[pendingPos++]);
                }
                else
                {
                    return EOF;
                }
            }

        private:
            DevPtr dev;
            ByteArray pendingBuf;
            sizetype pendingPos = 0;
        };
    } // namespace TextStreamDetail

    template <TextStreamDevice Device>
        requires(!std::is_same_v<std::remove_cvref_t<Device>, File> &&
                 !std::is_same_v<std::remove_cvref_t<Device>, String> &&
                 !std::is_same_v<std::remove_cvref_t<Device>, TextStream>)
    inline TextStream::TextStream(Device& device)
        : customDevice(std::make_shared<TextStreamDetail::DeviceAdapter<Device*>>(&device))
    {
    }

    template <TextStreamDevice Device>
        requires(!std::is_same_v<std::remove_cvref_t<Device>, File> &&
                 !std::is_same_v<std::remove_cvref_t<Device>, String> &&
                 !std::is_same_v<std::remove_cvref_t<Device>, TextStream>)
    inline TextStream::TextStream(Device* device)
        : customDevice(device ? std::make_shared<TextStreamDetail::DeviceAdapter<Device*>>(device) : nullptr)
    {
    }

    template <TextStreamDevice Device>
    inline TextStream TextStream::fromOwnedDevice(std::shared_ptr<Device> ownedDevice)
    {
        TextStream stream;
        if (ownedDevice)
            stream.customDevice = std::make_shared<TextStreamDetail::DeviceAdapter<std::shared_ptr<Device>>>(std::move(ownedDevice));
        return stream;
    }

    inline TextStream& flush(TextStream& stream)
    {
        stream.flush();
        return stream;
    }

    inline TextStream& endl(TextStream& stream)
    {
        stream << '\n';
        stream.flush();
        return stream;
    }

    inline TextStream File::readStream(StringView path)
    {
        auto owned = std::make_shared<File>(path);
        if (!owned->open(ReadOnly))
            return {};
        return TextStream::fromOwnedDevice(std::move(owned));
    }

    inline TextStream File::writeStream(StringView path)
    {
        auto owned = std::make_shared<File>(path);
        if (!owned->open(WriteOnly))
            return {};
        return TextStream::fromOwnedDevice(std::move(owned));
    }

    inline TextStream File::appendStream(StringView path)
    {
        auto owned = std::make_shared<File>(path);
        if (!owned->open(Append))
            return {};
        return TextStream::fromOwnedDevice(std::move(owned));
    }
} // namespace Kite
