
const API_URL = "http://localhost:8080/api";

// =====================================
// LOAD USER PROFILE
// =====================================

async function loadUserProfile() {

    try {

        const response = await fetch(`${API_URL}/auth/me`, {
            method: "GET",
            credentials: "include"
        });

        if (!response.ok) {
            window.location.href = "auth.html";
            return;
        }

        const data = await response.json();

        if (!data.success || !data.user) {
            window.location.href = "auth.html";
            return;
        }

        const user = data.user;

        document.getElementById("profileName").textContent =
            user.full_name;

        document.getElementById("fullName").textContent =
            user.full_name;

        document.getElementById("emailAddress").textContent =
            user.email;

        document.getElementById("accountRole").textContent =
            user.role.toUpperCase();

        document.getElementById("profileAvatar").textContent =
            user.full_name.trim().charAt(0).toUpperCase();

    } catch (error) {

        console.error("Profile Loading Error:", error);

        alert("Unable to load your profile.");

    }

}


// =====================================
// LOGOUT
// =====================================

document.getElementById("logoutButton").addEventListener(
    "click",
    async function() {

        try {

            await fetch(`${API_URL}/auth/logout`, {
                method: "POST",
                headers: {
                    "Content-Type": "application/json"
                },
                credentials: "include",
                body: JSON.stringify({})
            });

            window.location.href = "auth.html";

        } catch (error) {

            console.error("Logout Error:", error);

        }

    }
);


// =====================================
// INITIALIZE PROFILE
// =====================================

loadUserProfile();
