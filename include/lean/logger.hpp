#pragma once

#include <iostream>
#include <format>
#include <source_location>
#include <string>

namespace lean {

template <typename... Args>
struct LogContext {
    std::format_string<Args...> fmt;
    std::source_location loc;

    consteval LogContext(const char* format_str, 
                         std::source_location location = std::source_location::current())
        : fmt(format_str), loc(location) {}
};

class Log {
private:
    static std::string extract_basename(const char* filepath) {
        std::string path(filepath);
        auto pos = path.find_last_of("/\\");
        return (pos == std::string::npos) ? path : path.substr(pos + 1);
    }

public:
    template <typename... Args>
    static void info(LogContext<std::type_identity_t<Args>...> ctx, Args&&... args) {
        std::string formatted_msg = std::format(ctx.fmt, std::forward<Args>(args)...);
        std::string basename = extract_basename(ctx.loc.file_name());
        std::string out = "[INFO] [" + basename + ":" + std::to_string(ctx.loc.line()) + "] " + formatted_msg + "\n";
        std::cout << out << std::flush;
    }

    template <typename... Args>
    static void success(LogContext<std::type_identity_t<Args>...> ctx, Args&&... args) {
        std::string formatted_msg = std::format(ctx.fmt, std::forward<Args>(args)...);
        std::string basename = extract_basename(ctx.loc.file_name());
        std::string out = "\033[32m[SUCCESS] [" + basename + ":" + std::to_string(ctx.loc.line()) + "] " + formatted_msg + "\033[0m\n";
        std::cout << out << std::flush;
    }

    template <typename... Args>
    static void warn(LogContext<std::type_identity_t<Args>...> ctx, Args&&... args) {
        std::string formatted_msg = std::format(ctx.fmt, std::forward<Args>(args)...);
        std::string basename = extract_basename(ctx.loc.file_name());
        std::string out = "\033[33m[WARN] [" + basename + ":" + std::to_string(ctx.loc.line()) + "] " + formatted_msg + "\033[0m\n";
        std::cout << out << std::flush;
    }

    template <typename... Args>
    static void error(LogContext<std::type_identity_t<Args>...> ctx, Args&&... args) {
        std::string formatted_msg = std::format(ctx.fmt, std::forward<Args>(args)...);
        std::string basename = extract_basename(ctx.loc.file_name());
        std::string out = "\033[31m[ERROR] [" + basename + ":" + std::to_string(ctx.loc.line()) + "] " + formatted_msg + "\033[0m\n";
        std::cerr << out << std::flush;
    }
};

} // namespace lean
