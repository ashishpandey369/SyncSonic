package com.syncsonic.app.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.KeyboardArrowDown
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.syncsonic.app.audio.SyncProtocol
import kotlin.math.roundToInt

@Composable
fun SettingsAndMultiEarSheet(
    vm: SyncSonicViewModel,
    onEditLanguages: () -> Unit,
    onRequestCaptureHost: (roomName: String, pin: String) -> Unit,
    onClose: () -> Unit
) {
    val recv by vm.receiverState.collectAsState()
    val host by vm.hostState.collectAsState()
    val prof by vm.profile.collectAsState()
    val route by vm.route.collectAsState()
    val cal by vm.calibration.collectAsState()
    val app by vm.appearance.collectAsState()

    var sectionTab by remember { mutableIntStateOf(0) } // 0 = Multi-Ear Streaming, 1 = Appearance & Glass
    var manualIp by remember { mutableStateOf("192.168.1.") }
    var joinPin by remember { mutableStateOf("") }
    var hostRoomName by remember { mutableStateOf("SyncSonic Room") }
    var hostPin by remember { mutableStateOf("") }

    Surface(modifier = Modifier.fillMaxSize(), color = Color(0xFF0A0D14)) {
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
                        Icon(Icons.Default.KeyboardArrowDown, contentDescription = "Back", tint = Color.White)
                    }
                    Text("Settings & Every Ear", color = Color.White, fontSize = 20.sp, fontWeight = FontWeight.Bold)
                }
                OutlinedButton(onClick = { vm.refreshOutputRoute() }) {
                    Text(if (route.isBluetooth) "BT: ${route.deviceName}" else route.deviceName, fontSize = 11.sp)
                }
            }

            Spacer(Modifier.height(10.dp))

            TabRow(selectedTabIndex = sectionTab, containerColor = Color(0xFF141923), contentColor = Color(0xFF38BDF8)) {
                Tab(selected = sectionTab == 0, onClick = { sectionTab = 0 }, text = { Text("Multi-Ear Nodes") })
                Tab(selected = sectionTab == 1, onClick = { sectionTab = 1 }, text = { Text("Appearance & Glass") })
            }

            Spacer(Modifier.height(14.dp))

            if (sectionTab == 0) {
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
                    Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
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

                GlassSettingsCard("Theme & Liquid Glass Performance") {
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                        ThemeMode.entries.forEach { tm ->
                            FilterChip(
                                selected = app.themeMode == tm,
                                onClick = { vm.updateAppearance { it.copy(themeMode = tm) } },
                                label = { Text(tm.name.lowercase().replaceFirstChar { it.uppercase() }) }
                            )
                        }
                    }
                    Spacer(Modifier.height(8.dp))
                    SettingsSwitchRow("Liquid Glass", "Real refracting glass on floating nav bar (Android 12+)", app.liquidGlass) {
                        vm.updateAppearance { s -> s.copy(liquidGlass = it) }
                    }
                    SettingsSwitchRow("Better Performance for Glass", "Lighter translucent glass for smoother scrolling", app.betterGlassPerf) {
                        vm.updateAppearance { s -> s.copy(betterGlassPerf = it) }
                    }
                    SettingsSwitchRow("Reduce Dynamic Blur", "Swaps frosted glass for solid dark fills", app.reduceDynamicBlur) {
                        vm.updateAppearance { s -> s.copy(reduceDynamicBlur = it) }
                    }
                    SettingsSwitchRow("Reduce Animation", "Freezes drifting gradients in Now Playing", app.reduceAnimation) {
                        vm.updateAppearance { s -> s.copy(reduceAnimation = it) }
                    }
                    SettingsSwitchRow("Full-Screen Cover Art", "Large artwork sleeve on Now Playing", app.fullScreenCoverArt) {
                        vm.updateAppearance { s -> s.copy(fullScreenCoverArt = it) }
                    }
                    SettingsSwitchRow("Blur Unfocused Lyrics", "Keeps spotlight on the active lyric line", app.blurUnfocusedLyrics) {
                        vm.updateAppearance { s -> s.copy(blurUnfocusedLyrics = it) }
                    }
                }
            }
        }
    }
}

@Composable
private fun SettingsSwitchRow(title: String, subtitle: String, checked: Boolean, onCheckedChange: (Boolean) -> Unit) {
    Row(
        modifier = Modifier.fillMaxWidth().padding(vertical = 6.dp),
        horizontalArrangement = Arrangement.SpaceBetween,
        verticalAlignment = Alignment.CenterVertically
    ) {
        Column(modifier = Modifier.weight(1f).padding(end = 10.dp)) {
            Text(title, color = Color.White, fontSize = 13.5.sp, fontWeight = FontWeight.Medium)
            Text(subtitle, color = Color(0xFF94A3B8), fontSize = 11.sp)
        }
        Switch(checked = checked, onCheckedChange = onCheckedChange)
    }
}

@Composable
private fun GlassSettingsCard(title: String, content: @Composable ColumnScope.() -> Unit) {
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .background(Color(0xFF141923), RoundedCornerShape(14.dp))
            .border(1.dp, Color(0x28FFFFFF), RoundedCornerShape(14.dp))
            .padding(14.dp)
    ) {
        Text(title, color = Color.White, fontSize = 15.sp, fontWeight = FontWeight.Bold)
        Spacer(Modifier.height(10.dp))
        content()
    }
}
