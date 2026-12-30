#include "rsv/app_support.hpp"

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <exception>
#include <stdexcept>

namespace rsv {

Options::Options(int argc, char** argv, std::string_view summary, std::vector<Spec> specs) {
    specs.push_back({"instance", "default", "suffix of the shared object names", false});
    for (const auto& spec : specs) {
        values_[spec.name] = spec.flag ? "0" : spec.fallback;
    }
    for (int i = 1; i < argc; ++i) {
        const std::string_view argument = argv[i];
        if (argument == "--help") {
            std::printf("%.*s\n\nOptions:\n", static_cast<int>(summary.size()), summary.data());
            for (const auto& spec : specs) {
                const std::string left = "--" + spec.name + (spec.flag ? "" : " VALUE");
                const std::string right = spec.flag ? "" : " [" + spec.fallback + "]";
                std::printf("  %-20s %s%s\n", left.c_str(), spec.help.c_str(), right.c_str());
            }
            std::exit(EXIT_SUCCESS);
        }
        const auto* spec = [&]() -> const Spec* {
            for (const auto& candidate : specs) {
                if (argument == "--" + candidate.name) {
                    return &candidate;
                }
            }
            return nullptr;
        }();
        if (spec == nullptr) {
            throw std::invalid_argument("unknown option " + std::string(argument) + ", try --help");
        }
        if (spec->flag) {
            values_[spec->name] = "1";
        } else if (++i < argc) {
            values_[spec->name] = argv[i];
        } else {
            throw std::invalid_argument("--" + spec->name + " needs a value");
        }
    }
}

const std::string& Options::text(const std::string& name) const { return values_.at(name); }

namespace {
template <typename T, typename Parse>
T parse_in_range(const std::string& name, const std::string& text, T low, T high, Parse parse) {
    std::size_t used = 0;
    T value{};
    try {
        value = parse(text, &used);
    } catch (const std::exception&) {
        used = 0;
    }
    if (used == 0 || used != text.size() || !(value >= low && value <= high)) {
        throw std::invalid_argument("--" + name + ": '" + text + "' is not between " +
                                    std::to_string(low) + " and " + std::to_string(high));
    }
    return value;
}
}  // namespace

long Options::integer(const std::string& name, long low, long high) const {
    return parse_in_range(name, text(name), low, high, [](const std::string& s, std::size_t* used) {
        return std::stol(s, used);
    });
}

double Options::real(const std::string& name, double low, double high) const {
    return parse_in_range(name, text(name), low, high, [](const std::string& s, std::size_t* used) {
        return std::stod(s, used);
    });
}

namespace {
sigset_t termination_signals() {
    sigset_t signals;
    sigemptyset(&signals);
    sigaddset(&signals, SIGINT);
    sigaddset(&signals, SIGTERM);
    return signals;
}
}  // namespace

void block_termination_signals() {
    const sigset_t signals = termination_signals();
    pthread_sigmask(SIG_BLOCK, &signals, nullptr);
}

void wait_for_termination(std::chrono::seconds limit) {
    const sigset_t signals = termination_signals();
    if (limit.count() == 0) {
        int received = 0;
        sigwait(&signals, &received);
        return;
    }
    const timespec timeout{.tv_sec = limit.count(), .tv_nsec = 0};
    sigtimedwait(&signals, nullptr, &timeout);
}

int run_app(std::string_view name, int (*body)(int, char**), int argc, char** argv) {
    try {
        return body(argc, argv);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%.*s: %s\n", static_cast<int>(name.size()), name.data(),
                     error.what());
        return 2;
    }
}

}  // namespace rsv
