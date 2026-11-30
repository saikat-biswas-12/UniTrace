
// =====================================
// UniTrace - AUTHENTICATION
// =====================================

const API_URL = "http://localhost:8080/api";

// Elements
const loginTab = document.getElementById("loginTab");
const registerTab = document.getElementById("registerTab");

const loginForm = document.getElementById("loginForm");
const registerForm = document.getElementById("registerForm");

const authTitle = document.getElementById("authTitle");
const authSubtitle = document.getElementById("authSubtitle");

const showRegister = document.getElementById("showRegister");
const showLogin = document.getElementById("showLogin");

const loginMessage = document.getElementById("loginMessage");
const registerMessage = document.getElementById("registerMessage");


// =====================================
// MESSAGE HANDLER
// =====================================

function showMessage(element, message, type) {

    element.textContent = message;

    element.className = "auth-message";

    if (type) {
        element.classList.add(type);
    }
}


// =====================================
// SWITCH AUTH TABS
// =====================================

function switchTab(tab) {

    const isLogin = tab === "login";

    loginForm.hidden = !isLogin;
    registerForm.hidden = isLogin;

    loginTab.classList.toggle("active", isLogin);
    registerTab.classList.toggle("active", !isLogin);

    authTitle.textContent = isLogin
        ? "Welcome back"
        : "Create your account";

    authSubtitle.textContent = isLogin
        ? "Sign in to continue to UniTrace."
        : "Join your campus community today.";

    showMessage(loginMessage, "", "");
    showMessage(registerMessage, "", "");
}


loginTab.addEventListener("click", function () {
    switchTab("login");
});

registerTab.addEventListener("click", function () {
    switchTab("register");
});

showRegister.addEventListener("click", function () {
    switchTab("register");
});

showLogin.addEventListener("click", function () {
    switchTab("login");
});


// =====================================
// LOGIN API
// =====================================

loginForm.addEventListener("submit", async function (event) {

    event.preventDefault();

    const email =
        document.getElementById("loginEmail").value.trim();

    const password =
        document.getElementById("loginPassword").value;

    const submitButton =
        loginForm.querySelector(".auth-submit");

    submitButton.disabled = true;
    submitButton.textContent = "Signing in...";

    showMessage(loginMessage, "", "");

    try {

        const response = await fetch(
            `${API_URL}/auth/login`,
            {
                method: "POST",

                credentials: "include",

                headers: {
                    "Content-Type": "application/json"
                },

                body: JSON.stringify({
                    email: email,
                    password: password
                })
            }
        );

        const data = await response.json();

        if (!response.ok) {

            throw new Error(
                data.message || "Login failed. Please try again."
            );
        }

        if (!data.success || !data.user) {
            throw new Error("Unexpected server response.");
        }

        showMessage(
            loginMessage,
            "Login successful! Redirecting...",
            "success"
        );

        // Redirect after successful login
        window.location.href = "index.html";

    }
    catch (error) {

        showMessage(
            loginMessage,
            error.message || "Unable to connect to the server.",
            "error"
        );

    }
    finally {

        submitButton.disabled = false;
        submitButton.textContent = "Log in to UniTrace";

    }

});


// =====================================
// REGISTRATION API
// =====================================

registerForm.addEventListener("submit", async function (event) {

    event.preventDefault();

    const fullName =
        document.getElementById("registerName").value.trim();

    const email =
        document.getElementById("registerEmail").value.trim();

    const password =
        document.getElementById("registerPassword").value;

    const submitButton =
        registerForm.querySelector(".auth-submit");

    submitButton.disabled = true;
    submitButton.textContent = "Creating account...";

    showMessage(registerMessage, "", "");

    try {

        const response = await fetch(
            `${API_URL}/auth/register`,
            {
                method: "POST",

                credentials: "include",

                headers: {
                    "Content-Type": "application/json"
                },

                body: JSON.stringify({
                    full_name: fullName,
                    email: email,
                    password: password
                })
            }
        );

        const data = await response.json();

        if (!response.ok) {

            throw new Error(
                data.message || "Registration failed. Please try again."
            );
        }

        if (!data.success) {
            throw new Error("Unable to create your account.");
        }

        showMessage(
            registerMessage,
            data.message || "Account created successfully! Please log in.",
            "success"
        );

        // Prepare login form
        document.getElementById("loginEmail").value = email;

        registerForm.reset();

        // Switch to login after a short delay
        setTimeout(function () {

            switchTab("login");

            showMessage(
                loginMessage,
                "Your account is ready. Please log in.",
                "success"
            );

        }, 1200);

    }
    catch (error) {

        showMessage(
            registerMessage,
            error.message || "Unable to connect to the server.",
            "error"
        );

    }
    finally {

        submitButton.disabled = false;
        submitButton.textContent = "Create my account";

    }

});
