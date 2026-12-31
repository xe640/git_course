#ifndef DATABASE
#define DATABASE

#include <memory>

#include <mysql.h>
#include "scene_types.h"

struct save_record{
    save_state worldState;
    std::string name;
};

class Database {
private:
    static std::unique_ptr<MYSQL, decltype(&mysql_close)> con;
    static bool init_succesfull;
public:
    static void initConnection();
};

#endif