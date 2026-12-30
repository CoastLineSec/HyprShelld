"""Freeze Online Accounts acceptance coverage and package qualification gates."""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
COVERAGE = ROOT / "tools/reference/online-accounts-requirement-coverage.md"


class OnlineAccountsCoverage(unittest.TestCase):
    def test_every_visible_provider_has_an_honest_disposition(self):
        picker = (ROOT / "src/settings/AccountProviderPicker.qml").read_text()
        match = re.search(r'readonly property var providers:\s*\[([^]]+)\]', picker)
        self.assertIsNotNone(match)
        providers = re.findall(r'"([a-z.]+)"', match.group(1))
        self.assertEqual(
            providers,
            ["nextcloud", "google", "microsoft", "fastmail", "icloud", "yahoo",
             "mailbox", "synology", "custom", "caldav", "dropbox", "proton"],
        )

        coverage = COVERAGE.read_text()
        disposition_labels = {
            "nextcloud": "| Nextcloud |",
            "google": "| Google |",
            "microsoft": "| Microsoft |",
            "fastmail": "| Fastmail |",
            "icloud": "| iCloud |",
            "yahoo": "| Yahoo |",
            "mailbox": "| mailbox.org |",
            "synology": "| Synology NAS |",
            "custom": "| Custom server |",
            "caldav": "### CalDAV application-password connections",
            "dropbox": "| Dropbox |",
            "proton": "| Proton |",
        }
        for provider in providers:
            with self.subTest(provider=provider):
                self.assertIn(disposition_labels[provider], coverage)
        self.assertIn("| ownCloud |", coverage)

    def test_every_connector_record_has_required_acceptance_fields(self):
        coverage = COVERAGE.read_text()
        headings = [
            "Nextcloud account, Calendar, and Files",
            "CalDAV application-password connections",
            "IMAP and SMTP password connections",
            "WebDAV Files password connections",
            "Google identity and Calendar, Gmail, and Drive grants",
            "Microsoft identity and Graph Calendar, Mail, and Files grants",
            "Fastmail browser identity and JMAP Email",
            "Fastmail Notes",
            "Dropbox Files",
            "Proton Mail Bridge",
            "Proton Drive CLI",
            "Experimental iCloud Drive",
        ]
        required_fields = [
            "Dependency / protocol",
            "Operations",
            "Credential owner / type",
            "Endpoint trust",
            "Identity /",
            "Renewal / reconnect",
            "Pause / removal",
            "Automated evidence",
            "Live evidence",
            "Limits",
        ]
        positions = [coverage.index(f"### {heading}") for heading in headings]
        self.assertEqual(positions, sorted(positions))
        for index, heading in enumerate(headings):
            start = coverage.index(f"### {heading}")
            end = coverage.find("\n### ", start + 5)
            if end < 0:
                end = coverage.index("\n## Provider/service disposition", start)
            section = coverage[start:end]
            for field in required_fields:
                with self.subTest(connector=heading, field=field):
                    self.assertIn(field, section)
            self.assertIn("Pending authorized live check", section)

    def test_versions_and_consumer_boundaries_are_explicit(self):
        coverage = COVERAGE.read_text()
        for exact in (
            "Version 11",
            "service-model versions 1–6",
            "jwt-cpp 0.7.2",
            "final versions from 3.26.0 to below 4.0.0",
            "`proton-drive`, version 0.8.0",
            "exactly version 1.75.1",
            "Emaild access is a distinct versioned, receipt-qualified binding",
            "off-retained",
            "credential lease is private, bounded, mutually peer-authenticated",
            "Manual IMAP, Bridge, Gmail API, Graph Mail and Fastmail JMAP refreshes load folder inventory and bounded headers.",
            "consumerEnabled=false",
            "consumerState=off",
            "syncHealth=not-running",
            "No live provider account",
        ):
            with self.subTest(exact=exact):
                self.assertIn(exact, coverage)

        accounts_xml = (ROOT / "interfaces/dbus/org.hyprshelld.Accounts1.xml").read_text()
        self.assertIn("serviceModelVersion is the integer 1", accounts_xml)
        for version in range(2, 7):
            self.assertIn(f"serviceModelVersion {version}", accounts_xml)
        self.assertIn("SetEmailConsumerState", accounts_xml)
        self.assertNotIn("CredentialLease", accounts_xml)
        store = (ROOT / "src/accountsd/account_store.cpp").read_text()
        self.assertIn('QJsonObject{{QStringLiteral("version"), 11}', store)
        protocol = (ROOT / "src/email_credential_lease_protocol.h").read_text()
        self.assertIn("maximumFrameBytes", protocol)
        self.assertIn("challenge", protocol)
        email_xml = (ROOT / "src/emaild/org.hyprshelld.Email1.xml").read_text()
        for method in ("GetSyncStatus", "SetSyncSettings", "GetInboxPreferences", "SetInboxPreferences", "RequestFolderSync", "GetMailboxPage", "GetUnifiedPage", "ListSearchFolders",
                       "SearchMessages", "CancelSearch", "ListSmartMailboxes", "SaveSmartMailbox",
                       "DeleteSmartMailbox", "GetMailboxOptions", "SetMailboxOptions", "ReadMessage", "SetInboxFolder",
                       "ReviewOutbox", "SendOutbox", "CheckSubmission", "SetMessageFlags", "OrganizeMessages"):
            with self.subTest(method=method):
                self.assertIn(f'<method name="{method}">', email_xml)

    def test_emaild_operation_coverage_and_storage_versions(self):
        reference = (ROOT / "tools/reference/emaild-requirement-coverage.md").read_text()
        source = (ROOT / "src/emaild/email_storage.cpp").read_text()
        header = (ROOT / "src/emaild/email_storage.h").read_text()
        catalog = re.search(r"currentCatalogSchema = (\d+);", source).group(1)
        profile = re.search(r"emailStorageSchemaVersion = (\d+);", header).group(1)
        self.assertIn(f"Catalog schema version {catalog} plus isolated profile schema version {profile}", reference)
        section = reference.split("## Adapter operation matrix\n", 1)[1].split("\n## ", 1)[0]
        table = [[cell.strip() for cell in line.strip("|").split("|")]
                 for line in section.splitlines() if line.startswith("|")]
        self.assertEqual(table[0], ["Operation", "IMAP and SMTP", "Proton Mail Bridge",
                                    "Gmail API", "Microsoft Graph", "Fastmail JMAP"])
        operations = set()
        for row in table[2:]:
            with self.subTest(operation=row[0]):
                self.assertEqual(len(row), len(table[0]))
                self.assertTrue(all(row))
                self.assertNotIn(row[0], operations)
                operations.add(row[0])
        self.assertTrue({"Credential gate", "Discover folders", "Read without marking read",
                         "Download selected file", "Read state and stars", "Junk and restore",
                         "Verified From", "Submit after confirmation", "Blind recipients",
                         "Reconcile Sent", "Scheduled checks and new mail alerts"} <= operations)

    def test_package_check_selects_every_connector_suite(self):
        cmake = (ROOT / "tests/CMakeLists.txt").read_text()
        match = re.search(
            r"foreach\(accounts_test IN ITEMS ([^)]+)\)", cmake, re.MULTILINE
        )
        self.assertIsNotNone(match)
        suites = [name.replace("_", "-") for name in match.group(1).split()]
        recipe = (ROOT / "packaging/arch/PKGBUILD.in").read_text()
        for suite in [*suites, "emaild-api-mail", "emaild-smtp", "emaild-smtp-send", "emaild-html", "email-renderer", "email-message-import", "email-reply-message"]:
            with self.subTest(suite=suite):
                self.assertIn(f"|{suite}|", recipe.replace("'^(", "|"))

    def test_user_docs_bound_emaild_and_separate_files_consent(self):
        guide = (ROOT / "docs/online-accounts.md").read_text()
        self.assertIn("## What applications can use today", guide)
        self.assertIn(
            "Emaild loads formatted mail on demand with a plain-text fallback",
            guide,
        )
        self.assertIn("[download and save received attachments](emaild.md#download-received-attachments)", guide)
        self.assertIn("Browser-connected Gmail, Microsoft and Fastmail JMAP accounts can", guide)
        self.assertIn("[send a confirmed message](emaild.md#send-a-message)", guide)
        self.assertIn("profile access (`User.Read`)", guide)
        self.assertIn("emaild.md#send-with-microsoft", guide)
        self.assertIn("[Send with SMTP](emaild.md#send-with-smtp)", guide)
        self.assertIn("Enable **Show in Files** separately for each supported drive", guide)
        self.assertIn("Turn off **Show in Files** to withdraw access", guide)
        self.assertRegex(
            guide, r"Searchd\s+does\s+not\s+index cloud account metadata or content"
        )


if __name__ == "__main__":
    unittest.main()
