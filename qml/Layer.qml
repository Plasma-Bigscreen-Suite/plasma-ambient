// One picture moving from one transform to another. The picture fades in once it has loaded,
// so a slow or failed load never shows a blank frame.
import QtQuick

Item {
    id: pictureLayer

    property bool running: true
    property int pendingFade: 0

    signal failed

    function show(source, from, to, duration, fade) {
        move.stop();
        image.width = from.width;
        image.height = from.height;
        image.x = from.x;
        image.y = from.y;
        image.scale = from.scale;
        moveX.from = from.x;
        moveX.to = to.x;
        moveY.from = from.y;
        moveY.to = to.y;
        moveScale.from = from.scale;
        moveScale.to = to.scale;
        moveX.duration = duration;
        moveY.duration = duration;
        moveScale.duration = duration;
        pictureLayer.pendingFade = fade;
        image.source = source;
        if (image.status === Image.Ready)
            pictureLayer.begin();
    }

    function begin() {
        fadeIn.duration = pictureLayer.pendingFade;
        pictureLayer.pendingFade = 0;
        pictureLayer.z = 1;
        move.start();
        fadeOut.stop();
        fadeIn.start();
    }

    function hide(fade) {
        pictureLayer.z = 0;
        pictureLayer.pendingFade = 0;
        fadeIn.stop();
        fadeOut.duration = fade;
        fadeOut.start();
    }

    clip: true
    opacity: 0

    Image {
        id: image

        asynchronous: true
        cache: false
        smooth: true
        mipmap: true
        transformOrigin: Item.TopLeft
        sourceSize.width: pictureLayer.width * 1.25
        sourceSize.height: pictureLayer.height * 1.25
        fillMode: Image.Stretch
        onStatusChanged: {
            if (image.status === Image.Ready && pictureLayer.pendingFade > 0)
                pictureLayer.begin();
            else if (image.status === Image.Error)
                pictureLayer.failed();
        }
    }

    ParallelAnimation {
        id: move

        paused: move.running && !pictureLayer.running

        NumberAnimation {
            id: moveX

            target: image
            property: "x"
        }

        NumberAnimation {
            id: moveY

            target: image
            property: "y"
        }

        NumberAnimation {
            id: moveScale

            target: image
            property: "scale"
        }
    }

    NumberAnimation {
        id: fadeIn

        target: pictureLayer
        property: "opacity"
        to: 1
        easing.type: Easing.InOutQuad
    }

    NumberAnimation {
        id: fadeOut

        target: pictureLayer
        property: "opacity"
        to: 0
        easing.type: Easing.InOutQuad
        onFinished: image.source = ""
    }
}
