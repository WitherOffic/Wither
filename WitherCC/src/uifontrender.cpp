#include <QCoreApplication>

namespace {
void applySceneGraphTextDefaults() {
    // Qt Quick 6.8's GPU glyph rasterizer has its own antialiasing default,
    // separate from QFont::NoSubpixelAntialias used for native/software text.
    // Match WPF grayscale by default, while allowing an explicit developer override.
    if (qEnvironmentVariableIsEmpty("QSG_DISTANCEFIELD_ANTIALIASING"))
        qputenv("QSG_DISTANCEFIELD_ANTIALIASING", QByteArrayLiteral("gray"));
}
}
Q_COREAPP_STARTUP_FUNCTION(applySceneGraphTextDefaults)
