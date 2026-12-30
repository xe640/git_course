#ifndef DATABASE
#define DATABASE

#include <memory>

#include <mysql.h>

class Database {
private:
    std::unique_ptr<MYSQL, decltype(&mysql_close)> con{nullptr, &mysql_close};
public:
    void initConnection();
};

#endif