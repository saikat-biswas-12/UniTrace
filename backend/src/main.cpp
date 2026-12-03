
#include <iostream>
#include <string>
#include <mutex>
#include <fstream>
#include <filesystem>
#include <algorithm>
#include <stdexcept>
#include <ctime>
#include <cstdlib>
#include <curl/curl.h>
#include <openssl/evp.h>

#include <httplib.h>
#include <nlohmann/json.hpp>
#include <sodium.h>
#include "Database.h"

using namespace std;
using json = nlohmann::json;

namespace fs = std::filesystem;

// =====================================
// GLOBAL VARIABLES
// =====================================

mutex dbMutex;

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
// CLOUDINARY HELPERS
// =====================================

size_t cloudinaryWriteCallback(
    void* contents,
    size_t size,
    size_t count,
    void* userData
) {
    size_t totalSize = size * count;
    string* response = static_cast<string*>(userData);

    response->append(
        static_cast<char*>(contents),
        totalSize
    );

    return totalSize;
}


// Generate Cloudinary SHA-1 signature
string generateCloudinarySignature(const string& parameters) {

    const char* secret = getenv("CLOUDINARY_API_SECRET");

    if (secret == nullptr || string(secret).empty()) {
        throw runtime_error("Cloudinary API Secret is missing.");
    }

    string input = parameters + secret;

    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int digestLength = 0;

    if (EVP_Digest(
            input.data(),
            input.size(),
            digest,
            &digestLength,
            EVP_sha1(),
            nullptr
        ) != 1) {
        throw runtime_error("Cloudinary signature generation failed.");
    }

    const char* hex = "0123456789abcdef";
    string result;

    for (unsigned int i = 0; i < digestLength; i++) {
        result += hex[digest[i] >> 4];
        result += hex[digest[i] & 0x0F];
    }

    return result;
}


// Upload image to Cloudinary
bool uploadToCloudinary(
    const string& imageData,
    const string& fileName,
    const string& contentType,
    long long reportId,
    string& secureUrl,
    string& publicId,
    string& errorMessage
) {
    const char* cloudName = getenv("CLOUDINARY_CLOUD_NAME");
    const char* apiKey = getenv("CLOUDINARY_API_KEY");

    if (cloudName == nullptr || apiKey == nullptr ||
        string(cloudName).empty() || string(apiKey).empty()) {
        errorMessage = "Cloudinary configuration is incomplete.";
        return false;
    }

    CURL* curl = curl_easy_init();

    if (curl == nullptr) {
        errorMessage = "Unable to initialize Cloudinary connection.";
        return false;
    }

    curl_mime* mime = nullptr;
    bool success = false;

    try {
        string timestamp = to_string(time(nullptr));
        string requestedPublicId =
            "unitrace/reports/report_" + to_string(reportId);

        string signature = generateCloudinarySignature(
            "public_id=" + requestedPublicId +
            "&timestamp=" + timestamp
        );

        string endpoint =
            "https://api.cloudinary.com/v1_1/" +
            string(cloudName) + "/image/upload";

        string responseBody;
        CURLcode result;

        mime = curl_mime_init(curl);

        auto addField = [&](const char* name, const string& value) {
            curl_mimepart* part = curl_mime_addpart(mime);
            curl_mime_name(part, name);
            curl_mime_data(part, value.c_str(), CURL_ZERO_TERMINATED);
        };

        addField("api_key", apiKey);
        addField("timestamp", timestamp);
        addField("public_id", requestedPublicId);
        addField("signature", signature);

        curl_mimepart* filePart = curl_mime_addpart(mime);
        curl_mime_name(filePart, "file");
        curl_mime_filename(filePart, fileName.c_str());
        curl_mime_type(filePart, contentType.c_str());

        curl_mime_data(
            filePart,
            imageData.data(),
            imageData.size()
        );

        curl_easy_setopt(curl, CURLOPT_URL, endpoint.c_str());
        curl_easy_setopt(curl, CURLOPT_MIMEPOST, mime);
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION,
                         cloudinaryWriteCallback);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &responseBody);
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, 60L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);

        result = curl_easy_perform(curl);

        long httpStatus = 0;
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpStatus);

        if (result != CURLE_OK) {
            errorMessage = curl_easy_strerror(result);
        }
        else if (httpStatus != 200) {
            errorMessage = "Cloudinary upload failed (HTTP " +
                           to_string(httpStatus) + ").";
        }
        else {
            json cloudinaryResponse = json::parse(responseBody);

            if (!cloudinaryResponse.contains("secure_url") ||
                !cloudinaryResponse.contains("public_id")) {
                errorMessage = "Cloudinary returned an invalid response.";
            }
            else {
                secureUrl = cloudinaryResponse["secure_url"].get<string>();
                publicId = cloudinaryResponse["public_id"].get<string>();
                success = true;
            }
        }
    }
    catch (const exception& e) {
        errorMessage = e.what();
    }

    if (mime != nullptr) {
        curl_mime_free(mime);
    }

    curl_easy_cleanup(curl);

    return success;
}


// Delete image from Cloudinary
bool deleteFromCloudinary(
    const string& publicId,
    string& errorMessage
) {
    const char* cloudName = getenv("CLOUDINARY_CLOUD_NAME");
    const char* apiKey = getenv("CLOUDINARY_API_KEY");

    if (cloudName == nullptr || apiKey == nullptr ||
        string(cloudName).empty() || string(apiKey).empty()) {
        errorMessage = "Cloudinary configuration is incomplete.";
        return false;
    }

    CURL* curl = curl_easy_init();

    if (curl == nullptr) {
        errorMessage = "Unable to initialize Cloudinary connection.";
        return false;
    }

    curl_mime* mime = nullptr;
    bool success = false;

    try {
        string timestamp = to_string(time(nullptr));

        string signature = generateCloudinarySignature(
            "public_id=" + publicId +
            "&timestamp=" + timestamp
        );

        string endpoint =
            "https://api.cloudinary.com/v1_1/" +
            string(cloudName) + "/image/destroy";

        string responseBody;

        mime = curl_mime_init(curl);

        auto addField = [&](const char* name, const string& value) {
            curl_mimepart* part = curl_mime_addpart(mime);
            curl_mime_name(part, name);
            curl_mime_data(part, value.c_str(), CURL_ZERO_TERMINATED);
        };

        addField("api_key", apiKey);
        addField("timestamp", timestamp);
        addField("public_id", publicId);
        addField("signature", signature);

        curl_easy_setopt(curl, CURLOPT_URL, endpoint.c_str());
        curl_easy_setopt(curl, CURLOPT_MIMEPOST, mime);
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION,
                         cloudinaryWriteCallback);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &responseBody);
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, 60L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);

        CURLcode result = curl_easy_perform(curl);

        long httpStatus = 0;
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpStatus);

        if (result != CURLE_OK) {
            errorMessage = curl_easy_strerror(result);
        }
        else if (httpStatus != 200) {
            errorMessage = "Cloudinary deletion failed (HTTP " +
                           to_string(httpStatus) + ").";
        }
        else {
            json cloudinaryResponse = json::parse(responseBody);

            if (cloudinaryResponse.value("result", string()) == "ok" ||
                cloudinaryResponse.value("result", string()) == "not_found") {
                success = true;
            }
            else {
                errorMessage = "Cloudinary could not delete the image.";
            }
        }
    }
    catch (const exception& e) {
        errorMessage = e.what();
    }

    if (mime != nullptr) {
        curl_mime_free(mime);
    }

    curl_easy_cleanup(curl);

    return success;
}


// =====================================
// INITIALIZE DATABASE
// =====================================

bool initializeDatabase() {

    fs::create_directories(UPLOAD_DIRECTORY);

    if (!initializePostgreSQL()) {
        cerr << "Unable to initialize PostgreSQL database."
             << endl;
        return false;
    }

    try {
        pqxx::work transaction(*pgDb);

        transaction.exec(
            "ALTER TABLE reports "
            "ADD COLUMN IF NOT EXISTS image_public_id TEXT;"
        );

        transaction.commit();

        cout << "Cloudinary database migration successful!"
             << endl;
    }
    catch (const exception& e) {
        cerr << "Database migration error: "
             << e.what() << endl;
        closeDatabase();
        return false;
    }

    cout << "Database initialized successfully!"
         << endl;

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

    // Initialize PostgreSQL database
    if (!initializeDatabase()) {
        cerr << "Unable to initialize database." << endl;
        return 1;
    }

    httplib::Server server;

    // =====================================
    // SERVER CONFIGURATION
    // =====================================

    // =====================================
    // CORS CONFIGURATION
    // =====================================

    server.set_pre_routing_handler(
        [](const httplib::Request& req,
           httplib::Response& res) {

            const string origin =
                req.get_header_value("Origin");

            const bool allowedOrigin =
                origin == "http://localhost:5500" ||
                origin == "https://saikat-biswas-12.github.io";

            if (allowedOrigin) {
                res.set_header(
                    "Access-Control-Allow-Origin", origin
                );

                res.set_header(
                    "Access-Control-Allow-Credentials", "true"
                );

                res.set_header(
                    "Access-Control-Allow-Methods",
                    "GET, POST, PUT, DELETE, OPTIONS"
                );

                res.set_header(
                    "Access-Control-Allow-Headers", "Content-Type"
                );

                res.set_header("Vary", "Origin");
            }

            // Handle all CORS preflight requests
            if (req.method == "OPTIONS") {
                res.status = 204;
                return httplib::Server::HandlerResponse::Handled;
            }

            return httplib::Server::HandlerResponse::Unhandled;
        }
    );

    // Maximum request size: 6 MB
    server.set_payload_max_length(6 * 1024 * 1024);

    // Make uploaded images accessible
    if (!server.set_mount_point("/uploads", UPLOAD_DIRECTORY)) {
        cerr << "Failed to mount uploads directory!" << endl;
        closeDatabase();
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

        // Check duplicate email using PostgreSQL
        {
            lock_guard<mutex> lock(dbMutex);

            if (!ensurePostgreSQLConnection()) {
                sendError(res, 503, "Database temporarily unavailable.");
                return;
            }

            try {
                pqxx::work transaction(*pgDb);

                pqxx::result result = transaction.exec(
                    "SELECT id FROM users "
                    "WHERE LOWER(email) = LOWER($1) LIMIT 1;",
                    pqxx::params{email}
                );

                bool exists = !result.empty();

                transaction.commit();

                if (exists) {
                    sendError(res, 409,
                        "An account with this email already exists.");
                    return;
                }
            }
            catch (const exception& e) {
                cerr << "PostgreSQL email check error: "
                     << e.what() << endl;

                sendError(res, 500, "Database error.");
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

        // Save user in PostgreSQL
        {
            lock_guard<mutex> lock(dbMutex);

            if (!ensurePostgreSQLConnection()) {
                sendError(res, 503, "Database temporarily unavailable.");
                return;
            }

            try {
                pqxx::work transaction(*pgDb);

                pqxx::result result = transaction.exec(
                    "INSERT INTO users "
                    "(full_name, email, password_hash) "
                    "VALUES ($1, $2, $3) RETURNING id;",
                    pqxx::params{fullName, email, passwordHash}
                );

                long long userId = result[0][0].as<long long>();

                transaction.commit();

                response["success"] = true;
                response["message"] =
                    "Your UniTrace account has been created successfully.";

                response["user"]["id"] = userId;
                response["user"]["full_name"] = fullName;
                response["user"]["email"] = email;
                response["user"]["role"] = "user";
            }
            catch (const pqxx::unique_violation& e) {
                sendError(res, 409,
                    "An account with this email already exists.");
                return;
            }
            catch (const exception& e) {
                cerr << "PostgreSQL user registration error: "
                     << e.what() << endl;

                sendError(res, 500,
                    "Unable to create your account.");
                return;
            }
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

        // Find user in PostgreSQL
        long long userId = 0;
        string fullName;
        string storedHash;
        string role;

        {
            lock_guard<mutex> lock(dbMutex);

            if (!ensurePostgreSQLConnection()) {
                sendError(res, 503, "Database temporarily unavailable.");
                return;
            }

            try {
                pqxx::work transaction(*pgDb);

                pqxx::result result = transaction.exec(
                    "SELECT id, full_name, password_hash, role "
                    "FROM users WHERE email = LOWER($1) LIMIT 1;",
                    pqxx::params{email}
                );

                if (!result.empty()) {
                    userId = result[0]["id"].as<long long>();
                    fullName = result[0]["full_name"].as<string>();
                    storedHash = result[0]["password_hash"].as<string>();
                    role = result[0]["role"].as<string>();
                }

                transaction.commit();
            }
            catch (const exception& e) {
                cerr << "PostgreSQL login lookup error: "
                     << e.what() << endl;

                sendError(res, 500, "Database error.");
                return;
            }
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

        // Create session in PostgreSQL (expires after 7 days)
        {
            lock_guard<mutex> lock(dbMutex);

            if (!ensurePostgreSQLConnection()) {
                sendError(res, 503, "Database temporarily unavailable.");
                return;
            }

            try {
                pqxx::work transaction(*pgDb);

                transaction.exec(
                    "INSERT INTO sessions "
                    "(user_id, token_hash, expires_at) "
                    "VALUES ($1, $2, CURRENT_TIMESTAMP + INTERVAL '7 days');",
                    pqxx::params{userId, tokenHash}
                );

                transaction.commit();
            }
            catch (const exception& e) {
                cerr << "PostgreSQL session creation error: "
                     << e.what() << endl;

                sendError(res, 500, "Unable to create session.");
                return;
            }
        }

        // Set HttpOnly session cookie
        res.set_header(
            "Set-Cookie",
            "unitrace_session=" + sessionToken +
            "; HttpOnly; SameSite=None; Secure; Path=/; Max-Age=604800"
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

            if (!ensurePostgreSQLConnection()) {
                sendError(res, 503, "Database temporarily unavailable.");
                return;
            }

            try {
                pqxx::work transaction(*pgDb);

                pqxx::result result = transaction.exec(
                    "SELECT users.id, users.full_name, "
                    "users.email, users.role "
                    "FROM sessions "
                    "INNER JOIN users ON sessions.user_id = users.id "
                    "WHERE sessions.token_hash = $1 "
                    "AND sessions.expires_at > CURRENT_TIMESTAMP "
                    "LIMIT 1;",
                    pqxx::params{tokenHash}
                );

                if (result.empty()) {
                    transaction.commit();

                    sendError(res, 401,
                        "Session expired or invalid.");
                    return;
                }

                response["success"] = true;
                response["user"]["id"] =
                    result[0]["id"].as<long long>();

                response["user"]["full_name"] =
                    result[0]["full_name"].as<string>();

                response["user"]["email"] =
                    result[0]["email"].as<string>();

                response["user"]["role"] =
                    result[0]["role"].as<string>();

                transaction.commit();
            }
            catch (const exception& e) {
                cerr << "PostgreSQL session verification error: "
                     << e.what() << endl;

                sendError(res, 500, "Database error.");
                return;
            }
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

                if (!ensurePostgreSQLConnection()) {
                    sendError(res, 503, "Database temporarily unavailable.");
                    return;
                }

                try {
                    pqxx::work transaction(*pgDb);

                    transaction.exec(
                        "DELETE FROM sessions WHERE token_hash = $1;",
                        pqxx::params{tokenHash}
                    );

                    transaction.commit();
                }
                catch (const exception& e) {
                    cerr << "PostgreSQL logout error: "
                         << e.what() << endl;

                    sendError(res, 500,
                        "Unable to end session.");
                    return;
                }
            }
        }

        // Clear browser session cookie
        res.set_header(
            "Set-Cookie",
            "unitrace_session=; HttpOnly; SameSite=None; Secure; Path=/; Max-Age=0"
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

        if (!ensurePostgreSQLConnection()) {
            sendError(res, 503, "Database temporarily unavailable.");
            return;
        }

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

        try {
            pqxx::work transaction(*pgDb);

            pqxx::result sessionResult = transaction.exec(
                "SELECT user_id FROM sessions "
                "WHERE token_hash = $1 "
                "AND expires_at > CURRENT_TIMESTAMP "
                "LIMIT 1;",
                pqxx::params{tokenHash}
            );

            if (sessionResult.empty()) {
                transaction.commit();
                sendError(res, 401, "Session expired or invalid.");
                return;
            }

            userId = sessionResult[0]["user_id"].as<long long>();

            transaction.commit();
        }
        catch (const exception& e) {
            cerr << "PostgreSQL report session verification error: "
                 << e.what() << endl;

            sendError(res, 500, "Session verification failed.");
            return;
        }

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
        // =====================================
        // IMAGE VALIDATION
        // =====================================

        bool hasImage = req.form.has_file("image");

        string imagePath = "";
        string imagePublicId = "";
        string imageExtension = "";

        httplib::FormData imageFile;

        if (hasImage) {

            imageFile = req.form.get_file("image");

            if (imageFile.content.size() > 5 * 1024 * 1024) {
                sendError(res, 400, "Image size must not exceed 5 MB.");
                return;
            }

            if (imageFile.content.empty()) {
                sendError(res, 400, "The selected image is empty.");
                return;
            }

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

        long long reportId = 0;

        try {
            pqxx::work transaction(*pgDb);

            pqxx::result result = transaction.exec(
                "INSERT INTO reports "
                "(status, name, category, location, item_date, "
                "description, contact, user_id) "
                "VALUES ($1, $2, $3, $4, $5, $6, $7, $8) "
                "RETURNING id;",
                pqxx::params{
                    status, name, category, location,
                    date, description, contact, userId
                }
            );

            reportId = result[0]["id"].as<long long>();

            transaction.commit();
        }
        catch (const exception& e) {
            cerr << "PostgreSQL report insertion error: "
                 << e.what() << endl;

            sendError(res, 500, "Failed to save report.");
            return;
        }

        // =====================================
        // UPLOAD IMAGE TO CLOUDINARY
        // =====================================

        if (hasImage) {

            string fileName =
                "report_" + to_string(reportId) + imageExtension;

            string uploadError;

            if (!uploadToCloudinary(
                    imageFile.content,
                    fileName,
                    imageFile.content_type,
                    reportId,
                    imagePath,
                    imagePublicId,
                    uploadError
                )) {

                cerr << "Cloudinary upload error: "
                     << uploadError << endl;

                try {
                    pqxx::work transaction(*pgDb);

                    transaction.exec(
                        "DELETE FROM reports WHERE id = $1;",
                        pqxx::params{reportId}
                    );

                    transaction.commit();
                }
                catch (const exception& e) {
                    cerr << "PostgreSQL report cleanup error: "
                         << e.what() << endl;
                }

                sendError(res, 502, "Image upload failed. Please try again.");
                return;
            }

            // Save Cloudinary URL and public ID in PostgreSQL
            try {
                pqxx::work transaction(*pgDb);

                transaction.exec(
                    "UPDATE reports "
                    "SET image_path = $1, image_public_id = $2 "
                    "WHERE id = $3;",
                    pqxx::params{
                        imagePath,
                        imagePublicId,
                        reportId
                    }
                );

                transaction.commit();
            }
            catch (const exception& e) {
                cerr << "PostgreSQL Cloudinary information update error: "
                     << e.what() << endl;

                string deleteError;

                if (!deleteFromCloudinary(imagePublicId, deleteError)) {
                    cerr << "Cloudinary cleanup error: "
                         << deleteError << endl;
                }

                try {
                    pqxx::work transaction(*pgDb);

                    transaction.exec(
                        "DELETE FROM reports WHERE id = $1;",
                        pqxx::params{reportId}
                    );

                    transaction.commit();
                }
                catch (const exception& cleanupError) {
                    cerr << "PostgreSQL report cleanup error: "
                         << cleanupError.what() << endl;
                }

                sendError(res, 500, "Failed to save image information.");
                return;
            }
        }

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

        if (!ensurePostgreSQLConnection()) {
            sendError(res, 503, "Database temporarily unavailable.");
            return;
        }

        try {
            pqxx::work transaction(*pgDb);

            pqxx::result result = transaction.exec(
                "SELECT id, status, name, category, location, "
                "item_date, description, created_at, image_path, contact "
                "FROM reports ORDER BY id DESC;"
            );

            json reports = json::array();

            for (const auto& row : result) {
                json report;

                report["id"] = row["id"].as<long long>();
                report["status"] = row["status"].as<string>();
                report["name"] = row["name"].as<string>();
                report["category"] = row["category"].as<string>();
                report["location"] = row["location"].as<string>();
                report["date"] = row["item_date"].as<string>();

                report["description"] =
                    row["description"].is_null()
                        ? ""
                        : row["description"].as<string>();

                report["created_at"] =
                    row["created_at"].as<string>();

                report["contact"] =
                    row["contact"].is_null()
                        ? ""
                        : row["contact"].as<string>();

                report["image_path"] =
                    row["image_path"].is_null()
                        ? json(nullptr)
                        : json(row["image_path"].as<string>());

                reports.push_back(report);
            }

            transaction.commit();

            res.set_content(reports.dump(), "application/json");
        }
        catch (const exception& e) {
            cerr << "PostgreSQL get reports error: "
                 << e.what() << endl;

            sendError(res, 500, "Failed to retrieve reports.");
            return;
        }
    });

	    // =====================================
    // GET MY REPORTS API
    // =====================================

    server.Get("/api/my-reports", [](const httplib::Request& req,
                                     httplib::Response& res) {

        lock_guard<mutex> lock(dbMutex);

        if (!ensurePostgreSQLConnection()) {
            sendError(res, 503, "Database temporarily unavailable.");
            return;
        }

        // VERIFY USER SESSION AND RETRIEVE REPORTS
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

        try {
            pqxx::work transaction(*pgDb);

            pqxx::result sessionResult = transaction.exec(
                "SELECT user_id FROM sessions "
                "WHERE token_hash = $1 "
                "AND expires_at > CURRENT_TIMESTAMP "
                "LIMIT 1;",
                pqxx::params{tokenHash}
            );

            if (sessionResult.empty()) {
                transaction.commit();
                sendError(res, 401, "Session expired or invalid.");
                return;
            }

            long long userId =
                sessionResult[0]["user_id"].as<long long>();

            pqxx::result result = transaction.exec(
                "SELECT id, status, name, category, location, "
                "item_date, description, created_at, image_path, contact "
                "FROM reports WHERE user_id = $1 "
                "ORDER BY id DESC;",
                pqxx::params{userId}
            );

            json reports = json::array();

            for (const auto& row : result) {
                json report;

                report["id"] = row["id"].as<long long>();
                report["status"] = row["status"].as<string>();
                report["name"] = row["name"].as<string>();
                report["category"] = row["category"].as<string>();
                report["location"] = row["location"].as<string>();
                report["date"] = row["item_date"].as<string>();

                report["description"] =
                    row["description"].is_null()
                        ? ""
                        : row["description"].as<string>();

                report["created_at"] =
                    row["created_at"].as<string>();

                report["contact"] =
                    row["contact"].is_null()
                        ? ""
                        : row["contact"].as<string>();

                report["image_path"] =
                    row["image_path"].is_null()
                        ? json(nullptr)
                        : json(row["image_path"].as<string>());

                reports.push_back(report);
            }

            transaction.commit();

            res.set_content(reports.dump(), "application/json");
        }
        catch (const exception& e) {
            cerr << "PostgreSQL my reports error: "
                 << e.what() << endl;

            sendError(res, 500, "Failed to retrieve your reports.");
            return;
        }
    });

// =====================================
// GET SINGLE REPORT BY ID
// =====================================

server.Get(R"(/api/reports/(\d+))",
    [](const httplib::Request& req, httplib::Response& res) {

        lock_guard<mutex> lock(dbMutex);

        if (!ensurePostgreSQLConnection()) {
            sendError(res, 503, "Database temporarily unavailable.");
            return;
        }

        long long reportId = stoll(req.matches[1].str());

        try {
            pqxx::work transaction(*pgDb);

            pqxx::result result = transaction.exec(
                "SELECT id, status, name, category, location, "
                "item_date, description, created_at, image_path, contact "
                "FROM reports WHERE id = $1 LIMIT 1;",
                pqxx::params{reportId}
            );

            if (result.empty()) {
                transaction.commit();
                sendError(res, 404, "Report not found.");
                return;
            }

            const auto& row = result[0];

            json report;

            report["id"] = row["id"].as<long long>();
            report["status"] = row["status"].as<string>();
            report["name"] = row["name"].as<string>();
            report["category"] = row["category"].as<string>();
            report["location"] = row["location"].as<string>();
            report["date"] = row["item_date"].as<string>();

            report["description"] =
                row["description"].is_null()
                    ? ""
                    : row["description"].as<string>();

            report["created_at"] = row["created_at"].as<string>();

            report["contact"] =
                row["contact"].is_null()
                    ? ""
                    : row["contact"].as<string>();

            report["image_path"] =
                row["image_path"].is_null()
                    ? json(nullptr)
                    : json(row["image_path"].as<string>());

            transaction.commit();

            res.set_content(report.dump(), "application/json");
        }
        catch (const exception& e) {
            cerr << "PostgreSQL single report error: "
                 << e.what() << endl;

            sendError(res, 500, "Failed to retrieve report.");
            return;
        }
    }
);

    // =====================================
    // DELETE MY REPORT API
    // =====================================

    server.Delete(R"(/api/reports/(\d+))",
        [](const httplib::Request& req,
           httplib::Response& res) {

            lock_guard<mutex> lock(dbMutex);

            if (!ensurePostgreSQLConnection()) {
                sendError(res, 503, "Database temporarily unavailable.");
                return;
            }

            string cookieHeader = req.get_header_value("Cookie");
            const string cookieName = "unitrace_session=";

            size_t cookiePosition = cookieHeader.find(cookieName);

            if (cookiePosition == string::npos) {
                sendError(res, 401, "Please log in to delete a report.");
                return;
            }

            size_t tokenStart = cookiePosition + cookieName.length();
            size_t tokenEnd = cookieHeader.find(';', tokenStart);

            string sessionToken = cookieHeader.substr(
                tokenStart,
                tokenEnd == string::npos
                    ? string::npos
                    : tokenEnd - tokenStart
            );

            if (sessionToken.empty() || sessionToken.length() != 64) {
                sendError(res, 401, "Invalid session.");
                return;
            }

            string tokenHash = hashSessionToken(sessionToken);
            long long reportId = stoll(req.matches[1].str());

            try {
                string imagePublicId;

                {
                    pqxx::work transaction(*pgDb);

                    pqxx::result sessionResult = transaction.exec(
                        "SELECT user_id FROM sessions "
                        "WHERE token_hash = $1 "
                        "AND expires_at > CURRENT_TIMESTAMP "
                        "LIMIT 1;",
                        pqxx::params{tokenHash}
                    );

                    if (sessionResult.empty()) {
                        transaction.commit();
                        sendError(res, 401, "Session expired or invalid.");
                        return;
                    }

                    long long userId =
                        sessionResult[0]["user_id"].as<long long>();

                    pqxx::result reportResult = transaction.exec(
                        "SELECT image_public_id FROM reports "
                        "WHERE id = $1 AND user_id = $2;",
                        pqxx::params{reportId, userId}
                    );

                    if (reportResult.empty()) {
                        transaction.commit();
                        sendError(res, 404, "Report not found.");
                        return;
                    }

                    if (!reportResult[0]["image_public_id"].is_null()) {
                        imagePublicId =
                            reportResult[0]["image_public_id"].as<string>();
                    }

                    transaction.exec(
                        "DELETE FROM reports "
                        "WHERE id = $1 AND user_id = $2;",
                        pqxx::params{reportId, userId}
                    );

                    transaction.commit();
                }

                // Delete image from Cloudinary after database deletion
                if (!imagePublicId.empty()) {
                    string deleteError;

                    if (!deleteFromCloudinary(
                            imagePublicId,
                            deleteError
                        )) {
                        cerr << "Cloudinary image cleanup failed for report "
                             << reportId << ": "
                             << deleteError << endl;
                    }
                }

                json response = {
                    {"success", true},
                    {"message", "Report deleted successfully."}
                };

                res.set_content(response.dump(), "application/json");
            }
            catch (const exception& e) {
                cerr << "PostgreSQL report deletion error: "
                     << e.what() << endl;

                sendError(res, 500, "Failed to delete report.");
                return;
            }
        }
    );

    // =====================================
    // UPDATE MY REPORT API
    // =====================================

    server.Put(R"(/api/reports/(\d+))",
        [](const httplib::Request& req,
           httplib::Response& res) {

            lock_guard<mutex> lock(dbMutex);

            if (!ensurePostgreSQLConnection()) {
                sendError(res, 503, "Database temporarily unavailable.");
                return;
            }

            // VERIFY USER SESSION
            string cookieHeader = req.get_header_value("Cookie");
            const string cookieName = "unitrace_session=";

            size_t cookiePosition = cookieHeader.find(cookieName);

            if (cookiePosition == string::npos) {
                sendError(res, 401, "Please log in to edit a report.");
                return;
            }

            size_t tokenStart = cookiePosition + cookieName.length();
            size_t tokenEnd = cookieHeader.find(';', tokenStart);

            string sessionToken = cookieHeader.substr(
                tokenStart,
                tokenEnd == string::npos
                    ? string::npos
                    : tokenEnd - tokenStart
            );

            if (sessionToken.empty() || sessionToken.length() != 64) {
                sendError(res, 401, "Invalid session.");
                return;
            }

            string tokenHash = hashSessionToken(sessionToken);
            long long reportId = stoll(req.matches[1].str());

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
                "status", "name", "category", "location",
                "date", "description", "contact"
            };

            for (const string& field : requiredFields) {
                if (!requestData.contains(field) ||
                    !requestData[field].is_string() ||
                    requestData[field].get<string>().empty()) {

                    sendError(res, 400, "Missing or invalid field: " + field);
                    return;
                }
            }

            string status = requestData["status"].get<string>();
            string name = requestData["name"].get<string>();
            string category = requestData["category"].get<string>();
            string location = requestData["location"].get<string>();
            string date = requestData["date"].get<string>();
            string description = requestData["description"].get<string>();
            string contact = requestData["contact"].get<string>();

            if (status != "lost" && status != "found") {
                sendError(res, 400, "Invalid report status.");
                return;
            }

            // VERIFY SESSION AND UPDATE ONLY THE OWNER'S REPORT
            try {
                pqxx::work transaction(*pgDb);

                pqxx::result sessionResult = transaction.exec(
                    "SELECT user_id FROM sessions "
                    "WHERE token_hash = $1 "
                    "AND expires_at > CURRENT_TIMESTAMP "
                    "LIMIT 1;",
                    pqxx::params{tokenHash}
                );

                if (sessionResult.empty()) {
                    transaction.commit();
                    sendError(res, 401, "Session expired or invalid.");
                    return;
                }

                long long userId =
                    sessionResult[0]["user_id"].as<long long>();

                pqxx::result updateResult = transaction.exec(
                    "UPDATE reports SET "
                    "status = $1, name = $2, category = $3, "
                    "location = $4, item_date = $5, "
                    "description = $6, contact = $7 "
                    "WHERE id = $8 AND user_id = $9;",
                    pqxx::params{
                        status, name, category, location,
                        date, description, contact,
                        reportId, userId
                    }
                );

                if (updateResult.affected_rows() == 0) {
                    transaction.commit();
                    sendError(res, 404,
                        "Report not found or you do not own it.");
                    return;
                }

                transaction.commit();

                json response = {
                    {"success", true},
                    {"message", "Report updated successfully."}
                };

                res.set_content(response.dump(), "application/json");
            }
            catch (const exception& e) {
                cerr << "PostgreSQL report update error: "
                     << e.what() << endl;

                sendError(res, 500, "Failed to update report.");
                return;
            }
        }
    );

    // =====================================
    // START SERVER
    // =====================================
    cout << endl;

    const char* portEnvironment = getenv("PORT");

    int port = 8080;

    if (portEnvironment != nullptr) {
        port = atoi(portEnvironment);
    }

    cout << "================================" << endl;
    cout << "          UniTrace API          " << endl;
    cout << "================================" << endl;
    cout << "Server Port: " << port << endl;
    cout << "Health:      /api/health" << endl;
    cout << "Reports:     /api/reports" << endl;
    cout << "Uploads:     /uploads/" << endl;
    cout << "================================" << endl;
    cout << "Server is starting..." << endl;

    bool serverStarted = server.listen("0.0.0.0", port);

    if (!serverStarted) {
        cerr << "Server failed to start. Is port 8080 already in use?"
             << endl;
    }

    // Close PostgreSQL database
    {
        lock_guard<mutex> lock(dbMutex);
        closeDatabase();
    }

    return serverStarted ? 0 : 1;
}
