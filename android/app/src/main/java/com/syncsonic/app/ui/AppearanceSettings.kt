package com.syncsonic.app.ui

enum class ThemeMode { SYSTEM, LIGHT, DARK }
enum class PlayerThemeMode { DEFAULT, LEGACY, SIMPLE }

data class AppearanceSettings(
    val themeMode: ThemeMode = ThemeMode.DARK,
    val fontStyle: String = "Default",
    val reduceAnimation: Boolean = false,
    val reduceDynamicBlur: Boolean = false,
    val disableBlendEffects: Boolean = false,
    val liquidGlass: Boolean = true,
    val betterGlassPerf: Boolean = false,
    val progressiveBlur: Boolean = true,
    val fullScreenCoverArt: Boolean = true,
    val coverArt43: Boolean = false,
    val fullScreenAlbumCover: Boolean = false,
    val showTotalDuration: Boolean = false,
    val playerTheme: PlayerThemeMode = PlayerThemeMode.DEFAULT,
    val animatedCoverArt: Boolean = true,
    val disableArtistLoopingVideo: Boolean = false,
    val animatedCoverCellular: Boolean = false,
    val spotifyCanvasNote: String = "Not configured",
    val artistSignatures: Boolean = false,
    val hideLyricsPreview: Boolean = false,
    val blurUnfocusedLyrics: Boolean = true,
    val lyricsSources: String = "LRCLIB (Synced)",
    val translationLanguage: String = "Follows app language",
    val hasSelectedLanguages: Boolean = false,
    val preferredLanguages: List<String> = listOf("English", "Hindi")
)
