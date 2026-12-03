
const reportsGrid = document.getElementById("myReportsGrid");
const totalReports = document.getElementById("totalReports");
const lostReports = document.getElementById("lostReports");
const foundReports = document.getElementById("foundReports");
const emptyMessage = document.getElementById("myReportsEmpty");
const loadingMessage = document.getElementById("reportsLoading");


// =====================================
// LOAD USER SESSION
// =====================================

async function checkUserSession() {

    try {

        const response = await fetch(`${API_URL}/auth/me`, {
            credentials: "include"
        });

        if (!response.ok) {
            window.location.href = "auth.html";
            return false;
        }

        const data = await response.json();

        if (!data.success || !data.user) {
            window.location.href = "auth.html";
            return false;
        }

        // Profile name
        document.getElementById("profileDropdownName").textContent =
            data.user.full_name;

        // Profile email
        document.getElementById("profileDropdownEmail").textContent =
            data.user.email;

        // Profile avatar initial
        document.getElementById("profileInitial").textContent =
            data.user.full_name.trim().charAt(0).toUpperCase();

        return true;

    } catch (error) {

        console.error("Session error:", error);

        window.location.href = "auth.html";
        return false;
    }
}


// =====================================
// CREATE REPORT CARD
// =====================================

function createMyReportCard(report) {

    const card = document.createElement("article");
    card.className = "report-card";

    const imageContainer = document.createElement("div");
    imageContainer.className = "item-placeholder";

    const labels = {
        electronics: "ELECTRONICS",
        accessories: "ACCESSORIES",
        documents: "DOCUMENTS",
        other: "OTHER ITEM"
    };

    if (report.image_path) {

        const image = document.createElement("img");

        image.src = report.image_path.startsWith("http") ? report.image_path : `${API_URL.replace(/\/api$/, "")}/${report.image_path}`;
        image.alt = report.name;
        image.className = "report-card-image";

        image.onerror = function() {
            image.remove();
            imageContainer.textContent =
                labels[report.category] || "ITEM";
        };

        imageContainer.appendChild(image);

    } else {

        imageContainer.textContent =
            labels[report.category] || "ITEM";
    }


    const details = document.createElement("div");
    details.className = "report-details";

    const meta = document.createElement("div");
    meta.className = "report-meta";

    const tag = document.createElement("span");

    tag.className = "report-tag " +
        (report.status === "lost" ? "lost-tag" : "found-tag");

    tag.textContent = report.status.toUpperCase();

    const category = document.createElement("span");
    category.textContent =
        labels[report.category] || "OTHER";

    meta.append(tag, category);


    const title = document.createElement("h3");
    title.textContent = report.name;

    const location = document.createElement("p");
    location.textContent = report.location;


    const bottom = document.createElement("div");
    bottom.className = "report-bottom";

    const date = document.createElement("span");
    date.textContent = report.date;

    const description = document.createElement("span");
    description.textContent = "My report";

    bottom.append(date, description);

	const deleteButton = document.createElement("button");

deleteButton.type = "button";
deleteButton.textContent = "Delete";
deleteButton.className = "delete-report-button";

deleteButton.addEventListener("click", async function(event) {

    event.stopPropagation();

    const confirmDelete = window.confirm(
        "Are you sure you want to delete this report?"
    );

    if (!confirmDelete) {
        return;
    }

    try {

        const response = await fetch(
            `${API_URL}/reports/${report.id}`,
            {
                method: "DELETE",
                credentials: "include"
            }
        );

        const data = await response.json();

        if (!response.ok) {
            alert(data.message || "Unable to delete report.");
            return;
        }

      card.remove();

// Update Lost and Found counters
if (report.status === "lost") {
    lostReports.textContent =
        Math.max(0, Number(lostReports.textContent) - 1);
}

if (report.status === "found") {
    foundReports.textContent =
        Math.max(0, Number(foundReports.textContent) - 1);
}

totalReports.textContent =
    Number(totalReports.textContent) - 1;
        if (Number(totalReports.textContent) === 0) {
            emptyMessage.hidden = false;
        }

        alert("Report deleted successfully.");

    } catch (error) {

        console.error("Delete Error:", error);

        alert("Something went wrong. Please try again.");

    }

});
const editButton = document.createElement("button");

editButton.type = "button";
editButton.textContent = "Edit";
editButton.className = "edit-report-button";

editButton.addEventListener("click", function(event) {

    event.stopPropagation();

    const editData = {
        id: report.id,
        status: report.status,
        name: report.name,
        category: report.category,
        location: report.location,
        date: report.date,
        description: report.description,
        contact: report.contact
    };

    sessionStorage.setItem(
        "editReport",
        JSON.stringify(editData)
    );

    window.location.href =
        `edit-report.html?id=${report.id}`;

});
bottom.append(editButton, deleteButton);
    details.append(meta, title, location, bottom);

    card.append(imageContainer, details);


    card.style.cursor = "pointer";

    card.addEventListener("click", function() {

        window.location.href =
            `details.html?id=${encodeURIComponent(report.id)}`;

    });

    return card;
}


// =====================================
// LOAD MY REPORTS
// =====================================

async function loadMyReports() {

    try {

        const response = await fetch(`${API_URL}/my-reports`, {
            method: "GET",
            credentials: "include"
        });

        if (response.status === 401) {
            window.location.href = "auth.html";
            return;
        }

        if (!response.ok) {
            throw new Error("Failed to load reports.");
        }

        const reports = await response.json();

		const lostCount = reports.filter(function(report) {
    return report.status === "lost";
}).length;

const foundCount = reports.filter(function(report) {
    return report.status === "found";
}).length;

lostReports.textContent = lostCount;
foundReports.textContent = foundCount;

        reportsGrid.innerHTML = "";

        totalReports.textContent = reports.length;

        loadingMessage.hidden = true;

        if (reports.length === 0) {

            emptyMessage.hidden = false;
            return;
        }

        emptyMessage.hidden = true;

        reports.forEach(function(report) {

            const card = createMyReportCard(report);

            reportsGrid.appendChild(card);

        });

    } catch (error) {

        console.error("My Reports Error:", error);

        loadingMessage.textContent =
            "Unable to load your reports. Please try again.";

    }
}

// =====================================
// PROFILE DROPDOWN
// =====================================

const profileButton = document.getElementById("profileButton");
const profileDropdown = document.getElementById("profileDropdown");
const profileMenu = document.getElementById("profileMenu");

profileButton.addEventListener("click", function(event) {

    event.stopPropagation();

    const isOpen = !profileDropdown.hidden;

    profileDropdown.hidden = isOpen;

    profileButton.setAttribute(
        "aria-expanded",
        String(!isOpen)
    );

});

// Close dropdown when clicking outside
document.addEventListener("click", function(event) {

    if (!profileMenu.contains(event.target)) {

        profileDropdown.hidden = true;

        profileButton.setAttribute(
            "aria-expanded",
            "false"
        );

    }

});

// Close dropdown with Escape key
document.addEventListener("keydown", function(event) {

    if (event.key === "Escape") {

        profileDropdown.hidden = true;

        profileButton.setAttribute(
            "aria-expanded",
            "false"
        );

    }

});

// =====================================
// LOGOUT
// =====================================

document.getElementById("logoutButton").addEventListener("click", async function() {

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

        console.error("Logout error:", error);
    }

});


// =====================================
// INITIALIZE PAGE
// =====================================

async function initializeMyReports() {

    const loggedIn = await checkUserSession();

    if (loggedIn) {
        await loadMyReports();
    }

}

initializeMyReports();
