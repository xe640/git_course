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

mysql_connection Database::con{nullptr, nullptr};
bool Database::init_succesfull = false;

void Database::initConnection() {
    init_succesfull = false;
    try {
        if (!load_mariadb_client()) {
            return;
        }

        const database_config config = read_config();
        const auto endpoint = parse_endpoint(config.ip);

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
            "data BLOB"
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

std::vector<save_record> Database::getSaves() {
    std::vector<save_record> saves;
    if (!isAvailable()) {
        std::cout << "Cannot retrieve saves: database connection is unavailable."
                  << std::endl;
        return saves;
    }

    mysql_statement statement = prepareStatement("SELECT name, data FROM saves");
    if (!statement || !executeStatement(statement.get())) {
        return saves;
    }

    std::string nameBuffer;
    unsigned long nameLength = 0;
    my_bool nameIsNull = 0;
    my_bool nameTruncated = 0;
    MYSQL_BIND nameResult = initStringBind(
        nameBuffer, nameLength, 128, &nameIsNull, &nameTruncated);

    std::vector<uint8_t> blobPreview(1);
    unsigned long blobLength = 0;
    my_bool blobIsNull = 0;
    my_bool blobTruncated = 0;
    MYSQL_BIND blobResult = initBlobBind(
        blobPreview, blobLength, &blobIsNull, &blobTruncated);
    MYSQL_BIND results[] = {nameResult, blobResult};

    if (mariadb_stmt_bind_result(statement.get(), results) != 0) {
        printStatementError(statement.get(), "Error binding save results");
        return saves;
    }

    constexpr std::size_t maxSerializedSize =
        world_node_blob::HEADER_SIZE +
        static_cast<std::size_t>(TREE_NODE_COUNT) * world_node_blob::ELEMENT_SIZE;
    for (;;) {
        nameIsNull = 0;
        nameTruncated = 0;
        blobIsNull = 0;
        blobTruncated = 0;
        const int fetchStatus = mariadb_stmt_fetch(statement.get());
        if (fetchStatus == MYSQL_NO_DATA) {
            break;
        }
        if (fetchStatus != 0 && fetchStatus != MYSQL_DATA_TRUNCATED) {
            printStatementError(statement.get(), "Error retrieving saves");
            return saves;
        }
        if (nameIsNull || blobIsNull) {
            std::cout << "Skipping save row with a NULL name or data column."
                      << std::endl;
            continue;
        }
        if (nameTruncated || nameLength > nameBuffer.size()) {
            std::cout << "Skipping save row with a name longer than 128 bytes."
                      << std::endl;
            continue;
        }
        if (blobLength > maxSerializedSize) {
            std::cout << "Skipping save row with a BLOB larger than the world-node format allows."
                      << std::endl;
            continue;
        }

        std::vector<uint8_t> serialized(blobLength);
        if (blobLength != 0) {
            unsigned long fetchedBlobLength = 0;
            MYSQL_BIND fullBlobResult = initBlobBind(serialized, fetchedBlobLength);
            if (mariadb_stmt_fetch_column(
                    statement.get(), &fullBlobResult, 1, 0) != 0) {
                printStatementError(statement.get(), "Error retrieving save BLOB");
                return saves;
            }
            if (fetchedBlobLength != blobLength) {
                std::cout << "Skipping save row with an inconsistent BLOB length."
                          << std::endl;
                continue;
            }
        }

        try {
            save_record record;
            record.name.assign(nameBuffer.data(), nameLength);
            record.worldState = save_state::deserialize(serialized);
            saves.push_back(std::move(record));
        } catch (const std::exception& error) {
            std::cout << "Skipping invalid save row: " << error.what() << std::endl;
        }
    }
    return saves;
}

save_state* FileSerializer::loadFile(fs::path fileToLoad, std::string* message){
    if (fs::exists(fileToLoad) && fileToLoad.extension().string() == ".ws"){
        std::ifstream file(fileToLoad, std::ifstream::binary | std::ios::in);
        if (!file.is_open()) {
            *message = "Failed reading file";
            return nullptr;
        }

        constexpr std::size_t maxSerializedSize =
            world_node_blob::HEADER_SIZE +
            static_cast<std::size_t>(TREE_NODE_COUNT) * world_node_blob::ELEMENT_SIZE;
        file.seekg(0, std::ios::end);
        const std::streampos endPosition = file.tellg();
        if (endPosition == std::streampos(-1)) {
            *message = "Failed to determine file size";
            return nullptr;
        }

        const std::streamoff fileSize = endPosition;
        if (fileSize < 0 || static_cast<unsigned long long>(fileSize) > maxSerializedSize) {
            *message = "Save file has an invalid size";
            return nullptr;
        }

        std::vector<uint8_t> binary(static_cast<std::size_t>(fileSize));
        file.seekg(0, std::ios::beg);
        if (!binary.empty()) {
            file.read(
                reinterpret_cast<char*>(binary.data()),
                static_cast<std::streamsize>(binary.size()));
            if (!file || file.gcount() != static_cast<std::streamsize>(binary.size())) {
                *message = "Failed reading file";
                return nullptr;
            }
        }

        try {
            save_state loaded = save_state::deserialize(binary);
            *message = "File loaded";
            return new save_state(std::move(loaded));
        } catch (const std::exception& error) {
            *message = error.what();
            return nullptr;
        }
    } else {
        *message = "File does not exist or is not a .ws save file";
        return nullptr;
    }
}

void FileSerializer::writeFile(fs::path fileToSave, save_state* data, std::string* message){
    std::unique_ptr<save_state> ownedData(data);
    if (message == nullptr) {
        return;
    }
    if (!ownedData || !fileToSave.has_filename()) {
        *message = "No file name given or invalid path";
        return;
    }

    fs::path temporaryDirectory;
    fs::path temporaryFile;
    const auto removeTemporaryFile = [&]() {
        std::error_code cleanupError;
        if (!temporaryFile.empty()) {
            fs::remove(temporaryFile, cleanupError);
            if (cleanupError) {
                *message += "; temporary file cleanup failed: " + cleanupError.message();
            }
        }
        cleanupError.clear();
        if (!temporaryDirectory.empty()) {
            fs::remove(temporaryDirectory, cleanupError);
            if (cleanupError) {
                *message += "; temporary directory cleanup failed: " +
                    cleanupError.message();
            }
        }
    };
    try {
        if (fs::is_directory(fileToSave)) {
            *message = "No file name given or invalid path";
            return;
        }
        fileToSave.replace_extension(".ws");
        const fs::path target = fs::absolute(fileToSave);
        const fs::path parent = target.parent_path();
        if (!fs::exists(parent) || !fs::is_directory(parent)) {
            *message = "Save directory does not exist";
            return;
        }

        const std::vector<uint8_t> serialized = ownedData->serialize();
        if (serialized.empty()) {
            *message = "Serialization produced an empty save";
            return;
        }

        const auto timestamp = std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        for (unsigned int attempt = 0; ; ++attempt) {
            fs::path candidateDirectory = parent / target.filename();
            candidateDirectory += ".tmp-" + std::to_string(timestamp) + "-" +
                std::to_string(attempt);
            if (fs::create_directory(candidateDirectory)) {
                temporaryDirectory = std::move(candidateDirectory);
                break;
            }
            if (attempt == std::numeric_limits<unsigned int>::max()) {
                *message = "Could not create a unique temporary save directory";
                return;
            }
        }
        temporaryFile = temporaryDirectory / target.filename();

        std::ofstream file(temporaryFile, std::ios::binary | std::ios::out | std::ios::trunc);
        if (!file.is_open()) {
            *message = "Failed to open the temporary save file";
            removeTemporaryFile();
            return;
        }

        file.write(
            reinterpret_cast<const char*>(serialized.data()),
            static_cast<std::streamsize>(serialized.size()));
        file.flush();
        if (!file) {
            file.close();
            *message = "Failed to write the temporary save file";
            removeTemporaryFile();
            return;
        }
        file.close();
        if (!file) {
            *message = "Failed to close the temporary save file";
            removeTemporaryFile();
            return;
        }

        std::error_code renameError;
        fs::rename(temporaryFile, target, renameError);
        if (renameError) {
            *message = "Failed to replace the save file: " + renameError.message();
            removeTemporaryFile();
            return;
        }
        *message = "File saved";
        removeTemporaryFile();
    } catch (const std::exception& error) {
        *message = std::string("Failed to save file: ") + error.what();
        removeTemporaryFile();
    }
}