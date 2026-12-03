#ifndef DATABASE_H
#define DATABASE_H

#include <pqxx/pqxx>
#include <string>

extern pqxx::connection* pgDb;

bool initializePostgreSQL();

bool ensurePostgreSQLConnection();

void closeDatabase();

#endif
