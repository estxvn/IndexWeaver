#pragma once

#include <cstdlib>
#include <iostream>
#include <source_location>
#include <span>
#include <string_view>

namespace omp_index::test {

inline void check(bool passed, std::string_view expression,
    std::source_location location = std::source_location::current())
{
    if (!passed) {
        std::cerr << location.file_name() << ':' << location.line() << ": " << expression << '\n';
        std::exit(EXIT_FAILURE);
    }
}

struct Scenario {
    std::string_view name;
    void (*execute)();
};

inline int run(int argc, char** argv, std::span<const Scenario> scenarios)
{
    if (argc == 1) {
        for (const auto& scenario : scenarios) {
            std::cout << "Running " << scenario.name << std::endl;
            scenario.execute();
        }
        return EXIT_SUCCESS;
    }
    if (argc == 2) {
        for (const auto& scenario : scenarios) {
            if (scenario.name == argv[1]) {
                std::cout << "Running " << scenario.name << std::endl;
                scenario.execute();
                return EXIT_SUCCESS;
            }
        }
    }
    std::cerr << "Usage: " << argv[0] << " [scenario]\nAvailable scenarios:\n";
    for (const auto& scenario : scenarios) {
        std::cerr << "  " << scenario.name << '\n';
    }
    return 2;
}

} // namespace omp_index::test
