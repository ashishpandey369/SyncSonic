package com.syncsonic.app.music

enum class MediaItemKind { TRACK, RADIO, LOCAL }

data class MusicTrackItem(
    val id: String,
    val title: String,
    val artist: String,
    val genre: String,
    val mood: String = "",
    val language: String = "",
    val artworkUrl: String = "",
    val streamUrl: String = "",
    val localPath: String = "",
    val durationSec: Int = 0,
    val isDownloadable: Boolean = false,
    val kind: MediaItemKind = MediaItemKind.TRACK
) {
    val isRadio: Boolean get() = kind == MediaItemKind.RADIO
}

data class LyricLine(
    val timeMs: Long,
    val text: String
)
