#ifndef DATABASE
#define DATABASE

#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include <filesystem>
#include <fstream>
#include <ctime>

#include <mysql.h>
#include "scene_types.h"

namespace fs = std::filesystem;

using mysql_close_function = void (STDCALL *)(MYSQL*);
using mysql_connection = std::unique_ptr<MYSQL, mysql_close_function>;
using mysql_stmt_close_function = my_bool (STDCALL *)(MYSQL_STMT*);
using mysql_statement = std::unique_ptr<MYSQL_STMT, mysql_stmt_close_function>;

struct save_record{
    save_state worldState;
    std::string name;
    std::time_t saveTime;
};

class Database {
private:
    static mysql_connection con;
    static bool init_succesfull;
    static bool hasColumn(const std::string& table, const std::string& column);
    static bool feature_flag_date_column;
public:
    static void initConnection();
    static bool isAvailable();
    static std::vector<std::string> getSavesNameList(std::string* message = nullptr);
    static save_state* getSaveByName(
        const std::string& name,
        std::string* message = nullptr);
    static void saveToDB(
        std::string name,
        save_state* data,
        std::string* message = nullptr);
    static mysql_statement prepareStatement(const std::string& query);
    static bool executeStatement(MYSQL_STMT* statement, MYSQL_BIND* parameters = nullptr);
    static void printStatementError(MYSQL_STMT* statement, const std::string& operation);
    static MYSQL_BIND initStringBind(
        std::string& value,
        unsigned long& length,
        unsigned long resultBufferSize = 0,
        my_bool* isNull = nullptr,
        my_bool* error = nullptr);
    static MYSQL_BIND initLongLongBind(long long& value);
    static MYSQL_BIND initLongLongBind(unsigned long long& value);
    static MYSQL_BIND initDateTimeBind(std::time_t value, MYSQL_TIME& storage);
    static MYSQL_BIND initDateTimeBind(
        MYSQL_TIME& storage,
        my_bool* isNull = nullptr,
        my_bool* error = nullptr);
    static std::time_t dateTimeToTimeT(const MYSQL_TIME& value);
    static MYSQL_BIND initBlobBind(
        std::vector<uint8_t>& value,
        unsigned long& length,
        my_bool* isNull = nullptr,
        my_bool* error = nullptr);
    static MYSQL_BIND initSaveStateBind(
        const save_state& state,
        std::vector<uint8_t>& serialized,
        unsigned long& length);
};

class FileSerializer {
public:
    static save_state* loadFile(fs::path fileToLoad, std::string* message);
    static void writeFile(fs::path fileToSave, save_state* data, std::string* message);
};

#endif