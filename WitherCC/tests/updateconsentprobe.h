#pragma once
// Private QML path: do not make available from release or from normal Settings.
#include <windows.h>

namespace UpdateConsentProbe {
inline constexpr char qml[]=R"wdiag(
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Wither
WDialog {
    id: review
    required property var hostWindow
    required property string targetPath
    parent: hostWindow.contentItem
    theme: hostWindow.theme
    objectName: "updateConsent"
    title: "Обновление Wither"
    emblem: "TrayDownload"
    property int decision: 0
    onAccepted: decision = allow.checked ? 1 : 2
    onRejected: decision = 2
    onClosed: if (decision === 0) decision = 2
    contentItem: ColumnLayout {
        spacing: 10
        Label {
            text: "WITHER 0.1.98 → 0.1.99"
            color: review.theme[16]; font.bold: true; font.pixelSize: 13
        }
        Label {
            Layout.fillWidth: true; wrapMode: Text.Wrap
            text: "Подпись пакета проверена. Обновлятор дождётся закрытия Wither. Сборки, миры и настройки останутся на месте."
            color: review.theme[14]; font.pixelSize: 13
        }
        Label {
            Layout.fillWidth: true; wrapMode: Text.WrapAnywhere
            text: "Тестовая копия:\n" + review.targetPath
            color: review.theme[15]; textFormat: Text.PlainText
        }
        CheckBox {
            id: allow
            objectName: "updateConsentCheck"
            text: "Обновить только эту тестовую копию"
            Layout.fillWidth: true
            implicitHeight: 34
            indicator: Rectangle {
                x: allow.leftPadding; y: Math.round((allow.height-height)/2)
                width: 18; height: 18; radius: 5
                color: allow.checked ? review.theme[16] : review.theme[13]
                border.color: allow.activeFocus || allow.hovered || allow.checked ? review.theme[16] : review.theme[6]
                Text {
                    anchors.centerIn: parent
                    visible: allow.checked; text: "✓"
                    color: review.theme[17]; font.pixelSize: 13; font.bold: true
                }
            }
            contentItem: Label {
                leftPadding: allow.indicator.width+8
                text: allow.text; color: review.theme[14]
                verticalAlignment: Text.AlignVCenter
                textFormat: Text.PlainText
            }
        }
    }
    footer: RowLayout {
        spacing: 8
        Item { Layout.fillWidth: true }
        WButton {
            objectName: "updateConsentCancel"
            theme: review.theme; text: "Отмена"
            Layout.bottomMargin: 14
            onClicked: review.reject()
        }
        WButton {
            objectName: "updateConsentApply"
            theme: review.theme; text: "Обновить и перезапустить"
            Layout.bottomMargin: 14; Layout.rightMargin: 16
            Layout.minimumWidth: 196
            enabled: allow.checked
            highlightedAction: true
            onClicked: review.accept()
        }
    }
}
)wdiag";
inline bool output(const char *line) {return std::fputs(line,stdout)>=0 && std::fflush(stdout)==0;}
inline int run(QGuiApplication &app,QQmlApplicationEngine &engine,QQuickWindow *window,const QString &profile) {
    const auto action=qgetenv("WITHER_CONSENT_LAB_ACTION");
    if(action!="approve" && action!="cancel" && action!="escape" && action!="dismiss" && action!="window-close") return 110;
    QDir slot(QCoreApplication::applicationDirPath());
    if(!slot.cdUp() || slot.dirName()!="active" || !window) return 111;
    QDir root(slot);
    if(!root.cdUp() || !root.dirName().startsWith("WitherCC-rollback-lab-") ||
       !PackFiles::plainDirectoryTree(root.path()) ||
       QFileInfo(profile).canonicalFilePath()!=QFileInfo(root.filePath("old-profile")).canonicalFilePath() ||
       QFileInfo(profile).fileName()!="old-profile" || !QFileInfo(root.filePath("lab-owner")).isFile()) return 112;
    bool themeOk=false;
    const int theme=qgetenv("WITHER_CONSENT_LAB_THEME").toInt(&themeOk);
    if(!themeOk || theme<0 || theme>=5 || !window->setProperty("currentTheme",theme)) return 113;
    QQmlComponent component(&engine);
    component.setData(qml,QUrl(QStringLiteral("qrc:/qt/qml/Wither/UpdateConsentTest.qml")));
    std::unique_ptr<QObject> dialog(component.createWithInitialProperties({
        {"hostWindow",QVariant::fromValue(window)},{"targetPath",QDir::toNativeSeparators(slot.path())}}));
    if(!dialog) {std::fprintf(stderr,"%s",qPrintable(component.errorString()));return 114;}
    auto *accept=dialog->findChild<QObject*>("updateConsentApply");
    auto *decline=dialog->findChild<QObject*>("updateConsentCancel");
    auto *check=dialog->findChild<QObject*>("updateConsentCheck");
    if(!accept || !decline || !check || !QMetaObject::invokeMethod(dialog.get(),"open")) return 115;

    bool reported=false,controllerClose=false;
    QTimer monitor;
    monitor.setInterval(20);
    QObject::connect(&monitor,&QTimer::timeout,&app,[&]{
        const int decision=dialog->property("decision").toInt();
        if(!reported && decision) {
            if(!output(decision==1?"ALLOW\n":"DECLINE\n")) {app.exit(116);return;}
            reported=true;
        }
        if(!reported) return;
        const HANDLE input=GetStdHandle(STD_INPUT_HANDLE);
        DWORD bytes=0;
        if(!input || input==INVALID_HANDLE_VALUE || !PeekNamedPipe(input,nullptr,0,nullptr,&bytes,nullptr)){
            app.exit(117);return;
        }
        if(bytes<6) return;
        char line[6]; DWORD n=0;
        if(bytes!=6 || !ReadFile(input,line,6,&n,nullptr) || n!=6 || QByteArrayView(line,6)!="close\n"){
            app.exit(117);return;
        }
        controllerClose=true;
        if(!window->close() || window->isVisible()) {app.exit(118);return;}
        if(!output("CLOSED\n")) {app.exit(119);return;}
        app.exit(0);
    });
    monitor.start();
    QTimer::singleShot(240,&app,[&]{
        if(!dialog->property("visible").toBool() || !window->isVisible() || accept->property("enabled").toBool() ||
           check->property("checked").toBool()) {app.exit(120);return;}
        const auto shot=window->grabWindow();
        if(shot.isNull() || !shot.save(root.filePath("consent.png"))) {app.exit(121);return;}
        if(action=="window-close") {
            if(!window->close() || window->isVisible()) {app.exit(122);return;}
            if(!output("DISMISSED\n")) {app.exit(119);return;}
            app.exit(0);
        } else if(action=="cancel") {
            if(!QMetaObject::invokeMethod(decline,"click")) app.exit(123);
        } else if(action=="dismiss") {
            if(!QMetaObject::invokeMethod(dialog.get(),"reject")) app.exit(123);
        } else if(action=="escape") {
            QKeyEvent press(QEvent::KeyPress,Qt::Key_Escape,Qt::NoModifier);
            QKeyEvent release(QEvent::KeyRelease,Qt::Key_Escape,Qt::NoModifier);
            QCoreApplication::sendEvent(window,&press);
            QCoreApplication::sendEvent(window,&release);
        } else {
            if(!QMetaObject::invokeMethod(accept,"click") || dialog->property("decision").toInt()!=0 ||
               !QMetaObject::invokeMethod(check,"click") || !accept->property("enabled").toBool() ||
               !QMetaObject::invokeMethod(accept,"click")) app.exit(124);
        }
    });
    QTimer::singleShot(21000,&app,[&]{app.exit(controllerClose?125:126);});
    window->requestUpdate();
    return app.exec();
}
}
