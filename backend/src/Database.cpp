#include "Database.h"

#include <cstdlib>
#include <iostream>
#include <stdexcept>

using namespace std;

pqxx::connection* pgDb = nullptr;


// =====================================
// INITIALIZE POSTGRESQL DATABASE
// =====================================

bool initializePostgreSQL() {

    try {

        const char* databaseUrl = getenv("DATABASE_URL");
        if (databaseUrl == nullptr || string(databaseUrl).empty()) {

            cerr << "DATABASE_URL environment variable not found."
                 << endl;

            return false;
        }

        pgDb = new pqxx::connection(databaseUrl);

        if (!pgDb->is_open()) {

            cerr << "Unable to connect to PostgreSQL."
                 << endl;

            delete pgDb;
            pgDb = nullptr;

            return false;
        }

        cout << "Connected to PostgreSQL successfully!"
             << endl;

        return true;

    }
    catch (const exception& e) {

        cerr << "PostgreSQL connection error: "
             << e.what() << endl;

        if (pgDb != nullptr) {

            delete pgDb;
            pgDb = nullptr;
        }

        return false;
    }
}


// =====================================
// CHECK AND RECOVER POSTGRESQL CONNECTION
// =====================================

bool ensurePostgreSQLConnection() {

    try {

        if (pgDb == nullptr || !pgDb->is_open()) {

            closeDatabase();

            return initializePostgreSQL();
        }

        pqxx::nontransaction check(*pgDb);
        check.exec("SELECT 1;");

        return true;

    }
    catch (const exception& e) {

        cerr << "PostgreSQL connection check failed: "
             << e.what() << endl;

        closeDatabase();

        return initializePostgreSQL();
    }
}


// =====================================
// CLOSE POSTGRESQL DATABASE
// =====================================

void closeDatabase() {

    if (pgDb != nullptr) {

        if (pgDb->is_open()) {
            pgDb->close();
        }

        delete pgDb;
        pgDb = nullptr;

        cout << "PostgreSQL connection closed."
             << endl;
    }
}
