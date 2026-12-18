import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ColumnLayout {
    id: projectBody
    required property var cardState
    required property var theme
    required property string game
    signal enlargePhoto(string source)
    component Head: Label { color: projectBody.theme[14]; font.weight: Font.DemiBold; wrapMode: Text.WordWrap }
    component Note: Label { color: projectBody.theme[15]; Layout.fillWidth: true; wrapMode: Text.WordWrap; font.pixelSize: 12 }
    component Action: WButton { theme: projectBody.theme; font.pixelSize: 12 }
    required property real availableHeight
    readonly property var versionChoice: versionSelect.currentIndex>=0 && versionSelect.currentIndex<cardState.choices.length ? cardState.choices[versionSelect.currentIndex] : null
    function focusVersion() { if(cardState.choices.length) versionSelect.forceActiveFocus() }
    function resetVersion(moveFocus) {
        versionSelect.currentIndex=cardState.choices.length ? 0 : -1
        if(moveFocus) focusVersion()
    }
    Layout.fillWidth: true
    Head { objectName: "packContentModrinthDetailsTitle"; text: projectBody.cardState.details.title || ""; textFormat: Text.PlainText
        font.pixelSize: 23; Layout.fillWidth: true; maximumLineCount: 2; elide: Text.ElideRight }
    Note { text: projectBody.cardState.details.summary || ""; textFormat: Text.PlainText
        visible: text.length>0; maximumLineCount: 2; elide: Text.ElideRight }
    Rectangle {
        visible: projectBody.cardState.captions.length>0
        Layout.fillWidth: true
        implicitHeight: projectBody.availableHeight
        radius: 8; color: projectBody.theme[17]; border.color: projectBody.theme[6]
        Image {
            anchors.fill: parent; anchors.margins: 6
            source: projectBody.cardState.photoSource
            fillMode: Image.PreserveAspectFit; cache: false
            Accessible.name: "Скриншот проекта"
        }
        Note {
            anchors.centerIn: parent; visible: !projectBody.cardState.photoSource
            text: projectBody.cardState.photoPending ? "Загружаем изображение…" : "Изображение недоступно."
        }
    }
    Flow {
        Layout.fillWidth: true; spacing: 6
        Action {
            objectName: "packContentModrinthPreviousImage"; text: "‹"; implicitWidth: 35
            visible: projectBody.cardState.captions.length>0; enabled: projectBody.cardState.photoIndex>0
            Accessible.name: "Предыдущий скриншот"
            onClicked: projectBody.cardState.showPhoto(projectBody.cardState.photoIndex-1)
        }
        Action {
            objectName: "packContentModrinthNextImage"; text: "›"; implicitWidth: 35
            visible: projectBody.cardState.captions.length>0; enabled: projectBody.cardState.photoIndex+1<projectBody.cardState.captions.length
            Accessible.name: "Следующий скриншот"
            onClicked: projectBody.cardState.showPhoto(projectBody.cardState.photoIndex+1)
        }
        Note {
            objectName: "packContentModrinthImageCaption"
            visible: projectBody.cardState.photoIndex>=0 && projectBody.cardState.photoIndex<projectBody.cardState.captions.length
            width: Math.min(165,implicitWidth); height: 34; elide: Text.ElideRight
            wrapMode: Text.NoWrap; verticalAlignment: Text.AlignVCenter; textFormat: Text.PlainText
            text: visible ? (projectBody.cardState.photoIndex+1) + " / " + projectBody.cardState.captions.length +
                  (projectBody.cardState.captions[projectBody.cardState.photoIndex] ? " · " + projectBody.cardState.captions[projectBody.cardState.photoIndex] : "") : ""
        }
        Action {
            objectName: "packContentModrinthEnlargeImage"
            text: "Увеличить"; visible: projectBody.cardState.captions.length>0; enabled: !!projectBody.cardState.photoSource
            onClicked: projectBody.enlargePhoto(projectBody.cardState.photoSource)
        }
    Action {
        objectName: "packContentModrinthWebsite"
        text: "Открыть на Modrinth"
        enabled: /^[A-Za-z0-9]{8}$/.test(projectBody.cardState.details.project || "")
        onClicked: {
            if(!enabled || !projectBody.cardState.currentScope()) return
            const kind = projectBody.cardState.kindSnapshot===1 ? "mod" : projectBody.cardState.kindSnapshot===3 ? "shader" : "resourcepack"
            if(!Qt.openUrlExternally("https://modrinth.com/" + kind + "/" + projectBody.cardState.details.project))
                projectBody.cardState.websiteError("Не удалось открыть браузер.")
        }
    }
    }
    Head { text: "Версия для установки"; font.pixelSize: 13 }
    WpfSettingsChoice { theme: projectBody.theme;
        id: versionSelect; objectName: "packContentModrinthVersions"
        Layout.fillWidth: true; implicitHeight: 35
        enabled: projectBody.cardState.choices.length>0; textRole: "label"; model: projectBody.cardState.choices
        Accessible.name: "Версия для установки"
        palette.text: projectBody.theme[14]; palette.buttonText: projectBody.theme[14]; palette.window: projectBody.theme[3]; palette.base: projectBody.theme[3]
        contentItem: Label { text: versionSelect.displayText; color: projectBody.theme[14]; textFormat: Text.PlainText
            verticalAlignment: Text.AlignVCenter; leftPadding: 8; rightPadding: 24; elide: Text.ElideRight }
        indicator: Item {
            x: versionSelect.width-24; width: 20; height: versionSelect.height
            Label { anchors.centerIn: parent; text: "⌄"; font.pixelSize: 16; color: projectBody.theme[14] }
        }
        background: Rectangle { radius: 8; color: projectBody.theme[17]
            border.color: versionSelect.activeFocus ? projectBody.theme[16] : projectBody.theme[6] }
    }
    RowLayout {
        visible: !!projectBody.versionChoice; Layout.fillWidth: true
        Note { text: "Minecraft\n" + projectBody.game }
        Note { text: "Загрузчик\n" + (projectBody.versionChoice ? (projectBody.versionChoice.loaders || "Не указан") : ""); textFormat: Text.PlainText }
        Note { text: "Канал\n" + (projectBody.versionChoice ? projectBody.versionChoice.channel : "") }
    }
    Note { objectName: "packContentModrinthSelectedFile"; visible: !!projectBody.versionChoice; textFormat: Text.PlainText
        text: projectBody.versionChoice ? "Файл\n" + projectBody.versionChoice.file + "  ·  " + projectBody.versionChoice.size : "" }
    Note { visible: !projectBody.cardState.choices.length; text: "Нет подходящей версии для скачивания." }
    Note { visible: !!projectBody.cardState.details.more; text: "Показаны первые 100 подходящих версий. Для другой версии вставь прямую ссылку." }
}
