import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Window

ApplicationWindow {
    id: window
    width: 430
    height: 780
    visible: true
    title: appVersionTitle
    color: "#111418"

    onVisibilityChanged: function(visibility) {
        if (visibility === Window.Minimized || visibility === Window.Hidden)
            app.backgrounded()
    }

    Material.theme: Material.Dark
    Material.accent: "#7cc4ff"

    StackLayout {
        anchors.fill: parent
        currentIndex: app.screen === "location" ? 0
                    : app.screen === "create" ? 1
                    : app.screen === "unlock" ? 2
                    : app.screen === "add" ? 4
                    : app.screen === "settings" ? 5
                    : 3

        VaultLocationPage {}
        CreateVaultPage {}
        UnlockPage {}
        AccountsPage {}
        AddAccountPage {
            onDone: app.closeAddAccount()
        }
        SettingsPage {
            onDone: app.closeSettings()
        }
    }

    Dialog {
        id: errorDialog
        modal: true
        title: "Error"
        standardButtons: Dialog.Ok
        width: Math.min(window.width * 0.9, 420)
        contentItem: Label {
            text: app.error
            wrapMode: Text.WordWrap
            padding: 12
        }
        onClosed: app.clearError()
    }

    Connections {
        target: app
        function onErrorChanged() {
            if (app.error.length > 0)
                errorDialog.open()
        }
        function onMinimizeRequested() {
            window.showMinimized()
        }
    }
}
