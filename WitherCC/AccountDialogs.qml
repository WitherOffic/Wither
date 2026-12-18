import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Dialogs as Native

Dialog {
    id: form
    objectName: "accountDialogs"
    required property var theme
    required property var modelState
    required property var renderer
    required property var currentSkin
    readonly property var effectiveSkin: (draft && draft.front ? draft : currentSkin) || ({})
    property string mode: ""
    property var draft: ({})
    property url pickedFile: ""
    property string error: ""
    property bool canActivate: false
    property string origin: ""
    property bool uploadRequested: false
    readonly property var liveSkin: modelState.online && !modelState.fixtureMode ? (modelState.auth || null) : null
    readonly property bool skinUploading: !!liveSkin?.skinUploadBusy
    readonly property string otherAccount: "Другой аккаунт · открыть браузер"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(parent.width - 30, mode === "skin" ? 510 : 482)
    height: Math.min(parent.height - 30, implicitHeight)
    padding: 18
    modal: true
    closePolicy: Popup.CloseOnEscape
    background: Rectangle { radius: 15; color: form.theme[3]; border.color: form.theme[7] }

    function showMode(kind: string) {
        if (modelState.busy) return
        mode = kind
        origin = modelState.nickname
        canActivate = modelState.online || modelState.saved.length > 0
        error = ""
        nick.text = kind === "local" ? modelState.offlineName : ""
        activate.checked = canActivate
        privacy.checked = modelState.discoverable
        reset.checked = false
        arms.currentIndex = currentSkin?.slim ? 1 : 0
        accountChoice.currentIndex = 0
        uploadRequested = false
        draft = ({})
        pickedFile = ""
        open()
        if (kind === "local") nick.forceActiveFocus()
    }
    function choosePng(file: url) {
        pickedFile = file
        refreshDraft()
    }
    function refreshDraft() {
        if (String(pickedFile) !== "") draft = renderer.fromPng(pickedFile, arms.currentIndex === 1)
        else return
        reset.checked = false
        error = draft.front ? "Скин готов к сохранению." : "Выбери PNG 64 × 64 или 64 × 32."
    }
    function submit() {
        if (modelState.busy || modelState.nickname !== origin) { close(); return }
        if (mode === "local") {
            if (!modelState.saveLocal(nick.text, !canActivate || activate.checked)) {
                error = modelState.validNick(nick.text) ? modelState.notice : "Нужны 3–16 символов: русские или латинские буквы, цифры и подчёркивание."
                nick.forceActiveFocus()
                return
            }
        } else if (mode === "accounts") {
            modelState.beginAccount(accountChoice.currentText)
        } else if (mode === "visibility") {
            modelState.saveVisibility(privacy.checked)
        } else if (mode === "skin") {
            if (!draft.front && !reset.checked) { error = "Сначала выбери скин."; return }
            if (liveSkin) {
                if (typeof liveSkin.uploadProfileSkin !== "function") { error="Отправка скина пока недоступна."; return }
                if (!draft.sourcePng || skinUploading) return
                uploadRequested = liveSkin.uploadProfileSkin(draft.sourcePng,arms.currentIndex === 1)
                if (!uploadRequested) error=liveSkin.skinUploadNotice || "Не удалось начать загрузку."
                else error="Загружаем скин в Minecraft…"
                return
            }
            if (!modelState.saveSkin(reset.checked ? ({}) : draft)) { error=modelState.notice; return }
        }
        close()
    }
    Connections {
        target: form.liveSkin
        ignoreUnknownSignals: true
        function onSkinUploadFinished(success) {
            if (!form.visible || !form.uploadRequested || form.mode !== "skin") return
            form.uploadRequested=false
            if (success) form.close()
            else form.error=form.liveSkin?.skinUploadNotice || "Скин не удалось применить."
        }
    }
    onClosed: {
        nick.text = ""; pickedFile = ""; draft = ({}); uploadRequested = false
        origin = ""; error = ""
    }
    Native.FileDialog {
        id: picker
        title: "Выбрать PNG"
        nameFilters: ["PNG (*.png)"]
        onAccepted: if (form.visible && form.mode === "skin") form.choosePng(selectedFile)
    }
    header: Label {
        padding: 18
        bottomPadding: 8
        color: form.theme[14]
        font.pixelSize: 24
        font.bold: true
        text: form.mode === "local" ? "Локальный профиль" : form.mode === "accounts" ? "Аккаунты Microsoft" : form.mode === "visibility" ? "Видимость профиля" : form.modelState.online ? "Сменить скин Minecraft Java" : "Локальный скин"
        elide: Text.ElideRight
    }
    component CompactAction: WButton {
        theme: form.theme
        implicitHeight: 30; font.pixelSize: 12; font.weight: Font.DemiBold
        leftPadding: 10; rightPadding: 10; topPadding: 0; bottomPadding: 0
    }
    component AccountCheck: CheckBox {
        id: check
        Layout.fillWidth: true
        text: ""
        implicitHeight: Math.max(26,contentItem.implicitHeight+4)
        leftPadding: 0; topPadding: 0; bottomPadding: 0; spacing: 8
        indicator: Rectangle {
            x: check.leftPadding; anchors.verticalCenter: parent.verticalCenter
            width: 16; height: 16; radius: 4
            border.color: check.activeFocus || check.checked ? form.theme[16] : form.theme[6]
            color: check.checked ? form.theme[16] : form.theme[4]
            LibraryGlyph { visible: check.checked; name: "Check"; width: 13; height: 13; ink: form.theme[17]; anchors.centerIn: parent }
        }
        contentItem: Text {
            text: check.text; color: form.theme[14]; font.pixelSize: 12
            leftPadding: check.indicator.width+check.spacing
            verticalAlignment: Text.AlignVCenter
            wrapMode: Text.Wrap
        }
    }
    footer: RowLayout {
        spacing: 6
        Item { Layout.fillWidth: true }
        CompactAction { text: "Отмена"; onClicked: form.close() }
        CompactAction {
            highlightedAction: true
            text: form.mode === "accounts" ? "Продолжить" : form.mode === "skin" && form.modelState.online ? (form.skinUploading ? "Загрузка…" : "Применить к аккаунту") : form.mode === "visibility" ? "Закрыть" : "Сохранить"
            enabled: !form.skinUploading && (form.mode !== "skin" || !form.liveSkin || (typeof form.liveSkin.uploadProfileSkin === "function" && !!form.draft.sourcePng))
            onClicked: form.submit()
        }
        Item { Layout.preferredWidth: 12; Layout.preferredHeight: 43 }
    }
    contentItem: ScrollView {
        clip: true
        contentWidth: availableWidth
        ColumnLayout {
            width: parent.width
            spacing: 9
            Copy {
                text: form.mode === "local" ? "Локальная игра без синхронизации. Аккаунт Microsoft останется в списке «Аккаунты»." :
                      form.mode === "accounts" ? (form.modelState.fixtureMode ? "Сохранённые аккаунты повторно проверяются в Minecraft Services. Здесь только тестовые аккаунты." : Qt.platform.os === "windows" ? "Wither сохраняет вход для текущего пользователя и заново проверяет аккаунт при запуске." : "Вход Microsoft действует до закрытия Wither. При следующем запуске потребуется войти снова.") :
                      form.mode === "skin" ? (form.modelState.online ? "Скин заменится в профиле " + form.modelState.nickname + " в Minecraft Java." : "Выбери PNG. Скин сохранится в Wither, но не попадёт на серверы Minecraft.") :
                      "Настройка применяется только в предпросмотре."
            }
            Copy { visible: form.mode === "accounts" || form.mode === "local"; text: form.mode === "accounts" ? "Аккаунт" : "Ник" }
            WpfSettingsChoice { id: accountChoice; theme: form.theme; objectName: "profileAccountChoice"; visible: form.mode === "accounts"; Layout.fillWidth: true; model: form.modelState.saved.concat([form.otherAccount]); Accessible.name: "Аккаунт Microsoft" }
            Field {
                id: nick; objectName: "profileLocalNicknameInput"; visible: form.mode === "local"
                Accessible.name: "Ник локального профиля"
                implicitHeight: 40; leftPadding: 13; rightPadding: 13
                placeholderText: "Например, Ёжик_101"; maximumLength: 64
                onTextEdited: form.error = ""
                onAccepted: form.submit()
            }
            Copy { visible: form.mode === "local"; text: "3–16 символов: русские или латинские буквы, цифры и подчёркивание." }
            AccountCheck { id: activate; objectName: "profileMakeLocalActive"; visible: form.mode === "local" && form.canActivate; text: "Сделать локальный профиль активным"; palette.windowText: form.theme[14] }
            AccountCheck { id: privacy; visible: form.mode === "visibility"; text: "Показывать мой публичный профиль"; palette.windowText: form.theme[14] }
            CompactAction {
                visible: form.mode === "skin"; enabled: !form.skinUploading
                text: "Выбрать PNG"; wpfGlyph: "TrayDownload"; onClicked: picker.open()
            }
            Copy { visible: form.mode === "skin" && form.modelState.online; text: "Модель рук" }
            WpfSettingsChoice {
                id: arms; visible: form.mode === "skin" && form.modelState.online
                theme: form.theme; Layout.fillWidth: true; objectName: "profileSkinArms"
                model: ["Обычные · Steve","Узкие · Alex"]; enabled: !form.skinUploading
                Accessible.name: "Модель рук"; onActivated: form.refreshDraft()
            }
            RowLayout {
                visible: form.mode === "skin"; Layout.fillWidth: true
                Repeater {
                    model: ["Спереди","Сзади"]
                    delegate: Rectangle {
                        required property int index
                        required property string modelData
                        Layout.fillWidth: true; Layout.preferredHeight: 174
                        color: form.theme[4]; radius: 9; border.color: form.theme[5]
                        Image {
                            objectName: index === 0 ? "skinPreviewFront" : "skinPreviewBack"
                            anchors.horizontalCenter: parent.horizontalCenter; y: 8
                            width: 66; height: 132
                            source: form.effectiveSkin[index === 0 ? "front" : "back"] || ""
                            fillMode: Image.PreserveAspectFit; smooth: false; mipmap: false; cache: false
                        }
                        Label { anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 8; text: modelData; color: form.theme[15] }
                    }
                }
            }
            AccountCheck { id: reset; visible: form.mode === "skin" && !form.modelState.online; text: "Сбросить локальный скин"; palette.windowText: form.theme[14] }
            Copy { visible: form.error !== "" || form.mode === "skin"; text: form.error || ((form.currentSkin && form.currentSkin.front) ? "Текущий скин" : "Выбери PNG, чтобы увидеть скин целиком.") }
        }
    }
    component Field: TextField { Layout.fillWidth: true; color: form.theme[14]; placeholderTextColor: form.theme[15]; selectByMouse: true; background: Rectangle { color: form.theme[4]; radius: 7; border.color: parent.activeFocus ? form.theme[16] : form.theme[5] } }
    component Copy: Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: form.theme[15] }
}
