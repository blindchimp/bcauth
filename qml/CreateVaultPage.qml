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
            text: "Create vault"
            font.pixelSize: 30
            font.bold: true
        }

        Label {
            text: "Vault file:\n" + app.vaultPath
            color: "#9aa4af"
            wrapMode: Text.WrapAnywhere
            Layout.fillWidth: true
        }

        TextField {
            id: password
            placeholderText: "Password"
            echoMode: TextInput.Password
            Layout.fillWidth: true
            onAccepted: createButton.clicked()
        }

        TextField {
            id: confirmation
            placeholderText: "Confirm password"
            echoMode: TextInput.Password
            Layout.fillWidth: true
            onAccepted: createButton.clicked()
        }

        Label {
            text: "There is no password recovery. If you forget this password, "
                  + "the vault cannot be opened."
            color: "#ffb4a9"
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }

        Button {
            id: createButton
            text: "Create vault"
            Layout.fillWidth: true
            enabled: !app.busy
            onClicked: {
                app.createVault(password.text, confirmation.text)
                password.text = ""
                confirmation.text = ""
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

        Item { Layout.fillHeight: true }
    }

    onVisibleChanged: {
        if (!visible) {
            password.text = ""
            confirmation.text = ""
        }
    }
}
