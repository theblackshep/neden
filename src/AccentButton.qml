import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// The button for a pane's main action, readable on every theme's accent.
Button {
    id: button
    focusPolicy: Qt.NoFocus
    // Material's own is drawn by its shadow effect, which a computer without a
    // GPU leaves out.
    background: Rectangle {
        implicitWidth: 80
        implicitHeight: 36
        radius: theme.radius
        color: button.down ? Qt.darker(theme.accent, 1.2) : theme.accent
    }
    contentItem: Label {
        text: button.text
        font: button.font
        color: theme.accentForeground
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
}
