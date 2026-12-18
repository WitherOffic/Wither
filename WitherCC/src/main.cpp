#include <QMimeData>
#include <QDragEnterEvent>
#include <QDropEvent>
#include "library.h"
#include "screenshotgallery.h"
#include "witherscope.h"
#include <QTemporaryDir>
#include <QFileInfo>
#include <QDirIterator>
#include <QCryptographicHash>
#include <QIcon>
#include "launcherupdateconfig.h"
#if WITHER_LINUX_GITHUB_UPDATER
#include "githubupdatetransport.h"
#endif
#ifdef WITHER_WINDOWS_GITHUB_UPDATER
#include "windowsgithubactivation.h"
#endif
#ifdef Q_OS_MACOS
#include "githubreleasecheck.h"
#endif
#include "settingsbridge.h"
#include "footerapi.h"
#include "seasonaltheme.h"
#include "creationversions.h"
#include "modrinthart.h"
#include "winlauncherchrome.h"
#include "localprofilestore.h"
#include <QStandardPaths>
#include "windowseditions.h"
#include "../tests/windowseditionsui.h"
#include "../tests/offlineui.h"
#include "witherbanner.h"
#include "skinpreview.h"
#include "profilechecks.h"
#include "friendschecks.h"
#include "workshopchecks.h"
#include "progresschecks.h"
#include "diagnosticschecks.h"
#include "journalreport.h"
#include "packpreviewchecks.h"
#include "packreadiness.h"
#include "packactionchecks.h"
#include "packcontentchecks.h"
#include "packupdatechecks.h"
#include "serverconsole.h"
#include "witherhttp.h"
#include "mrpackfiles.h"
#include "modrinthlocalcatalog.h"
#include "vanillaservercontrol.h"
#include "servermodrinth.h"
#include "packsharezip.h"
#include "serverresources.h"
#include "localjava.h"
#include "vanillaclientcontrol.h"
#ifdef WITHER_OWNED_REAL_PACK_QA
#include "ownedrealpackqa.h"
#endif
#include "minecraftauthcontroller.h"
#include "withertime.h"
#include "playtimebinding.h"
#include "gametimeoverlay.h"
#ifdef Q_OS_WIN
#include "durableclientwin.h"
#endif
#include "../tests/withertimefixture.h"
#include "../tests/withertoastui.h"
#include "../tests/witherhoursui.h"
#include "../tests/bedrockhoursui.h"
#include "bedrockplaytimebinding.h"
#include "launchertray.h"
#include "discordpresence.h"
#include "discordlink.h"
#include "../tests/discordlinkfixture.h"
#include "../tests/discordpresencefixture.h"
#include "setupmaintenance.h"
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <QRegularExpression>
#endif
#include "ownedupdateactivation.h"
#include "../tests/launchertesttray.h"
#ifdef WITHER_ZIP_ORIGIN_UI_QA
#include "../tests/ziporiginwarningui.h"
#endif
#include "../tests/launchertesttrayitems.h"
#include "../tests/launcherupdatearrowui.h"
#ifdef WITHER_OWNED_UPDATE_UI_LAB
#include "../tests/ownedupdateui.h"
#endif
#include "../tests/wpflibraryconsentui.h"
#include "../tests/relaychatui.h"
#include "../tests/signedsocialvisual.h"
#include "../tests/interfacemotionui.h"
#include "../tests/creationselectorui.h"
#include "../tests/visualmatrix.h"
#include "../tests/minecraftauthfixture.h"
#include "../tests/witherrequestsui.h"
#include "../tests/witherpublicfriendui.h"
#include "../tests/witherpublicnicknameui.h"
#include "../tests/playerheadfixture.h"
#include "../tests/witherminiuichecks.h"
#include "../tests/witherownprogressui.h"
#include "../tests/withervisibilityui.h"
#include "../tests/withershopui.h"
#include "../tests/withergameinvitesui.h"
#include "../tests/withergameinvitesendui.h"
#include "../tests/witherpinnedinviteui.h"
#include "../tests/modlibraryselectui.h"
#include "../tests/modupdateliveui.h"
int checkModMaintenance(QQuickWindow *, Library &);
#include "../tests/modpackcatalogueui.h"
#include "../tests/serveraddoncatalogfixture.h"
#include "../tests/servercurseui.h"
#include "vanillalaunchplan.h"
#include "fabricprofile.h"
#include "forgeserverprep.h"
#include <QProcess>
#include <QCommandLineParser>
#include <QGuiApplication>
#include <QFontDatabase>
#include <QQmlApplicationEngine>
#include "previewconfig.h"
#include <QQmlComponent>
#include <QQmlError>
#include <QSaveFile>
#include <QVariant>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QQuickItem>
#include <QTimer>
#include <QElapsedTimer>
#include <QSGRendererInterface>
#include <mutex>
#include <algorithm>
#include <QSettings>
#include <QEventLoop>
#include <QRectF>
#include <QKeyEvent>
#include <QJSValue>
#include <QMetaProperty>
#include <cstdio>
#include <cstring>
#include <utility>
#if defined(Q_OS_WIN) && defined(WITHER_SETUP_CLOSE_LAB)
#include "../tests/setupcloseprobe.h"
#endif
#ifdef Q_OS_LINUX
#include "linuxlauncherupdate.h"
#include <QFutureWatcher>
#include <QtConcurrentRun>
#endif
#ifdef WITHER_UPDATE_READINESS_LAB
#include "../tests/updatereadinessprobe.h"
#include "../tests/updateprofileprobe.h"
#ifdef WITHER_UPDATE_CONSENT_LAB
#include "../tests/updateconsentprobe.h"
#endif
#endif

int main(int argc, char **argv) {
    // A version query must never initialize Qt GUI plugins or user data.
    if(argc==2 && std::strcmp(argv[1],"--version")==0) {
        std::fputs("Wither " WITHER_CC_VERSION "\n",stdout);
        return 0;
    }
#ifdef Q_OS_WIN
    if(argc==2 && QByteArrayView(argv[1])=="--private-client-worker") {
        QCoreApplication worker(argc,argv);
        return DurableClient::worker();
    }
#endif
#ifdef Q_OS_LINUX
    if(argc==2 && QByteArrayView(argv[1])=="--linux-production-update-config") {
#if WITHER_LINUX_GITHUB_UPDATER
        std::fputs("Wither Linux GitHub updater https://api.github.com/repos/WitherOffic/Wither/releases/latest\n",stdout);
        return 0;
#elif WITHER_REQUIRE_LINUX_UPDATER
        const LauncherUpdateTrust::Policy production{
            QByteArray::fromHex(WITHER_CC_UPDATE_KEY_HEX),QUrl(QString::fromLatin1(WITHER_CC_UPDATE_FEED),QUrl::StrictMode),
            QStringLiteral("linux-x64"),QStringLiteral("portable-zip"),QString::fromLatin1(WITHER_CC_VERSION),true};
        if(!LauncherUpdateTrust::configured(production)) return 1;
        std::fputs("Wither Linux production updater " WITHER_CC_UPDATE_FEED "\n",stdout);
        return 0;
#else
        return 1;
#endif
    }
#if WITHER_LINUX_GITHUB_UPDATER
    if(argc==3 && QByteArrayView(argv[1])=="--linux-github-update-worker") {
        QCoreApplication worker(argc,argv);
        const auto running=QStringLiteral(WITHER_CC_VERSION);
        return LinuxLauncherUpdate::workerGitHub(worker.arguments().at(2),running,[running]{
            return GitHubUpdate::fetchLatestForWorker(running,QStringLiteral("linux-x64"),
                                                       QStringLiteral("Wither-linux-x64-update.zip"));
        });
    }
#endif
    if(argc==3 && QByteArrayView(argv[1])=="--linux-update-worker") {
        QCoreApplication worker(argc,argv);
        return LinuxLauncherUpdate::worker(worker.arguments().at(2),
            {QByteArray::fromHex(WITHER_CC_UPDATE_KEY_HEX),QUrl(QString::fromLatin1(WITHER_CC_UPDATE_FEED),QUrl::StrictMode),
             QStringLiteral("linux-x64"),QStringLiteral("portable-zip"),QStringLiteral(WITHER_CC_VERSION),bool(WITHER_REQUIRE_LINUX_UPDATER)});
    }
#endif
    QGuiApplication app(argc, argv);
    const auto installedData=WitherScope::legacyRoot();
    QCoreApplication::setApplicationName("Wither");
    QCoreApplication::setOrganizationName("Wither");
    QCoreApplication::setApplicationVersion(QStringLiteral(WITHER_CC_VERSION));
    app.setApplicationDisplayName("Wither");
    app.setWindowIcon(QIcon(":/qt/qml/Wither/assets/WitherBrand.png"));
    QQuickStyle::setStyle("Basic");
    // Install our embedded family before the first window/popup is constructed.
    // Font registration is process-local; this does not change Windows fonts.
    const int interFont=QFontDatabase::addApplicationFont(QStringLiteral(":/qt/qml/Wither/assets/Inter-Variable.ttf"));
    const auto interFamilies=QFontDatabase::applicationFontFamilies(interFont);
    QFont uiFont=app.font();
#ifdef Q_OS_WIN
    uiFont.setFamily(QStringLiteral("Segoe UI")); // Same production face as the WPF reference.
#else
    if(!interFamilies.isEmpty()) uiFont.setFamily(interFamilies.first());
#endif
    uiFont.setPixelSize(13);
    uiFont.setHintingPreference(QFont::PreferNoHinting);
    uiFont.setStyleStrategy(QFont::StyleStrategy(QFont::PreferAntialias | QFont::NoSubpixelAntialias));
    app.setFont(uiFont);
    QCommandLineParser args;
    args.addHelpOption();
    args.addVersionOption();
    args.addOption({"portable-data","Keep all preview data in this absolute folder","path"});
#ifdef WITHER_WINDOWS_GITHUB_UPDATER
    args.addOption({"wither-owned-github-update","Use the authenticated installed launcher update channel"});
#endif
#ifdef Q_OS_LINUX
    args.addOption({"linux-update-boot-ticket","Confirm the local update reached the launcher", "path"});
#endif
#ifdef WITHER_OWNED_REAL_PACK_QA
    args.addOption({"owned-real-pack-qa","Run exactly one opted-in isolated real-pack QA attempt"});
    args.addOption({"qa-import-only","Stop after opted-in isolated archive import; never start Java"});
    args.addOption({"qa-dependency-choice","Exercise the real dependency confirmation in import-only QA","approve|skip"});
    args.addOption({"qa-dependency-prepare","Verify preparation after explicit dependency approval, never Play"});
    args.addOption({"qa-dependency-layout","Check the actual dependency form at a narrow width, import-only"});
    args.addOption({"qa-local-mod-drop","Check a local JAR dropped into the selected pack, import-only","path"});
    args.addOption({"qa-accessibility-test","Isolated menu test after deliberately opting out of the introductory screen"});
    for(const auto &name:QStringList{"qa-archive","qa-archive-sha256","qa-run-id","qa-proof"})
        args.addOption({name,"Owned fixture metadata","value"});
#endif
    args.addOption({"prepare-local-smoke","Prepare official Vanilla 1.20.1 client and server in a new --portable-data folder without launching Minecraft"});
    args.addOption({"local-smoke","Open an isolated prepared localhost test profile without Wither community services"});
    args.addOption({"tray-items-ui-fixture","Test tray catalogue and starts in a disposable profile","java-fixture"});
#ifdef Q_OS_WIN
    args.addOption({"setup-owned-session","Open a qualified temporary Setup maintenance session","nonce"});
#endif
    args.addOption({"discord-link","Open a typed Wither Discord invitation URI","uri"});
    args.addOption({"wpf-import-home","Offer to copy from the chosen legacy Wither home","path"});
    args.addOption({"wpf-import-ui-test","Verify automatic WPF adoption using disposable input"});
#ifdef Q_OS_WIN
    args.addOption({"legacy-migration-frame","Report first frame to the Windows migration bootstrap","nonce"});
#endif
    args.addOption({"discord-link-ui-test","Verify Discord invitation routes on private test transports"});
    args.addOption({"discord-presence-test","Exercise Discord local IPC against a private test socket without using Discord"});
    args.addOption({"launcher-update-arrow-test","Verify the WPF update arrow only in the isolated user interface"});
#ifdef WITHER_ZIP_ORIGIN_UI_QA
    args.addOption({"zip-origin-warning-ui-test","Verify first-launch ZIP consent in a disposable profile"});
#endif
    args.addOption({"installation-progress-ui-test","Verify installation progress popup using fixture pack jobs"});
    args.addOption({"tray-ui-fixture","Test Windows tray without a real profile","mode"});
    args.addOption({"storage-test","Verify portable settings without reading the installed profile"});
    args.addOption({"library", "Read only: path to a Wither instances.json copy", "path"});
    args.addOption({"diagnostics-test", "Test the isolated journals and screenshot gallery"});
    args.addOption({"progress-test", "Test the isolated achievement and level screens"});
    args.addOption({"workshop-test", "Test the isolated workshop and public profile"});
    args.addOption({"friends-test", "Test the isolated Friends Center"});
    args.addOption({"profile-test", "Test isolated profile, accounts and skin preview"});
    args.addOption({"pack-updates-test","Test client mod and release update screens with fixtures"});
    args.addOption({"pack-content-test","Test client content tabs and catalogue without file access"});
    args.addOption({"pack-actions-test","Test client modpack context actions on in-memory fixtures"});
    args.addOption({"pack-test","Test add-pack forms and in-memory installation queue"});
    args.addOption({"library-test","Exercise library controls and geometry with synthetic instances"});
    args.addOption({"folder-import-ui-test","Exercise a synthetic local folder through the library drop and memory review"});
    args.addOption({"launcher-settings-test", "Test the WPF-derived launcher settings"});
    args.addOption({"guide-test", "Test the isolated onboarding and both tours"});
    args.addOption({"smoke", "Exercise application startup without user data"});
    args.addOption({"server-metrics-ui-test", "Verify honest server overview and live metric bindings in disposable data"});
    args.addOption({"server-launch-ui-test", "Verify separate launch resources, optionally probe an actual Java with --test-java-home"});
    args.addOption({"server-live-panels-test","Verify read-only server views and settings without touching a running server"});
    args.addOption({"server-addon-catalog-test","Verify the server Modrinth catalogue with isolated fixtures"});
    args.addOption({"server-addon-catalog-live","Verify public Modrinth and install only into a temporary Fabric profile"});
    args.addOption({"creation-versions-ui-test","Verify compatibility and exact version selection without network"});
    args.addOption({"server-navigation-ui-test","Verify catalogue and server settings clicks across the five themes"});
    args.addOption({"interface-motion-ui-test","Verify animated transitions and WPF navigation in an isolated UI"});
    args.addOption({"interface-motion-evidence","Save five workspace transition frames from the isolated test","directory"});
    args.addOption({"winter-motion-ui-test","Verify animated snow, pause and seasonal visibility in isolated QML"});
    args.addOption({"local-join-ui-test", "Verify the local server picker in isolated QML"});
    args.addOption({"server-players-ui-test", "Verify moderation and save through the isolated UI with a test Java executable", "stub"});
    args.addOption({"server-copies-ui-test", "Verify backup and restore through the isolated server Copies page"});
    args.addOption({"server-world-ui-test", "Verify storage and editing of selected server world settings in isolated QML"});
    args.addOption({"server-profiles-ui-test", "Verify multiple isolated servers through the normal catalogue with synthetic metadata"});
    args.addOption({"server-profiles-live-test", "Verify two official Vanilla installations through the normal catalogue in disposable data"});
    args.addOption({"server-modrinth-ui-test", "Verify exact public Modrinth link through the server wizard", "url"});
    args.addOption({"server-modrinth-policy-test", "Verify server link catalogue policy without network"});
    args.addOption({"server-mrpack-ui-test", "Verify import of a local mrpack through the server wizard", "path"});
    args.addOption({"server-mrpack-overlay-test", "Verify the isolated server-override fixture"});
    args.addOption({"server-mrpack-reject-test", "Expect the archive to fail with no server published"});
    args.addOption({"mrpack-ui-live-test", "Download an explicitly selected trusted MRPACK into a disposable library", "path"});
    args.addOption({"mrpack-cache-ui-test", "Import twice through the normal dialog; block JAR downloads on the second run"});
    args.addOption({"mrpack-cache-select-test", "Import Adrenaline, then select and install a cached mod with JAR downloads blocked"});
    args.addOption({"mrpack-mod-update-test", "Import the isolated FerriteCore fixture, then update and roll back in the normal dialog"});
    args.addOption({"modpack-catalogue-live-test", "Search and import an exact Adrenaline release through the normal catalogue in disposable data"});
    args.addOption({"modpack-release-live-test", "Import Adrenaline, then verify a newer release is installed beside it without changing its world"});
    args.addOption({"vanilla-client-files-test", "Prepare official Vanilla client files in a disposable folder; no launch", "version"});
    args.addOption({"neoforge-server-ui-test", "Prepare an official NeoForge server through the UI without accepting EULA", "version"});
    args.addOption({"forge-server-ui-test", "Prepare an official Forge server through the UI without accepting EULA", "version"});
    args.addOption({"forge-build", "Exact Forge installer build for the isolated UI test", "version"});
    args.addOption({"folia-server-ui-test", "Verify a local Folia build through the wizard without starting the server", "version"});
    args.addOption({"folia-catalogue-test", "Verify distinct, stable-only Folia metadata"});
    args.addOption({"paper-server-ui-test", "Verify a local Paper build through the wizard without starting the server", "version"});
    args.addOption({"paper-build", "Exact stable Paper build for the wizard probe", "build"});
    args.addOption({"purpur-catalogue-test","Verify exact Purpur catalogue validation with isolated responses"});
    args.addOption({"purpur-public-catalogue-test","Read actual public Purpur Minecraft and build lists"});
    args.addOption({"purpur-server-ui-test","Prepare real Purpur in a disposable profile without launching","version"});
    args.addOption({"paper-catalogue-test", "Verify stable Paper catalogue selection against a local fixture"});
    args.addOption({"quilt-server-ui-test", "Verify the local Quilt server through the wizard and Java dry-run without EULA consent", "version"});
    args.addOption({"fabric-server-ui-test", "Prepare Fabric through the server wizard without accepting EULA", "version"});
    args.addOption({"server-eula-ui-test", "Exercise consent UI using an isolated nonlaunchable server fixture"});
    args.addOption({"eula-preview-png","Save the isolated EULA form screenshot (requires --server-eula-ui-test)","png"});
    args.addOption({"vanilla-server-ui-test", "Prepare an official Vanilla server through the UI in a disposable folder; no launch", "version"});
    args.addOption({"neoforge-client-ui-test", "Verify NeoForge preparation and Java dry-run without Minecraft", "version"});
    args.addOption({"forge-client-ui-test", "Prepare official Forge from a disposable pack card; never launch Minecraft", "version"});
    args.addOption({"quilt-client-ui-test", "Verify a new Quilt client from the create form without starting Minecraft", "version"});
    args.addOption({"fabric-client-ui-test", "Prepare a real Fabric client on an isolated pack card; verify Java and launch plan without starting Minecraft", "version"});
    args.addOption({"imported-neoforge-ui-test", "Verify a fully downloaded NeoForge MRPACK with isolated game and Java 21 dry-run"});
    args.addOption({"imported-forge-ui-test", "Verify a fully downloaded Forge MRPACK and isolated runtime without launching Minecraft"});
    args.addOption({"imported-quilt-ui-test", "Verify an imported Quilt mrpack and dry-run the isolated Java launch plan"});
    args.addOption({"imported-fabric-ui-test", "Verify preparation of an isolated Fabric mrpack and launch plan; requires mrpack-ui-live-test and test-java-home"});
    args.addOption({"fabric-loader", "Exact Fabric Loader version for the isolated UI test", "version"});
    args.addOption({"vanilla-client-ui-test", "Prepare Vanilla from a real pack card with disposable data; no launch", "version"});
    args.addOption({"pack-automation-test", "Verify automatic pack preparation and release checks on an isolated library"});
    args.addOption({"vanilla-client-card-test", "Exercise the pack-card prepare workflow with local test data"});
    args.addOption({"bedrock-hours-ui-fixture","Test Bedrock hours from Qt through an isolated API","java-fixture"});
    args.addOption({"wither-hours-ui-fixture","Test confirmed hours and disconnected recovery with isolated fake Java", "stub"});
    args.addOption({"wither-pinned-invite-ui-test", "Verify a real public Modrinth pack using a fake Wither account and API"});
    args.addOption({"wither-game-invite-send-ui-fixture", "Verify explicit game invitations using loopback"});
    args.addOption({"wither-game-invites-ui-fixture", "Verify incoming game invitations using loopback"});
    args.addOption({"wither-shop-ui-fixture","Verify Wither workshop via loopback"});
    args.addOption({"wither-visibility-ui-fixture", "Verify public visibility settings using loopback"});
    args.addOption({"wither-own-progress-ui-fixture", "Verify own achievements and rank using loopback"});
    args.addOption({"wither-public-friend-ui-fixture", "Verify public friend profiles using loopback"});
    args.addOption({"wither-public-nickname-ui-fixture", "Verify exact public profile lookup using loopback"});
    args.addOption({"wither-public-portrait-ui-fixture", "Verify Mojang portrait and explicit friend request with synthetic inputs"});
    args.addOption({"mojang-portrait-live-test", "Verify a public Mojang skin through the native transport"});
    args.addOption({"mojang-portrait-nickname","Public Minecraft nickname for the read-only portrait test","nickname"});
    args.addOption({"wither-requests-ui-fixture", "Verify friend requests and explicit accept or decline using loopback"});
    args.addOption({"wither-nickname-ui-fixture", "Verify exact friend search and idempotent explicit requests on loopback"});
    args.addOption({"wither-mini-profile-ui-fixture", "Verify nickname preview, public fallback, and privacy using loopback"});
    args.addOption({"wither-toast-ui-fixture","Verify background message toasts and quick reply on loopback"});
    args.addOption({"wither-unread-ui-fixture", "Verify live unread badges and refresh after chat read on loopback"});
    args.addOption({"wither-receipt-ui-fixture", "Verify viewed chat through the normal UI using loopback only"});
    args.addOption({"wither-send-ui-fixture", "Verify explicit chat send and safe retries with loopback only"});
    args.addOption({"wither-chat-ui-fixture", "Verify authenticated chat history and pagination with loopback only"});
    args.addOption({"wither-social-visual-fixture","Compare an isolated signed-in chat against the WPF synthetic scene","json"});
    args.addOption({"wither-social-visual-output","Output directory for the signed-in chat comparison","path"});
    args.addOption({"wither-relay-ui-fixture", "Verify authenticated reception of a synthetic modpack using loopback only","fixture"});
    args.addOption({"wither-friends-ui-fixture", "Verify authorized friend list in the normal UI using loopback only"});
    args.addOption({"minecraft-auth-ui-fixture", "Test the normal Microsoft button using a local callback and mock responses; no browser"});
    args.addOption({"vanilla-launch-plan-live-test", "Download official files into a temporary instance, validate launch plan and probe Java; never launch Minecraft", "version"});
    args.addOption({"test-java-home", "Absolute Java path for the isolated launch-plan test", "path"});
    args.addOption({"offline-launch-ui-probe","Test local launch in an explicit disposable profile"});
    args.addOption({"windows-editions-status-test","Verify Bedrock and Horizon status UI with isolated fixtures"});
    args.addOption({"capture", "Save launcher surface as PNG and exit", "path"});
    args.addOption({"page", "Preview page for screenshot", "page", "library"});
    args.addOption({"shot-theme","Override a screenshot theme (0 to 4) and freeze winter for comparison","index"});
    args.addOption({"shot-matrix","Capture isolated workspace comparison fixtures into the --capture directory"});
    args.addOption({"shot-catalogue-only","With --shot-matrix, capture the catalogue without unrelated pages"});
    args.addOption({"shot-size","Override screenshot dimensions (WIDTHxHEIGHT)","size"});
#ifdef WITHER_OWNED_UPDATE_UI_LAB
    args.addOption({"owned-update-ui-lab","Exercise one update in a provisioned disposable install","scenario"});
#endif
    args.process(app);
#ifdef Q_OS_WIN
    const auto migrationFrame=args.value("legacy-migration-frame");
    if(args.isSet("legacy-migration-frame")) {
        const auto frameOptions=args.optionNames();
        const auto out=GetStdHandle(STD_OUTPUT_HANDLE);
        if(QUuid(migrationFrame).isNull() || QUuid(migrationFrame).toString(QUuid::WithoutBraces)!=migrationFrame ||
           !out || out==INVALID_HANDLE_VALUE || GetFileType(out)!=FILE_TYPE_PIPE || !args.isSet("portable-data") ||
           !std::all_of(frameOptions.cbegin(),frameOptions.cend(), [](const auto &name) {
               return name=="portable-data" || name=="legacy-migration-frame" || name=="wpf-import-home";
           }) || !args.positionalArguments().isEmpty()) return 177;
    }
#endif
    const auto wpfHome=args.value("wpf-import-home");
    const bool wpfImportTest=args.isSet("wpf-import-ui-test");
    if(args.isSet("wpf-import-home") && (!args.isSet("portable-data") || !QDir::isAbsolutePath(wpfHome) ||
       !PackFiles::plainDirectoryTree(wpfHome))) return 179;
    if(wpfImportTest) {
        const QFileInfo target(args.value("portable-data")),origin(wpfHome);
        if(wpfHome.isEmpty() || args.optionNames().size()!=3 || !args.positionalArguments().isEmpty() ||
           target.fileName()!="WitherCCData" || target.absolutePath()!=origin.absolutePath() ||
           !QFileInfo(target.absolutePath()).fileName().startsWith("wpf-consent-fixture-")) return 179;
    }
    const bool discordLinkUi=args.isSet("discord-link-ui-test");
    const auto incomingDiscord=args.isSet("discord-link") ? WitherDiscordLink::parseUri(args.value("discord-link")) : std::nullopt;
    if(args.isSet("discord-link")) {
        const auto flags=args.optionNames();
        if(!incomingDiscord || args.values("discord-link").size()!=1 || !args.positionalArguments().isEmpty() ||
           !std::all_of(flags.cbegin(),flags.cend(),[&](const auto &name) {
               return name=="discord-link" || (discordLinkUi?name=="discord-link-ui-test":name=="portable-data");
           })) return 34;
    }
    if(discordLinkUi && !incomingDiscord) return 34;
    if((args.isSet("shot-matrix") && (!args.isSet("capture") || !args.isSet("library"))) ||
       (args.isSet("shot-catalogue-only") && !args.isSet("shot-matrix"))) return 155;
    if(args.isSet("vanilla-launch-plan-live-test")) {
        QTemporaryDir root;
        if(!root.isValid() || !args.isSet("test-java-home")) return 282;
        const auto version=args.value("vanilla-launch-plan-live-test");
        const auto game=root.filePath("game");
        const auto source=VanillaPrepare::official();
        ContentTransfer loading;
        const auto files=VanillaPrepare::install(VanillaPrepare::Mode::Client,version,game,source,loading);
        if(!files.error.isEmpty()) {std::fprintf(stderr,"%s\n",qUtf8Printable(files.error));return 283;}
        ContentTransfer validation;
        QString error;
        const auto meta=VanillaPrepare::versionMetadata(version,source,validation,error);
        if(meta.isEmpty()) {std::fprintf(stderr,"%s\n",qUtf8Printable(error));return 284;}
        const auto plan=VanillaLaunch::prepare(game,version,meta,{args.value("test-java-home")},2048,validation);
        if(!plan.error.isEmpty()) {std::fprintf(stderr,"%s\n",qUtf8Printable(plan.error));return 285;}
        QProcess java;
        java.setProcessEnvironment(plan.environment);
        java.setWorkingDirectory(plan.workingDirectory);
        java.start(plan.javaExecutable,{"-version"});
        if(!java.waitForFinished(12000) || java.exitCode()!=0 || java.exitStatus()!=QProcess::NormalExit) return 286;
        const auto versionOutput=java.readAllStandardError();
        std::fprintf(stderr,"Files %d, assets %d, Java %d, classpath %lld, extracted legacy natives %d, Minecraft not launched.\n%s\n",
            files.files,plan.assets,plan.javaMajor,static_cast<long long>(plan.classpath.size()),plan.nativeFiles,versionOutput.constData());
        return 0;
    }
    if(args.isSet("vanilla-client-files-test")) {
        QTemporaryDir test;
        if(!test.isValid()) return 270;
        ContentTransfer task;
        const auto result=VanillaPrepare::install(VanillaPrepare::Mode::Client,args.value("vanilla-client-files-test"),
                                                  test.filePath("game"),VanillaPrepare::official(),task);
        std::fprintf(stderr,"%s\nJava %d, verified artifacts %d\n",qPrintable(result.error),result.java,result.files);
        return result.error.isEmpty() && result.files>3 ? 0 : 271;
    }
    const bool portable=args.isSet("portable-data");
    const auto portableRoot=args.value("portable-data");
#ifdef WITHER_OWNED_REAL_PACK_QA
    if(!args.isSet("owned-real-pack-qa")) return 90;
    const auto ownedPackQa=OwnedRealPackQa::validate(args);
    if(!ownedPackQa) return 90;
#endif
    if(portable && (portableRoot.isEmpty() || !QDir::isAbsolutePath(portableRoot) ||
       PackFiles::localSelection(QUrl::fromLocalFile(QDir::cleanPath(portableRoot))).isEmpty())) return 10;
#ifdef WITHER_OWNED_UPDATE_UI_LAB
    if(!args.isSet("owned-update-ui-lab") && !args.isSet("launcher-update-arrow-test")) return 168;
    const auto ownedUpdateScenario=args.value("owned-update-ui-lab");
    WitherRecovery::Ownership ownedUpdateRoot;
    if(args.isSet("owned-update-ui-lab")) {
        const auto opts=args.optionNames();
        if(!portable || opts.size()!=2 || !args.positionalArguments().isEmpty() ||
           !QStringList{"normal","draft","tamper","blocked","crash","older","same","bad-signature","bad-asset"}.contains(ownedUpdateScenario)) return 168;
        const QFileInfo data(QDir::cleanPath(portableRoot));
        ownedUpdateRoot=WitherRecovery::openCurrentRuntime();
        if(!ownedUpdateRoot.pin || ownedUpdateRoot.publicSpki.size()!=91 ||
           data.canonicalFilePath()!=ownedUpdateRoot.dataRoot) return 168;
    }
#endif
    const bool localSmoke=args.isSet("local-smoke");
    bool maintenanceSession=false;
#ifdef Q_OS_WIN
    std::optional<SetupMaintenance::Ticket> setupTicket;
    if(args.isSet("setup-owned-session")) {
        if(!portable || args.optionNames().size()!=2 || !args.positionalArguments().isEmpty()) return 170;
        setupTicket=SetupMaintenance::consume(portableRoot,args.value("setup-owned-session"));
        if(!setupTicket) return 170;
        maintenanceSession=true;
    }
#endif
    bool profileLab=false;
#ifdef WITHER_UPDATE_READINESS_LAB
    profileLab=qgetenv("WITHER_READINESS_LAB_PROFILE")=="checked";
    if(profileLab) {
        const QDir proof(portableRoot);
        QFile marker(proof.filePath("witherscope-test-marker"));
        if(!portable || !args.isSet("smoke") || !args.isSet("library") || args.optionNames().size()!=3 ||
           !args.positionalArguments().isEmpty() || qgetenv("WITHER_READINESS_LAB_NONCE").isEmpty() ||
           proof.dirName()!="persistent-profile" || !QFileInfo::exists(proof.filePath("settings.ini")) ||
           !PackFiles::plainDirectoryTree(portableRoot) || PackFiles::redirected(QFileInfo(marker)) ||
           !marker.open(QIODevice::ReadOnly) || marker.read(64)!="Wither isolated profile v1") return 105;
    }
#endif
    if(args.isSet("prepare-local-smoke") || localSmoke) {
        const auto report=[](const QString &message,int code) {
            std::fprintf(stderr,"%s\n",qUtf8Printable(message));return code;
        };
        if(!portable || localSmoke==args.isSet("prepare-local-smoke") || args.isSet("library"))
            return report("Choose one local test mode with an explicit --portable-data path.",133);
        const auto root=QDir::cleanPath(portableRoot);
        const QFileInfo target(root);
        if(root.startsWith("//") || !PackFiles::plainDirectoryTree(target.absolutePath()) || PackFiles::redirected(target))
            return report("The local test requires an ordinary local directory.",134);
        const QDir lab(root);
        const auto marker=lab.filePath("local-smoke-ready.txt");
        const auto save=[](const QString &path,QByteArrayView data) {
            QSaveFile file(path);file.setDirectWriteFallback(false);
            return file.open(QIODevice::WriteOnly) && file.write(data.data(),data.size())==data.size() && file.commit();
        };
        constexpr auto magic="Wither Local Smoke 1.20.1\n";
        if(!localSmoke) {
            if(!args.isSet("test-java-home") || target.exists() || !QDir().mkdir(root))
                return report("Use a new empty-path name and supply --test-java-home (Java 17).",135);
            Library staging;
            if(!staging.setOwnedPath(lab.filePath("pack-catalog.json"))) return report("Could not write isolated catalogue.",136);
            const QString version="1.20.1";
            const auto id=staging.addPreviewPack(QStringLiteral("Vanilla 1.20.1 · тест"),version,"Vanilla","","",false);
            if(id.isEmpty() || staging.ensurePackFolder(id).isEmpty()) return report("Could not create the isolated client pack.",137);
            const auto game=QDir(staging.ensurePackFolder(id)).filePath("game");
            const auto host=lab.filePath("local-vanilla-server");
            auto source=VanillaPrepare::official();
            ContentTransfer serverTask,clientTask,planTask;
            const auto server=VanillaPrepare::install(VanillaPrepare::Mode::Server,version,host,source,serverTask);
            if(!server.error.isEmpty()) return report(server.error,138);
            if(!save(QDir(host).filePath("server.properties"),
                     "server-ip=127.0.0.1\nserver-port=25577\nonline-mode=true\nenable-status=true\nenable-rcon=false\nenable-query=false\nview-distance=5\nsimulation-distance=4\n"))
                return report("Could not write isolated loopback configuration.",139);
            std::fprintf(stderr,"Server JAR and metadata verified; localhost :25577. Preparing client files.\n");
            std::fflush(stderr);
            const auto client=VanillaPrepare::install(VanillaPrepare::Mode::Client,version,game,source,clientTask);
            if(!client.error.isEmpty()) return report(client.error,140);
            QString error;
            const auto meta=VanillaPrepare::versionMetadata(version,source,planTask,error);
            if(meta.isEmpty()) return report(error,141);
            auto plan=VanillaLaunch::prepare(game,version,meta,{args.value("test-java-home")},2048,planTask);
            if(!plan.error.isEmpty()) return report(plan.error,142);
            if(!plan.appendLocalServer(25577)) return report("Official metadata did not yield an unambiguous Quick Play argument.",143);
            VanillaClientControl validate(staging,root);
            VanillaServerControl verifyServer(root);
            if(!validate.preparedFiles(id) || !verifyServer.installed() || verifyServer.accepted() ||
               QFileInfo::exists(QDir(host).filePath("eula.txt")) || !save(marker,magic))
                return report("The isolated profile failed its readiness checks.",144);
            std::fprintf(stderr,"Ready: %d official client files, %d assets; verified Java %d and Quick Play 127.0.0.1:25577. No EULA or Minecraft launch.\n",
                         client.files,plan.assets,plan.javaMajor);
            return 0;
        }
        const QFileInfo mark(marker);
        QFile input(marker);
        if(!PackFiles::plainDirectoryTree(root) || !mark.isFile() || PackFiles::redirected(mark) || mark.size()!=QByteArray(magic).size() ||
           !input.open(QIODevice::ReadOnly) || input.readAll()!=magic ||
           app.arguments().size()!=4)
            return report("This mode requires the prepared isolated profile and no additional options.",145);
        app.setApplicationDisplayName(QStringLiteral("Wither · Локальная проверка"));
    }
    const auto trayFixture=args.value("tray-ui-fixture");
    const bool trayTest=args.isSet("tray-ui-fixture");
    if(trayTest && (args.optionNames().size()!=1 || !args.positionalArguments().isEmpty() ||
       (trayFixture!="logic" && trayFixture!="fallback" && trayFixture!="register"))) return 191;
    const bool addonCatalogUi=args.isSet("server-addon-catalog-test") || args.isSet("server-addon-catalog-live");
    const bool panelsUi=args.isSet("server-live-panels-test");
    const bool rosterUi=args.isSet("server-players-ui-test");
    const bool bedrockHoursUi=args.isSet("bedrock-hours-ui-fixture");
    const bool trayItemsUi=args.isSet("tray-items-ui-fixture");
    const bool hoursUi=bedrockHoursUi || trayItemsUi || args.isSet("wither-hours-ui-fixture");
    if(hoursUi && (args.optionNames().size()!=1 || !args.positionalArguments().isEmpty())) return 780;
    const bool folderImportUi=args.isSet("folder-import-ui-test");
    if(folderImportUi && (args.optionNames().size()!=1 || !args.positionalArguments().isEmpty())) return 805;
#ifdef WITHER_ZIP_ORIGIN_UI_QA
    const bool zipOriginUi=args.isSet("zip-origin-warning-ui-test");
    if(zipOriginUi && (args.optionNames().size()!=1 || !args.positionalArguments().isEmpty())) return 870;
#else
    constexpr bool zipOriginUi=false;
#endif
    std::unique_ptr<QTemporaryDir> copiesScope;
    if(zipOriginUi || folderImportUi || trayTest || hoursUi || panelsUi || addonCatalogUi || rosterUi || args.isSet("server-copies-ui-test")) {
        copiesScope=std::make_unique<QTemporaryDir>();
        if(!copiesScope->isValid()) return 99;
    }
    const WitherScope scope{copiesScope ? (folderImportUi?copiesScope->filePath("profile"):copiesScope->path()) : portable?QDir::cleanPath(portableRoot):installedData,
                            portable || bool(copiesScope)};
    // Guard normal installed/portable sessions; diagnostic commands use their
    // own fixtures and never claim the user's launcher window.
    std::unique_ptr<QLockFile> launcherLock;
    const auto options=args.optionNames();
    if(args.positionalArguments().isEmpty() && (maintenanceSession || std::all_of(options.cbegin(),options.cend(),[](const auto &name){
        return name=="portable-data" || name=="local-smoke" || name=="linux-update-boot-ticket" || name=="wither-owned-github-update" || name=="discord-link" || name=="legacy-migration-frame" || name=="wpf-import-home" || name=="wpf-import-ui-test";
    }))) {
        if(!WitherScope::ensureDirectory(scope.root) || !scope.settingsAllowed()) {
            std::fputs("Wither data directory is unavailable.\n",stderr);
            return 31;
        }
        const auto lockPath=scope.path(".wither-launcher-window.lock");
        if(PackFiles::redirected(QFileInfo(lockPath))) return 31;
        launcherLock=std::make_unique<QLockFile>(lockPath);
        launcherLock->setStaleLockTime(0);
        if(!launcherLock->tryLock(0)) {
            if(launcherLock->error()==QLockFile::LockFailedError && incomingDiscord) {
                if(DiscordLinkReceiver::forward(scope.root,*incomingDiscord)) return 0;
                std::fputs("The running Wither window could not accept this invitation.\n",stderr);
                return 33;
            }
            if(launcherLock->error()==QLockFile::LockFailedError && !localSmoke) LauncherWake::notify(scope.root);
            std::fputs("Wither is already running for this data directory (or it is not writable).\n",stderr);
            return launcherLock->error()==QLockFile::LockFailedError?32:31;
        }
    }
    if(args.isSet("storage-test")) {
        QTemporaryDir a,b;
        if(!a.isValid() || !b.isValid() || scope.root.isEmpty()) return 11;
        const WitherScope first{a.path(),true}, second{b.path(),true};
        if(!WitherScope::ensureDirectory(a.filePath("one/two")) || !first.settingsAllowed() ||
           !QDir().mkdir(b.filePath("settings.ini.lock")) || second.settingsAllowed() ||
           WitherScope::ensureDirectory("relative") ||
           WitherScope::ensureDirectory(a.filePath("one/../two"))) return 12;
        auto p=first.settings();
        p.setValue("ui/key","portable"); p.sync();
        if(p.status()!=QSettings::NoError || QFileInfo(first.path("settings.ini")).size()<=0 ||
           first.settings().value("ui/key")!="portable" || second.settings().contains("ui/key") ||
           scope.settings().format()!=(portable?QSettings::IniFormat:QSettings::NativeFormat)) return 12;
        return 0;
    }
    if (args.isSet("launcher-settings-test") || args.isSet("smoke") || args.isSet("guide-test") || args.isSet("library-test") || args.isSet("pack-test") || args.isSet("pack-actions-test") || args.isSet("pack-content-test") || args.isSet("pack-updates-test") || args.isSet("profile-test") || args.isSet("friends-test") || args.isSet("workshop-test") || args.isSet("progress-test") || args.isSet("diagnostics-test")) qInstallMessageHandler([](QtMsgType type, const QMessageLogContext &, const QString &msg) {
        const auto text = msg.toUtf8();
        std::fprintf(stderr, "%s\n", text.constData());
        std::fflush(stderr);
    });
    Library library;
    const bool releaseLive=args.isSet("modpack-release-live-test");
    const bool catalogueLive=args.isSet("modpack-catalogue-live-test") || releaseLive;
    const bool mrpackLive=args.isSet("mrpack-ui-live-test") || catalogueLive;
    std::atomic_int catalogueDownloads{0};
    const bool mrpackCacheUi=args.isSet("mrpack-cache-ui-test");
    const bool mrpackSelectUi=args.isSet("mrpack-cache-select-test");
    const bool mrpackUpdateUi=args.isSet("mrpack-mod-update-test");
    if(mrpackUpdateUi && (!mrpackLive || mrpackCacheUi || mrpackSelectUi)) return 509;
    std::atomic_int selectionDownloads{0};
    if(mrpackSelectUi && (!mrpackLive || mrpackCacheUi)) return 478;
    std::atomic_int mrpackNetwork{0},mrpackJarNetwork{0};
    std::atomic_bool mrpackBlockJars{false};
    if(mrpackCacheUi && !mrpackLive) return 478;
    const bool importedFabricUi=args.isSet("imported-fabric-ui-test");
    const bool importedNeoUi=args.isSet("imported-neoforge-ui-test");
    const bool importedForgeUi=args.isSet("imported-forge-ui-test");
    const bool importedQuiltUi=args.isSet("imported-quilt-ui-test");
    const bool importedRuntimeUi=importedFabricUi || importedForgeUi || importedNeoUi || importedQuiltUi;
    const bool importedForgeFamily=importedForgeUi || importedNeoUi;
    const QString importedFamily=importedNeoUi?QStringLiteral("NeoForge"):importedForgeUi?QStringLiteral("Forge"):importedQuiltUi?QStringLiteral("Quilt"):QStringLiteral("Fabric");
    if(importedRuntimeUi && (!mrpackLive || !args.isSet("test-java-home") || int(importedFabricUi)+int(importedForgeUi)+int(importedNeoUi)+int(importedQuiltUi)!=1)) return 390;
    if(importedForgeFamily) qputenv("JAVA_HOME",args.value("test-java-home").toUtf8());
    std::unique_ptr<QTemporaryDir> mrpackScope,vanillaTest,authFixtureScope;
    const bool friendsUi=args.isSet("wither-friends-ui-fixture");
    const bool chatUi=args.isSet("wither-chat-ui-fixture");
    const bool relayUi=args.isSet("wither-relay-ui-fixture");
    const bool signedVisualUi=args.isSet("wither-social-visual-fixture");
    const auto signedVisual=signedVisualUi ? SignedSocialVisual::load(args.value("wither-social-visual-fixture")) : QJsonObject{};
    if(signedVisualUi && (signedVisual.isEmpty() || args.value("wither-social-visual-output").isEmpty())) return 180;
    const bool sendUi=args.isSet("wither-send-ui-fixture");
    const bool receiptUi=args.isSet("wither-receipt-ui-fixture");
    const bool unreadUi=args.isSet("wither-unread-ui-fixture");
    const bool toastUi=args.isSet("wither-toast-ui-fixture");
    const bool nickUi=args.isSet("wither-nickname-ui-fixture");
    const bool miniUi=args.isSet("wither-mini-profile-ui-fixture");
    const bool requestsUi=args.isSet("wither-requests-ui-fixture");
    const bool publicFriendUi=args.isSet("wither-public-friend-ui-fixture");
    if(args.isSet("mojang-portrait-live-test")) {
        ContentTransfer task;
        const auto nick=args.value("mojang-portrait-nickname");
        const auto face=PlayerHead::lookup(nick.isEmpty() ? QStringLiteral("jeb_") : nick,task);
        if(face.isEmpty()) {std::fputs("Official portrait unavailable.\n",stderr);return 488;}
        std::puts("Official lookup and PNG head decode verified for a public sample.");
        return 0;
    }
    const bool publicPortraitUi=args.isSet("wither-public-portrait-ui-fixture");
    const bool publicNicknameUi=args.isSet("wither-public-nickname-ui-fixture") || publicPortraitUi;
    const bool ownProgressUi=args.isSet("wither-own-progress-ui-fixture");
    const bool shopUi=args.isSet("wither-shop-ui-fixture");
    const bool visibilityUi=args.isSet("wither-visibility-ui-fixture");
    const bool gameInvitesUi=args.isSet("wither-game-invites-ui-fixture");
    const bool gameInviteSendUi=args.isSet("wither-game-invite-send-ui-fixture");
    const bool pinnedInviteUi=args.isSet("wither-pinned-invite-ui-test");
    const bool authUi=discordLinkUi || hoursUi || signedVisualUi || pinnedInviteUi || gameInviteSendUi || gameInvitesUi || shopUi || visibilityUi || ownProgressUi || publicFriendUi || publicNicknameUi || friendsUi || chatUi || relayUi || sendUi || receiptUi || unreadUi || toastUi || nickUi || miniUi || requestsUi || args.isSet("minecraft-auth-ui-fixture");
    const QString firstPack="10000000-0000-4000-8000-000000000001", secondPack="10000000-0000-4000-8000-000000000002",
                  projectPack="10000000-0000-4000-8000-000000000003", reinstalledPack="10000000-0000-4000-8000-000000000004";
    if(authUi) {
        authFixtureScope=std::make_unique<QTemporaryDir>();
        if(!authFixtureScope->isValid()) return 287;
    }
    if(args.isSet("purpur-public-catalogue-test")) {
        CreationVersions catalog(true,true);
        QEventLoop loop;
        QTimer timer;timer.setSingleShot(true);
        QObject::connect(&timer,&QTimer::timeout,&loop,&QEventLoop::quit);
        QObject::connect(&catalog,&CreationVersions::changed,&loop,[&] {if(!catalog.busy()) loop.quit();});
        timer.start(25000);
        catalog.load("Purpur","1.21.1");
        if(catalog.busy()) loop.exec();
        if(catalog.busy() || catalog.game()!="1.21.1" || catalog.builds().isEmpty()) {
            std::fprintf(stderr,"%s\n",qUtf8Printable(catalog.notice()));return 802;
        }
        std::printf("Official Purpur catalogue: %lld eligible 1.21.x versions, %lld exact builds for %s; newest %s.\n",
            static_cast<long long>(catalog.games().size()),static_cast<long long>(catalog.builds().size()),
            qUtf8Printable(catalog.game()),qUtf8Printable(catalog.builds().first()));
        QNetworkAccessManager net;
        QDeadlineTimer deadline(12000);
        ContentTransfer task;
        const auto plugins=ServerAddonCatalog::search({"1.21.1","purpur"},QStringLiteral("VeinMiner"),
            ServerAddonCatalog::network(net,deadline),task);
        if(!plugins.error.isEmpty() || plugins.rows.isEmpty()) {
            std::fprintf(stderr,"Purpur plugins: %s\n",qUtf8Printable(plugins.error));return 807;
        }
        std::printf("Official Modrinth: %lld Purpur plugin result(s) for Minecraft 1.21.1.\n",
            static_cast<long long>(plugins.rows.size()));
        return 0;
    }
    if(args.isSet("purpur-catalogue-test")) {
        using Family=PaperServer::Family;
        auto catalogue=[](const QUrl &u,qint64,ContentTransfer &)->QByteArray{
            if(u==QUrl("https://api.purpurmc.org/v2/purpur/1.21.1/latest") ||
               u==QUrl("https://api.purpurmc.org/v2/purpur/1.21.1/42"))
                return R"({"project":"purpur","version":"1.21.1","build":"42","result":"SUCCESS","md5":"0123456789abcdef0123456789abcdef"})";
            return R"({"project":"purpur","version":"1.21.1","build":"42","result":"FAIL","md5":"0123456789abcdef0123456789abcdef"})";
        };
        ContentTransfer task;QString error;
        CreationVersions selector(true,true,nullptr,[](const QUrl &u,qint64,ContentTransfer &)->QByteArray{
            if(u==QUrl("https://api.purpurmc.org/v2/purpur"))
                return R"({"project":"purpur","versions":["1.20.1","1.21.1","1.21.4","1.21.1"]})";
            if(u==QUrl("https://api.purpurmc.org/v2/purpur/1.21.1"))
                return R"({"project":"purpur","version":"1.21.1","builds":{"latest":"42","all":["41","42","42","bad"]}})";
            return {};
        });
        QEventLoop loop;
        QObject::connect(&selector,&CreationVersions::changed,&loop,[&] {if(!selector.busy()) loop.quit();});
        QTimer::singleShot(5000,&loop,&QEventLoop::quit);
        selector.load("Purpur","1.21.1");
        if(selector.busy()) loop.exec();
        const ServerAddonCatalog::Target plugins{"1.21.1","purpur"};
        ServerAddonImport::Entry entry; entry.folder="plugins";
        if(selector.busy() || selector.games()!=QStringList{"1.21.4","1.21.1"} ||
           selector.builds()!=QStringList{"42","41"} || !plugins.plugin() ||
           ServerAddonCatalog::searchUrl(plugins,"").isEmpty() || ServerAddonImport::incompatible(entry,"Purpur")) return 808;
        entry.folder="mods";
        if(!ServerAddonImport::incompatible(entry,"Purpur")) return 809;
        const auto good=PaperServer::resolve("1.21.1","42",catalogue,task,error,Family::Purpur);
        const auto latest=PaperServer::resolve("1.21.1","",catalogue,task,error,Family::Purpur);
        return good && latest && good->url==QUrl("https://api.purpurmc.org/v2/purpur/1.21.1/42/download") &&
            good->publisherMd5.size()==32 && good->sha256.isEmpty() && latest->build==42 &&
            !PaperServer::resolve("1.21.1","21",catalogue,task,error,Family::Purpur) &&
            !PaperServer::resolve("1.20.1","42",catalogue,task,error,Family::Purpur) ? 0 : 803;
    }
    if(args.isSet("paper-catalogue-test") || args.isSet("folia-catalogue-test")) {
        const auto family=args.isSet("folia-catalogue-test")?PaperServer::Family::Folia:PaperServer::Family::Paper;
        const auto leafProject=PaperServer::project(family);
        const auto origin="https://fill.papermc.io/v3/projects/"+leafProject+"/versions/1.21.1/builds";
        const auto row=[&](int number,const QString &channel) {
            const QString sha(64,'a');
            const auto leaf=leafProject+"-1.21.1-"+QString::number(number)+".jar";
            return QJsonObject{{"id",number},{"channel",channel},{"downloads",QJsonObject{{"server:default",QJsonObject{
                {"name",leaf},{"url","https://fill-data.papermc.io/v1/objects/"+sha+"/"+leaf},{"size",1024},
                {"checksums",QJsonObject{{"sha256",sha}}}}}}}};
        };
        QJsonArray rows{row(120,"STABLE"),row(999,"EXPERIMENTAL"),row(133,"STABLE")};
        QJsonObject exact=row(133,"STABLE");
        const auto doc=[&](const QUrl &u,qint64,ContentTransfer &)->QByteArray{
            if(u==QUrl(origin)) return QJsonDocument(rows).toJson();
            if(u==QUrl(origin+"/133")) return QJsonDocument(exact).toJson();
            return {};
        };
        ContentTransfer task;QString error;
        auto resolve=[&](const QString &build={}){return PaperServer::resolve("1.21.1",build,doc,task,error,family);};
        const auto latest=resolve(),pinned=resolve("133");
        if(!latest || !pinned || latest->build!=133 || pinned->build!=133 || resolve("999") || resolve("../133")) return 497;
        rows.append(row(133,"STABLE"));
        if(resolve()) return 498;
        exact["id"]=134;
        if(resolve("133")) return 498;
        exact=row(133,"EXPERIMENTAL");
        if(resolve("133")) return 498;
        exact=row(133,"STABLE");
        auto downloads=exact["downloads"].toObject();
        auto artifact=downloads["server:default"].toObject();
        artifact["url"]="https://example.invalid/paper-1.21.1-133.jar";
        downloads["server:default"]=artifact;exact["downloads"]=downloads;
        if(resolve("133")) return 499;
        auto wrongFamily=exact;
        artifact["name"]=(family==PaperServer::Family::Paper?QString("folia"):QString("paper"))+"-1.21.1-133.jar";
        artifact["url"]="https://fill-data.papermc.io/v1/objects/"+QString(64,'a')+"/"+artifact["name"].toString();
        downloads["server:default"]=artifact;wrongFamily["downloads"]=downloads;exact=wrongFamily;
        if(resolve("133") || latest->family!=family) return 499;
        std::fprintf(stderr,"%s: stable-only, exact build, conflicting IDs, wrong origin and cross-family artifact rejected.\n",
            qUtf8Printable(PaperServer::title(family)));
        return 0;
    }
    const bool foliaServerUi=args.isSet("folia-server-ui-test");
    const bool purpurServerUi=args.isSet("purpur-server-ui-test");
    const bool paperServerUi=purpurServerUi || foliaServerUi || args.isSet("paper-server-ui-test");
    const auto paperFamily=purpurServerUi?PaperServer::Family::Purpur:foliaServerUi?PaperServer::Family::Folia:PaperServer::Family::Paper;
    const auto paperTitle=PaperServer::title(paperFamily),paperJar=PaperServer::jar(paperFamily);
    const auto paperOption=purpurServerUi?"purpur-server-ui-test":foliaServerUi?"folia-server-ui-test":"paper-server-ui-test";
    const auto paperBuild=args.value("paper-build");
    if(paperServerUi && ((!purpurServerUi && !args.isSet("test-java-home")) || (!paperBuild.isEmpty() && !PaperServer::safeBuild(paperBuild)))) return 497;
    const bool quiltServerUi=args.isSet("quilt-server-ui-test");
    const bool fabricServerUi=quiltServerUi || args.isSet("fabric-server-ui-test");
    const bool neoServerUi=args.isSet("neoforge-server-ui-test");
    const bool forgeServerUi=neoServerUi || args.isSet("forge-server-ui-test");
    const QString forgeFamily=neoServerUi?"NeoForge":"Forge";
    const auto forgeOption=neoServerUi?"neoforge-server-ui-test":"forge-server-ui-test";
    const auto forgeBuild=args.value("forge-build");
    if(forgeServerUi) {
        if(!ForgeServerPrep::supported(args.value(forgeOption),forgeBuild,forgeFamily) || !args.isSet("test-java-home")) return 460;
        qputenv("JAVA_HOME",args.value("test-java-home").toUtf8());
    }
    const bool eulaUi=args.isSet("server-eula-ui-test");
    const bool metricsUi=args.isSet("server-metrics-ui-test");
    const bool copiesUi=args.isSet("server-copies-ui-test");
    const bool worldUi=args.isSet("server-world-ui-test");
    const bool launchSettingsUi=args.isSet("server-launch-ui-test");
    if(launchSettingsUi && args.isSet("test-java-home")) qputenv("JAVA_HOME",args.value("test-java-home").toUtf8());
    const bool serverProfilesLive=args.isSet("server-profiles-live-test");
    const bool serverProfilesUi=serverProfilesLive || args.isSet("server-profiles-ui-test");
    if(args.isSet("server-modrinth-policy-test")){
        const QString url="https://modrinth.com/modpack/adrenaline/version/z0yA5wkL";
        const QString digest(128,'a');
        const QJsonObject p{{"id","BYN9yKrV"},{"slug","adrenaline"},{"title","Adrenaline"},{"project_type","modpack"},{"server_side","optional"}};
        QJsonObject file{{"filename","pack.mrpack"},{"size",1000},{"primary",true},
            {"url","https://cdn.modrinth.com/data/BYN9yKrV/versions/z0yA5wkL/pack.mrpack"},{"hashes",QJsonObject{{"sha512",digest}}}};
        QJsonObject v{{"id","z0yA5wkL"},{"project_id","BYN9yKrV"},{"name","Fixture"},{"status","listed"},
            {"environment","server_only"},{"game_versions",QJsonArray{"1.20.1"}},{"loaders",QJsonArray{"fabric"}},{"files",QJsonArray{file}}};
        int calls=0;
        const auto doc=[&](const QUrl &u,qint64,ContentTransfer &)->QByteArray{
            ++calls;
            if(u==QUrl("https://api.modrinth.com/v2/project/adrenaline")) return QJsonDocument(p).toJson();
            if(u==QUrl("https://api.modrinth.com/v2/version/z0yA5wkL")) return QJsonDocument(v).toJson();
            return {};
        };
        ContentTransfer task;
        if(ServerModrinth::lookup("https://modrinth.com/modpack/adrenaline",doc,task).error.isEmpty() ||
           ServerModrinth::lookup("https://example.com/modpack/adrenaline/version/z0yA5wkL",doc,task).error.isEmpty() || calls!=0)
            return 516;
        const auto offer=ServerModrinth::lookup(url,doc,task);
        if(!offer.error.isEmpty() || offer.id!="z0yA5wkL" || offer.digest!=digest || calls!=2) return 517;
        v["files"]=QJsonArray{file,file};
        if(ServerModrinth::lookup(url,doc,task).error.isEmpty()) return 518;
        file["url"]="https://cdn.modrinth.com/data/BYN9yKrV/versions/other123/pack.mrpack";
        v["files"]=QJsonArray{file};
        if(ServerModrinth::lookup(url,doc,task).error.isEmpty()) return 519;
        std::puts("Exact server-only release metadata accepted; wrong host, project-only link, ambiguous file and wrong CDN version rejected.");
        return 0;
    }
    const bool serverLinkUi=args.isSet("server-modrinth-ui-test");
    const bool serverPackUi=serverLinkUi || args.isSet("server-mrpack-ui-test");
    if(serverPackUi && args.isSet("test-java-home")) qputenv("JAVA_HOME",args.value("test-java-home").toUtf8());
    const bool vanillaUi=panelsUi || addonCatalogUi || rosterUi || copiesUi || metricsUi || launchSettingsUi || worldUi || serverProfilesUi || serverPackUi || eulaUi || paperServerUi || forgeServerUi || fabricServerUi || args.isSet("vanilla-server-ui-test");
    const bool packAutomationUi=args.isSet("pack-automation-test");
    const bool clientFixture=packAutomationUi || args.isSet("vanilla-client-card-test");
    const bool quiltUi=args.isSet("quilt-client-ui-test");
    const bool fabricUi=quiltUi || args.isSet("fabric-client-ui-test");
    const bool neoClientUi=args.isSet("neoforge-client-ui-test");
    const bool forgeClientUi=neoClientUi || args.isSet("forge-client-ui-test");
    const QString clientFamily=neoClientUi?QStringLiteral("NeoForge"):QStringLiteral("Forge");
    const bool clientUi=clientFixture || fabricUi || forgeClientUi || args.isSet("vanilla-client-ui-test");
    const auto clientVersion=clientFixture ? QStringLiteral("1.20.1") : args.value(neoClientUi?"neoforge-client-ui-test":forgeClientUi?"forge-client-ui-test":quiltUi?"quilt-client-ui-test":fabricUi?"fabric-client-ui-test":"vanilla-client-ui-test");
#ifdef WITHER_OWNED_REAL_CLIENT_TEST
    const bool realClientProbe=clientUi && !clientFixture && args.isSet("test-java-home") &&
                               qEnvironmentVariableIntValue("WITHER_OWNED_REAL_CLIENT_TEST")==1;
    if(realClientProbe) qputenv("JAVA_HOME",args.value("test-java-home").toUtf8());
#endif
    if(forgeClientUi) {
        if(!ForgeClientPrep::supported(clientVersion,forgeBuild,clientFamily) || !args.isSet("test-java-home")) return 461;
        qputenv("JAVA_HOME",args.value("test-java-home").toUtf8());
    }
    const auto fabricLoader=args.value("fabric-loader");
    const QString createFamily=quiltUi ? QStringLiteral("Quilt") : clientFamily;
    const auto createBuild=quiltUi ? fabricLoader : forgeBuild;
    if(fabricServerUi && (!FabricProfile::safeVersion(fabricLoader) || (quiltServerUi && !args.isSet("test-java-home")))) return 382;
    if(fabricUi && (!FabricProfile::safeVersion(fabricLoader) || !args.isSet("test-java-home"))) return 382;
    if(vanillaUi || clientUi) {
        vanillaTest=std::make_unique<QTemporaryDir>();
        if(!vanillaTest->isValid()) return 272;
    }
    SkinPreview skin;
    JournalReport journalReport;
    ServerConsole serverConsole;
    const bool selectorFixture=args.isSet("creation-versions-ui-test");
    const bool editionsUi=bedrockHoursUi || args.isSet("windows-editions-status-test");
    const bool offlineUi=args.isSet("offline-launch-ui-probe");
    if(offlineUi) {
        QFile marker(scope.path("TEST-witheroffline.txt"));
        if(!portable || args.optionNames().size()!=2 || !QDir(scope.root).dirName().startsWith("wither-offline-fixture-") ||
           !PackFiles::plainDirectoryTree(scope.root) || PackFiles::redirected(QFileInfo(marker)) ||
           !marker.open(QIODevice::ReadOnly) || marker.read(64)!="Wither offline GUI fixture v1") return 213;
    }
    const bool updateArrowUi=args.isSet("launcher-update-arrow-test")
#ifdef WITHER_OWNED_UPDATE_UI_LAB
        || ownedUpdateRoot.pin
#endif
        ;
    const bool discordUi=args.isSet("discord-presence-test");
    const bool installProgressUi=args.isSet("installation-progress-ui-test");
    const bool interactive = !zipOriginUi && !folderImportUi && !installProgressUi && !wpfImportTest && !discordLinkUi && !discordUi && !updateArrowUi && !maintenanceSession && !trayTest && !trayItemsUi && !offlineUi && !editionsUi && !selectorFixture && !args.isSet("server-navigation-ui-test") && !args.isSet("interface-motion-ui-test") && !args.isSet("winter-motion-ui-test") && !args.isSet("local-join-ui-test") && !args.isSet("launcher-settings-test") && !args.isSet("smoke") && !args.isSet("guide-test") && !args.isSet("capture") && !args.isSet("library-test") && !args.isSet("pack-test") && !args.isSet("pack-actions-test") && !args.isSet("pack-content-test") && !args.isSet("pack-updates-test") && !args.isSet("profile-test") && !args.isSet("friends-test") && !args.isSet("workshop-test") && !args.isSet("progress-test") && !args.isSet("diagnostics-test");
    if(interactive) library.setArchiveVersionResolver(CreationVersions::compatibleArchiveBuild);
    WitherDiscordLinkFixture::Counters discordLinkCounters;
    if(mrpackLive){
        mrpackScope=std::make_unique<QTemporaryDir>();
        if(!mrpackScope->isValid()) return 260;
        library.setOwnedPath(mrpackScope->filePath("pack-catalog.json"));
        const auto source=WitherHttp::downloadPackFiles(MrpackFiles::allowedUrl);
        if(mrpackCacheUi) library.setModrinthImportSource([&mrpackNetwork,&mrpackJarNetwork,&mrpackBlockJars,source](const QUrl &u,qint64 size,QIODevice &sink,ContentTransfer &task){
            ++mrpackNetwork;
            const bool jar=u.path().endsWith(".jar",Qt::CaseInsensitive);
            if(jar) ++mrpackJarNetwork;
            return !(jar && mrpackBlockJars.load()) && source(u,size,sink,task);
        });
        else if(catalogueLive) {
            library.setPinnedMetadata(WitherHttp::publicDocument);
            library.setModrinthImportSource([source,&catalogueDownloads](const QUrl &u,qint64 bytes,QIODevice &sink,ContentTransfer &task){
                ++catalogueDownloads;
                return source(u,bytes,sink,task);
            });
        } else library.setModrinthImportSource(source);
        if(mrpackSelectUi) library.setModCatalogSource(std::make_shared<ModrinthLocalCatalog::PublicSource>(mrpackScope->path()),
            [&selectionDownloads](const QUrl &,qint64,QIODevice &,ContentTransfer &){++selectionDownloads;return false;});
    } else if(clientUi) {
        if(!library.setOwnedPath(vanillaTest->filePath("pack-catalog.json"))) return 706;
    } else if(authUi) {
        const auto catalogPath=authFixtureScope->filePath("pack-catalog.json");
        OwnedPackCatalog fixtureCatalog(catalogPath);
        QJsonArray rows;
        if(!fixtureCatalog.load(rows)) return 298;
        const QJsonObject origin{{"Project","SameProject"},{"Version","V1"},{"Sha512",QString(128,'a')}};
        for(const auto &id:{firstPack,secondPack,projectPack,reinstalledPack}) {
            const bool local=id==firstPack || id==secondPack;
            rows.append(QJsonObject{{"Id",id},{"Name",local ? "Same display name" : id==projectPack ? "Alpha project" : "Beta project"},
                {"Minecraft","1.20.1"},{"Loader","Vanilla"},{"ManifestSource",local ? QJsonObject{} : origin},
                {"Preview",QJsonObject{{"PlayedSeconds",999999}}}});
        }
        if(!fixtureCatalog.save(rows) || !library.setOwnedPath(catalogPath)) return 298;
        if(discordLinkUi) {
            library.setPinnedMetadata([&discordLinkCounters](const QUrl &u,qint64,ContentTransfer &task) {
                return WitherDiscordLinkFixture::metadata(u,task,discordLinkCounters);
            });
            library.setModrinthImportSource([&discordLinkCounters](const QUrl &,qint64,QIODevice &,ContentTransfer &){
                ++discordLinkCounters.archives;return false;
            });
        }
        if(pinnedInviteUi) {
            library.setPinnedMetadata(WitherHttp::publicDocument);
            library.setModrinthImportSource(WitherHttp::downloadPackFiles(MrpackFiles::allowedUrl));
        }
    } else if(zipOriginUi || folderImportUi || profileLab || offlineUi || maintenanceSession || wpfImportTest) {
        if(!library.setOwnedPath(scope.path("pack-catalog.json"))) return 106;
    } else if(interactive && !vanillaUi){
        if(scope.root.isEmpty() || (portable && !QDir().mkpath(scope.root))) return 10;
        library.setOwnedPath(scope.path("pack-catalog.json"));
        library.setPinnedMetadata(WitherHttp::publicDocument);
        library.setModrinthImportSource(WitherHttp::downloadPackFiles(MrpackFiles::allowedUrl));
        library.setModCatalogSource(std::make_shared<ModrinthLocalCatalog::PublicSource>(scope.root),
                                    WitherHttp::download(ModJarCache::official));
        if(args.isSet("library")) library.openFile(QUrl::fromLocalFile(QFileInfo(args.value("library")).absoluteFilePath()));
    } else if(args.isSet("library") && !library.load(args.value("library")) && args.isSet("smoke")) return 2;
    const bool realServer=trayItemsUi || (interactive && !mrpackLive && !clientUi && !authUi);
    const bool realClient=zipOriginUi || offlineUi || interactive && !mrpackLive && !vanillaUi && !authUi;
    auto source=VanillaPrepare::official();
    std::atomic_int offlineRequests{0};
    if(offlineUi) source={[&](const QUrl &,qint64,ContentTransfer &){++offlineRequests;return QByteArray{};},
                         [&](const QUrl &,qint64,QIODevice &,ContentTransfer &){++offlineRequests;return false;},{},{}};
    if(clientFixture) {
        const auto sha=[](const QByteArray &v){return QString::fromLatin1(QCryptographicHash::hash(v,QCryptographicHash::Sha1).toHex());};
        const QByteArray jar="vanilla-jar",object="resource";
        const auto idx=QJsonDocument(QJsonObject{{"objects",QJsonObject{{"test.ogg",QJsonObject{
            {"hash",sha(object)},{"size",object.size()}}}}}}).toJson();
        const auto ref=[&](const QString &url,const QByteArray &v){return QJsonObject{{"url",url},{"sha1",sha(v)},{"size",v.size()}};};
        auto asset=ref("https://piston-meta.mojang.com/fixture-index.json",idx);
        asset["id"]="5";
        const auto meta=QJsonDocument(QJsonObject{{"id",clientVersion},{"javaVersion",QJsonObject{{"majorVersion",17}}},
            {"assetIndex",asset},{"downloads",QJsonObject{{"client",ref("https://piston-data.mojang.com/fixture.jar",jar)}}},
            {"libraries",QJsonArray{}}}).toJson();
        const auto manifest=QJsonDocument(QJsonObject{{"versions",QJsonArray{QJsonObject{{"id",clientVersion},
            {"type","release"},{"url","https://piston-meta.mojang.com/fixture-version.json"},{"sha1",sha(meta)}}}}}).toJson();
        source={
            [meta,manifest](const QUrl &u,qint64,ContentTransfer &){return u.path().endsWith("fixture-version.json")?meta:manifest;},
            [jar,object,idx](const QUrl &u,qint64,QIODevice &sink,ContentTransfer &){
                const auto data=u.host()=="resources.download.minecraft.net"?object:u.path().endsWith("fixture-index.json")?idx:jar;
                return sink.write(data)==data.size();
            },{}
        };
    }
    if(hoursUi) {
        source=WitherHoursFixture::source();
        if(!WitherHoursFixture::prepare(authFixtureScope->path(),args.value(trayItemsUi ? "tray-items-ui-fixture" : bedrockHoursUi ? "bedrock-hours-ui-fixture" : "wither-hours-ui-fixture"))) return 781;
    }
    VanillaClientControl vanillaClient(library,hoursUi ? authFixtureScope->path() : importedRuntimeUi ? mrpackScope->path() : clientUi ? vanillaTest->path() : realClient ? scope.root : QString{},nullptr,source);
    const QString scheduledPack="10000000-0000-4000-8000-000000000033";
    std::atomic_int scheduledMetadata{0}, scheduledArchives{0};
    if(packAutomationUi) {
        const auto catalogPath=vanillaTest->filePath("pack-catalog.json");
        OwnedPackCatalog fixture(catalogPath);
        QJsonArray rows;
        if(!fixture.load(rows)) return 706;
        rows.append(QJsonObject{{"Id",scheduledPack},{"Name","Existing Modrinth pack"},
            {"Minecraft","1.20.1"},{"Loader","Fabric"},{"LoaderVersion","0.16.14"},{"ArchiveFormat","Modrinth"},
            {"ManifestSource",QJsonObject{{"Project","DemoProj"},{"Version","OldVers1"},{"Sha512",QString(128,'a')}}}});
        if(!fixture.save(rows) || !library.setOwnedPath(catalogPath)) return 706;
        library.setPinnedMetadata([&](const QUrl &u,qint64,ContentTransfer &task) {
            if(task.cancelled() || u.host()!="api.modrinth.com") return QByteArray{};
            ++scheduledMetadata;
            const auto row=[](const QString &id,const QString &date,QChar hash) {
                QJsonObject file{{"filename","pack.mrpack"},{"primary",true},{"size",72},
                    {"url","https://cdn.modrinth.com/data/DemoProj/versions/"+id+"/pack.mrpack"},
                    {"hashes",QJsonObject{{"sha512",QString(128,hash)}}}};
                return QJsonObject{{"id",id},{"project_id","DemoProj"},{"status","listed"},
                    {"date_published",date},{"version_type","release"},{"game_versions",QJsonArray{"1.20.1"}},
                    {"loaders",QJsonArray{"fabric"}},{"files",QJsonArray{file}}};
            };
            if(u.path()=="/v2/version/OldVers1")
                return QJsonDocument(row("OldVers1","2026-11-01T10:00:00Z",'a')).toJson();
            if(u.path()=="/v2/project/DemoProj/version")
                return QJsonDocument(QJsonArray{row("NewVers1","2026-12-01T10:00:00Z",'b')}).toJson();
            return QByteArray{};
        });
        library.setModrinthImportSource([&](const QUrl &,qint64,QIODevice &,ContentTransfer &){++scheduledArchives;return false;});
    }
    if(packAutomationUi || (realClient && interactive && !localSmoke && !maintenanceSession)) {
        const auto autoScope=packAutomationUi?WitherScope{vanillaTest->path(),true}:scope;
        library.enablePackAutomation(autoScope,[&vanillaClient]{
            return !vanillaClient.busy() && vanillaClient.runningId().isEmpty() && !vanillaClient.liveGame();
        },[&vanillaClient](const QString &id){
            return vanillaClient.canPrepare(id) && vanillaClient.start(id);
        });
    }
    if(realClient || mrpackUpdateUi) library.enableModUpdates([&vanillaClient](const QString &id){
        return vanillaClient.mayEditPack(id);
    });
    if(rosterUi) {
        const auto java=copiesScope->filePath("stub-java");
        const auto profile=vanillaTest->filePath("local-vanilla-server");
        const auto put=[](const QString &file,const QByteArray &v){
            QFile f(file);return f.open(QIODevice::WriteOnly|QIODevice::NewOnly) && f.write(v)==v.size();
        };
        const QByteArray jar="player fixture";
        const auto sha=QString::fromLatin1(QCryptographicHash::hash(jar,QCryptographicHash::Sha1).toHex());
        const auto fixture=QJsonDocument(QJsonObject{{"id","1.20.1"},{"javaVersion",QJsonObject{{"majorVersion",17}}},
            {"downloads",QJsonObject{{"server",QJsonObject{{"size",jar.size()},{"sha1",sha}}}}}}).toJson();
        if(!QDir().mkpath(java+"/bin") || !QDir().mkpath(profile) ||
           !QFile::copy(args.value("server-players-ui-test"),java+"/bin/java.exe") ||
           !put(java+"/release","JAVA_VERSION=\"17.0.10\"\n") ||
           !put(profile+"/version.json",fixture) || !put(profile+"/server.jar",jar) ||
           !put(profile+"/server.properties","server-ip=127.0.0.1\nenable-status=false\nwhite-list=false\n") ||
           !put(profile+"/eula.txt","eula=true\n") || !put(profile+"/ops.json","[]") ||
           !put(profile+"/whitelist.json","[]") || !put(profile+"/banned-players.json","[]") ||
           !put(profile+"/roster.fixture","There are 2 of a max of 20 players online: Steve, Alex_1") ||
           !put(profile+"/commands.fixture","success")) return 108;
        qputenv("JAVA_HOME",java.toUtf8());
    }
    if(panelsUi || addonCatalogUi || copiesUi || eulaUi || worldUi || launchSettingsUi || metricsUi) {
        const auto dir=vanillaTest->filePath("local-vanilla-server");
        const auto fixture=QJsonObject{{"id","1.20.1"},{"javaVersion",QJsonObject{{"majorVersion",17}}},
            {"downloads",QJsonObject{{"server",QJsonObject{{"size",copiesUi?11:123},{"sha1",copiesUi?QString::fromLatin1(QCryptographicHash::hash("fixture jar",QCryptographicHash::Sha1).toHex()):QString(40,'a')}}}}}};
        QFile metadata(QDir(dir).filePath("version.json"));
        if(!QDir().mkpath(dir) || !metadata.open(QIODevice::WriteOnly|QIODevice::NewOnly) ||
           metadata.write(QJsonDocument(fixture).toJson())<=0) return 466;
        if(addonCatalogUi) {
            metadata.close();
            QFile fabric(QDir(dir).filePath("wither-fabric-server.json"));
            const QByteArray text=R"({"game":"1.20.1","loader":"0.16.14","id":"fabric-loader-0.16.14-1.20.1"})";
            if(!fabric.open(QIODevice::WriteOnly|QIODevice::NewOnly) || fabric.write(text)!=text.size()) return 183;
        }
        if(panelsUi) {
            const auto put=[](const QString &file,const QByteArray &v){
                QFile f(file);return f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(v)==v.size();
            };
            const QDir d(dir);
            if(!QDir().mkpath(d.filePath("mods")) || !QDir().mkpath(d.filePath("plugins")) ||
               !put(d.filePath("mods/Example.jar"),"test") || !put(d.filePath("plugins/Disabled.jar.disabled"),"test") ||
               !put(d.filePath("mods/ignore.txt"),"test") ||
               !put(d.filePath("server.properties"),"server-ip=127.0.0.1\nserver-port=25577\nmotd=Test server\nrcon.password=PRIVATE\n") ||
               !put(d.filePath("wither-eeeeeeee-eeee-4eee-8eee-eeeeeeeeeeee.log"),"[stdout] [Server thread/INFO]: example\n[stderr] bounded warning\n"))
                return 161;
        }
        if(eulaUi) {
            QFile port(QDir(dir).filePath("server.properties"));
            if(!port.open(QIODevice::WriteOnly|QIODevice::NewOnly) ||
               port.write("server-ip=127.0.0.1\nserver-port=25577\nonline-mode=true\nenable-rcon=false\n")<=0) return 150;
        }
        if(copiesUi) {
            metadata.close();
            QFile jar(QDir(dir).filePath("server.jar")), props(QDir(dir).filePath("server.properties"));
            if(!jar.open(QIODevice::WriteOnly|QIODevice::NewOnly) || jar.write("fixture jar")!=11 ||
               !props.open(QIODevice::WriteOnly|QIODevice::NewOnly) ||
               props.write("server-ip=127.0.0.1\nonline-mode=true\nenable-rcon=false\n")<=0) return 98;
        }
        if(worldUi || launchSettingsUi) {
            metadata.close();
            QFile properties(QDir(dir).filePath("server.properties"));
            const QByteArray original="# world fixture\r\nserver-ip=127.0.0.1\r\nserver-port=25565\r\nonline-mode=true\r\n"
                "enable-rcon=false\r\ncustom-path=C:\\server\r\nview-distance=14\r\nsimulation-distance=10\r\npvp=true\r\n";
            if(!properties.open(QIODevice::WriteOnly|QIODevice::NewOnly) || properties.write(original)!=original.size()) return 534;
            properties.close();
            const auto older=vanillaTest->filePath("local-server-5d1ccb88-c884-4ecd-98aa-70a53c4b7863");
            auto legacy=fixture;legacy["id"]="1.17.1";
            QFile otherMeta(QDir(older).filePath("version.json"));
            QFile otherConfig(QDir(older).filePath("server.properties"));
            const auto doc=QJsonDocument(legacy).toJson();
            if(!QDir().mkpath(older) || !otherMeta.open(QIODevice::WriteOnly|QIODevice::NewOnly) || otherMeta.write(doc)!=doc.size() ||
               !otherConfig.open(QIODevice::WriteOnly|QIODevice::NewOnly) || otherConfig.write(original)!=original.size()) return 535;
        }
    }
    auto serverSource=VanillaPrepare::official();
    if(serverProfilesUi && !serverProfilesLive) {
        const auto sha=[](const QByteArray &v){return QString::fromLatin1(QCryptographicHash::hash(v,QCryptographicHash::Sha1).toHex());};
        const QMap<QString,QByteArray> files{{"1.20.1","vanilla-server-one"},{"1.21.1","vanilla-server-two"}};
        QMap<QString,QByteArray> documents;
        QJsonArray rows;
        for(auto it=files.cbegin();it!=files.cend();++it) {
            const auto v=it.key(),leaf="/"+v+".json";
            const QJsonObject jar{{"url","https://piston-data.mojang.com/"+v+".jar"},{"size",it.value().size()},{"sha1",sha(it.value())}};
            const QJsonObject meta{{"id",v},{"javaVersion",QJsonObject{{"majorVersion",17}}},{"downloads",QJsonObject{{"server",jar}}}};
            documents[leaf]=QJsonDocument(meta).toJson();
            rows.append(QJsonObject{{"id",v},{"type","release"},{"url","https://piston-meta.mojang.com"+leaf},{"sha1",sha(documents[leaf])}});
        }
        const auto index=QJsonDocument(QJsonObject{{"versions",rows}}).toJson();
        serverSource={
            [documents,index](const QUrl &u,qint64,ContentTransfer &){return documents.value(u.path(),index);},
            [files](const QUrl &u,qint64,QIODevice &sink,ContentTransfer &){
                const auto data=files.value(QFileInfo(u.path()).completeBaseName());
                return !data.isEmpty() && sink.write(data)==data.size();
            },{}
        };
    }
    if(trayItemsUi && !prepareTrayServers(scope.root)) return 209;
    if(trayItemsUi) serverSource={};
    VanillaServerControl vanillaServer(vanillaUi ? vanillaTest->path() : realServer ? scope.root : QString{},nullptr,serverSource);
    const bool addonLive=args.isSet("server-addon-catalog-live");
    const bool curseUi=addonCatalogUi && !addonLive && qEnvironmentVariableIsSet("WITHER_SERVER_CURSE_FIXTURE");
    if(curseUi) qunsetenv("WITHER_CURSEFORGE_API_KEY"); // Fixture process only; never inspect a user's API key.
    if(addonCatalogUi && !addonLive) {
        const ServerAddonCatalogFixture::Sources sources;
        if(!ServerAddonCatalogFixture::rules(vanillaTest->path())) return 184;
        vanillaServer.setAddonCatalogTestSources([sources](const QUrl &u,ContentTransfer &){return sources.doc(u);},sources.downloader());
    }
    if(realServer && realClient) vanillaClient.setLocalServer(&vanillaServer);
    auto *console=realServer ? vanillaServer.console() : &serverConsole;
    ServerPlayers serverPlayers(*console,nullptr,!realServer);
    if(realServer) QObject::connect(&vanillaServer,&VanillaServerControl::playerAccessChanged,&serverPlayers,
        [&]{serverPlayers.setDirectory(vanillaServer.playerAccess());});
    SettingsBridge settingsBridge(maintenanceSession || profileLab || (interactive && !mrpackLive && !vanillaUi && !clientUi && !authUi),args.isSet("capture") && args.value("page").startsWith("launcher-settings"),scope);
#ifdef WITHER_OWNED_REAL_PACK_QA
    if(ownedPackQa->accessibilityTest) {
        auto props=settingsBridge.load();
        props.insert("skipMinecraftAccessibilityIntro",true);
        if(!settingsBridge.save(props) || settingsBridge.load().value("skipMinecraftAccessibilityIntro")!=QVariant(true)) return 90;
    }
#endif
    if(realClient && interactive) vanillaClient.setSkipMinecraftAccessibilityIntro([&settingsBridge]{
        const auto choice=settingsBridge.load().value("skipMinecraftAccessibilityIntro");
        return choice.metaType().id()==QMetaType::Bool && choice.toBool();
    });
    const bool realCatalogue=interactive && !mrpackLive && !vanillaUi && !clientUi && !authUi && !localSmoke;
    CreationVersions serverVersions(true,realCatalogue), gameVersions(false,realCatalogue);
    FooterApi footerApi(realCatalogue);
    SeasonalTheme seasonalTheme(realCatalogue);
    LocalProfileStore localProfile(authUi ? authFixtureScope->filePath("local-profile.json") :
        (offlineUi || profileLab || (interactive && !mrpackLive && !vanillaUi && !clientUi)) ? scope.path("local-profile.json") : QString{},skin);
    vanillaClient.setOfflineProfile([&localProfile]{
        const auto p=localProfile.load();
        return p.value("active").toBool()?p.value("nickname").toString():QString{};
    });
    if((interactive || profileLab) && !scope.settingsAllowed()) return 31;
    auto prefs=scope.settings();
    const auto guideKey = QStringLiteral("ui/guideSeen");
#ifdef WITHER_OWNED_REAL_PACK_QA
    if(!localProfile.save("WitherQA",true,{})) return 90;
    prefs.setValue(guideKey,true);
#endif
    int authAttempts=0;
    std::atomic_int authCalls{0};
    MinecraftAuthController::Browser testBrowser;
    MinecraftAuth::Request testRequests;
    if(authUi) {
        testBrowser=[&](const QUrl &u){
            const auto retry=++authAttempts>1;
            QTimer::singleShot(0,&app,[&,u,retry]{MinecraftAuthFixture::callback(&app,u,false,retry);});
            return true;
        };
        testRequests=[&](auto route,const auto &body,const auto &bearer,auto &task){
            auto result=MinecraftAuthFixture::next(route,body,bearer,task,authCalls);
            if(signedVisualUi && route==WitherHttp::MinecraftRoute::Profile && result.status==200)
                result.body=signedVisual["own"].toObject();
            return result;
        };
    }
    const bool realAuth=authUi || (interactive && !mrpackLive && !vanillaUi && !clientUi);
    const auto authStorage=realAuth && !authUi ? scope.root : QString{};
    MinecraftAuthController::AccountSkinSource accountSkin;
    // A real Microsoft profile uses only its authenticated ACTIVE texture.
    // The alternate account skin source is an isolated UI fixture, never a live fallback.
    if(ownProgressUi && testRequests) accountSkin=PlayerHeadFixture::account;
    MinecraftAuthController minecraftAuth(nullptr,testBrowser,testRequests,authStorage,
        testRequests ? MinecraftAuthController::SkinSource{} : MinecraftAuthController::SkinSource(SkinPreview::downloadOfficial),
        std::move(accountSkin));
    if(realAuth) vanillaClient.setAuth(&minecraftAuth);
    std::unique_ptr<WitherTime> witherTime;
    WitherTimeFixture timeFixture;
    timeFixture.signedVisualFixture=signedVisual;
    if(relayUi) {
        QFile input(args.value("wither-relay-ui-fixture"));
        if(!input.open(QIODevice::ReadOnly) || input.size()>16384) return 643;
        auto raw=input.readAll();
        if(raw.startsWith("\xef\xbb\xbf")) raw.remove(0,3);
        timeFixture.relayFixture=QJsonDocument::fromJson(raw).object();
        if(timeFixture.relayFixture.isEmpty()) return 644;
        timeFixture.relayOutgoing=timeFixture.relayFixture["outgoing"].toBool();
    }
    timeFixture.pinnedInviteFixture=pinnedInviteUi;
    timeFixture.nickPublicFixture=publicNicknameUi || discordLinkUi;
    timeFixture.nickPublicExtras=publicPortraitUi;
    timeFixture.nickMiniFixture=miniUi;
    timeFixture.hoursFixture=hoursUi;
    timeFixture.bedrockHoursFixture=bedrockHoursUi;
    timeFixture.toastFixture=toastUi;
    timeFixture.ownOverviewFixture=ownProgressUi;
    if(authUi && !timeFixture.listen(QHostAddress::LocalHost)) return 294;
    if(realAuth && !localSmoke) witherTime=std::make_unique<WitherTime>(minecraftAuth,authUi ? WitherHttp::Api(timeFixture.origin()) : WitherHttp::Api{});
    if(witherTime && (!authUi || ownProgressUi)) {
        witherTime->enableVerifiedProgress();
        witherTime->enableOwnOverview();
    }
    if(witherTime && (!authUi || unreadUi || toastUi)) witherTime->enableUnreadPolling();
    if(witherTime && toastUi) witherTime->setMessageNoticeFixtureForeground(true);
    if(witherTime && (!authUi || gameInvitesUi || gameInviteSendUi || pinnedInviteUi)) witherTime->enableGameInvitations(library,!authUi || pinnedInviteUi);
    if(witherTime && !authUi) {witherTime->enableFriendsPulse();witherTime->enablePublicProfileExtras();}
    if(witherTime && (!authUi || friendsUi)) witherTime->enableRosterProgress();
    if(witherTime && (publicPortraitUi || miniUi)) {
        if(!PlayerHeadFixture::rules()) return 489;
        witherTime->enablePublicProfileExtras(PlayerHeadFixture::wire);
    }
    const bool backgroundRequestsUi=requestsUi && qEnvironmentVariableIntValue("WITHER_TEST_BACKGROUND_REQUESTS")==1;
    if(witherTime && (!authUi || requestsUi)) witherTime->enableRequestPolling(!authUi || backgroundRequestsUi);
    if(witherTime) QObject::connect(witherTime.get(),&WitherTime::changed,&library,[&]{
        library.setServerPackTimes(witherTime->packTimes());
    });
    const auto gameApi=hoursUi ? WitherHttp::Api(timeFixture.origin()) : WitherHttp::Api{};
    WitherGameSession playedGame(gameApi,hoursUi ? 200 : 30000,hoursUi ? 30 : 650);
    std::unique_ptr<PlaytimeBinding> gameTracking;
    if(witherTime && (!authUi || hoursUi)) {
        gameTracking=std::make_unique<PlaytimeBinding>(vanillaClient,minecraftAuth,playedGame,PlaytimeBinding::Access{
            [&]{return witherTime->trackingAllowed();},
            [&](const QString &owner){return witherTime->mayReportGameTitle(owner);},
            [&](const QString &owner){return witherTime->gameToken(owner);},
            [&](const QString &owner){witherTime->refreshAfterGame(owner);}
        });
        QObject::connect(witherTime.get(),&WitherTime::trackingChanged,gameTracking.get(),&PlaytimeBinding::accessChanged);
    }
    std::unique_ptr<GameTimeOverlay> playtimeOverlay;
    if(GameTimeOverlay::supported() && witherTime && ((realClient && realAuth && !clientUi && !localSmoke) || hoursUi)) {
        playtimeOverlay=std::make_unique<GameTimeOverlay>([&]() -> std::optional<GameTimeOverlay::Sample> {
            const auto target=vanillaClient.playtimeTarget();
            if(!target) return {};
            const auto seconds=witherTime->confirmedPackSeconds(target->owner,target->key);
            if(!seconds) return {};
            return GameTimeOverlay::Sample{target->pid,*seconds};
        });
        QObject::connect(&vanillaClient,&VanillaClientControl::changed,playtimeOverlay.get(),&GameTimeOverlay::refresh);
        QObject::connect(&minecraftAuth,&MinecraftAuthController::changed,playtimeOverlay.get(),&GameTimeOverlay::refresh);
        QObject::connect(witherTime.get(),&WitherTime::changed,playtimeOverlay.get(),&GameTimeOverlay::refresh);
    }
    if(realClient && realAuth && !clientUi && !localSmoke) vanillaClient.enableDurableWindows();
    const bool nativeChrome=
#ifdef WITHER_OWNED_REAL_PACK_QA
        !ownedPackQa && // The isolated driver exits before native chrome initialization.
#endif
        WinLauncherChrome::available() && (interactive || args.isSet("interface-motion-ui-test"));
    std::unique_ptr<ScreenshotGallery> screenshotGallery;
    if(timeFixture.relayOutgoing) {
        const auto game=QDir(library.ensurePackFolder(firstPack)).filePath("game");
        if(!QDir().mkpath(game+"/screenshots") || !QDir().mkpath(game+"/config")) return 665;
        QImage photo(72,40,QImage::Format_RGB32); photo.fill(Qt::green);
        const auto ext=timeFixture.relayFixture["format"]=="jpeg"?QStringLiteral(".jpg"):QStringLiteral(".png");
        const auto shot=game+"/screenshots/transfer"+ext;
        if(!photo.save(shot)) return 666;
        QFile original(shot);
        if(!original.open(QIODevice::ReadOnly)) return 668;
        timeFixture.outgoingImageSha=QCryptographicHash::hash(original.readAll(),QCryptographicHash::Sha256);
        QFile config(game+"/config/sample.txt");
        if(!config.open(QIODevice::WriteOnly|QIODevice::NewOnly) || config.write("fixture")!=7) return 667;
        screenshotGallery=std::make_unique<ScreenshotGallery>(authFixtureScope->filePath("pack-catalog.json"));
    } else if((interactive || profileLab) && !authUi && !vanillaUi && !clientUi && !mrpackLive && !library.fixtureMode())
        screenshotGallery=std::make_unique<ScreenshotGallery>(scope.path("pack-catalog.json"));
    if(witherTime) {witherTime->setShareLibrary(&library);witherTime->setShareGallery(screenshotGallery.get());}
    WindowsEditionStatus editionsStatus(editionsUi ? WindowsEditionStatus::Probe(windowsEditionsFixture) : realCatalogue ? WindowsEditionStatus::Probe([root=scope.path("game/horizon")](int edition){return WindowsEditions::probe(edition,root);}) : WindowsEditionStatus::Probe{},
        editionsUi ? WindowsEditionStatus::Launch(windowsEditionLaunchFixture) : realCatalogue ? WindowsEditionStatus::Launch(WindowsEditions::launchBedrock) : WindowsEditionStatus::Launch{});
    if(realCatalogue && !editionsUi) editionsStatus.configureHorizon(scope.path("game/horizon"));
    // Match Java's single authenticated Wither session. Merely discovering a
    // running Store process is not proof of a launch owned by this app.
#ifdef Q_OS_WIN
    const bool nativeBedrockCredit=realCatalogue && realAuth && !authUi;
#else
    const bool nativeBedrockCredit=false;
#endif
    const auto bedrockLocalSnapshot=(bedrockHoursUi || nativeBedrockCredit) ? localProfile.load() : QVariantMap{};
    bool offlineBedrock=bedrockLocalSnapshot.value("active").toBool() || bedrockLocalSnapshot.contains("error");
    std::unique_ptr<BedrockPlaytimeBinding> bedrockTracking;
    if(witherTime && (bedrockHoursUi || nativeBedrockCredit)) {
        bedrockTracking=std::make_unique<BedrockPlaytimeBinding>(editionsStatus,playedGame,BedrockPlaytimeBinding::Access{
            [&]{return offlineBedrock ? std::optional<MinecraftAuth::Identity>{} : minecraftAuth.launchIdentity();},
            [&]{return !offlineBedrock && witherTime->trackingAllowed();},
            [&]{const auto who=minecraftAuth.launchIdentity();return !offlineBedrock && who && witherTime->mayReportGameTitle(who->id);}
        });
        QObject::connect(&minecraftAuth,&MinecraftAuthController::changed,bedrockTracking.get(),&BedrockPlaytimeBinding::accessChanged);
        QObject::connect(witherTime.get(),&WitherTime::trackingChanged,bedrockTracking.get(),&BedrockPlaytimeBinding::accessChanged);
        QObject::connect(&localProfile,&LocalProfileStore::localModeSaved,bedrockTracking.get(),[&](bool isOffline){
            offlineBedrock=isOffline;
            bedrockTracking->accessChanged();
        });
    }
    QQmlApplicationEngine engine;
    if(screenshotGallery) engine.addImageProvider(QStringLiteral("wither-screenshots"),screenshotGallery->imageProvider());
    engine.addImageProvider(QStringLiteral("witherbanner"),new WitherBanner);
    engine.addImageProvider(QStringLiteral("modrinthart"),new ModrinthArt);
    const auto previewNumber=QStringLiteral(WITHER_PREVIEW_NUMBER);
    const auto visualVersion=previewNumber.isEmpty()?QCoreApplication::applicationVersion():
        QStringLiteral("Preview %1").arg(previewNumber);
    std::optional<WitherDiscord::Game> javaDiscord,bedrockDiscord;
    QString javaDiscordOwner,bedrockDiscordOwner;
    WindowsEditions::Lifetime bedrockDiscordAlive;
    std::unique_ptr<WitherDiscordFixture> discordFixture;
    std::unique_ptr<DiscordPresence> discord;
    QTimer discordLifetime;
    if(discordUi) {
        discordFixture=std::make_unique<WitherDiscordFixture>();
        if(!discordFixture->start()) return 758;
        discord=std::make_unique<DiscordPresence>(QStringList{discordFixture->name()},[&]{return discordFixture->snapshot;});
    } else if(realAuth && interactive && !localSmoke && !profileLab && launcherLock && launcherLock->isLocked()) {
        const auto endpoints=WitherDiscord::nativeEndpoints();
        if(!endpoints.isEmpty()) {
            discord=std::make_unique<DiscordPresence>(endpoints,[&]{
                WitherDiscord::Snapshot out;
                const auto auth=minecraftAuth.launchIdentity();
                const auto owner=auth?auth->id:QString{};
                if(auth) out.verifiedNickname=auth->name;
                if(javaDiscord && vanillaClient.liveGame() && !owner.isEmpty() && owner==javaDiscordOwner) out.game=javaDiscord;
                if(bedrockDiscord && bedrockDiscordOwner==owner && bedrockDiscordAlive && bedrockDiscordAlive() &&
                   (!out.game || out.game->started<=bedrockDiscord->started)) out.game=bedrockDiscord;
                return out;
            });
            QObject::connect(&vanillaClient,&VanillaClientControl::gameStarted,discord.get(),[&](const QString &owner,const QString &,const QString &title){
                javaDiscordOwner=owner;
                const auto id=vanillaClient.runningId();
                const auto pack=library.previewPack(id);
                const auto published=pack.value("archiveFormat").toString()=="Modrinth" && !pack.value("pendingFiles").toInt() ?
                    library.gameInvitationPack(id):QJsonObject{};
                javaDiscord=WitherDiscord::Game{title,QDateTime::currentSecsSinceEpoch(),published};
                discord->refresh();
            });
            QObject::connect(&vanillaClient,&VanillaClientControl::gameEnded,discord.get(),[&]{
                javaDiscord.reset();javaDiscordOwner.clear();discord->refresh();
            });
            QObject::connect(&minecraftAuth,&MinecraftAuthController::changed,discord.get(),&DiscordPresence::refresh);
            QObject::connect(&editionsStatus,&WindowsEditionStatus::bedrockLaunchRequested,discord.get(),[&]{
                const auto auth=minecraftAuth.launchIdentity();
                bedrockDiscordOwner=auth?auth->id:QString{};
            });
            QObject::connect(&editionsStatus,&WindowsEditionStatus::bedrockLaunchObserved,discord.get(),[&](const WindowsEditions::Result &run){
                if(!run.fromThisLaunch || !run.lifetime) return;
                const auto auth=minecraftAuth.launchIdentity();
                if((auth?auth->id:QString{})!=bedrockDiscordOwner) return;
                bedrockDiscordAlive=run.lifetime;
                bedrockDiscord=WitherDiscord::Game{QStringLiteral("Minecraft Bedrock"),QDateTime::currentSecsSinceEpoch(),{}};
                discord->refresh();
            });
            QObject::connect(&discordLifetime,&QTimer::timeout,discord.get(),[&]{
                if(bedrockDiscord && (!bedrockDiscordAlive || !bedrockDiscordAlive())) {
                    bedrockDiscord.reset();bedrockDiscordOwner.clear();bedrockDiscordAlive={};
                }
                discord->refresh();
            });
            discordLifetime.start(2000);
        }
    }
    engine.setInitialProperties({{QStringLiteral("discordBridge"),discord?QVariant::fromValue(static_cast<QObject *>(discord.get())):QVariant{}},
        {QStringLiteral("windowsEditionStatus"),QVariant::fromValue(&editionsStatus)},{QStringLiteral("visualVersion"),visualVersion},{QStringLiteral("useNativeChrome"),nativeChrome},{QStringLiteral("localProfileStore"),QVariant::fromValue(&localProfile)},{QStringLiteral("profileFixtureMode"),!discordLinkUi && !interactive && !profileLab && !offlineUi && !bedrockHoursUi && !trayItemsUi},{QStringLiteral("settingsBridge"),QVariant::fromValue(&settingsBridge)},{QStringLiteral("footerApiProvider"),QVariant::fromValue(&footerApi)},{QStringLiteral("seasonalThemeProvider"),QVariant::fromValue(&seasonalTheme)},{QStringLiteral("serverCreationVersions"),(realCatalogue || selectorFixture) ? QVariant::fromValue(&serverVersions) : QVariant{}},{QStringLiteral("gameCreationVersions"),(realCatalogue || selectorFixture) ? QVariant::fromValue(&gameVersions) : QVariant{}},{QStringLiteral("settingsInitial"),settingsBridge.load()},{QStringLiteral("journalReport"),QVariant::fromValue(&journalReport)},{QStringLiteral("skinRenderer"),QVariant::fromValue(&skin)},{QStringLiteral("libraryModel"), QVariant::fromValue(&library)}, {QStringLiteral("serverConsoleModel"), QVariant::fromValue(console)}, {QStringLiteral("serverPlayersModel"), QVariant::fromValue(&serverPlayers)}, {QStringLiteral("vanillaServerControl"), realServer ? QVariant::fromValue(&vanillaServer) : QVariant{}},
        {QStringLiteral("vanillaClientControl"),(realClient || importedRuntimeUi || trayItemsUi) ? QVariant::fromValue(&vanillaClient) : QVariant{}},
        {QStringLiteral("minecraftAuth"),realAuth ? QVariant::fromValue(&minecraftAuth) : QVariant{}},
        {QStringLiteral("witherTime"),witherTime ? QVariant::fromValue(witherTime.get()) : QVariant{}},
        {QStringLiteral("playtimeOverlay"),playtimeOverlay ? QVariant::fromValue(playtimeOverlay.get()) : QVariant{}},
        {QStringLiteral("screenshotGallery"),screenshotGallery ? QVariant::fromValue(screenshotGallery.get()) : QVariant{}},
        {QStringLiteral("mrpackDownloadAvailable"), (interactive && !clientUi) || mrpackLive || discordLinkUi},
        {QStringLiteral("showFirstGuide"), (wpfHome.isEmpty() && interactive && !mrpackLive && !vanillaUi && !clientUi && !authUi && !localSmoke && !incomingDiscord) || args.isSet("guide-test")},
        {QStringLiteral("previewAutoTick"), interactive},
        {QStringLiteral("guideSeen"), (interactive || profileLab) && !mrpackLive && !vanillaUi && !clientUi && !authUi && prefs.value(guideKey, false).toBool()}});
#ifdef Q_OS_WIN
    WitherRecovery::Ownership nativeUpdateOwner;
    if(settingsBridge.launcherUpdates()->configured()) {
        // The ordinary Qt application may see signed updates only after the stable installed
        // entry, exact local data root, worker and sealed release policy all match.
        if(portable && interactive && !localSmoke && !profileLab)
            nativeUpdateOwner=WitherRecovery::openCurrentRuntime();
        if(!WitherRecovery::acceptsActivation(nativeUpdateOwner,scope.root,settingsBridge.launcherUpdates()->trustedPolicy())) {
            nativeUpdateOwner={};
            settingsBridge.launcherUpdates()->disableUnownedFeed();
        }
    }
#endif
#ifdef Q_OS_LINUX
    const auto linuxUpdateRuntime=interactive && !localSmoke && !profileLab && launcherLock && launcherLock->isLocked()
        ? LinuxLauncherUpdate::ownedRuntime(QCoreApplication::applicationFilePath(),QStringLiteral(WITHER_CC_VERSION),scope.root)
        : QString{};
    settingsBridge.launcherUpdates()->setLocalActivationAllowed(!linuxUpdateRuntime.isEmpty());
#if WITHER_LINUX_GITHUB_UPDATER
    if(!linuxUpdateRuntime.isEmpty())
        settingsBridge.launcherUpdates()->useGitHubZipUpdates(QStringLiteral(WITHER_CC_VERSION),
            QStringLiteral("linux-x64"),QStringLiteral("Wither-linux-x64-update.zip"));
#endif
#endif
    engine.loadFromModule("Wither", "Main");
    if(interactive && !localSmoke && !profileLab && settingsBridge.launcherUpdates()->configured()) {
        auto *updates=settingsBridge.launcherUpdates();
        QTimer::singleShot(400,updates,&LauncherUpdateCheck::check);
    }

    if (engine.rootObjects().isEmpty()) return 3;
#ifdef WITHER_ZIP_ORIGIN_UI_QA
    if(zipOriginUi) return testZipOriginWarning(qobject_cast<QQuickWindow *>(engine.rootObjects().first()),library,vanillaClient,scope.root);
#endif
    if(folderImportUi) {
        auto *window=qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if(!window) return 806;
        if(qEnvironmentVariableIntValue("WITHER_ARCHIVE_BATCH_TEST")==1) {
            using namespace InterfaceMotionUi;
            window->resize(840,600);
            window->setProperty("currentPage",QStringLiteral("library"));
            window->setProperty("guideMotion",false);
            auto *form=window->findChild<QObject *>("packEntry");
            auto *reportModel=window->findChild<QAbstractItemModel *>("archiveBatchReportModel");
            auto *report=window->findChild<QObject *>("archiveBatchReport");
            if(!form || !reportModel || !report) return 816;
            const auto need=[&](const char *name){
                if(!settle([&]{return visual(window->contentItem(),QString::fromLatin1(name))!=nullptr;}))
                    return static_cast<QQuickItem *>(nullptr);
                return visual(window->contentItem(),QString::fromLatin1(name));
            };
            const auto click=[&](const char *name) {
                auto *item=need(name);
                if(!item || !item->isEnabled()) return false;
                const auto point=item->mapToScene(item->boundingRect().center());
                if(!QRectF(QPointF(),QSizeF(window->size())).contains(point)) return false;
                for(auto *p=item->parentItem();p;p=p->parentItem())
                    if(p->clip() && !p->contains(p->mapFromScene(point))) return false;
                const auto global=QPointF(window->mapToGlobal(point.toPoint()));
                static int stamp=1000; stamp+=400;
                qt_handleMouseEvent(window,point,global,Qt::NoButton,Qt::NoButton,QEvent::MouseMove,Qt::NoModifier,++stamp);
                qt_handleMouseEvent(window,point,global,Qt::LeftButton,Qt::LeftButton,QEvent::MouseButtonPress,Qt::NoModifier,++stamp);
                qt_handleMouseEvent(window,point,global,Qt::NoButton,Qt::LeftButton,QEvent::MouseButtonRelease,Qt::NoModifier,++stamp);
                return true;
            };
            const auto path=[&](int n){return copiesScope->filePath(QStringLiteral("Fixture %1.zip").arg(n));};
            const auto create=[&](int n, bool broken=false) {
                using namespace PackShareZip;
                QByteArray data, directory;
                const auto add=[&](const QByteArray &name,const QByteArray &payload){
                    const Item item{name,quint32(data.size()),quint32(payload.size()),quint32(crc32(0,
                        reinterpret_cast<const Bytef *>(payload.constData()),uInt(payload.size())))};
                    data+=local(item)+payload;directory+=central(item);
                };
                add("mmc-pack.json",R"({"formatVersion":1,"components":[{"uid":"net.minecraft","version":"1.20.1"},{"uid":"net.fabricmc.fabric-loader","version":"0.16.0"}]})");
                add("instance.cfg","name=Batch "+QByteArray::number(n)+"\n");
                add(".minecraft/config/stage.txt","scope "+QByteArray::number(n));
                const auto offset=data.size();data+=directory;
                put32(data,0x06054b50);put16(data,0);put16(data,0);put16(data,3);put16(data,3);
                put32(data,quint32(directory.size()));put32(data,quint32(offset));put16(data,0);
                if(broken) data="not an archive";
                QFile f(path(n));
                return f.open(QIODevice::NewOnly|QIODevice::WriteOnly) && f.write(data)==data.size();
            };
            for(int n=1;n<=7;++n) if(!create(n,n==2)) return 817;
            const auto sendDrop=[&](std::initializer_list<int> files){
                auto *area=need("libraryArchiveDropArea");
                if(!area || !area->isEnabled()) return false;
                QList<QUrl> urls;
                for(int n:files) urls.append(QUrl::fromLocalFile(path(n)));
                QMimeData mime;mime.setUrls(urls);
                const auto point=area->mapToScene(area->boundingRect().center()).toPoint();
                QDragEnterEvent enter(point,Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);
                QCoreApplication::sendEvent(window,&enter);
                if(!enter.isAccepted()) return false;
                QDropEvent drop(point,Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);
                QCoreApplication::sendEvent(window,&drop);
                return drop.isAccepted();
            };
            const auto count=[&](const char *key){return window->property(key).toInt();};
            const auto status=[&](const char *why){
                std::fprintf(stderr,"Batch %s: stage=%s visible=%d ready=%d position=%d path=%s notice=%s archived=%d/%d/%d/%d pending=%d\n",
                    why,qUtf8Printable(form->property("stage").toString()),form->property("visible").toBool(),
                    form->property("archiveSubmitReady").toBool(),form->property("droppedBatchPosition").toInt(),
                    qUtf8Printable(form->property("manifestFile").toUrl().toString()),qUtf8Printable(form->property("notice").toString()),
                    count("droppedArchiveImported"),count("droppedArchiveSkipped"),count("droppedArchiveFailed"),count("droppedArchiveTotal"),
                    count("awaitingDroppedArchive"));
            };
            const auto ready=[&](int n,int pos){
                if(settle([&]{return form->property("visible").toBool() &&
                    form->property("stage")=="file" && form->property("archiveSubmitReady").toBool() &&
                    form->property("droppedBatchPosition").toInt()==pos &&
                    form->property("manifestFile").toUrl()==QUrl::fromLocalFile(path(n));},2200)) return true;
                status("review not ready"); return false;
            };
            const auto review=[&](int ram){
                if(!click("packEntrySubmit") || !settle([&]{return form->property("stage")=="memory";})) {
                    status("memory review not opened"); return false;
                }
                if(QMetaObject::invokeMethod(form,"selectRam",Q_ARG(int,ram)) && click("packEntrySubmit")) return true;
                status("memory not submitted"); return false;
            };
            QStringList published;
            QObject::connect(&library,&Library::sharedImportFinished,&app,[&](const QString &id,const QString &){
                if(!id.isEmpty()) published.append(id);
            });
            wait(160);
            if(!sendDrop({1,2,3,4,5,5}) || !ready(1,1) || count("droppedArchiveTotal")!=5 ||
               library.total()!=0 || !review(1536)) return 818;
            // Invalid ZIP is recorded automatically; the next valid file still needs input.
            if(!ready(3,3) || count("droppedArchiveImported")!=1 || count("droppedArchiveFailed")!=1 ||
               !click("packEntrySkipArchive")) return 819;
            if(!ready(4,4) || count("droppedArchiveSkipped")!=1) return 820;
            // Check import-time failure too: invalidate only the synthetic file after preview.
            QFile modified(path(4));
            if(!modified.open(QIODevice::WriteOnly|QIODevice::Truncate) || modified.write("changed archive")!=15) return 821;
            modified.close();
            if(!review(2048) || !ready(5,5) || count("droppedArchiveFailed")!=2 || library.total()!=1 ||
               !review(3072)) return 822;
            if(!settle([&]{return window->property("droppedArchiveReportReady").toBool() &&
                !window->property("droppedBatchActive").toBool();},2400) ||
               count("droppedArchiveImported")!=2 || count("droppedArchiveSkipped")!=1 ||
               count("droppedArchiveFailed")!=2 || library.total()!=2 || published.size()!=2) return 823;
            for(int i=0;i<2;++i) {
                const auto id=published.at(i);
                const auto record=library.previewPack(id);
                const auto instance=PackFiles::instancePath(scope.root,id);
                QFile payload(QDir(instance).filePath("game/config/stage.txt"));
                if(record.value("memory").toInt()!=(i?3072:1536) || instance.isEmpty() ||
                   !payload.open(QIODevice::ReadOnly) || payload.readAll()!=(i?"scope 5":"scope 1")) return 824;
            }
            if(!click("archiveBatchReportButton") || !settle([&]{return report->property("visible").toBool();}) ||
               reportModel->rowCount()!=3) return 825;
            const auto role=[&](const QByteArray &name){return reportModel->roleNames().key(name,-1);};
            for(int row=0;row<3;++row) {
                const auto index=reportModel->index(row,0);
                if(reportModel->data(index,role("archiveName")).toString()!=QFileInfo(path(row+2)).fileName() ||
                   reportModel->data(index,role("failure")).toBool()!=(row!=1) ||
                   (row!=1 && reportModel->data(index,role("message")).toString().isEmpty())) return 826;
            }
            if(!QMetaObject::invokeMethod(report,"close")) return 827;
            wait(100);
            if(!sendDrop({6,7}) || !ready(6,1) || !click("packEntryCancel") ||
               !settle([&]{return !window->property("droppedBatchActive").toBool();}) ||
               count("droppedArchiveUnprocessed")!=2 || library.total()!=2) return 828;
            // A single broken ZIP keeps its error open instead of closing without explanation.
            if(!sendDrop({2}) || !settle([&]{return form->property("visible").toBool() &&
                 !library.archiveInspectBusy() && !form->property("notice").toString().isEmpty();}) ||
               form->property("archiveSubmitReady").toBool() || !click("packEntryCancel")) return 829;
            std::puts("Batch ZIP: real multi-drop and clicks; 2 imports with chosen RAM, 1 manual skip, 2 named failures, cancel leaves 2 untouched, single invalid ZIP stays visible.");
            return 0;
        }
        const auto pack=copiesScope->filePath("synthetic-folder");
        const auto put=[](const QString &path,const QByteArray &v){
            QFile f(path);
            return QDir().mkpath(QFileInfo(path).absolutePath()) && f.open(QIODevice::NewOnly|QIODevice::WriteOnly) &&
                   f.write(v)==v.size();
        };
        if(!put(pack+"/mmc-pack.json",R"({"formatVersion":1,"components":[{"uid":"net.minecraft","version":"1.20.1"},{"uid":"net.fabricmc.fabric-loader","version":"0.16.0"}]})") ||
           !put(pack+"/.minecraft/config/folder-fixture.txt","original synthetic bytes")) return 807;
        QObject::connect(&library,&Library::sharedImportFinished,&app,[&](const QString &id,const QString &message){
            if(id.isEmpty()){std::fprintf(stderr,"%s\n",qUtf8Printable(message));app.exit(813);return;}
            const auto imported=library.previewPack(id);
            const auto instance=PackFiles::instancePath(scope.root,id);
            QFile original(pack+"/.minecraft/config/folder-fixture.txt");
            QFile copied(QDir(instance).filePath("game/config/folder-fixture.txt"));
            if(library.total()!=1 || imported.value("game")!="1.20.1" || imported.value("loader")!="Fabric" ||
               imported.value("build")!="0.16.0" || imported.value("memory").toInt()!=1536 ||
               imported.value("archiveFormat")!="LocalFolder" || instance.isEmpty() ||
               !original.open(QIODevice::ReadOnly) || !copied.open(QIODevice::ReadOnly) ||
               original.readAll()!="original synthetic bytes" || copied.readAll()!="original synthetic bytes") {
                app.exit(814);return;
            }
            std::puts("Synthetic folder drag resolved Prism settings, reviewed RAM and published isolated LocalFolder.");
            app.exit(0);
        });
        QTimer::singleShot(10000,&app,[&]{app.exit(815);});
        QTimer::singleShot(120,&app,[&,window]{
            window->setProperty("currentPage",QStringLiteral("library"));
            QTimer::singleShot(150,&app,[&,window]{
                auto *form=window->findChild<QObject *>("packEntry");
                auto *area=window->findChild<QQuickItem *>("libraryArchiveDropArea");
                if(!form || !area || !area->isVisible() || !area->isEnabled()){app.exit(808);return;}
                QMimeData mime;mime.setUrls({QUrl::fromLocalFile(pack)});
                const auto point=area->mapToScene(QPointF(area->width()/2,area->height()/2)).toPoint();
                QDragEnterEvent enter(point,Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);
                QCoreApplication::sendEvent(window,&enter);
                if(!enter.isAccepted()){app.exit(809);return;}
                QDropEvent drop(point,Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);
                QCoreApplication::sendEvent(window,&drop);
                if(!drop.isAccepted()){app.exit(810);return;}
                QTimer::singleShot(150,&app,[&,form]{
                    const auto preview=form->property("archivePreview").toMap();
                    if(!form->property("visible").toBool() || !form->property("folderImport").toBool() ||
                       form->property("localArchiveDrop").toBool() || form->property("stage")!="file" ||
                       !form->property("archiveSubmitReady").toBool() || library.total()!=0 ||
                       !QMetaObject::invokeMethod(form,"beginMemoryReview") || form->property("stage")!="memory" ||
                       !QMetaObject::invokeMethod(form,"selectRam",Q_ARG(int,1536))) {app.exit(811);return;}
                    if(library.total()!=0 || !QMetaObject::invokeMethod(form,"submit")) app.exit(812);
                });
            });
        });
        return app.exec();
    }
#ifdef WITHER_OWNED_REAL_PACK_QA
    return OwnedRealPackQa::run(app,qobject_cast<QQuickWindow *>(engine.rootObjects().first()),library,vanillaClient,*ownedPackQa);
#endif
    auto *updateService=settingsBridge.launcherUpdates();
    const QPointer<QObject> updateRoot=engine.rootObjects().first();
    const auto restartGate=[&,updateRoot]{
        using Block=LauncherUpdateCheck::RestartBlock;
        if(!updateRoot || settingsBridge.managedUninstallBusy()) return Block::Other;
        if(vanillaClient.liveGame() || !vanillaClient.runningId().isEmpty() || editionsStatus.bedrockActive() || editionsStatus.isHorizonBusy() ||
           (interactive && !localSmoke && !profileLab && WindowsEditions::retailBedrockRunning()))
            return Block::Game;
        if(vanillaServer.running()) return Block::Server;
        const auto *social=updateRoot->findChild<QObject *>("friendsState");
        const auto *prefs=updateRoot->findChild<QObject *>("launcherSettingsState");
        if(!social || !prefs) return Block::Other;
        if(social->property("hasUnsentDraft").toBool() || prefs->property("dirty").toBool()) return Block::Draft;
        for(const auto *center:updateRoot->findChildren<QObject *>("friendsCenter"))
            if(center->property("hasUnsentInput").toBool()) return Block::Draft;
        if(minecraftAuth.busy() || playedGame.pending() || vanillaClient.busy() || vanillaServer.busy() ||
           library.packRemovalBusy() || library.backupBusy() || library.cloneBusy() || library.packExportBusy() ||
           library.sharedImportBusy() || library.contentImportBusy() || library.pendingFileBusy() ||
           (witherTime && (witherTime->chatSending() || witherTime->outgoingBusy() || witherTime->gameInviteSending())))
            return Block::Other;
        return Block::None;
    };
    updateService->bindRestartGate(restartGate);
#ifdef WITHER_WINDOWS_GITHUB_UPDATER
    struct WindowsGitHubContext {
        WitherInstalledUpdate::Slot slot;
        StableBootstrapUpdatePipe::Peer peer;
        std::shared_ptr<WindowsGitHubActivation::Prepared> pending;
        bool preparing=false;
    };
    auto winGitHub=std::make_shared<WindowsGitHubContext>();
    if(interactive && !localSmoke && !profileLab && portable && args.isSet("wither-owned-github-update") &&
       launcherLock && launcherLock->isLocked()) {
        winGitHub->slot=WindowsGitHubActivation::ownedSlot(scope.root);
        if(winGitHub->slot)
            winGitHub->peer=StableBootstrapUpdatePipe::Peer::accept(QDir(winGitHub->slot.installHome).filePath("Wither.exe"),
                                                                 winGitHub->slot.installId.toLower());
        if(winGitHub->peer && updateService->useGitHubWindowsInstallerUpdates()) {
            const QPointer<QQuickWindow> window=qobject_cast<QQuickWindow *>(updateRoot.data());
            QObject::connect(updateService,&LauncherUpdateCheck::changed,&app,[&,window,winGitHub] {
                using Block=LauncherUpdateCheck::RestartBlock;
                if(!window || winGitHub->preparing || winGitHub->pending ||
                   updateService->state()!=10 || restartGate()!=Block::None) return;
                const auto rev=updateService->offerRevision();
                winGitHub->preparing=true;
                auto offer=updateService->takeWindowsInstallerHandoff(rev);
                if(offer.result!=LauncherUpdateCheck::HandoffResult::Ready || !offer.github) {
                    winGitHub->preparing=false;return;
                }
                using Result=std::shared_ptr<WindowsGitHubActivation::Prepared>;
                auto *prepare=new QFutureWatcher<Result>(&app);
                QObject::connect(prepare,&QFutureWatcher<Result>::finished,&app,[&,window,winGitHub,prepare]{
                    auto staged=prepare->result();
                    prepare->deleteLater();
                    winGitHub->preparing=false;
                    if(!staged || !window || restartGate()!=Block::None) {
                        updateService->resetFailedHandoff();return;
                    }
                    const bool before=app.quitOnLastWindowClosed();
                    app.setQuitOnLastWindowClosed(false);
                    if(!window->close() || window->isVisible()) {
                        app.setQuitOnLastWindowClosed(before);
                        updateService->resetFailedHandoff();return;
                    }
                    if(!staged->promote()) {
                        window->show();app.setQuitOnLastWindowClosed(before);
                        updateService->resetFailedHandoff();return;
                    }
                    winGitHub->pending=std::move(staged);
                    app.exit(0);
                });
                prepare->setFuture(QtConcurrent::run([slot=winGitHub->slot,offer=std::move(offer)]() mutable {
                    return WindowsGitHubActivation::prepare(slot,std::move(offer));
                }));
            });
            QTimer::singleShot(400,updateService,&LauncherUpdateCheck::check);
        }
    }
#endif
#ifdef Q_OS_LINUX
    auto *linuxWindow=qobject_cast<QQuickWindow *>(updateRoot.data());
    if(!linuxUpdateRuntime.isEmpty() && linuxWindow) {
        const auto ticket=args.value("linux-update-boot-ticket");
        if(!ticket.isEmpty()) {
            // A loaded QML root does not mean the new process can render a frame.
            QObject::connect(linuxWindow,&QQuickWindow::frameSwapped,&app,[ticket,linuxUpdateRuntime]{
                if(!LinuxLauncherUpdate::bootReady(ticket,linuxUpdateRuntime,QStringLiteral(WITHER_CC_VERSION)))
                    QCoreApplication::exit(172);
            },Qt::ConnectionType(Qt::QueuedConnection | Qt::SingleShotConnection));
            linuxWindow->requestUpdate();
        }
        auto *poller=new QTimer(&app);
        struct LinuxActivation { quint32 seen=0; bool starting=false; QElapsedTimer age; QString ticket; };
        auto activation=std::make_shared<LinuxActivation>();
        poller->setInterval(200);
        const auto restart=portable ? QStringList{"--portable-data",scope.root} : QStringList{};
        QObject::connect(poller,&QTimer::timeout,&app,[&,poller,activation,restart,window=QPointer<QQuickWindow>(linuxWindow)]{
            using Block=LauncherUpdateCheck::RestartBlock;
            if(!window || activation->starting) return;
            if(!activation->ticket.isEmpty()) {
                if(activation->age.elapsed()>90000) {poller->stop();updateService->resetFailedHandoff();return;}
                if(restartGate()!=Block::None || !LinuxLauncherUpdate::armed(activation->ticket,linuxUpdateRuntime)) return;
                const auto before=app.quitOnLastWindowClosed();
                app.setQuitOnLastWindowClosed(false);
                if(!window->close() || window->isVisible()) {app.setQuitOnLastWindowClosed(before);return;}
                if(!LinuxLauncherUpdate::confirmClosed(activation->ticket,linuxUpdateRuntime)) {
                    window->show();app.setQuitOnLastWindowClosed(before);updateService->resetFailedHandoff();poller->stop();return;
                }
                poller->stop();
                app.exit(0);
                return;
            }
            if(updateService->state()!=10 || activation->seen==updateService->offerRevision() || restartGate()!=Block::None) return;
            const auto rev=updateService->offerRevision();
            auto offer=updateService->takeOnlineHandoff(rev);
            if(offer.result==LauncherUpdateCheck::HandoffResult::Blocked) return;
            activation->seen=rev;
            if(offer.result!=LauncherUpdateCheck::HandoffResult::Ready) return;
            activation->starting=true;
            auto *watcher=new QFutureWatcher<QString>(&app);
            QObject::connect(watcher,&QFutureWatcher<QString>::finished,&app,[watcher,activation,updateService]{
                activation->starting=false;
                activation->ticket=watcher->result();
                watcher->deleteLater();
                if(activation->ticket.isEmpty()) updateService->resetFailedHandoff(); else activation->age.start();
            });
            watcher->setFuture(QtConcurrent::run([appFile=QCoreApplication::applicationFilePath(),linuxUpdateRuntime,restart,offer=std::move(offer)]{
#if WITHER_LINUX_GITHUB_UPDATER
                if(offer.signedManifest.isEmpty())
                    return LinuxLauncherUpdate::handoffGitHub(appFile,linuxUpdateRuntime,restart,offer,offer.release);
#endif
                return LinuxLauncherUpdate::handoff(appFile,linuxUpdateRuntime,restart,offer);
            }));
        });
        poller->start();
    } else if(args.isSet("linux-update-boot-ticket")) return 172;
#endif
#ifdef Q_OS_WIN
    // Entry and receiver are paired only for the registered, locally extracted runtime.
    // Portable launchers and other Wither instances never listen to the installed ID.
    const auto setupShutdownId=qEnvironmentVariable("WITHER_SETUP_MAINTENANCE_ID");
    qunsetenv("WITHER_SETUP_MAINTENANCE_ID");
    QTimer setupShutdownPoll;
    QElapsedTimer setupShutdownClock;
    bool setupClosing=false, setupForce=false, setupStopSent=false;
    if(interactive && portable && !localSmoke && !profileLab && !maintenanceSession &&
       QRegularExpression(QStringLiteral("\\A[0-9a-f]{32}\\z")).match(setupShutdownId).hasMatch()) {
        QSettings registered(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Wither"),
                             QSettings::NativeFormat);
        const auto install=registered.value("InstallLocation").toString();
        const auto local=qEnvironmentVariable("LOCALAPPDATA");
        const auto runtimeRoot=local.isEmpty() ? QString{} :
            QFileInfo(QDir(local).filePath("Wither/QtRuntime")).canonicalFilePath();
        const auto thisRuntime=QFileInfo(QCoreApplication::applicationFilePath()).canonicalFilePath();
        const QFileInfo marker(QDir(install).filePath(".wither-install-v1"));
        QFile receipt(marker.absoluteFilePath());
        if(!install.isEmpty() && !runtimeRoot.isEmpty() &&
           thisRuntime.startsWith(runtimeRoot+"/",Qt::CaseInsensitive) &&
           PackFiles::plainDirectoryTree(install) && !PackFiles::redirected(marker) && marker.size()==50 &&
           registered.value("WitherId").toString()==setupShutdownId &&
           receipt.open(QIODevice::ReadOnly) && receipt.read(51)==QByteArray("Wither.Install.v1:")+setupShutdownId.toLatin1()) {
            receipt.close();
            const auto openSignal=[&](const QString &prefix) {
                const auto name=(prefix+setupShutdownId).toStdWString();
                return std::shared_ptr<void>(OpenEventW(SYNCHRONIZE,FALSE,name.c_str()),[](void *handle){if(handle) CloseHandle(handle);});
            };
            const auto normal=openSignal(QStringLiteral("Local\\Wither.Setup.Close."));
            const auto force=openSignal(QStringLiteral("Local\\Wither.Setup.ForceClose."));
            const auto transactionBusy=[&]{
                return library.runningJobs() || library.queuedJobs() || library.cleaningJobs() ||
                    library.comparisonBusy() || library.archiveInspectBusy() ||
                    (witherTime && (witherTime->relayBusy() || witherTime->lanSendBusy())) ||
                    (QGuiApplication::modalWindow() && QGuiApplication::modalWindow()!=qobject_cast<QWindow *>(updateRoot.data()));
            };
            if(normal || force) {
                setupShutdownPoll.setInterval(120);
                QObject::connect(&setupShutdownPoll,&QTimer::timeout,&app,[&,normal,force,transactionBusy]{
                    const bool graceful=normal && WaitForSingleObject(normal.get(),0)==WAIT_OBJECT_0;
                    const bool confirmed=force && WaitForSingleObject(force.get(),0)==WAIT_OBJECT_0;
                    if(graceful || confirmed) {
                        if(!setupClosing) {setupClosing=true; setupShutdownClock.start();}
                        setupForce|=confirmed;
                    }
                    if(!setupClosing) return;
                    if(setupShutdownClock.elapsed()>40000) {
                        setupClosing=setupForce=setupStopSent=false;
                        return;
                    }
                    if(transactionBusy()) return;
                    using Block=LauncherUpdateCheck::RestartBlock;
                    const auto block=restartGate();
                    if(block==Block::None) {
                        setupShutdownPoll.stop();
                        app.exit(0);
                        return;
                    }
                    if(!setupForce || setupStopSent || vanillaClient.busy() || vanillaServer.busy()) return;
                    // Stop only sessions this launcher knows and owns. Existing world/data
                    // operations and unsettled drafts are not forcibly discarded.
                    const auto *preferences=updateRoot ? updateRoot->findChild<QObject *>("launcherSettingsState") : nullptr;
                    const auto *social=updateRoot ? updateRoot->findChild<QObject *>("friendsState") : nullptr;
                    if(!preferences || !social || preferences->property("dirty").toBool() ||
                       social->property("hasUnsentDraft").toBool() || !updateRoot) return;
                    for(const auto *center:updateRoot->findChildren<QObject *>("friendsCenter"))
                        if(center->property("hasUnsentInput").toBool()) return;
                    if(block!=Block::Game && block!=Block::Server) return;
                    if(vanillaClient.liveGame() || !vanillaClient.runningId().isEmpty())
                        if(!vanillaClient.stopForConfirmedUninstall()) return;
                    if(vanillaServer.running() && !vanillaServer.stop()) return;
                    setupStopSent=true;
                });
                setupShutdownPoll.start();
            }
        }
    }

    QTimer uninstallWait;
    QElapsedTimer uninstallClock;
    uninstallWait.setInterval(120);
    QObject::connect(&uninstallWait,&QTimer::timeout,&app,[&]{
        if(!vanillaClient.liveGame() && vanillaClient.runningId().isEmpty() && !vanillaServer.running() &&
           DurableClient::occupancy(scope.root)==DurableClient::Occupancy::Idle) {
            uninstallWait.stop();
            if(settingsBridge.spawnManagedUninstaller()) {
                settingsBridge.setManagedUninstallStatus(false,{});
                app.exit(0);
            } else settingsBridge.setManagedUninstallStatus(false,QObject::tr("Не удалось открыть деинсталлятор Wither."));
        } else if(uninstallClock.elapsed()>38000) {
            uninstallWait.stop();
            settingsBridge.setManagedUninstallStatus(false,QObject::tr("Не удалось дождаться остановки игры или сервера. Удаление не начато."));
        }
    });
    settingsBridge.bindManagedUninstall([&]{
        const auto *settings=updateRoot ? updateRoot->findChild<QObject *>("launcherSettingsState") : nullptr;
        const auto updateState=updateService->state();
        if(!settings || settings->property("dirty").toBool() ||
           updateState==2 || updateState==6 || updateState==9 || updateState==13 ||
           library.packRemovalBusy() || library.runningJobs() || library.queuedJobs() || library.cleaningJobs() ||
           library.backupBusy() || library.contentImportBusy() || library.cloneBusy() || library.packExportBusy() ||
           library.sharedImportBusy() || library.pendingFileBusy() || library.comparisonBusy() ||
           vanillaClient.busy() || vanillaServer.busy() || minecraftAuth.busy() || editionsStatus.isHorizonBusy() ||
           (witherTime && (witherTime->chatSending() || witherTime->outgoingBusy() || witherTime->relayBusy() ||
                           witherTime->lanSendBusy() || witherTime->gameInviteSending()))) {
            settingsBridge.setManagedUninstallStatus(false,QObject::tr("Сохрани настройки и дождись завершения текущих операций."));
            return;
        }
        if(!vanillaClient.stopForConfirmedUninstall() || (vanillaServer.running() && !vanillaServer.stop())) {
            settingsBridge.setManagedUninstallStatus(false,QObject::tr("Не удалось безопасно определить или остановить игру либо сервер. Удаление не начато."));
            return;
        }
        settingsBridge.setManagedUninstallStatus(true,QObject::tr("Закрываю игру и сервер, запущенные в Wither…"));
        uninstallClock.start();
        uninstallWait.start();
    });
#endif
#ifdef Q_OS_MACOS
    std::unique_ptr<GitHubReleaseCheck> macUpdates;
    if(interactive && !localSmoke && !profileLab && !args.isSet("portable-data") && updateRoot) {
#if defined(Q_PROCESSOR_ARM_64)
        const auto macArchitecture=QStringLiteral("arm64");
#elif defined(Q_PROCESSOR_X86_64)
        const auto macArchitecture=QStringLiteral("x64");
#else
        const QString macArchitecture;
#endif
        macUpdates=std::make_unique<GitHubReleaseCheck>(QStringLiteral(WITHER_CC_VERSION),macArchitecture);
        if(macUpdates->configured() && updateRoot->setProperty("launcherUpdateOfferSource",QVariant::fromValue(static_cast<QObject *>(macUpdates.get())))) {
            QTimer::singleShot(400,macUpdates.get(),&GitHubReleaseCheck::check);
            auto *daily=new QTimer(macUpdates.get());
            daily->setInterval(24*60*60*1000);
            QObject::connect(daily,&QTimer::timeout,macUpdates.get(),&GitHubReleaseCheck::check);
            daily->start();
        }
    }
#endif
    if(!wpfHome.isEmpty()) QTimer::singleShot(350,&library,[&library,wpfHome]{
        library.startWpfUpgradeImport(wpfHome);
    });
#ifdef Q_OS_WIN
    if(setupTicket) {
        return SetupMaintenance::run(app,qobject_cast<QQuickWindow *>(engine.rootObjects().first()),*setupTicket,[&]{
            return updateService->restartBlock()!=LauncherUpdateCheck::RestartBlock::None;
        });
    }
#endif
    std::unique_ptr<LauncherTray> launcherTray;
#ifdef Q_OS_WIN
    std::unique_ptr<OwnedUpdateActivation> nativeUpdateActivation;
#endif
    LauncherWake launcherWake;
    if(discordUi) return discordFixture->verify(engine.rootObjects().first(),*discord);
#ifdef WITHER_OWNED_UPDATE_UI_LAB
    if(ownedUpdateRoot.pin) return runOwnedUpdateUi(app,engine.rootObjects().first(),*updateService,ownedUpdateRoot,ownedUpdateScenario);
#endif
    if(updateArrowUi) return testLauncherUpdateArrow(app,engine.rootObjects().first());
    if(installProgressUi) {
        auto *window=qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if(!window) return 183;
        auto *button=window->findChild<QQuickItem *>("libraryInstallFooter");
        auto *mouse=window->findChild<QQuickItem *>("installationProgressHover");
        auto *popup=window->findChild<QObject *>("installationProgressPane");
        auto *strip=window->findChild<QQuickItem *>("globalLoadingStrip");
        auto *fill=window->findChild<QQuickItem *>("globalLoadingFill");
        if(!library.fixtureMode() || !button || !mouse || !popup || !strip || !fill) return 183;
        const auto pause=[](int ms){ QEventLoop loop; QTimer::singleShot(ms,&loop,&QEventLoop::quit); loop.exec(); };
        // Wait for the state change, not a single animation delay under CPU load.
        const auto settled=[&](auto ready,int timeout=2200){
            QElapsedTimer elapsed;
            elapsed.start();
            do {
                if(ready()) return true;
                pause(20);
            } while(elapsed.elapsed()<timeout);
            return ready();
        };
        auto hover=[window,mouse](bool enters) {
            const auto center=mouse->mapToScene({mouse->width()/2,mouse->height()/2});
            const auto away=center-QPointF(0,mouse->height()+12);
            const auto point=enters?center:away;
            QHoverEvent ev(enters?QEvent::HoverEnter:QEvent::HoverLeave,point,
                           window->mapToGlobal(point.toPoint()),enters?away:center);
            QCoreApplication::sendEvent(mouse,&ev);
        };
        auto aligned=[window,button]{
            auto *surface=window->findChild<QQuickItem *>("installationProgressSurface");
            if(!surface || !surface->isVisible()) return false;
            const auto pane=surface->mapRectToScene(surface->boundingRect());
            const auto badge=button->mapRectToScene(button->boundingRect());
            return badge.top()-pane.bottom()>=6 && badge.top()-pane.bottom()<=30 &&
                   pane.right()>=badge.left() && pane.left()<=badge.right() && pane.left()>=0;
        };
        pause(60);
        if(button->metaObject()->indexOfSignal("clicked()")>=0 || popup->property("visible").toBool() || strip->isVisible()) return 184;
        hover(true);
        if(!settled([&]{return popup->property("visible").toBool() &&
                               popup->property("rowCount").toInt()==0 && aligned();})) {
            std::fputs("Installation progress did not open over its footer anchor.\n",stderr);
            return 185;
        }
        for(int i=1;i<=4;++i)
            if(library.addPreviewPack(QStringLiteral("Progress fixture %1").arg(i), "1.20.1","Vanilla",{},{},true).isEmpty()) return 186;
        if(!settled([&]{return popup->property("rowCount").toInt()==4 &&
                               window->property("activeInstallCount").toInt()==3 &&
                               button->property("text").toString().contains("3");})) {
            std::fputs("Installation progress did not display three active and one queued task.\n",stderr);
            return 187;
        }
        auto *rows=window->findChild<QAbstractItemModel *>("installationProgressRows");
        if(!rows || !strip->isVisible() || qAbs(strip->height()-3)>0.1 ||
           !strip->property("label").toString().contains("Progress fixture 1")) {
            std::fputs("Global loading strip did not show the current install title.\n",stderr);
            return 188;
        }
        int progressRole=-1,activeRole=-1;
        const auto roles=rows->roleNames();
        for(auto it=roles.cbegin();it!=roles.cend();++it) {
            if(it.value()=="fraction") progressRole=it.key();
            if(it.value()=="active") activeRole=it.key();
        }
        if(progressRole<0 || activeRole<0 || rows->data(rows->index(3,0),activeRole).toBool() ||
           rows->data(rows->index(3,0),progressRole).toDouble()>=0) return 189;
        library.advancePreview(); library.advancePreview();
        if(!settled([&]{const auto fraction=rows->data(rows->index(0,0),progressRole).toDouble();
                         return fraction>0 && fraction<1 && strip->property("measured").toBool() &&
                             qAbs(strip->property("fraction").toDouble()-fraction)<0.001 &&
                             qAbs(fill->width()-strip->width()*fraction)<1;})) {
            std::fputs("Installation progress fraction did not update.\n",stderr);
            return 190;
        }
        window->resize(840,600);
        // Let the new geometry propagate before testing the small-window anchor.
        pause(60);
        if(!settled(aligned)) {
            std::fputs("Installation progress lost its anchor after resizing.\n",stderr);
            return 191;
        }
        hover(false);
        if(!settled([&]{return !popup->property("visible").toBool();})) {
            std::fputs("Installation progress did not close on pointer leave.\n",stderr);
            return 192;
        }
        for(int i=0;i<16;++i) library.advancePreview();
        if(!settled([&]{return !strip->isVisible() && window->property("activeInstallCount").toInt()==0;})) {
            std::fputs("Global loading strip remained visible after all fixture installs finished.\n",stderr);
            return 192;
        }
        std::puts("PASS 3px global loading strip follows the real install title and measured fraction, and hides when idle.");
        std::puts("PASS hover-only progress opens directly above the footer at both sizes, shows active/queued progress, and hides on leave.");
        return 0;
    }
    if(wpfImportTest) return testWpfAutomaticUpgrade(app,engine.rootObjects().first(),library,wpfHome,scope.root);
    if(trayTest) return testLauncherTray(app,engine.rootObjects().first(),scope.root,trayFixture);
    const auto setTrayEntries=[&](LauncherTray &tray,QWindow *window) {
        tray.setEntries([&](bool server){return server ? vanillaServer.profiles() :
            library.fixtureMode() || library.readOnly() ? QVariantList{} : library.previewPacksExcept({});},
            [window](bool server,const QString &id){
                bool ok=false;
                return QMetaObject::invokeMethod(window,"trayOpenEntry",Q_RETURN_ARG(bool,ok),
                    Q_ARG(bool,server),Q_ARG(QString,id)) && ok;
            });
    };
    if(trayItemsUi) {
        auto *window=qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if(!window) return 210;
        LauncherTray fixture(window,LauncherTray::Mode::TestAvailable,[]{},[]{return false;});
        setTrayEntries(fixture,window);
        window->setProperty("trayBridge",QVariant::fromValue(&fixture));
        return testLauncherTrayItems(app,window,fixture,vanillaServer,vanillaClient,minecraftAuth,playedGame,*witherTime,firstPack,secondPack,
            scope.root,authFixtureScope->path(),*updateService);
    }
#ifdef Q_OS_WIN
    if(interactive && !localSmoke && launcherLock && launcherLock->isLocked()) {
        auto *window=qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if(window && WinLauncherChrome::available()) {
            launcherTray=std::make_unique<LauncherTray>(window,LauncherTray::Mode::Native,
                [scope]{if(scope.settingsAllowed()){auto prefs=scope.settings();prefs.setValue("ui/trayHintSeen",true);prefs.sync();}},
                [scope]{return scope.settingsAllowed() && scope.settings().value("ui/trayHintSeen",false).toBool();});
            window->setProperty("trayBridge",QVariant::fromValue(launcherTray.get()));
            setTrayEntries(*launcherTray,window);
            launcherTray->setPendingWork([&]{return playedGame.pending() || minecraftAuth.busy();});
        }
        if(window) {
            const auto reopen=[&launcherTray,window=QPointer<QQuickWindow>(window)]{
                if(!window) return;
                if(launcherTray) launcherTray->restore();
                else {
                    if(!window->isVisible() || window->visibility()==QWindow::Minimized) window->showNormal();
                    window->raise();window->requestActivate();
                }
                QMetaObject::invokeMethod(window,"showExistingLauncherNotice");
            };
            launcherWake.listenFor(scope.root,reopen);
            launcherWake.observeShortcut(reopen);
        }
    }
    if(nativeUpdateOwner.pin) {
        if(auto *window=qobject_cast<QQuickWindow *>(engine.rootObjects().first()))
            nativeUpdateActivation=std::make_unique<OwnedUpdateActivation>(app,window,*updateService,
                std::move(nativeUpdateOwner),[&launcherTray,window]{
                    return launcherTray?launcherTray->exitFromTray():window->close();
                });
    }
#endif
    DiscordLinkReceiver discordReceiver;
    const auto deliverDiscord=[&](const WitherDiscordLink::Link &link){
        auto *window=qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if(!window) return false;
        bool accepted=false;
        const bool friendLink=!link.nickname.isEmpty();
        if(!QMetaObject::invokeMethod(window,"receiveDiscordLink",Q_RETURN_ARG(bool,accepted),
            Q_ARG(QString,friendLink?QStringLiteral("friend"):QStringLiteral("pack")),
            Q_ARG(QString,friendLink?link.nickname:link.project),Q_ARG(QString,link.version),Q_ARG(QString,link.sha512)) ||
           !accepted) return false;
        if(!discordLinkUi) {
            if(launcherTray) launcherTray->restore();
            else {if(!window->isVisible() || window->visibility()==QWindow::Minimized) window->showNormal();window->requestActivate();}
        }
        return true;
    };
    if(discordLinkUi) {
        if(!discordReceiver.listenFor(authFixtureScope->path(),deliverDiscord) || !deliverDiscord(*incomingDiscord)) return 791;
        return WitherDiscordLinkFixture::verify(app,engine.rootObjects().first(),minecraftAuth,*witherTime,timeFixture,
                                               authFixtureScope->path(),discordLinkCounters);
    }
    if(interactive && !localSmoke && launcherLock && launcherLock->isLocked())
        discordReceiver.listenFor(scope.root,deliverDiscord);
    if(incomingDiscord) {
        const auto link=*incomingDiscord;
        QTimer::singleShot(0,&app,[deliverDiscord,link]{deliverDiscord(link);});
    }
#if defined(Q_OS_WIN) && defined(WITHER_SETUP_CLOSE_LAB)
    if(!qgetenv("WITHER_SETUP_CLOSE_NONCE").isEmpty()) {
        if(interactive || !portable || args.optionNames().size()!=2 || !args.isSet("smoke") ||
           !args.positionalArguments().isEmpty()) return 150;
        return SetupCloseLab::run(app,qobject_cast<QQuickWindow *>(engine.rootObjects().first()),scope.root);
    }
#endif
#if defined(WITHER_UPDATE_READINESS_LAB) && defined(WITHER_UPDATE_CONSENT_LAB)
    if(!qgetenv("WITHER_CONSENT_LAB_ACTION").isEmpty()) {
        if(interactive || !portable || args.optionNames().size()!=3 || !args.isSet("smoke") ||
           !args.isSet("library") || !args.positionalArguments().isEmpty()) return 109;
        return UpdateConsentProbe::run(app,engine,qobject_cast<QQuickWindow *>(engine.rootObjects().first()),scope.root);
    }
#endif
#ifdef WITHER_UPDATE_READINESS_LAB
    const auto readinessChallenge=qgetenv("WITHER_READINESS_LAB_NONCE");
    if(!readinessChallenge.isEmpty()) {
        const auto flags=args.optionNames();
        if(interactive || !portable || flags.size()!=3 || !args.isSet("smoke") ||
           !args.isSet("library") || !args.positionalArguments().isEmpty()) return 100;
#ifdef WITHER_SIGNED_ACTIVATION_099
        app.setApplicationVersion(QStringLiteral("0.1.99"));
#endif
        auto *window=qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if(profileLab && localProfile.load().contains("error")) return 107;
        if(profileLab && !UpdateProfileProbe::ready(window,library,settingsBridge.load(),screenshotGallery.get())) return 108;
        return UpdateReadinessLab::run(app,window,readinessChallenge);
    }
#endif
    if(nativeChrome) {
        auto *window=qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if(!WinLauncherChrome::install(window)) {
            if(args.isSet("interface-motion-ui-test")) return 57;
            if(window) window->setProperty("useNativeChrome",false);
        }
        if(window) {
            window->setProperty("nativeChromeReady",true);
            WinLauncherChrome::ensureVisible(window);
        }
    }
#ifdef Q_OS_WIN
    if(!migrationFrame.isEmpty()) {
        auto *window=qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if(!window) return 178;
        QObject::connect(window,&QQuickWindow::frameSwapped,window,[migrationFrame] {
            std::fprintf(stdout,"WITHER_QT_FRAME %s %lld\n",migrationFrame.toLatin1().constData(),
                static_cast<long long>(QCoreApplication::applicationPid()));
            std::fflush(stdout);
        },Qt::ConnectionType(Qt::QueuedConnection | Qt::SingleShotConnection));
        window->requestUpdate();
    }
#endif
    if(selectorFixture) {
        auto *window=qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if(!window) return 50;
        QTimer::singleShot(120,&app,[&]{app.exit(CreationSelectorUi::run(window));});
        return app.exec();
    }
    if(realAuth && !authUi && !localProfile.load().value("active").toBool())
        QTimer::singleShot(0,&minecraftAuth,&MinecraftAuthController::restore);
    if(offlineUi) return verifyOfflineUI(app,engine.rootObjects().first(),vanillaClient,library,offlineRequests,scope.root);
    if(bedrockHoursUi) return testBedrockHours(app,engine.rootObjects().first(),minecraftAuth,
        *witherTime,timeFixture,vanillaClient,playedGame,firstPack,authFixtureScope->path(),*updateService);
    if(editionsUi) return testWindowsEditions(app,engine.rootObjects().first());
    if(localSmoke) {
        auto *root=engine.rootObjects().first();
        QTimer::singleShot(0,root,[root]{QMetaObject::invokeMethod(root,"openServer",Q_ARG(int,0));});
    }
    if(pinnedInviteUi) return testWitherPinnedInvite(app,engine.rootObjects().first(),minecraftAuth,*witherTime,timeFixture,library);
    if(gameInviteSendUi) return testWitherGameInviteSend(app,engine.rootObjects().first(),minecraftAuth,*witherTime,timeFixture);
    if(gameInvitesUi) return testWitherGameInvites(app,engine.rootObjects().first(),minecraftAuth,*witherTime,timeFixture);
    if(shopUi) return testWitherShop(app,engine.rootObjects().first(),minecraftAuth,*witherTime,timeFixture);
    if(visibilityUi) return testWitherVisibility(app,engine.rootObjects().first(),minecraftAuth,*witherTime,timeFixture);
    if(hoursUi) return WitherHoursFixture::run(app,engine.rootObjects().first(),minecraftAuth,
        *witherTime,timeFixture,vanillaClient,playedGame,library,firstPack,authFixtureScope->path());
    if(ownProgressUi) return testWitherOwnProgress(app,engine.rootObjects().first(),minecraftAuth,*witherTime,timeFixture);
    if(publicNicknameUi) return testWitherPublicNickname(app,engine.rootObjects().first(),minecraftAuth,*witherTime,timeFixture);
    if(publicFriendUi) return testWitherPublicFriend(app,engine.rootObjects().first(),minecraftAuth,*witherTime,timeFixture);
    if(backgroundRequestsUi) return testBackgroundWitherRequests(app,engine.rootObjects().first(),*witherTime,timeFixture);
    if(requestsUi) return testWitherRequests(app,engine.rootObjects().first(),minecraftAuth,*witherTime,timeFixture);
    if(miniUi) return testWitherMiniCard(app,engine.rootObjects().first(),minecraftAuth,*witherTime,timeFixture);
    if(nickUi) return testWitherNickname(app,engine.rootObjects().first(),minecraftAuth,*witherTime,timeFixture);
    if(toastUi) return testWitherToast(app,engine.rootObjects().first(),minecraftAuth,*witherTime,timeFixture);
    if(unreadUi) {
        timeFixture.receiptFixture=true;
        return testWitherUnread(app,engine.rootObjects().first(),minecraftAuth,*witherTime,timeFixture);
    }
    if(receiptUi) {
        timeFixture.receiptFixture=true;
        return testWitherReceipts(app,engine.rootObjects().first(),minecraftAuth,*witherTime,timeFixture);
    }
    if(sendUi) return testWitherSend(app,engine.rootObjects().first(),minecraftAuth,*witherTime,timeFixture);
    if(timeFixture.relayOutgoing && qEnvironmentVariableIsSet("WITHER_LAN_OFFER_FILE"))
        return testLanOffer(app,engine.rootObjects().first(),minecraftAuth,*witherTime,timeFixture,firstPack);
    if(timeFixture.relayOutgoing) return testRelayOutgoing(app,engine.rootObjects().first(),minecraftAuth,*witherTime,timeFixture,*screenshotGallery,firstPack);
    if(signedVisualUi) return SignedSocialVisual::capture(app,engine.rootObjects().first(),minecraftAuth,
        *witherTime,timeFixture,args.value("wither-social-visual-output"));
    if(relayUi && qEnvironmentVariableIsSet("WITHER_LAN_CODE_FILE"))
        return testLanCode(app,engine.rootObjects().first(),minecraftAuth,*witherTime,timeFixture);
    if(relayUi && qEnvironmentVariableIsSet("WITHER_RELAY_CODE_FIXTURE"))
        return testRelayCode(app,engine.rootObjects().first(),minecraftAuth,*witherTime,timeFixture);
    if(relayUi) return timeFixture.relayFixture["screenshot"].toBool() ?
        testRelayScreenshot(app,engine.rootObjects().first(),minecraftAuth,*witherTime,timeFixture) :
        testRelayChat(app,engine.rootObjects().first(),minecraftAuth,*witherTime,timeFixture);
    if(chatUi) return testWitherChat(app,engine.rootObjects().first(),minecraftAuth,*witherTime,timeFixture);
    if(friendsUi) return testWitherFriends(app,engine.rootObjects().first(),minecraftAuth,*witherTime,timeFixture);
    if(authUi) {
        auto *root=engine.rootObjects().first();
        auto *profile=root->findChild<QObject *>("profileState");
        if(!profile || !root->setProperty("currentPage",QStringLiteral("profile"))) return 288;
        bool verified=false;
        QObject::connect(&minecraftAuth,&MinecraftAuthController::authenticated,&app,[&]{
            QTimer::singleShot(0,&app,[&]{
                if(profile->property("account").toString()!="FixturePlayer" ||
                   !profile->property("online").toBool() || profile->property("onlineData").toBool()) {
                    app.exit(289);return;
                }
                auto *uuid=root->findChild<QQuickItem *>("profileVerifiedUuid");
                if(!root->findChild<QObject *>("progressState") || !uuid ||
                   uuid->property("text").toString()!="UUID 12345678-90ab-4def-8123-456789ab0123" ||
                   !uuid->isVisible()) app.exit(294);
            });
        });
        library.setSort(2);
        QPersistentModelIndex trackedIndex;
        for(int i=0;i<library.rowCount();++i)
            if(library.data(library.index(i,0),Library::PackId)==firstPack) trackedIndex=library.index(i,0);
        int stage=0;
        QObject::connect(witherTime.get(),&WitherTime::changed,&app,[&]{
            const auto time=witherTime->data();
            if(time.isEmpty() || stage>=2) return;
            QTimer::singleShot(0,&app,[&,time]{
                auto *progress=root->findChild<QObject *>("progressState");
                auto *clock=root->findChild<QObject *>("witherProfilePlaytime");
                const int expected=stage==0 ? 45000 : 0;
                if(!timeFixture.valid || !progress || !clock || root->findChild<QObject *>("launcherHeaderPlaytime") ||
                   !progress->property("timeAvailable").toBool() || progress->property("available").toBool() ||
                   clock->property("text").toString()!=(stage==0 ? QStringLiteral("12 ч 30 мин") : QStringLiteral("0 сек")) ||
                   time.value("totalSeconds").toLongLong()!=expected ||
                   timeFixture.reads!=stage+1 || timeFixture.exchanges!=stage+1) { app.exit(295);return; }
                ++stage;
                if(stage==1) {
                    if(!trackedIndex.isValid() || trackedIndex.data(Library::PackId)!=firstPack ||
                       trackedIndex.data(Library::Played).toLongLong()!=3675 ||
                       library.data(library.index(0,0),Library::PackId)!=projectPack ||
                       library.previewPack(secondPack)["played"].toLongLong()!=0 ||
                       library.previewPack(reinstalledPack)["played"].toLongLong()!=7200) {app.exit(298);return;}
                    root->setProperty("currentPage",QStringLiteral("library"));
                    QTimer::singleShot(30,&app,[&,progress]{
                        auto *page=root->findChild<QObject *>("libraryPage");
                        if(!page || !page->setProperty("selectedKey",firstPack)) {app.exit(299);return;}
                        auto *window=qobject_cast<QQuickWindow *>(root);
                        if(!window) {app.exit(299);return;}
                        const auto cardFor=[](auto &self,QQuickItem *item,const QString &id)->QQuickItem * {
                            if(!item || !item->isVisible()) return nullptr;
                            if(item->objectName()=="libraryPackCard" && item->property("atlasCoverKey").toString()==id)
                                return item;
                            for(auto *child:item->childItems()) if(auto *match=self(self,child,id)) return match;
                            return nullptr;
                        };
                        const auto first=cardFor(cardFor,window->contentItem(),firstPack);
                        if(!first || first->property("playedSeconds").toLongLong()!=3675 ||
                           !first->property("atlasActivity").toString().contains(QStringLiteral("1 ч 1 мин"))) {app.exit(300);return;}
                        page->setProperty("selectedKey",secondPack);
                        const auto second=cardFor(cardFor,window->contentItem(),secondPack);
                        if(!second || second->property("playedSeconds").toLongLong()!=0) {app.exit(301);return;}
                        page->setProperty("selectedKey",firstPack);
                        profile->setProperty("offline",true);
                        const auto after=cardFor(cardFor,window->contentItem(),firstPack);
                        if(!witherTime->data().isEmpty() || progress->property("timeAvailable").toBool() ||
                           (after && after->property("playedSeconds").toLongLong()!=0) || !trackedIndex.isValid() ||
                           trackedIndex.data(Library::Played).toLongLong()!=0) {app.exit(296);return;}
                        root->setProperty("currentPage",QStringLiteral("profile"));
                        profile->setProperty("offline",false);
                    });
                    return;
                }
                verified=true;
                auto *button=root->findChild<QObject *>("profileMicrosoft");
                if(!button || button->property("text").toString()!=QStringLiteral("Повторить вход") ||
                   !QMetaObject::invokeMethod(button,"clicked")) app.exit(290);
            });
        });
        QObject::connect(&minecraftAuth,&MinecraftAuthController::changed,&app,[&]{
            if(!verified || authAttempts!=2 || minecraftAuth.busy()) return;
            QTimer::singleShot(0,&app,[&]{
                verified=false;
                if(authCalls!=6 || profile->property("account").toString()!="FixturePlayer") {
                    app.exit(291);return;
                }
                timeFixture.pendingRead=[&]{
                    if(!timeFixture.valid || !QMetaObject::invokeMethod(profile,"signOut") ||
                       !profile->property("account").toString().isEmpty() || !witherTime->data().isEmpty()) {
                        app.exit(291);return;
                    }
                    QTimer::singleShot(500,&app,[&]{
                        app.exit(witherTime->data().isEmpty() && timeFixture.reads==3 && timeFixture.exchanges==3 ? 0 : 297);
                    });
                };
                profile->setProperty("offline",true);
                profile->setProperty("offline",false);
            });
        });
        QTimer::singleShot(100,&app,[&]{
            auto *button=root->findChild<QObject *>("profileMicrosoft");
            if(!button || !QMetaObject::invokeMethod(button,"clicked") || !minecraftAuth.busy()) app.exit(292);
        });
        QTimer::singleShot(8000,&app,[&]{app.exit(293);});
        return app.exec();
    }
    if(packAutomationUi) {
        const auto root=engine.rootObjects().first();
        auto *prefs=root->findChild<QObject *>("launcherSettingsState");
        if(!prefs) return 706;
        QStringList ids;
        QString manual,claimed;
        int completed=0, step=0;
        QObject::connect(&vanillaClient,&VanillaClientControl::finished,&app,[&](bool ok,int count,int){
            if(!ok || count!=3 || !vanillaClient.runningId().isEmpty() || vanillaClient.liveGame()) {app.exit(707);return;}
            ++completed;
        });
        QElapsedTimer settle;
        QTimer poll;
        poll.setInterval(50);
        QObject::connect(&poll,&QTimer::timeout,&app,[&]{
            if(step==0) {
                if(library.dailyPackVersion(scheduledPack).isEmpty()) return;
                if(library.dailyPackVersion(scheduledPack)!="NewVers1" || scheduledMetadata!=2 ||
                   completed!=0 || vanillaClient.preparedFiles(scheduledPack) || scheduledArchives!=0 ||
                   library.installPackRelease(scheduledPack,"NewVers1","Invalid automatic install")) {app.exit(708);return;}
                auto *dialog=root->findChild<QObject *>("packUpdates");
                if(!dialog || !QMetaObject::invokeMethod(dialog,"showFor",Q_ARG(QString,scheduledPack)) ||
                   dialog->property("dailyOffer").toString()!="NewVers1") {app.exit(712);return;}
                QMetaObject::invokeMethod(dialog,"close");
                claimed=library.createPackWithMemory("Claimed by Play","1.20.1","Vanilla",{},4096,false);
                if(claimed.isEmpty() || !library.takeQueuedPreparation(claimed) ||
                   library.takeQueuedPreparation(claimed)) {app.exit(714);return;}
                for(int i=1;i<=2;++i) {
                    const auto id=library.createPackWithMemory("Automatically prepared "+QString::number(i),"1.20.1","Vanilla",{},4096,false);
                    if(id.isEmpty()) {app.exit(709);return;}
                    ids.append(id);
                }
                ++step;
            } else if(step==1 && completed>=2) {
                for(const auto &id:ids) if(!vanillaClient.preparedFiles(id)) {app.exit(707);return;}
                const auto save=[&](const QString &field,const QVariant &value) {
                    return QMetaObject::invokeMethod(prefs,"write",Q_ARG(QString,field),Q_ARG(QVariant,value));
                };
                if(!save("prepare",false) || !save("updates",0) || !QMetaObject::invokeMethod(prefs,"save") ||
                   !library.dailyPackVersion(scheduledPack).isEmpty()) {app.exit(710);return;}
                manual=library.createPackWithMemory("Manual only","1.20.1","Vanilla",{},4096,false);
                if(manual.isEmpty() || !library.setOwnedPath(vanillaTest->filePath("pack-catalog.json")) ||
                   !save("updates",2) || !QMetaObject::invokeMethod(prefs,"save")) {app.exit(710);return;}
                settle.start();
                ++step;
            } else if(step==2 && settle.elapsed()>1500) {
                if(completed!=2 || library.total()!=5 || !vanillaClient.canPrepare(manual) ||
                   !vanillaClient.canPrepare(claimed) ||
                   scheduledMetadata!=2 || scheduledArchives!=0 || library.dailyPackVersion(scheduledPack)!="NewVers1") {
                    app.exit(711);return;
                }
                const auto unsupported=library.createPackWithMemory("Unsupported loader","1.20.1","Forge","1.20.1-47.999.999",4096,false);
                const auto reason=vanillaClient.preparationError(unsupported);
                if(unsupported.isEmpty() || vanillaClient.canPrepare(unsupported) ||
                   !reason.contains("1.20.1") || !reason.contains("Forge") || !reason.contains("47.999.999") ||
                   !vanillaClient.preparationError(manual).isEmpty()) {app.exit(715);return;}
                std::puts("Claimed preparation, queued jobs, opt-out, daily offer and unsupported loader feedback verified without launching a game.");
                app.exit(0);
            }
        });
        poll.start();
        QTimer::singleShot(19000,&app,[&]{
            std::fprintf(stderr,"Pack automation step %d, preparation count %d, metadata %d\n",step,completed,int(scheduledMetadata.load()));
            app.exit(713);
        });
        return app.exec();
    }
    if(clientUi) {
        auto *root=engine.rootObjects().first();
        auto *page=root->findChild<QObject *>("libraryPage");
        auto *primary=root->findChild<QObject *>("clientPrimaryPackAction");
        if(!page || !primary) return 277;
        QString id;
        const bool fromCreate=quiltUi || (forgeClientUi && (forgeBuild=="47.4.0" || forgeBuild=="47.3.0" || forgeBuild=="21.1.168" || forgeBuild=="21.1.133"));
#ifdef WITHER_OWNED_REAL_CLIENT_TEST
        if(realClientProbe && fromCreate) {
            // An owned live probe must keep the persistent, isolated catalogue.
            // The form's hardcoded test rows require fixtureMode; supplying those
            // rows here would conflate UI fixture health with a real game launch.
            id=library.addPreviewPack(createFamily+" live QA",clientVersion,createFamily,createBuild,"",false);
            if(id.isEmpty() || library.previewPack(id).value("build").toString()!=createBuild ||
               library.previewPack(id).value("loader").toString()!=createFamily) return 465;
        } else
#endif
        if(fromCreate) {
            auto *form=root->findChild<QObject *>("packEntry");
            if(!form || !QMetaObject::invokeMethod(form,"showEntry") ||
               !QMetaObject::invokeMethod(form,"chooseCreate")) return 464;
            const auto idx=form->property("games").value<QJSValue>().toVariant().toList().indexOf(clientVersion);
            if(idx<0 || !form->setProperty("gameIndex",int(idx))) return 464;
            const auto loaderIdx=form->property("loaders").value<QJSValue>().toVariant().toList().indexOf(createFamily);
            if(loaderIdx<0 || !form->setProperty("loaderIndex",int(loaderIdx))) return 464;
            const auto buildIdx=form->property("builds").value<QJSValue>().toVariant().toList().indexOf(createBuild);
            if(buildIdx<0 || !form->setProperty("buildIndex",int(buildIdx)) ||
               !form->setProperty("packName",createFamily+" smoke") ||
               !QMetaObject::invokeMethod(form,"submit")) return 464;
            id=page->property("selectedKey").toString();
            if(library.previewPack(id).value("build").toString()!=createBuild || library.previewPack(id).value("loader").toString()!=createFamily) return 465;
        } else {
            id=library.addPreviewPack(forgeClientUi?clientFamily+" smoke":fabricUi?"Fabric smoke":"Vanilla smoke",clientVersion,
                forgeClientUi?clientFamily:fabricUi?QStringLiteral("Fabric"):QStringLiteral("Vanilla"),forgeClientUi?forgeBuild:fabricUi?fabricLoader:QString{},"",false);
        }
        if(id.isEmpty()) return 278;
        const bool cachePair=!forgeClientUi && !fabricUi;
        int cacheRound=0;
        QElapsedTimer prepareTime;
        QObject::connect(&vanillaClient,&VanillaClientControl::finished,&app,[&](bool ok,int count,int java){
            std::fprintf(stderr,"%s\n",qUtf8Printable(vanillaClient.notice()));
            const QDir game(QDir(library.ensurePackFolder(id)).filePath("game"));
            const bool assets=game.exists("assets/objects") && !vanillaClient.canPrepare(id);
            if(!ok || !assets || (clientFixture ? count!=3 : count<=100) || java<8) {app.exit(280);return;}
#ifdef WITHER_OWNED_REAL_CLIENT_TEST
            if(realClientProbe) {
                const auto scope=QFileInfo(vanillaTest->path()).canonicalFilePath();
                const auto gameFolder=QFileInfo(game.absolutePath()).canonicalFilePath();
                const auto nickname=qEnvironmentVariableIntValue("WITHER_OWNED_CYRILLIC_NAME")==1 ?
                    QStringLiteral("\u0401\u0436\u0438\u043a_101") : QStringLiteral("WitherQA");
                if(scope.isEmpty() || !gameFolder.startsWith(scope+"/",Qt::CaseInsensitive) ||
                   !vanillaClient.offlineReady(id)) {app.exit(781);return;}
                vanillaClient.setOfflineProfile([nickname]{return nickname;});
                vanillaClient.selectOfflineMode(true);
                if(!vanillaClient.launchOffline(id,false)) {app.exit(782);return;}
                auto *observe=new QTimer(&app);
                observe->setInterval(500);
                auto clock=std::make_shared<QElapsedTimer>();
                clock->start();
                auto sawGame=std::make_shared<bool>(false);
                auto outcome=std::make_shared<int>(-1);
                const auto log=game.filePath("logs/latest.log");
                const auto journals=QDir(QFileInfo(game.absolutePath()).absolutePath()).filePath("wither-journals");
                const auto reportLog=[log,journals] {
                    const auto dump=[](const QString &filePath) {
                        QFileInfo info(filePath);
                        QFile f(filePath);
                        if(!info.isFile() || PackFiles::redirected(info) ||
                           !PackFiles::plainDirectoryTree(info.absolutePath()) || !f.open(QIODevice::ReadOnly)) return;
                        if(!f.seek(qMax<qint64>(0,f.size()-24000))) return;
                        const auto tail=f.read(24000);
                        std::fprintf(stderr,"QA_LOG %s (%lld bytes)\n",qUtf8Printable(info.fileName()),static_cast<long long>(f.size()));
                        std::fwrite(tail.constData(),1,static_cast<size_t>(tail.size()),stderr);
                        std::fputc('\n',stderr);
                    };
                    dump(log);
                    if(!PackFiles::plainDirectoryTree(journals)) return;
                    const auto files=QDir(journals).entryInfoList(QDir::Files|QDir::NoSymLinks,QDir::Time);
                    if(!files.isEmpty()) dump(files.first().absoluteFilePath());
                };
                QObject::connect(observe,&QTimer::timeout,&app,[&,observe,clock,sawGame,outcome,log,nickname,reportLog] {
                    const bool running=vanillaClient.liveGame();
                    if(*outcome>=0) {
                        if(!running && vanillaClient.runningId().isEmpty()) {
                            observe->stop();
                            app.exit(*outcome);
                        } else if(clock->elapsed()>10000) {observe->stop();app.exit(784);}
                        return;
                    }
                    if(running && !*sawGame) {
                        *sawGame=true;
                        std::fputs("QA_REAL_CLIENT_PROCESS_STARTED\n",stderr);
                    }
                    if(!running && !vanillaClient.busy() && vanillaClient.runningId().isEmpty()) {
                        std::fprintf(stderr,"QA_REAL_CLIENT_STOPPED: %s\n",qUtf8Printable(vanillaClient.notice()));
                        reportLog();observe->stop();app.exit(*sawGame?785:782);return;
                    }
                    QFile output(log);
                    if(running && PackFiles::plainDirectoryTree(QFileInfo(output).absolutePath()) &&
                       !PackFiles::redirected(QFileInfo(output)) && output.open(QIODevice::ReadOnly)) {
                        const auto body=output.read(4*1024*1024);
                        const bool renders=body.contains("Backend library") && (body.contains("atlas") || body.contains("Sound engine started"));
                        const bool nicknameSeen=body.contains("Setting user: "+nickname.toUtf8());
                        if(renders && (nickname=="WitherQA" || nicknameSeen)) {
                            std::fprintf(stderr,"QA_REAL_CLIENT_RENDER_READY nickname_seen=%d\n",int(nicknameSeen));
                            *outcome=0;
                        }
                    }
                    if(*outcome<0 && clock->elapsed()>480000) {
                        std::fputs("QA_REAL_CLIENT_READINESS_TIMEOUT\n",stderr);
                        *outcome=783;
                    }
                    if(*outcome>=0) {
                        reportLog();
                        if(running && !vanillaClient.stopForConfirmedUninstall()) *outcome=784;
                        clock->restart();
                    }
                });
                observe->start();
                return;
            }
#endif
            if(cachePair) {
                const auto hits=vanillaClient.lastCacheHits();
                std::fprintf(stderr,"Preparation %d: %d verified Mojang files; %d cache hits; %lld ms.\n",
                    cacheRound+1,count,hits,static_cast<long long>(prepareTime.elapsed()));
                if(cacheRound==1) {
                    app.exit(hits==count ? 0 : 476);
                    return;
                }
                if(hits>=count) {app.exit(476);return;}
                ++cacheRound;
                QTimer::singleShot(0,&app,[&]{
                    id=library.addPreviewPack("Vanilla cache smoke",clientVersion,"Vanilla",{},QString{},false);
                    if(id.isEmpty() || !QMetaObject::invokeMethod(page,"choosePack",Q_ARG(QString,id))) {app.exit(477);return;}
                    QTimer::singleShot(100,&app,[&]{
                        prepareTime.restart();
                        if(primary->property("text").toString()!=QStringLiteral("Скачать сборку") ||
                           !QMetaObject::invokeMethod(primary,"clicked") || !vanillaClient.busy()) app.exit(477);
                    });
                });
                return;
            }
            if(forgeClientUi) {
                QFile receipt(game.filePath(neoClientUi?"wither-neoforge-client.json":"wither-forge-client.json"));
                if(!receipt.open(QIODevice::ReadOnly)) {app.exit(462);return;}
                const auto manifest=QJsonDocument::fromJson(receipt.read(1024*1024)).object();
                const auto files=manifest["files"].toObject();
                if(manifest["game"]!=clientVersion || manifest["build"]!=forgeBuild || files.size()<20 || java!=(neoClientUi?21:17) ||
                   game.exists("launcher_profiles.json") || game.exists("saves")) {
                    app.exit(463);return;
                }
                if(ForgeClientPrep::launchSupported(clientVersion,forgeBuild,clientFamily)) {
                    ContentTransfer task;
                    QString error;
                    const auto forge=ForgeClientPrep::resolve(game.absolutePath(),clientVersion,forgeBuild,task,error,clientFamily);
                    const auto official=VanillaPrepare::versionMetadata(clientVersion,VanillaPrepare::official(),task,error);
                    if(!forge || official.isEmpty() || !vanillaClient.preparedFiles(id) ||
                       vanillaClient.launch(id) || !vanillaClient.runningId().isEmpty()) {
                        std::fprintf(stderr,"%s\n",qUtf8Printable(error));app.exit(471);return;
                    }
                    const auto plan=VanillaLaunch::prepare(game.absolutePath(),clientVersion,official,{args.value("test-java-home")},
                                                          4096,task,nullptr,{},&*forge);
                    const auto target=plan.game.indexOf("--launchTarget");
                    if(!plan.error.isEmpty() || plan.mainClass!=forge->mainClass || target<0 || plan.game.value(target+1)!="forgeclient" ||
                       !plan.game.contains(forge->id) || plan.classpath.contains(game.filePath("versions/"+clientVersion+"/"+clientVersion+".jar"))!=neoClientUi ||
                       plan.jvm.value(0)!="-Xmx4096M") {
                        std::fprintf(stderr,"%s\n",qUtf8Printable(plan.error));app.exit(472);return;
                    }
                    QProcess probe;
                    auto probeArgs=plan.jvm;
                    probeArgs.append({"--dry-run",plan.mainClass});
                    probe.setProcessEnvironment(plan.environment);
                    probe.setWorkingDirectory(plan.workingDirectory);
                    probe.start(plan.javaExecutable,probeArgs);
                    if(!probe.waitForFinished(20000) || probe.exitStatus()!=QProcess::NormalExit || probe.exitCode()!=0) {
                        std::fprintf(stderr,"%s\n",probe.readAllStandardError().constData());app.exit(473);return;
                    }
                    // Disposable fixture: mutate one byte in the SRG and require refusal before Java.
                    const QString coordinate=neoClientUi?"1.21.1-20240808.144430":"1.20.1-20230612.114412";
                    QFile srg(game.filePath("libraries/net/minecraft/client/"+coordinate+"/client-"+coordinate+"-srg.jar"));
                    if(!srg.open(QIODevice::ReadWrite)) {app.exit(474);return;}
                    const auto data=srg.read(1);
                    if(data.size()!=1 || !srg.seek(0) || srg.write(QByteArray(1,char(data[0]^0xff)))!=1 || !srg.flush()) {app.exit(474);return;}
                    srg.close();
                    if(ForgeClientPrep::resolve(game.absolutePath(),clientVersion,forgeBuild,task,error,clientFamily) || !error.contains("SHA")) {
                        std::fprintf(stderr,"%s\n",qUtf8Printable(error));app.exit(475);return;
                    }
                    std::fprintf(stderr,"%s JVM dry-run passed (%lld classpath entries), SRG tamper refused, Microsoft gate intact.\n",
                        qUtf8Printable(clientFamily),static_cast<long long>(plan.classpath.size()));
                }
                std::fprintf(stderr,"%s %s, %lld verified loader files, %d base and loader checks, Java %d; Minecraft not started.\n",
                    qUtf8Printable(clientFamily),qUtf8Printable(forgeBuild),static_cast<long long>(files.size()),count,java);
            }
            if(fabricUi) {
                if(!vanillaClient.preparedFiles(id)) {app.exit(383);return;}
                ContentTransfer task;
                QString error;
                const auto live=VanillaPrepare::official();
                const auto official=VanillaPrepare::versionMetadata(clientVersion,live,task,error);
                const auto fabric=FabricProfile::resolve(clientVersion,fabricLoader,live.document,task,error,FabricProfile::Side::Client,
                    quiltUi?FabricProfile::Family::Quilt:FabricProfile::Family::Fabric);
                if(!fabric || official.isEmpty()) {std::fprintf(stderr,"%s\n",qUtf8Printable(error));app.exit(384);return;}
                const auto plan=VanillaLaunch::prepare(game.absolutePath(),clientVersion,official,{args.value("test-java-home")},2048,task,&*fabric);
                if(!plan.error.isEmpty() || plan.mainClass!=fabric->mainClass || !plan.game.contains(fabric->id)) {
                    std::fprintf(stderr,"%s\n",qUtf8Printable(plan.error));app.exit(385);return;
                }
                QProcess javaProbe;
                auto probeArgs=plan.jvm;
                probeArgs.append({"--dry-run",plan.mainClass});
                javaProbe.setWorkingDirectory(plan.workingDirectory);
                javaProbe.setProcessEnvironment(plan.environment);
                javaProbe.start(plan.javaExecutable,probeArgs);
                if(!javaProbe.waitForFinished(12000) || javaProbe.exitCode()!=0) {
                    std::fprintf(stderr,"%s\n",javaProbe.readAllStandardError().constData());app.exit(386);return;
                }
                if(vanillaClient.launch(id) || !vanillaClient.runningId().isEmpty()) {app.exit(387);return;}
                std::fprintf(stderr,"%s files %d, loader libraries %lld, classpath %lld, Java %d, main %s; dry-run, Microsoft required.\n",
                    qUtf8Printable(fabric->familyName()),count,static_cast<long long>(fabric->libraries.size()),static_cast<long long>(plan.classpath.size()),
                    java,qUtf8Printable(plan.mainClass));
            }
            app.exit(0);
        });
        QTimer::singleShot(100,&app,[&]{
            root->setProperty("currentPage",QStringLiteral("library"));
            if(!QMetaObject::invokeMethod(page,"choosePack",Q_ARG(QString,id))){app.exit(279);return;}
            QTimer::singleShot(100,&app,[&]{
                prepareTime.start();
                if(primary->property("text").toString()!=QStringLiteral("Скачать сборку") ||
                   vanillaClient.busy() || !QMetaObject::invokeMethod(primary,"clicked") ||
                   !vanillaClient.busy() || primary->property("text").toString()!=QStringLiteral("Подготовка…")) app.exit(279);
            });
        });
        QTimer::singleShot(720000,&app,[&]{vanillaClient.cancel();app.exit(281);});
        return app.exec();
    }
    if(metricsUi) {
        auto *root=engine.rootObjects().first();
        if(!QMetaObject::invokeMethod(root,"openServer",Q_ARG(int,0))) return 554;
        QTimer::singleShot(100,&app,[&]{
            auto *view=root->findChild<QObject *>("serverTabLoader");
            auto *chart=root->findChild<QQuickItem *>("serverProcessChart");
            if(!view || !chart) {app.exit(555);return;}
            auto *surface=qobject_cast<QQuickItem *>(view->property("item").value<QObject *>());
            if(!surface) {app.exit(556);return;}
            const auto find=[](auto self,QQuickItem *item,const QString &name)->QQuickItem * {
                if(item->objectName()==name) return item;
                for(auto *child:item->childItems()) if(auto *match=self(self,child,name)) return match;
                return nullptr;
            };
            const auto display=[&](int i) {
                auto *child=find(find,surface,"overviewMetric"+QString::number(i));
                return child?child->property("text").toString():QString{};
            };
            auto *model=vanillaServer.console();
            if(display(0)!="0" || display(1)!=QStringLiteral("—") || chart->isVisible()) {app.exit(557);return;}
            model->setProcessRunning(true);
            if(display(0)!=QStringLiteral("—") || display(3)!=QStringLiteral("—") || chart->isVisible()) {app.exit(558);return;}
            model->setProcessMetrics({{"cpu",1.25},{"ramMiB",734.},
                                      {"cpuHistory",QVariantList{.5,1.25}},{"ramHistory",QVariantList{699.,734.}},{"seconds",72}});
            if(!display(1).contains('%') || display(1)=="7 %" || !display(2).startsWith("734 ") ||
               !chart->isVisible() || display(3)!=QStringLiteral("—")) {app.exit(559);return;}
            auto *preview=chart->parentItem();
            while(preview && preview->metaObject()->indexOfProperty("metric")<0) preview=preview->parentItem();
            if(!preview || !preview->setProperty("metric",2) || chart->isVisible()) {app.exit(560);return;}
            model->setProcessMetrics({});
            model->setProcessRunning(false);
            if(display(0)!="0" || display(2)!=QStringLiteral("—") || vanillaServer.running()) {app.exit(561);return;}
            std::puts("Overview: no invented live count/TPS, declared CPU and RAM rendered, missing chart hidden and stop clears values.");
            app.exit(0);
        });
        QTimer::singleShot(9000,&app,[&]{app.exit(562);});
        return app.exec();
    }
    if(launchSettingsUi) {
        auto *root=engine.rootObjects().first();
        const QString first="local-vanilla-server", second="local-server-5d1ccb88-c884-4ecd-98aa-70a53c4b7863";
        if(!QMetaObject::invokeMethod(root,"openServer",Q_ARG(int,3))) return 544;
        QTimer::singleShot(100,&app,[&]{
            auto *form=root->findChild<QObject *>("serverLaunchForm");
            auto *save=root->findChild<QObject *>("LaunchSave");
            auto *autoSelect=root->findChild<QObject *>("LaunchAuto");
            auto *java=root->findChild<QObject *>("LaunchJava");
            const auto click=[](QObject *o){return o && QMetaObject::invokeMethod(o,"clicked");};
            const auto field=[&](const char *name,const QString &value) {
                auto *w=root->findChild<QObject *>(name);
                return w && w->setProperty("text",value) && QMetaObject::invokeMethod(w,"textEdited");
            };
            const auto verify=[&](int n){std::fprintf(stderr,"%d %s\n",n,qUtf8Printable(vanillaServer.notice()));app.exit(n);};
            const auto firstDir=vanillaTest->filePath(first),secondDir=vanillaTest->filePath(second);
            if(!form || !autoSelect || !save || !java || save->property("enabled").toBool() ||
               !QMetaObject::invokeMethod(java,"activated",Q_ARG(int,1)) ||
               !field("LaunchMinRam","128") || !field("LaunchMaxRam","256") || !field("LaunchThreads","2") ||
               !save->property("enabled").toBool() || !click(save)) {verify(545);return;}
            const auto saved=ServerResources::read(firstDir,17);
            if(!saved.ok || saved.values!=ServerResources::Values{17,128,256,2} ||
               ServerResources::read(secondDir,17).revision!="default" ||
               QFileInfo::exists(QDir(firstDir).filePath("eula.txt")) || vanillaServer.running()) {verify(546);return;}
            const auto flags=ServerResources::jvm(saved.values.min,saved.values.max,saved.values.threads);
            if(flags!=QStringList{"-Xms128M","-Xmx256M","-XX:ActiveProcessorCount=2"}) {verify(547);return;}
            if(args.isSet("test-java-home")) {
                const auto home=args.value("test-java-home");
                if(LocalJava::inspect(QUrl::fromLocalFile(home),17)["state"]!="match") {verify(548);return;}
                QProcess probe;
                auto environment=QProcessEnvironment::systemEnvironment();
                for(auto key:{"JAVA_TOOL_OPTIONS","JDK_JAVA_OPTIONS","_JAVA_OPTIONS","CLASSPATH"}) environment.remove(key);
                probe.setProcessEnvironment(environment);
#ifdef Q_OS_WIN
                const auto exe=QDir(home).filePath("bin/java.exe");
#else
                const auto exe=QDir(home).filePath("bin/java");
#endif
                auto full=flags;full<<"-XX:+PrintFlagsFinal"<<"-version";
                probe.start(exe,full);
                if(!probe.waitForFinished(12000) || probe.exitCode()!=0) {verify(549);return;}
                const auto output=QString::fromUtf8(probe.readAllStandardOutput());
                for(const auto &[label,number]:QList<QPair<QString,QString>>{{"InitialHeapSize","134217728"},{"MaxHeapSize","268435456"},{"ActiveProcessorCount","2"}})
                    if(!QRegularExpression("\\b"+label+"\\s*(?::=|=)\\s*"+number+"\\b").match(output).hasMatch()) {
                        std::fprintf(stderr,"Java flag not confirmed: %s\n",qUtf8Printable(label));verify(550);return;
                    }
                std::fprintf(stderr,"Actual Java 17 reported Xms=128 MiB, Xmx=256 MiB and 2 active processors. No JAR invoked.\n");
            }
            VanillaServerControl reopened(vanillaTest->path());
            const auto data=reopened.launchSettings();
            if(data["min"]!=128 || data["max"]!=256 || data["threads"]!=2 || !vanillaServer.selectProfile(second) ||
                form->property("draftMax").toString()!="2048" || form->property("draftMin").toString()!="" ||
                vanillaServer.saveLaunchSettings(first,saved.revision,17,0,4096,0)) {verify(551);return;}
            const auto other=vanillaServer.launchSettings();
            const auto limit=other["memoryLimit"].toInt();
            if(limit!=LauncherMemory::safeLimitMiB() || form->property("ramLimit").toInt()!=limit ||
               !field("LaunchMaxRam",QString::number(limit+1)) || save->property("enabled").toBool() ||
               vanillaServer.saveLaunchSettings(second,other["revision"].toString(),0,0,limit+1,0) ||
               ServerResources::read(secondDir,17).revision!="default" || !click(autoSelect)) {verify(554);return;}
            std::fprintf(stderr,"Host RAM cap: %d MiB; over-limit draft and save refused.\n",limit);
            if(vanillaServer.saveLaunchSettings(second,other["revision"].toString(),21,0,4096,0) ||
               vanillaServer.saveLaunchSettings(second,other["revision"].toString(),0,4096,2048,0) ||
               !field("LaunchMinRam","4096") || save->property("enabled").toBool() || !click(autoSelect) ||
               save->property("enabled").toBool() || ServerResources::read(secondDir,17).revision!="default" ||
               ServerResources::read(firstDir,17).revision!=saved.revision ||
               vanillaServer.saveLaunchSettings(second,"stale",17,0,4096,0)) {verify(552);return;}
            std::puts("Launch UI: saved exact Java requirement and limits, isolation after selection/restart, invalid and stale edits refused, no game server boot.");
            app.exit(0);
        });
        QTimer::singleShot(17000,&app,[&]{app.exit(553);});
        return app.exec();
    }
    if(curseUi) return testServerCurseForge(app,engine.rootObjects().first(),vanillaServer,QDir(vanillaTest->path()));
    if(addonCatalogUi) {
        auto *root=engine.rootObjects().first();
        const auto id=vanillaServer.selectedProfile();
        if(id.isEmpty() || vanillaServer.loader()!="Fabric" ||
           !QMetaObject::invokeMethod(root,"openServer",Q_ARG(int,2))) return 185;
        auto *window=qobject_cast<QQuickWindow *>(root);
        if(window) {window->setWidth(1180);window->setHeight(730);}
        QTimer poll;int step=0,theme=0;
        const auto shots=qEnvironmentVariable("WITHER_CATALOG_SHOT_DIR");
        QObject::connect(&poll,&QTimer::timeout,&app,[&]{
            const auto fail=[&](int code) {
                std::fprintf(stderr,"Catalog test stage %d code %d, catalog=%s, server=%s\n",step,code,
                    qUtf8Printable(vanillaServer.addonCatalog()["error"].toString()),qUtf8Printable(vanillaServer.notice()));
                app.exit(code);
            };
            auto *surface=root->findChild<QObject *>("serverAddonsPage");
            auto *dialog=surface?surface->property("addonCatalogDialog").value<QObject *>():nullptr;
            if(!dialog) { fail(186);return; }
            const auto click=[](QObject *o){return o && o->property("enabled").toBool() && QMetaObject::invokeMethod(o,"clicked");};
            const auto catalog=vanillaServer.addonCatalog();
            const auto fileExists=[&]{
                return QFileInfo::exists(vanillaTest->filePath(id+"/mods/example.jar"));
            };
            if(step==0) {
                if(!click(surface->findChild<QObject *>("ServerModrinthCatalogue"))) {fail(187);return;}
            } else if(step==1) {
                if(!catalog["phase"].toString().isEmpty()) return;
                auto *q=dialog->findChild<QObject *>("ServerCatalogQuery");
                if(!q || !dialog->property("visible").toBool()) return;
                q->setProperty("text",addonLive?"FerriteCore":"example");
                if(!click(dialog->findChild<QObject *>("ServerCatalogSearch"))) {fail(188);return;}
            } else if(step==2 || step==6) {
                if(!catalog["phase"].toString().isEmpty()) return;
                const auto rows=catalog["rows"].toList();
                if(rows.isEmpty() || (addonLive ? rows.front().toMap()["id"]!="uXXizFIs" : rows.size()!=1) || fileExists() ||
                   !click(dialog->findChild<QObject *>("ServerCatalogPrepare"))) {fail(189);return;}
            } else if(step==3 || step==7) {
                if(!catalog["phase"].toString().isEmpty()) return;
                const auto plan=catalog["plan"].toList();
                if(plan.isEmpty() || (!addonLive && plan.size()!=2) || fileExists() ||
                    vanillaServer.installAddonCatalog("other",catalog["project"].toString()) ||
                    vanillaServer.installAddonCatalog(id,"WrongKey")) {fail(190);return;}
                if(step==3 && !shots.isEmpty() && theme<6) {
                    if(theme>0 && (!window || !window->grabWindow().save(QDir(shots).filePath("Catalog-"+QString::number(theme-1)+".png")))) {fail(191);return;}
                    if(theme<5) root->setProperty("currentTheme",theme);
                    ++theme;
                    return;
                }
                if(step==3) {
                    if(!QMetaObject::invokeMethod(dialog,"reject")) {fail(192);return;}
                } else if(!click(dialog->findChild<QObject *>("ServerCatalogInstall"))) {fail(193);return;}
            } else if(step==4) {
                if(dialog->property("visible").toBool()) return;
                if(fileExists() || !click(surface->findChild<QObject *>("ServerModrinthCatalogue"))) {fail(194);return;}
            } else if(step==5) {
                if(!catalog["phase"].toString().isEmpty()) return;
                auto *q=dialog->findChild<QObject *>("ServerCatalogQuery");
                if(!q || !dialog->property("visible").toBool()) return;
                q->setProperty("text",addonLive?"FerriteCore":"example");
                if(!click(dialog->findChild<QObject *>("ServerCatalogSearch"))) {fail(195);return;}
            } else if(step==8) {
                if(vanillaServer.busy()) return;
                const auto items=vanillaServer.serverAddons(id)["items"].toList();
                if(items.isEmpty() || (!addonLive && (items.size()!=2 || !fileExists() ||
                   !QFileInfo::exists(vanillaTest->filePath(id+"/mods/required.jar")))) || vanillaServer.running()) {fail(196);return;}
                std::fprintf(stderr,"Catalogue UI: %d verified add-ons; discarded plan on cancel; stale profile and project rejected; isolated install.\n",int(items.size()));
                app.exit(0);
            }
            ++step;
        });
        poll.start(160);
        QTimer::singleShot(addonLive?160000:12000,&app,[&]{app.exit(197);});
        return app.exec();
    }
    if(panelsUi) {
        auto *root=engine.rootObjects().first();
        const auto id=vanillaServer.selectedProfile();
        const auto mods=vanillaServer.serverAddons(id)["items"].toList();
        const auto cfg=vanillaServer.serverConfigPreview(id,"server.properties");
        if(id.isEmpty() || mods.size()!=2 || !mods[0].toMap()["enabled"].toBool() ||
           mods[1].toMap()["enabled"].toBool() || !cfg["ok"].toBool() ||
           !cfg["text"].toString().contains("server-port=25577") || cfg["text"].toString().contains("PRIVATE") ||
           !vanillaServer.serverConfigPreview(id,"../eula.txt").isEmpty() ||
           !vanillaServer.serverAddons("another").isEmpty() || vanillaServer.serverJournalTail(id)["rows"].toList().size()!=2)
            return 162;
        const auto addArchive=[&](const QString &file,const QByteArray &descriptor,const QByteArray &bytes) {
            using namespace PackShareZip;
            const Item item{descriptor,0,quint32(bytes.size()),quint32(crc32(0,reinterpret_cast<const Bytef *>(bytes.constData()),uInt(bytes.size())))};
            auto data=local(item)+bytes;
            const quint32 offset=data.size(); const auto index=central(item); data+=index;
            put32(data,0x06054b50); put16(data,0); put16(data,0); put16(data,1); put16(data,1);
            put32(data,quint32(index.size())); put32(data,offset); put16(data,0);
            QFile f(vanillaTest->filePath(file));
            return f.open(QIODevice::WriteOnly|QIODevice::NewOnly) && f.write(data)==data.size();
        };
        if(!addArchive("client.jar","fabric.mod.json",R"({"id":"demo","environment":"client"})") ||
           !addArchive("paper.jar","plugin.yml","name: Demo\nversion: 1\n")) return 175;
        const QList<QUrl> chosen{QUrl::fromLocalFile(vanillaTest->filePath("client.jar")),
                                QUrl::fromLocalFile(vanillaTest->filePath("paper.jar"))};
        const auto exists=[&](const QString &file){return QFileInfo::exists(vanillaTest->filePath(id+"/"+file));};
        if(!QMetaObject::invokeMethod(root,"openServer",Q_ARG(int,2))) return 163;
        QTimer poll;int step=0, shotTheme=0;
        const auto shots=qEnvironmentVariable("WITHER_ADDON_SHOT_DIR");
        QObject::connect(&poll,&QTimer::timeout,&app,[&]{
            auto *page=root->findChild<QObject *>("serverDataPages");
            auto *other=root->findChild<QObject *>("otherPage");
            if(!page || !other){app.exit(164);return;}
            if(step==0) {
                auto *rows=root->findChild<QObject *>("serverAddonRows");
                const auto find=[](auto self,QQuickItem *item,const QString &name)->QQuickItem * {
                    if(!item) return nullptr;
                    if(item->objectName()==name) return item;
                    for(auto *child:item->childItems()) if(auto *match=self(self,child,name)) return match;
                    return nullptr;
                };
                const auto control=[&](const QString &name){return find(find,qobject_cast<QQuickItem *>(page),name);};
                auto *details=control("ServerAddonDetails0");
                auto *body=control("serverAddonsPage");
                auto *dialog=body?body->property("addonDetailsDialog").value<QObject *>():nullptr;
                const auto click=[](QObject *o){return o && QMetaObject::invokeMethod(o,"clicked");};
                const auto add=mods[0].toMap();
                const auto file=add["file"].toString();
                const auto revision=add["revision"].toString();
                if(!rows || rows->property("count").toInt()!=2 || !click(details) || !dialog ||
                   !dialog->property("visible").toBool() || dialog->property("title").toString()!=add["name"].toString() ||
                   !QMetaObject::invokeMethod(dialog,"close")){
                    std::fprintf(stderr,"Add-on details: rows=%d, button=%d, dialog=%d, visible=%d\n",
                        rows?rows->property("count").toInt():-1,int(bool(details)),int(bool(dialog)),
                        dialog?dialog->property("visible").toInt():-1);
                    app.exit(165);return;
                }
                QLockFile lock(vanillaTest->filePath(".wither-local-servers.lock"));
                const auto base=QDir(vanillaTest->filePath(id+"/mods"));
                const auto disabled=base.filePath(file+".disabled");
                if(!lock.tryLock(0) || vanillaServer.setServerAddonEnabled(id,"mods",file,revision,false)) {app.exit(170);return;}
                lock.unlock();
                QFile collision(disabled);
                if(!collision.open(QIODevice::WriteOnly|QIODevice::NewOnly) || collision.write("keep")!=4) {app.exit(171);return;}
                collision.close();
                if(vanillaServer.setServerAddonEnabled(id,"mods",file,revision,false) || !QFileInfo::exists(base.filePath(file)) ||
                   collision.size()!=4 || !collision.remove() ||
                   vanillaServer.setServerAddonEnabled(id,"mods",file,"stale",false) ||
                   vanillaServer.setServerAddonEnabled(id,"../mods",file,revision,false) ||
                   vanillaServer.setServerAddonEnabled("another","mods",file,revision,false)){app.exit(172);return;}
                auto *toggle=control("ServerAddonSwitch0");
                if(!toggle || !toggle->property("enabled").toBool() || !click(toggle) || !QFileInfo::exists(disabled) ||
                   QFileInfo::exists(base.filePath(file))){app.exit(173);return;}
                toggle=control("ServerAddonSwitch0");
                if(!click(toggle) || !QFileInfo::exists(base.filePath(file)) || QFileInfo::exists(disabled) ||
                   !vanillaServer.prepareAddonImport(id,chosen)){app.exit(174);return;}
            } else if(step==1 || step==2) {
                if(vanillaServer.busy()) return;
                const auto offer=vanillaServer.addonImport();
                auto *body=page->findChild<QObject *>("serverDataTabLoader");
                auto *surface=body?body->property("item").value<QObject *>():nullptr;
                auto *dialog=surface?surface->property("addonImportDialog").value<QObject *>():nullptr;
                auto *check=dialog?dialog->findChild<QObject *>("ServerAddonImportDisabled"):nullptr;
                auto *confirm=dialog?dialog->findChild<QObject *>("ServerAddonImportConfirm"):nullptr;
                if(dialog && !dialog->property("visible").toBool() && !offer.isEmpty()) return;
                if(!dialog || !check || !check->property("checked").toBool() ||
                   offer["items"].toList().size()!=2 || !offer["client"].toBool() || !offer["unsupported"].toBool() ||
                   exists("mods/client.jar.disabled") || exists("plugins/paper.jar.disabled")) {
                    std::fprintf(stderr,"Import confirmation step=%d: files=%d, dialog=%d, checked=%d, client=%d, unsupported=%d, notice=%s\n",
                        step,int(offer["items"].toList().size()),int(bool(dialog)),check?int(check->property("checked").toBool()):-1,
                        int(offer["client"].toBool()),int(offer["unsupported"].toBool()),qUtf8Printable(vanillaServer.notice()));
                    app.exit(176);return;
                }
                if(step==2 && !shots.isEmpty() && shotTheme<5) {
                    auto *window=qobject_cast<QQuickWindow *>(root);
                    if(!window){app.exit(182);return;}
                    if(shotTheme>0 && !window->grabWindow().save(QDir(shots).filePath("Import-"+QString::number(shotTheme-1)+".png"))) {
                        app.exit(182);return;
                    }
                    root->setProperty("currentTheme",shotTheme++);
                    return;
                }
                if(step==2 && !shots.isEmpty() && shotTheme==5) {
                    auto *window=qobject_cast<QQuickWindow *>(root);
                    if(!window || !window->grabWindow().save(QDir(shots).filePath("Import-4.png"))) {app.exit(182);return;}
                    ++shotTheme;
                }
                if(step==1) {
                    if(!QMetaObject::invokeMethod(dialog,"reject") || !vanillaServer.addonImport().isEmpty() ||
                       !vanillaServer.prepareAddonImport(id,chosen)){app.exit(177);return;}
                } else if(!confirm || !QMetaObject::invokeMethod(confirm,"clicked")){app.exit(178);return;}
            } else if(step==3) {
                if(vanillaServer.busy()) return;
                if(!exists("mods/client.jar.disabled") || !exists("plugins/paper.jar.disabled") ||
                   exists("mods/client.jar") || exists("plugins/paper.jar") ||
                   !vanillaServer.addonImport().isEmpty() || !vanillaServer.prepareAddonImport(id,chosen)) {
                    std::fprintf(stderr,"Import publication: %s\n",qUtf8Printable(vanillaServer.notice()));
                    app.exit(179);return;
                }
            } else if(step==4) {
                if(vanillaServer.busy()) return;
                if(!vanillaServer.confirmAddonImport(id,false)) {app.exit(180);return;}
            } else if(step==5) {
                if(vanillaServer.busy()) return;
                if(!vanillaServer.notice().contains(QStringLiteral("уже есть")) || exists("mods/client.jar") ||
                   exists("plugins/paper.jar") || !exists("plugins/paper.jar.disabled") ||
                   !other->setProperty("tab",6)){app.exit(181);return;}
            } else if(step==6) {
                auto *preview=root->findChild<QObject *>("serverFilePreview");
                if(!page->setProperty("selectedFile",1) || !preview || !preview->property("text").toString().contains("motd=Test server") ||
                   !other->setProperty("tab",9)){app.exit(166);return;}
            } else if(step==7) {
                auto *rows=root->findChild<QObject *>("serverJournalRows");
                if(!rows || rows->property("count").toInt()!=2 || !page->setProperty("importantOnly",true) ||
                   rows->property("count").toInt()!=1 || !other->setProperty("tab",10)){app.exit(167);return;}
            } else {
                auto *prefs=root->findChild<QObject *>("launcherSettingsState");
                const auto before=prefs ? prefs->property("committed").toMap() : QVariantMap{};
                bool saved=false;
                if(!prefs || !QMetaObject::invokeMethod(prefs,"setAppearance",Q_RETURN_ARG(bool,saved),
                   Q_ARG(QString,QStringLiteral("winter")),Q_ARG(QVariant,QVariant(false))) || !saved ||
                   !before.value("winter").toBool() || prefs->property("committed").toMap().value("winter").toBool() || vanillaServer.running()){
                    app.exit(168);return;
                }
                poll.stop();app.exit(0);return;
            }
            ++step;
        });
        poll.start(175);
        QTimer::singleShot(10000,&app,[&]{app.exit(169);});
        return app.exec();
    }
    if(args.isSet("server-navigation-ui-test")) {
        auto *window=qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if(!window || !window->setProperty("currentPage","server-catalogue") || !window->setProperty("guideMotion",false)) return 155;
        window->resize(800,530);
        auto *list=window->findChild<QQuickItem *>("workspaceNavigation");
        auto *page=window->findChild<QObject *>("otherPage");
        auto *entry=window->findChild<QObject *>("serverEntry");
        if(!list || !page || !entry) return 156;
        // Exact WPF month boundaries and bundled originals; use a private
        // provider instance, not the QML worker's shared image cache.
        WitherBanner testArt;
        const QStringList expectedSeasons{"winter","winter","spring","spring","spring","summer",
                                          "summer","summer","autumn","autumn","autumn","winter"};
        const QStringList expectedLabels{QStringLiteral("Зима"),QStringLiteral("Зима"),QStringLiteral("Весна"),
            QStringLiteral("Весна"),QStringLiteral("Весна"),QStringLiteral("Лето"),QStringLiteral("Лето"),
            QStringLiteral("Лето"),QStringLiteral("Осень"),QStringLiteral("Осень"),QStringLiteral("Осень"),QStringLiteral("Зима")};
        for(int month=1;month<=12;++month) {
            if(!entry->setProperty("calendarMonthOverride",month) ||
               entry->property("coverSeason").toString()!=expectedSeasons[month-1] ||
               entry->property("seasonLabel").toString()!=expectedLabels[month-1]) return 161;
        }
        if(!entry->setProperty("calendarMonthOverride",0)) return 161;
        for(const QString &cover:QStringList{"mountains","ruins","pines","desert","snow",
                                             "mushrooms","coast","swamp","cherry","islands"}) {
            const QString key=cover+"/342a45";
            const QSize requested(480,220);
            QSize provided;
            const auto winter=testArt.requestImage(key+"/winter",&provided,requested);
            if(winter.size()!=requested || provided!=requested ||
               winter!=testArt.requestImage(key,nullptr,requested)) return 162;
            QList<QImage> frames{winter};
            for(const QString &season:QStringList{"spring","summer","autumn"}) {
                const auto art=testArt.requestImage(key+"/"+season,&provided,requested);
                if(art.size()!=requested || provided!=requested || frames.contains(art)) return 163;
                frames.append(art);
            }
            if(!testArt.requestImage(key+"/unknown",nullptr,requested).isNull()) return 164;
            const auto gray=testArt.requestImage("card-gray/"+cover,&provided,QSize(480,0));
            if(gray.isNull() || gray.width()>480 || provided!=gray.size() ||
               gray.format()!=QImage::Format_Grayscale8) return 164;
        }
        if(testArt.requestImage("card-gray/java",nullptr,QSize(480,0)).isNull() ||
           !testArt.requestImage("card-gray/unknown",nullptr,QSize(480,0)).isNull()) return 164;
        const auto findVisual=[&](auto &&self,QQuickItem *parent,const QString &name)->QQuickItem *{
            if(!parent) return nullptr;
            if(parent->objectName()==name) return parent;
            for(auto *child:parent->childItems()) if(auto *found=self(self,child,name)) return found;
            return nullptr;
        };
        if(const auto output=qEnvironmentVariable("WITHER_ATLAS_SERVER_CHECK_DIR"); !output.isEmpty()) {
            using InterfaceMotionUi::visual; using InterfaceMotionUi::wait; using InterfaceMotionUi::settle;
            auto *prefs=window->findChild<QObject *>("launcherSettingsState");
            if(!prefs) return 167;
            const auto click=[&](const char *id, bool doubleClick=false) {
                auto *target=visual(window->contentItem(),QString::fromLatin1(id));
                if(!target || !target->isEnabled() || target->width()<1 || target->height()<1) return false;
                const auto point=target->mapToScene(target->boundingRect().center());
                if(!QRectF(QPointF(),QSizeF(window->size())).contains(point)) return false;
                for(auto *p=target->parentItem();p;p=p->parentItem())
                    if(p->clip() && !p->contains(p->mapFromScene(point))) return false;
                const auto global=QPointF(window->mapToGlobal(point.toPoint()));
                static int timestamp=12000; timestamp+=240;
                qt_handleMouseEvent(window,point,global,Qt::NoButton,Qt::NoButton,QEvent::MouseMove,Qt::NoModifier,++timestamp);
                qt_handleMouseEvent(window,point,global,Qt::LeftButton,Qt::LeftButton,QEvent::MouseButtonPress,Qt::NoModifier,++timestamp);
                qt_handleMouseEvent(window,point,global,Qt::NoButton,Qt::LeftButton,QEvent::MouseButtonRelease,Qt::NoModifier,++timestamp);
                if(doubleClick) {
                    timestamp+=90;
                    qt_handleMouseEvent(window,point,global,Qt::LeftButton,Qt::LeftButton,QEvent::MouseButtonPress,Qt::NoModifier,++timestamp);
                    qt_handleMouseEvent(window,point,global,Qt::NoButton,Qt::LeftButton,QEvent::MouseButtonRelease,Qt::NoModifier,++timestamp);
                }
                return true;
            };
            const auto isPage=[&](const QString &key,int tab=-1){
                return window->property("currentPage").toString()==key && (tab<0 || page->property("tab").toInt()==tab);
            };
            const auto bounded=[&](const char *name) {
                auto *item=visual(window->contentItem(),QString::fromLatin1(name));
                return item && QRectF(QPointF(),QSizeF(window->size())).adjusted(-.5,-.5,.5,.5)
                    .contains(item->mapRectToScene(item->boundingRect()));
            };
            const auto writeShot=[&](int theme,bool english,const char *view){
                const auto shot=window->grabWindow();
                return !shot.isNull() && shot.save(QDir(output).filePath(QStringLiteral("server-%1-%2-%3.png")
                    .arg(theme).arg(english?"en":"ru").arg(view)));
            };
            for(const auto &[theme,english]:std::initializer_list<std::pair<int,bool>>{{0,false},{3,true}}) {
                window->setProperty("currentTheme",theme);
                prefs->setProperty("initial",QVariantMap{{"winter",false},{"motion",2},{"cadence",0},{"language",english?1:0}});
                for(const auto size:{QSize(800,530),QSize(950,640),QSize(1200,800)}) {
                    window->resize(size);
                    if(!window->setProperty("currentPage","library")) return 168;
                    wait(210);
                    if(!click("serverModeButton") || !settle([&]{return isPage("server-catalogue");})) return 169;
                    wait(220);
                    for(const auto name:{"serverCatalogueHeader","OpenCatalogueServer","CreateCatalogueServer","ImportCatalogueServer",
                        "serverCatalogueSearch","serverCatalogueFilter","serverCatalogueTile"}) if(!bounded(name)) {
                        std::fprintf(stderr,"Atlas server control outside: %s %dx%d\n",name,size.width(),size.height()); return 170;
                    }
                    if(entry->property("english").toBool()!=english) return 171;
                    if(size.width()==950 && !writeShot(theme,english,"catalogue")) return 172;
                    const char *entryPoint=size.width()==800 ? "workspaceNav-server-detail" : "OpenCatalogueServer";
                    if(!click(entryPoint,size.width()==800) || !settle([&]{return isPage("servers",0);})) {
                        std::fprintf(stderr,"Atlas server detail via %s at %dx%d stopped at %s tab %d\n",entryPoint,size.width(),size.height(),
                            qUtf8Printable(window->property("currentPage").toString()),page->property("tab").toInt()); return 173;
                    }
                    wait(240);
                    if(!bounded("serverDetailHeader") || !bounded("ServerPower") || !bounded("serverDetailActions") ||
                        !bounded("OverviewCoverButton")) return 174;
                    auto *preview=window->findChild<QObject *>("serverPreview");
                    if(!preview || preview->property("english").toBool()!=english) return 175;
                    if(size.width()==950 && !writeShot(theme,english,"overview")) return 176;
                    if(!click("workspaceNav-1") || !settle([&]{return isPage("servers",1);}) ||
                       !click("workspaceNav-0") || !settle([&]{return isPage("servers",0);}) ||
                       !click("serverBackToCatalogue") || !settle([&]{return isPage("server-catalogue");})) return 177;
                    std::fprintf(stderr,"Atlas server Qt clicks %dx%d %s theme=%d\n",size.width(),size.height(),english?"en":"ru",theme);
                }
            }
            window->setProperty("currentPage","server-catalogue");
        }

        QTimer poll;int frame=0;
        QObject::connect(&poll,&QTimer::timeout,&app,[&]{
            const int theme=frame/3;
            const auto click=[&](QString label){auto *b=findVisual(findVisual,list,"workspaceNav-"+label);
                return b && b->property("enabled").toBool() && QMetaObject::invokeMethod(b,"clicked");};
            if(frame % 3==0) {
                if(!window->setProperty("currentTheme",theme) || !click("server-settings")) {app.exit(157);return;}
            } else if(frame % 3==1) {
                if(window->property("currentPage")!="servers" || !window->property("serverSettingsOnly").toBool() ||
                   page->property("tab").toInt()!=10 || findVisual(findVisual,list,"workspaceNav-6") ||
                   !click("server-catalogue")) {app.exit(158);return;}
            } else {
                if(window->property("currentPage")!="server-catalogue") {app.exit(159);return;}
                auto *image=InterfaceMotionUi::visual(window->contentItem(),QStringLiteral("serverCatalogueArtwork"));
                const int fill=image?image->metaObject()->indexOfProperty("fillMode"):-1;
                if(fill<0 || QByteArray(image->metaObject()->property(fill).enumerator()
                       .valueToKey(image->property("fillMode").toInt()))!="PreserveAspectCrop" ||
                   !image->property("retainWhileLoading").toBool()) {app.exit(165);return;}
                window->resize(theme%2 ? QSize(800,530) : QSize(1280,790));
            }
            if(++frame==15) {poll.stop();app.exit(0);}
        });
        poll.start(90);
        QTimer::singleShot(10000,&app,[&]{app.exit(160);});
        return app.exec();
    }
    if(args.isSet("interface-motion-ui-test")) {
        auto *window=qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if(!window) return 1;
        const QString output=args.value("interface-motion-evidence");
        if(!output.isEmpty() && !QDir().mkpath(output)) return 26;
        QTimer::singleShot(50,&app,[&] { const int result=InterfaceMotionUi::run(window,output);
            if(result) std::fprintf(stderr,"Interface motion check %d failed.\n",result);
            app.exit(result);
        });
        return app.exec();
    }
    if(args.isSet("winter-motion-ui-test")) {
        auto *root=engine.rootObjects().first();
        auto *snow=root->findChild<QObject *>("witherSnowfall");
        bool seasonalWarnings=false;
        const auto seasonWarningWatch=QObject::connect(&engine,&QQmlEngine::warnings,&app,[&seasonalWarnings](const QList<QQmlError> &entries){
            for(const auto &error:entries)
                if(error.url().fileName()==QStringLiteral("SeasonalChrome.qml")) seasonalWarnings=true;
        });
        const auto removeSeasonWarningWatch=qScopeGuard([&]{QObject::disconnect(seasonWarningWatch);});
        QQmlComponent seasonFixture(&engine);
        seasonFixture.setData(R"QML(
import QtQuick
QtObject {
    property bool available: !!seasonId
    property string seasonId: ""
    property string seasonKey: seasonId + "-fixture"
    property double endsUtcMs: 0
}
)QML",QUrl());
        std::unique_ptr<QObject> simulatedSeason(seasonFixture.create());
        if (!simulatedSeason || !root->setProperty("seasonalThemeProvider",QVariant::fromValue(simulatedSeason.get())))
            return 146;
        if(!snow || !root->setProperty("winter",true) || !root->setProperty("guideMotion",true)) return 146;
        QTimer::singleShot(280,&app,[&]{
            const auto phase=snow->property("phase").toDouble();
            if(phase<=0 || !snow->property("visible").toBool() || !root->setProperty("guideMotion",false)) {app.exit(147);return;}
            QTimer::singleShot(200,&app,[&,phase]{
                if(snow->property("phase").toDouble()!=phase || !root->setProperty("winter",false) || snow->property("visible").toBool()) {
                    app.exit(148);return;
                }
                auto *chrome=root->findChild<QObject *>("seasonalChrome");
                auto *sidebar=root->findChild<QObject *>("seasonalSidebar");
                auto *backdrop=root->findChild<QObject *>("seasonalWorkspace");
                auto *ridge=backdrop ? backdrop->findChild<QObject *>("seasonalRidgeImage") : nullptr;
                auto *glow=backdrop ? backdrop->findChild<QObject *>("seasonalZenithImage") : nullptr;
                auto *festoon=chrome ? chrome->findChild<QObject *>("seasonalFestoonImage") : nullptr;
                auto *window=qobject_cast<QQuickWindow *>(root);
                auto *libraryPage=root->findChild<QObject *>("libraryPage");
                auto *badge=qobject_cast<QQuickItem *>(root->findChild<QObject *>("seasonalChromeBadge"));
                auto *actions=qobject_cast<QQuickItem *>(root->findChild<QObject *>("launcherHeaderActions"));
                const auto refShots=qEnvironmentVariable("WITHER_SEASONAL_SHOT_DIR");
                auto *settings=root->findChild<QObject *>("launcherSettingsState");
                bool reducedMotionSaved=false;
                if(!chrome || !sidebar || !settings || !backdrop || !ridge || !glow || !festoon || !window || !libraryPage || !badge || !actions ||
                   !QMetaObject::invokeMethod(settings,"setAppearance",Q_RETURN_ARG(bool,reducedMotionSaved),
                       Q_ARG(QString,QStringLiteral("motion")),Q_ARG(QVariant,QVariant(2))) ||
                   !reducedMotionSaved) {app.exit(150);return;}
                auto settle=[](int delay=35) {
                    QEventLoop loop;
                    QTimer::singleShot(delay,&loop,&QEventLoop::quit);
                    loop.exec();
                };
                const auto capture=[&](const QString &name) {
                    return refShots.isEmpty() || (QDir().mkpath(refShots) &&
                        window->grabWindow().save(QDir(refShots).filePath(name)));
                };
                const auto badgeCentered=[&] {
                    auto *row=badge->findChild<QQuickItem *>("seasonalBadgeLine");
                    auto *title=badge->findChild<QQuickItem *>("seasonalBadgeTitle");
                    auto *date=badge->findChild<QQuickItem *>("seasonalExpiryLabel");
                    if(!row || !title || !date || !row->isVisible()) return false;
                    const auto mid=badge->mapToScene(badge->boundingRect().center());
                    const auto rowMid=row->mapToScene(row->boundingRect().center());
                    const auto titleMid=title->mapToScene(title->boundingRect().center());
                    const auto dateMid=date->mapToScene(date->boundingRect().center());
                    return qAbs(mid.x()-rowMid.x())<=1 && qAbs(mid.y()-rowMid.y())<=1 &&
                        qAbs(mid.y()-titleMid.y())<=1 && (!date->isVisible() || qAbs(mid.y()-dateMid.y())<=1);
                };
                window->resize(1360,878);
                root->setProperty("currentPage",QStringLiteral("library"));
                settle();
                if(!capture(QStringLiteral("plain-java.png"))) {app.exit(154);return;}
                for(const auto &event:SeasonalClock::calendar()) {
                    const auto *id=event.id;
                    simulatedSeason->setProperty("endsUtcMs",double(event.ends));
                    simulatedSeason->setProperty("seasonId",QString::fromLatin1(id));
                    for(int i=0;i<15 && (ridge->property("status").toInt()!=1 ||
                        glow->property("status").toInt()!=1 || festoon->property("status").toInt()!=1);++i) settle();
                    settle();
                    if(root->property("activeSeasonId").toString()!=QString::fromLatin1(id) ||
                       !settings->property("seasonalActive").toBool() ||
                       root->property("appearanceThemeCount").toInt()!=6 ||
                       chrome->property("animated").toBool() || sidebar->property("animated").toBool()) {
                        std::fprintf(stderr,"Season integration failed: %s active=%s state=%d optionCount=%d motion=%d/%d fixtureAvailable=%d fixtureId=%s fixtureKey=%s stateId=%s stateKey=%s\n",
                            id, qUtf8Printable(root->property("activeSeasonId").toString()), settings->property("seasonalActive").toBool(),
                            root->property("appearanceThemeCount").toInt(),chrome->property("animated").toBool(),sidebar->property("animated").toBool(),
                            simulatedSeason->property("available").toBool(),qUtf8Printable(simulatedSeason->property("seasonId").toString()),
                            qUtf8Printable(simulatedSeason->property("seasonKey").toString()),qUtf8Printable(settings->property("currentSeasonId").toString()),
                            qUtf8Printable(settings->property("currentSeasonKey").toString()));
                        app.exit(151);return;
                    }
                    const auto phase=backdrop->property("phase").toDouble();
                    settle();
                    if(backdrop->property("animated").toBool() || !backdrop->property("visible").toBool() ||
                       ridge->property("status").toInt()!=1 || glow->property("status").toInt()!=1 ||
                       festoon->property("status").toInt()!=1 || backdrop->property("phase").toDouble()!=phase ||
                       !root->property("seasonalExpiry").toString().contains(
                            QString::fromLatin1(event.id)=="summer" || QString::fromLatin1(event.id)=="spring" ||
                            QString::fromLatin1(event.id)=="winter" ? QStringLiteral("31") : QStringLiteral("30"))) {
                        std::fprintf(stderr,"Codex layered artwork/date check failed: %s (%d %d %d).\n",id,
                                     ridge->property("status").toInt(),glow->property("status").toInt(),festoon->property("status").toInt());
                        app.exit(154);return;
                    }
                    if(!badgeCentered() || !capture(QString::fromLatin1(id)+QStringLiteral("-java.png"))) {app.exit(154);return;}
                    // Exercise actual Quick frame delivery with the same motion
                    // flag used by the rest of the launcher, then verify freeze.
                    root->setProperty("guideMotion",true);
                    const auto origin=backdrop->property("phase").toDouble();
                    for(int i=0;i<8 && backdrop->property("phase").toDouble()<=origin+.04;++i) settle();
                    if(!backdrop->property("animated").toBool() || backdrop->property("phase").toDouble()<=origin+.04) {
                        std::fprintf(stderr,"Codex season animation did not advance: %s.\n",id);
                        app.exit(154);return;
                    }
                    root->setProperty("guideMotion",false);
                    const auto stopped=backdrop->property("phase").toDouble();
                    settle(65);
                    if(backdrop->property("animated").toBool() || backdrop->property("phase").toDouble()!=stopped) {
                        std::fprintf(stderr,"Codex season animation did not freeze: %s.\n",id);
                        app.exit(154);return;
                    }
                    if(library.count()>0 && !refShots.isEmpty()) {
                        const auto testPack=library.data(library.index(0),Library::PackId);
                        libraryPage->setProperty("selectedKey",testPack);
                        for(int i=0;i<15 && ridge->property("status").toInt()!=1;++i) settle();
                        settle();
                        if(backdrop->property("sceneVariant").toString()!=QStringLiteral("pack-scene") ||
                           ridge->property("status").toInt()!=1 ||
                           !capture(QString::fromLatin1(id)+QStringLiteral("-packs.png"))) {app.exit(154);return;}
                        libraryPage->setProperty("selectedKey",QString{});
                    }
                    if(!refShots.isEmpty() || QByteArrayView(id)=="winter") {
                        libraryPage->setProperty("edition",2);
                        settle(80);
                        if(QByteArrayView(id)=="winter") {
                            auto *tab=root->findChild<QQuickItem *>("gameModeButton");
                            const auto shot=window->grabWindow();
                            const auto point=tab?tab->mapToScene(QPointF(tab->width()*.81,7))*window->devicePixelRatio():QPointF{};
                            if(!tab || !shot.rect().contains(point.toPoint())) {app.exit(154);return;}
                            const auto pixel=shot.pixelColor(point.toPoint());
                            if(pixel.green()<=pixel.red()+20 || pixel.blue()<=pixel.red()+30) {
                                std::fprintf(stderr,"Winter Horizon control is not blue: %s.\n",qUtf8Printable(pixel.name()));
                                app.exit(154);return;
                            }
                        }
                        if(!capture(QString::fromLatin1(id)+QStringLiteral("-horizon.png"))) {app.exit(154);return;}
                        libraryPage->setProperty("edition",0);
                    }
                    root->setProperty("currentPage",QStringLiteral("server-catalogue"));
                    for(int i=0;i<15 && ridge->property("status").toInt()!=1;++i) settle();
                    settle();
                    if(!backdrop->property("serverScene").toBool() || ridge->property("status").toInt()!=1 ||
                       glow->property("visible").toBool() ||
                       !capture(QString::fromLatin1(id)+QStringLiteral("-servers.png"))) {app.exit(154);return;}
                    root->setProperty("currentPage",QStringLiteral("library"));
                    window->resize(800,530);
                    settle(70);
                    const auto fittedBadge=badge->mapRectToScene(badge->boundingRect());
                    const auto actionRect=actions->mapRectToScene(actions->boundingRect());
                    if(!badge->isVisible() || !badgeCentered() || fittedBadge.width()<48 || fittedBadge.right()>actionRect.left()-4 ||
                       !capture(QString::fromLatin1(id)+QStringLiteral("-800.png"))) {
                        std::fprintf(stderr,"Codex compact badge geometry failed: %s %.1f..%.1f vs %.1f.\n",
                                     id,fittedBadge.left(),fittedBadge.right(),actionRect.left());
                        app.exit(154);return;
                    }
                    window->resize(1360,878);
                }
                simulatedSeason->setProperty("seasonId",QString{});
                settle();
                if(!root->property("activeSeasonId").toString().isEmpty() ||
                   root->property("appearanceThemeCount").toInt()!=5) {app.exit(152);return;}
                if(seasonalWarnings) {std::fputs("SeasonalChrome QML warning during season transition.\n",stderr);app.exit(153);return;}
                std::puts("Four themes activate from server fixture, reduce motion and disappear without a lease.");
                app.exit(0);
            });
        });
        QTimer::singleShot(15000,&app,[&]{app.exit(149);});
        return app.exec();
    }
    if(args.isSet("local-join-ui-test")) {
        auto *root=engine.rootObjects().first();
        QQmlComponent fixture(&engine);
        fixture.setData(R"QML(
import QtQuick
QtObject {
    property string selectedProfile: "server-first"
    property bool running: false
    property bool ready: false
    property var localStatus: ({})
    property bool busy: false
    property string runningId: ""
    property string activeId: ""
    property string notice: ""
    property int calls: 0
    property bool signedIn: false
    property bool empty: false
    property bool cancelled: false
    signal changed()
    function localLaunchOptions(profile) {
        if (!signedIn) return {ok:false, message:"Для запуска войди в Microsoft."}
        return {ok:true, profile:profile, name:"Локальный тест", run:"run-fixture", port:25577,
            items:empty ? [] : [{id:"fixture-pack", name:"Сборка", game:"1.20.1", loader:"Vanilla"}]}
    }
    function launchLocalSelected(id,profile,run,port) {
        if (id !== "fixture-pack" || profile !== "server-first" || run !== "run-fixture" || port !== 25577)
            return false
        calls++
        activeId = id
        notice = "Проверяю файлы игры…"
        busy = true
        changed()
        return true
    }
    function cancel() {
        cancelled = true
        busy = false
        activeId = ""
        notice = "Запуск отменён."
        changed()
    }
}
)QML",QUrl());
        std::unique_ptr<QObject> stub(fixture.create());
        if(!stub || !QMetaObject::invokeMethod(root,"openServer",Q_ARG(int,0))) return 123;
        QTimer poll;
        int step=0;
        const auto fail=[&](int n){std::fprintf(stderr,"join UI step %d\n",n);app.exit(n);};
        QObject::connect(&poll,&QTimer::timeout,&app,[&]{
            auto *page=root->findChild<QObject *>("serverPreview");
            auto *open=root->findChild<QObject *>("ServerJoinLocalOpen");
            auto *picker=root->findChild<QObject *>("ServerJoinLocalPicker");
            auto *pack=root->findChild<QObject *>("ServerJoinLocalPack");
            auto *label=root->findChild<QObject *>("ServerJoinLocalNotice");
            const auto click=[](QObject *o){return o && QMetaObject::invokeMethod(o,"clicked");};
            const auto enabled=[](QObject *o){return o && o->property("enabled").toBool();};
            if(!page || !open || !picker || !pack || !label){fail(124);return;}
            auto *confirm=picker->findChild<QObject *>("ServerJoinLocalConfirm");
            if(step==0) {
                if(!page->setProperty("joinServer",QVariant::fromValue(stub.get())) ||
                   !page->setProperty("joinController",QVariant::fromValue(stub.get())) || enabled(open)) {fail(125);return;}
                stub->setProperty("running",true);stub->setProperty("ready",true);
                stub->setProperty("localStatus",QVariantMap{{"kind","minecraft"},{"port",25577}});
            } else if(step==1) {
                if(!enabled(open) || !click(open) || picker->property("visible").toBool() ||
                   !label->property("text").toString().contains("Microsoft")) {fail(126);return;}
                stub->setProperty("signedIn",true);stub->setProperty("empty",true);
            } else if(step==2) {
                if(!click(open) || !picker->property("visible").toBool() || enabled(confirm) ||
                   !QMetaObject::invokeMethod(picker,"reject")) {fail(127);return;}
                stub->setProperty("empty",false);
            } else if(step==3) {
                if(picker->property("visible").toBool()) return;
                if(!click(open) || !picker->property("visible").toBool() || enabled(confirm) ||
                   !pack->setProperty("currentIndex",0) || !enabled(confirm) || stub->property("calls").toInt()) {fail(128);return;}
                stub->setProperty("selectedProfile","server-other");
            } else if(step==4) {
                if(picker->property("visible").toBool()) return;
                if(stub->property("calls").toInt()) {fail(129);return;}
                stub->setProperty("selectedProfile","server-first");
                if(!click(open) || !pack->setProperty("currentIndex",0) || !enabled(confirm) || !click(confirm)) {fail(130);return;}
            } else {
                auto *cancel=root->findChild<QObject *>("ServerJoinLocalCancel");
                if(stub->property("calls").toInt()!=1 || enabled(open) || !cancel || !cancel->property("visible").toBool() ||
                   !click(cancel) || !stub->property("cancelled").toBool() ||
                   !label->property("text").toString().contains(QStringLiteral("отменён"))) {fail(131);return;}
                poll.stop();app.exit(0);
            }
            ++step;
        });
        poll.start(175);
        QTimer::singleShot(8000,&app,[&]{fail(132);});
        return app.exec();
    }
    if(rosterUi) {
        auto *root=engine.rootObjects().first();
        const auto path=vanillaTest->filePath("local-vanilla-server/received.txt");
        const auto commands=[&]{QFile f(path);return f.open(QIODevice::ReadOnly)?f.readAll():QByteArray{};};
        if(!QMetaObject::invokeMethod(root,"openServer",Q_ARG(int,5))) return 109;
        QTimer poll;
        int step=0;
        const auto fail=[&](int n){std::fprintf(stderr,"player UI step %d: %s\n",n,qUtf8Printable(vanillaServer.notice()));app.exit(n);};
        QObject::connect(&poll,&QTimer::timeout,&app,[&]{
            const auto click=[](QObject *o){return o && QMetaObject::invokeMethod(o,"clicked");};
            const auto findVisual=[&](auto &&self,QQuickItem *parent,const QString &name)->QQuickItem * {
                if(!parent) return nullptr;
                if(parent->objectName()==name) return parent;
                for(auto *child:parent->childItems()) if(auto *found=self(self,child,name)) return found;
                return nullptr;
            };
            auto *page=root->findChild<QObject *>("serverPlayerDirectory");
            auto *status=root->findChild<QObject *>("ServerPlayerStatus");
            const auto cmd=commands();
            const auto state=vanillaServer.playerAccess();
            const auto op=state["operation"].toMap();
            if(step==7) {
                if(!vanillaServer.running()) {poll.stop();app.exit(cmd.endsWith("stop\n")?0:121);}
                return;
            }
            if(step==6) {
                if(state["busy"].toBool()) return;
                auto *note=root->findChild<QObject *>("ServerConsoleOperation");
                if(op["state"]!="confirmed" || !note || !note->property("text").toString().contains(QStringLiteral("подтвердил сохранение")) ||
                   !cmd.endsWith("save-all\n") || !vanillaServer.stop()) {fail(120);return;}
                ++step;return;
            }
            if(step==5) {
                auto *save=root->findChild<QObject *>("ServerSaveRunningWorld");
                if(!save || !save->property("enabled").toBool() || !QMetaObject::invokeMethod(save,"triggered")){fail(119);return;}
                ++step;return;
            }
            auto *refresh=root->findChild<QObject *>("ServerPlayersRefresh");
            auto *dialog=root->findChild<QObject *>("ServerPlayerConfirmation");
            if(!page || !status || !refresh || !dialog){fail(110);return;}
            if(step==0) {
                if(refresh->property("enabled").toBool() || !vanillaServer.start(false)) {fail(111);return;}
                ++step;return;
            }
            if(step==1) {
                if(!vanillaServer.ready()) return;
                if(!cmd.isEmpty() || state.contains("online") || !refresh->property("enabled").toBool() || !click(refresh)){fail(112);return;}
                ++step;return;
            }
            if(state["busy"].toBool()) return;
            if(step==2 || step==3) {
                auto *row=findVisual(findVisual,qobject_cast<QQuickItem *>(page),"ServerPlayerRow:Alex_1");
                auto *shortcut=root->findChild<QObject *>("ServerWhitelistShortcut");
                if(step==2) {
                    if(op["state"]!="confirmed" || cmd!="list\n" || !click(row) || !click(shortcut)){fail(113);return;}
                    auto *name=root->findChild<QObject *>("ServerWhitelistName");
                    if(!name || !name->setProperty("text","Alex_1")) {fail(114);return;}
                }
                auto *add=root->findChild<QObject *>("ServerWhitelistAdd");
                if(dialog->property("visible").toBool()) return;
                if(!add || !add->property("enabled").toBool() || !click(add) ||
                   !dialog->property("visible").toBool() || cmd!="list\n"){fail(115);return;}
                if(step==2) {
                    if(!QMetaObject::invokeMethod(dialog,"reject") || commands()!="list\n") {fail(116);return;}
                } else if(!click(dialog->findChild<QObject *>("ServerPlayerConfirm"))) {fail(117);return;}
                ++step;return;
            }
            if(op["state"]!="confirmed" || state["whitelist"].toStringList()!=QStringList{"Alex_1"} ||
               !status->property("text").toString().contains(QStringLiteral("подтверждено")) ||
               cmd!="list\nwhitelist add Alex_1\n" ||
               !QMetaObject::invokeMethod(root,"openServer",Q_ARG(int,1))){fail(118);return;}
            ++step;
        });
        poll.start(180);
        QTimer::singleShot(20000,&app,[&]{fail(122);});
        return app.exec();
    }
    if(copiesUi) {
        auto *root=engine.rootObjects().first();
        const auto level=vanillaTest->filePath("local-vanilla-server/world/level.dat");
        const auto put=[&](const QByteArray &v){
            QFile f(level);return f.open(QIODevice::WriteOnly|QIODevice::Truncate) && f.write(v)==v.size();
        };
        const auto read=[&]{QFile f(level);return f.open(QIODevice::ReadOnly)?f.readAll():QByteArray{};};
        if(!QDir().mkpath(QFileInfo(level).absolutePath()) || !put("saved") ||
           !QMetaObject::invokeMethod(root,"openServer",Q_ARG(int,7))) return 100;
        QTimer poll;
        int step=0;
        const auto fail=[&](int n){std::fprintf(stderr,"copies UI step %d: %s\n",n,qUtf8Printable(vanillaServer.notice()));app.exit(n);};
        QObject::connect(&poll,&QTimer::timeout,&app,[&]{
            auto *page=root->findChild<QObject *>("serverBackupsPage");
            auto *create=root->findChild<QObject *>("CreateBackup");
            auto *dialog=root->findChild<QObject *>("ServerCopyRestoreConfirm");
            const auto click=[](QObject *o){return o && QMetaObject::invokeMethod(o,"clicked");};
            const auto findVisual=[&](auto &&self,QQuickItem *parent,const QString &name)->QQuickItem * {
                if(!parent) return nullptr;
                if(parent->objectName()==name) return parent;
                for(auto *child:parent->childItems()) if(auto *found=self(self,child,name)) return found;
                return nullptr;
            };
            const auto row=[&](const QString &name){return findVisual(findVisual,qobject_cast<QQuickItem *>(page),name);};
            const auto select=[&](const QString &name){
                auto *button=row(name);
                return button && button->property("enabled").toBool() && click(button);
            };
            const auto confirm=[&]{return dialog && click(dialog->findChild<QObject *>("ServerCopyConfirm"));};
            if(!page || !create || !dialog){fail(101);return;}
            root->setProperty("currentTheme",step);
            if(step==0) {
                if(!create->property("enabled").toBool() || !click(create)){fail(102);return;}
                ++step;return;
            }
            if(vanillaServer.busy()) return;
            if(step==1) {
                const auto rows=vanillaServer.serverBackups(vanillaServer.selectedProfile())["items"].toList();
                if(vanillaServer.serverBackup()["state"]!="complete" || rows.size()!=1 ||
                   !rows.first().toMap()["restorable"].toBool() || !put("current") ||
                   !select("ServerCopyRestore") || !dialog->property("visible").toBool() ||
                   !QMetaObject::invokeMethod(dialog,"reject") || read()!="current" || vanillaServer.busy()) {
                    fail(103);return;
                }
                ++step;return;
            }
            if(step==2) {
                const auto rows=vanillaServer.serverBackups(vanillaServer.selectedProfile())["items"].toList();
                if(dialog->property("visible").toBool()) return;
                if(rows.size()!=1 || !select("ServerCopyRestore") || !confirm()){fail(104);return;}
                ++step;return;
            }
            if(step==3) {
                const auto rows=vanillaServer.serverRestoreHistory(vanillaServer.selectedProfile())["items"].toList();
                if(!click(root->findChild<QObject *>("ServerHistoryToggle")) ||
                   vanillaServer.serverRestore()["state"]!="complete" || read()!="saved" ||
                   rows.size()!=1 || !rows.first().toMap()["restorable"].toBool() ||
                   !select("ServerPreviousRestore") || !confirm()){fail(105);return;}
                ++step;return;
            }
            if(vanillaServer.serverRestore()["state"]!="complete" || read()!="current" ||
               vanillaServer.running() || QFileInfo::exists(vanillaTest->filePath("local-vanilla-server/eula.txt"))) {
                fail(106);return;
            }
            poll.stop();app.exit(0);
        });
        poll.start(180);
        QTimer::singleShot(24000,&app,[&]{fail(107);});
        return app.exec();
    }
    if(worldUi) {
        auto *root=engine.rootObjects().first();
        const QString second="local-server-5d1ccb88-c884-4ecd-98aa-70a53c4b7863";
        auto read=[](const QString &p){QFile f(p);return f.open(QIODevice::ReadOnly)?f.readAll():QByteArray{};};
        const auto path=vanillaTest->filePath("local-vanilla-server/server.properties");
        const auto other=vanillaTest->filePath(second+"/server.properties");
        const auto original=read(path);
        if(original.isEmpty() || !QMetaObject::invokeMethod(root,"openServer",Q_ARG(int,4))) return 536;
        QTimer::singleShot(100,&app,[&]{
            auto *save=root->findChild<QObject *>("WorldSave");
            auto *reload=root->findChild<QObject *>("WorldReload");
            auto *reduce=root->findChild<QObject *>("WorldReduce");
            auto *motd=root->findChild<QObject *>("WorldMotd");
            auto *pvp=root->findChild<QObject *>("WorldPvp");
            auto *mode=root->findChild<QObject *>("WorldGameMode");
            auto *additional=root->findChild<QObject *>("WorldAdditional");
            auto *spawn=root->findChild<QObject *>("WorldSpawnProtection");
            auto *radius=root->findChild<QObject *>("WorldSpawnStep");
            auto *increase=root->findChild<QObject *>("WorldSpawnStepPlus");
            const auto fail=[&](int n){std::fprintf(stderr,"%d %s\n",n,qUtf8Printable(vanillaServer.notice()));app.exit(n);};
            const auto click=[](QObject *o){return o && QMetaObject::invokeMethod(o,"clicked");};
            const auto get=[&]{return vanillaServer.worldSettings()["values"].toMap();};
            const QString title=QStringLiteral("  Мир Wither ⚒ \\");
            if(!save || !reload || !reduce || !motd || !pvp || !mode || !spawn || !radius || !increase || !additional ||
               save->property("enabled").toBool() || motd->property("visible").toBool() || !click(additional) ||
               !motd->property("visible").toBool() || !click(increase) || radius->property("value").toInt()!=17 ||
               !spawn->setProperty("checked",false) || !click(spawn) || increase->property("enabled").toBool() ||
               !spawn->setProperty("checked",true) || !click(spawn) || radius->property("value").toInt()!=17 ||
               !motd->setProperty("text",QString(513,u'x')) || !QMetaObject::invokeMethod(motd,"commitMotdEdit") ||
               save->property("enabled").toBool() ||
               !click(reduce) || !QMetaObject::invokeMethod(mode,"activated",Q_ARG(int,1)) ||
               !pvp->setProperty("checked",false) || !click(pvp) || !motd->setProperty("text",title) ||
               !QMetaObject::invokeMethod(motd,"commitMotdEdit") || !save->property("enabled").toBool() ||
               read(path)!=original || !click(save)) {fail(537);return;}
            const auto after=read(path);const auto values=get();
            if(values["motd"]!=title || values["pvp"]!=false || values["gamemode"]!=1 || values["view-distance"]!=8 ||
               values["simulation-distance"]!=6 || values["spawn-protection"]!=17 || read(other)!=original || !after.startsWith(original.left(original.indexOf("view-distance"))) ||
               after.contains("\r\nserver-ip=0.0.0.0") || vanillaServer.running() || QFileInfo::exists(vanillaTest->filePath("local-vanilla-server/eula.txt"))) {
                fail(538);return;
            }
            const auto stale=vanillaServer.worldSettings();
            QFile out(path);
            if(!out.open(QIODevice::WriteOnly|QIODevice::Append) || out.write("# external change\r\n")!=19){fail(539);return;}
            out.close();
            const auto external=read(path);
            if(vanillaServer.saveWorldSettings(stale["profile"].toString(),stale["revision"].toString(),{{"pvp",true}}) ||
               read(path)!=external || !click(reload) || !vanillaServer.selectProfile(second) ||
               vanillaServer.worldSettings()["simulation"].toBool() || !get().contains("view-distance") ||
               get()["view-distance"]!=14 || vanillaServer.saveWorldSettings(stale["profile"].toString(),stale["revision"].toString(),{{"pvp",false}}) ||
               read(other)!=original) {fail(540);return;}
            const auto snap=vanillaServer.worldSettings();
            if(vanillaServer.saveWorldSettings(second,snap["revision"].toString(),{{"server-ip","0.0.0.0"}}) ||
                vanillaServer.saveWorldSettings(second,snap["revision"].toString(),{{"view-distance",3.5}}) ||
                vanillaServer.saveWorldSettings(second,snap["revision"].toString(),{{"simulation-distance",5}}) || read(other)!=original) {
                fail(541);return;
            }
            QLockFile lock(vanillaTest->filePath(".wither-local-servers.lock"));
            if(!lock.tryLock(0) || vanillaServer.saveWorldSettings(second,snap["revision"].toString(),{{"pvp",false}}) || read(other)!=original) {
                fail(542);return;
            }
            std::puts("World UI: rules persisted, Unicode MOTD round-tripped, reduction 8/6, other profile and network keys unchanged. Stale revision, wrong profile, active lock, invalid and unsupported values refused.");
            app.exit(0);
        });
        QTimer::singleShot(10000,&app,[&]{app.exit(543);});
        return app.exec();
    }
    if(eulaUi) {
        auto *root=engine.rootObjects().first();
        auto *dialog=root->findChild<QObject *>("serverEulaDialog");
        auto *remember=root->findChild<QObject *>("serverEulaRemember");
        auto *cancel=root->findChild<QObject *>("serverEulaCancel");
        const auto *localAddress=root->findChild<QObject *>("serverEulaAddress");
        if(!dialog || !remember || !cancel || !localAddress || !vanillaServer.installed() ||
           !dialog->setProperty("motion",false)) return 467;
        QTimer::singleShot(100,&app,[&]{
            const auto open=[&]{return QMetaObject::invokeMethod(root,"requestServerPower");};
            if(args.isSet("eula-preview-png")) {
                if(!QMetaObject::invokeMethod(root,"openServer",Q_ARG(int,0)) || !open()){app.exit(151);return;}
                QTimer::singleShot(280,&app,[&]{
                    auto *window=qobject_cast<QQuickWindow *>(root);
                    const auto shot=window ? window->grabWindow() : QImage{};
                    app.exit(!shot.isNull() && shot.save(args.value("eula-preview-png"),"PNG") ? 0 : 152);
                });
                return;
            }
            const auto realEula=vanillaTest->filePath("local-vanilla-server/eula.txt");
            const auto pref=vanillaTest->filePath("wither-server-eula-consent.json");
            if(vanillaServer.mayStartWithoutPrompt() || vanillaServer.start(false) || !open() ||
                !dialog->property("visible").toBool() || remember->property("enabled").toBool() ||
                !localAddress->property("text").toString().contains("127.0.0.1:25577") ||
                !dialog->setProperty("agreed",true) || !remember->property("enabled").toBool() ||
                !QMetaObject::invokeMethod(cancel,"clicked") || QFileInfo::exists(pref) || !open() ||
                !dialog->property("visible").toBool() || dialog->property("agreed").toBool() ||
                !dialog->setProperty("agreed",true) || !QMetaObject::invokeMethod(remember,"clicked") || !vanillaServer.mayStartWithoutPrompt() ||
                !QFileInfo::exists(pref) || QFileInfo::exists(realEula) || vanillaServer.running()) {
                app.exit(468);return;
            }
            VanillaServerControl reopened(vanillaTest->path());
            QTemporaryDir different;
            VanillaServerControl separate(different.path());
            if(!reopened.mayStartWithoutPrompt() || reopened.accepted() || separate.mayStartWithoutPrompt() ||
                !open() || dialog->property("visible").toBool()) {app.exit(469);return;}
            std::fprintf(stderr,"EULA opt-in persists per profile. No server JAR, no Java launch and no eula.txt.\n");
            app.exit(0);
        });
        QTimer::singleShot(12000,&app,[&]{app.exit(470);});
        return app.exec();
    }
    if(serverProfilesUi) {
        auto *root=engine.rootObjects().first();
        auto *entry=root->findChild<QQuickItem *>("serverEntry");
        auto *dialog=root->findChild<QObject *>("serverEntryDialog");
        auto *create=entry?entry->findChild<QObject *>("CreateCatalogueServer"):nullptr;
        if(!entry || !dialog || !create || !root->setProperty("currentPage",QStringLiteral("server-catalogue"))) return 523;
        const QString first="local-vanilla-server";
        QString second;
        QStringList before;
        int phase=0;
        const auto put=[](const QString &path,const QByteArray &bytes) {
            QFile f(path);
            return f.open(QIODevice::WriteOnly|QIODevice::NewOnly) && f.write(bytes)==bytes.size() && f.flush();
        };
        const auto digests=[](const QDir &dir) {
            QStringList out;
            QDirIterator it(dir.absolutePath(),QDir::Files,QDirIterator::Subdirectories);
            while(it.hasNext()) {
                QFile f(it.next());
                QCryptographicHash h(QCryptographicHash::Sha256);
                if(!f.open(QIODevice::ReadOnly) || !h.addData(&f)) return QStringList{};
                out.append(dir.relativeFilePath(f.fileName())+":"+QString::fromLatin1(h.result().toHex()));
            }
            out.sort();
            return out;
        };
        const auto submit=[&](const QString &version) {
            return create->property("enabled").toBool() && QMetaObject::invokeMethod(create,"clicked") &&
                dialog->property("visible").toBool() && dialog->setProperty("serverName",QStringLiteral("Twin")) &&
                dialog->setProperty("minecraft",version) && QMetaObject::invokeMethod(dialog,"submit") && vanillaServer.busy();
        };
        QObject::connect(&vanillaServer,&VanillaServerControl::changed,&app,[&]{
            if(vanillaServer.busy() || phase==0 || phase>=3) return;
            const auto n=std::exchange(phase,0);
            QTimer::singleShot(0,&app,[&,n]{
                const auto firstDir=QDir(vanillaTest->filePath(first));
                const auto rows=vanillaServer.profiles();
                if(n==1) {
                    const auto log="wither-8c541e5c-b9e0-4087-a451-4fc6c50c0d80.log";
                    if(rows.size()!=1 || vanillaServer.selectedProfile()!=first || !firstDir.exists("server.jar") ||
                       !firstDir.mkpath("world") || !put(firstDir.filePath("world/unchanged.dat"),"save-123") ||
                       !put(firstDir.filePath(log),"first-only") || (before=digests(firstDir)).size()<5) {app.exit(524);return;}
                    vanillaServer.console()->appendProcessLine("first console",false);
                    phase=2;
                    if(!submit("1.21.1") || vanillaServer.selectProfile(first)) app.exit(525);
                    return;
                }
                second=vanillaServer.selectedProfile();
                const auto secondDir=QDir(vanillaTest->filePath(second));
                if(second==first || !second.startsWith("local-server-") || rows.size()!=2 || !secondDir.exists("server.jar") ||
                   secondDir.exists("world") || secondDir.exists("eula.txt") || firstDir.exists("eula.txt") ||
                   digests(firstDir)!=before || vanillaServer.console()->count()!=0 || !vanillaServer.journal().isEmpty() ||
                   vanillaServer.selectProfile("../"+first) || vanillaServer.start(false)) {
                    std::fprintf(stderr,"%s\n",qUtf8Printable(vanillaServer.notice()));app.exit(526);return;
                }
                VanillaServerControl restarted(vanillaTest->path());
                if(restarted.profiles().size()!=2 || restarted.selectedProfile()!=second) {app.exit(527);return;}
                entry->setProperty("query",QStringLiteral("1.20.1"));
                if(entry->property("matchingProfiles").value<QJSValue>().property("length").toInt()!=1) {app.exit(528);return;}
                const auto find=[](auto self,QQuickItem *item)->QQuickItem * {
                    if(item->objectName()=="SelectServerTile") return item;
                    for(auto *child:item->childItems()) if(auto *match=self(self,child)) return match;
                    return nullptr;
                };
                QTimer::singleShot(30,&app,[&,find,firstDir]{
                    auto *button=find(find,entry);
                    if(!button || !button->property("enabled").toBool() || !QMetaObject::invokeMethod(button,"clicked") ||
                       vanillaServer.selectedProfile()!=first || !vanillaServer.journal().startsWith(firstDir.absolutePath()) ||
                       digests(firstDir)!=before || vanillaServer.console()->count()!=0) {app.exit(529);return;}
                    VanillaServerControl again(vanillaTest->path());
                    if(again.selectedProfile()!=first || again.profiles().size()!=2) {app.exit(530);return;}
                    entry->setProperty("filter",1);
                    if(entry->property("found").toBool()) {app.exit(531);return;}
                    entry->setProperty("filter",0);
                    if(!serverProfilesLive) {
                        auto *window=qobject_cast<QQuickWindow *>(root);
                        auto *prefs=root->findChild<QObject *>("launcherSettingsState");
                        auto *page=root->findChild<QObject *>("otherPage");
                        auto *consent=root->findChild<QObject *>("serverEulaDialog");
                        if(!window || !prefs || !page || !consent) {app.exit(534);return;}
                        using namespace InterfaceMotionUi;
                        const auto click=[&](QQuickItem *control) {
                            if(!control || !control->isVisible() || !control->isEnabled() ||
                               control->width()<1 || control->height()<1) return false;
                            const auto point=control->mapToScene(control->boundingRect().center());
                            if(!QRectF(QPointF(),QSizeF(window->size())).contains(point)) return false;
                            for(auto *p=control->parentItem();p;p=p->parentItem())
                                if(p->clip() && !p->contains(p->mapFromScene(point))) return false;
                            const auto global=QPointF(window->mapToGlobal(point.toPoint()));
                            static int stamp=10000; stamp+=400;
                            qt_handleMouseEvent(window,point,global,Qt::NoButton,Qt::NoButton,QEvent::MouseMove,Qt::NoModifier,++stamp);
                            qt_handleMouseEvent(window,point,global,Qt::LeftButton,Qt::LeftButton,QEvent::MouseButtonPress,Qt::NoModifier,++stamp);
                            qt_handleMouseEvent(window,point,global,Qt::NoButton,Qt::LeftButton,QEvent::MouseButtonRelease,Qt::NoModifier,++stamp);
                            return true;
                        };
                        const auto visible=[&](const char *name){return visual(window->contentItem(),QString::fromLatin1(name));};
                        const auto detail=[&](int tab,const QString &id){
                            return window->property("currentPage")=="servers" && page->property("tab").toInt()==tab &&
                                   vanillaServer.selectedProfile()==id;
                        };
                        const auto target=[&](const QString &version,const QString &id) -> QQuickItem * {
                            window->setProperty("currentPage","server-catalogue");
                            entry->setProperty("query",version);
                            if(!settle([&]{const auto *tile=visible("serverCatalogueTile");
                                return tile && tile->property("profileId").toString()==id && tile->height()>100;})) return nullptr;
                            return visible("serverCatalogueTile");
                        };
                        const auto menu=[&](QQuickItem *card,const char *action){
                            if(!click(visual(card,"ServerTileMenu"))) return false;
                            if(!settle([&]{return visible(action)!=nullptr;})) return false;
                            return click(visible(action));
                        };
                        window->setProperty("guideMotion",false);
                        if(!settle([&]{return !dialog->property("visible").toBool();})) {app.exit(534);return;}
                        wait(250); // The modal server wizard must stop taking pointer events before exercising cards.
                        int cases=0;
                        for(int theme=0;theme<5;++theme) for(const auto size:{QSize(800,530),QSize(1180,720)}) {
                            window->setProperty("currentTheme",theme);
                            prefs->setProperty("initial",QVariantMap{{"winter",false},{"motion",2},{"cadence",0},
                                                                   {"language",theme%2}});
                            window->resize(size);
                            const bool other=vanillaServer.selectedProfile()==first;
                            const QString id=other?second:first, version=other?"1.21.1":"1.20.1";
                            auto *card=target(version,id);
                            if(!card) {app.exit(535);return;}
                            wait(30);
                            const auto bounds=card->mapRectToScene(card->boundingRect()).adjusted(-.5,-.5,.5,.5);
                            QRectF previous;
                            for(const auto control:{"ServerTilePower","ServerTileConsole","ServerTileMenu"}) {
                                auto *item=visual(card,QString::fromLatin1(control));
                                if(!item) {app.exit(536);return;}
                                const auto area=item->mapRectToScene(item->boundingRect());
                                if(!bounds.contains(area) || (!previous.isEmpty() && previous.intersects(area))) {app.exit(537);return;}
                                previous=area;
                            }
                            vanillaServer.console()->appendProcessLine("selected fixture only",false);
                            if(!click(visual(card,"ServerTileConsole")) || !settle([&]{return detail(1,id);}) ||
                               vanillaServer.console()->count()!=0) {app.exit(538);return;}
                            const QString alternate=other?first:second, alternateVersion=other?"1.20.1":"1.21.1";
                            card=target(alternateVersion,alternate);
                            if(!card || !menu(card,"ServerTileSettingsItem") ||
                               !settle([&]{return detail(10,alternate);})) {app.exit(539);return;}
                            card=target(version,id);
                            if(!card || !menu(card,"ServerTileOpenItem") ||
                               !settle([&]{return detail(0,id);})) {app.exit(540);return;}
                            card=target(alternateVersion,alternate);
                            if(!card || !click(visual(card,"ServerTilePower")) ||
                               !settle([&]{return consent->property("visible").toBool() &&
                                   consent->property("requestedProfile").toString()==alternate;}) ||
                               vanillaServer.running() || !QMetaObject::invokeMethod(consent,"close")) {app.exit(541);return;}
                            wait(30);
                            ++cases;
                        }
                        // A cached selected card may outlive externally removed metadata. Never route it.
                        const auto stale=vanillaServer.selectedProfile();
                        const auto staleDir=QDir(vanillaTest->filePath(stale));
                        const auto original=staleDir.filePath("version.json"), held=staleDir.filePath("version.test-hold");
                        auto *card=target(stale==first?"1.20.1":"1.21.1",stale);
                        if(!card || !QFile::rename(original,held)) {app.exit(543);return;}
                        const bool blocked=click(visual(card,"ServerTileConsole")) &&
                            settle([&]{return !entry->property("found").toBool();}) &&
                            window->property("currentPage")=="server-catalogue";
                        if(!QFile::rename(held,original) || !blocked || digests(firstDir)!=before ||
                           firstDir.exists("eula.txt") || QDir(vanillaTest->filePath(second)).exists("eula.txt")) {app.exit(544);return;}
                        std::printf("Server catalogue: %d layouts, 60 pointer clicks; console isolating prior server, Settings, Overview, EULA without acceptance; stale card refused.\n",cases);
                    }
                    std::puts("Two servers named Twin, separate roots, legacy world/properties/JAR unchanged, per-server journal, card selection persisted, search and status filter worked. No launch or EULA write.");
                    app.exit(0);
                });
            });
        });
        QTimer::singleShot(100,&app,[&]{phase=1;if(!submit("1.20.1")) app.exit(532);});
        QTimer::singleShot(serverProfilesLive?240000:12000,&app,[&]{vanillaServer.cancel();app.exit(533);});
        return app.exec();
    }
    if(vanillaUi) {
        const auto *const root=engine.rootObjects().first();
        auto *dialog=root->findChild<QObject *>("serverEntryDialog");
        auto *entry=root->findChild<QObject *>("serverEntry");
        if(!entry || !dialog) return 273;
        bool linkApproved=false;
        QObject::connect(&vanillaServer,&VanillaServerControl::changed,&app,[&]{
            if(vanillaServer.busy()) return;
            std::fprintf(stderr,"%s\n",qPrintable(vanillaServer.notice()));
            auto path=vanillaTest->filePath("local-vanilla-server");
            if(serverLinkUi && !linkApproved){
                const auto offer=vanillaServer.modrinthOffer();
                if(offer.isEmpty() || QFileInfo::exists(path) || vanillaServer.running() ||
                   !QDir(vanillaTest->path()).entryList(QDir::AllEntries|QDir::NoDotAndDotDot|QDir::Hidden).isEmpty()) {app.exit(520);return;}
                QTimer::singleShot(0,&app,[&]{
                    const auto url=args.value("server-modrinth-ui-test");
                    if(!dialog->property("checkedLink").toBool() || vanillaServer.importModrinthLink(url+"x")) {app.exit(521);return;}
                    linkApproved=true;
                    std::puts("Preview confirmed exact release without creating a local archive or server. Changed link refused.");
                    if(!QMetaObject::invokeMethod(dialog,"submit") || !vanillaServer.busy()) app.exit(522);
                });
                return;
            }
            if(serverPackUi && args.isSet("server-mrpack-reject-test")){
                const bool rejected=!vanillaServer.installed() && !QFileInfo::exists(path) && !vanillaServer.running();
                if(rejected) std::puts("Rejected without publishing any server.");
                app.exit(rejected?0:512);return;
            }
            const auto importedFamily=vanillaServer.loader();
            const bool importedForge=serverPackUi && (importedFamily=="Forge" || importedFamily=="NeoForge");
            const bool prepared=vanillaServer.installed() && (forgeServerUi || importedForge || QFileInfo(QDir(path).filePath(paperServerUi?paperJar:QStringLiteral("server.jar"))).isFile()) &&
                !QFileInfo::exists(QDir(path).filePath("eula.txt")) && !vanillaServer.running();
            if(!prepared) {app.exit(274);return;}
            if(serverPackUi){
                QObject::disconnect(&vanillaServer,&VanillaServerControl::changed,&app,nullptr);
                const QDir folder(path);
                VanillaServerControl reopened(vanillaTest->path());
                QFile properties(folder.filePath("server.properties"));
                if(!reopened.installed() || !properties.open(QIODevice::ReadOnly) ||
                   !properties.readAll().contains("server-ip=127.0.0.1\n") || vanillaServer.start(false) ||
                   vanillaServer.running() || folder.exists("eula.txt") || folder.exists("world") ||
                   folder.exists("options.txt") || folder.exists("config/yosbr")) {app.exit(513);return;}
                if(importedForge){
                    QFile meta(folder.filePath("version.json"));
                    QFile receipt(folder.filePath(importedFamily=="Forge"?"wither-forge-server.json":"wither-neoforge-server.json"));
                    if(!meta.open(QIODevice::ReadOnly) || !receipt.open(QIODevice::ReadOnly)) {app.exit(515);return;}
                    const auto data=QJsonDocument::fromJson(meta.readAll()).object();
                    const auto inventory=QJsonDocument::fromJson(receipt.readAll()).object();
                    const auto build=inventory["build"].toString();
                    ContentTransfer check;QString error;
                    if(!ForgeServerPrep::verify(path,data,build,check,error,importedFamily)){
                        std::fprintf(stderr,"%s\n",qUtf8Printable(error));app.exit(515);return;
                    }
                    std::fprintf(stderr,"Pinned loader %s / %s; %d runtime entries verified.\n",
                        qUtf8Printable(importedFamily),qUtf8Printable(build),int(inventory["files"].toObject().size()));
                    for(const auto &resource:QDir(folder.filePath("resourcepacks")).entryList({"*.zip"},QDir::Files))
                        std::fprintf(stderr,"RESOURCE: %s\n",qUtf8Printable(resource));
                }
                if(args.isSet("server-mrpack-overlay-test")){
                    QFile sample(folder.filePath("config/pack-probe.txt"));
                    if(!sample.open(QIODevice::ReadOnly) || sample.readAll()!="server\n" ||
                       folder.exists("config/client-only.txt") || folder.exists("mods/client-only.jar") ||
                       folder.exists("mods/optional.jar") || !folder.exists("config/common.txt")) {app.exit(514);return;}
                }
                std::fprintf(stderr,"Imported loader=%s; no EULA, launch or world. Checked mods:\n",qUtf8Printable(reopened.loader()));
                for(const auto &mod:QDir(folder.filePath("mods")).entryList({"*.jar"},QDir::Files))
                    std::fprintf(stderr,"MOD: %s\n",qUtf8Printable(mod));
                app.exit(0);return;
            }
            if(paperServerUi) {
                QObject::disconnect(&vanillaServer,&VanillaServerControl::changed,&app,nullptr);
                const QDir folder(path);
                QFile marker(folder.filePath(PaperServer::marker(paperFamily)));
                VanillaServerControl reopened(vanillaTest->path());
                if(vanillaServer.loader()!=paperTitle || !reopened.installed() || reopened.loader()!=paperTitle ||
                   !marker.open(QIODevice::ReadOnly) || folder.exists("server.jar") ||
                   vanillaServer.start(false) || vanillaServer.running() || folder.exists("eula.txt")) {app.exit(500);return;}
                const auto build=QString::number(QJsonDocument::fromJson(marker.read(4096)).object()["build"].toInt(-1));
                marker.close();
                QString error;ContentTransfer task;
                const auto version=args.value(paperOption);
                const auto release=PaperServer::resolve(version,build,PaperServer::catalogue(paperFamily),task,error,paperFamily);
                if(!release || (!paperBuild.isEmpty() && build!=paperBuild) || !PaperServer::verify(path,*release,task,error)) {
                    std::fprintf(stderr,"%s\n",qUtf8Printable(error));app.exit(501);return;
                }
                if(purpurServerUi) {
                    if(!reopened.addonCatalog().value("supported").toBool() ||
                       !reopened.addonCatalog().value("plugin").toBool()) {app.exit(810);return;}
                    const auto jarInfo=QFileInfo(folder.filePath(paperJar));
                    QFile corrupted(jarInfo.absoluteFilePath());
                    if(!corrupted.open(QIODevice::ReadWrite) || corrupted.size()<1 ||
                       !corrupted.seek(corrupted.size()-1)) {app.exit(804);return;}
                    const auto tail=corrupted.read(1);
                    if(tail.size()!=1 || !corrupted.seek(corrupted.size()-1) ||
                       corrupted.write(QByteArray(1,char(tail[0]^0xff)))!=1 || !corrupted.flush()) {app.exit(805);return;}
                    corrupted.close();
                    if(PaperServer::verify(path,*release,task,error) || folder.exists("eula.txt") ||
                       folder.exists("world") || vanillaServer.running()) {app.exit(806);return;}
                    std::printf("Purpur %s build %d: official download, %lld bytes; launcher master prepared and reopened the profile. Publisher checksum and local SHA-256 pin checked; one-byte modification refused. No Java, EULA or world.\n",
                        qUtf8Printable(version),release->build,static_cast<long long>(jarInfo.size()));
                    app.exit(0);return;
                }
                QProcess patch;
                auto env=QProcessEnvironment::systemEnvironment();
                for(const auto &key:QStringList{"JAVA_TOOL_OPTIONS","JDK_JAVA_OPTIONS","_JAVA_OPTIONS","CLASSPATH"}) env.remove(key);
                patch.setProcessEnvironment(env);patch.setWorkingDirectory(path);
                const QDir javaHome(args.value("test-java-home"));
                patch.start(javaHome.filePath(javaHome.exists("bin/java.exe")?"bin/java.exe":"bin/java"),
                    {"-Dpaperclip.patchonly=true","-jar",paperJar});
                if(!patch.waitForFinished(70000) || patch.exitStatus()!=QProcess::NormalExit || patch.exitCode()!=0 ||
                   folder.exists("eula.txt") || folder.exists("world") || folder.exists("logs/latest.log")) {
                    if(patch.state()!=QProcess::NotRunning){patch.kill();patch.waitForFinished(2000);}
                    std::fprintf(stderr,"%s\n%s\n",patch.readAllStandardOutput().constData(),patch.readAllStandardError().constData());
                    app.exit(502);return;
                }
                QDirIterator generated(folder.filePath("versions"),QStringList{"*.jar"},QDir::Files,QDirIterator::Subdirectories);
                if(!generated.hasNext()) {app.exit(503);return;}
                QFile changed(folder.filePath(paperJar));
                if(!changed.open(QIODevice::ReadWrite) || changed.size()!=release->size) {app.exit(503);return;}
                const auto orig=changed.read(1);
                if(orig.size()!=1 || !changed.seek(0) || changed.write(QByteArray(1,char(orig[0]^0xff)))!=1 || !changed.flush()) {app.exit(503);return;}
                changed.close();
                if(PaperServer::verify(path,*release,task,error)) {app.exit(504);return;}
                const auto other=foliaServerUi?PaperServer::Family::Paper:PaperServer::Family::Folia;
                if(!QFile::copy(folder.filePath(PaperServer::marker(paperFamily)),folder.filePath(PaperServer::marker(other))) ||
                   !QFile::copy(folder.filePath(paperJar),folder.filePath(PaperServer::jar(other)))) {app.exit(505);return;}
                VanillaServerControl conflicted(vanillaTest->path());
                if(conflicted.installed() || folder.exists("eula.txt")) {app.exit(505);return;}
                std::fprintf(stderr,"%s %s build %d: official SHA-256, Java patch-only produced %s; same-size corruption and mixed profiles rejected; no EULA or world.\n",
                    qUtf8Printable(paperTitle),qUtf8Printable(version),release->build,qUtf8Printable(QFileInfo(generated.next()).fileName()));
            }
            if(forgeServerUi) {
                QObject::disconnect(&vanillaServer,&VanillaServerControl::changed,&app,nullptr);
                const QDir folder(path);
                QFile meta(folder.filePath("version.json")),inventory(folder.filePath(neoServerUi?"wither-neoforge-server.json":"wither-forge-server.json"));
                if(vanillaServer.loader()!=forgeFamily || !meta.open(QIODevice::ReadOnly) || !inventory.open(QIODevice::ReadOnly) ||
                   vanillaServer.start(false) || vanillaServer.running() || folder.exists("eula.txt")) {app.exit(461);return;}
                const auto version=QJsonDocument::fromJson(meta.readAll()).object();
                const auto files=QJsonDocument::fromJson(inventory.readAll()).object()["files"].toObject();
                ContentTransfer task;QString error;
                if(files.size()<20 || !ForgeServerPrep::verify(path,version,forgeBuild,task,error,forgeFamily)) {
                    std::fprintf(stderr,"%s\n",qUtf8Printable(error));app.exit(462);return;
                }
                const auto relative=neoServerUi?"libraries/net/neoforged/neoforge/"+forgeBuild+"/win_args.txt":
                    "libraries/net/minecraftforge/forge/"+version["id"].toString()+"-"+forgeBuild+"/win_args.txt";
                QFile changed(folder.filePath(relative));
                if(!changed.open(QIODevice::WriteOnly|QIODevice::Append) || changed.write("\n")!=1) {app.exit(463);return;}
                changed.close();
                if(ForgeServerPrep::verify(path,version,forgeBuild,task,error,forgeFamily)) {app.exit(464);return;}
                std::fprintf(stderr,"%s server wizard: %lld files in verified inventory; changed arguments refused; no EULA, launch denied.\n",qUtf8Printable(forgeFamily),static_cast<long long>(files.size()));
            }
            if(fabricServerUi) {
                QObject::disconnect(&vanillaServer,&VanillaServerControl::changed,&app,nullptr);
                const auto jars=QDir(path).filePath("libraries");
                QDirIterator entries(jars,QStringList{"*.jar"},QDir::Files,QDirIterator::Subdirectories);
                int count=0;
                while(entries.hasNext()){entries.next();++count;}
                const QDir folder(path);
                const QString family=quiltServerUi?"Quilt":"Fabric";
                VanillaServerControl reopened(vanillaTest->path());
                if(vanillaServer.loader()!=family || !reopened.installed() || reopened.loader()!=family || count<2 ||
                   !folder.exists("wither-"+family.toLower()+"-server.json") || vanillaServer.mayStartWithoutPrompt() ||
                   vanillaServer.start(false) || vanillaServer.running() || folder.exists("eula.txt")) {app.exit(274);return;}
                if(quiltServerUi) {
                    auto *window=engine.rootObjects().first();
                    auto *eula=window->findChild<QObject *>("serverEulaDialog");
                    auto *cancel=window->findChild<QObject *>("serverEulaCancel");
                    if(!eula || !cancel || !QMetaObject::invokeMethod(window,"requestServerPower") ||
                       !eula->property("visible").toBool() || !QMetaObject::invokeMethod(cancel,"clicked") ||
                       folder.exists("eula.txt") || vanillaServer.running()) {app.exit(388);return;}
                    ContentTransfer task;QString error;
                    const auto live=VanillaPrepare::official();
                    const auto version=args.value("quilt-server-ui-test");
                    const auto profile=FabricProfile::resolve(version,fabricLoader,live.document,task,error,FabricProfile::Side::Server,FabricProfile::Family::Quilt);
                    const auto official=VanillaPrepare::versionMetadata(version,live,task,error);
                    const auto jar=QJsonDocument::fromJson(official).object()["downloads"].toObject()["server"].toObject();
                    qint64 budget=256LL*1024*1024;
                    if(!profile || count!=profile->libraries.size() || !FabricProfile::verify(path,*profile,task,error) ||
                       PackReadiness::check(path,"server.jar",jar["size"].toInteger(-1),jar["sha1"].toString(),budget,task)!=PackReadiness::Match) {
                        std::fprintf(stderr,"%s\n",qUtf8Printable(error));app.exit(389);return;
                    }
                    const auto plan=profile->serverArguments();
                    if(!plan.contains("-Dloader.gameJarPath=server.jar") || plan.contains("-Dfabric.gameJarPath=server.jar") ||
                       plan.value(plan.size()-2)!="org.quiltmc.loader.impl.launch.knot.KnotServer" || plan.last()!="nogui") {app.exit(389);return;}
                    auto probeArgs=plan;
                    probeArgs.insert(plan.size()-2,"--dry-run");
                    auto env=QProcessEnvironment::systemEnvironment();
                    for(const auto &key:QStringList{"JAVA_TOOL_OPTIONS","JDK_JAVA_OPTIONS","_JAVA_OPTIONS","CLASSPATH"}) env.remove(key);
                    QProcess probe;probe.setProcessEnvironment(env);probe.setWorkingDirectory(path);
                    const QDir javaHome(args.value("test-java-home"));
                    probe.start(javaHome.filePath(javaHome.exists("bin/java.exe")?"bin/java.exe":"bin/java"),probeArgs);
                    if(!probe.waitForFinished(20000) || probe.exitStatus()!=QProcess::NormalExit || probe.exitCode()!=0 ||
                       folder.exists("eula.txt") || folder.exists("world") || vanillaServer.running()) {
                        std::fprintf(stderr,"%s\n",probe.readAllStandardError().constData());app.exit(389);return;
                    }
                    QFile changed(folder.filePath(profile->libraries.first().path));
                    if(!changed.open(QIODevice::WriteOnly|QIODevice::Append) || changed.write("x")!=1) {app.exit(389);return;}
                    changed.close();
                    if(FabricProfile::verify(path,*profile,task,error)) {app.exit(389);return;}
                    std::fprintf(stderr,"Quilt KnotServer dry-run passed; altered library refused.\n");
                }
                std::fprintf(stderr,"%s server wizard: %d checked libraries + Mojang server.jar; no EULA, launch denied.\n",qUtf8Printable(family),count);
            }
            app.exit(0);
        });
        QTimer::singleShot(0,&app,[&]{
            if(!QMetaObject::invokeMethod(entry,"openWizard",Q_ARG(QString,serverPackUi?QString("import"):QString("create")))){app.exit(275);return;}
            if(serverLinkUi){
                if(!dialog->setProperty("importSource",1) || !dialog->setProperty("link",args.value("server-modrinth-ui-test")) ||
                   !QMetaObject::invokeMethod(dialog,"submit") || !vanillaServer.busy()) app.exit(520);
                return;
            }
            if(serverPackUi){
                const auto url=QUrl::fromLocalFile(QFileInfo(args.value("server-mrpack-ui-test")).absoluteFilePath());
                if(!dialog->setProperty("serverArchive",url) || !QMetaObject::invokeMethod(dialog,"submit") ||
                   !vanillaServer.busy()) app.exit(511);
                return;
            }
            dialog->setProperty("minecraft",args.value(paperServerUi?paperOption:forgeServerUi?forgeOption:quiltServerUi?"quilt-server-ui-test":fabricServerUi?"fabric-server-ui-test":"vanilla-server-ui-test"));
            if(paperServerUi) {dialog->setProperty("loaderIndex",purpurServerUi?6:foliaServerUi?7:5);dialog->setProperty("buildVersion",paperBuild);}
            if(forgeServerUi) {dialog->setProperty("loaderIndex",neoServerUi?3:2);dialog->setProperty("buildVersion",forgeBuild);}
            if(fabricServerUi) {dialog->setProperty("loaderIndex",quiltServerUi?4:1);dialog->setProperty("buildVersion",fabricLoader);}
            if(!QMetaObject::invokeMethod(dialog,"submit") || !vanillaServer.preparing()) {app.exit(275);return;}
            auto *window=engine.rootObjects().first();
            auto *installs=window->findChild<QObject *>("libraryInstallFooter");
            if(!installs || window->property("serverInstalls").toInt()!=1 ||
               !installs->property("text").toString().contains(QStringLiteral(" · 1"))) {app.exit(277);return;}
            window->setProperty("currentPage",QStringLiteral("library"));
            auto *popup=window->findChild<QObject *>("installationProgressPane");
            if(!popup || !QMetaObject::invokeMethod(popup,"open") || !popup->property("visible").toBool() ||
               window->property("currentPage").toString()!="library" || popup->property("rowCount").toInt()<1) {app.exit(278);return;}
            QMetaObject::invokeMethod(popup,"close");
            std::puts("Server preparation counted in the footer and shown in the installation progress popup.");
        });
        QTimer::singleShot((forgeServerUi || serverPackUi)?330000:150000,&app,[&]{vanillaServer.cancel();app.exit(276);});
        return app.exec();
    }
    if(catalogueLive) {
        QTimer::singleShot(0,&app,[&] {app.exit(ModpackCatalogueUi::run(engine.rootObjects().first(),library,mrpackScope->path(),catalogueDownloads,releaseLive));});
        return app.exec();
    }
    if(mrpackLive) {
        auto *dialog=engine.rootObjects().first()->findChild<QObject *>("packEntry");
        if(!dialog) return 261;
        auto local=QUrl::fromLocalFile(QFileInfo(args.value("mrpack-ui-live-test")).absoluteFilePath());
        auto *root=engine.rootObjects().first();
        auto *page=root->findChild<QObject *>("libraryPage");
        auto *primary=root->findChild<QObject *>("clientPrimaryPackAction");
        QString importedId,gamePath;
        QMap<QString,QByteArray> before;
        const auto snapshot=[](const QString &path) {
            QMap<QString,QByteArray> files;
            QDirIterator entries(path,QDir::Files|QDir::Hidden,QDirIterator::Subdirectories);
            const QDir base(path);
            while(entries.hasNext()) {
                QFile f(entries.next());
                QCryptographicHash hash(QCryptographicHash::Sha256);
                if(files.size()>=3000 || !f.open(QIODevice::ReadOnly) || f.size()>128LL*1024*1024 || !hash.addData(&f))
                    return QMap<QString,QByteArray>{};
                files.insert(base.relativeFilePath(f.fileName()),hash.result());
            }
            return files;
        };
        if(importedRuntimeUi) {
            if(mrpackCacheUi || !page || !primary) return 391;
            QObject::connect(&vanillaClient,&VanillaClientControl::finished,&app,[&](bool ok,int count,int java){
                std::fprintf(stderr,"%s\n",qUtf8Printable(vanillaClient.notice()));
                if(!ok || count<100 || snapshot(gamePath)!=before || !vanillaClient.preparedFiles(importedId) ||
                   vanillaClient.canPrepare(importedId)) {app.exit(392);return;}
                const auto p=library.previewPack(importedId);
                const auto instance=QDir(QFileInfo(gamePath).absolutePath());
                const auto paths=instance.entryList(QStringList{importedFamily.toLower()+"-runtime-*"},QDir::Dirs|QDir::NoDotAndDotDot);
                if(paths.size()!=1) {app.exit(393);return;}
                const auto runtime=instance.filePath(paths.first());
                QString problem;
                ContentTransfer task;
                const auto official=VanillaPrepare::official();
                const auto version=p.value("game").toString(),build=p.value("build").toString();
                const auto raw=VanillaPrepare::versionMetadata(version,official,task,problem);
                if(raw.isEmpty()) {std::fprintf(stderr,"%s\n",qUtf8Printable(problem));app.exit(394);return;}
                std::optional<FabricProfile::Profile> loader;
                std::optional<ForgeClientPrep::Profile> forge;
                if(importedForgeFamily) forge=ForgeClientPrep::resolve(runtime,version,build,task,problem,importedFamily);
                else loader=FabricProfile::resolve(version,build,official.document,task,problem,FabricProfile::Side::Client,
                    importedQuiltUi?FabricProfile::Family::Quilt:FabricProfile::Family::Fabric);
                if(!loader && !forge) {std::fprintf(stderr,"%s\n",qUtf8Printable(problem));app.exit(394);return;}
                const auto memory=p.value("memory").toInt();
                const auto plan=VanillaLaunch::prepare(runtime,version,raw,{args.value("test-java-home")},memory,task,
                    loader?&*loader:nullptr,gamePath,forge?&*forge:nullptr);
                const auto baseClient=QDir(runtime).filePath("versions/"+version+"/"+version+".jar");
                if(!plan.error.isEmpty() || plan.workingDirectory!=gamePath || !plan.game.contains(gamePath) ||
                   plan.jvm.value(0)!=QString("-Xmx%1M").arg(memory) || plan.mainClass!=(forge?forge->mainClass:loader->mainClass) ||
                   (forge && (plan.classpath.contains(baseClient)!=importedNeoUi || memory!=5120 || java!=(importedNeoUi?21:17))) ||
                   !std::all_of(plan.classpath.cbegin(),plan.classpath.cend(),[&](const QString &entry){return entry.startsWith(runtime+"/");}) ||
                   vanillaClient.launch(importedId) || !vanillaClient.runningId().isEmpty()) {
                    std::fprintf(stderr,"%s\n",qUtf8Printable(plan.error));app.exit(395);return;
                }
                if(forge || importedQuiltUi) {
                    QProcess probe;
                    auto probeArgs=plan.jvm;
                    probeArgs.append({"--dry-run",plan.mainClass});
                    probe.setProcessEnvironment(plan.environment);
                    probe.setWorkingDirectory(plan.workingDirectory);
                    probe.start(plan.javaExecutable,probeArgs);
                    if(!probe.waitForFinished(20000) || probe.exitStatus()!=QProcess::NormalExit || probe.exitCode()!=0 ||
                       snapshot(gamePath)!=before) {
                        std::fprintf(stderr,"%s\n",probe.readAllStandardError().constData());app.exit(399);return;
                    }
                }
                std::fprintf(stderr,"Imported %s: %lld unchanged game files; %d runtime files; %lld classpath entries; Java %d, RAM %d MiB; account gate intact.\n",
                    qUtf8Printable(importedFamily),static_cast<long long>(before.size()),count,static_cast<long long>(plan.classpath.size()),java,memory);
                app.exit(0);
            });
        }
        auto report=[](const QString &message){std::fprintf(stderr,"%s\n",message.toUtf8().constData());};
        int importRound=0,coldNonJar=0;
        QElapsedTimer importTime;
        const auto reopen=[&]{
            importTime.restart();
            if(!QMetaObject::invokeMethod(dialog,"showEntry") ||
               !QMetaObject::invokeMethod(dialog,"showArchive",Q_ARG(bool,false)) ||
               !QMetaObject::invokeMethod(dialog,"pickArchive",Q_ARG(QUrl,local))) app.exit(265);
        };
        QObject::connect(&library,&Library::archiveInspected,&app,[&](const QUrl &,const QVariantMap &data,const QString &error){
            if(!error.isEmpty() || data.value("format")!="Modrinth" || data.value("pending").toInt()<1) {report(error);app.exit(262);return;}
            QTimer::singleShot(0,&app,[&]{
                if(!dialog->property("downloadsMrpack").toBool()) {app.exit(262);return;}
                if(mrpackCacheUi && importRound==1) dialog->setProperty("packName",QStringLiteral("Same pack from cache"));
                QMetaObject::invokeMethod(dialog,"submit");
                if(library.sharedImportBusy()) {app.exit(268);return;}
                dialog->setProperty("confirmed",true);
                if(!QMetaObject::invokeMethod(dialog,"submit") || !library.sharedImportBusy()) app.exit(263);
            });
        });
        QObject::connect(&library,&Library::sharedImportFinished,&app,[&](const QString &id,const QString &message){
            report(message);
            if(id.isEmpty() || library.total()!=importRound+1 || !library.verifyInstalledPendingFiles(id)) app.exit(264);
        });
        QObject::connect(&library,&Library::pendingFileFinished,&app,[&](const QString &id,bool ok,const QString &message){
            report(message);
            if(!ok || library.previewPack(id).value("pendingFiles",-1).toInt()!=0) {app.exit(267);return;}
            if(mrpackCacheUi) {
                const auto folder=QDir(library.ensurePackFolder(id)).filePath("game");
                const auto hashes=snapshot(folder);
                const auto requests=mrpackNetwork.load();
                const auto jars=mrpackJarNetwork.load();
                std::fprintf(stderr,"Import %d: files %lld, requests %d (JAR: %d), ms %lld.\n",importRound+1,
                    static_cast<long long>(hashes.size()),requests,jars,static_cast<long long>(importTime.elapsed()));
                if(importRound==1) {
                    app.exit(!hashes.isEmpty() && hashes==before && snapshot(gamePath)==before && jars==0 && requests==coldNonJar ? 0 : 479);
                    return;
                }
                if(hashes.isEmpty() || jars<=0) {app.exit(479);return;}
                coldNonJar=requests-jars;
                before=hashes;
                gamePath=folder;
                ++importRound;
                mrpackNetwork=0;
                mrpackJarNetwork=0;
                mrpackBlockJars=true;
                QTimer::singleShot(0,&app,reopen);
                return;
            }
            if(mrpackUpdateUi) {
                QTimer::singleShot(0,&app,[&,id]{app.exit(ModUpdateLiveUi::run(root,mrpackScope->path(),id));});
                return;
            }
            if(mrpackSelectUi) {
                QTimer::singleShot(0,&app,[&,id]{app.exit(ModLibrarySelectUi::run(root,library,mrpackScope->path(),id,selectionDownloads));});
                return;
            }
            if(!importedRuntimeUi) {app.exit(0);return;}
            if(!importedId.isEmpty()) return;
            importedId=id;
            gamePath=QDir(library.ensurePackFolder(id)).filePath("game");
            if(!QDir(gamePath).mkpath("saves/fixture-world")) {app.exit(396);return;}
            QFile sentinel(QDir(gamePath).filePath("saves/fixture-world/wither-check.txt"));
            if(!sentinel.open(QIODevice::WriteOnly|QIODevice::NewOnly) || sentinel.write("test world")!=10) {app.exit(396);return;}
            sentinel.close();
            before=snapshot(gamePath);
            const auto imported=library.previewPack(id);
            if(imported.value("loader")!=importedFamily ||
               (importedForgeFamily && !library.savePackSettings(id,imported.value("name").toString(),5120))) {app.exit(397);return;}
            if(before.size()<(importedNeoUi?18:importedForgeUi?14:17) || !vanillaClient.canPrepare(id)) {app.exit(397);return;}
            root->setProperty("currentPage",QStringLiteral("library"));
            if(!QMetaObject::invokeMethod(page,"choosePack",Q_ARG(QString,id))) {app.exit(398);return;}
            QTimer::singleShot(100,&app,[&]{
                if(primary->property("text").toString()!=QStringLiteral("Скачать сборку") ||
                   !QMetaObject::invokeMethod(primary,"clicked") || !vanillaClient.busy()) app.exit(398);
            });
        });
        QTimer::singleShot(0,&app,reopen);
        QTimer::singleShot(importedRuntimeUi?720000:240000,&app,[&]{library.cancelSharedImport();if(importedRuntimeUi) vanillaClient.cancel();app.exit(266);});
        return app.exec();
    }
    if (interactive) {
        auto *root = engine.rootObjects().first();
        QObject::connect(&app, &QCoreApplication::aboutToQuit, root, [&prefs, root, guideKey, scope] {
            if (root->property("guideSeen").toBool() && scope.settingsAllowed()) {
                prefs.setValue(guideKey, true);
                prefs.sync();
            }
        });
    }
    const auto call = [](QObject *o, const char *method) { return o && QMetaObject::invokeMethod(o, method); };
    if (args.isSet("capture")) {
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if (!window) return 14;
        if (args.isSet("shot-matrix")) {
            if (library.total()!=2 || args.value("capture").isEmpty()) return 155;
            QTimer::singleShot(200,&app,[&,window]{
                app.exit(VisualMatrix::capture(window,args.value("capture"),args.isSet("shot-catalogue-only")));
            });
            return app.exec();
        }
        const QString key = args.value("page");
        const QStringList serverKeys{"server-overview", "server-console", "server-mods", "server-launch",
                                     "server-world", "server-players", "server-files", "server-backups",
                                     "server-scheduler", "server-logs", "server-settings"};
        const int serverTab = serverKeys.indexOf(key);
        const bool entryPage = key == "server-catalogue" || key == "server-create" || key == "server-import" || key == "server-preparation";
        const bool serverModal = key == "server-setup" || key == "server-first-launch" || key == "server-cover";
        const bool serverPage = serverTab >= 0 || serverModal;
        const bool gameModal = key == "video" || key == "video-running";
        const bool contentShot = key == "content-mods" || key == "content-worlds" || key == "content-catalogue";
        const bool friendsShot = key == "friends" || key == "friends-chat" || key == "friends-requests" || key == "friends-invites" || key == "friends-privacy" || key == "friends-signed-out";
        const bool settingsShot=key.startsWith("launcher-settings");
        const bool journalShot=key.startsWith("journal");
        const bool galleryShot=key.startsWith("gallery");
        const bool progressShot = key.startsWith("achievements");
        const bool profileMatrix = key.startsWith("profile-theme-");
        const bool progressMatrix = key.startsWith("achievements-theme-");
        const bool profileShot = profileMatrix || key == "profile" || key == "profile-signed-out" || key == "profile-accounts" || key == "profile-offline" || key == "profile-skin";
        const bool updateShot = key == "updates-picker" || key == "mod-updates" || key == "updates-release" || key == "updates-confirm";
        const bool packModal = gameModal || contentShot || key == "settings";
        const bool packActionsShot = key == "pack-restore" || key == "pack-restore-empty" || key == "pack-clone" || key == "pack-compare" || key == "pack-remove";
        const bool packEntryShot = key == "create" || key == "pack-scratch" || key == "pack-catalogue" || key == "pack-curse" || key == "pack-queue";
        const bool modal = packModal || key.startsWith("public") || key.startsWith("workshop");
        const bool guideShot = key == "guide-welcome" || key == "guide-library" || key == "guide-messages" || key == "guide-java";
        const bool libraryShot = key == "library-bedrock" || key == "library-horizon" || key == "library-cards" || key == "library-reference";
        if (!entryPage && !serverPage && !modal && !guideShot && !libraryShot && !packEntryShot && !packActionsShot && !updateShot && key != "library" && !friendsShot && !profileShot && !progressShot && !journalShot && !galleryShot && !settingsShot) return 15;
        if (!window->setProperty("currentPage", packModal ? QStringLiteral("library") : (modal || profileShot) ? QStringLiteral("profile") : serverPage ? QStringLiteral("servers") : entryPage ? QStringLiteral("server-catalogue") : friendsShot ? QStringLiteral("friends") : progressShot ? QStringLiteral("achievements") : settingsShot ? QStringLiteral("settings") : journalShot ? QStringLiteral("journals") : galleryShot ? QStringLiteral("screenshots") : (guideShot || libraryShot || packEntryShot || packActionsShot || updateShot) ? QStringLiteral("library") : key)) return 16;
        if (settingsShot) {
            window->resize(key.endsWith("compact")?800:1280,790);
            window->findChild<QObject *>("profileState")->setProperty("account",QString{});
            auto *state=window->findChild<QObject *>("launcherSettingsState");
            auto *view=window->findChild<QObject *>("otherPage");
            if(!state || !view) return 251;
            bool numeric=false;
            const int parsed=key.section('-',-1).toInt(&numeric);
            const int theme=numeric ? std::clamp(parsed,0,4) : 0;
            state->setProperty("initial",QVariantMap{{"winter",false},{"motion",2},{"cadence",0},{"theme",theme}});
            if(key.contains("-about")) view->setProperty("tab",1);
            if(key.endsWith("journal")) QTimer::singleShot(240,&app,[window,call] { call(window->findChild<QObject *>("settingsJournal"),"clicked"); });
            if(key.endsWith("bottom")) QTimer::singleShot(240,&app,[view] {
                auto *scroll=view->property("scroll").value<QObject *>();
                if(scroll) scroll->setProperty("contentY",std::max(0.,scroll->property("contentHeight").toDouble()-scroll->property("height").toDouble()));
            });
        }
        if (journalShot || galleryShot) {
            window->resize(key=="journal-compact"?800:1280,790);
            if (key=="journal-empty" || key=="gallery-empty")
                window->findChild<QObject *>("diagnosticsState")->setProperty("emptyFixture",true);
            if (key=="journal-report" || key=="journal-launcher" || key=="gallery-viewer") QTimer::singleShot(140,&app,[&,window,key] {
                auto *page=diagnosticsPage(window);
                if (!page) { app.exit(18); return; }
                if (key=="journal-report" || key=="journal-launcher") {
                    QMetaObject::invokeMethod(page,"chooseChannel",Q_ARG(int,2));
                    if (key=="journal-report") call(page,"prepareReport");
                } else QMetaObject::invokeMethod(page,"openShot",Q_ARG(QString,QStringLiteral("sunset")));
            });
        }
        if(profileMatrix || progressMatrix) {
            window->setProperty("winterMonth",6);
            window->setProperty("currentTheme",std::clamp(key.section('-',-1).toInt(),0,4));
            window->findChild<QObject *>("profileState")->setProperty("account",QString{});
        }
        if (progressShot) {
            window->resize(key=="achievements-compact"?800:1280,key=="achievements-compact"?640:progressMatrix?790:850);
            if (key=="achievements-offline") {
                auto *account=window->findChild<QObject *>("profileState");
                account->setProperty("account",QString{});
                account->setProperty("offline",true);
            }
            if (key=="achievements-ranks") QTimer::singleShot(120,&app,[window] {
                auto *view=window->findChild<QObject *>("otherPage");
                auto *section=view?view->findChild<QObject *>("previewSection"):nullptr;
                if (auto *page=section?section->property("item").value<QObject *>():nullptr) page->setProperty("group",QStringLiteral("Rank"));
                if (auto *scroll=view?view->property("scroll").value<QObject *>():nullptr) scroll->setProperty("contentY",550);
            });
        }
        if (friendsShot) {
            window->resize(1280,790);
            if (key == "friends-chat" || key == "friends-requests" || key == "friends-invites")
                window->findChild<QObject *>("otherPage")->setProperty("tab",key=="friends-chat"?2:key=="friends-requests"?3:4);
            else if (key=="friends-signed-out")
                window->findChild<QObject *>("profileState")->setProperty("account",QString{});
            else if (key=="friends-privacy") QTimer::singleShot(100,&app,[&,window] {
                auto *center = activeFriends(window);
                if (!center || !QMetaObject::invokeMethod(center,"openAction",Q_ARG(QString,QStringLiteral("privacy")),Q_ARG(QString,QString{}))) app.exit(223);
            });
        }
        if (profileShot) {
            window->resize(1280,790);
            if (key == "profile-signed-out") {
                if (auto *state=window->findChild<QObject *>("profileState")) state->setProperty("account",QString{});
            } else if (key != "profile" && !profileMatrix) {
                QTimer::singleShot(100,&app,[&,window,key] {
                    auto *page = activeProfile(window);
                    const auto kind = key=="profile-accounts"?QStringLiteral("accounts"):key=="profile-offline"?QStringLiteral("local"):QStringLiteral("skin");
                    if (!page || !QMetaObject::invokeMethod(page,"openForm",Q_ARG(QString,kind))) app.exit(209);
                });
            }
        }
        if (updateShot) {
            auto *updates=window->findChild<QObject *>("packUpdates");
            const auto id=QStringLiteral("267aa26e-0057-43cb-bce1-56e7bc6c429b");
            if (!updates || library.previewPack(id).isEmpty() ||
                !QMetaObject::invokeMethod(updates,"showFor",Q_ARG(QString,id))) return 199;
            if (key != "updates-picker") {
                const auto type=key=="updates-release"?QStringLiteral("pack"):QStringLiteral("mods");
                if (!call(updates,"submit") || !QMetaObject::invokeMethod(updates,"beginScan",Q_ARG(QString,type)) ||
                    !call(updates,"finishScan")) return 200;
                if (key=="updates-confirm" && (!call(updates,"selectAll") || !call(updates,"submit"))) return 201;
            }
        }
        if (packActionsShot) {
            const QString mode = key == "pack-restore-empty" ? QStringLiteral("restore") : key.mid(5);
            const auto id = key == "pack-restore-empty" ? QStringLiteral("267aa26e-0057-43cb-bce1-56e7bc6c429b") : QStringLiteral("1585d14c-6351-4f13-a919-5abe61a9ee87");
            auto *page = window->findChild<QObject *>("libraryPage");
            if (!page || library.previewPack(id).isEmpty()) return 151;
            page->setProperty("selectedKey",id);
            if (!QMetaObject::invokeMethod(window,"openPackAction",Q_ARG(QString,mode),Q_ARG(QString,id))) return 152;
            if (key == "pack-compare" && !call(window->findChild<QObject *>("packActions"),"submit")) return 153;
        }
        if (packEntryShot) {
            if (key == "pack-queue") {
                const auto pending = library.addPreviewPack(QStringLiteral("Тестовая сборка A"),"1.21.1","Fabric","0.16.14","Modrinth",true);
                library.addPreviewPack(QStringLiteral("Тестовая сборка B"),"1.21.1","Fabric","0.16.14","",true);
                library.addPreviewPack(QStringLiteral("Тестовая сборка C"),"1.20.1","Forge","47.4.0","",true);
                library.addPreviewPack(QStringLiteral("Тестовая сборка D"),"1.21.1","NeoForge","21.1.168","CurseForge",true);
                library.advancePreview(); library.advancePreview();
                library.cancelPreview(pending);
                library.advancePreview();
            } else {
                auto *entry = window->findChild<QObject *>("packEntry");
                if (!call(entry,"showEntry")) return 106;
                if (key == "pack-scratch" && !call(entry,"chooseCreate")) return 107;
                if (key == "pack-catalogue" && !call(entry,"showCatalogue")) return 108;
                if (key == "pack-curse" && (!QMetaObject::invokeMethod(entry,"showArchive",Q_ARG(bool,true)) ||
                    !QMetaObject::invokeMethod(entry,"pickArchive",Q_ARG(QUrl,QUrl::fromLocalFile("C:/WitherFixture/CurseForge Pack.zip"))))) return 109;
            }
        }
        if (libraryShot) {
            auto *lib = window->findChild<QObject *>("libraryPage");
            if (!lib) return 94;
            const int edition = key == "library-bedrock" ? 1 : key == "library-horizon" ? 2 : 0;
            if (!lib->setProperty("edition", edition)) return 95;
            if (key == "library-reference") {
                window->resize(1280,790);
                window->setProperty("currentTheme",4);
                window->setProperty("winterMonth",11);
                window->setProperty("diskLabel",QStringLiteral("Свободно 257,92 GB"));
                window->findChild<QObject *>("profileState")->setProperty("account",QStringLiteral("Wither_101"));
                auto *progress=window->findChild<QObject *>("progressState");
                progress->setProperty("demoXp",1000);
                progress->setProperty("demoSeconds",1633);
                lib->setProperty("sortMode",2);
            }
            if (key == "library-cards" || key == "library-reference") lib->setProperty("selectedKey", QStringLiteral("471cfec6-dafd-46f8-b1e6-36920b836cf8"));
        }
        if (guideShot) {
            window->resize(1280,790);
            auto *guide = window->findChild<QObject *>("guideOverlay");
            if (!call(window, "openGuide") || !guide) return 74;
            if (key != "guide-welcome") {
                if (!QMetaObject::invokeMethod(window, "enterGuide", Q_ARG(bool, key != "guide-java"))) return 75;
                const int step = key == "guide-messages" ? 9 : key == "guide-java" ? 3 : 2;
                if (!QMetaObject::invokeMethod(guide, "go", Q_ARG(int, step))) return 76;
            }
        }
        if (entryPage) {
            window->resize(1600, 940);
            auto *entry = window->findChild<QObject *>("serverEntry");
            if (!entry) return 54;
            if (key == "server-preparation") {
                entry->setProperty("preparationTitle", QStringLiteral("Fabric 1.21.1"));
                entry->setProperty("progress", 60);
            } else if (key != "server-catalogue") {
                const auto mode = key == "server-create" ? QStringLiteral("create") : QStringLiteral("import");
                if (!QMetaObject::invokeMethod(entry, "openWizard", Q_ARG(QString, mode))) return 55;
            }
        }
        if (serverPage) {
            window->resize(1600, 940);
            auto *page = window->findChild<QObject *>("otherPage");
            if (!page || !page->setProperty("tab", serverModal ? (key == "server-cover" ? 4 : 0) : serverTab)) return 30;
            if (serverModal) {
                const auto label = QStringLiteral("Лесная долина");
                if (key == "server-cover") {
                    auto *picker = window->findChild<QObject *>("serverCoverDialog");
                    if (!picker || !QMetaObject::invokeMethod(picker, "showFor", Q_ARG(QString, QStringLiteral("pines")), Q_ARG(QString, label))) return 65;
                } else {
                    auto *setup = window->findChild<QObject *>("serverSetupDialog");
                    const auto mode = key == "server-setup" ? QStringLiteral("setup") : QStringLiteral("first");
                    if (!setup || !QMetaObject::invokeMethod(setup, "showMode", Q_ARG(QString, mode), Q_ARG(QString, label))) return 66;
                }
            }
        }
        if (modal) {
            window->resize(1280, 868);
            auto *dialog = window->findChild<QObject *>(packModal ? "packDialog" : "profileDialog");
            if (!dialog || !dialog->setProperty("mode", gameModal ? QStringLiteral("game-options") : contentShot ? QStringLiteral("settings") : key.startsWith("workshop") ? QStringLiteral("workshop") : key.startsWith("public") ? QStringLiteral("public") : key)) return 18;
            if (key.startsWith("public")) {
                const auto person=key=="public-private"?QStringLiteral("Lumen"):QStringLiteral("Atlas");
                if (!QMetaObject::invokeMethod(window,"showPreview",Q_ARG(QString,person),Q_ARG(QString,QStringLiteral("public")))) return 18;
            }
            if (key.startsWith("workshop")) {
                const auto candidate=QStringLiteral("pinewood-hollow-background");
                if (key=="workshop-compact") window->resize(800,530);
                if (key=="workshop-confirm" || key=="workshop-compact")
                    QTimer::singleShot(140,&app,[dialog,key,candidate] {
                        dialog->setProperty("slot",2);
                        QMetaObject::invokeMethod(dialog, key=="workshop-confirm"?"requestBuy":"tryOffer",Q_ARG(QString,candidate));
                    });
            }
            if (contentShot) dialog->setProperty("section", key == "content-worlds" ? 4 : 1);
            if (gameModal) {
                dialog->setProperty("optionSection", QStringLiteral("video"));
                dialog->setProperty("running", key == "video-running");
            }
            if (!QMetaObject::invokeMethod(dialog, "open")) return 18;
            if (key == "content-catalogue") {
                QTimer::singleShot(180, &app, [dialog] {
                    if (auto *panel=dialog->findChild<QObject *>("packContentPanel")) QMetaObject::invokeMethod(panel,"openCatalogue");
                });
            }
        }
        if(args.isSet("shot-theme")) {
            bool valid=false;
            const auto idx=args.value("shot-theme").toInt(&valid);
            if(!valid || idx<0 || idx>=5) return 153;
            window->setProperty("currentTheme",idx);
            window->setProperty("winter",false);
            window->setProperty("guideMotion",false);
            if(entryPage || serverPage) {
                if(auto *fixture=window->findChild<QObject *>("serverFixture")) {
                    fixture->setProperty("name",QStringLiteral("Status contrast fixture"));
                    fixture->setProperty("coverId",QStringLiteral("mountains"));
                    fixture->setProperty("coverName",QStringLiteral("Горный закат"));
                }
                if(key=="server-console") {
                    serverConsole.appendProcessLine("[Server thread/INFO] Starting test.",false);
                    serverConsole.appendProcessLine("[Server thread/INFO] Server ready.",false);
                    serverConsole.appendProcessLine("[Server thread/INFO] Waiting for players.",false);
                }
            }
        }
        if(args.isSet("shot-size")) {
            const auto size=QRegularExpression(R"(\A([0-9]{3,4})x([0-9]{3,4})\z)").match(args.value("shot-size"));
            if(!size.hasMatch() || size.captured(1).toInt()>3840 || size.captured(2).toInt()>2160) return 154;
            window->resize(size.captured(1).toInt(),size.captured(2).toInt());
        }
        QTimer::singleShot(1100, &app, [&, window] {
            const auto shot = window->grabWindow();
            app.exit(!shot.isNull() && shot.save(args.value("capture"), "PNG") ? 0 : 17);
        });
    } else if (args.isSet("diagnostics-test")) {
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if (!window) return 103;
        const auto evidence=qEnvironmentVariable("WITHER_ATLAS_LOCAL_TOOLS_DIR");
        QTimer::singleShot(350,&app,[&,window,evidence] {
            if(!evidence.isEmpty() && !QDir().mkpath(evidence)) {app.exit(340);return;}
            app.exit(evidence.isEmpty() ? checkDiagnostics(window,journalReport) : checkAtlasLocalToolsUi(window,evidence));
        });
    } else if (args.isSet("progress-test")) {
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if (!window) return 89;
        QTimer::singleShot(350,&app,[&,window] { app.exit(checkProgress(window)); });
    } else if (args.isSet("workshop-test")) {
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if (!window) return 245;
        QTimer::singleShot(350,&app,[&,window] { app.exit(checkWorkshop(window)); });
    } else if (args.isSet("friends-test")) {
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if (!window) return 225;
        QTimer::singleShot(350,&app,[&,window] { app.exit(checkFriends(window,*updateService)); });
    } else if (args.isSet("profile-test")) {
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if (!window) return 202;
        QTimer::singleShot(350,&app,[&,window] { app.exit(checkProfile(window,skin)); });
    } else if (args.isSet("pack-updates-test")) {
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if (!window || library.total()!=3) return 180;
        QTimer::singleShot(350,&app,[&,window] { app.exit(checkPackUpdates(window)); });
    } else if (args.isSet("pack-content-test")) {
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if (!window) return 159;
        QTimer::singleShot(350,&app,[&,window] {
            app.exit(qEnvironmentVariableIntValue("WITHER_MOD_MAINTENANCE_UI_TEST")==1 ?
                checkModMaintenance(window,library) : checkPackContent(window,library));
        });
    } else if (args.isSet("pack-actions-test")) {
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if (!window || library.total()!=3) return 154;
        QTimer::singleShot(350,&app,[&,window] {
            if(qEnvironmentVariableIntValue("WITHER_DELETE_RESTART_UI_TEST")!=1) {
                app.exit(checkPackActions(window,library));
                return;
            }
            QTemporaryDir lab;
            auto *button=window->findChild<QQuickItem *>("interruptedPackDeletionButton");
            auto *dialog=window->findChild<QObject *>("interruptedPackDeletionDialog");
            if(!lab.isValid() || !button || !dialog || button->isVisible()) {app.exit(231);return;}
            const auto stage=lab.filePath("instances/.wither-delete-QA0123");
            if(!QDir().mkpath(stage+"/item-0/saves")) {app.exit(232);return;}
            const auto marker=stage+"/item-0/saves/test.dat";
            QFile world(marker);
            if(!world.open(QIODevice::WriteOnly|QIODevice::NewOnly) || world.write("world")!=5) {app.exit(232);return;}
            world.close();
            if(!library.setOwnedPath(lab.filePath("pack-catalog.json"))) {app.exit(233);return;}
            window->resize(800,530);
            const auto settle=[](int ms){QEventLoop loop; QTimer::singleShot(ms,&loop,&QEventLoop::quit);loop.exec();};
            settle(250);
            const auto pos=button->mapToScene(QPointF(0,0));
            if(!button->isVisible() || pos.x()<0 || pos.x()+button->width()>window->width() ||
               pos.y()<0 || pos.y()+button->height()>window->height() || !call(button,"clicked")) {app.exit(234);return;}
            settle(250);
            auto *paths=dialog->findChild<QObject *>("interruptedPackDeletionPaths");
            if(!paths || !dialog->property("visible").toBool() ||
               paths->property("text").toString()!=QDir::toNativeSeparators(stage) ||
               !paths->property("readOnly").toBool() || !QFileInfo::exists(marker) ||
               library.retryStagedPackDeletion() || !call(dialog,"close")) {app.exit(235);return;}
            if(!library.setOwnedPath(lab.filePath("other/pack-catalog.json")) || button->isVisible() ||
               !QFileInfo::exists(marker)) {app.exit(236);return;}
            std::puts("Unfinished deletion UI: visible action, exact path, no deletion, isolated profiles.");
            app.exit(0);
        });
    } else if (args.isSet("pack-test")) {
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if (!window || library.total()!=3) return 106;
        QTimer::singleShot(350,&app,[&,window] { app.exit(checkPackPreview(window,library)); });
    } else if (args.isSet("library-test")) {
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if (!window || library.count() != 3 || library.total() != 3) return 96;
        QTimer::singleShot(350,&app,[&,window] {
            auto *page = window->findChild<QObject *>("libraryPage");
            auto *search = window->findChild<QObject *>("librarySearch");
            auto *sort = window->findChild<QObject *>("librarySort");
            auto *count = window->findChild<QObject *>("libraryCount");
            const auto visual = [](auto &self,QQuickItem *item,const char *name) -> QQuickItem * {
                if (!item || !item->isVisible()) return nullptr;
                if (item->objectName() == QLatin1String(name)) return item;
                for (auto *child : item->childItems()) if (auto *found = self(self,child,name)) return found;
                return nullptr;
            };
            const auto click = [&](const char *name) { return call(visual(visual,window->contentItem(),name),"clicked"); };
            const auto wait = [](int ms) { QEventLoop loop; QTimer::singleShot(ms,&loop,&QEventLoop::quit); loop.exec(); };
            const auto firstName = [&library] { return library.data(library.index(0),Library::Name).toString(); };
            if(qEnvironmentVariableIntValue("WITHER_CARD_ACTIONS_TEST")==1) {
                if(!page || !library.fixtureMode()) {app.exit(270);return;}
                auto *viewport=qobject_cast<QQuickItem *>(page);
                const auto name=QStringLiteral("Card QA ОченьДлинноеНазваниеБезПробеловForKeyboardFocusAndClickableActions");
                const auto id=library.addPreviewPack(name,"1.21.1","Fabric","0.16.14",{},false);
                const auto mouse=[&](QQuickItem *target){
                    if(!target || !target->isEnabled() || !target->isVisible()) return false;
                    const auto point=target->mapToScene(target->boundingRect().center());
                    if(!QRectF(QPointF(),QSizeF(window->size())).contains(point)) return false;
                    for(auto *p=target->parentItem();p;p=p->parentItem())
                        if(p->clip() && !p->contains(p->mapFromScene(point))) return false;
                    static int stamp=1000000; stamp+=650;
                    const auto global=QPointF(window->mapToGlobal(point.toPoint()));
                    qt_handleMouseEvent(window,point,global,Qt::NoButton,Qt::NoButton,QEvent::MouseMove,Qt::NoModifier,++stamp);
                    qt_handleMouseEvent(window,point,global,Qt::LeftButton,Qt::LeftButton,QEvent::MouseButtonPress,Qt::NoModifier,++stamp);
                    qt_handleMouseEvent(window,point,global,Qt::NoButton,Qt::LeftButton,QEvent::MouseButtonRelease,Qt::NoModifier,++stamp);
                    return true;
                };
                const auto pack=[&](const QString &key){return library.previewPack(key);};
                const auto finish=[&]{
                    for(int i=0;i<3;++i) library.advancePreview();
                    if(pack(id).value("stage").toInt()!=0 || pack(id).value("prepared").toBool() ||
                       !library.preparePreview(id)) return false;
                    for(int i=0;i<8;++i) library.advancePreview();
                    return true;
                };
                const int result=id.isEmpty() ? 271 : InterfaceMotionUi::packCards(window,viewport,id,name,mouse,pack,finish);
                if(result) std::fprintf(stderr,"Library card check %d failed.\n",result);
                app.exit(result);return;
            }
            // Exercise virtualization using only the in-memory library fixture.
            if (qEnvironmentVariableIntValue("WITHER_LIBRARY_STRESS_TEST")==1) {
                if(!page || !search || !sort || !library.fixtureMode()) {app.exit(182);return;}
                auto *viewport=qobject_cast<QQuickItem *>(page);
                if(!viewport) {app.exit(182);return;}
                const auto title=[](int i) {
                    if(i==251) return QStringLiteral("Atlas QA pack 251 - ALongUnbrokenPackNameThatDoesNotFitInTwoCardRows");
                    return QStringLiteral("Atlas QA pack %1").arg(i,3,10,QChar('0'));
                };
                constexpr int records=256;
                for(int i=0;i<records-3;++i) {
                    const auto id=library.addPreviewPack(title(i),i%2?"1.21.1":"1.20.1",
                        i%3?"Fabric":"Vanilla",i%3?"0.16.14":"",{},false);
                    if(id.isEmpty()) {app.exit(183);return;}
                }
                if(library.total()!=records || library.count()!=records) {app.exit(183);return;}
                if(qEnvironmentVariableIntValue("WITHER_WORKSPACE_STRESS_TEST")==1) {
                    const auto mouse=[&](const char *name){
                        auto *target=visual(visual,window->contentItem(),name);
                        if(!target || !target->isEnabled()) return false;
                        const auto point=target->mapToScene(target->boundingRect().center());
                        if(!QRectF(QPointF(),QSizeF(window->size())).contains(point)) return false;
                        for(auto *p=target->parentItem();p;p=p->parentItem())
                            if(p->clip() && !p->contains(p->mapFromScene(point))) return false;
                        const auto global=QPointF(window->mapToGlobal(point.toPoint()));
                        static int stamp=1000000; stamp+=650;
                        qt_handleMouseEvent(window,point,global,Qt::NoButton,Qt::NoButton,QEvent::MouseMove,Qt::NoModifier,++stamp);
                        qt_handleMouseEvent(window,point,global,Qt::LeftButton,Qt::LeftButton,QEvent::MouseButtonPress,Qt::NoModifier,++stamp);
                        qt_handleMouseEvent(window,point,global,Qt::NoButton,Qt::LeftButton,QEvent::MouseButtonRelease,Qt::NoModifier,++stamp);
                        return true;
                    };
                    const int result=InterfaceMotionUi::denseWorkspace(window,page,mouse,
                        qEnvironmentVariable("WITHER_WORKSPACE_STRESS_EVIDENCE"));
                    if(result) std::fprintf(stderr,"Dense workspace check %d failed.\n",result);
                    app.exit(result);return;
                }
                const auto activeCards=[](auto &self,QQuickItem *item)->int {
                    if(!item) return 0;
                    int count=item->objectName()==QStringLiteral("libraryPackCardSurface");
                    for(auto *child:item->childItems()) count+=self(self,child);
                    return count;
                };
                const bool measure=qEnvironmentVariableIntValue("WITHER_LIBRARY_BENCHMARK")==1;
                if(measure) {
                    window->resize(1180,720);
                    wait(400);
                    struct FrameTrace {
                        QElapsedTimer clock;
                        std::mutex lock;
                        QList<double> frames;
                        bool collecting=false;
                        void push() {
                            const std::lock_guard guard(lock);
                            if(collecting) frames.append(clock.nsecsElapsed()/1.0e6);
                        }
                    };
                    const auto trace=std::make_shared<FrameTrace>();
                    const auto capture=QObject::connect(window,&QQuickWindow::frameSwapped,window,
                        [trace] {trace->push();},Qt::DirectConnection);
                    const auto reset=[&] {
                        const std::lock_guard guard(trace->lock);
                        trace->frames.clear(); trace->clock.start(); trace->collecting=true;
                    };
                    const auto finish=[&] {
                        const std::lock_guard guard(trace->lock);
                        trace->collecting=false; return trace->frames;
                    };
                    const auto percentile=[](QList<double> values,double part) {
                        if(values.isEmpty()) return 0.0;
                        std::sort(values.begin(),values.end());
                        return values.at(qBound<qsizetype>(0,qsizetype(std::ceil(values.size()*part))-1,values.size()-1));
                    };
                    const auto output=qEnvironmentVariable("WITHER_LIBRARY_BENCHMARK_DIR");
                    std::fprintf(stdout,"Library benchmark: records=%d size=%dx%d dpr=%.2f platform=%s graphicsApi=%d\n",
                        records,window->width(),window->height(),window->devicePixelRatio(),
                        qPrintable(QGuiApplication::platformName()),int(window->rendererInterface()->graphicsApi()));
                    int stamp=100000;
                    bool sampleOk=true;
                    for(const int round:{1,2,3}) for(const auto mode:{"libraryListMode","libraryGridMode","libraryDenseMode"}) {
                        auto *target=visual(visual,window->contentItem(),mode);
                        if(!target) {sampleOk=false;break;}
                        const auto pt=target->mapToScene(target->boundingRect().center());
                        const auto gp=QPointF(window->mapToGlobal(pt.toPoint()));
                        stamp+=600;
                        qt_handleMouseEvent(window,pt,gp,Qt::NoButton,Qt::NoButton,QEvent::MouseMove,Qt::NoModifier,++stamp);
                        wait(80);
                        reset();
                        qt_handleMouseEvent(window,pt,gp,Qt::LeftButton,Qt::LeftButton,QEvent::MouseButtonPress,Qt::NoModifier,++stamp);
                        qt_handleMouseEvent(window,pt,gp,Qt::NoButton,Qt::LeftButton,QEvent::MouseButtonRelease,Qt::NoModifier,++stamp);
                        const auto dispatch=trace->clock.nsecsElapsed()/1.0e6;
                        wait(350);
                        const auto clickFrames=finish();
                        QMetaObject::invokeMethod(page,"positionViewAtBeginning");
                        wait(170);
                        const auto before=page->property("contentY").toReal();
                        reset();
                        const bool flick=QMetaObject::invokeMethod(page,"flick",Q_ARG(qreal,0),Q_ARG(qreal,-2800));
                        wait(550);
                        const auto scroll=finish();
                        const auto distance=page->property("contentY").toReal()-before;
                        QList<double> gaps;
                        for(qsizetype i=1;i<scroll.size();++i) gaps.append(scroll.at(i)-scroll.at(i-1));
                        std::fprintf(stdout,"round=%d mode=%s dispatch_ms=%.2f first_swap_ms=%.2f scroll_px=%.1f swaps=%lld gap_p50_ms=%.2f gap_p95_ms=%.2f gap_max_ms=%.2f\n",
                            round,mode,dispatch,clickFrames.value(0),distance,static_cast<long long>(scroll.size()),
                            percentile(gaps,.5),percentile(gaps,.95),percentile(gaps,1));
                        if(!flick || distance<80 || scroll.size()<6 || clickFrames.isEmpty()) sampleOk=false;
                        QMetaObject::invokeMethod(page,"cancelFlick");
                        QMetaObject::invokeMethod(page,"positionViewAtBeginning");
                        wait(220);
                    }
                    QObject::disconnect(capture);
                    if(!sampleOk) {app.exit(194);return;}
                    if(!output.isEmpty()) {
                        if(!QDir().mkpath(output) || !window->grabWindow().save(QDir(output).filePath("library-256.png"))) {
                            app.exit(195);return;
                        }
                    }
                }
                int highest=0;
                for(const QSize size:{QSize(800,530),QSize(1180,720)}) {
                    window->resize(size);
                    wait(100);
                    for(const char *mode:{"libraryDenseMode","libraryGridMode","libraryListMode"}) {
                        if(!click(mode)) {app.exit(184);return;}
                        wait(120);
                        for(const char *move:{"positionViewAtBeginning","positionViewAtEnd","positionViewAtBeginning"}) {
                            if(!QMetaObject::invokeMethod(page,move)) {app.exit(185);return;}
                            wait(150);
                            const auto y=page->property("contentY").toReal();
                            const auto origin=page->property("originY").toReal();
                            const auto count=activeCards(activeCards,viewport);
                            highest=std::max(highest,count);
                            if(count<=0 || count>=80 ||
                               (QByteArrayView(move)=="positionViewAtEnd" && y<origin+1000) ||
                               (QByteArrayView(move)=="positionViewAtBeginning" && y>origin+2)) {
                                std::fprintf(stderr,"Library stress %s %dx%d %s y=%g origin=%g retained=%d\n",
                                    mode,size.width(),size.height(),move,y,origin,count);
                                app.exit(186);return;
                            }
                        }
                        search->setProperty("text",title(251));
                        wait(100);
                        if(library.count()!=1 || firstName()!=title(251) ||
                           !visual(visual,viewport,"libraryPackCardTitle")) {app.exit(187);return;}
                        if(size.width()==800 && QByteArrayView(mode)=="libraryDenseMode") {
                            const auto findTitle=[&](auto &self,QQuickItem *item)->QQuickItem * {
                                if(!item || !item->isVisible()) return nullptr;
                                if(item->objectName()==QStringLiteral("libraryPackCardTitle") &&
                                   item->property("text").toString()==title(251)) return item;
                                for(auto *child:item->childItems()) if(auto *result=self(self,child)) return result;
                                return nullptr;
                            };
                            auto *label=findTitle(findTitle,viewport);
                            auto *card=label;
                            while(card && card->objectName()!=QStringLiteral("libraryPackCardSurface")) card=card->parentItem();
                            auto *hint=card ? card->property("fullTitleHint").value<QObject *>() : nullptr;
                            if(!card || !hint || !label || label->property("lineCount").toInt()<2) {
                                std::fprintf(stderr,"Expected two lines: card=%d hint=%d label=%d lines=%d.\n",
                                    bool(card),bool(hint),bool(label),label?label->property("lineCount").toInt():0);
                                app.exit(189);return;
                            }
                            card->forceActiveFocus(Qt::TabFocusReason);
                            wait(600);
                            if(!card->hasActiveFocus() || !hint->property("visible").toBool() ||
                               hint->property("text").toString()!=title(251)) {
                                std::fprintf(stderr,"Full card title unavailable on keyboard focus.\n");
                                app.exit(190);return;
                            }
                        }
                        search->setProperty("text",QString{});
                        wait(100);
                        if(library.count()!=records || library.total()!=records) {app.exit(188);return;}
                    }
                }
                std::fprintf(stdout,"Library stress: %d fixture records, %d peak retained card delegates, all three layouts, two sizes; search and full-range scrolling.\n",
                             records,highest);
                app.exit(0);return;
            }
            if (!page || !search || !sort || !count || !click("libraryFilter1") || library.count() != 2 ||
                !click("libraryFilter2") || library.count() != 1 || !firstName().contains(QStringLiteral("Forge")) ||
                !click("libraryFilter0") || library.count() != 3) { std::fprintf(stderr,"Library filter or test fixture mismatch, count=%d\n",library.count()); app.exit(97); return; }
            page->setProperty("selectedKey",QStringLiteral("1585d14c-6351-4f13-a919-5abe61a9ee87"));
            if (!QMetaObject::invokeMethod(sort,"activated",Q_ARG(int,1)) || !firstName().contains(QStringLiteral("Fabric")) ||
                page->property("selectedKey").toString().isEmpty() ||
                !QMetaObject::invokeMethod(sort,"activated",Q_ARG(int,2)) || !firstName().contains(QStringLiteral("Vanilla"))) { std::fprintf(stderr,"Library sorting or selection mismatch, first=%s\n",qPrintable(firstName())); app.exit(98); return; }
            search->setProperty("text",QStringLiteral("absent-fixture"));
            if (library.count() || library.total() != 3 || !page->property("selectedKey").toString().isEmpty()) { std::fprintf(stderr,"Library search did not clear selection\n"); app.exit(99); return; }
            auto *empty = window->findChild<QObject *>("libraryEmpty");
            if (!empty || !empty->property("visible").toBool()) { app.exit(100); return; }
            if (!click("libraryContinueButton") || library.count() != 3 || page->property("selectedKey").toString() != QStringLiteral("267aa26e-0057-43cb-bce1-56e7bc6c429b")) { app.exit(124); return; }
            for (const int width : {800, 1180}) {
                window->resize(width, width == 800 ? 530 : 730);
                wait(60);
                const auto *footerProfile = visual(visual,window->contentItem(),"footerOpenAchievements");
                if (!footerProfile) {std::fprintf(stderr,"Library footer profile fixture is not visible.\n"); app.exit(125); return;}
                qreal lastRight=0;
                for (const char *name : {"footerRunningServers","libraryInstallFooter","footerDiskSpace","footerApi"}) {
                    const auto *item=visual(visual,window->contentItem(),name);
                    // The running-server counter is intentionally absent when there are no profiles.
                    if(!item && QByteArrayView(name)=="footerRunningServers") continue;
                    const auto rect=item?item->mapRectToScene(item->boundingRect()):QRectF{};
                    if(!item || rect.width()<16 || rect.left()<lastRight-.5 || rect.right()>window->width()-.5) {
                        std::fprintf(stderr,"Footer overflow: %s in %dx%d scale %.2f (%.1f..%.1f)\n",
                                     name,window->width(),window->height(),double(window->devicePixelRatio()),rect.left(),rect.right());
                        app.exit(125); return;
                    }
                    lastRight=rect.right();
                }
                auto *notice=visual(visual,window->contentItem(),"launcherFooterNotice");
                // The live notice is ordinarily hidden with an empty value. Use
                // the same Label with two isolated transfer-status messages.
                if(!notice) notice=window->findChild<QQuickItem *>("launcherFooterNotice");
                const auto *xp=visual(visual,window->contentItem(),"footerXpLabel");
                const auto *right=visual(visual,window->contentItem(),"footerApi");
                const bool fixtureNotice=notice && xp && right &&
                    xp->property("text").toString().contains(QStringLiteral(" XP"));
                if(!fixtureNotice) {app.exit(125);return;}
                for(const auto &message:{QStringLiteral("Сборка 1 из 2: копируется тестовая сборка Minecraft со всеми файлами"),
                                          QStringLiteral("Копирование отменено. Уже установленные сборки не изменены.")}) {
                    if(!notice->setProperty("text",message)) {app.exit(125);return;}
                    wait(50);
                    const auto noticeRect=notice->mapRectToScene(notice->boundingRect());
                    const auto xpRect=xp->mapRectToScene(xp->boundingRect());
                    const auto apiRect=right->mapRectToScene(right->boundingRect());
                    if(!notice->isVisible() || noticeRect.left() - xpRect.right() < 9.5 ||
                       noticeRect.width() < 30 || noticeRect.right() > apiRect.left() ||
                       apiRect.right()>window->width()-.5) {
                        std::fprintf(stderr,"Long footer notice spacing or truncation failed in %dx%d scale=%.2f: gap %.1f notice %.1f API %.1f.\n",
                                    window->width(),window->height(),double(window->devicePixelRatio()),
                                    noticeRect.left()-xpRect.right(),noticeRect.width(),apiRect.right());
                        app.exit(125);return;
                    }
                }
                notice->setProperty("text",QString{});
                std::fprintf(stderr,"Library footer with long notices remains visible at %dx%d scale %.2f (right edge %.1f).\n",
                             window->width(),window->height(),double(window->devicePixelRatio()),lastRight);
            }
            auto *rift = window->findChild<QObject *>("editionMotion");
            if (!rift || rift->property("duration").toInt()!=680 || !window->setProperty("guideMotion",true)) { app.exit(110); return; }
            const auto until = [&](auto predicate,int limit) {
                for (int i=0;i<limit && !predicate();i+=10) wait(10);
                return predicate();
            };
            const auto atEdition = [&](int edition) { return !rift->property("pending").toBool() && page->property("edition").toInt()==edition; };
            const int sizes[] = {800,920,1100,1280,1480};
            const int columnCounts[] = {3,3,4,4,4};
#ifdef Q_OS_WIN
            constexpr int editionCount=3;
#else
            constexpr int editionCount=1;
#endif
            const auto editionList=page->property("editions").value<QJSValue>().toVariant().toList();
            if(editionList.size()!=editionCount || editionList.first().toString()!=QLatin1String("Java")) {
                app.exit(114); return;
            }
            const auto polish = [](auto &self, QQuickItem *item) -> void {
                if (!item || !item->isVisible()) return;
                item->ensurePolished();
                for (auto *child : item->childItems()) self(self,child);
            };
            for (int theme=0;theme<5;++theme) {
                window->setProperty("currentTheme",theme);
                window->resize(sizes[theme],790);
                for (int edition=0;edition<editionCount;++edition) {
                    const QByteArray id = QByteArray("libraryEdition")+QByteArray::number(edition);
                    if ((editionCount>1 && !click(id.constData())) || !until([&] { return atEdition(edition); },400)) { app.exit(101); return; }
                    if (edition==1 && (!rift->property("running").toBool() || rift->property("snapshotPixels").toDouble()<=0 ||
                        rift->property("snapshotPixels").toDouble()>1500000 || rift->property("originY").toDouble()<0 ||
                        rift->property("bodyTop").toDouble()<=rift->property("originY").toDouble())) {
                        std::fprintf(stderr,"Edition portal did not capture the body below the live selector (theme %d).\\n",theme); app.exit(111); return;
                    }
                    wait(35);
                    polish(polish,window->contentItem());
                    wait(35);
                    auto *heading = window->findChild<QQuickItem *>("libraryEditionHeading");
                    auto *mark = window->findChild<QQuickItem *>("libraryEditionMark");
                    auto *banner = window->findChild<QQuickItem *>("libraryBanner");
                    const auto *shelf = visual(visual,window->contentItem(),"atlasLibraryToolbar");
                    const bool nonOverlap = edition==0 ? (!banner || !banner->isVisible()) && shelf && shelf->height()>0 :
                        heading && mark && banner && banner->isVisible() &&
                        heading->mapToItem(banner,QPointF(heading->width(),0)).x() <= mark->mapToItem(banner,QPointF{}).x()+1 &&
                        QRectF(0,0,banner->width(),banner->height()).contains(mark->mapRectToItem(banner,mark->boundingRect()));
                    if (!nonOverlap || page->property("columns").toInt()!=columnCounts[theme]) {
                        std::fprintf(stderr,"Library geometry theme %d edition %d columns %d window %d: mark inside=%d\n",
                                     theme,edition,page->property("columns").toInt(),window->width(),nonOverlap);
                        app.exit(102); return;
                    }
                    if (search->property("visible").toBool() != (edition==0)) { app.exit(103); return; }
                }
            }
            if (editionCount>1 && (!click("libraryEdition0") || !until([&] { return atEdition(0); },400) ||
                !click("libraryEdition1") || !click("libraryEdition2") || !until([&] { return atEdition(2); },400) ||
                !rift->property("reusedFrame").toBool())) { app.exit(104); return; }
            window->setProperty("guideMotion",false);
            if ((editionCount>1 && !click("libraryEdition0")) || !atEdition(0) || rift->property("running").toBool() ||
                rift->property("snapshotPixels").toDouble()!=0) { app.exit(112); return; }
            wait(65); polish(polish,window->contentItem());
            for (const auto name:{"NewInstance","libraryOpenUpdates"}) {
                auto *button=visual(visual,window->contentItem(),name);
                auto *group=button?button->findChild<QQuickItem *>("libraryActionContents"):nullptr;
                if(!group || std::abs(group->mapToItem(button,QPointF(group->width()/2,group->height()/2)).x()-button->width()/2)>1.1) {
                    app.exit(113);return;
                }
            }
            auto *gear = visual(visual,window->contentItem(),"atlasPackSettings");
            if(!gear) gear=visual(visual,window->contentItem(),"libraryPackSettings");
            auto *dialog = window->findChild<QObject *>("packDialog");
            if (!gear || !call(gear,"clicked") || !dialog || !until([&]{
                return dialog->property("visible").toBool() && dialog->property("mode").toString()==QLatin1String("settings") &&
                       !dialog->property("packName").toString().isEmpty();
            },900)) {
                app.exit(105); return;
            }
            std::fprintf(stderr,"%d theme/edition combinations; five widths; sort/filter/search, stable selection and card settings.\n",5*editionCount);
            app.exit(0);
        });
    } else if (args.isSet("launcher-settings-test") && qEnvironmentVariableIsSet("WITHER_ATLAS_SETTINGS_CHECK_DIR")) {
        auto *window=qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if(!window) return 270;
        const QDir output(qEnvironmentVariable("WITHER_ATLAS_SETTINGS_CHECK_DIR"));
        QTimer::singleShot(160,&app,[&,window,output] {
            using InterfaceMotionUi::visual; using InterfaceMotionUi::wait; using InterfaceMotionUi::settle;
            auto *state=window->findChild<QObject *>("launcherSettingsState");
            auto *view=window->findChild<QObject *>("otherPage");
            const auto click=[&](const char *id,bool scroll=false) {
                auto *target=visual(window->contentItem(),QString::fromLatin1(id));
                if(!target || !target->isEnabled() || target->width()<1 || target->height()<1) return false;
                if(scroll&&view) {
                    auto *flick=qobject_cast<QQuickItem *>(view->property("scroll").value<QObject *>());
                    if(!flick) return false;
                    const auto y=target->mapToScene(target->boundingRect().center()).y()
                          -flick->mapToScene(QPointF(0,flick->height()*.45)).y();
                    const auto max=std::max(0.,flick->property("contentHeight").toDouble()-flick->height());
                    if(!flick->setProperty("contentY",std::clamp(flick->property("contentY").toDouble()+y,0.,max))) return false;
                    wait(120);
                }
                const auto point=target->mapToScene(target->boundingRect().center());
                if(!QRectF(QPointF(),QSizeF(window->size())).contains(point)) return false;
                for(auto *p=target->parentItem();p;p=p->parentItem())
                    if(p->clip() && !p->contains(p->mapFromScene(point))) return false;
                const auto global=QPointF(window->mapToGlobal(point.toPoint()));
                static int timestamp=16000; timestamp+=240;
                qt_handleMouseEvent(window,point,global,Qt::NoButton,Qt::NoButton,QEvent::MouseMove,Qt::NoModifier,++timestamp);
                qt_handleMouseEvent(window,point,global,Qt::LeftButton,Qt::LeftButton,QEvent::MouseButtonPress,Qt::NoModifier,++timestamp);
                qt_handleMouseEvent(window,point,global,Qt::NoButton,Qt::LeftButton,QEvent::MouseButtonRelease,Qt::NoModifier,++timestamp);
                return true;
            };
            const auto press=[&](int code) {
                QKeyEvent a(QEvent::KeyPress,code,Qt::NoModifier), b(QEvent::KeyRelease,code,Qt::NoModifier);
                QCoreApplication::sendEvent(window,&a); QCoreApplication::sendEvent(window,&b); wait(70);
            };
            const auto choose=[&](const char *id,int index) {
                if(!click(id,true)) return false;
                wait(160); press(Qt::Key_Home); for(int i=0;i<index;++i) press(Qt::Key_Down); press(Qt::Key_Return);
                return true;
            };
            const auto liveLanguage=[&]{
                return state->property("committed").value<QJSValue>().property("language").toInt();
            };
            const auto writeShot=[&](const char *name) {
                auto *flick=view->property("scroll").value<QObject *>();
                if(!flick || !flick->setProperty("contentY",0)) return false;
                wait(160);
                const auto shot=window->grabWindow();
                return !shot.isNull() && shot.save(output.filePath(QString::fromLatin1(name)+".png"));
            };
            if(!state || !view || !window->setProperty("currentPage","library")) {app.exit(271);return;}
            window->resize(950,640);
            wait(250);
            if(!click("workspaceNav-settings") || !settle([&]{return window->property("currentPage")=="settings";})) {app.exit(272);return;}
            wait(350);
            if(liveLanguage()!=0 || !writeShot("settings-ru-950")) {app.exit(273);return;}
            if(!choose("settingsTheme",3) || !choose("settingsLanguage",1) ||
                liveLanguage()!=0 || window->property("currentTheme").toInt()!=0 || !state->property("dirty").toBool()) {
                app.exit(274);return;
            }
            if(!click("settingsSave",true) || !settle([&]{return liveLanguage()==1 && window->property("currentTheme").toInt()==3;})) {
                app.exit(275);return;
            }
            if(!writeShot("settings-en-tide-950") || !click("settingsAboutTab",true) ||
                !settle([&]{return view->property("tab").toInt()==1;}) || !writeShot("settings-about-en-950") ||
                !click("settingsGeneralTab",true) || !settle([&]{return view->property("tab").toInt()==0;})) {app.exit(276);return;}
            for(const auto size:{QSize(800,530),QSize(1200,800)}) {
                window->resize(size); wait(170);
                auto *root=view->property("scroll").value<QObject *>();
                if(root) root->setProperty("contentY",0);
                wait(90);
                for(const auto id:{"settingsGeneralTab","settingsAboutTab","settingsSave","settingsReset","settingsMemoryPanel"}) {
                    auto *item=visual(window->contentItem(),QString::fromLatin1(id));
                    if(!item) {app.exit(277);return;}
                    const auto r=item->mapRectToScene(item->boundingRect());
                    if(r.left()<-.5 || r.right()>window->width()+.5) {app.exit(277);return;}
                }
            }
            window->resize(950,640); wait(160);
            if(!choose("settingsTheme",0) || !choose("settingsLanguage",0) ||
               !state->property("dirty").toBool() || !click("workspaceNav-library")) {app.exit(278);return;}
            wait(200);
            if(!click("settingsStay") || window->property("currentPage")!="settings" || !state->property("dirty").toBool() ||
               !click("workspaceNav-library")) {app.exit(279);return;}
            wait(200);
            if(!click("settingsDiscardLeave") || !settle([&]{return window->property("currentPage")=="library";}) ||
               state->property("dirty").toBool() || liveLanguage()!=1 || window->property("currentTheme").toInt()!=3) {app.exit(280);return;}
            std::fprintf(stderr,"Atlas global Settings: RU/EN, disposable Save, Stay, Discard, narrow/wide, two palettes, About; no updater action.\n");
            app.exit(0);
        });

    } else if (args.isSet("launcher-settings-test")) {
        auto *window=qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if(!window) return 251;
        window->setProperty("currentPage",QStringLiteral("settings"));
        QTimer::singleShot(350,&app,[&,window] {
            auto child=[&](const char *name){return window->findChild<QObject *>(name);};
            auto *p=child("launcherSettingsState"), *save=child("settingsSave"), *reset=child("settingsReset");
            auto write=[&](const QString &field,const QVariant &value) { return p && QMetaObject::invokeMethod(p,"write",Q_ARG(QString,field),Q_ARG(QVariant,value)); };
            const auto initial=p?p->property("committed").value<QJSValue>().toVariant().toMap():QVariantMap{};
            if(!initial.value("prepare").toBool() || initial.value("updates").toInt()!=2 ||
               initial.value("discord").toInt()!=2 || !initial.value("links").toBool()) {app.exit(250);return;}
            // Simulate a 16 GiB Mac carrying previously saved 32 GiB settings.
            auto *packDialog=child("packDialog");
            if(!p || !packDialog || !p->setProperty("limit",12*1024) ||
               !p->setProperty("initial",QVariantMap{{"memoryMode",1},{"memory",QStringLiteral("32")}}) ||
               p->property("amount").toInt()!=12*1024 || p->property("dirty").toBool() ||
               !packDialog->setProperty("safeRamLimit",12*1024) ||
               !QMetaObject::invokeMethod(packDialog,"draftMemory",Q_ARG(int,32768)) ||
               packDialog->property("proposedMiB").toInt()!=12*1024 ||
               !packDialog->setProperty("memoryEntry",QStringLiteral("32")) ||
               packDialog->property("proposedMiB").toInt()!=0 ||
               !p->setProperty("initial",QVariantMap{}) || !p->setProperty("limit",32768)) {app.exit(267);return;}
            if(!p || !save || !reset || save->property("enabled").toBool() || !call(child("settingsMemoryCustom"),"clicked") ||
               !write("memory",QStringLiteral("0.3")) || !p->property("invalid").toBool() || save->property("enabled").toBool() || !reset->property("enabled").toBool()) {app.exit(252);return;}
            if(!p->setProperty("limit",27*1024)) {app.exit(265);return;}
            auto *large=InterfaceMotionUi::visual(window->contentItem(),QStringLiteral("settingsRamPreset-5"));
            auto *normal=InterfaceMotionUi::visual(window->contentItem(),QStringLiteral("settingsRamPreset-4"));
            auto *largeContent=large?large->findChild<QQuickItem *>("settingsRamPresetContent-5"):nullptr;
            const auto draftBefore=p->property("amount").toInt();
            if(!large || !normal || !largeContent || large->isEnabled() || !normal->isEnabled() ||
               largeContent->opacity()>0.4 || !QMetaObject::invokeMethod(large,"clicked") ||
               p->property("amount").toInt()!=draftBefore) {app.exit(265);return;}
            if(!write("memory",QStringLiteral("6,5")) || p->property("amount").toInt()!=6656 ||
               !write("theme",4) || !write("winter",false) || !write("motion",2) || !call(save,"clicked") ||
               p->property("dirty").toBool() || window->property("currentTheme").toInt()!=4 ||
               window->property("guideMotion").toBool() || window->property("winter").toBool()) {app.exit(253);return;}
            if(!write("notices",false)||child("settingsSoundSwitch")->property("enabled").toBool()||
               !write("discord",0)||child("settingsDiscordLinks")->property("enabled").toBool() ||
               !write("discord",2)||!child("settingsDiscordLinks")->property("enabled").toBool()){app.exit(254);return;}
            if(!call(child("settingsJournal"),"clicked")){app.exit(258);return;}
            auto *log=child("settingsInfo"), *ret=child("settingsJournalRetention");
            if(!log||!ret||!log->property("visible").toBool()||
               !QMetaObject::invokeMethod(ret,"activated",Q_ARG(int,3))||
               !call(child("settingsJournalSave"),"clicked")||
               child("diagnosticsState")->property("retention").toInt()!=3){app.exit(259);return;}
            window->setProperty("currentPage",QStringLiteral("library"));
            auto *guard=child("leaveLauncherSettings");
            if(!guard || !guard->property("visible").toBool() || window->property("currentPage").toString()!="settings" ||
               !call(child("settingsStay"),"clicked") || !p->property("dirty").toBool()){app.exit(255);return;}
            const auto openServer=[&]{return QMetaObject::invokeMethod(window,"openServer",Q_ARG(int,7));};
            auto *navigationView=child("otherPage");
            if(!navigationView || !openServer() || window->property("currentPage").toString()!="settings" ||
               navigationView->property("tab").toInt()!=0){app.exit(263);return;}
            if(!call(child("settingsDiscardLeave"),"clicked") || p->property("dirty").toBool() ||
               window->property("currentPage").toString()!="servers" || navigationView->property("tab").toInt()!=7){app.exit(256);return;}
            window->setProperty("currentPage",QStringLiteral("settings"));
            QTimer::singleShot(130,&app,[&,window] {
                auto *view=window->findChild<QObject *>("otherPage");
                auto *section=window->findChild<QObject *>("settingsAboutTab");
                if(!view||!call(section,"clicked")||view->property("tab").toInt()!=1){app.exit(257);return;}
                auto *verifyUpdate=window->findChild<QObject *>("settingsCheckLauncherUpdate");
                auto *updateResult=window->findChild<QObject *>("settingsLauncherUpdateResult");
                if(!verifyUpdate || !updateResult || !call(verifyUpdate,"clicked") ||
                   settingsBridge.launcherUpdates()->state()!=1 || updateResult->property("text").toString().isEmpty()) {app.exit(264);return;}
                auto wait=[] {QEventLoop loop; QTimer::singleShot(40,&loop,&QEventLoop::quit);loop.exec();};
                for(int theme=0;theme<5;++theme){
                    window->setProperty("currentTheme",theme);
                    for(int width:{800,1280}){
                        window->resize(width,790); view->setProperty("tab",0); wait();
                        auto *page=window->findChild<QQuickItem *>("launcherSettings");
                        auto *memory=window->findChild<QQuickItem *>("settingsMemoryPanel");
                        auto *behavior=window->findChild<QQuickItem *>("settingsBehaviorPanel");
                        if(!page||!memory||!behavior||memory->width()<200||behavior->width()<200){app.exit(260);return;}
                        for(int index=0;index<6;++index) {
                            auto *caption=InterfaceMotionUi::visual(window->contentItem(),QStringLiteral("settingsRamPresetCaption-")+QString::number(index));
                            if(!caption || caption->property("truncated").toBool() ||
                               caption->property("lineCount").toInt()>2 ||
                               caption->property("contentWidth").toReal()>caption->width()+1.0 ||
                               caption->property("contentHeight").toReal()>caption->height()+1.0) {
                                std::fprintf(stderr,"RAM caption %d clipped at window width %d.\n",index,width); app.exit(266);return;
                            }
                        }
                        const auto a=memory->mapRectToItem(page,memory->boundingRect());
                        const auto b=behavior->mapRectToItem(page,behavior->boundingRect());
                        if(a.intersects(b)||a.right()>page->width()+1||b.right()>page->width()+1||
                           (page->property("compact").toBool() ? b.top()<=a.bottom() : b.left()<=a.right())){
                            std::fprintf(stderr,"Settings layout overlap theme=%d width=%d\n",theme,width); app.exit(261);return;
                        }
                        view->setProperty("tab",1); wait();
                        auto *cadence=window->findChild<QQuickItem *>("settingsLauncherCadence");
                        if(!cadence||!cadence->isVisible()||cadence->width()<165){app.exit(262);return;}
                    }
                }
                std::fprintf(stderr,"5 themes, 2 widths, both settings tabs; validation, save/reset, leave guard, journal.\n");
                app.exit(0);
            });
        });
    } else if (args.isSet("guide-test")) {
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if (!window) return 80;
        QTimer::singleShot(500,&app,[&,window] {
            auto *guide = window->findChild<QObject *>("guideOverlay");
            auto *welcome = window->findChild<QObject *>("guideWelcome");
            auto *card = window->findChild<QObject *>("guideCard");
            auto *other = window->findChild<QObject *>("otherPage");
            auto *page = window->findChild<QObject *>("libraryPage");
            const auto click = [&](const char *name) { return call(window->findChild<QObject *>(name),"clicked"); };
            const auto wait = [](int ms) { QEventLoop loop; QTimer::singleShot(ms,&loop,&QEventLoop::quit); loop.exec(); };
            const auto visible = [](QObject *o) { return o && o->property("visible").toBool(); };
            const auto verify = [&](int step, bool highlighted) {
                wait(100);
                for (int retry=0; highlighted && !guide->property("highlighted").toBool() && retry<3; ++retry) wait(60);
                if (guide->property("step").toInt() != step || guide->property("highlighted").toBool() != highlighted) {
                    const auto area = guide->property("targetBounds").toRectF();
                    std::fprintf(stderr,"Guide target failed on %d/%d: %s (expected %d, actual %s); target %.1f,%.1f %.1fx%.1f\n",step,
                                 guide->property("step").toInt(),qPrintable(guide->property("anchorKey").toString()),highlighted,
                                 qPrintable(window->property("currentPage").toString()),area.x(),area.y(),area.width(),area.height());
                    std::fprintf(stderr,"%s\n",qPrintable(guide->property("geometryTrace").toString()));
                    return false;
                }
                const QRectF frame(card->property("x").toReal(),card->property("y").toReal(),
                                    card->property("width").toReal(),card->property("height").toReal());
                if (!QRectF(0,0,window->width(),window->height()).contains(frame)) {
                    std::fprintf(stderr,"Guide card clipped on %d: %.1f,%.1f %.1fx%.1f, window %dx%d\n",step,
                                 frame.x(),frame.y(),frame.width(),frame.height(),window->width(),window->height());
                    return false;
                }
                return true;
            };
            if (!guide || !card || !other || !page || !visible(welcome) || window->property("guideSeen").toBool()) { app.exit(81); return; }
            if (!call(welcome,"dismissed") || visible(welcome) || !window->property("guideSeen").toBool()) { app.exit(82); return; }
            page->setProperty("edition",2);
            window->setProperty("currentPage",QStringLiteral("profile"));
            other->setProperty("tab",2);
            window->setProperty("guideMotion",false);
            const QStringList gamePages{"library","server-catalogue","library","library","friends","profile","journals","friends","friends","friends","friends","achievements"};
            for (int theme=0; theme<5; ++theme) {
                window->setProperty("currentTheme",theme);
                window->resize(theme == 3 ? 800 : 1280,theme == 3 ? 530 : 790);
                if (!call(window,"openGuide") || !click("guideWelcomePrimary") ||
                    !guide->property("active").toBool() || guide->property("count").toInt()!=12) { app.exit(83); return; }
                for (int step=0; step<12; ++step) {
                    if (!verify(step,step!=8 && step!=9) || window->property("currentPage").toString()!=gamePages[step]) { app.exit(84); return; }
                    if (step==9 && (!click("guideBack") || !verify(8,false) || !click("guideNext") || !verify(9,false))) { app.exit(85); return; }
                    if (!click("guideNext")) { app.exit(86); return; }
                }
                if (!visible(welcome) || !welcome->property("complete").toBool() ||
                    !call(welcome,"dismissed") || window->property("currentPage").toString()!=QStringLiteral("profile") ||
                    other->property("tab").toInt()!=2 || page->property("edition").toInt()!=2) { app.exit(87); return; }
            }
            window->resize(1280,790);
            guide->setProperty("friendTargetsAvailable",true);
            if (!call(window,"openGuide") || !click("guideWelcomePrimary") ||
                !QMetaObject::invokeMethod(guide,"go",Q_ARG(int,8)) || !verify(8,true) ||
                !click("guideNext") || !verify(9,true) || !click("guideSkip")) { app.exit(93); return; }
            guide->setProperty("friendTargetsAvailable",false);
            if (!call(window,"openGuide") || !click("guideWelcomeAlternate") || guide->property("count").toInt()!=9) { app.exit(88); return; }
            for (int i=0; i<9; ++i) {
                if (!verify(i,true) || !click("guideNext")) { app.exit(89); return; }
            }
            if (!visible(welcome) || !click("guideWelcomePrimary") ||
                window->property("currentPage").toString()!=QStringLiteral("server-catalogue")) { app.exit(90); return; }
            if (!click("gameModeButton") || window->property("currentPage").toString()!=QStringLiteral("profile") ||
                !click("serverModeButton") || !call(window,"openGuide") || !click("guideWelcomePrimary") ||
                !click("guideNext") || !click("guideNext") || !click("guideBack")) { app.exit(91); return; }
            QKeyEvent esc(QEvent::KeyPress,Qt::Key_Escape,Qt::NoModifier);
            QCoreApplication::sendEvent(window,&esc);
            if (guide->property("active").toBool() || window->property("currentPage").toString()!=QStringLiteral("server-catalogue") ||
                serverConsole.running()) { app.exit(92); return; }
            // Match first run after setup: no visible packs, a settled inline
            // GridView header, then the tour changes the active pane repeatedly.
            window->setProperty("currentPage",QStringLiteral("library"));
            page->setProperty("edition",0);
            library.search(QStringLiteral("wither-guide-layout-empty-fixture"));
            if(!call(page,"positionViewAtBeginning")) { app.exit(94); return; }
            wait(90);
            auto *grid=qobject_cast<QQuickItem *>(page);
            auto *header=page->property("headerItem").value<QQuickItem *>();
            if(!grid || !header || page->property("count").toInt()!=0) { app.exit(94);return; }
            const auto headerY=[&]{return header->mapToItem(grid,QPointF{}).y();};
            const auto atTop=[&]{
                const auto y=headerY();
                if(std::abs(y)>2 || !page->property("atYBeginning").toBool()) {
                    std::fprintf(stderr,"Tutorial left library header at y=%.1f, contentY=%.1f\n",y,page->property("contentY").toReal());
                    return false;
                }
                return true;
            };
            const auto overscrolledStart=[&]{
                const auto y=page->property("contentY").toReal();
                // Simulate the invalid absolute coordinate retained during
                // asynchronous GridView layout settling on an empty library.
                return page->setProperty("contentY",y-160) && headerY()>80;
            };
            if(!atTop() || !overscrolledStart() || !call(window,"openGuide") ||
               !click("guideWelcomePrimary") || !click("guideSkip")) { app.exit(95); return; }
            wait(80);
            if(!atTop() || !overscrolledStart() || !call(window,"openGuide") ||
               !click("guideWelcomePrimary") ||
               !QMetaObject::invokeMethod(guide,"go",Q_ARG(int,guide->property("count").toInt())) ||
               !visible(welcome) || !click("guideWelcomePrimary")) { app.exit(96); return; }
            wait(120);
            if(!atTop() || window->property("currentPage").toString()!=QStringLiteral("library")) { app.exit(97); return; }
            std::fprintf(stderr,"60 game-tour steps across five themes; 2 friend spotlight fixtures; 9 server steps; back, skip, restore and finish; empty library stays at top after skip and finish.\n");
            app.exit(0);
        });
    } else if (args.isSet("smoke")) {
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if (!window || window->title()!="Wither" || QCoreApplication::applicationName()!="Wither" || library.count() != 3) return 4;
        QTimer::singleShot(300, &app, [&, window] {
            auto *search = window->findChild<QObject *>("librarySearch");
            if (!search || !search->setProperty("text", QStringLiteral("fabric")) || library.count() != 1) {
                app.exit(5); return;
            }
            search->setProperty("text", QString{});
            auto *page = window->findChild<QObject *>("libraryPage");
            if (!page || library.count() != 3 || !window->isVisible()) { app.exit(6); return; }
            for (int i = 0; i < 5; ++i) {
                if (!window->setProperty("currentTheme", i) || !window->color().isValid()) { app.exit(7); return; }
            }
            if (!page->setProperty("edition", 2) || !page->setProperty("edition", 0)) { app.exit(8); return; }
            auto *other = window->findChild<QObject *>("otherPage");
            if (!other) { app.exit(10); return; }
            const QList<QPair<QString, int>> screens{
                {"friends",5},{"journals",1},{"screenshots",1},{"profile",1},
                {"settings",2},{"achievements",2},{"servers",11}};
            for (int theme = 0; theme < 5; ++theme) {
                window->setProperty("currentTheme", theme);
                for (const auto &[screen, tabs] : screens) {
                    if (!window->setProperty("currentPage", screen) || other->property("pageKey").toString() != screen) {
                        app.exit(11); return;
                    }
                    QCoreApplication::processEvents();
                    auto *panel = other->findChild<QObject *>("previewSection");
                    if (!panel || !panel->property("item").value<QObject *>()) { app.exit(12); return; }
                    for (int tab = 0; tab < tabs; ++tab) {
                        if (!other->setProperty("tab", tab)) { app.exit(13); return; }
                        QCoreApplication::processEvents();
                    }
                }
            }
            other->setProperty("tab", 1);
            QCoreApplication::processEvents();
            auto *serverSection = other->findChild<QObject *>("previewSection");
            auto *server = serverSection ? serverSection->property("item").value<QObject *>() : nullptr;
            auto *consoleRows = server ? server->findChild<QObject *>("serverConsoleLines") : nullptr;
            if (!consoleRows || serverConsole.running() || consoleRows->property("count").toInt() != 0) {
                app.exit(31); return;
            }
            serverConsole.togglePreview();
            serverConsole.setLevel(2);
            if (!serverConsole.running() || consoleRows->property("count").toInt() != 1) { app.exit(32); return; }
            serverConsole.setQuery(QStringLiteral("never-matches"));
            if (consoleRows->property("count").toInt() != 0) { app.exit(33); return; }
            serverConsole.setQuery(QStringLiteral("  JAVA  "));
            if (consoleRows->property("count").toInt() != 1) { app.exit(34); return; }
            serverConsole.togglePreview();
            if (serverConsole.running()) { app.exit(35); return; }
            other->setProperty("tab", 4);
            QCoreApplication::processEvents();
            server->setProperty("renderDistance", 6);
            if (!QMetaObject::invokeMethod(server, "resetWorld") || server->property("renderDistance").toInt() != 10) {
                app.exit(36); return;
            }
            other->setProperty("tab", 5);
            QCoreApplication::processEvents();
            auto *playerRows = server->findChild<QObject *>("serverPlayerRows");
            if (!playerRows) { app.exit(37); return; }
            serverPlayers.setTab(1);
            if (playerRows->property("count").toInt() != 2) { app.exit(38); return; }
            serverPlayers.setQuery(QStringLiteral("  aLeX  "));
            if (playerRows->property("count").toInt() != 1) { app.exit(39); return; }
            serverPlayers.setTab(3);
            if (playerRows->property("count").toInt() != 0 || !serverPlayers.query().isEmpty()) { app.exit(40); return; }
            QObject *activeDataPage = nullptr;
            auto serverDataAt = [&](int tab, const char *name) -> QObject * {
                if (!other->setProperty("tab", tab)) return nullptr;
                QCoreApplication::processEvents();
                auto *loader = server->findChild<QObject *>("serverTabLoader");
                auto *data = loader ? loader->property("item").value<QObject *>() : nullptr;
                auto *body = data ? data->findChild<QObject *>("serverDataTabLoader") : nullptr;
                auto *page = body ? body->property("item").value<QObject *>() : nullptr;
                activeDataPage = page && page->objectName() == QLatin1String(name) ? page : nullptr;
                return activeDataPage ? data : nullptr;
            };
            auto *data = serverDataAt(2, "serverAddonsPage");
            auto *addons = data ? activeDataPage->findChild<QObject *>("serverAddonRows") : nullptr;
            if (!addons || addons->property("count").toInt() != 0) { app.exit(41); return; }
            const auto sampleMods = QStringLiteral(
                R"([{"name":"Lithium","enabled":true,"kind":"Мод"},{"name":"BlueMap","enabled":false,"kind":"Плагин"}])");
            if (!QMetaObject::invokeMethod(data, "loadAddonFixture", Q_ARG(QString, sampleMods))) {
                app.exit(53); return;
            }
            QCoreApplication::processEvents();
            const auto addonCount = [&]() {
                return data->property("visibleAddons").value<QJSValue>().property("length").toInt();
            };
            if (addonCount() != 2 || addons->property("count").toInt() != 2) {
                std::fprintf(stderr, "Add-ons: installed %d, filter %d, src %d, filtered %d, rendered %d\n", data->property("installedCount").toInt(), data->property("addonFilter").toInt(), data->property("sourceIndex").toInt(), addonCount(), addons->property("count").toInt());
                app.exit(42); return;
            }
            data->setProperty("addonFilter", 4);
            data->setProperty("addonQuery", QStringLiteral("  BLUEMAP "));
            QCoreApplication::processEvents();
            if (addons->property("count").toInt() != 1) { app.exit(43); return; }
            data->setProperty("sourceIndex", 2);
            QCoreApplication::processEvents();
            if (addons->property("count").toInt() != 0) { app.exit(44); return; }
            data = serverDataAt(6, "serverFilesPage");
            auto *file = data ? activeDataPage->findChild<QObject *>("serverFilePreview") : nullptr;
            if (!file || !file->property("text").toString().isEmpty() || !file->property("readOnly").toBool()) {
                app.exit(45); return;
            }
            data->setProperty("selectedFile", 1);
            if (!file->property("text").toString().contains("server-port=25565")) { app.exit(46); return; }
            data = serverDataAt(7, "serverBackupsPage");
            auto *draft = server->findChild<QObject *>("serverScheduleDraft");
            if (!data || !draft || !draft->setProperty("backupHours", 24) ||
                !QMetaObject::invokeMethod(draft, "saveBackup")) { app.exit(47); return; }
            if (!serverDataAt(8, "serverSchedulerPage") || draft->property("savedBackupHours").toInt() != 24 ||
                !draft->setProperty("restartHours", 7) || !QMetaObject::invokeMethod(draft, "saveSchedule") ||
                draft->property("savedRestartHours").toInt() != 7) { app.exit(48); return; }
            data = serverDataAt(9, "serverLogsPage");
            auto *journal = data ? activeDataPage->findChild<QObject *>("serverJournalRows") : nullptr;
            if (!journal || journal->property("count").toInt() != 0) { app.exit(49); return; }
            data->setProperty("logKind", 1);
            QCoreApplication::processEvents();
            if (journal->property("count").toInt() != 2) { app.exit(50); return; }
            data->setProperty("importantOnly", true);
            data->setProperty("logQuery", QStringLiteral(" WARN "));
            QCoreApplication::processEvents();
            if (journal->property("count").toInt() != 1) { app.exit(51); return; }
            data = serverDataAt(10, "serverAppSettingsPage");
            if (!data || !data->setProperty("settingsTab", 1) ||
                !QMetaObject::invokeMethod(data, "selectTheme", Q_ARG(int, 0)) ||
                window->property("currentTheme").toInt() != 0) { app.exit(52); return; }
            auto *dialog = window->findChild<QObject *>("profileDialog");
            if (!dialog) { app.exit(19); return; }
            for (const auto &mode : {"workshop", "public"}) {
                dialog->setProperty("mode", QString::fromLatin1(mode));
                if (!QMetaObject::invokeMethod(dialog, "open") || !dialog->property("visible").toBool()) {
                    app.exit(20); return;
                }
                QCoreApplication::processEvents();
                if (QString::fromLatin1(mode) == "workshop") {
                    dialog->setProperty("slot", 2);
                    dialog->setProperty("rarity", 2);
                    if (dialog->property("filtered").value<QJSValue>().property("length").toInt() != 7) {
                        app.exit(21); return;
                    }
                    dialog->setProperty("slot", 0);
                    dialog->setProperty("rarity", 0);
                }
                QMetaObject::invokeMethod(dialog, "close");
            }
            auto *packDialog = window->findChild<QObject *>("packDialog");
            if (!packDialog || !packDialog->setProperty("mode", QStringLiteral("settings"))
                || !QMetaObject::invokeMethod(packDialog, "open")) { app.exit(22); return; }
            for (int section = 0; section < 5; ++section) {
                if (!packDialog->setProperty("section", section)) { app.exit(23); return; }
                QCoreApplication::processEvents();
            }
            packDialog->setProperty("section", 1);
            packDialog->setProperty("query", QStringLiteral("sodium"));
            if (packDialog->property("displayed").value<QJSValue>().property("length").toInt() != 1) {
                app.exit(24); return;
            }
            packDialog->setProperty("memoryEntry", QStringLiteral("2,5"));
            if (packDialog->property("proposedMiB").toInt() != 2560) { app.exit(26); return; }
            packDialog->setProperty("memoryEntry", QStringLiteral("99"));
            if (packDialog->property("proposedMiB").toInt() != 0) { app.exit(27); return; }
            packDialog->setProperty("mode", QStringLiteral("game-options"));
            for (const auto &key : {"video", "sound", "controls", "resources", "iris", "optifine", "advanced"}) {
                packDialog->setProperty("optionSection", QString::fromLatin1(key));
                QCoreApplication::processEvents();
                auto *form = packDialog->findChild<QObject *>("gameOptionsForm");
                if (!form) { app.exit(28); return; }
            }
            auto *form = packDialog->findChild<QObject *>("gameOptionsForm");
            packDialog->setProperty("running", true);
            if (!form->property("locked").toBool()) { app.exit(29); return; }
            QMetaObject::invokeMethod(packDialog, "close");
            window->setProperty("currentPage", QStringLiteral("server-catalogue"));
            QCoreApplication::processEvents();
            auto *entry = window->findChild<QObject *>("serverEntry");
            auto *wizard = entry ? entry->findChild<QObject *>("serverEntryDialog") : nullptr;
            auto *tile = entry ? entry->findChild<QObject *>("serverCatalogueTile") : nullptr;
            if (!entry || !wizard || !tile || !tile->property("visible").toBool()) { app.exit(56); return; }
            entry->setProperty("query", QStringLiteral("  ДОЛИНА "));
            if (!tile->property("visible").toBool()) { app.exit(57); return; }
            entry->setProperty("filter", 1);
            if (tile->property("visible").toBool()) { app.exit(58); return; }
            serverConsole.togglePreview();
            if (!tile->property("visible").toBool()) { app.exit(59); return; }
            serverConsole.togglePreview();
            if (!QMetaObject::invokeMethod(entry, "resetFilter") || !tile->property("visible").toBool()) {
                app.exit(60); return;
            }
            const auto openWizard = [&](const char *mode) {
                return QMetaObject::invokeMethod(entry, "openWizard", Q_ARG(QString, QString::fromLatin1(mode))) &&
                    wizard->property("visible").toBool();
            };
            bool submitted = false;
            if (!openWizard("create") || !wizard->setProperty("loaderIndex", 4) ||
                !QMetaObject::invokeMethod(wizard, "submit", Q_RETURN_ARG(bool, submitted)) || !submitted ||
                entry->property("preparationTitle").toString() != "Fabric 1.21.1" ||
                !entry->property("preparing").toBool()) { app.exit(61); return; }
            for (int i = 0; i < 5; ++i) QMetaObject::invokeMethod(entry, "advance");
            if (entry->property("progress").toInt() != 100 || !QMetaObject::invokeMethod(entry, "cancelPreparation")) {
                app.exit(62); return;
            }
            if (!openWizard("import") || !wizard->setProperty("importSource", 2) ||
                !wizard->setProperty("link", QStringLiteral("http://example.test/pack.zip")) ||
                !QMetaObject::invokeMethod(wizard, "submit", Q_RETURN_ARG(bool, submitted)) || submitted ||
                !wizard->property("visible").toBool() ||
                !wizard->setProperty("link", QStringLiteral("https://example.test/pack.zip")) ||
                !QMetaObject::invokeMethod(wizard, "submit", Q_RETURN_ARG(bool, submitted)) || !submitted ||
                !entry->property("preparing").toBool() || !QMetaObject::invokeMethod(entry, "cancelPreparation") ||
                entry->property("progress").toInt() != -1) { app.exit(63); return; }
            if (!QMetaObject::invokeMethod(entry, "openServer", Q_ARG(int, 1)) ||
                other->property("tab").toInt() != 1 || window->property("currentPage").toString() != "servers") {
                app.exit(64); return;
            }
            auto *setup = window->findChild<QObject *>("serverSetupDialog");
            auto *fixture = window->findChild<QObject *>("serverFixture");
            auto *cover = window->findChild<QObject *>("serverCoverDialog");
            if (!setup || !fixture || !cover || !QMetaObject::invokeMethod(entry, "configureServer",
                    Q_ARG(QString, QStringLiteral("Тестовая долина"))) ||
                !setup->property("visible").toBool() || !setup->setProperty("port", QStringLiteral("65536"))) { app.exit(67); return; }
            const auto submit = [&](bool start, bool expected) {
                bool result = false;
                return QMetaObject::invokeMethod(setup, "submit", Q_RETURN_ARG(bool, result), Q_ARG(bool, start))
                    && result == expected;
            };
            if (!submit(false, false) || !setup->setProperty("port", QStringLiteral("25570"))
                 || !setup->setProperty("accessMode", 1) || !submit(false, true) ||
                fixture->property("port").toInt() != 25570 || fixture->property("address").toString() != "0.0.0.0" ||
                fixture->property("autoPort").toBool() || serverConsole.running() ||
                fixture->property("name").toString() != QStringLiteral("Тестовая долина")) { app.exit(68); return; }
            if (!QMetaObject::invokeMethod(window, "requestServerPower") ||
                !setup->property("visible").toBool() || setup->property("mode").toString() != "first" ||
                !submit(true, false) || !setup->setProperty("eula", true) || !setup->setProperty("launchFile", 1) ||
                !submit(true, false) || !setup->setProperty("scriptConsent", true) || !submit(true, true) ||
                !serverConsole.running() || !QMetaObject::invokeMethod(window, "requestServerPower") ||
                serverConsole.running()) { app.exit(69); return; }
            const auto showCover = [&]() {
                return QMetaObject::invokeMethod(cover, "showFor", Q_ARG(QString, fixture->property("coverId").toString()),
                                                Q_ARG(QString, fixture->property("name").toString()));
            };
            if (!showCover() || !cover->setProperty("selected", 3) || !cover->setProperty("phase", 8) ||
                !cover->property("previewSource").toString().endsWith("desert/night.jpg") ||
                !QMetaObject::invokeMethod(cover, "close") ||
                fixture->property("coverId").toString() != "pines" ||
                !showCover() || cover->property("selected").toInt() != 2 || !cover->setProperty("selected", 3) ||
                !QMetaObject::invokeMethod(cover, "applyChoice") ||
                !fixture->property("coverSource").toString().endsWith("desert/sunset.jpg")) { app.exit(70); return; }
            window->setProperty("currentPage", QStringLiteral("library"));
            window->resize(800, 530);
            QTimer::singleShot(300, &app, [&, window] { app.exit(window->grabWindow().isNull() ? 9 : 0); });
        });
    }
#ifdef WITHER_WINDOWS_GITHUB_UPDATER
    const auto status=app.exec();
    if(status==0 && winGitHub->pending &&
       !winGitHub->peer.proposeGitHubAtClosedExit(winGitHub->pending->source.release)) return 173;
    return status;
#else
    return app.exec();
#endif
}



















