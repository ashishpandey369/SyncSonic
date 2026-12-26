package com.syncsonic.app.ui

enum class ThemeMode { SYSTEM, DARK, LIGHT }

data class AppearanceSettings(
    val themeMode: ThemeMode = ThemeMode.DARK,
    val liquidGlass: Boolean = true,
    val betterGlassPerf: Boolean = false,
    val reduceDynamicBlur: Boolean = false,
    val reduceAnimation: Boolean = false,
    val blurUnfocusedLyrics: Boolean = true,
    val fullScreenCoverArt: Boolean = true,
    val hasSelectedLanguages: Boolean = false,
    val preferredLanguages: List<String> = listOf("English", "Hindi")
)
