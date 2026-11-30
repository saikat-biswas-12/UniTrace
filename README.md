
# UniTrace – Smart Campus Lost & Found System

UniTrace is a web-based Smart Campus Lost & Found Management System designed to help university students report, find, and manage lost or found belongings easily.

## Features

- User Registration and Login
- Secure Session Management
- Submit Lost and Found Reports
- Upload Item Images
- Browse All Reports
- View Detailed Item Information
- Manage Personal Reports
- Edit and Delete Reports
- Responsive User Interface

## Technologies Used

### Frontend
- HTML5
- CSS3
- JavaScript

### Backend
- C++
- SQLite
- cpp-httplib
- nlohmann/json
- libsodium

## Project Structure

```text
UniTrace/
├── backend/
│   ├── include/
│   ├── migrations/
│   ├── src/
│   └── uploads/
├── frontend/
│   ├── assets/
│   ├── css/
│   ├── js/
│   └── *.html
├── .gitignore
└── README.md
```

## Running Locally

Start the backend:

```bash
./backend/unitrace
```

Start the frontend in another terminal:

```bash
cd frontend
python3 -m http.server 5500
```

Open in your browser:

http://localhost:5500

## Developer

Developed as a CSE project.

## Project Status

Under development.
