import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Dialogs

Dialog {
    id: view
    required property var theme
    required property var libraryModel
    property var versionCatalog: null
    property int safeRamLimit: 32768
    property int preferredRam: 0
    property bool english: false
    property bool progressMotion: true
    readonly property int ramLimit: Math.max(512,Math.min(32768,safeRamLimit))
    readonly property var ramPresets: [512,2048,4096,8192,16384,32768]
    property int userRamMiB: 0
    readonly property int selectedRamMiB: Math.max(512,Math.min(ramLimit,
        userRamMiB || preferredRam || ((stage === "memory" ? (rawArchive ? rawLoader : archivePreview.loader || inspectedManifest.loader) : selectedLoader) === "Vanilla" ? 2048 : 4096)))
    function memoryLabel(value: int): string {
        return value % 1024 === 0 ? value/1024 + (english ? " GB" : " ГБ") : value + (english ? " MB" : " МБ")
    }
    function ramPosition(mib: int): real {
        for(let i=1;i<ramPresets.length;++i)
            if(mib<=ramPresets[i]) return (i-1)*100+100*(mib-ramPresets[i-1])/(ramPresets[i]-ramPresets[i-1])
        return 500
    }
    function selectRam(mib: int) { userRamMiB=Math.max(512,Math.min(ramLimit,mib)) }
    function selectRamPosition(position: real) {
        const i=Math.max(0,Math.min(4,Math.floor(position/100)))
        const amount=ramPresets[i]+(position/100-i)*(ramPresets[i+1]-ramPresets[i])
        selectRam(Math.round(amount/128)*128)
    }
    objectName: "packEntry"
    property string stage: "source"
    property string notice: ""
    property var inspectedManifest: ({})
    property url manifestFile: ""
    property bool sharedZip: false
    property bool folderImport: false
    property bool localArchiveDrop: false
    property bool acceptedArchiveReview: false
    property int archiveReviewToken: 0
    property int droppedBatchSize: 0
    property int droppedBatchPosition: 0
    property var archivePreview: ({})
    property string rawGame: ""
    property string rawLoader: ""
    property string rawBuild: ""
    readonly property var rawLoaders: ["Vanilla", "Fabric", "Quilt", "Forge", "NeoForge"]
    readonly property bool rawArchive: sharedZip && !!archivePreview.fingerprint && ["LocalZip","ModsZip","LocalFolderManual"].includes(archivePreview.format)
    readonly property var rawLoaderOptions: archivePreview.format === "ModsZip" ? rawLoaders.slice(1) : rawLoaders
    readonly property bool rawRequestMatches: rawArchive && !!rawLoader && !!versionCatalog && versionCatalog.loader === rawLoader
    readonly property bool rawVersionsBusy: rawRequestMatches && versionCatalog.busy
    readonly property var rawGames: rawRequestMatches ? Array.from(versionCatalog.games || []) : []
    readonly property var rawBuilds: rawRequestMatches && !rawVersionsBusy && !!rawGame && versionCatalog.game === rawGame
        ? Array.from(versionCatalog.builds || []) : []
    readonly property bool rawBuildInstallable: rawBuilds.includes(rawBuild) && versionCatalog.canInstallBuild(rawBuild)
    readonly property string rawVersionNotice: rawVersionsBusy ? (english ? "Loading versions..." : "Загружаю версии…") :
        rawBuild && rawBuilds.includes(rawBuild) && !rawBuildInstallable
            ? (english ? "This loader version is official, but Wither cannot install it yet." : "Эта версия загрузчика есть в официальном каталоге, но Wither пока не умеет её устанавливать.") :
        rawRequestMatches ? (versionCatalog.notice || (rawGame && rawLoader !== "Vanilla" && !rawBuilds.length
            ? (english ? "No supported loader versions for this Minecraft release." : "Для этой версии Minecraft нет поддерживаемых версий загрузчика.") : "")) : ""
    readonly property bool rawArchiveReady: rawArchive && !friendZipOnly && !curseOnly && !modrinthFileOnly &&
        !rawVersionsBusy && rawLoaderOptions.includes(rawLoader) && rawGames.includes(rawGame) &&
        versionCatalog.game === rawGame && (rawLoader === "Vanilla" || rawBuildInstallable)
    function clearRawVersions() {
        if (rawLoader && versionCatalog) versionCatalog.cancel()
        rawGame = ""; rawLoader = ""; rawBuild = ""
    }
    function chooseRawLoader(index: int) {
        const picked = rawLoaderOptions[index] || ""
        if (!picked || !versionCatalog || !rawArchive) return
        const preferred = rawGame
        rawGame = ""; rawBuild = ""; rawLoader = picked
        versionCatalog.loadForImport(picked, preferred)
    }
    function chooseRawGame(index: int) {
        const picked = rawGames[index] || ""
        if (!picked || !rawRequestMatches) return
        rawBuild = ""; rawGame = picked
        versionCatalog.selectGame(picked)
    }
    function retryRawVersions() {
        if (!rawRequestMatches) return
        rawBuild = ""
        versionCatalog.retry()
    }
    onArchivePreviewChanged: clearRawVersions()
    // A filename can prompt a role choice, but never proves the pack type.
    readonly property bool serverNamedArchive: /(^|[ ._(-])(?:серверка|сервер|serverpack|server)(?=$|[ ._)-])/i.test(archiveTitle)
    readonly property bool serverArchiveRoute: stage === "file" && !libraryModel.fixtureMode && sharedZip && !folderImport &&
        !friendZipOnly && !curseOnly && !modrinthFileOnly && !inspectingArchive && !zipImporting &&
        libraryModel.isSharedZip(manifestFile) && (rawArchive || serverNamedArchive || notice.startsWith("Это серверный архив."))
    property bool mrpackDownloadAvailable: false
    property bool friendZipOnly: false
    function openFriendZip() {
        if (libraryModel.readOnly || zipImporting || inspectingArchive) return
        showEntry()
        showArchive(false)
        friendZipOnly = true
        picker.open()
    }
    readonly property bool downloadsMrpack: mrpackDownloadAvailable && !libraryModel.fixtureMode && sharedZip && archivePreview.format === "Modrinth" && archivePreview.pending > 0
    readonly property bool droppedOfficialModrinth: localArchiveDrop && !friendZipOnly &&
        downloadsMrpack && archivePreview.officialModrinthDownloads === true
    readonly property bool inspectingArchive: libraryModel.archiveInspectBusy
    onClosed: {
        if(inspectingArchive) libraryModel.cancelArchiveInspection()
        clearRawVersions()
        searchDelay.stop(); libraryModel.clearLiveModpack(); catalogBusy=false
        if (!libraryModel.fixtureMode && versionCatalog) versionCatalog.cancel()
    }
    property var zipProgress: ({})
    property bool backgroundingArchive: false
    readonly property bool zipImporting: false
    function syncZip() { zipProgress = libraryModel.sharedImportStatus(view.english) }
    Timer { interval: 180; repeat: true; running: view.visible && view.zipImporting; onTriggered: view.syncZip() }
    Connections {
        target: view.libraryModel
        function onArchiveInspected(file,data,error) {
            // Library emits only its current, non-cancelled inspection. Avoid comparing
            // encoded drop URLs with decoded dialog URLs (spaces, Unicode and percent signs).
            if (view.stage !== "file" || !view.sharedZip || !view.visible) return
            view.archivePreview = data
            view.notice = error
            if (data.name) view.packName = data.name
            if (error && !data.fingerprint && !view.serverArchiveRoute)
                view.archiveInspectionFailed(view.archiveReviewToken,error)
        }
        function onSharedImportChanged() { view.syncZip() }
        function onLiveModpacksFinished(result) {
            if(!view.visible || view.stage!=="catalogue" || !view.catalogBusy) return
            view.catalogBusy=false; view.notice=result.error || ""
            if(view.notice) return
            view.catalogPage=result.page || 0; view.catalogNext=!!result.hasNext
            view.catalogueStale=false
            const previous=view.catalogPage>0?view.catalogRows:[]
            const known=new Set(previous.map(p=>p.slug))
            view.catalogRows=previous.concat(Array.from(result.rows || []).filter(p=>!known.has(p.slug)))
            const preferred=view.filtered.find(row=>row.slug===view.chosenSlug)
            if (preferred || view.filtered.length) view.selectProject((preferred || view.filtered[0]).slug)
        }
        function onLiveModpackInspected(result) {
            if(!view.visible || !view.catalogBusy || !["source","catalogue"].includes(view.stage)) return
            view.catalogBusy=false; view.notice=result.error || ""
            if(view.notice) return
            if(!result.name || !result.versions || !result.versions.length) { view.notice="Нет проверяемых выпусков."; return }
            view.liveProject=result; view.releaseBack=view.stage; view.releaseIndex=0
            view.confirmed=false; view.packName=result.name
            if (view.stage === "source") view.stage="release"
        }

    }
    property string packName: ""
    property string linkText: ""
    property string searchText: ""
    property string archiveTitle: ""
    property string chosenSlug: ""
    property string releaseBack: "source"
    property int gameIndex: 0
    property int loaderIndex: 0
    property int buildIndex: 0
    property int releaseIndex: 0
    property bool curseOnly: false
    property bool modrinthFileOnly: false
    property bool confirmed: false
    property bool autoPrepare: true
    property string gameFilter: ""
    property string requestedGame: ""
    readonly property bool testVersions: libraryModel.fixtureMode && !versionCatalog
    readonly property var loaders: !testVersions ? ["Vanilla","Fabric","Forge","NeoForge","Quilt"] :
        gameIndex === 2 ? ["Vanilla","Forge"] :
        gameIndex === 1 ? ["Vanilla","Fabric","Forge","Quilt"] : ["Vanilla","Fabric","NeoForge","Quilt"]
    readonly property string selectedLoader: loaders[loaderIndex] || ""
    readonly property bool currentCatalogue: !!versionCatalog && versionCatalog.loader === selectedLoader
    readonly property bool versionsBusy: !testVersions && !!versionCatalog?.busy
    readonly property var fixtureGames: ["1.21.1","1.20.1","1.12.2"]
    readonly property var games: {
        const rows = testVersions ? fixtureGames : currentCatalogue ? Array.from(versionCatalog.games || []) : []
        const query = gameFilter.trim().toLowerCase()
        return query ? rows.filter(game => game.toLowerCase().includes(query)) : rows
    }
    readonly property string selectedGame: gameFilter.trim() && gameFilter.trim() !== currentChosenGame ? "" : currentChosenGame
    readonly property string currentChosenGame: testVersions ? (games.includes(fixtureGames[gameIndex]) ? fixtureGames[gameIndex] : "") :
        currentCatalogue && requestedGame && versionCatalog.game === requestedGame && games.includes(requestedGame) ? requestedGame : ""
    readonly property var builds: !testVersions ? (selectedGame && !versionsBusy ? Array.from(versionCatalog.builds || []) : []) : (({
        Vanilla:[], Fabric:["0.16.14","0.16.10"], Forge:gameIndex===2?["14.23.5.2860","14.23.5.2859"]:["47.4.0","47.3.0"],
        NeoForge:["21.1.168","21.1.133"], Quilt:["0.28.1","0.27.1"]
    })[selectedLoader] || [])
    readonly property int recommendedBuildIndex: builds.length && /^[0-9]+(?:\.[0-9]+)*$/.test(builds[0]) ? 0 : -1
    readonly property int effectiveBuildIndex: buildIndex >= 0 ? buildIndex : recommendedBuildIndex
    readonly property string selectedBuild: builds[effectiveBuildIndex] || ""
    readonly property var labelledBuilds: builds.map((name,index) => index===recommendedBuildIndex ?
        name+" · "+(english ? "Recommended" : "Рекомендуемая") : name)
    Timer {
        id: exactVersionDelay; interval: 180
        onTriggered: view.selectExactVersion()
    }
    onGameFilterChanged: exactVersionDelay.restart()
    onGamesChanged: if (visible && stage === "create" && gameFilter.trim()) exactVersionDelay.restart()
    function selectExactVersion() {
        if (!visible || stage !== "create") return
        const index=games.indexOf(gameFilter.trim())
        if (index >= 0 && selectedGame !== games[index]) chooseGame(index)
    }
    readonly property bool createAvailable: !!packName.trim() && !!selectedGame && !!selectedLoader &&
        (testVersions || (currentCatalogue && !versionsBusy)) && (selectedLoader === "Vanilla" || !!selectedBuild)
    readonly property string versionsHint: {
        if (testVersions) return "Версии приведены для предпросмотра, без запроса к Mojang."
        if (!versionCatalog) return "Каталог версий недоступен."
        if (versionsBusy) return "Проверяем доступные версии…"
        if (versionCatalog.notice) return versionCatalog.notice
        if (!games.length) return gameFilter.trim() ? "Нет совпадений по версии Minecraft." : "Для этого загрузчика нет доступных версий Minecraft."
        if (!selectedGame) return "Выберите версию Minecraft."
        if (selectedLoader !== "Vanilla" && !builds.length) return "Для выбранной версии Minecraft нет совместимых сборок загрузчика."
        return selectedLoader === "Vanilla" ? "Версии Minecraft из каталога Mojang." : "Доступно совместимых версий загрузчика: " + builds.length
    }
    function chooseGame(index: int) {
        if (index < 0 || index >= games.length) return
        if (testVersions) { gameIndex=fixtureGames.indexOf(games[index]); loaderIndex=0; buildIndex=0; return }
        if (!currentCatalogue) return
        requestedGame=games[index]
        buildIndex=-1
        versionCatalog.selectGame(requestedGame)
    }
    function chooseLoader(index: int) {
        if (index < 0 || index >= loaders.length) return
        loaderIndex=index
        buildIndex=testVersions ? 0 : -1
        if (!testVersions && versionCatalog) versionCatalog.load(selectedLoader,requestedGame)
    }
    function retryVersions() {
        buildIndex=-1
        if (currentCatalogue) versionCatalog.retry()
        else if (versionCatalog) versionCatalog.load(selectedLoader,requestedGame)
    }
    readonly property var projects: [
        {slug:"fabulously-optimized",name:"Fabulously Optimized",summary:"Тестовый пример оптимизированной сборки.",cover:"snow", versions:[
            {name:"6.4.0",game:"1.21.1",loader:"Fabric",build:"0.16.14"}, {name:"5.15.0",game:"1.20.1",loader:"Fabric",build:"0.16.10"}]},
        {slug:"simply-optimized",name:"Simply Optimized",summary:"Тестовый пример лёгкой сборки.",cover:"pines",versions:[
            {name:"1.21.1-1",game:"1.21.1",loader:"Fabric",build:"0.16.14"}, {name:"1.20.1-1",game:"1.20.1",loader:"Fabric",build:"0.16.10"}]},
        {slug:"adrenaline",name:"Adrenaline",summary:"Тестовый пример сборки для производительности.",cover:"ruins",versions:[
            {name:"1.21.1-2",game:"1.21.1",loader:"Fabric",build:"0.16.14"}]}
    ]
    readonly property bool liveCatalog: !libraryModel.fixtureMode && mrpackDownloadAvailable
    property bool catalogBusy: false
    property bool catalogueStale: false
    property bool catalogImport: false
    property var catalogRows: []
    property var liveProject: null
    property bool catalogNext: false
    property int catalogPage: 0
    readonly property var filtered: liveCatalog ? catalogRows : projects.filter(p => p.name.toLowerCase().includes(searchText.trim().toLowerCase()) ||
                                                           p.slug.includes(searchText.trim().toLowerCase()))
    readonly property var chosen: liveCatalog ? liveProject : projects.find(p=>p.slug===chosenSlug)
    Timer { id: searchDelay; interval: 300; onTriggered: view.loadCatalog(0) }
    readonly property string titleLabel: ({
        source:"Добавить сборку", create:"Создать сборку", file:friendZipOnly?"Импорт сборки друга":curseOnly?"Импорт CurseForge":"Импорт сборки",
        memory:english ? "Minecraft memory" : "Оперативная память",
        catalogue:"Каталог Modrinth", release:"Выбрать версию Modrinth"
    })[stage] || "Добавить сборку"
    signal added(string id)
    signal backgroundArchiveStarted(var details)
    signal serverArchiveRequested(url archive)
    signal archiveReviewAbandoned()
    signal archiveReviewSkipped()
    signal archiveInspectionFailed(int reviewToken, string reason)
    signal archiveReviewCommitted()
    function showEntry() {
        if (zipImporting || inspectingArchive) return
        friendZipOnly = false; sharedZip = false; folderImport = false; archivePreview = ({})
        searchDelay.stop(); libraryModel.clearLiveModpack(); catalogRows=[]; liveProject=null
        catalogBusy=false; catalogImport=false; backgroundingArchive=false; catalogNext=false; catalogPage=0
        localArchiveDrop = false
        acceptedArchiveReview = false
        archiveReviewToken = 0
        stage = "source"; notice = ""; packName = ""; linkText = ""; archiveTitle = ""
        searchText = ""; chosenSlug = ""; gameIndex = 0; loaderIndex = 0; buildIndex = testVersions ? 0 : -1
        requestedGame = ""; gameFilter = ""; userRamMiB=0
        curseOnly = false; modrinthFileOnly = false; confirmed = false; autoPrepare = libraryModel.fixtureMode
        open()
    }
    function openDiscordRelease(project: string, version: string, digest: string) {
        if (view.visible || libraryModel.readOnly || !view.liveCatalog || view.zipImporting || view.inspectingArchive) return false
        showEntry()
        notice="Проверяем точный выпуск из Discord…"
        catalogBusy=libraryModel.inspectDiscordPack(project,version,digest)
        if (!catalogBusy) notice=libraryModel.jobNotice || "Не удалось открыть этот выпуск."
        return true
    }
    function chooseCreate() {
        notice = ""; stage = "create"
        if (!testVersions && versionCatalog) { buildIndex=-1; versionCatalog.load(selectedLoader,requestedGame) }
        if (nameField.visible) nameField.forceActiveFocus()
    }
    function showArchive(curse: bool) { if (zipImporting || inspectingArchive) return; sharedZip = false; archivePreview = ({}); curseOnly = curse; modrinthFileOnly = false; archiveTitle = ""; inspectedManifest = ({}); manifestFile = ""; confirmed = false; notice = ""; stage = "file" }
    function pickArchive(file: url): bool {
        folderImport = false
        if (zipImporting || inspectingArchive) return false
        archivePreview = ({})
        confirmed = false
        if (friendZipOnly && !libraryModel.isSharedZip(file)) {
            sharedZip = false; archiveTitle = ""; manifestFile = ""; inspectedManifest = ({})
            notice = "Выбери ZIP-архив сборки."
            return false
        }
        if (!libraryModel.fixtureMode) {
            sharedZip = libraryModel.isLocalPackArchive(file) && (!curseOnly || libraryModel.isSharedZip(file)) &&
                        (!modrinthFileOnly || file.toString().toLowerCase().endsWith(".mrpack"))
            if (sharedZip) {
                manifestFile = file; inspectedManifest = ({}); archiveTitle = file.toString().split("/").pop()
                try { archiveTitle = decodeURIComponent(archiveTitle) } catch (_) {}
                packName = ""; notice = ""
                const accepted = libraryModel.inspectLocalArchive(file,curseOnly)
                if (!accepted) notice = "Не удалось начать проверку архива."
                return accepted
            }
            if (curseOnly || modrinthFileOnly) {
                inspectedManifest = ({}); archiveTitle = ""; notice = curseOnly ? "Выбери ZIP CurseForge." : "Выбери .mrpack Modrinth."
                return false
            }
            inspectedManifest = libraryModel.inspectManifest(file)
            manifestFile = file
            archiveTitle = inspectedManifest.name || ""
            packName = archiveTitle
            notice = archiveTitle ? "" : libraryModel.jobNotice

            return !!archiveTitle
        }
        const name = libraryModel.previewArchiveName(file,curseOnly)
        archiveTitle = name; confirmed = false
        notice = name ? "" : (curseOnly ? "Выберите локальный ZIP-архив CurseForge." : "Поддерживаются локальные ZIP, MRPACK и манифесты Wither.")
        return !!name
    }
    function showCatalogue() {
        searchText=""; notice=""; chosenSlug=""; liveProject=null; catalogRows=[]; catalogueStale=false; stage="catalogue"
        if(liveCatalog) loadCatalog(0)
        else if(filtered.length) selectProject(filtered[0].slug)
    }
    function editCatalogueQuery(value: string) {
        searchText=value
        if(liveCatalog) {
            libraryModel.clearLiveModpack(); catalogueStale=true; catalogBusy=true
            searchDelay.restart()
        } else if (!filtered.length) {
            chosenSlug=""; releaseIndex=-1
        } else if (!filtered.some(row=>row.slug===chosenSlug)) {
            selectProject(filtered[0].slug)
        }
    }
    function reviewCatalogueRelease() {
        if (stage!=="catalogue" || catalogueStale || catalogBusy || !chosen?.versions?.[releaseIndex]) return
        releaseBack="catalogue"; confirmed=false; packName=chosen.name; stage="release"
    }
    function loadCatalog(page: int) {
        if(!liveCatalog || stage!=="catalogue" || zipImporting) return
        searchDelay.stop(); notice=""
        if(!page) { catalogueStale=true; catalogPage=0; catalogNext=false }
        catalogBusy=libraryModel.searchLiveModpacks(searchText,page)
        if(!catalogBusy) notice="Не удалось начать поиск сборок."
    }
    function selectProject(slug: string): bool {
        if(liveCatalog) {
            if(catalogBusy || catalogueStale || stage!=="catalogue" || !catalogRows.some(row=>row.slug===slug)) return false
            searchDelay.stop(); notice=""; chosenSlug=slug; liveProject=null
            catalogBusy=libraryModel.inspectLiveModpack(slug,false)
            if(!catalogBusy) notice=libraryModel.jobNotice || "Не удалось проверить выпуски."
            return catalogBusy
        }
        if (!projects.find(p=>p.slug===slug)) { notice = "Проект отсутствует в тестовом каталоге."; return false }
        releaseBack = stage; chosenSlug = slug; releaseIndex = 0; confirmed = false; notice = ""
        if (stage !== "catalogue") stage="release"
        return true
    }
    function findLink() {
        if(liveCatalog) {
            if(catalogBusy) return
            notice=""; catalogBusy=libraryModel.inspectLiveModpack(linkText,true)
            if(!catalogBusy) notice=libraryModel.jobNotice || "Проверь ссылку Modrinth."
            return
        }
        const slug = libraryModel.previewModrinthProject(linkText)
        if (!slug) { notice = "Введите ссылку HTTPS на сборку: modrinth.com/modpack/…"; return }
        selectProject(slug)
    }
    readonly property bool archiveSubmitReady: !libraryModel.fixtureMode && (sharedZip
        ? !!archivePreview.fingerprint && (!rawArchive || rawArchiveReady) &&
            (!((downloadsMrpack && !droppedOfficialModrinth) || friendZipOnly) || confirmed)
        : !!inspectedManifest.fingerprint && !!packName.trim())
    function beginMemoryReview() {
        if (stage !== "file" || !archiveSubmitReady || zipImporting || inspectingArchive || catalogBusy) return
        userRamMiB = 0
        notice = ""
        stage = "memory"
    }
    function submit() {
        if(zipImporting || inspectingArchive || catalogBusy) return
        if(libraryModel.readOnly || (!libraryModel.fixtureMode && !["create","file","memory","release"].includes(stage))) return
        const importingFile = stage === "file" || stage === "memory"
        const importMemory = stage === "memory" ? selectedRamMiB : 4096
        if (!libraryModel.fixtureMode && importingFile && (stage !== "memory" || !archiveSubmitReady)) return
        let id = ""
        if (stage === "create" && createAvailable) {
            id = libraryModel.createPackWithMemory(packName,selectedGame,selectedLoader,selectedBuild,selectedRamMiB,autoPrepare)
        } else if (importingFile && !libraryModel.fixtureMode && sharedZip && archivePreview.fingerprint) {
            if (((downloadsMrpack && !droppedOfficialModrinth) || friendZipOnly) && !confirmed) return
            if (rawArchive && !rawArchiveReady) return
            const accepted = folderImport
                ? libraryModel.importLocalPackFolder(manifestFile,packName,archivePreview.fingerprint,
                    rawArchive ? rawGame.trim() : archivePreview.game,
                    rawArchive ? rawLoader : archivePreview.loader,
                    rawArchive ? (rawLoader === "Vanilla" ? "" : rawBuild.trim()) : archivePreview.build,
                    importMemory,archiveReviewToken)
                : rawArchive
                ? libraryModel.importInspectedRawArchive(manifestFile,packName,archivePreview.fingerprint,
                                                        rawGame.trim(),rawLoader,rawLoader === "Vanilla" ? "" : rawBuild.trim(),importMemory,archiveReviewToken)
                : droppedOfficialModrinth && !confirmed && !friendZipOnly
                    ? libraryModel.importOfficialModrinthDrop(manifestFile,packName,archivePreview.fingerprint,importMemory,archiveReviewToken)
                    : libraryModel.importInspectedArchive(manifestFile,packName,curseOnly,archivePreview.fingerprint,importMemory,archiveReviewToken)
            notice = accepted ? "" : libraryModel.jobNotice
            if (accepted) {
                acceptedArchiveReview=true
                backgroundingArchive=true
                backgroundArchiveStarted({
                    title: packName.trim() || archivePreview.name || "Импорт сборки",
                    game: rawArchive ? rawGame.trim() : archivePreview.game || "",
                    loader: rawArchive ? rawLoader : archivePreview.loader || "",
                    build: rawArchive ? (rawLoader === "Vanilla" ? "" : rawBuild.trim()) : archivePreview.build || "",
                    provider: archivePreview.format || ""
                })
                close()
            } else syncZip()
            return
        } else if (importingFile && !libraryModel.fixtureMode && inspectedManifest.fingerprint) {
            id = libraryModel.importManifest(manifestFile,inspectedManifest.fingerprint,packName,importMemory)
        } else if (stage === "file" && archiveTitle && confirmed) {
            // Fixed preview environment; no archive metadata is read here.
            id = libraryModel.addPreviewPack(archiveTitle,"1.21.1",curseOnly?"NeoForge":"Fabric","",
                                             curseOnly?"CurseForge":"",true)
        } else if (stage === "release" && chosen && confirmed) {
            const release = chosen.versions[releaseIndex]
            if(!release) return
            if(liveCatalog) {
                catalogImport=libraryModel.installLiveModpack(release.id,packName)
                notice=catalogImport ? "" : libraryModel.jobNotice
                if(catalogImport) { backgroundArchiveStarted({}); close() }
                return
            }
            if(!libraryModel.fixtureMode) return
            id = libraryModel.addPreviewPack(chosen.name,release.game,release.loader,release.build,"Modrinth",true)
        } else return
        if (!id) { notice = libraryModel.jobNotice || "Не удалось добавить сборку. Проверьте название и очередь."; return }
        if (importingFile) {
            acceptedArchiveReview=true
            archiveReviewCommitted()
        }
        close()
        added(id)
    }
    function goBack() {
        if (stage === "memory") { notice = ""; stage = "file"; return }
        if (stage === "file") archiveReviewAbandoned()
        notice = ""; confirmed = false
        if (stage === "release") { stage = releaseBack; return }
        if(liveCatalog) { searchDelay.stop(); libraryModel.clearLiveModpack(); catalogBusy=false; liveProject=null }
        if (stage === "create" && !testVersions && versionCatalog) versionCatalog.cancel()
        stage = "source"
    }
    parent: Overlay.overlay
    modal: true
    focus: true
    closePolicy: zipImporting ? Popup.NoAutoClose : Popup.CloseOnEscape
    width: Math.min(stage === "catalogue" ? 1160 : stage === "source" ? 520 : (stage === "file" || stage === "memory") ? 740 : 590, parent ? parent.width-28 : 520)
    height: Math.min(stage === "source" ? (linkPanel.visible ? 568 : 435) : stage === "catalogue" ? 922 : stage === "create" ? createForm.implicitHeight+memoryCard.implicitHeight+221 : stage === "file" ? Math.max(390,archiveForm.implicitHeight+154) : stage === "memory" ? Math.max(330,memoryCard.implicitHeight+166) : 465, parent ? parent.height-(stage==="create"?0:24) : 787)
    x: parent ? Math.round((parent.width - width)/2) : 0
    y: parent ? Math.round((parent.height - height)/2) : 0
    leftPadding: 18; rightPadding: 18; topPadding: 9; bottomPadding: 13
    background: Rectangle { radius: 15; color: view.theme[10]; border.color: view.theme[6] }
    header: Item {
        implicitHeight: (view.stage === "file" || view.stage === "memory") ? 69 : 102
        Rectangle {
            x: 18; y: 16; width: 40; height: 40
            radius: 10; color: view.theme[12]; border.color: view.theme[5]
            LibraryGlyph { anchors.centerIn: parent; name: view.stage === "catalogue" ? "ModrinthMark" : view.stage === "source" || view.stage === "create" ? "Add" : "TrayDownload"; ink: view.theme[16]; width: 19; height: 19 }
        }
        WitherDisplayTitle {
            color: view.theme[14]
            anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
            anchors.leftMargin: (view.stage === "file" || view.stage === "memory") ? 68 : 18; anchors.rightMargin: (view.stage === "file" || view.stage === "memory") ? 58 : 18; anchors.topMargin: (view.stage === "file" || view.stage === "memory") ? 22 : 70
            text: view.titleLabel; font.pixelSize: 21; maximumLineCount: 2; elide: Text.ElideRight
        }
        Action { anchors.top: parent.top; anchors.right: parent.right; anchors.margins: 12; text: "×"; Accessible.name: "Закрыть"; flatRail: true; enabled: !view.zipImporting; onClicked: view.close() }
    }
    footer: Item {
        implicitHeight: 55
        RowLayout {
        anchors.right: parent.right; anchors.left: parent.left; anchors.bottom: parent.bottom
        anchors.rightMargin: 7; anchors.leftMargin: 18; anchors.bottomMargin: 14
        spacing: 6
        Item { Layout.fillWidth: true }
        Action {
            objectName: "packEntrySkipArchive"
            visible: view.droppedBatchSize > 1 && (view.stage === "file" || view.stage === "memory")
            enabled: !view.zipImporting
            text: view.english ? "Skip file" : "Пропустить файл"
            onClicked: { view.archiveReviewSkipped(); view.close() }
        }
        Action { visible: !["source","create","catalogue"].includes(view.stage) && !(view.stage === "file" && view.droppedBatchSize > 1); enabled: !view.zipImporting && !view.inspectingArchive; text: view.english ? "Back" : "Назад"; onClicked: view.goBack() }
        Action {
            objectName: "packEntryCancel"
            text: view.droppedBatchSize > 1 ? (view.english ? "Cancel batch" : "Отменить очередь") :
                view.zipImporting ? (view.english ? "Cancel import" : "Отменить импорт") :
                view.stage === "catalogue" ? (view.english ? "Close" : "Закрыть") : (view.english ? "Cancel" : "Отмена")
            enabled: !view.zipImporting || (!view.zipProgress.cancelling && !view.zipProgress.finishing)
            onClicked: view.zipImporting ? view.libraryModel.cancelSharedImport() : view.close()
        }
        Action {
            objectName: "packEntrySubmit"
            Layout.rightMargin: 12
            visible: (view.stage === "source" && linkPanel.visible) || ["create","file","memory","release","catalogue"].includes(view.stage)
            text: view.stage === "source" ? "Найти сборку" : view.stage === "create" ? "Создать" :
                view.stage === "memory" ? (view.english ? "Confirm" : "Подтвердить") : view.stage === "catalogue" ? "Установить версию" : view.stage === "release" ? "Установить" : view.curseOnly && libraryModel.fixtureMode ? (view.english ? "Continue" : "Продолжить") : (view.english ? "Import" : "Импортировать")
            enabled: !view.zipImporting && !view.inspectingArchive && !view.catalogBusy && (view.stage === "source" ? !!view.linkText.trim() : view.stage === "create" ? view.createAvailable :
                view.stage === "catalogue" ? !view.catalogueStale && !!view.chosen?.versions?.[view.releaseIndex] :
                (view.stage === "file" || view.stage === "memory") && !libraryModel.fixtureMode ? view.archiveSubmitReady :
                view.confirmed && (view.stage === "file" ? !!view.archiveTitle : !!view.chosen))
            highlightedAction: true
            onClicked: view.stage === "source" ? view.findLink() : view.stage === "catalogue" ? view.reviewCatalogueRelease() : (view.stage === "file" && !libraryModel.fixtureMode) ? view.beginMemoryReview() : view.submit()
        }
        }
    }
    FileDialog {
        id: picker
        objectName: "packEntryArchivePicker"
        title: view.friendZipOnly ? "Открыть ZIP сборки друга" : view.curseOnly ? "Открыть ZIP CurseForge" : view.modrinthFileOnly ? "Открыть .mrpack Modrinth" : "Открыть сборку"
        nameFilters: view.friendZipOnly ? ["ZIP (*.zip)"] : view.curseOnly ? ["Архив CurseForge (*.zip)"] : view.modrinthFileOnly ? ["Пакет Modrinth (*.mrpack)"] : ["Сборки (*.zip *.mrpack *.with *.withmine.json)"]
        onAccepted: { view.localArchiveDrop = false; view.pickArchive(selectedFile) }
        onRejected: if (view.friendZipOnly && !view.archiveTitle) view.close()
    }
    function pickFolder(folder: url) {
        if(zipImporting || inspectingArchive || libraryModel.fixtureMode || libraryModel.readOnly) return
        showArchive(false)
        localArchiveDrop = false
        folderImport = true
        sharedZip = true
        manifestFile = folder
        archivePreview = libraryModel.previewLocalPackFolder(folder)
        archiveTitle = archivePreview.name || ""
        packName = archiveTitle
        notice = archiveTitle ? "" : qsTr("Не удалось открыть выбранную папку сборки.")
    }
    FolderDialog {
        id: folderPicker
        objectName: "packEntryFolderPicker"
        title: qsTr("Выбрать папку сборки Minecraft")
        onAccepted: view.pickFolder(selectedFolder)
    }
    component Heading: Label { color: view.theme[14]; font.weight: Font.DemiBold; wrapMode: Text.WordWrap }
    component Note: Label { color: view.theme[15]; Layout.fillWidth: true; wrapMode: Text.WordWrap; font.pixelSize: 12 }
    component Action: WButton { theme: view.theme; font.pixelSize: 12 }
    component Field: TextField {
        Layout.fillWidth: true; color: view.theme[14]; placeholderTextColor: view.theme[15]
        background: Rectangle { radius: 8; color: view.theme[11]; border.color: parent.activeFocus ? view.theme[16] : view.theme[5] }
    }
    component Select: WpfSettingsChoice { theme: view.theme;
        Layout.fillWidth: true; palette.buttonText: view.theme[14]; palette.text: view.theme[14]; palette.window: view.theme[3]; palette.base: view.theme[3]
        background: Rectangle { radius: 8; color: view.theme[11]; border.color: view.theme[5] }
    }
    component Tile: Action {
        id: tile
        property string glyph
        property string detail
        property string badge
        implicitHeight: Math.max(61, contentItem.implicitHeight+18)
        Layout.fillWidth: true
        Accessible.name: text
        contentItem: RowLayout {
            spacing: 10
            Rectangle {
                Layout.preferredWidth: 27; Layout.preferredHeight: 27
                radius: 7; color: view.theme[11]
                LibraryGlyph { anchors.centerIn: parent; name: tile.glyph; ink: view.theme[16] }
            }
            ColumnLayout {
                Layout.fillWidth: true; spacing: 4
                RowLayout {
                    Layout.fillWidth: true
                    Heading { text: tile.text; Layout.fillWidth: true; font.pixelSize: 14 }
                    Label { visible: !!tile.badge; text: tile.badge; color: view.theme[16]; font.pixelSize: 10 }
                }
                Note { text: tile.detail }
            }
        }
    }
    contentItem: ScrollView {
        id: scroll
        objectName: "packEntryScroll"
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        contentWidth: availableWidth
        clip: true
        ColumnLayout {
            width: Math.max(0,scroll.availableWidth)
            spacing: 9
            Note {
                objectName: "packEntryBatchPosition"
                visible: view.droppedBatchSize > 1 && (view.stage === "file" || view.stage === "memory")
                color: view.theme[16]
                text: view.english ? ("File " + view.droppedBatchPosition + " of " + view.droppedBatchSize)
                                   : ("Файл " + view.droppedBatchPosition + " из " + view.droppedBatchSize)
            }
            ColumnLayout {
                id: sources
                property bool modrinth: false
                visible: view.stage === "source"
                Layout.fillWidth: true; spacing: 7
                Connections { target: view; function onOpened() { sources.modrinth = false } }
                Note { text: "Выбери, откуда взять сборку Minecraft Java." }
                Tile {
                    objectName: "packEntryCreate"; text: "Создать с нуля"; glyph: "Add"
                    detail: "Выбери версию Minecraft и загрузчик модов."; onClicked: view.chooseCreate()
                }
                Tile {
                    objectName: "packEntryLocal"; text: "Открыть файл"; glyph: "Folder"
                    detail: libraryModel.fixtureMode ? "Импортируй ZIP, MRPACK или манифест Wither с компьютера." : "ZIP Wither или CurseForge, .mrpack Modrinth, манифест .with."; onClicked: view.showArchive(false)
                }
                Tile {
                    objectName: "packEntryLocalFolder"; visible: !libraryModel.fixtureMode && !libraryModel.readOnly
                    text: qsTr("Выбрать папку"); glyph: "Folder"
                    detail: qsTr("Папка .minecraft или сборка Prism. Исходная папка не изменится.")
                    onClicked: folderPicker.open()
                }
                GridLayout {
                    Layout.fillWidth: true; columns: scroll.availableWidth < 380 ? 1 : 2
                    columnSpacing: 7; rowSpacing: 7
                    Tile {
                        objectName: "packEntryModrinth"; text: "Modrinth"; glyph: "ModrinthMark"
                        enabled: !libraryModel.readOnly; detail: (libraryModel.fixtureMode || view.liveCatalog) ? "Каталог или ссылка на проект." : "Импорт локального файла .mrpack."; selected: sources.modrinth
                        onClicked: { if (libraryModel.fixtureMode || view.liveCatalog) { sources.modrinth = true; linkField.forceActiveFocus() }
                                     else { view.showArchive(false); view.modrinthFileOnly = true } }
                    }
                    Tile {
                        objectName: "packEntryCurse"; text: "CurseForge"; glyph: "CurseForgeMark"; badge: "ZIP"
                        enabled: !libraryModel.readOnly; detail: "Импорт скачанной ZIP-сборки."; onClicked: view.showArchive(true)
                    }
                }
                ColumnLayout {
                    id: linkPanel
                    visible: sources.visible && sources.modrinth
                    Layout.fillWidth: true; spacing: 6
                    Action { objectName: "packEntryCatalogue"; text: "Открыть каталог Modrinth"; onClicked: view.showCatalogue() }
                    Note { text: "Ссылка Modrinth" }
                    Field {
                        id: linkField; objectName: "packEntryLink"
                        placeholderText: "https://modrinth.com/modpack/…"; maximumLength: 300
                        text: view.linkText; onTextEdited: view.linkText = text; onAccepted: view.findLink()
                    }
                }
                Note { text: libraryModel.fixtureMode ? "Архив можно перетащить в библиотеку." : "Архив или манифест можно перетащить в библиотеку." }
            }
            ColumnLayout {
                id: createForm
                visible: view.stage === "create"
                Layout.fillWidth: true; spacing: 9
                Note { text: view.english ? "Choose a Minecraft version and mod loader. Choose Vanilla to play without mods." : "Выбери версию Minecraft и загрузчик модов. Без модов выбери Vanilla." }
                ColumnLayout {
                    Layout.fillWidth: true; spacing: 4
                    Note { text: view.english ? "Modpack name" : "Название сборки" }
                    Field {
                        id: nameField; objectName: "packEntryName"; implicitHeight: 34
                        Accessible.name: view.english ? "Modpack name" : "Название сборки"
                        maximumLength: 84; text: view.packName; onTextEdited: view.packName = text
                        background: Rectangle { radius: 8; color: view.theme[4]; border.color: nameField.activeFocus ? view.theme[16] : view.theme[5] }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true; Layout.preferredHeight: 33; spacing: 6
                    CheckBox {
                        id: snapshots; enabled: false; objectName: "packEntrySnapshots"
                        text: view.english ? "Show snapshots" : "Показывать снапшоты"
                        Accessible.description: view.english ? "Snapshot installation is not supported." : "Установка снапшотов не поддерживается."
                        leftPadding: 0; spacing: 9
                        indicator: Rectangle { width: 22; height: 22; radius: 7; anchors.verticalCenter: parent.verticalCenter; color: view.theme[10]; border.color: view.theme[5] }
                        contentItem: Label { text: snapshots.text; leftPadding: 31; font.pixelSize: 13; color: view.theme[15]; verticalAlignment: Text.AlignVCenter }
                    }
                    Label { text: view.english ? "Unavailable" : "Недоступно"; font.pixelSize: 11; color: view.theme[15] }
                    Item { Layout.fillWidth: true }
                }
                RowLayout {
                    Layout.fillWidth: true; Layout.preferredHeight: 33; spacing: 6
                    CheckBox {
                        id: archived; enabled: false; objectName: "packEntryArchived"
                        text: view.english ? "Show Alpha and Beta" : "Показывать Alpha и Beta"
                        Accessible.description: view.english ? "Alpha and Beta installation is not supported." : "Установка Alpha и Beta не поддерживается."
                        leftPadding: 0; spacing: 9
                        indicator: Rectangle { width: 22; height: 22; radius: 7; anchors.verticalCenter: parent.verticalCenter; color: view.theme[10]; border.color: view.theme[5] }
                        contentItem: Label { text: archived.text; leftPadding: 31; font.pixelSize: 13; color: view.theme[15]; verticalAlignment: Text.AlignVCenter }
                    }
                    Label { text: view.english ? "Unavailable" : "Недоступно"; font.pixelSize: 11; color: view.theme[15] }
                    Item { Layout.fillWidth: true }
                }
                ColumnLayout {
                    Layout.fillWidth: true; spacing: 4
                    Note { text: view.english ? "Minecraft version" : "Версия Minecraft" }
                    WpfSettingsChoice {
                        theme: view.theme; Layout.fillWidth: true; implicitHeight: 34
                        id: gamePicker
                        objectName: "packEntryGame"; Accessible.name: view.english ? "Minecraft version" : "Версия Minecraft"
                        Accessible.description: view.english ? "Type to filter, or choose a version from the list." : "Введи часть версии или выбери её из списка."
                        editable: true
                        model: view.games
                        enabled: !view.zipImporting && !view.inspectingArchive && (view.testVersions || view.currentCatalogue)
                        currentIndex: view.games.indexOf(view.selectedGame)
                        contentItem: TextField {
                            id: gameEditor
                            objectName: "packEntryGameEditor"
                            Accessible.name: gamePicker.Accessible.name
                            text: view.gameFilter || view.selectedGame
                            placeholderText: view.versionsBusy && !gamePicker.count
                                ? (view.english ? "Loading…" : "Загрузка…")
                                : (view.english ? "Type or choose a version" : "Введи или выбери версию")
                            maximumLength: 64
                            selectByMouse: true
                            font: gamePicker.font
                            padding: 0
                            color: view.theme[14]
                            placeholderTextColor: view.theme[15]
                            verticalAlignment: Text.AlignVCenter
                            background: null
                            onTextEdited: {
                                view.gameFilter = text
                                if (view.games.length > 0) gamePicker.popup.open()
                                else gamePicker.popup.close()
                            }
                            Keys.onPressed: event => {
                                if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && !gamePicker.popup.visible) {
                                    view.selectExactVersion()
                                    event.accepted = true
                                }
                            }
                        }
                        onActivated: index => {
                            view.chooseGame(index)
                            view.gameFilter = ""
                        }
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true; spacing: 4
                    Note { text: view.english ? "Loader" : "Загрузчик" }
                    WpfSettingsChoice {
                        theme: view.theme; Layout.fillWidth: true; implicitHeight: 34
                        objectName: "packEntryLoader"; Accessible.name: view.english ? "Loader" : "Загрузчик"
                        model: view.loaders
                        currentIndex: view.testVersions || !!view.requestedGame ? view.loaderIndex : -1
                        enabled: view.testVersions || (!!view.versionCatalog && !!view.requestedGame)
                        onActivated: index => view.chooseLoader(index)
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true; spacing: 4
                    visible: view.selectedLoader !== "Vanilla"
                    Note { text: view.english ? "Loader version" : "Версия загрузчика" }
                    WpfSettingsChoice {
                        theme: view.theme; Layout.fillWidth: true; implicitHeight: 34
                        objectName: "packEntryBuild"; Accessible.name: view.english ? "Loader version" : "Версия загрузчика"
                        enabled: count > 0; model: view.labelledBuilds; currentIndex: view.effectiveBuildIndex
                        displayText: currentIndex < 0 ? (view.versionsBusy ? (view.english ? "Loading…" : "Загрузка…") : "") : currentText
                        onActivated: index => view.buildIndex = index
                    }
                }
                WitherCheck { theme: view.theme; visible: libraryModel.fixtureMode; text: "Подготовить сборку сразу"; checked: view.autoPrepare; palette.windowText: view.theme[14]; onToggled: view.autoPrepare = checked }
                Note {
                    objectName: "packEntryVersionsHint"; text: view.versionsHint
                    visible: view.versionsBusy || (!view.testVersions && (!view.versionCatalog || !!view.versionCatalog.notice || !view.games.length ||
                        (!!view.requestedGame && !view.selectedGame) || view.selectedLoader !== "Vanilla"))
                }
                Action {
                    objectName: "packEntryRetryVersions"; text: "Повторить"
                    visible: !view.testVersions && !!view.versionCatalog && !view.versionsBusy && !!view.versionCatalog.notice
                    onClicked: view.retryVersions()
                }
            }
            Rectangle {
                id: memoryCard
                objectName: "packEntryMemoryCard"
                visible: view.stage === "create" || view.stage === "memory"
                Layout.fillWidth: true; Layout.topMargin: view.stage === "create" ? 27 : 2; Layout.bottomMargin: 10
                implicitHeight: ramCardBody.implicitHeight+26
                radius: 16; color: view.theme[3]; border.color: view.theme[5]
                ColumnLayout {
                    id: ramCardBody
                    anchors.fill: parent; anchors.margins: 13; spacing: 7
                    RowLayout {
                        Layout.fillWidth: true
                        Note { text: view.english ? "Memory for Minecraft" : "Память при запуске"; color: view.theme[14]; font.pixelSize: 13; font.weight: Font.DemiBold }
                        Label {
                            objectName: "packEntryMemoryValue"
                            text: view.memoryLabel(view.selectedRamMiB)
                            color: view.theme[16]; font.pixelSize: 17; font.bold: true
                        }
                    }
                    GridLayout {
                        Layout.fillWidth: true; rowSpacing: 4; columnSpacing: 4; columns: width >= 500 ? 6 : width >= 248 ? 3 : width >= 164 ? 2 : 1
                        Repeater {
                            model: view.ramPresets
                            delegate: Action {
                                id: preset
                                required property int index
                                required property int modelData
                                objectName: "packEntryRamPreset" + index
                                readonly property string caption: (view.english ?
                                    ["Life support","Just enough","Office PC","Gaming\nlaptop","Gaming PC","Flagship"] :
                                    ["На последнем\nболте","Дедов комп","Ноутбук","Рабочая\nлошадка","Обычный ПК","Супер-ПК"])[index]
                                text: view.memoryLabel(modelData)
                                selected: view.selectedRamMiB === modelData
                                enabled: modelData <= view.ramLimit
                                Accessible.name: text + " / " + caption.replace("\n"," ")
                                Layout.fillWidth: true; Layout.preferredWidth: 80; Layout.minimumWidth: 0
                                Layout.preferredHeight: Math.max(89, contentItem.implicitHeight + topPadding + bottomPadding); padding: 3; leftPadding: 3; rightPadding: 3
                                background: Rectangle {
                                    radius: 10
                                    color: preset.selected ? view.theme[13] : preset.hovered && preset.enabled ? view.theme[12] : "transparent"
                                    border.color: preset.selected ? view.theme[6] : preset.activeFocus ? view.theme[16] : "transparent"
                                }
                                contentItem: ColumnLayout {
                                    spacing: 1; opacity: preset.enabled ? 1 : 0.46
                                    Image {
                                        Layout.alignment: Qt.AlignHCenter; Layout.preferredWidth: Math.min(51,Math.max(1,preset.width-8)); Layout.preferredHeight: 40
                                        source: "assets/pack/ram-" + preset.index + ".png"; fillMode: Image.PreserveAspectFit; smooth: false
                                    }
                                    Label { text: preset.text; Layout.alignment: Qt.AlignHCenter; font.pixelSize: 12; font.bold: true; color: view.theme[14] }
                                    Text {
                                        objectName: "packEntryRamPresetCaption" + preset.index; text: preset.caption; Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.preferredHeight: Math.max(26, implicitHeight)
                                        horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; elide: Text.ElideNone; textFormat: Text.PlainText
                                        font.pixelSize: 10; font.weight: Font.DemiBold
                                        color: view.theme[16]
                                    }
                                }
                                onClicked: view.selectRam(modelData)
                            }
                        }
                    }
                    Slider {
                        id: ramSlider; objectName: "packEntryRamSlider"
                        Layout.fillWidth: true; Layout.leftMargin: 15; Layout.rightMargin: 15
                        padding: 5; implicitHeight: 23
                        Accessible.name: view.english ? "Minecraft memory limit" : "Память при запуске Minecraft"
                        from: 0; to: view.ramPosition(view.ramLimit); stepSize: 5
                        enabled: view.ramLimit > 512
                        value: view.ramPosition(view.selectedRamMiB)
                        background: Rectangle {
                            x: ramSlider.leftPadding; y: (ramSlider.height-height)/2
                            width: ramSlider.availableWidth; height: 6; radius: 3; color: view.theme[7]
                        }
                        handle: Rectangle {
                            x: ramSlider.leftPadding + ramSlider.visualPosition*(ramSlider.availableWidth-width); y: (ramSlider.height-height)/2
                            width: 14; height: 14; radius: 4; color: view.theme[16]; border.color: view.theme[14]
                        }
                        onMoved: view.selectRamPosition(value)
                    }
                    Note { text: view.english ? "You can change this later in modpack settings." : "Можно изменить позже в настройках сборки."; color: view.theme[16] }
                }
            }
            ColumnLayout {
                id: archiveForm
                objectName: "packEntryArchiveForm"
                visible: view.stage === "file"
                Layout.fillWidth: true; spacing: 9
                Note { text: !libraryModel.fixtureMode ? (view.mrpackDownloadAvailable ? "Выбери локальный архив или манифест. Для .mrpack Wither скачает обязательные клиентские файлы после подтверждения." : "Выбери локальный архив или манифест. Импортируются вложенные файлы.") : view.curseOnly ? "Выбери ZIP, скачанный с CurseForge. Онлайн-каталог CurseForge здесь не используется."
                                          : "Выбери ZIP, MRPACK или манифест Wither. Версию берёт манифест, а не поля формы." }
                Tile {
                    text: view.archiveTitle || "Выбрать файл"
                    detail: !libraryModel.fixtureMode ? (view.sharedZip ? (view.inspectingArchive ? "Проверяем архив…" : (view.rawArchive ? (view.english ? "ZIP without a manifest" : "ZIP без манифеста") : (view.archivePreview.format === "DetectedMods" ? (view.english ? "Detected from mod metadata" : "Определено по метаданным модов") : view.archivePreview.format === "VersionProfile" ? (view.english ? "Launcher profile" : "Профиль из архива") : view.archivePreview.format)) || "Локальный архив") : view.archiveTitle ? "Minecraft " + view.inspectedManifest.game + "   ·   " + view.inspectedManifest.loader + (view.inspectedManifest.build ? " " + view.inspectedManifest.build : "") : view.curseOnly ? ".zip CurseForge" : view.modrinthFileOnly ? ".mrpack Modrinth" : ".zip, .mrpack или .with") : view.archiveTitle ? "Выбран локальный файл. Нажми, чтобы заменить." : "Файл только выбирается, не открывается и не распаковывается."
                    glyph: "Folder"; enabled: !view.zipImporting && !view.inspectingArchive && view.droppedBatchSize <= 1; onClicked: picker.open()
                }
                Note { objectName: "archivePreviewDetails"; visible: view.sharedZip && !!view.archivePreview.fingerprint
                    text: view.rawArchive ? ((view.english ? "Files to import: " : "Файлов к импорту: ") + view.archivePreview.embedded) : "Minecraft " + view.archivePreview.game + " · " + view.archivePreview.loader +
                          (view.archivePreview.build ? " " + view.archivePreview.build : "") +
                          "\nВложенных файлов: " + view.archivePreview.embedded +
                          (view.archivePreview.pending > 0 ? " · Требуют скачивания: " + view.archivePreview.pending : "")
                }
                ColumnLayout {
                    visible: view.rawArchive && !view.friendZipOnly
                    Layout.fillWidth: true; spacing: 5
                    Note {
                        text: view.english
                            ? "Choose the versions required by the modpack."
                            : "Выбери версии, которые указаны в описании сборки."
                    }
                    Note {
                        objectName: "packEntryRawArchiveMetadataWarning"
                        color: "#ff8996"
                        wrapMode: Text.Wrap
                        text: view.english
                            ? "The archive does not specify the game version or loader. Choose them manually."
                            : "В архиве нет метаданных о версии Minecraft и загрузчике. Выбери их вручную."
                    }
                    GridLayout {
                        Layout.fillWidth: true
                        columns: scroll.availableWidth >= 500 ? 3 : scroll.availableWidth >= 350 ? 2 : 1
                        columnSpacing: 10; rowSpacing: 6
                        ColumnLayout {
                            Layout.fillWidth: true; Layout.minimumWidth: 0; spacing: 3
                            Note { text: view.english ? "Loader" : "Загрузчик" }
                            WpfSettingsChoice {
                                objectName: "packEntryRawLoader"; Accessible.name: view.english ? "Loader" : "Загрузчик"
                                theme: view.theme; Layout.fillWidth: true; implicitHeight: 34; enabled: !view.zipImporting
                                model: view.rawLoaderOptions; currentIndex: view.rawLoaderOptions.indexOf(view.rawLoader)
                                displayText: currentIndex < 0 ? (view.english ? "Choose a loader" : "Выбрать") : currentText
                                onActivated: index => view.chooseRawLoader(index)
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true; Layout.minimumWidth: 0; spacing: 3
                            Note { text: "Minecraft" }
                            WpfSettingsChoice {
                                objectName: "packEntryRawGame"; Accessible.name: view.english ? "Minecraft version" : "Версия Minecraft"
                                theme: view.theme; Layout.fillWidth: true; implicitHeight: 34
                                enabled: !view.zipImporting && view.rawGames.length > 0
                                model: view.rawGames; currentIndex: view.rawGames.indexOf(view.rawGame)
                                displayText: currentIndex < 0 ? (view.english ? "Choose a version" : "Выбрать") : currentText
                                onActivated: index => view.chooseRawGame(index)
                            }
                        }
                        ColumnLayout {
                            visible: !!view.rawLoader && view.rawLoader !== "Vanilla"
                            Layout.fillWidth: true; Layout.minimumWidth: 0; spacing: 3
                            Note { text: view.english ? "Exact loader version" : "Версия загрузчика" }
                            WpfSettingsChoice {
                                objectName: "packEntryRawBuild"; Accessible.name: view.english ? "Exact loader version" : "Версия загрузчика"
                                theme: view.theme; Layout.fillWidth: true; implicitHeight: 34
                                enabled: !view.zipImporting && view.rawBuilds.length > 0
                                model: view.rawBuilds; currentIndex: view.rawBuilds.indexOf(view.rawBuild)
                                displayText: currentIndex < 0 ? (view.english ? "Choose a version" : "Выбрать") : currentText
                                onActivated: index => view.rawBuild = view.rawBuilds[index] || ""
                            }
                        }
                    }
                    RowLayout {
                        visible: view.rawVersionsBusy || !!view.rawVersionNotice
                        Layout.fillWidth: true
                        Note { text: view.rawVersionNotice }
                        Action {
                            visible: !view.rawVersionsBusy && !!view.rawVersionNotice && !!view.rawLoader && !view.rawBuild
                            text: view.english ? "Retry" : "Повторить"
                            onClicked: view.retryRawVersions()
                        }
                    }
                }
                Action {
                    visible: view.serverArchiveRoute
                    objectName: "packEntryImportAsServer"
                    Layout.alignment: Qt.AlignLeft
                    text: view.english ? "Import as a server" : "Импортировать как сервер"
                    onClicked: {
                        if (!view.serverArchiveRoute) return
                        const chosen = view.manifestFile
                        view.close()
                        view.serverArchiveRequested(chosen)
                    }
                }
                Note {
                    visible: view.serverArchiveRoute && view.serverNamedArchive &&
                             !view.notice.startsWith("Это серверный архив.")
                    text: view.english ? "The name suggests a server pack. Choose where to import it."
                        : "По названию это может быть серверная сборка. Выбери, куда её импортировать."
                }
                Note {
                    visible: view.rawArchive && view.friendZipOnly
                    text: view.english ? "Import this ZIP from your library instead." : "Импортируй этот ZIP через библиотеку сборок."
                }
                Heading { visible: !libraryModel.fixtureMode && !!view.archiveTitle && (!view.sharedZip || !!view.archivePreview.fingerprint); text: "Название сборки" }
                Field { objectName: "packEntryManifestName"; visible: !libraryModel.fixtureMode && !!view.archiveTitle && (!view.sharedZip || !!view.archivePreview.fingerprint); enabled: !view.zipImporting;
                    placeholderText: view.sharedZip ? "Название из архива" : ""; maximumLength: 84; text: view.packName; onTextEdited: view.packName = text }
                Note { visible: !libraryModel.fixtureMode && !!view.archiveTitle && (!view.sharedZip || !!view.archivePreview.fingerprint); text: view.sharedZip ? (view.downloadsMrpack ? "Wither скачает и проверит обязательные файлы .mrpack." : "Файлы попадут в отдельную сборку в библиотеке.") : "Сборка появится в библиотеке." }
                Note { visible: libraryModel.fixtureMode && !!view.archiveTitle; text: "Параметры импорта будут демонстрационными. Содержимое файла не проверяется." }
                Rectangle {
                    visible: view.friendZipOnly && !!view.archiveTitle
                    Layout.fillWidth: true; radius: 8; color: "#461d2a"; border.color: "#9e4457"
                    implicitHeight: friendRisk.implicitHeight + 18
                    ColumnLayout {
                        id: friendRisk
                        x: 11; y: 9; width: parent.width - 22; spacing: 5
                        Label { Layout.fillWidth: true; text: "ВНИМАНИЕ: СТОРОННИЕ ФАЙЛЫ"; font.bold: true; color: "#ff9ea9"; wrapMode: Text.Wrap }
                        Label {
                            Layout.fillWidth: true; color: "#ffd5d9"; wrapMode: Text.Wrap
                            text: "Моды и скрипты могут содержать вредоносный код. Wither не проверяет их на вирусы. Запускай сборки только от людей, которым доверяешь."
                        }
                    }
                }
                WitherCheck { theme: view.theme;
                    objectName: "packEntryArchiveTrust"; visible: ((libraryModel.fixtureMode || view.friendZipOnly) && !!view.archiveTitle) || (view.downloadsMrpack && !view.droppedOfficialModrinth)
                    text: view.friendZipOnly ? "Понимаю риск и согласен продолжить" : view.downloadsMrpack ? "Доверяю архиву и разрешаю скачать файлы" : "Доверяю источнику сборки"
                    enabled: !view.zipImporting; palette.windowText: view.theme[14]
                    checked: view.confirmed; onToggled: view.confirmed = checked
                }
            }
            Loader {
                active: view.stage === "catalogue"
                visible: active; Layout.fillWidth: true
                Layout.preferredHeight: active ? Math.max(260,view.height-view.header.height-view.footer.height-view.topPadding-view.bottomPadding-2) : 0
                sourceComponent: ModrinthBrowser {
                    theme: view.theme
                    rows: view.filtered
                    project: view.chosen
                    selectedKey: view.chosenSlug
                    releaseIndex: view.releaseIndex
                    query: view.searchText
                    busy: view.catalogBusy
                    stale: view.catalogueStale
                    notice: view.notice
                    hasNext: view.liveCatalog && view.catalogNext
                    onQueryEdited: text => view.editCatalogueQuery(text)
                    onQuerySubmitted: if (view.liveCatalog) view.loadCatalog(0)
                    onProjectPicked: key => view.selectProject(key)
                    onReleasePicked: index => { view.releaseIndex=index; view.confirmed=false }
                    onLoadMore: view.loadCatalog(view.catalogPage+1)
                }
            }
            ColumnLayout {
                visible: view.stage === "release" && !!view.chosen
                Layout.fillWidth: true; spacing: 9
                Rectangle {
                    Layout.fillWidth: true; Layout.preferredHeight: 103; color: view.theme[3]; radius: 9; clip: true
                    Image {
                        anchors.fill: parent; fillMode: Image.PreserveAspectCrop
                        source: view.chosen && view.chosen.cover ? "assets/server/covers/" + view.chosen.cover + "/sunset.jpg" : ""
                        asynchronous: true; opacity: .43; sourceSize.width: 580
                    }
                    Heading { anchors.left: parent.left; anchors.leftMargin: 13; anchors.verticalCenter: parent.verticalCenter; text: view.chosen?.name || ""; font.pixelSize: 22 }
                }
                Heading { text: "Версия сборки" }
                Select {
                    objectName: "packEntryRelease"
                    model: view.chosen?.versions?.map(v=>v.name+"  ·  Minecraft "+v.game+"  ·  "+v.loader) || []
                    enabled: !view.zipImporting
                    currentIndex: view.releaseIndex; onActivated: index => { view.releaseIndex=index; if(view.liveCatalog) view.confirmed=false }
                }
                Heading { visible: view.liveCatalog; text: "Название сборки" }
                Field { visible: view.liveCatalog; enabled: !view.zipImporting; maximumLength: 84
                    text:view.packName; onTextEdited: view.packName=text }
                Note { text: view.liveCatalog ? "Скачиваются файлы выбранного выпуска. Minecraft и Java пока не устанавливаются." : "Сборка может содержать исполняемые моды. Подтверди, что доверяешь источнику." }
                WitherCheck { theme: view.theme;
                    objectName: "packEntryReleaseTrust"; text: "Доверяю источнику сборки"; checked: view.confirmed
                    enabled: !view.zipImporting
                    palette.windowText: view.theme[14]; onToggled: view.confirmed = checked
                }
                Note { text: "Это образец интерфейса. Архив не скачивается." }
            }
            Note {
                visible: view.zipImporting
                text: (view.zipProgress.step || (view.english ? "Reading the archive" : "Читаем содержимое архива")) +
                      (view.zipProgress.progressText ? " · " + view.zipProgress.progressText : "")
            }
            ProgressBar {
                id: archiveProgress
                objectName: "packEntryArchiveProgress"
                visible: view.zipImporting
                Layout.fillWidth: true
                implicitHeight: 8
                padding: 0
                indeterminate: !view.zipProgress.total
                value: view.zipProgress.fraction || 0
                background: Rectangle {
                    radius: height / 2
                    color: Qt.lighter(view.theme[7], 1.12)
                    border.width: 1
                    border.color: Qt.rgba(1, 1, 1, 0.07)
                }
                contentItem: Item {
                    id: archiveProgressContent
                    clip: true
                    property real sweepPhase: 0.5
                    SequentialAnimation on sweepPhase {
                        running: view.visible && archiveProgress.visible &&
                                 archiveProgress.indeterminate && !view.zipProgress.cancelling && view.progressMotion
                        loops: Animation.Infinite
                        NumberAnimation { from: 0; to: 1; duration: 920; easing.type: Easing.InOutSine }
                        NumberAnimation { from: 1; to: 0; duration: 920; easing.type: Easing.InOutSine }
                    }
                    Rectangle {
                        width: archiveProgressContent.width * (archiveProgress.indeterminate ? 0.22 : archiveProgress.position)
                        height: archiveProgressContent.height
                        x: archiveProgress.indeterminate
                           ? (archiveProgressContent.width - width) * (view.progressMotion && !view.zipProgress.cancelling
                              ? archiveProgressContent.sweepPhase : 0.5)
                           : (archiveProgress.mirrored ? archiveProgressContent.width - width : 0)
                        radius: Math.min(width, height) / 2
                        gradient: Gradient {
                            GradientStop { position: 0; color: "#a6ebff" }
                            GradientStop { position: 0.48; color: "#73cbe7" }
                            GradientStop { position: 1; color: "#519fca" }
                        }
                    }
                }
            }
            Note { visible: !!view.notice && view.stage!=="catalogue"; text: view.notice; color: view.theme[18] }
        }
    }
}
