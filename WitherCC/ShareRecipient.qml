import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

WDialog {
    id: view
    property var service: null
    property string assetId: ""
    property string assetName: ""
    property bool screenshot: false
    property bool accountReady: false
    property string localNote: ""
    property string pickedId: ""
    signal delivered()
    objectName: "ShareRecipientDialog"
    title: screenshot ? "Отправить скриншот другу" : "Отправить сборку другу"
    emblem: "TrayDownload"
    width: Math.min(540,parent ? parent.width-28 : 540)
    closePolicy: service?.outgoingBusy ? Popup.NoAutoClose : Popup.CloseOnEscape
    function showFor(key: string, name: string, isPicture: bool): bool {
        if (!accountReady || !service || !key || visible || service.outgoingBusy) return false
        assetId=key; assetName=name; screenshot=isPicture; localNote=""
        pickedId=""; recipient.currentIndex=-1
        open()
        service.loadShareFriends()
        return true
    }
    function submit(): bool {
        if (!visible || !accountReady || !service || service.outgoingBusy || !pickedId) return false
        const ok=screenshot ? service.sendGalleryScreenshot(pickedId,assetId) :
                              service.sendPackToFriend(pickedId,assetId)
        if (!ok) localNote="Не удалось начать. Обнови список друзей и проверь выбранный файл."
        return ok
    }
    onRejected: if (service?.outgoingBusy) service.cancelOutgoingShare()
    onClosed: if (service?.canRetryShare) service.cancelOutgoingShare()
    onAccountReadyChanged: if (!accountReady && visible) close()
    Connections {
        target: view.service || null
        ignoreUnknownSignals: true
        function onOutgoingDelivered() {
            if (!view.visible) return
            view.delivered()
            view.close()
        }
    }
    contentItem: ColumnLayout {
        spacing: 10
        Label {
            Layout.fillWidth: true; color: view.theme[14]; font.bold: true
            text: view.assetName; textFormat: Text.PlainText; wrapMode: Text.Wrap
        }
        Label {
            Layout.fillWidth: true; color: view.theme[15]
            text: view.screenshot ? "Отправится оригинал выбранного снимка, до 20 МБ." :
                "Отправится ZIP с модами, конфигами и ресурсами выбранной сборки. Миры, аккаунты и журналы не включаются."
            wrapMode: Text.Wrap
        }
        WpfSettingsChoice {
            id: recipient
            objectName: "ShareRecipientPicker"
            Layout.fillWidth: true; theme: view.theme
            textRole: "nick"; valueRole: "id"
            model: view.service?.shareFriends || []
            enabled: count>0 && !view.service?.outgoingBusy && !view.service?.canRetryShare
            displayText: view.pickedId ? currentText : "Кому отправить в Wither?"
            onActivated: view.pickedId=String(currentValue || "")
        }
        Label {
            objectName: "ShareRecipientStatus"
            Layout.fillWidth: true; color: view.theme[15]
            text: view.service?.outgoingNotice || view.localNote
            textFormat: Text.PlainText; wrapMode: Text.Wrap; visible: !!text
        }
        ProgressBar { Layout.fillWidth: true; indeterminate: true; visible: !!view.service?.outgoingBusy }
        Flow {
            Layout.fillWidth: true; spacing: 7
            WButton {
                theme: view.theme; text: view.service?.outgoingBusy ? "Остановить" : "Закрыть"
                onClicked: {
                    if (view.service?.outgoingBusy || view.service?.canRetryShare) view.service.cancelOutgoingShare()
                    if (!view.service?.outgoingBusy) view.close()
                }
            }
            WButton {
                theme: view.theme; text: "Обновить список"
                enabled: !view.service?.outgoingBusy
                onClicked: { view.localNote=""; view.pickedId=""; view.service.loadShareFriends() }
            }
            WButton {
                objectName: "ShareRecipientSend"; theme: view.theme; highlightedAction: true
                text: view.service?.canRetryShare ? "Повторить отправку" : "Отправить"
                enabled: view.accountReady && !view.service?.outgoingBusy && (!!view.service?.canRetryShare || !!view.pickedId)
                onClicked: {
                    if (view.service.canRetryShare) view.service.retryShare()
                    else view.submit()
                }
            }
        }
    }
}

