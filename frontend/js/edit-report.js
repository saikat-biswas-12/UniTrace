
const API_URL = "http://localhost:8080/api";

const editReportForm = document.getElementById("editReportForm");
const editFormMessage = document.getElementById("editFormMessage");
const updateReportButton = document.getElementById("updateReportButton");

const params = new URLSearchParams(window.location.search);
const reportId = params.get("id");

const reportStatus = document.getElementById("reportStatus");
const itemName = document.getElementById("itemName");
const itemCategory = document.getElementById("itemCategory");
const itemLocation = document.getElementById("itemLocation");
const itemDate = document.getElementById("itemDate");
const itemContact = document.getElementById("itemContact");
const itemDescription = document.getElementById("itemDescription");


// CHECK LOGIN SESSION
async function checkUserSession() {

    try {

        const response = await fetch(`${API_URL}/auth/me`, {
            credentials: "include"
        });

        if (!response.ok) {
            window.location.href = "auth.html";
            return false;
        }

        return true;

    } catch (error) {

        console.error("Session Error:", error);

        window.location.href = "auth.html";

        return false;

    }

}


// LOAD REPORT DATA
async function loadReportData() {

    const savedReport = sessionStorage.getItem("editReport");

    if (!reportId || !savedReport) {

        alert("Report information not found.");

        window.location.href = "my-reports.html";

        return;

    }

    try {

        const report = JSON.parse(savedReport);

        if (String(report.id) !== String(reportId)) {

            throw new Error("Report ID mismatch.");

        }

        reportStatus.value = report.status;
        itemName.value = report.name;
        itemCategory.value = report.category;
        itemLocation.value = report.location;
        itemDate.value = report.date;
        itemContact.value = report.contact;
        itemDescription.value = report.description;

    } catch (error) {

        console.error("Load Report Error:", error);

        alert("Unable to load report information.");

        window.location.href = "my-reports.html";

    }

}


// UPDATE REPORT
editReportForm.addEventListener("submit", async function(event) {

    event.preventDefault();

    updateReportButton.disabled = true;

    updateReportButton.textContent = "Saving...";

    editFormMessage.textContent = "";

    const updatedReport = {

        status: reportStatus.value,
        name: itemName.value.trim(),
        category: itemCategory.value,
        location: itemLocation.value.trim(),
        date: itemDate.value,
        description: itemDescription.value.trim(),
        contact: itemContact.value.trim()

    };

    try {

        const response = await fetch(
            `${API_URL}/reports/${reportId}`,
            {
                method: "PUT",

                headers: {
                    "Content-Type": "application/json"
                },

                credentials: "include",

                body: JSON.stringify(updatedReport)
            }
        );

        const data = await response.json();

        if (!response.ok) {

            throw new Error(
                data.message || "Unable to update report."
            );

        }

        sessionStorage.removeItem("editReport");

        alert("Report updated successfully!");

        window.location.href = "my-reports.html";

    } catch (error) {

        console.error("Update Error:", error);

        editFormMessage.textContent = error.message;

    } finally {

        updateReportButton.disabled = false;

        updateReportButton.textContent = "Save Changes";

    }

});


// CANCEL EDIT
document.getElementById("cancelEditButton").addEventListener("click", function() {

    sessionStorage.removeItem("editReport");

    window.location.href = "my-reports.html";

});


// INITIALIZE PAGE
async function initializeEditPage() {

    const loggedIn = await checkUserSession();

    if (loggedIn) {

        loadReportData();

    }

}

initializeEditPage();
