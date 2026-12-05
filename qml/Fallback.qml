// Shown when there is no picture to show: a dark gradient whose colours drift very slowly.
import QtQuick

Rectangle {
    id: fallback

    property bool running: true
    property color topColor: "#14213d"
    property color bottomColor: "#1b4332"

    gradient: Gradient {
        GradientStop {
            position: 0
            color: fallback.topColor
        }

        GradientStop {
            position: 1
            color: fallback.bottomColor
        }
    }

    SequentialAnimation {
        running: fallback.running
        loops: Animation.Infinite

        ParallelAnimation {
            ColorAnimation {
                target: fallback
                property: "topColor"
                to: "#3a0ca3"
                duration: 60000
            }

            ColorAnimation {
                target: fallback
                property: "bottomColor"
                to: "#14213d"
                duration: 60000
            }
        }

        ParallelAnimation {
            ColorAnimation {
                target: fallback
                property: "topColor"
                to: "#14213d"
                duration: 60000
            }

            ColorAnimation {
                target: fallback
                property: "bottomColor"
                to: "#1b4332"
                duration: 60000
            }
        }
    }
}
