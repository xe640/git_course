#include "database.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace {

using mysql_init_function = MYSQL* (STDCALL *)(MYSQL*);
using mysql_options_function = int (STDCALL *)(MYSQL*, enum mysql_option, const void*);
using mysql_real_connect_function = MYSQL* (STDCALL *)(
    MYSQL*, const char*, const char*, const char*, const char*, unsigned int,
    const char*, unsigned long);
using mysql_error_function = const char* (STDCALL *)(MYSQL*);
using mysql_stmt_init_function = MYSQL_STMT* (STDCALL *)(MYSQL*);
using mysql_stmt_prepare_function = int (STDCALL *)(MYSQL_STMT*, const char*, unsigned long);
using mysql_stmt_execute_function = int (STDCALL *)(MYSQL_STMT*);
using mysql_stmt_fetch_function = int (STDCALL *)(MYSQL_STMT*);
using mysql_stmt_fetch_column_function =
    int (STDCALL *)(MYSQL_STMT*, MYSQL_BIND*, unsigned int, unsigned long);
using mysql_stmt_bind_function = my_bool (STDCALL *)(MYSQL_STMT*, MYSQL_BIND*);
using mysql_stmt_error_function = const char* (STDCALL *)(MYSQL_STMT*);

HMODULE mariadb_library = nullptr;
bool mariadb_api_loaded = false;
mysql_init_function mariadb_init = nullptr;
mysql_options_function mariadb_options = nullptr;
mysql_real_connect_function mariadb_real_connect = nullptr;
mysql_error_function mariadb_error = nullptr;
mysql_close_function mariadb_close = nullptr;
mysql_stmt_init_function mariadb_stmt_init = nullptr;
mysql_stmt_prepare_function mariadb_stmt_prepare = nullptr;
mysql_stmt_execute_function mariadb_stmt_execute = nullptr;
mysql_stmt_fetch_function mariadb_stmt_fetch = nullptr;
mysql_stmt_fetch_column_function mariadb_stmt_fetch_column = nullptr;
mysql_stmt_bind_function mariadb_stmt_bind_param = nullptr;
mysql_stmt_bind_function mariadb_stmt_bind_result = nullptr;
mysql_stmt_error_function mariadb_stmt_error = nullptr;
mysql_stmt_close_function mariadb_stmt_close = nullptr;

template <typename Function>
Function load_symbol(const char* name) {
    const FARPROC symbol = GetProcAddress(mariadb_library, name);
    if (!symbol) {
        throw std::runtime_error(std::string("MariaDB client DLL is missing symbol: ") + name);
    }
    return reinterpret_cast<Function>(symbol);
}

bool load_mariadb_client() {
    if (mariadb_api_loaded) {
        return true;
    }
    if (mariadb_library) {
        std::cout << "MariaDB client API was only partially loaded; database initialization skipped."
                  << std::endl;
        return false;
    }

    mariadb_library = LoadLibraryW(L"libmariadb.dll");
    if (!mariadb_library) {
        std::cout << "MariaDB client DLL unavailable; database initialization skipped."
                  << std::endl;
        return false;
    }

    mariadb_init = load_symbol<mysql_init_function>("mysql_init");
    mariadb_options = load_symbol<mysql_options_function>("mysql_options");
    mariadb_real_connect =
        load_symbol<mysql_real_connect_function>("mysql_real_connect");
    mariadb_error = load_symbol<mysql_error_function>("mysql_error");
    mariadb_close = load_symbol<mysql_close_function>("mysql_close");
    mariadb_stmt_init = load_symbol<mysql_stmt_init_function>("mysql_stmt_init");
    mariadb_stmt_prepare = load_symbol<mysql_stmt_prepare_function>("mysql_stmt_prepare");
    mariadb_stmt_execute = load_symbol<mysql_stmt_execute_function>("mysql_stmt_execute");
    mariadb_stmt_fetch = load_symbol<mysql_stmt_fetch_function>("mysql_stmt_fetch");
    mariadb_stmt_fetch_column =
        load_symbol<mysql_stmt_fetch_column_function>("mysql_stmt_fetch_column");
    mariadb_stmt_bind_param =
        load_symbol<mysql_stmt_bind_function>("mysql_stmt_bind_param");
    mariadb_stmt_bind_result =
        load_symbol<mysql_stmt_bind_function>("mysql_stmt_bind_result");
    mariadb_stmt_error = load_symbol<mysql_stmt_error_function>("mysql_stmt_error");
    mariadb_stmt_close = load_symbol<mysql_stmt_close_function>("mysql_stmt_close");
    mariadb_api_loaded = true;
    return true;
}

struct database_config {
    std::string ip;
    std::string username;
    std::string schema;
    std::string password;
    bool date_migration_flag;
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

    std::vector<std::string> requiredKeys;
    requiredKeys.push_back("ip");
    requiredKeys.push_back("username");
    requiredKeys.push_back("schema");
    requiredKeys.push_back("passwd");
    
    for (std::string key : requiredKeys) {
        if (values.find(key) == values.end()) {
            throw std::runtime_error(std::string("Missing database config key: ") + key);
        }
    }
    requiredKeys.push_back("migrate_dates");
    for (const auto& entry : values) {
        bool recognized = false;
        for (std::string key : requiredKeys) {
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
        values["passwd"],
        values["migrate_dates"] == "true"
    };
}

std::pair<std::string, unsigned> parse_database_endpoint(const std::string& endpoint) {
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

mysql_connection Database::con{nullptr, nullptr};
bool Database::init_succesfull = false;
bool Database::feature_flag_date_column = false;

void Database::initConnection() {
    init_succesfull = false;
    feature_flag_date_column = false;
    try {
        if (!load_mariadb_client()) {
            return;
        }

        const database_config config = read_config();
        const auto endpoint = parse_database_endpoint(config.ip);

        mysql_connection connection(mariadb_init(nullptr), mariadb_close);
        if (!connection) {
            throw std::runtime_error("Failed to initialize the MariaDB client connection");
        }
        my_bool enableSsl = 0;
        if (mariadb_options(connection.get(), MYSQL_OPT_SSL_ENFORCE, &enableSsl) != 0) {
            throw std::runtime_error(
                std::string("Failed to make TLS optional: ") + mariadb_error(connection.get()));
        }
        my_bool verifySslServer = 0;
        if (mariadb_options(
                connection.get(), MYSQL_OPT_SSL_VERIFY_SERVER_CERT, &verifySslServer) != 0) {
            throw std::runtime_error(
                std::string("Failed to disable TLS certificate verification: ") +
                mariadb_error(connection.get()));
        }
        if (!mariadb_real_connect(
                connection.get(),
                endpoint.first.c_str(),
                config.username.c_str(),
                config.password.c_str(),
                config.schema.c_str(),
                endpoint.second,
                nullptr,
                0)) {
            throw std::runtime_error(
                std::string("Database connection failed: ") + mariadb_error(connection.get()));
        }

        con = std::move(connection);

        mysql_statement statement = prepareStatement(
            "CREATE TABLE IF NOT EXISTS saves ("
            "name VARCHAR(128) NOT NULL PRIMARY KEY,"
            "data BLOB,"
            "date TIMESTAMP NULL DEFAULT NULL"
            ")");
        if (!statement) {
            return;
        }
        if (!executeStatement(statement.get(), nullptr)) {
            return;
        }

        if (!hasColumn("saves", "name") || !hasColumn("saves", "data")) {
            std::cout << "Database initialization failed: table 'saves' must contain "
                         "both 'name' and 'data' columns."
                      << std::endl;
            return;
        }

        feature_flag_date_column = hasColumn("saves", "date");
        if(feature_flag_date_column && config.date_migration_flag){
            mysql_statement statement = prepareStatement(
                "UPDATE saves SET date = CURRENT_TIMESTAMP"
                "WHERE date IS NULL;");

            if (!statement) {
                std::cout << "Failed to update null dates" << std::endl;
            }
            if (!executeStatement(statement.get(), nullptr)) {
                std::cout << "Failed to update null dates" << std::endl;
            }
        }

        init_succesfull = true;
    } catch (const std::exception& error) {
        std::cout << "Database connection failed; database features are unavailable: "
                  << error.what() << std::endl;
    }
}

bool Database::isAvailable(){
    return init_succesfull;
}

bool Database::hasColumn(const std::string& table, const std::string& column) {
    mysql_statement statement = prepareStatement(
        "SELECT COUNT(*) FROM INFORMATION_SCHEMA.COLUMNS "
        "WHERE TABLE_SCHEMA=DATABASE() AND TABLE_NAME=? AND COLUMN_NAME=?");
    if (!statement) {
        return false;
    }

    std::string boundTable = table;
    std::string boundColumn = column;
    unsigned long tableLength = 0;
    unsigned long columnLength = 0;
    MYSQL_BIND parameters[2]{};
    parameters[0] = initStringBind(boundTable, tableLength);
    parameters[1] = initStringBind(boundColumn, columnLength);

    if (!executeStatement(statement.get(), parameters)) {
        return false;
    }

    unsigned long long matchingColumns = 0;
    MYSQL_BIND result = initLongLongBind(matchingColumns);
    if (mariadb_stmt_bind_result(statement.get(), &result) != 0) {
        printStatementError(statement.get(), "Error binding column-check result");
        return false;
    }

    const int fetchStatus = mariadb_stmt_fetch(statement.get());
    if (fetchStatus != 0) {
        if (fetchStatus != MYSQL_NO_DATA) {
            printStatementError(statement.get(), "Error retrieving column-check result");
        }
        return false;
    }
    return matchingColumns != 0;
}

mysql_statement Database::prepareStatement(const std::string& query) {
    if (!con || !mariadb_api_loaded) {
        std::cout << "Cannot prepare statement: database connection is unavailable."
                  << std::endl;
        return mysql_statement(nullptr, mariadb_stmt_close);
    }

    mysql_statement statement(mariadb_stmt_init(con.get()), mariadb_stmt_close);
    if (!statement) {
        std::cout << "Failed to initialize prepared statement: "
                  << mariadb_error(con.get()) << std::endl;
        return statement;
    }
    if (mariadb_stmt_prepare(
            statement.get(), query.c_str(), static_cast<unsigned long>(query.size())) != 0) {
        printStatementError(statement.get(), "Error preparing statement");
        return mysql_statement(nullptr, mariadb_stmt_close);
    }
    return statement;
}

bool Database::executeStatement(MYSQL_STMT* statement, MYSQL_BIND* parameters) {
    if (!con || !mariadb_api_loaded) {
        std::cout << "Cannot execute statement: database connection is unavailable."
                  << std::endl;
        return false;
    }
    if (!statement) {
        std::cout << "Cannot execute a null prepared statement." << std::endl;
        return false;
    }
    if (parameters && mariadb_stmt_bind_param(statement, parameters) != 0) {
        printStatementError(statement, "Error binding statement parameters");
        return false;
    }
    if (mariadb_stmt_execute(statement) != 0) {
        printStatementError(statement, "Error executing statement");
        return false;
    }
    return true;
}

MYSQL_BIND Database::initStringBind(
    std::string& value,
    unsigned long& length,
    unsigned long resultBufferSize,
    my_bool* isNull,
    my_bool* error) {
    if (resultBufferSize != 0) {
        value.resize(resultBufferSize, '\0');
        length = 0;
    } else {
        if (value.size() > std::numeric_limits<unsigned long>::max()) {
            throw std::length_error("String bind exceeds MariaDB's supported buffer size");
        }
        length = static_cast<unsigned long>(value.size());
    }

    MYSQL_BIND bind{};
    bind.buffer_type = MYSQL_TYPE_STRING;
    bind.buffer = value.empty() ? nullptr : value.data();
    bind.buffer_length = resultBufferSize != 0
        ? resultBufferSize
        : static_cast<unsigned long>(value.size());
    bind.length = &length;
    bind.is_null = isNull;
    bind.error = error;
    return bind;
}

MYSQL_BIND Database::initLongLongBind(long long& value) {
    MYSQL_BIND bind{};
    bind.buffer_type = MYSQL_TYPE_LONGLONG;
    bind.buffer = &value;
    bind.buffer_length = sizeof(value);
    return bind;
}

MYSQL_BIND Database::initLongLongBind(unsigned long long& value) {
    MYSQL_BIND bind{};
    bind.buffer_type = MYSQL_TYPE_LONGLONG;
    bind.buffer = &value;
    bind.buffer_length = sizeof(value);
    bind.is_unsigned = 1;
    return bind;
}

MYSQL_BIND Database::initDateTimeBind(std::time_t value, MYSQL_TIME& storage) {
    const std::tm* localTime = std::localtime(&value);
    if (localTime == nullptr) {
        throw std::invalid_argument("Timestamp cannot be converted to local date/time");
    }

    storage = {};
    storage.year = static_cast<unsigned int>(localTime->tm_year + 1900);
    storage.month = static_cast<unsigned int>(localTime->tm_mon + 1);
    storage.day = static_cast<unsigned int>(localTime->tm_mday);
    storage.hour = static_cast<unsigned int>(localTime->tm_hour);
    storage.minute = static_cast<unsigned int>(localTime->tm_min);
    storage.second = static_cast<unsigned int>(localTime->tm_sec);
    storage.time_type = MYSQL_TIMESTAMP_DATETIME;
    return initDateTimeBind(storage);
}

MYSQL_BIND Database::initDateTimeBind(
    MYSQL_TIME& storage,
    my_bool* isNull,
    my_bool* error) {
    MYSQL_BIND bind{};
    bind.buffer_type = MYSQL_TYPE_DATETIME;
    bind.buffer = &storage;
    bind.buffer_length = sizeof(storage);
    bind.is_null = isNull;
    bind.error = error;
    return bind;
}

std::time_t Database::dateTimeToTimeT(const MYSQL_TIME& value) {
    if (value.time_type != MYSQL_TIMESTAMP_DATETIME &&
        value.time_type != MYSQL_TIMESTAMP_DATE) {
        throw std::invalid_argument("MariaDB value is not a date/time");
    }

    std::tm localTime{};
    localTime.tm_year = static_cast<int>(value.year) - 1900;
    localTime.tm_mon = static_cast<int>(value.month) - 1;
    localTime.tm_mday = static_cast<int>(value.day);
    localTime.tm_hour = static_cast<int>(value.hour);
    localTime.tm_min = static_cast<int>(value.minute);
    localTime.tm_sec = static_cast<int>(value.second);
    localTime.tm_isdst = -1;

    const std::time_t timestamp = std::mktime(&localTime);
    const std::tm* normalizedTime = std::localtime(&timestamp);
    if (normalizedTime == nullptr ||
        normalizedTime->tm_year != static_cast<int>(value.year) - 1900 ||
        normalizedTime->tm_mon != static_cast<int>(value.month) - 1 ||
        normalizedTime->tm_mday != static_cast<int>(value.day) ||
        normalizedTime->tm_hour != static_cast<int>(value.hour) ||
        normalizedTime->tm_min != static_cast<int>(value.minute) ||
        normalizedTime->tm_sec != static_cast<int>(value.second)) {
        throw std::invalid_argument("MariaDB date/time cannot be converted to std::time_t");
    }
    return timestamp;
}

MYSQL_BIND Database::initBlobBind(
    std::vector<uint8_t>& value,
    unsigned long& length,
    my_bool* isNull,
    my_bool* error) {
    if (value.size() > std::numeric_limits<unsigned long>::max()) {
        throw std::length_error("BLOB bind exceeds MariaDB's supported buffer size");
    }
    length = static_cast<unsigned long>(value.size());

    MYSQL_BIND bind{};
    bind.buffer_type = MYSQL_TYPE_BLOB;
    bind.buffer = value.empty() ? nullptr : value.data();
    bind.buffer_length = length;
    bind.length = &length;
    bind.is_null = isNull;
    bind.error = error;
    return bind;
}

MYSQL_BIND Database::initSaveStateBind(
    const save_state& state,
    std::vector<uint8_t>& serialized,
    unsigned long& length) {
    serialized = state.serialize();
    return initBlobBind(serialized, length);
}

void Database::printStatementError(MYSQL_STMT* statement, const std::string& operation) {
    const char* message = statement && mariadb_stmt_error
        ? mariadb_stmt_error(statement)
        : nullptr;
    std::cout << operation << ": "
              << (message && *message ? message : "unknown MariaDB statement error")
              << std::endl;
}

std::vector<std::string> Database::getSavesNameList(std::string* message) {
    std::vector<std::string> saves;
    if (message) {
        message->clear();
    }
    if (!isAvailable()) {
        std::cout << "Cannot retrieve saves: database connection is unavailable."
                  << std::endl;
        if (message) {
            *message = "Database is unavailable";
        }
        return saves;
    }

    mysql_statement statement = feature_flag_date_column
        ? prepareStatement("SELECT name, UNIX_TIMESTAMP(date) FROM saves")
        : prepareStatement("SELECT name FROM saves");
    if (!statement || !executeStatement(statement.get())) {
        if (message) {
            *message = "Could not retrieve save names";
        }
        return saves;
    }

    std::string nameBuffer;
    unsigned long nameLength = 0;
    my_bool nameIsNull = 0;
    my_bool nameTruncated = 0;
    MYSQL_BIND nameResult = initStringBind(
        nameBuffer, nameLength, 256, &nameIsNull, &nameTruncated);
    unsigned long long timestampResult = 0;
    my_bool timeIsNull = 0;
    my_bool timeIsError = 0;
    MYSQL_BIND timestampBind = initLongLongBind(timestampResult);
    timestampBind.is_null = &timeIsNull;
    timestampBind.error = &timeIsError;
    MYSQL_BIND results[] = {nameResult, timestampBind};

    if (mariadb_stmt_bind_result(
            statement.get(), feature_flag_date_column ? results : &nameResult) != 0) {
        printStatementError(statement.get(), "Error binding save results");
        if (message) {
            *message = "Could not read save names";
        }
        return saves;
    }

    for (;;) {
        nameIsNull = 0;
        nameTruncated = 0;
        timeIsNull = 0;
        timeIsError = 0;
        
        const int fetchStatus = mariadb_stmt_fetch(statement.get());
        if (fetchStatus == MYSQL_NO_DATA) {
            break;
        }
        if (fetchStatus != 0 && fetchStatus != MYSQL_DATA_TRUNCATED) {
            printStatementError(statement.get(), "Error retrieving saves");
            if (message) {
                *message = "An error occurred while retrieving save names";
            }
            return saves;
        }
        if (nameIsNull) {
            std::cout << "Skipping save row with a NULL name column."
                      << std::endl;
            if (message) {
                *message = "Some invalid save names were skipped";
            }
            continue;
        }
        if (nameTruncated || nameLength > nameBuffer.size()) {
            std::cout << "Skipping save row with a name longer than 256 bytes."
                      << std::endl;
            if (message) {
                *message = "Some save names exceeded the supported length";
            }
            continue;
        }
        std::string base = std::string(nameBuffer.data(), nameLength);
        if (feature_flag_date_column && !timeIsNull && !timeIsError) {
            const std::time_t date = static_cast<std::time_t>(timestampResult);
            if (const char* formattedDate = std::ctime(&date)) {
                base.append(" | ").append(formattedDate);
            }
        }
        saves.push_back(base);
    }
    if (message && message->empty()) {
        *message = saves.empty() ? "No saves found" : "Save names loaded";
    }
    return saves;
}

save_state* Database::getSaveByName(
    const std::string& name,
    std::string* message) {
    if (!isAvailable()) {
        std::cout << "Cannot retrieve save: database connection is unavailable."
                  << std::endl;
        if (message) {
            *message = "Database is unavailable";
        }
        return nullptr;
    }

    mysql_statement statement =
        prepareStatement("SELECT name, data FROM saves WHERE name =?");

    unsigned long parameterLength = 0;
    std::string boundName = name;
    auto nameBind = initStringBind(boundName, parameterLength);

    if (!statement || !executeStatement(statement.get(), &nameBind)) {
        if (message) {
            *message = "Could not retrieve the requested save";
        }
        return nullptr;
    }

    std::string nameBuffer;
    unsigned long nameLength = 0;
    my_bool nameIsNull = 0;
    my_bool nameTruncated = 0;
    MYSQL_BIND nameResult = initStringBind(
        nameBuffer, nameLength, 256, &nameIsNull, &nameTruncated);
    std::vector<uint8_t> blobPreview(1);
    unsigned long blobLength = 0;
    my_bool blobIsNull = 0;
    my_bool blobTruncated = 0;
    MYSQL_BIND blobResult = initBlobBind(
        blobPreview, blobLength, &blobIsNull, &blobTruncated);
    MYSQL_BIND results[] = {nameResult, blobResult};

    if (mariadb_stmt_bind_result(statement.get(), results) != 0) {
        printStatementError(statement.get(), "Error binding save results");
        if (message) {
            *message = "Could not read the requested save";
        }
        return nullptr;
    }

    constexpr std::size_t maxSerializedSize =
        world_node_blob::HEADER_SIZE +
        static_cast<std::size_t>(TREE_NODE_COUNT) * world_node_blob::ELEMENT_SIZE;
    
    blobIsNull = 0;
    blobTruncated = 0;
    const int fetchStatus = mariadb_stmt_fetch(statement.get());
    if (fetchStatus == MYSQL_NO_DATA) {
        if (message) {
            *message = "Save not found";
        }
        return nullptr;
    }

    if (fetchStatus != 0 && fetchStatus != MYSQL_DATA_TRUNCATED) {
        printStatementError(statement.get(), "Error retrieving saves");
        if (message) {
            *message = "An error occurred while retrieving the save";
        }
        return nullptr;
    }

    if (nameIsNull || blobIsNull) {
        std::cout << "Cannot load save with a NULL name or data column." << std::endl;
        if (message) {
            *message = "The save has missing data";
        }
        return nullptr;
    }

    if (nameTruncated || nameLength > nameBuffer.size()) {
        std::cout << "Cannot load save with a name longer than 256 bytes." << std::endl;
        if (message) {
            *message = "The save name exceeds the supported length";
        }
        return nullptr;
    }

    if (blobLength > maxSerializedSize) {
        std::cout << "Skipping save row with a BLOB larger than the world-node format allows."
                    << std::endl;
        if (message) {
            *message = "Save data exceeds the supported size";
        }
        return nullptr;
    }

    std::vector<uint8_t> serialized(blobLength);
    if (blobLength != 0) {
        unsigned long fetchedBlobLength = 0;
        MYSQL_BIND fullBlobResult = initBlobBind(serialized, fetchedBlobLength);
        if (mariadb_stmt_fetch_column(
                statement.get(), &fullBlobResult, 1, 0) != 0) {
            printStatementError(statement.get(), "Error retrieving save BLOB");
            if (message) {
                *message = "Could not read the save data";
            }
            return nullptr;
        }
        if (fetchedBlobLength != blobLength) {
            std::cout << "Skipping save row with an inconsistent BLOB length."
                        << std::endl;
            if (message) {
                *message = "Save data was incomplete";
            }
            return nullptr;
        }
    }

    try {
        save_record record;
        record.name.assign(nameBuffer.data(), nameLength);
        record.worldState = save_state::deserialize(serialized);
        if (message) {
            *message = "Save loaded";
        }
        return new save_state(std::move(record.worldState));
    } catch (const std::exception& error) {
        std::cout << "Skipping invalid save row: " << error.what() << std::endl;
        if (message) {
            *message = "Save data is invalid";
        }
        return nullptr;
    }
}

void Database::saveToDB(
    std::string name,
    save_state* data,
    std::string* message) {
    std::unique_ptr<save_state> ownedData(data);
    if (message) {
        message->clear();
    }

    const auto fail = [message](const std::string& userMessage) {
        if (message) {
            *message = userMessage;
        }
        std::cout << "Could not save database record: " << userMessage << std::endl;
    };

    if (!isAvailable()) {
        fail("Database is unavailable");
        return;
    }
    if (!ownedData || name.empty()) {
        fail("Save name and data are required");
        return;
    }
    if (name.size() > 128) {
        fail("Save name must not exceed 128 characters");
        return;
    }

    try {
        mysql_statement statement = prepareStatement(
            !feature_flag_date_column?
            "INSERT INTO saves (name, data) VALUES (?, ?) "
            "ON DUPLICATE KEY UPDATE data = VALUES(data);"
            : "INSERT INTO saves (name, data, date) VALUES (?, ?, FROM_UNIXTIME(?)) "
            "ON DUPLICATE KEY UPDATE data = VALUES(data), date = VALUES(date);");
        if (!statement) {
            fail("Could not prepare the save statement");
            return;
        }

        unsigned long nameLength = 0;
        MYSQL_BIND parameters[3]{};
        parameters[0] = initStringBind(name, nameLength);

        std::vector<uint8_t> serialized;
        unsigned long dataLength = 0;
        parameters[1] = initSaveStateBind(*ownedData, serialized, dataLength);
        if (feature_flag_date_column){
            long long timestamp = static_cast<long long>(std::time(nullptr));
            parameters[2] = initLongLongBind(timestamp);
        }

        if (!executeStatement(statement.get(), parameters)) {
            fail("Could not write save data to the database");
            return;
        }

        if (message) {
            *message = "Save stored";
        }
    } catch (const std::exception& error) {
        std::cout << "Could not save database record: " << error.what() << std::endl;
        if (message) {
            *message = "Failed to serialize or store save data";
        }
    }
}

save_state* FileSerializer::loadFile(fs::path fileToLoad, std::string* message){
    if (message == nullptr) {
        return nullptr;
    }
    try {
        if (!fs::exists(fileToLoad) || fileToLoad.extension() != ".ws") {
            throw std::runtime_error("File does not exist or is not a .ws save file");
        }

        std::ifstream file(fileToLoad, std::ifstream::binary | std::ios::in);
        if (!file.is_open()) {
            throw std::runtime_error("Failed reading file");
        }

        constexpr std::size_t maxSerializedSize =
            world_node_blob::HEADER_SIZE +
            static_cast<std::size_t>(TREE_NODE_COUNT) * world_node_blob::ELEMENT_SIZE;
        file.seekg(0, std::ios::end);
        const std::streampos endPosition = file.tellg();
        if (endPosition == std::streampos(-1)) {
            throw std::runtime_error("Failed to determine file size");
        }

        const std::streamoff fileSize = endPosition;
        if (fileSize < 0 || static_cast<unsigned long long>(fileSize) > maxSerializedSize) {
            throw std::runtime_error("Save file has an invalid size");
        }

        std::vector<uint8_t> binary(static_cast<std::size_t>(fileSize));
        file.seekg(0, std::ios::beg);
        if (!binary.empty()) {
            file.read(
                reinterpret_cast<char*>(binary.data()),
                static_cast<std::streamsize>(binary.size()));
            if (!file || file.gcount() != static_cast<std::streamsize>(binary.size())) {
                throw std::runtime_error("Failed reading file");
            }
        }

        save_state loaded = save_state::deserialize(binary);
        *message = "File loaded";
        return new save_state(std::move(loaded));
    } catch (const std::exception& error) {
        *message = error.what();
        return nullptr;
    }
}

void FileSerializer::writeFile(fs::path fileToSave, save_state* data, std::string* message){
    std::unique_ptr<save_state> ownedData(data);
    if (message == nullptr) {
        return;
    }
    message->clear();
    if (!ownedData || !fileToSave.has_filename()) {
        *message = "No file name given or invalid path";
        return;
    }

    fs::path temporaryFile;
    const auto removeTemporaryFile = [&]() {
        std::error_code cleanupError;
        if (!temporaryFile.empty()) {
            fs::remove(temporaryFile, cleanupError);
            if (cleanupError) {
                *message += "; temporary file cleanup failed: " + cleanupError.message();
            }
        }
    };
    try {
        if (fs::is_directory(fileToSave)) {
            throw std::runtime_error("No file name given or invalid path");
        }

        fileToSave.replace_extension(".ws");
        const fs::path target = fs::absolute(fileToSave);
        const fs::path parent = target.parent_path();
        if (!fs::exists(parent) || !fs::is_directory(parent)) {
            throw std::runtime_error("Save directory does not exist");
        }

        const std::vector<uint8_t> serialized = ownedData->serialize();
        if (serialized.empty()) {
            throw std::runtime_error("Serialization produced an empty save");
        }

        temporaryFile = fs::path(target).replace_extension(".wst");

        std::ofstream file(temporaryFile, std::ios::binary | std::ios::out | std::ios::trunc);
        if (!file.is_open()) {
            throw std::runtime_error("Failed to open the temporary save file");
        }

        file.write(
            reinterpret_cast<const char*>(serialized.data()),
            static_cast<std::streamsize>(serialized.size()));
        file.flush();
        if (!file) {
            file.close();
            throw std::runtime_error("Failed to write the temporary save file");
        }
        file.close();
        if (!file) {
            throw std::runtime_error("Failed to close the temporary save file");
        }

        std::error_code renameError;
        fs::rename(temporaryFile, target, renameError);
        if (renameError) {
            throw std::runtime_error(
                "Failed to replace the save file: " + renameError.message());
        }
        *message = "File saved";
        removeTemporaryFile();
    } catch (const std::exception& error) {
        *message = std::string("Failed to save file: ") + error.what();
        removeTemporaryFile();
    }
}