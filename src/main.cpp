#include "steam_tunnel/application.hpp"
#include "steam_tunnel/cli.hpp"

#include <exception>
#include <iostream>
#include <string>
#include <vector>

int main(const int argc, char* argv[]) {
    try {
        std::vector<std::string> arguments;
        arguments.reserve(static_cast<std::size_t>(argc));
        for (int index = 0; index < argc; ++index) {
            arguments.emplace_back(argv[index]);
        }
        const steam_tunnel::CliOptions options = steam_tunnel::parse_cli(std::move(arguments));
        steam_tunnel::Application application;
        return application.run(options);
    } catch (const steam_tunnel::CliHelp& help) {
        std::cout << help.what();
        return 0;
    } catch (const steam_tunnel::CliError& error) {
        std::cerr << "Command-line error: " << error.what() << '\n';
        return 2;
    } catch (const std::exception& error) {
        std::cerr << "Critical error: " << error.what() << '\n';
        return 1;
    }
}
