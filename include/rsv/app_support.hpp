#pragma once

#include <chrono>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace rsv {

/// Minimal `--name value` / `--flag` command line parser.
class Options {
public:
    struct Spec {
        std::string name;
        std::string fallback;  ///< Default value; ignored for flags.
        std::string help;
        bool flag{false};
    };

    /// Prints the help and exits on --help; throws std::invalid_argument on unknown options.
    Options(int argc, char** argv, std::string_view summary, std::vector<Spec> specs);

    [[nodiscard]] const std::string& text(const std::string& name) const;
    [[nodiscard]] long integer(const std::string& name, long low, long high) const;
    [[nodiscard]] double real(const std::string& name, double low, double high) const;
    [[nodiscard]] bool flag(const std::string& name) const { return text(name) == "1"; }

private:
    std::map<std::string, std::string, std::less<>> values_;
};

/// Names of the IPC objects shared by the three processes of one instance.
struct IpcNames {
    explicit IpcNames(const std::string& instance)
        : raw("/rsv-" + instance + "-raw"),
          processed("/rsv-" + instance + "-processed"),
          control("/rsv-" + instance + "-control"),
          alarms("/rsv-" + instance + "-alarms") {}
    std::string raw, processed, control, alarms;
};

/// Blocks SIGINT and SIGTERM. Call it first in main(): threads inherit the mask.
void block_termination_signals();
/// Waits for SIGINT/SIGTERM or for the given time (0 means forever).
void wait_for_termination(std::chrono::seconds limit);

/// Runs `body`, turning exceptions into an error message and exit code 2.
int run_app(std::string_view name, int (*body)(int, char**), int argc, char** argv);

}  // namespace rsv
