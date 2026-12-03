
// =====================================
// UniTrace - FRONTEND FUNCTIONALITY
// =====================================

const searchForm = document.getElementById("searchForm");
const searchInput = document.getElementById("searchInput");
const categoryFilter = document.getElementById("categoryFilter");
const statusFilter = document.getElementById("statusFilter");

const reportsGrid = document.getElementById("reportsGrid");
const noResults = document.getElementById("noResults");

const reportForm = document.getElementById("reportForm");
const formMessage = document.getElementById("formMessage");
// Image Upload Elements
const itemImage = document.getElementById("itemImage");
const imagePreview = document.getElementById("imagePreview");
const imagePreviewWrap = document.getElementById("imagePreviewWrap");
const removeImageButton = document.getElementById("removeImageButton");

let selectedImage = null;
let imagePreviewURL = null;


// =====================================
// NORMALIZE REPORT DATA
// =====================================

function normalizeReport(report) {
    return {
        id: report.id,
        status: String(report.status).toLowerCase(),
        name: report.name,
        category: String(report.category).toLowerCase(),
        location: report.location,
        date: report.date,
        description: report.description || "",
        image_path: report.image_path || null
    };
}


// =====================================
// CREATE REPORT CARD
// =====================================


function createReportCard(report) {

    report = normalizeReport(report);

    const card = document.createElement("article");
    card.className = "report-card";

    card.dataset.category = report.category;
    card.dataset.status = report.status;

    // =====================================
    // IMAGE / PLACEHOLDER
    // =====================================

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

    // =====================================
    // REPORT DETAILS
    // =====================================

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
    description.textContent = "User report";

    bottom.append(date, description);

    details.append(meta, title, location, bottom);

    card.append(imageContainer, details);

    // =====================================
    // MAKE CARD CLICKABLE
    // =====================================

    if (report.id !== undefined && report.id !== null) {

        card.style.cursor = "pointer";
        card.setAttribute("role", "link");
        card.setAttribute("tabindex", "0");

        function openDetails() {

            window.location.href =
                `details.html?id=${encodeURIComponent(report.id)}`;
        }

        card.addEventListener("click", openDetails);

        card.addEventListener("keydown", function(event) {

            if (event.key === "Enter" || event.key === " ") {

                event.preventDefault();
                openDetails();
            }
        });
    }

    return card;
}



// =====================================
// LOAD REPORTS FROM BACKEND
// =====================================


async function loadReports() {

    try {

        const response = await fetch(`${API_URL}/reports`);

        if (!response.ok) {
            throw new Error("Unable to load reports.");
        }

        const data = await response.json();

        // Remove previously loaded backend reports
        document.querySelectorAll(".backend-report").forEach(card => {
            card.remove();
        });

        // Backend returns a direct JSON array
        const reports = Array.isArray(data) ? data : [];

        reports.forEach(report => {

            const normalizedReport = normalizeReport(report);

            const card = createReportCard(normalizedReport);

            card.classList.add("backend-report");

            reportsGrid.prepend(card);
        });

        filterReports();

        console.log("Reports loaded from database:", reports.length);

    } catch (error) {

        console.error("Backend connection error:", error);

        formMessage.textContent =
            "Unable to connect to the server. Please start the UniTrace backend.";

        formMessage.style.color = "#B45309";
    }
}




// =====================================
// SEARCH AND FILTER
// =====================================


function filterReports() {

    const searchText = searchInput.value.toLowerCase().trim();

    const selectedCategory = categoryFilter.value.toLowerCase();
    const selectedStatus = statusFilter.value.toLowerCase();

    const cards = document.querySelectorAll(".report-card");

    let visibleCount = 0;

    cards.forEach(function(card) {

        const titleElement = card.querySelector("h3");
        const locationElement = card.querySelector(".report-details > p");

        const name = titleElement
            ? titleElement.textContent.toLowerCase()
            : "";

        const location = locationElement
            ? locationElement.textContent.toLowerCase()
            : "";

        const category = (card.dataset.category || "").toLowerCase();

        const status = (
            card.dataset.status ||
            card.querySelector(".report-tag")?.textContent ||
            ""
        ).toLowerCase().trim();

        const matchesSearch =
            name.includes(searchText) ||
            location.includes(searchText);

        const matchesCategory =
            !selectedCategory ||
            category === selectedCategory;

        const matchesStatus =
            !selectedStatus ||
            status === selectedStatus;

        const isVisible =
            matchesSearch &&
            matchesCategory &&
            matchesStatus;

        card.style.display = isVisible ? "" : "none";

        if (isVisible) {
            visibleCount++;
        }

    });

    noResults.hidden = visibleCount > 0;

}


searchForm.addEventListener("submit", function(event) {

    event.preventDefault();
    filterReports();

});

categoryFilter.addEventListener("change", filterReports);

statusFilter.addEventListener("change", filterReports);


// =====================================
// SUBMIT REPORT TO C++ BACKEND
// =====================================

reportForm.addEventListener("submit", async function(event) {

    event.preventDefault();

    const submitButton = reportForm.querySelector(
        'button[type="submit"], input[type="submit"]'
    );

   const report = {

    status: document.getElementById("reportStatus").value.toLowerCase(),

    name: document.getElementById("itemName").value.trim(),

    category: document.getElementById("itemCategory").value,

    location: document.getElementById("itemLocation").value.trim(),

    date: document.getElementById("itemDate").value,

    description: document.getElementById("itemDescription").value.trim()

};
    if (
        !report.name ||
        !report.category ||
        !report.location ||
        !report.date ||
        !report.description
    ) {

        formMessage.textContent =
            "Please complete all required fields.";

        formMessage.style.color = "#B45309";

        return;
    }


    try {

        formMessage.textContent = "Submitting your report...";
        formMessage.style.color = "#2864A8";

        if (submitButton) {
            submitButton.disabled = true;
        }

        const formData = new FormData();

formData.append("status", report.status);
formData.append("name", report.name);
formData.append("category", report.category);
formData.append("location", report.location);
formData.append("date", report.date);
formData.append("description", report.description);
formData.append(
    "contact",
    document.getElementById("itemContact").value.trim()
);

// Add image if selected
if (selectedImage) {
    formData.append("image", selectedImage);
}


const response = await fetch(`${API_URL}/reports`, {

    method: "POST",

    credentials: "include",

    body: formData

});



        const result = await response.json();

        if (!response.ok) {
            throw new Error(result.message || result.error || "Report submission failed.");
        }


        formMessage.textContent =
            "Your report has been saved successfully!";

        formMessage.style.color = "#237A57";


        reportForm.reset();

        // Clear image preview after successful submission
        selectedImage = null;

        if (imagePreviewURL) {
            URL.revokeObjectURL(imagePreviewURL);
            imagePreviewURL = null;
        }

        imagePreview.src = "";
        imagePreviewWrap.hidden = true;
        itemImage.value = "";

        // Reload reports from PostgreSQL
        await loadReports();

        searchInput.value = "";
        categoryFilter.value = "";
		statusFilter.value = "";

        filterReports();

        document.getElementById("recent-reports")
            .scrollIntoView({ behavior: "smooth" });


    } catch (error) {

        console.error("Report submission error:", error);

        formMessage.textContent =
            error.message || "Unable to submit your report.";

        formMessage.style.color = "#B45309";

    } finally {

        if (submitButton) {
            submitButton.disabled = false;
        }

    }

});


// =====================================
// INITIALIZE APPLICATION
// =====================================

// =====================================
// IMAGE UPLOAD PREVIEW & VALIDATION
// =====================================

itemImage.addEventListener("change", function() {

    const file = itemImage.files[0];

    if (!file) {
        return;
    }

    const allowedTypes = [
        "image/jpeg",
        "image/png",
        "image/webp"
    ];

    // Validate image format
    if (!allowedTypes.includes(file.type)) {

        formMessage.textContent =
            "Please select a JPG, PNG or WEBP image.";

        formMessage.style.color = "#B45309";

        itemImage.value = "";
        selectedImage = null;
        return;
    }

    // Validate image size (5 MB)
    if (file.size > 5 * 1024 * 1024) {

        formMessage.textContent =
            "Image size must be less than 5 MB.";

        formMessage.style.color = "#B45309";

        itemImage.value = "";
        selectedImage = null;
        return;
    }

    // Remove previous preview URL
    if (imagePreviewURL) {
        URL.revokeObjectURL(imagePreviewURL);
    }

    selectedImage = file;

    imagePreviewURL = URL.createObjectURL(file);

    imagePreview.src = imagePreviewURL;

    imagePreviewWrap.hidden = false;

    formMessage.textContent = "Image selected successfully!";
    formMessage.style.color = "#237A57";

});


// Remove selected image
removeImageButton.addEventListener("click", function() {

    itemImage.value = "";

    selectedImage = null;

    if (imagePreviewURL) {
        URL.revokeObjectURL(imagePreviewURL);
        imagePreviewURL = null;
    }

    imagePreview.src = "";

    imagePreviewWrap.hidden = true;

    formMessage.textContent = "Image removed.";
    formMessage.style.color = "#64748B";

});

// =====================================
// USER SESSION & NAVIGATION
// =====================================
async function checkUserSession() {

    const loginLink = document.getElementById("loginNavLink");
    const profileMenu = document.getElementById("profileMenu");
    const profileInitial = document.getElementById("profileInitial");
    const profileName = document.getElementById("profileDropdownName");
    const profileEmail = document.getElementById("profileDropdownEmail");

    try {

        const response = await fetch(
            `${API_URL}/auth/me`,
            {
                method: "GET",
                credentials: "include"
            }
        );

        if (!response.ok) {
            return;
        }

        const data = await response.json();

        if (!data.success || !data.user) {
            return;
        }

        // Hide login link
        loginLink.hidden = true;

        // Show profile menu
        profileMenu.hidden = false;

        // Show profile information
        profileName.textContent = data.user.full_name;
        profileEmail.textContent = data.user.email;

        // Show profile avatar initial
        profileInitial.textContent =
            data.user.full_name.trim().charAt(0).toUpperCase();

    }
    catch (error) {

        console.error("Session verification failed:", error);

    }

}

// =====================================
// PROFILE DROPDOWN
// =====================================

const profileButton = document.getElementById("profileButton");
const profileDropdown = document.getElementById("profileDropdown");
const profileMenu = document.getElementById("profileMenu");

// Open and close dropdown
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

document.getElementById("logoutButton")
    .addEventListener("click", async function() {

        const logoutButton = this;

        logoutButton.disabled = true;
        logoutButton.textContent = "Logging out...";

        try {

            const response = await fetch(
                `${API_URL}/auth/logout`,
                {
                    method: "POST",
                    credentials: "include",
                    headers: {
                        "Content-Type": "application/json"
                    },
                    body: JSON.stringify({})
                }
            );

            if (!response.ok) {
                throw new Error("Unable to log out.");
            }

            window.location.href = "auth.html";

        }
        catch (error) {

            console.error("Logout failed:", error);

            logoutButton.disabled = false;
            logoutButton.textContent = "Log out";

            alert("Logout failed. Please try again.");

        }

    });


// Verify session when homepage loads
checkUserSession();

loadReports();
