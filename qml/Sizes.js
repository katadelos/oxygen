.pragma library

function storage(bytes, digits = 1) {
    if (bytes >= 1e9) return (bytes / 1e9).toFixed(digits) + " GB";
    return Math.round(bytes / 1e6) + " MB";
}

function transfer(bytes) {
    if (bytes >= 1e6) return (bytes / 1e6).toFixed(1) + " MB";
    return Math.round(bytes / 1e3) + " KB";
}
