#ifndef DATABASE
#define DATABASE

#include <memory>

#include <mysql.h>
#include "scene_types.h"

using mysql_close_function = void (STDCALL *)(MYSQL*);
using mysql_connection = std::unique_ptr<MYSQL, mysql_close_function>;

struct save_record{
    save_state worldState;
    std::string name;
};

class Database {
private:
    static mysql_connection con;
    static bool init_succesfull;
public:
    static void initConnection();
};

#endif