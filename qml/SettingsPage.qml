import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Page {
    id: page
    signal done()
    clip: true
    implicitWidth: 0
    implicitHeight: 0
    padding: 12
    background: Rectangle { color: "#151a20" }

    header: ToolBar {
        RowLayout {
            anchors.fill: parent
            spacing: 4

            ToolButton {
                text: "Back"
                onClicked: page.done()
            }

            Label {
                text: "Settings"
                font.pixelSize: 20
                font.bold: true
                Layout.fillWidth: true
            }
        }
    }

    ScrollView {
        id: scroll
        anchors.fill: parent
        contentWidth: availableWidth

        ColumnLayout {
            width: scroll.availableWidth
            spacing: 12

            Label {
                text: "Vault"
                font.bold: true
            }

            Label {
                text: app.vaultPath
                color: "#9aa4af"
                wrapMode: Text.WrapAnywhere
                Layout.fillWidth: true
            }


            CheckBox {
                id: autoLockCheck
                text: "Auto-lock after 5 minutes of inactivity"
                checked: app.autoLock
                onToggled: app.autoLock = checked
                Layout.fillWidth: true
            }

            Label {
                text: "When enabled, bcauth locks the vault after five minutes "
                      + "without input. On desktop it also minimizes the window."
                color: "#9aa4af"
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }

            Label {
                text: "Change password"
                font.bold: true
                Layout.topMargin: 8
            }

            TextField {
                id: newPassword
                placeholderText: "New password"
                echoMode: TextInput.Password
                Layout.fillWidth: true
            }

            TextField {
                id: confirmPassword
                placeholderText: "Confirm new password"
                echoMode: TextInput.Password
                Layout.fillWidth: true
            }

            Label {
                id: passwordMismatch
                text: "Passwords do not match"
                color: "#ffb4a9"
                visible: false
            }

            Button {
                text: "Change password"
                Layout.fillWidth: true
                enabled: !app.busy && app.writable
                onClicked: {
                    if (newPassword.text !== confirmPassword.text) {
                        passwordMismatch.visible = true
                    } else {
                        passwordMismatch.visible = false
                        app.changePassword("", newPassword.text)
                        newPassword.text = ""
                        confirmPassword.text = ""
                    }
                }
            }

            Label {
                visible: app.writableLockInfo.length > 0
                text: app.writableLockInfo.length > 0
                      ? (app.writable
                         ? "Vault update guard: this app (" + app.writableLockInfo + ")"
                         : "Vault update guard: " + app.writableLockInfo)
                      : ""
                color: "#9aa4af"
                wrapMode: Text.WrapAnywhere
                Layout.fillWidth: true
                Layout.topMargin: 8
            }

            Button {
                text: "Override vault update guard"
                Layout.fillWidth: true
                enabled: !app.writable
                onClicked: app.takeOverWritable()
            }

            Button {
                text: "Lock vault now"
                Layout.fillWidth: true
                onClicked: app.lock()
            }

            Button {
                text: "Use a different vault"
                Layout.fillWidth: true
                onClicked: {
                    app.lock()
                    app.clearVaultPath()
                }
            }

            Item { Layout.fillHeight: true }
        }
    }

    onVisibleChanged: {
        if (!visible) {
            newPassword.text = ""
            confirmPassword.text = ""
            passwordMismatch.visible = false
        }
    }
}
