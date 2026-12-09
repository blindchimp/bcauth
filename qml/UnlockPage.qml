import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Page {
    padding: 24
    background: Rectangle { color: "transparent" }

    ColumnLayout {
        anchors.fill: parent
        spacing: 12

        Item { Layout.fillHeight: true }

        Label {
            text: "Unlock vault"
            font.pixelSize: 30
            font.bold: true
        }

        Label {
            text: app.vaultPath
            color: "#9aa4af"
            wrapMode: Text.WrapAnywhere
            Layout.fillWidth: true
        }

        TextField {
            id: password
            placeholderText: "Password"
            echoMode: TextInput.Password
            Layout.fillWidth: true
            onAccepted: unlockButton.clicked()
        }

        Button {
            id: unlockButton
            text: "Unlock"
            Layout.fillWidth: true
            enabled: !app.busy
            onClicked: {
                app.unlock(password.text)
                password.text = ""
            }
        }

        BusyIndicator {
            running: app.busy
            Layout.alignment: Qt.AlignHCenter
        }

        Label {
            text: app.status
            visible: text.length > 0
            color: "#9aa4af"
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }

        Button {
            text: "Use a different vault"
            Layout.fillWidth: true
            onClicked: {
                password.text = ""
                app.clearVaultPath()
            }
        }

        Item { Layout.fillHeight: true }
    }

    onVisibleChanged: {
        if (!visible)
            password.text = ""
    }
}
