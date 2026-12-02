#include <iostream>
#include <pqxx/pqxx>
#include <cstdlib>

using namespace std;

int main() {
    try {
        const char* connectionString = getenv("DATABASE_URL");

        if (connectionString == nullptr) {
            cerr << "DATABASE_URL not found!" << endl;
            return 1;
        }

        pqxx::connection conn(connectionString);

        cout << "Connected to Neon PostgreSQL!" << endl;

        pqxx::work transaction(conn);

        pqxx::result result = transaction.exec(
            "SELECT current_database(), version();"
        );

        cout << "Database: " << result[0][0].c_str() << endl;
        cout << "PostgreSQL: " << result[0][1].c_str() << endl;

        transaction.commit();

    } catch (const exception& e) {
        cerr << "Connection failed: " << e.what() << endl;
        return 1;
    }

    return 0;
}
