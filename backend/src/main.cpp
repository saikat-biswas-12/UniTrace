
#include <iostream>
#include <string>
#include <mutex>
#include <fstream>
#include <filesystem>
#include <algorithm>
#include <stdexcept>
#include <ctime>

#include <httplib.h>
#include <nlohmann/json.hpp>
#include <sqlite3.h>
#include <sodium.h>

using namespace std;
using json = nlohmann::json;

namespace fs = std::filesystem;

// =====================================
// GLOBAL VARIABLES
// =====================================

sqlite3* db = nullptr;
mutex dbMutex;

const string DATABASE_PATH = "backend/database/unitrace.db";
const string UPLOAD_DIRECTORY = "backend/uploads";

// =====================================
// AUTHENTICATION SECURITY HELPERS
// =====================================

// Hash password using Argon2id
string hashPassword(const string& password) {

    char hashedPassword[crypto_pwhash_STRBYTES];

    if (crypto_pwhash_str(
            hashedPassword,
            password.c_str(),
            password.length(),
            crypto_pwhash_OPSLIMIT_INTERACTIVE,
            crypto_pwhash_MEMLIMIT_INTERACTIVE
        ) != 0) {

        throw runtime_error("Password hashing failed.");
    }

    return string(hashedPassword);
}


// Verify password
bool verifyPassword(
    const string& password,
    const string& storedHash
) {

    return crypto_pwhash_str_verify(
        storedHash.c_str(),
        password.c_str(),
        password.length()
    ) == 0;
}


// Generate secure random session token
string generateSessionToken() {

    unsigned char randomToken[32];
    char tokenHex[65];

    randombytes_buf(randomToken, sizeof(randomToken));

    sodium_bin2hex(
        tokenHex,
        sizeof(tokenHex),
        randomToken,
        sizeof(randomToken)
    );

    return string(tokenHex);
}


// Hash session token
string hashSessionToken(const string& token) {

    unsigned char tokenHash[crypto_generichash_BYTES];

    char hashHex[crypto_generichash_BYTES * 2 + 1];

    crypto_generichash(
        tokenHash,
        sizeof(tokenHash),
        reinterpret_cast<const unsigned char*>(token.data()),
        token.size(),
        nullptr,
        0
    );

    sodium_bin2hex(
        hashHex,
        sizeof(hashHex),
        tokenHash,
        sizeof(tokenHash)
    );

    return string(hashHex);
}

// =====================================
// SEND JSON ERROR
// =====================================

void sendError(httplib::Response& res, int status,
               const string& message) {
    json response;
    response["success"] = false;
    response["message"] = message;

    res.status = status;
    res.set_content(response.dump(), "application/json");
}

// =====================================
// DATABASE COLUMN CHECK
// =====================================

bool addImageColumn() {
    sqlite3_stmt* stmt = nullptr;

    const char* checkSQL = "PRAGMA table_info(reports);";

    if (sqlite3_prepare_v2(db, checkSQL, -1, &stmt, nullptr) != SQLITE_OK) {
        cerr << "Failed to check database columns: "
             << sqlite3_errmsg(db) << endl;
        return false;
    }

    bool columnExists = false;

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const unsigned char* columnName = sqlite3_column_text(stmt, 1);

        if (columnName &&
            string(reinterpret_cast<const char*>(columnName)) == "image_path") {
            columnExists = true;
            break;
        }
    }

    sqlite3_finalize(stmt);

    if (!columnExists) {
        const char* alterSQL =
            "ALTER TABLE reports ADD COLUMN image_path TEXT;";

        if (sqlite3_exec(db, alterSQL, nullptr, nullptr, nullptr) != SQLITE_OK) {
            cerr << "Failed to add image_path column: "
                 << sqlite3_errmsg(db) << endl;
            return false;
        }

        cout << "image_path column added successfully!" << endl;
    }

    return true;
}
bool addContactColumn() {
    sqlite3_stmt* stmt = nullptr;

    const char* checkSQL = "PRAGMA table_info(reports);";

    if (sqlite3_prepare_v2(db, checkSQL, -1, &stmt, nullptr) != SQLITE_OK) {
        cerr << "Failed to check database columns: "
             << sqlite3_errmsg(db) << endl;
        return false;
    }

    bool columnExists = false;

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const unsigned char* columnName = sqlite3_column_text(stmt, 1);

        if (columnName &&
            string(reinterpret_cast<const char*>(columnName)) == "contact") {
            columnExists = true;
            break;
        }
    }

    sqlite3_finalize(stmt);

    if (!columnExists) {
        const char* alterSQL =
            "ALTER TABLE reports ADD COLUMN contact TEXT;";

        if (sqlite3_exec(db, alterSQL, nullptr, nullptr, nullptr) != SQLITE_OK) {
            cerr << "Failed to add contact column: "
                 << sqlite3_errmsg(db) << endl;
            return false;
        }

        cout << "contact column added successfully!" << endl;
    }

    return true;
}
// =====================================
// INITIALIZE DATABASE
// =====================================

bool initializeDatabase() {

    fs::create_directories("backend/database");
    fs::create_directories(UPLOAD_DIRECTORY);

    int result = sqlite3_open(DATABASE_PATH.c_str(), &db);

    if (result != SQLITE_OK) {
        cerr << "Database connection failed: "
             << sqlite3_errmsg(db) << endl;
        return false;
    }

    sqlite3_busy_timeout(db, 5000);

    cout << "Database connected successfully!" << endl;

    const char* createTableSQL = R"(
        CREATE TABLE IF NOT EXISTS reports (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            status TEXT NOT NULL,
            name TEXT NOT NULL,
            category TEXT NOT NULL,
            location TEXT NOT NULL,
            item_date TEXT NOT NULL,
            description TEXT,
            created_at DATETIME DEFAULT CURRENT_TIMESTAMP,
            image_path TEXT
        );
    )";

    char* errorMessage = nullptr;

    result = sqlite3_exec(
        db,
        createTableSQL,
        nullptr,
        nullptr,
        &errorMessage
    );

    if (result != SQLITE_OK) {
        cerr << "Table creation failed: "
             << errorMessage << endl;

        sqlite3_free(errorMessage);
        return false;
    }

    if (!addImageColumn()) {
        return false;
    }
	if (!addContactColumn()) return false;

    cout << "Database initialized successfully!" << endl;

    return true;
}

// =====================================
// MAIN FUNCTION
// =====================================

int main() {

	    // Initialize libsodium security library
    if (sodium_init() < 0) {

        cerr << "Failed to initialize security library."
             << endl;

        return 1;
    }

    cout << "Security library initialized successfully!"
         << endl;

    // Initialize database
    if (!initializeDatabase()) {
        cerr << "Unable to initialize database." << endl;
        if (db != nullptr) {
            sqlite3_close(db);
            db = nullptr;
        }
        return 1;
    }

    httplib::Server server;

    // =====================================
    // SERVER CONFIGURATION
    // =====================================

   server.set_default_headers({
    {"Access-Control-Allow-Origin", "http://localhost:5500"},
   {"Access-Control-Allow-Methods", "GET, POST, PUT, DELETE, OPTIONS"},
    {"Access-Control-Allow-Headers", "Content-Type"},
    {"Access-Control-Allow-Credentials", "true"}
});

    // Maximum request size: 6 MB
    server.set_payload_max_length(6 * 1024 * 1024);

    // Make uploaded images accessible
    if (!server.set_mount_point("/uploads", UPLOAD_DIRECTORY)) {
        cerr << "Failed to mount uploads directory!" << endl;
        sqlite3_close(db);
        return 1;
    }

    // =====================================
    // OPTIONS ROUTE
    // =====================================

    server.Options("/api/reports", [](const httplib::Request& req,
                                     httplib::Response& res) {
        res.status = 200;
    });

	server.Options(R"(/api/reports/(\d+))",
    [](const httplib::Request& req,
       httplib::Response& res) {
        res.status = 200;
    }
);

	server.Options("/api/auth/register",
    [](const httplib::Request& req,
       httplib::Response& res) {
        res.status = 200;
    }
);

server.Options("/api/auth/login",
    [](const httplib::Request& req,
       httplib::Response& res) {
        res.status = 200;
    }
);

server.Options("/api/auth/logout",
    [](const httplib::Request& req,
       httplib::Response& res) {
        res.status = 200;
    }
);

    // =====================================
    // HEALTH CHECK API
    // =====================================

    server.Get("/api/health", [](const httplib::Request& req,
                                 httplib::Response& res) {

        json response;

        response["success"] = true;
        response["message"] = "UniTrace API is running!";
        response["database"] = "Connected";

        res.set_content(response.dump(), "application/json");
    });


    // =====================================
    // USER REGISTRATION API
    // =====================================

    server.Post("/api/auth/register",
        [](const httplib::Request& req,
           httplib::Response& res) {

        json response;

        // Parse JSON request
        json body;

        try {
            body = json::parse(req.body);
        }
        catch (...) {
            sendError(res, 400, "Invalid JSON request.");
            return;
        }

        // Extract user information
        string fullName = body.value("full_name", "");
        string email = body.value("email", "");
        string password = body.value("password", "");

        // Trim leading and trailing spaces
        auto trim = [](string& value) {
            size_t first = value.find_first_not_of(" \t\n\r");
            size_t last = value.find_last_not_of(" \t\n\r");

            if (first == string::npos) {
                value.clear();
            } else {
                value = value.substr(first, last - first + 1);
            }
        };

        trim(fullName);
        trim(email);

        // Name validation
        if (fullName.length() < 2 ||
            fullName.length() > 100) {

            sendError(res, 400,
                "Name must contain 2 to 100 characters.");
            return;
        }

        // Email validation
        size_t atPosition = email.find('@');
        size_t dotPosition = email.rfind('.');

        if (email.empty() ||
            email.length() > 254 ||
            atPosition == string::npos ||
            atPosition == 0 ||
            dotPosition == string::npos ||
            dotPosition <= atPosition + 1 ||
            dotPosition == email.length() - 1 ||
            email.find(' ') != string::npos) {

            sendError(res, 400, "Please provide a valid email address.");
            return;
        }

        // Password validation
        bool hasUpper = false;
        bool hasLower = false;
        bool hasDigit = false;

        for (unsigned char ch : password) {
            if (ch >= 'A' && ch <= 'Z') hasUpper = true;
            if (ch >= 'a' && ch <= 'z') hasLower = true;
            if (ch >= '0' && ch <= '9') hasDigit = true;
        }

        if (password.length() < 8 ||
            password.length() > 128 ||
            !hasUpper ||
            !hasLower ||
            !hasDigit) {

            sendError(res, 400,
                "Password must be 8-128 characters and contain uppercase, lowercase and a number.");
            return;
        }

        // Check duplicate email
        {
            lock_guard<mutex> lock(dbMutex);

            const char* checkSQL =
                "SELECT id FROM users WHERE email = ? LIMIT 1;";

            sqlite3_stmt* stmt = nullptr;

            if (sqlite3_prepare_v2(
                    db, checkSQL, -1, &stmt, nullptr
                ) != SQLITE_OK) {

                sendError(res, 500, "Database error.");
                return;
            }

            sqlite3_bind_text(
                stmt, 1, email.c_str(), -1, SQLITE_TRANSIENT
            );

            bool exists = sqlite3_step(stmt) == SQLITE_ROW;

            sqlite3_finalize(stmt);

            if (exists) {
                sendError(res, 409,
                    "An account with this email already exists.");
                return;
            }
        }

        // Hash password using Argon2id
        string passwordHash;

        try {
            passwordHash = hashPassword(password);
        }
        catch (...) {
            sendError(res, 500,
                "Unable to secure your password.");
            return;
        }

        // Save user in database
        {
            lock_guard<mutex> lock(dbMutex);

            const char* insertSQL = R"(
                INSERT INTO users
                (full_name, email, password_hash)
                VALUES (?, ?, ?);
            )";

            sqlite3_stmt* stmt = nullptr;

            if (sqlite3_prepare_v2(
                    db, insertSQL, -1, &stmt, nullptr
                ) != SQLITE_OK) {

                sendError(res, 500, "Database error.");
                return;
            }

            sqlite3_bind_text(
                stmt, 1, fullName.c_str(), -1, SQLITE_TRANSIENT
            );

            sqlite3_bind_text(
                stmt, 2, email.c_str(), -1, SQLITE_TRANSIENT
            );

            sqlite3_bind_text(
                stmt, 3, passwordHash.c_str(), -1, SQLITE_TRANSIENT
            );

            int result = sqlite3_step(stmt);

            sqlite3_finalize(stmt);

            if (result != SQLITE_DONE) {

                if (sqlite3_errcode(db) == SQLITE_CONSTRAINT) {
                    sendError(res, 409,
                        "An account with this email already exists.");
                } else {
                    sendError(res, 500,
                        "Unable to create your account.");
                }

                return;
            }

            response["success"] = true;
            response["message"] =
                "Your UniTrace account has been created successfully.";

            response["user"]["id"] = sqlite3_last_insert_rowid(db);
            response["user"]["full_name"] = fullName;
            response["user"]["email"] = email;
            response["user"]["role"] = "user";
        }

        res.status = 201;
        res.set_content(response.dump(), "application/json");

    });


    // =====================================
    // USER LOGIN API
    // =====================================

    server.Post("/api/auth/login",
        [](const httplib::Request& req,
           httplib::Response& res) {

        json body;

        try {
            body = json::parse(req.body);
        }
        catch (...) {
            sendError(res, 400, "Invalid JSON request.");
            return;
        }

        if (!body.is_object() ||
            !body.contains("email") ||
            !body.contains("password") ||
            !body["email"].is_string() ||
            !body["password"].is_string()) {

            sendError(res, 400,
                "Email and password are required.");
            return;
        }

        string email = body["email"].get<string>();
        string password = body["password"].get<string>();

        // Trim email
        size_t first = email.find_first_not_of(" \t\n\r");
        size_t last = email.find_last_not_of(" \t\n\r");

        if (first == string::npos) {
            email.clear();
        } else {
            email = email.substr(first, last - first + 1);
        }

        // Convert email to lowercase
        transform(email.begin(), email.end(), email.begin(),
            [](unsigned char ch) {
                return static_cast<char>(tolower(ch));
            });

        if (email.empty() || email.length() > 254 ||
            password.empty() || password.length() > 128) {

            sendError(res, 400, "Invalid email or password.");
            return;
        }

        // Find user in database
        int userId = 0;
        string fullName;
        string storedHash;
        string role;

        {
            lock_guard<mutex> lock(dbMutex);

            const char* selectSQL =
                "SELECT id, full_name, password_hash, role "
                "FROM users WHERE email = ? LIMIT 1;";

            sqlite3_stmt* stmt = nullptr;

            if (sqlite3_prepare_v2(
                    db, selectSQL, -1, &stmt, nullptr
                ) != SQLITE_OK) {

                sendError(res, 500, "Database error.");
                return;
            }

            sqlite3_bind_text(
                stmt, 1, email.c_str(), -1, SQLITE_TRANSIENT
            );

            if (sqlite3_step(stmt) == SQLITE_ROW) {

                userId = sqlite3_column_int(stmt, 0);

                fullName = reinterpret_cast<const char*>(
                    sqlite3_column_text(stmt, 1));

                storedHash = reinterpret_cast<const char*>(
                    sqlite3_column_text(stmt, 2));

                role = reinterpret_cast<const char*>(
                    sqlite3_column_text(stmt, 3));
            }

            sqlite3_finalize(stmt);
        }

        // Verify password
        if (userId == 0 ||
            !verifyPassword(password, storedHash)) {

            sendError(res, 401,
                "Invalid email or password.");
            return;
        }

        // Generate secure session token
        string sessionToken = generateSessionToken();
        string tokenHash = hashSessionToken(sessionToken);

        // Session expires after 7 days
        {
            lock_guard<mutex> lock(dbMutex);

            const char* sessionSQL = R"(
                INSERT INTO sessions
                (user_id, token_hash, expires_at)
                VALUES (
                    ?,
                    ?,
                    datetime('now', '+7 days')
                );
            )";

            sqlite3_stmt* stmt = nullptr;

            if (sqlite3_prepare_v2(
                    db, sessionSQL, -1, &stmt, nullptr
                ) != SQLITE_OK) {

                sendError(res, 500, "Unable to create session.");
                return;
            }

            sqlite3_bind_int(stmt, 1, userId);

            sqlite3_bind_text(
                stmt, 2, tokenHash.c_str(), -1, SQLITE_TRANSIENT
            );

            int result = sqlite3_step(stmt);

            sqlite3_finalize(stmt);

            if (result != SQLITE_DONE) {
                sendError(res, 500, "Unable to create session.");
                return;
            }
        }

        // Set HttpOnly session cookie
        res.set_header(
            "Set-Cookie",
            "unitrace_session=" + sessionToken +
            "; HttpOnly; SameSite=Lax; Path=/; Max-Age=604800"
        );

        json response;

        response["success"] = true;
        response["message"] = "Login successful.";

        response["user"]["id"] = userId;
        response["user"]["full_name"] = fullName;
        response["user"]["email"] = email;
        response["user"]["role"] = role;

        res.status = 200;
        res.set_content(response.dump(), "application/json");

    });

    // =====================================
    // CURRENT USER / SESSION VERIFICATION API
    // =====================================

    server.Get("/api/auth/me",
        [](const httplib::Request& req,
           httplib::Response& res) {

        // Read session cookie
        string cookieHeader = req.get_header_value("Cookie");

        const string cookieName = "unitrace_session=";

        size_t cookiePosition =
            cookieHeader.find(cookieName);

        if (cookiePosition == string::npos) {
            sendError(res, 401, "You are not logged in.");
            return;
        }

        size_t tokenStart =
            cookiePosition + cookieName.length();

        size_t tokenEnd =
            cookieHeader.find(';', tokenStart);

        string sessionToken =
            cookieHeader.substr(
                tokenStart,
                tokenEnd == string::npos
                    ? string::npos
                    : tokenEnd - tokenStart
            );

        if (sessionToken.empty() || sessionToken.length() != 64) {
            sendError(res, 401, "Invalid session.");
            return;
        }

        // Hash the session token
        string tokenHash = hashSessionToken(sessionToken);

        json response;

        {
            lock_guard<mutex> lock(dbMutex);

            const char* selectSQL = R"(
                SELECT
                    users.id,
                    users.full_name,
                    users.email,
                    users.role
                FROM sessions
                INNER JOIN users
                    ON sessions.user_id = users.id
                WHERE sessions.token_hash = ?
                  AND sessions.expires_at > datetime('now')
                LIMIT 1;
            )";

            sqlite3_stmt* stmt = nullptr;

            if (sqlite3_prepare_v2(
                    db, selectSQL, -1, &stmt, nullptr
                ) != SQLITE_OK) {

                sendError(res, 500, "Database error.");
                return;
            }

            sqlite3_bind_text(
                stmt, 1,
                tokenHash.c_str(),
                -1,
                SQLITE_TRANSIENT
            );

            if (sqlite3_step(stmt) == SQLITE_ROW) {

                response["success"] = true;
                response["user"]["id"] =
                    sqlite3_column_int(stmt, 0);

                response["user"]["full_name"] =
                    reinterpret_cast<const char*>(
                        sqlite3_column_text(stmt, 1));

                response["user"]["email"] =
                    reinterpret_cast<const char*>(
                        sqlite3_column_text(stmt, 2));

                response["user"]["role"] =
                    reinterpret_cast<const char*>(
                        sqlite3_column_text(stmt, 3));

            } else {

                sqlite3_finalize(stmt);

                sendError(res, 401,
                    "Session expired or invalid.");

                return;
            }

            sqlite3_finalize(stmt);
        }

        response["message"] = "Session is valid.";

        res.status = 200;
        res.set_content(response.dump(), "application/json");

    });


    // =====================================
    // USER LOGOUT API
    // =====================================

    server.Post("/api/auth/logout",
        [](const httplib::Request& req,
           httplib::Response& res) {

        string cookieHeader =
            req.get_header_value("Cookie");

        const string cookieName =
            "unitrace_session=";

        size_t cookiePosition =
            cookieHeader.find(cookieName);

        if (cookiePosition != string::npos) {

            size_t tokenStart =
                cookiePosition + cookieName.length();

            size_t tokenEnd =
                cookieHeader.find(';', tokenStart);

            string sessionToken =
                cookieHeader.substr(
                    tokenStart,
                    tokenEnd == string::npos
                        ? string::npos
                        : tokenEnd - tokenStart
                );

            if (!sessionToken.empty() &&
                sessionToken.length() == 64) {

                string tokenHash =
                    hashSessionToken(sessionToken);

                lock_guard<mutex> lock(dbMutex);

                const char* deleteSQL =
                    "DELETE FROM sessions WHERE token_hash = ?;";

                sqlite3_stmt* stmt = nullptr;

                if (sqlite3_prepare_v2(
                        db, deleteSQL, -1, &stmt, nullptr
                    ) != SQLITE_OK) {

                    sendError(res, 500,
                        "Unable to end session.");
                    return;
                }

                sqlite3_bind_text(
                    stmt, 1,
                    tokenHash.c_str(),
                    -1,
                    SQLITE_TRANSIENT
                );

                int result = sqlite3_step(stmt);

                sqlite3_finalize(stmt);

                if (result != SQLITE_DONE) {
                    sendError(res, 500,
                        "Unable to end session.");
                    return;
                }
            }
        }

        // Clear browser session cookie
        res.set_header(
            "Set-Cookie",
            "unitrace_session=; HttpOnly; SameSite=Lax; Path=/; Max-Age=0"
        );

        json response;

        response["success"] = true;
        response["message"] = "Logout successful.";

        res.status = 200;
        res.set_content(
            response.dump(),
            "application/json"
        );

    });


    // =====================================
    // SUBMIT REPORT API
    // =====================================

    server.Post("/api/reports", [](const httplib::Request& req,
                                   httplib::Response& res) {

        lock_guard<mutex> lock(dbMutex);


        // =====================================
        // VERIFY USER SESSION
        // =====================================

        string cookieHeader =
            req.get_header_value("Cookie");

        const string cookieName =
            "unitrace_session=";

        size_t cookiePosition =
            cookieHeader.find(cookieName);

        if (cookiePosition == string::npos) {
            sendError(res, 401, "Please log in to submit a report.");
            return;
        }

        size_t tokenStart =
            cookiePosition + cookieName.length();

        size_t tokenEnd =
            cookieHeader.find(';', tokenStart);

        string sessionToken =
            cookieHeader.substr(
                tokenStart,
                tokenEnd == string::npos
                    ? string::npos
                    : tokenEnd - tokenStart
            );

        if (sessionToken.empty() || sessionToken.length() != 64) {
            sendError(res, 401, "Invalid session.");
            return;
        }

        string tokenHash =
            hashSessionToken(sessionToken);

        long long userId = 0;

        const char* sessionSQL = R"(
            SELECT user_id
            FROM sessions
            WHERE token_hash = ?
              AND expires_at > datetime('now')
            LIMIT 1;
        )";

        sqlite3_stmt* sessionStmt = nullptr;

        if (sqlite3_prepare_v2(
                db, sessionSQL, -1, &sessionStmt, nullptr
            ) != SQLITE_OK) {

            sendError(res, 500, "Session verification failed.");
            return;
        }

        sqlite3_bind_text(
            sessionStmt,
            1,
            tokenHash.c_str(),
            -1,
            SQLITE_TRANSIENT
        );

        if (sqlite3_step(sessionStmt) == SQLITE_ROW) {

            userId = sqlite3_column_int64(sessionStmt, 0);

        } else {

            sqlite3_finalize(sessionStmt);

            sendError(res, 401, "Session expired or invalid.");
            return;
        }

        sqlite3_finalize(sessionStmt);

        // Make sure the request is multipart
        if (!req.is_multipart_form_data()) {
            sendError(res, 400, "Please submit the report using FormData.");
            return;
        }

        // Read text fields
        string status = req.form.get_field("status");
        string name = req.form.get_field("name");
        string category = req.form.get_field("category");
        string location = req.form.get_field("location");
        string date = req.form.get_field("date");
        string description = req.form.get_field("description");
		string contact = req.form.get_field("contact");

        // Validate required fields
        if (status.empty() ||
            name.empty() ||
            category.empty() ||
            location.empty() ||
            date.empty() ||
            description.empty()) {

            sendError(res, 400, "Please fill in all required fields.");
            return;
        }

        // Validate report status
        if (status != "lost" && status != "found") {
            sendError(res, 400, "Invalid report status.");
            return;
        }

        // Validate text lengths
        if (name.size() > 80 ||
            category.size() > 50 ||
            location.size() > 100 ||
            description.size() > 500) {

            sendError(res, 400, "One or more fields exceed the allowed length.");
            return;
        }

        // =====================================
        // IMAGE VALIDATION
        // =====================================

        bool hasImage = req.form.has_file("image");

        string imagePath = "";
        string imageExtension = "";

        httplib::FormData imageFile;

        if (hasImage) {

            imageFile = req.form.get_file("image");

            // Image size validation: 5 MB
            if (imageFile.content.size() > 5 * 1024 * 1024) {
                sendError(res, 400, "Image size must not exceed 5 MB.");
                return;
            }

            // Empty file is not accepted
            if (imageFile.content.empty()) {
                sendError(res, 400, "The selected image is empty.");
                return;
            }

            // Validate image MIME type
            if (imageFile.content_type == "image/jpeg") {
                imageExtension = ".jpg";
            }
            else if (imageFile.content_type == "image/png") {
                imageExtension = ".png";
            }
            else if (imageFile.content_type == "image/webp") {
                imageExtension = ".webp";
            }
            else {
                sendError(res, 400, "Only JPG, PNG and WEBP images are allowed.");
                return;
            }
        }

        // =====================================
        // INSERT REPORT INTO DATABASE
        // =====================================

     
        const char* insertSQL = R"(
            INSERT INTO reports
            (
                status,
                name,
                category,
                location,
                item_date,
                description,
                contact,
                user_id
            )
            VALUES (?, ?, ?, ?, ?, ?, ?, ?);
        )";


        sqlite3_stmt* stmt = nullptr;

        if (sqlite3_prepare_v2(db, insertSQL, -1, &stmt, nullptr) != SQLITE_OK) {
            sendError(res, 500, "Database query preparation failed.");
            return;
        }

        sqlite3_bind_text(stmt, 1, status.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, name.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, category.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 4, location.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 5, date.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 6, description.c_str(), -1, SQLITE_TRANSIENT);
		sqlite3_bind_text(stmt, 7, contact.c_str(), -1, SQLITE_TRANSIENT);
		sqlite3_bind_int64(stmt, 8, userId);
        int result = sqlite3_step(stmt);

        sqlite3_finalize(stmt);

        if (result != SQLITE_DONE) {
            sendError(res, 500, "Failed to save report.");
            return;
        }

        // Get newly created report ID
        long long reportId = sqlite3_last_insert_rowid(db);

        // =====================================
        // SAVE IMAGE FILE
        // =====================================

        if (hasImage) {

            string fileName =
                "report_" + to_string(reportId) + imageExtension;

            fs::path fullPath =
                fs::path(UPLOAD_DIRECTORY) / fileName;

            ofstream outputFile(fullPath, ios::binary);

            if (!outputFile.is_open()) {

                sqlite3_stmt* deleteStmt = nullptr;

                sqlite3_prepare_v2(
                    db,
                    "DELETE FROM reports WHERE id = ?;",
                    -1,
                    &deleteStmt,
                    nullptr
                );

                sqlite3_bind_int64(deleteStmt, 1, reportId);
                sqlite3_step(deleteStmt);
                sqlite3_finalize(deleteStmt);

                sendError(res, 500, "Unable to save the uploaded image.");
                return;
            }

            outputFile.write(
                imageFile.content.data(),
                static_cast<streamsize>(imageFile.content.size())
            );

            outputFile.close();

            if (!outputFile) {

                std::error_code removeError;
                fs::remove(fullPath, removeError);

                sqlite3_stmt* deleteStmt = nullptr;

                sqlite3_prepare_v2(
                    db,
                    "DELETE FROM reports WHERE id = ?;",
                    -1,
                    &deleteStmt,
                    nullptr
                );

                sqlite3_bind_int64(deleteStmt, 1, reportId);
                sqlite3_step(deleteStmt);
                sqlite3_finalize(deleteStmt);

                sendError(res, 500, "Failed to write the image file.");
                return;
            }

            // Store relative image path
            imagePath = "uploads/" + fileName;

            const char* updateSQL =
                "UPDATE reports SET image_path = ? WHERE id = ?;";

            sqlite3_stmt* updateStmt = nullptr;

            if (sqlite3_prepare_v2(
                    db, updateSQL, -1, &updateStmt, nullptr
                ) != SQLITE_OK) {

                std::error_code removeError;
                fs::remove(fullPath, removeError);

                sendError(res, 500, "Failed to update image information.");
                return;
            }

            sqlite3_bind_text(
                updateStmt, 1, imagePath.c_str(), -1, SQLITE_TRANSIENT
            );

            sqlite3_bind_int64(updateStmt, 2, reportId);

            int updateResult = sqlite3_step(updateStmt);

            sqlite3_finalize(updateStmt);

            if (updateResult != SQLITE_DONE) {
                std::error_code removeError;
                fs::remove(fullPath, removeError);

                sendError(res, 500, "Failed to save image information.");
                return;
            }
        }

        // =====================================
        // SUCCESS RESPONSE
        // =====================================

        json response;

        response["success"] = true;
        response["message"] = "Report submitted successfully!";
        response["id"] = reportId;
        response["image_path"] = imagePath.empty()
            ? json(nullptr)
            : json(imagePath);

        res.status = 201;
        res.set_content(response.dump(), "application/json");
    });

    // =====================================
    // GET ALL REPORTS API
    // =====================================

    server.Get("/api/reports", [](const httplib::Request& req,
                                  httplib::Response& res) {

        lock_guard<mutex> lock(dbMutex);

        const char* selectSQL = R"(
            SELECT
                id,
                status,
                name,
                category,
                location,
                item_date,
                description,
                created_at,
                image_path,
                contact
            FROM reports
            ORDER BY id DESC;
        )";

        sqlite3_stmt* stmt = nullptr;

        if (sqlite3_prepare_v2(db, selectSQL, -1, &stmt, nullptr) != SQLITE_OK) {
            sendError(res, 500, "Failed to retrieve reports.");
            return;
        }

        json reports = json::array();

        while (sqlite3_step(stmt) == SQLITE_ROW) {

            json report;

            report["id"] = sqlite3_column_int64(stmt, 0);

            auto getText = [&](int column) -> string {
                const unsigned char* value =
                    sqlite3_column_text(stmt, column);

                if (value == nullptr) {
                    return "";
                }

                return reinterpret_cast<const char*>(value);
            };

            report["status"] = getText(1);
            report["name"] = getText(2);
            report["category"] = getText(3);
            report["location"] = getText(4);
            report["date"] = getText(5);
            report["description"] = getText(6);
            report["created_at"] = getText(7);

            string savedImagePath = getText(8);
			report["contact"] = getText(9);

            if (savedImagePath.empty()) {
                report["image_path"] = nullptr;
            }
            else {
                report["image_path"] = savedImagePath;
            }

            reports.push_back(report);
        }

        sqlite3_finalize(stmt);

        res.set_content(reports.dump(), "application/json");
    });

	    // =====================================
    // GET MY REPORTS API
    // =====================================

    server.Get("/api/my-reports", [](const httplib::Request& req,
                                     httplib::Response& res) {

        lock_guard<mutex> lock(dbMutex);

        // VERIFY USER SESSION
        string cookieHeader = req.get_header_value("Cookie");

        const string cookieName = "unitrace_session=";

        size_t cookiePosition = cookieHeader.find(cookieName);

        if (cookiePosition == string::npos) {
            sendError(res, 401, "Please log in to view your reports.");
            return;
        }

        size_t tokenStart = cookiePosition + cookieName.length();
        size_t tokenEnd = cookieHeader.find(';', tokenStart);

        string sessionToken = cookieHeader.substr(
            tokenStart,
            tokenEnd == string::npos ? string::npos : tokenEnd - tokenStart
        );

        if (sessionToken.empty() || sessionToken.length() != 64) {
            sendError(res, 401, "Invalid session.");
            return;
        }

        string tokenHash = hashSessionToken(sessionToken);
        long long userId = 0;

        const char* sessionSQL = R"(
            SELECT user_id
            FROM sessions
            WHERE token_hash = ?
              AND expires_at > datetime('now')
            LIMIT 1;
        )";

        sqlite3_stmt* sessionStmt = nullptr;

        if (sqlite3_prepare_v2(db, sessionSQL, -1, &sessionStmt, nullptr) != SQLITE_OK) {
            sendError(res, 500, "Session verification failed.");
            return;
        }

        sqlite3_bind_text(
            sessionStmt, 1, tokenHash.c_str(), -1, SQLITE_TRANSIENT
        );

        if (sqlite3_step(sessionStmt) == SQLITE_ROW) {
            userId = sqlite3_column_int64(sessionStmt, 0);
        } else {
            sqlite3_finalize(sessionStmt);
            sendError(res, 401, "Session expired or invalid.");
            return;
        }

        sqlite3_finalize(sessionStmt);

        // RETRIEVE ONLY THE LOGGED-IN USER'S REPORTS
        const char* selectSQL = R"(
            SELECT
                id,
                status,
                name,
                category,
                location,
                item_date,
                description,
                created_at,
                image_path,
                contact
            FROM reports
            WHERE user_id = ?
            ORDER BY id DESC;
        )";

        sqlite3_stmt* stmt = nullptr;

        if (sqlite3_prepare_v2(db, selectSQL, -1, &stmt, nullptr) != SQLITE_OK) {
            sendError(res, 500, "Failed to retrieve your reports.");
            return;
        }

        sqlite3_bind_int64(stmt, 1, userId);

        json reports = json::array();

        while (sqlite3_step(stmt) == SQLITE_ROW) {

            json report;

            report["id"] = sqlite3_column_int64(stmt, 0);

            auto getText = [&](int column) -> string {
                const unsigned char* value =
                    sqlite3_column_text(stmt, column);

                if (value == nullptr) {
                    return "";
                }

                return reinterpret_cast<const char*>(value);
            };

            report["status"] = getText(1);
            report["name"] = getText(2);
            report["category"] = getText(3);
            report["location"] = getText(4);
            report["date"] = getText(5);
            report["description"] = getText(6);
            report["created_at"] = getText(7);
            report["contact"] = getText(9);

            string savedImagePath = getText(8);

            if (savedImagePath.empty()) {
                report["image_path"] = nullptr;
            } else {
                report["image_path"] = savedImagePath;
            }

            reports.push_back(report);
        }

        sqlite3_finalize(stmt);

        res.set_content(reports.dump(), "application/json");
    });

// =====================================
// GET SINGLE REPORT BY ID
// =====================================

server.Get(R"(/api/reports/(\d+))",
    [](const httplib::Request& req, httplib::Response& res) {

        lock_guard<mutex> lock(dbMutex);

        long long reportId = stoll(req.matches[1].str());

        const char* selectSQL = R"(
            SELECT
                id,
                status,
                name,
                category,
                location,
                item_date,
                description,
                created_at,
                image_path,
                contact
            FROM reports
            WHERE id = ?
            LIMIT 1;
        )";

        sqlite3_stmt* stmt = nullptr;

        if (sqlite3_prepare_v2(
                db, selectSQL, -1, &stmt, nullptr
            ) != SQLITE_OK) {

            sendError(res, 500, "Failed to retrieve report.");
            return;
        }

        sqlite3_bind_int64(stmt, 1, reportId);

        if (sqlite3_step(stmt) != SQLITE_ROW) {

            sqlite3_finalize(stmt);

            sendError(res, 404, "Report not found.");
            return;
        }

        json report;

        report["id"] = sqlite3_column_int64(stmt, 0);

        auto getText = [&](int column) -> string {

            const unsigned char* value =
                sqlite3_column_text(stmt, column);

            if (value == nullptr) {
                return "";
            }

            return reinterpret_cast<const char*>(value);
        };

        report["status"] = getText(1);
        report["name"] = getText(2);
        report["category"] = getText(3);
        report["location"] = getText(4);
        report["date"] = getText(5);
        report["description"] = getText(6);
        report["created_at"] = getText(7);
        report["contact"] = getText(9);

        string savedImagePath = getText(8);

        if (savedImagePath.empty()) {
            report["image_path"] = nullptr;
        } else {
            report["image_path"] = savedImagePath;
        }

        sqlite3_finalize(stmt);

        res.set_content(report.dump(), "application/json");

    }
);

    // =====================================
    // DELETE MY REPORT API
    // =====================================

    server.Delete(R"(/api/reports/(\d+))",
        [](const httplib::Request& req,
           httplib::Response& res) {

            lock_guard<mutex> lock(dbMutex);

            // VERIFY USER SESSION
            string cookieHeader =
                req.get_header_value("Cookie");

            const string cookieName =
                "unitrace_session=";

            size_t cookiePosition =
                cookieHeader.find(cookieName);

            if (cookiePosition == string::npos) {
                sendError(res, 401, "Please log in to delete a report.");
                return;
            }

            size_t tokenStart =
                cookiePosition + cookieName.length();

            size_t tokenEnd =
                cookieHeader.find(';', tokenStart);

            string sessionToken = cookieHeader.substr(
                tokenStart,
                tokenEnd == string::npos
                    ? string::npos
                    : tokenEnd - tokenStart
            );

            if (sessionToken.empty() ||
                sessionToken.length() != 64) {

                sendError(res, 401, "Invalid session.");
                return;
            }

            string tokenHash =
                hashSessionToken(sessionToken);

            long long userId = 0;

            const char* sessionSQL = R"(
                SELECT user_id
                FROM sessions
                WHERE token_hash = ?
                  AND expires_at > datetime('now')
                LIMIT 1;
            )";

            sqlite3_stmt* sessionStmt = nullptr;

            if (sqlite3_prepare_v2(
                    db, sessionSQL, -1,
                    &sessionStmt, nullptr
                ) != SQLITE_OK) {

                sendError(res, 500, "Session verification failed.");
                return;
            }

            sqlite3_bind_text(
                sessionStmt, 1,
                tokenHash.c_str(), -1,
                SQLITE_TRANSIENT
            );

            if (sqlite3_step(sessionStmt) == SQLITE_ROW) {

                userId =
                    sqlite3_column_int64(sessionStmt, 0);

            } else {

                sqlite3_finalize(sessionStmt);

                sendError(res, 401, "Session expired or invalid.");
                return;
            }

            sqlite3_finalize(sessionStmt);

            // GET REPORT ID
            long long reportId =
                stoll(req.matches[1].str());

            // DELETE ONLY THE OWNER'S REPORT
            const char* deleteSQL = R"(
                DELETE FROM reports
                WHERE id = ?
                  AND user_id = ?;
            )";

            sqlite3_stmt* stmt = nullptr;

            if (sqlite3_prepare_v2(
                    db, deleteSQL, -1,
                    &stmt, nullptr
                ) != SQLITE_OK) {

                sendError(res, 500, "Failed to prepare report deletion.");
                return;
            }

            sqlite3_bind_int64(stmt, 1, reportId);
            sqlite3_bind_int64(stmt, 2, userId);

            int result = sqlite3_step(stmt);

            sqlite3_finalize(stmt);

            if (result != SQLITE_DONE) {

                sendError(res, 500, "Failed to delete report.");
                return;
            }

            if (sqlite3_changes(db) == 0) {

                sendError(res, 404, "Report not found.");
                return;
            }

            json response = {
                {"success", true},
                {"message", "Report deleted successfully."}
            };

            res.set_content(
                response.dump(),
                "application/json"
            );

        }
    );

	    // =====================================
    // UPDATE MY REPORT API
    // =====================================

    server.Put(R"(/api/reports/(\d+))",
        [](const httplib::Request& req,
           httplib::Response& res) {

            lock_guard<mutex> lock(dbMutex);

            // VERIFY USER SESSION
            string cookieHeader =
                req.get_header_value("Cookie");

            const string cookieName =
                "unitrace_session=";

            size_t cookiePosition =
                cookieHeader.find(cookieName);

            if (cookiePosition == string::npos) {
                sendError(res, 401, "Please log in to edit a report.");
                return;
            }

            size_t tokenStart =
                cookiePosition + cookieName.length();

            size_t tokenEnd =
                cookieHeader.find(';', tokenStart);

            string sessionToken = cookieHeader.substr(
                tokenStart,
                tokenEnd == string::npos
                    ? string::npos
                    : tokenEnd - tokenStart
            );

            if (sessionToken.empty() ||
                sessionToken.length() != 64) {

                sendError(res, 401, "Invalid session.");
                return;
            }

            string tokenHash =
                hashSessionToken(sessionToken);

            long long userId = 0;

            const char* sessionSQL = R"(
                SELECT user_id
                FROM sessions
                WHERE token_hash = ?
                  AND expires_at > datetime('now')
                LIMIT 1;
            )";

            sqlite3_stmt* sessionStmt = nullptr;

            if (sqlite3_prepare_v2(
                    db, sessionSQL, -1,
                    &sessionStmt, nullptr
                ) != SQLITE_OK) {

                sendError(res, 500, "Session verification failed.");
                return;
            }

            sqlite3_bind_text(
                sessionStmt, 1,
                tokenHash.c_str(), -1,
                SQLITE_TRANSIENT
            );

            if (sqlite3_step(sessionStmt) == SQLITE_ROW) {

                userId =
                    sqlite3_column_int64(sessionStmt, 0);

            } else {

                sqlite3_finalize(sessionStmt);
                sendError(res, 401, "Session expired or invalid.");
                return;
            }

            sqlite3_finalize(sessionStmt);

            // GET REPORT ID
            long long reportId =
                stoll(req.matches[1].str());

            // PARSE JSON BODY
            json requestData;

            try {
                requestData = json::parse(req.body);
            } catch (...) {
                sendError(res, 400, "Invalid JSON data.");
                return;
            }

            // VALIDATE REQUIRED FIELDS
            const vector<string> requiredFields = {
                "status",
                "name",
                "category",
                "location",
                "date",
                "description",
                "contact"
            };

            for (const string& field : requiredFields) {

                if (!requestData.contains(field) ||
                    !requestData[field].is_string() ||
                    requestData[field].get<string>().empty()) {

                    sendError(res, 400, "Missing or invalid field: " + field);
                    return;
                }
            }

            string status =
                requestData["status"].get<string>();

            string name =
                requestData["name"].get<string>();

            string category =
                requestData["category"].get<string>();

            string location =
                requestData["location"].get<string>();

            string date =
                requestData["date"].get<string>();

            string description =
                requestData["description"].get<string>();

            string contact =
                requestData["contact"].get<string>();

            if (status != "lost" && status != "found") {
                sendError(res, 400, "Invalid report status.");
                return;
            }

            // UPDATE ONLY THE OWNER'S REPORT
            const char* updateSQL = R"(
                UPDATE reports
                SET
                    status = ?,
                    name = ?,
                    category = ?,
                    location = ?,
                    item_date = ?,
                    description = ?,
                    contact = ?
                WHERE id = ?
                  AND user_id = ?;
            )";

            sqlite3_stmt* stmt = nullptr;

            if (sqlite3_prepare_v2(
                    db, updateSQL, -1,
                    &stmt, nullptr
                ) != SQLITE_OK) {

                sendError(res, 500, "Failed to prepare report update.");
                return;
            }

            sqlite3_bind_text(stmt, 1, status.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 2, name.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 3, category.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 4, location.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 5, date.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 6, description.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 7, contact.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int64(stmt, 8, reportId);
            sqlite3_bind_int64(stmt, 9, userId);

            int result = sqlite3_step(stmt);

            sqlite3_finalize(stmt);

            if (result != SQLITE_DONE) {
                sendError(res, 500, "Failed to update report.");
                return;
            }

            if (sqlite3_changes(db) == 0) {
                sendError(res, 404, "Report not found or you do not own it.");
                return;
            }

            json response = {
                {"success", true},
                {"message", "Report updated successfully."}
            };

            res.set_content(
                response.dump(),
                "application/json"
            );

        }
    );

    // =====================================
    // START SERVER
    // =====================================

    cout << endl;
    cout << "================================" << endl;
    cout << "          UniTrace API          " << endl;
    cout << "================================" << endl;
    cout << "Server:  http://localhost:8080" << endl;
    cout << "Health:  http://localhost:8080/api/health" << endl;
    cout << "Reports: http://localhost:8080/api/reports" << endl;
    cout << "Uploads: http://localhost:8080/uploads/" << endl;
    cout << "================================" << endl;
    cout << "Server is starting..." << endl;

    bool serverStarted = server.listen("0.0.0.0", 8080);

    if (!serverStarted) {
        cerr << "Server failed to start. Is port 8080 already in use?"
             << endl;
    }

    // Close database
    {
        lock_guard<mutex> lock(dbMutex);

        if (db != nullptr) {
            sqlite3_close(db);
            db = nullptr;
        }
    }

    return serverStarted ? 0 : 1;
}
