package com.syncsonic.app.ui

import android.content.Intent
import android.provider.Settings
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.syncsonic.app.BuildConfig
import com.syncsonic.app.audio.SyncProtocol
import kotlin.math.roundToInt

private val LocalSettingsDark = compositionLocalOf { true }

@Composable
fun SettingsAndMultiEarSheet(
    vm: SyncSonicViewModel,
    initialSectionTab: Int = 1,
    isDark: Boolean = true,
    onEditLanguages: () -> Unit,
    onRequestCaptureHost: (roomName: String, pin: String) -> Unit,
    onClose: () -> Unit
) {
    val bgColor = if (isDark) Color(0xFF0A0D14) else Color(0xFFF1F5F9)
    val surfaceCard = if (isDark) Color(0xFF141923) else Color(0xFFFFFFFF)
    val textMain = if (isDark) Color.White else Color(0xFF0F172A)
    val recv by vm.receiverState.collectAsState()
    val host by vm.hostState.collectAsState()
    val prof by vm.profile.collectAsState()
    val route by vm.route.collectAsState()
    val cal by vm.calibration.collectAsState()
    val app by vm.appearance.collectAsState()
    val updateInfo by vm.updateInfo.collectAsState()
    val outputDevices by vm.outputDevices.collectAsState()
    val selectedOutputIds by vm.selectedOutputIds.collectAsState()
    val context = LocalContext.current

    var sectionTab by remember(initialSectionTab) { mutableIntStateOf(initialSectionTab) } // 0 = Every Ear, 1 = Settings & Appearance
    var manualIp by remember { mutableStateOf("192.168.1.") }
    var joinPin by remember { mutableStateOf("") }
    var hostRoomName by remember { mutableStateOf("SyncSonic Room") }
    var hostPin by remember { mutableStateOf("") }

    CompositionLocalProvider(LocalSettingsDark provides isDark) {
    Surface(modifier = Modifier.fillMaxSize(), color = bgColor) {
        Column(
            modifier = Modifier
                .fillMaxSize()
                .statusBarsPadding()
                .navigationBarsPadding()
                .padding(16.dp)
                .verticalScroll(rememberScrollState())
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    IconButton(onClick = onClose) {
                        Icon(Icons.AutoMirrored.Filled.ArrowBack, contentDescription = "Back", tint = textMain)
                    }
                    Text(
                        if (sectionTab == 1) "Settings" else "Every Ear",
                        color = textMain,
                        fontSize = 21.sp,
                        fontWeight = FontWeight.Bold
                    )
                }
                OutlinedButton(onClick = { vm.refreshOutputRoute() }) {
                    Text(if (route.isBluetooth) "BT: ${route.deviceName}" else route.deviceName, fontSize = 11.sp)
                }
            }

            Spacer(Modifier.height(10.dp))

            TabRow(selectedTabIndex = sectionTab, containerColor = surfaceCard, contentColor = Color(0xFF38BDF8)) {
                Tab(selected = sectionTab == 0, onClick = { sectionTab = 0 }, text = { Text("Multi-Ear Nodes") })
                Tab(selected = sectionTab == 1, onClick = { sectionTab = 1 }, text = { Text("Appearance & Glass") })
            }

            Spacer(Modifier.height(14.dp))

            if (sectionTab == 0) {
                GlassSettingsCard("Audio Outputs on This Device (Phone / Earphones)") {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Text(
                            "Select Phone Speaker, your connected Earphones, or both.",
                            color = Color(0xFF94A3B8),
                            fontSize = 11.5.sp,
                            modifier = Modifier.weight(1f).padding(end = 8.dp)
                        )
                        OutlinedButton(
                            onClick = { vm.refreshOutputRoute() },
                            contentPadding = PaddingValues(horizontal = 10.dp, vertical = 2.dp)
                        ) {
                            Text("Refresh", fontSize = 11.sp)
                        }
                    }
                    Spacer(Modifier.height(8.dp))
                    if (outputDevices.isEmpty()) {
                        Text("No audio outputs detected. Tap Refresh.", color = Color(0xFF94A3B8), fontSize = 12.sp)
                    } else {
                        outputDevices.forEach { dev ->
                            val selected = selectedOutputIds.contains(dev.id)
                            Row(
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .padding(vertical = 4.dp)
                                    .background(
                                        if (selected) Color(0x2638BDF8) else Color(0x14FFFFFF),
                                        RoundedCornerShape(10.dp)
                                    )
                                    .border(
                                        1.dp,
                                        if (selected) Color(0xFF38BDF8) else Color(0x28FFFFFF),
                                        RoundedCornerShape(10.dp)
                                    )
                                    .clickable { vm.toggleOutputDevice(dev.id) }
                                    .padding(horizontal = 10.dp, vertical = 8.dp),
                                verticalAlignment = Alignment.CenterVertically
                            ) {
                                Checkbox(
                                    checked = selected,
                                    onCheckedChange = { vm.toggleOutputDevice(dev.id) }
                                )
                                Column(modifier = Modifier.weight(1f).padding(start = 4.dp)) {
                                    Text(
                                        dev.name,
                                        color = Color.White,
                                        fontSize = 13.sp,
                                        fontWeight = FontWeight.SemiBold
                                    )
                                    Text(
                                        if (selected) "Active output" else "Tap to enable",
                                        color = if (selected) Color(0xFF3FB950) else Color(0xFF94A3B8),
                                        fontSize = 11.sp
                                    )
                                }
                                Box(
                                    modifier = Modifier
                                        .background(
                                            if (dev.isBluetooth) Color(0x3338BDF8) else Color(0x22FFFFFF),
                                            RoundedCornerShape(6.dp)
                                        )
                                        .padding(horizontal = 7.dp, vertical = 3.dp)
                                ) {
                                    Text(
                                        dev.badge,
                                        color = if (dev.isBluetooth) Color(0xFF38BDF8) else Color(0xFFE2E8F0),
                                        fontSize = 9.5.sp,
                                        fontWeight = FontWeight.Bold
                                    )
                                }
                            }
                        }
                    }
                    if (selectedOutputIds.size > 1) {
                        Spacer(Modifier.height(6.dp))
                        Text(
                            "Note: On some Android phones the OS limits a single device to 1 local sink at a time. When listening over a Wi-Fi Room, every connected phone/tablet/laptop plays together.",
                            color = Color(0xFFF0883E),
                            fontSize = 11.sp
                        )
                    }
                    Spacer(Modifier.height(8.dp))
                    OutlinedButton(
                        onClick = {
                            val opened = runCatching {
                                context.startActivity(Intent("com.android.settings.panel.action.MEDIA_OUTPUT"))
                            }.isSuccess || runCatching {
                                context.startActivity(Intent(Settings.Panel.ACTION_VOLUME))
                            }.isSuccess
                            if (!opened) {
                                runCatching { context.startActivity(Intent(Settings.ACTION_BLUETOOTH_SETTINGS)) }
                            }
                        },
                        modifier = Modifier.fillMaxWidth()
                    ) {
                        Text("System Media Output (Samsung Dual Audio / Auracast)", fontSize = 11.5.sp)
                    }
                }

                Spacer(Modifier.height(12.dp))

                GlassSettingsCard("Broadcast In-App Music to All Earphones") {
                    Text(
                        "Stream the music playing inside SyncSonic (or external apps) synchronously to nearby phones and PCs over Wi-Fi / Hotspot.",
                        color = Color(0xFF94A3B8), fontSize = 12.sp
                    )
                    Spacer(Modifier.height(8.dp))
                    OutlinedTextField(
                        value = hostRoomName,
                        onValueChange = { hostRoomName = it },
                        label = { Text("Room Name") },
                        modifier = Modifier.fillMaxWidth(),
                        singleLine = true
                    )
                    Spacer(Modifier.height(6.dp))
                    OutlinedTextField(
                        value = hostPin,
                        onValueChange = { hostPin = it },
                        label = { Text("PIN (Optional)") },
                        modifier = Modifier.fillMaxWidth(),
                        singleLine = true
                    )
                    Spacer(Modifier.height(10.dp))
                    if (!host.broadcasting) {
                        Button(
                            onClick = { vm.startInAppMusicHost(hostRoomName, hostPin) },
                            colors = ButtonDefaults.buttonColors(containerColor = Color(0xFF2563EB)),
                            modifier = Modifier.fillMaxWidth()
                        ) {
                            Text("Stream In-App Music to All Nodes")
                        }
                        Spacer(Modifier.height(6.dp))
                        OutlinedButton(
                            onClick = { onRequestCaptureHost(hostRoomName, hostPin) },
                            modifier = Modifier.fillMaxWidth()
                        ) {
                            Text("Stream External Apps (YouTube / Spotify)")
                        }
                        Spacer(Modifier.height(6.dp))
                        OutlinedButton(
                            onClick = { vm.startToneHost(hostRoomName, hostPin) },
                            modifier = Modifier.fillMaxWidth()
                        ) {
                            Text("Stream Test Tone")
                        }
                    } else {
                        Text("${host.statusText} • ${host.clientCount} listener(s)", color = Color(0xFF38BDF8), fontWeight = FontWeight.SemiBold)
                        Spacer(Modifier.height(8.dp))
                        Button(
                            onClick = { vm.stopHost() },
                            colors = ButtonDefaults.buttonColors(containerColor = Color(0xFFDC2626)),
                            modifier = Modifier.fillMaxWidth()
                        ) {
                            Text("Stop Broadcasting")
                        }
                    }
                }

                Spacer(Modifier.height(12.dp))

                GlassSettingsCard("Join a Room (Listen on This Phone's Earbuds)") {
                    if (recv.discoveredRooms.isEmpty()) {
                        Text("Scanning Wi-Fi / Hotspot for SyncSonic rooms...", color = Color(0xFF94A3B8), fontSize = 12.sp)
                    } else {
                        recv.discoveredRooms.forEach { room ->
                            Row(
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .padding(vertical = 4.dp)
                                    .border(1.dp, Color(0x33FFFFFF), RoundedCornerShape(10.dp))
                                    .clickable { vm.joinRoom(room.hostIp, joinPin, room.audioPort) }
                                    .padding(10.dp),
                                horizontalArrangement = Arrangement.SpaceBetween,
                                verticalAlignment = Alignment.CenterVertically
                            ) {
                                Column {
                                    Text(room.roomName, color = Color.White, fontWeight = FontWeight.SemiBold)
                                    Text("${room.hostIp} • ${room.clientCount} listeners", color = Color(0xFF94A3B8), fontSize = 11.sp)
                                }
                                Button(onClick = { vm.joinRoom(room.hostIp, joinPin, room.audioPort) }) {
                                    Text("Join")
                                }
                            }
                        }
                    }
                    Spacer(Modifier.height(8.dp))
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        OutlinedTextField(value = manualIp, onValueChange = { manualIp = it }, label = { Text("Host IP") }, modifier = Modifier.weight(1.4f), singleLine = true)
                        OutlinedTextField(value = joinPin, onValueChange = { joinPin = it }, label = { Text("PIN") }, modifier = Modifier.weight(0.8f), singleLine = true)
                    }
                    Spacer(Modifier.height(8.dp))
                    Button(
                        onClick = { if (recv.connected) vm.leaveRoom() else vm.joinRoom(manualIp, joinPin, SyncProtocol.DEFAULT_AUDIO_PORT) },
                        colors = ButtonDefaults.buttonColors(containerColor = if (recv.connected) Color(0xFFDC2626) else Color(0xFF16A34A)),
                        modifier = Modifier.fillMaxWidth()
                    ) {
                        Text(if (recv.connected) "Disconnect (${recv.statusText})" else "Connect by IP")
                    }
                    if (recv.connected) {
                        Spacer(Modifier.height(6.dp))
                        Text(
                            "RTT: %.1f ms | Drift: %+.1f ms | Packets: %d".format(recv.rttMs, recv.driftMs, recv.packetsReceived),
                            color = Color(0xFF38BDF8), fontSize = 11.5.sp
                        )
                    }
                }

                Spacer(Modifier.height(12.dp))

                GlassSettingsCard("My Earphone DSP & Calibration") {
                    Text("Volume: ${(prof.volume * 100).roundToInt()}%", color = Color.White, fontSize = 13.sp)
                    Slider(value = prof.volume, onValueChange = { v -> vm.updateProfile { it.copy(volume = v) } }, valueRange = 0f..2f)

                    Text("Sync Delay: ${prof.delayMs.roundToInt()} ms", color = Color.White, fontSize = 13.sp)
                    Slider(value = prof.delayMs, onValueChange = { d -> vm.updateProfile { it.copy(delayMs = d) } }, valueRange = 0f..500f)

                    Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.SpaceBetween, modifier = Modifier.fillMaxWidth()) {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Checkbox(checked = prof.monoDownmix, onCheckedChange = { m -> vm.updateProfile { it.copy(monoDownmix = m) } })
                            Text("1-Earbud Mono", color = Color.White, fontSize = 13.sp)
                        }
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Checkbox(checked = prof.muted, onCheckedChange = { m -> vm.updateProfile { it.copy(muted = m) } })
                            Text("Mute", color = Color.White, fontSize = 13.sp)
                        }
                    }

                    val presets = listOf("Normal", "Bass", "Vocal", "Treble", "Cinema")
                    Row(
                        horizontalArrangement = Arrangement.spacedBy(6.dp),
                        modifier = Modifier.horizontalScroll(rememberScrollState())
                    ) {
                        presets.forEachIndexed { idx, label ->
                            FilterChip(selected = prof.eqPreset == idx, onClick = { vm.updateProfile { it.copy(eqPreset = idx) } }, label = { Text(label, fontSize = 11.sp) })
                        }
                    }

                    Spacer(Modifier.height(10.dp))
                    Text(cal.message, color = Color(0xFF94A3B8), fontSize = 12.sp)
                    Spacer(Modifier.height(6.dp))
                    Button(
                        onClick = { vm.runAcousticCalibration() },
                        enabled = !cal.running,
                        colors = ButtonDefaults.buttonColors(containerColor = Color(0xFF7C3AED)),
                        modifier = Modifier.fillMaxWidth()
                    ) {
                        Text(if (cal.running) "Measuring..." else "Run Acoustic Chirp Calibration")
                    }
                }
            } else {
                GlassSettingsCard("Music Languages") {
                    Text(
                        "Active: ${app.preferredLanguages.joinToString(", ")}",
                        color = Color(0xFF38BDF8),
                        fontSize = 13.sp,
                        fontWeight = FontWeight.Medium
                    )
                    Spacer(Modifier.height(8.dp))
                    Button(
                        onClick = onEditLanguages,
                        colors = ButtonDefaults.buttonColors(containerColor = Color(0xFF2563EB)),
                        modifier = Modifier.fillMaxWidth()
                    ) {
                        Text("Modify Music Languages")
                    }
                }

                Spacer(Modifier.height(12.dp))

                // Version & Update Card (moved from Android homepage top bar into Settings)
                val hasUpd = updateInfo != null
                GlassSettingsCard("App Version & Updates") {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Column(modifier = Modifier.weight(1f)) {
                            Text(
                                "SyncSonic v${BuildConfig.VERSION_NAME}",
                                color = Color.White,
                                fontSize = 14.sp,
                                fontWeight = FontWeight.SemiBold
                            )
                            Text(
                                if (hasUpd) "Update available: ${updateInfo?.latestTag}" else "You are on the latest version",
                                color = if (hasUpd) Color(0xFFF0883E) else Color(0xFF3FB950),
                                fontSize = 12.sp
                            )
                        }
                        Box(
                            modifier = Modifier
                                .background(
                                    if (hasUpd) Color(0xFF3B2308) else Color(0xFF163826),
                                    RoundedCornerShape(12.dp)
                                )
                                .border(
                                    1.dp,
                                    if (hasUpd) Color(0xFFD29922) else Color(0xFF2EA043),
                                    RoundedCornerShape(12.dp)
                                )
                                .clickable { vm.openUpdatePrompt() }
                                .padding(horizontal = 12.dp, vertical = 6.dp)
                        ) {
                            Text(
                                if (hasUpd) "Update" else "Check",
                                color = if (hasUpd) Color(0xFFF0883E) else Color(0xFF3FB950),
                                fontSize = 12.sp,
                                fontWeight = FontWeight.Bold
                            )
                        }
                    }
                }

                Spacer(Modifier.height(12.dp))

                GlassSettingsCard("Appearance") {
                    Text("Theme", color = Color.White, fontSize = 13.5.sp, fontWeight = FontWeight.Medium)
                    Spacer(Modifier.height(6.dp))
                    SegmentedPillSelector(
                        options = listOf("System", "Light", "Dark"),
                        selectedIndex = app.themeMode.ordinal,
                        onSelected = { idx ->
                            vm.updateAppearance { it.copy(themeMode = ThemeMode.entries[idx]) }
                        }
                    )

                    Spacer(Modifier.height(12.dp))
                    val fonts = listOf("Default", "Clean Sans", "Rounded", "Monospace")
                    SettingsCycleRow(
                        title = "Font",
                        subtitle = "Typography weight across player & lists",
                        value = app.fontStyle
                    ) {
                        val next = fonts[(fonts.indexOf(app.fontStyle) + 1) % fonts.size]
                        vm.updateAppearance { s -> s.copy(fontStyle = next) }
                    }

                    HorizontalDivider(color = Color(0x18FFFFFF), modifier = Modifier.padding(vertical = 4.dp))

                    SettingsSwitchRow("Reduce animation", "Freezes the main player's gradient instead of drifting", app.reduceAnimation) {
                        vm.updateAppearance { s -> s.copy(reduceAnimation = it) }
                    }
                    SettingsSwitchRow("Reduce dynamic blur", "Swaps frosted glass for solid fills across the app", app.reduceDynamicBlur) {
                        vm.updateAppearance { s -> s.copy(reduceDynamicBlur = it) }
                    }
                    SettingsSwitchRow("Disable blend effects", "Shows player icons, text and dark menus in plain white instead of tinting them with the artwork", app.disableBlendEffects) {
                        vm.updateAppearance { s -> s.copy(disableBlendEffects = it) }
                    }
                    SettingsSwitchRow("Liquid Glass", "Real refracting glass on the floating nav bar. Android 12+ only; uses more GPU.", app.liquidGlass) {
                        vm.updateAppearance { s -> s.copy(liquidGlass = it) }
                    }
                    SettingsSwitchRow("Better Performance for Glass", "Lighter translucent glass for smoother scrolling", app.betterGlassPerf) {
                        vm.updateAppearance { s -> s.copy(betterGlassPerf = it) }
                    }
                    SettingsSwitchRow("Progressive Blur", "Smooth edge fade blur behind floating bars", app.progressiveBlur) {
                        vm.updateAppearance { s -> s.copy(progressiveBlur = it) }
                    }

                    HorizontalDivider(color = Color(0x18FFFFFF), modifier = Modifier.padding(vertical = 4.dp))

                    SettingsSwitchRow("Full-screen cover art", "Runs the cover to the edges of the player instead of a square sleeve", app.fullScreenCoverArt) {
                        vm.updateAppearance { s -> s.copy(fullScreenCoverArt = it) }
                    }
                    SettingsSwitchRow("4:3 cover art", "Use classic 4:3 framing on Now Playing sleeves", app.coverArt43) {
                        vm.updateAppearance { s -> s.copy(coverArt43 = it) }
                    }
                    SettingsSwitchRow("Full-screen album/playlist cover", "Runs album and playlist covers to the edges of the page instead of a framed sleeve", app.fullScreenAlbumCover) {
                        vm.updateAppearance { s -> s.copy(fullScreenAlbumCover = it) }
                    }
                    SettingsSwitchRow("Show total duration", "Shows the song's full length instead of the time remaining", app.showTotalDuration) {
                        vm.updateAppearance { s -> s.copy(showTotalDuration = it) }
                    }

                    Spacer(Modifier.height(10.dp))
                    Text("Player theme", color = Color.White, fontSize = 13.5.sp, fontWeight = FontWeight.Medium)
                    Text("The cover's own colours carry on below it", color = Color(0xFF94A3B8), fontSize = 11.sp)
                    Spacer(Modifier.height(6.dp))
                    SegmentedPillSelector(
                        options = listOf("Default", "Legacy", "Simple"),
                        selectedIndex = app.playerTheme.ordinal,
                        onSelected = { idx ->
                            vm.updateAppearance { it.copy(playerTheme = PlayerThemeMode.entries[idx]) }
                        }
                    )

                    HorizontalDivider(color = Color(0x18FFFFFF), modifier = Modifier.padding(vertical = 8.dp))

                    SettingsSwitchRow("Animated cover art", "Plays the looping motion sleeve when available", app.animatedCoverArt) {
                        vm.updateAppearance { s -> s.copy(animatedCoverArt = it) }
                    }
                    SettingsSwitchRow("Disable artist's looping video", "Shows a still photo instead of the looping video on artist pages and Home top picks", app.disableArtistLoopingVideo) {
                        vm.updateAppearance { s -> s.copy(disableArtistLoopingVideo = it) }
                    }
                    SettingsSwitchRow("Play animated cover over cellular", "Allow looping motion sleeves on mobile data", app.animatedCoverCellular) {
                        vm.updateAppearance { s -> s.copy(animatedCoverCellular = it) }
                    }
                    SettingsCycleRow(
                        title = "Set up Spotify Canvas",
                        subtitle = app.spotifyCanvasNote,
                        value = "Info"
                    ) {
                        vm.updateAppearance { s ->
                            s.copy(spotifyCanvasNote = "Optional motion canvas (requires personal API key)")
                        }
                    }
                    SettingsSwitchRow("Artist signatures", "Shows a stylized artist wordmark when available", app.artistSignatures) {
                        vm.updateAppearance { s -> s.copy(artistSignatures = it) }
                    }

                    HorizontalDivider(color = Color(0x18FFFFFF), modifier = Modifier.padding(vertical = 4.dp))

                    SettingsSwitchRow("Hide Lyrics Preview", "Hides the lyrics line on the main player screen", app.hideLyricsPreview) {
                        vm.updateAppearance { s -> s.copy(hideLyricsPreview = it) }
                    }
                    SettingsSwitchRow("Blur unfocused lyrics", "Keeps the spotlight on the current line", app.blurUnfocusedLyrics) {
                        vm.updateAppearance { s -> s.copy(blurUnfocusedLyrics = it) }
                    }

                    val lyricsOpts = listOf("LRCLIB (Synced)", "LRCLIB + Embedded LRC")
                    SettingsCycleRow(
                        title = "Lyrics sources",
                        subtitle = app.lyricsSources,
                        value = "Cycle"
                    ) {
                        val next = lyricsOpts[(lyricsOpts.indexOf(app.lyricsSources) + 1) % lyricsOpts.size]
                        vm.updateAppearance { s -> s.copy(lyricsSources = next) }
                    }

                    val transOpts = listOf("Follows app language", "English", "Hindi", "Spanish", "French", "Japanese", "Korean")
                    SettingsCycleRow(
                        title = "Translation language",
                        subtitle = app.translationLanguage,
                        value = "Change"
                    ) {
                        val next = transOpts[(transOpts.indexOf(app.translationLanguage) + 1) % transOpts.size]
                        vm.updateAppearance { s -> s.copy(translationLanguage = next) }
                    }
                }
            }
        }
    }
    }
}

@Composable
private fun SegmentedPillSelector(
    options: List<String>,
    selectedIndex: Int,
    onSelected: (Int) -> Unit
) {
    val isDark = LocalSettingsDark.current
    val trackBg = if (isDark) Color(0xFF0E131D) else Color(0xFFE2E8F0)
    val trackBorder = if (isDark) Color(0x22FFFFFF) else Color(0x1F0F172A)
    val selBg = if (isDark) Color(0xFF3A4150) else Color.White
    val selText = if (isDark) Color.White else Color(0xFF0F172A)
    val mutedText = if (isDark) Color(0xFF94A3B8) else Color(0xFF475569)

    Row(
        modifier = Modifier
            .fillMaxWidth()
            .background(trackBg, RoundedCornerShape(22.dp))
            .border(1.dp, trackBorder, RoundedCornerShape(22.dp))
            .padding(3.dp),
        horizontalArrangement = Arrangement.spacedBy(3.dp)
    ) {
        options.forEachIndexed { idx, label ->
            val selected = idx == selectedIndex
            Box(
                modifier = Modifier
                    .weight(1f)
                    .background(if (selected) selBg else Color.Transparent, RoundedCornerShape(18.dp))
                    .clickable { onSelected(idx) }
                    .padding(vertical = 8.dp),
                contentAlignment = Alignment.Center
            ) {
                Text(
                    label,
                    color = if (selected) selText else mutedText,
                    fontSize = 12.5.sp,
                    fontWeight = if (selected) FontWeight.SemiBold else FontWeight.Normal
                )
            }
        }
    }
}

@Composable
private fun SettingsCycleRow(
    title: String,
    subtitle: String,
    value: String,
    onClick: () -> Unit
) {
    val isDark = LocalSettingsDark.current
    val titleColor = if (isDark) Color.White else Color(0xFF0F172A)
    val subColor = if (isDark) Color(0xFF94A3B8) else Color(0xFF475569)
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .clickable { onClick() }
            .padding(vertical = 8.dp),
        horizontalArrangement = Arrangement.SpaceBetween,
        verticalAlignment = Alignment.CenterVertically
    ) {
        Column(modifier = Modifier.weight(1f).padding(end = 10.dp)) {
            Text(title, color = titleColor, fontSize = 13.5.sp, fontWeight = FontWeight.Medium)
            Text(subtitle, color = subColor, fontSize = 11.sp)
        }
        Text("$value  >", color = Color(0xFF0284C7), fontSize = 12.5.sp, fontWeight = FontWeight.Medium)
    }
}

@Composable
private fun SettingsSwitchRow(title: String, subtitle: String, checked: Boolean, onCheckedChange: (Boolean) -> Unit) {
    val isDark = LocalSettingsDark.current
    val titleColor = if (isDark) Color.White else Color(0xFF0F172A)
    val subColor = if (isDark) Color(0xFF94A3B8) else Color(0xFF475569)
    Row(
        modifier = Modifier.fillMaxWidth().padding(vertical = 6.dp),
        horizontalArrangement = Arrangement.SpaceBetween,
        verticalAlignment = Alignment.CenterVertically
    ) {
        Column(modifier = Modifier.weight(1f).padding(end = 10.dp)) {
            Text(title, color = titleColor, fontSize = 13.5.sp, fontWeight = FontWeight.Medium)
            Text(subtitle, color = subColor, fontSize = 11.sp)
        }
        Switch(
            checked = checked,
            onCheckedChange = onCheckedChange,
            colors = SwitchDefaults.colors(
                checkedThumbColor = Color.White,
                checkedTrackColor = Color(0xFF22C55E),
                uncheckedThumbColor = Color.White,
                uncheckedTrackColor = if (isDark) Color(0xFF334155) else Color(0xFFCBD5E1),
                uncheckedBorderColor = Color.Transparent
            )
        )
    }
}

@Composable
private fun GlassSettingsCard(title: String, content: @Composable ColumnScope.() -> Unit) {
    val isDark = LocalSettingsDark.current
    val cardBg = if (isDark) Color(0xFF141923) else Color(0xFFFFFFFF)
    val borderColor = if (isDark) Color(0x28FFFFFF) else Color(0x1F0F172A)
    val titleColor = if (isDark) Color.White else Color(0xFF0F172A)
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .background(cardBg, RoundedCornerShape(14.dp))
            .border(1.dp, borderColor, RoundedCornerShape(14.dp))
            .padding(14.dp)
    ) {
        Text(title, color = titleColor, fontSize = 15.sp, fontWeight = FontWeight.Bold)
        Spacer(Modifier.height(10.dp))
        content()
    }
}
