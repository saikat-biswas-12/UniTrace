
// =====================================
// UniTrace - REPORT DETAILS
// =====================================

const API_URL = "http://localhost:8080/api";
const IMAGE_BASE_URL = "http://localhost:8080";

const detailsContent = document.getElementById("detailsContent");

// Get Report ID from URL
const params = new URLSearchParams(window.location.search);
const reportId = params.get("id");


// =====================================
// LOAD REPORT DETAILS
// =====================================

async function loadReportDetails() {

    if (!reportId) {
        showError("No report ID was provided.");
        return;
    }

    try {

       const response = await fetch(
    `${API_URL}/reports/${reportId}`
);

if (!response.ok) {
    if (response.status === 404) {
        showError("Report not found.");
        return;
    }

    throw new Error("Unable to load report.");
}

const report = await response.json();

displayReport(report);

    } 
	catch (error) {

        console.error("Report details error:", error);

        showError(
            "Unable to load report details. Please check your server connection."
        );
    }
}


// =====================================
// DISPLAY REPORT
// =====================================

function displayReport(report) {

    const status = String(report.status).toLowerCase();

    const statusClass =
        status === "lost" ? "lost" : "found";

    detailsContent.innerHTML = "";

    // Header
    const header = document.createElement("div");
    header.className = "details-header";

    const title = document.createElement("h1");
    title.textContent = report.name;

    const badge = document.createElement("span");
    badge.className = `details-status ${statusClass}`;
    badge.textContent = status.toUpperCase();

    header.append(title, badge);

    // Image
    if (report.image_path) {

        const imageWrapper = document.createElement("div");
        imageWrapper.className = "details-image-wrapper";

        const image = document.createElement("img");

        image.src = `${IMAGE_BASE_URL}/${report.image_path}`;
        image.alt = report.name;
        image.className = "details-image";

        image.onerror = function() {
            imageWrapper.remove();
        };

        imageWrapper.appendChild(image);
        detailsContent.appendChild(imageWrapper);
    }

    // Description
    const descriptionHeading = document.createElement("h3");
    descriptionHeading.textContent = "Description";

    const description = document.createElement("p");
    description.className = "details-description";
    description.textContent =
        report.description || "No description provided.";

    // Information Grid
    const infoGrid = document.createElement("div");
    infoGrid.className = "details-info";

    const fields = [
    ["Report ID", `#${report.id}`],
    ["Category", report.category],
    ["Location", report.location],
    ["Date", report.date],
    ["Contact", report.contact || "Not provided"]
];
fields.forEach(([label, value]) => {

    const item = document.createElement("div");
    item.className = "info-item";

    const fieldLabel = document.createElement("span");
    fieldLabel.textContent = label;

    if (
        label === "Contact" &&
        value &&
        value !== "Not provided"
    ) {
        const contactLink = document.createElement("a");

        contactLink.textContent = value;
        contactLink.style.color = "#2563EB";
        contactLink.style.textDecoration = "none";

        if (value.includes("@")) {
            contactLink.href = `mailto:${value}`;
        } else {
            contactLink.href =
                `tel:${value.replace(/[^\d+]/g, "")}`;
        }

        item.append(fieldLabel, contactLink);

    } else {
        const fieldValue = document.createElement("strong");
        fieldValue.textContent = value || "Not available";

        item.append(fieldLabel, fieldValue);
    }

    infoGrid.appendChild(item);
});

detailsContent.append(
    header,
    descriptionHeading,
    description,
    infoGrid
);

}
// =====================================
// SHOW ERROR
// =====================================

function showError(message) {

    detailsContent.innerHTML = "";

    const errorMessage = document.createElement("p");
    errorMessage.className = "details-message";
    errorMessage.textContent = message;

    detailsContent.appendChild(errorMessage);
}


// =====================================
// INITIALIZE
// =====================================

loadReportDetails();
