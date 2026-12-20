// How long ago something was, for what came from friends
function text(ms) {
    if (!ms)
        return "";
    const minutes = Math.floor((Date.now() - ms) / 60000);
    if (minutes < 1)
        return qsTr("Just now");
    if (minutes < 60)
        return qsTr("%1 min ago").arg(minutes);
    if (minutes < 1440)
        return qsTr("%1 h ago").arg(Math.floor(minutes / 60));
    return new Date(ms).toLocaleDateString(Qt.locale(), Locale.ShortFormat);
}
