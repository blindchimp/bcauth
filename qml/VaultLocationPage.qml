import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs

Page {
    id: page
    padding: 24
    background: Rectangle { color: "transparent" }

    ColumnLayout {
        anchors.fill: parent
        spacing: 14

        Item { Layout.fillHeight: true }

        Label {
            text: "bcauth"
            font.pixelSize: 38
            font.bold: true
            Layout.alignment: Qt.AlignHCenter
        }

        Label {
            text: "A simple cross-platform OTP authenticator"
            color: "#9aa4af"
            Layout.alignment: Qt.AlignHCenter
        }

        Label {
            text: "Choose where the encrypted SQLite vault should live. "
                  + "Put it in a Syncthing folder if you want to sync it."
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }

        Label {
            text: "Default location:\n" + app.defaultVaultPath
            color: "#9aa4af"
            wrapMode: Text.WrapAnywhere
            Layout.fillWidth: true
        }

        Button {
            text: "Create a new vault file…"
            Layout.fillWidth: true
            onClicked: saveDialog.open()
        }

        Button {
            text: "Use an existing vault…"
            Layout.fillWidth: true
            onClicked: openDialog.open()
        }

        Button {
            text: "Skip (use default local vault)"
            Layout.fillWidth: true
            onClicked: app.skipVaultPath()
        }

        Item { Layout.fillHeight: true }
    }

    FileDialog {
        id: saveDialog
        title: "New vault file"
        fileMode: FileDialog.SaveFile
        nameFilters: ["SQLite vault (*.sqlite)", "All files (*)"]
        defaultSuffix: "sqlite"
        onAccepted: app.setVaultPath(selectedFile.toString())
    }

    FileDialog {
        id: openDialog
        title: "Use vault file"
        fileMode: FileDialog.OpenFile
        nameFilters: ["SQLite vault (*.sqlite)", "All files (*)"]
        onAccepted: app.setVaultPath(selectedFile.toString())
    }
}
