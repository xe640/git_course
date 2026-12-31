#include "database.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>

namespace {

struct database_config {
    std::string ip;
    std::string username;
    std::string schema;
    std::string password;
};

std::string trim(const std::string& value) {
    const auto first = std::find_if_not(value.begin(), value.end(), [](unsigned char c) {
        return std::isspace(c) != 0;
    });
    const auto last = std::find_if_not(value.rbegin(), value.rend(), [](unsigned char c) {
        return std::isspace(c) != 0;
    }).base();
    return first < last ? std::string(first, last) : std::string();
}

database_config read_config() {
    const std::array<std::filesystem::path, 2> configPaths = {
        std::filesystem::path("resources") / "db_con.config",
        std::filesystem::path("build") / "resources" / "db_con.config"
    };

    std::ifstream configFile;
    std::filesystem::path selectedPath;
    for (const std::filesystem::path& path : configPaths) {
        configFile.open(path);
        if (configFile) {
            selectedPath = path;
            break;
        }
        configFile.clear();
    }
    if (!configFile) {
        throw std::runtime_error(
            "Could not open resources/db_con.config or build/resources/db_con.config");
    }

    std::unordered_map<std::string, std::string> values;
    std::string line;
    std::size_t lineNumber = 0;
    while (std::getline(configFile, line)) {
        ++lineNumber;
        line = trim(line);
        if (line.empty() || line[0] == '#' || line[0] == ';') {
            continue;
        }

        const std::size_t separator = line.find('>');
        if (separator == std::string::npos) {
            throw std::runtime_error(
                "Malformed database config line " + std::to_string(lineNumber));
        }

        const std::string key = trim(line.substr(0, separator));
        const std::string value = trim(line.substr(separator + 1));
        if (key.empty()) {
            throw std::runtime_error(
                "Empty key in database config line " + std::to_string(lineNumber));
        }
        if (!values.emplace(key, value).second) {
            throw std::runtime_error("Duplicate database config key: " + key);
        }
    }
    if (configFile.bad()) {
        throw std::runtime_error("Failed while reading " + selectedPath.string());
    }

    const std::array<const char*, 4> requiredKeys = {
        "ip", "username", "schema", "passwd"
    };
    for (const char* key : requiredKeys) {
        if (values.find(key) == values.end()) {
            throw std::runtime_error(std::string("Missing database config key: ") + key);
        }
    }
    for (const auto& entry : values) {
        bool recognized = false;
        for (const char* key : requiredKeys) {
            if (entry.first == key) {
                recognized = true;
                break;
            }
        }
        if (!recognized) {
            throw std::runtime_error("Unknown database config key: " + entry.first);
        }
    }

    if (values["ip"].empty() || values["username"].empty() || values["schema"].empty()) {
        throw std::runtime_error("Database config ip, username, and schema must not be empty");
    }

    return {
        values["ip"],
        values["username"],
        values["schema"],
        values["passwd"]
    };
}

std::pair<std::string, unsigned> parse_endpoint(const std::string& endpoint) {
    const std::string prefix = "tcp://";
    if (endpoint.compare(0, prefix.size(), prefix) != 0) {
        throw std::runtime_error("Database config ip must use tcp://host:port");
    }

    const std::string address = endpoint.substr(prefix.size());
    const std::size_t separator = address.rfind(':');
    if (separator == std::string::npos || separator == 0 || separator + 1 == address.size()) {
        throw std::runtime_error("Database config ip must use tcp://host:port");
    }

    const std::string host = address.substr(0, separator);
    const std::string portText = address.substr(separator + 1);
    std::size_t parsedCharacters = 0;
    unsigned long port;
    try {
        port = std::stoul(portText, &parsedCharacters);
    } catch (const std::exception&) {
        throw std::runtime_error("Database config ip contains an invalid port");
    }
    if (parsedCharacters != portText.size() || port == 0 ||
        port > std::numeric_limits<unsigned>::max() || port > 65535) {
        throw std::runtime_error("Database config ip contains an invalid port");
    }

    return {host, static_cast<unsigned>(port)};
}

} // namespace

std::unique_ptr<MYSQL, decltype(&mysql_close)> Database::con = {nullptr, &mysql_close};
bool Database::init_succesfull = false;

void Database::initConnection() {
    init_succesfull = false;
    try {
        const database_config config = read_config();
        const auto endpoint = parse_endpoint(config.ip);

        std::unique_ptr<MYSQL, decltype(&mysql_close)> connection(mysql_init(nullptr), &mysql_close);
        if (!connection) {
            throw std::runtime_error("Failed to initialize the MariaDB client connection");
        }
        my_bool enableSsl = 0;
        if (mysql_options(connection.get(), MYSQL_OPT_SSL_ENFORCE, &enableSsl) != 0) {
            throw std::runtime_error(
                std::string("Failed to make TLS optional: ") + mysql_error(connection.get()));
        }
        my_bool verifySslServer = 0;
        if (mysql_options(connection.get(), MYSQL_OPT_SSL_VERIFY_SERVER_CERT, &verifySslServer) != 0) {
            throw std::runtime_error(
                std::string("Failed to disable TLS certificate verification: ") +
                mysql_error(connection.get()));
        }
        if (!mysql_real_connect(
                connection.get(),
                endpoint.first.c_str(),
                config.username.c_str(),
                config.password.c_str(),
                config.schema.c_str(),
                endpoint.second,
                nullptr,
                0)) {
            throw std::runtime_error(
                std::string("Database connection failed: ") + mysql_error(connection.get()));
        }

        con = std::move(connection);
        init_succesfull = true;
    } catch (std::runtime_error e){
        std::cout << "Database connection failed, saving and reading from db will be unavailable" << std::endl;
    }
}
