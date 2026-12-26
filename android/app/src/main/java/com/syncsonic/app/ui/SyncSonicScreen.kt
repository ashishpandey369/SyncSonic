package com.syncsonic.app.ui

import android.content.Intent
import android.net.Uri
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.MoreVert
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalClipboardManager
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.text.AnnotatedString
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.syncsonic.app.BuildConfig
import com.syncsonic.app.R
import kotlin.math.roundToInt

private val BgDark = Color(0xFF0D1117)
private val CardDark = Color(0xFF161B22)
private val BorderDark = Color(0xFF30363D)
private val AccentBlue = Color(0xFF58A6FF)
private val AccentGreen = Color(0xFF238636)
private val AccentPurple = Color(0xFF8957E5)
private val TextPrimary = Color(0xFFE6EDF3)
private val TextMuted = Color(0xFF8B949E)

@Composable
fun SyncSonicScreen(
    vm: SyncSonicViewModel,
    onRequestCaptureHost: (roomName: String, pin: String) -> Unit
) {
    val recv by vm.receiverState.collectAsState()
    val host by vm.hostState.collectAsState()
    val prof by vm.profile.collectAsState()
    val route by vm.route.collectAsState()
    val cal by vm.calibration.collectAsState()
    val updateInfo by vm.updateInfo.collectAsState()
    val showUpdateDialog by vm.showUpdateDialog.collectAsState()
    val context = LocalContext.current
    val clipboard = LocalClipboardManager.current

    var selectedTab by remember { mutableIntStateOf(0) }
    var menuExpanded by remember { mutableStateOf(false) }
    var showGuideDialog by remember { mutableStateOf(false) }
    var manualIp by remember { mutableStateOf("192.168.1.") }
    var joinPin by remember { mutableStateOf("") }
    var hostRoomName by remember { mutableStateOf("Android SyncSonic") }
    var hostPin by remember { mutableStateOf("") }

    val windowsReleaseUrl = "https://github.com/ashishpandey369/SyncSonic/releases"

    if (showUpdateDialog) {
        updateInfo?.let { upd ->
            AlertDialog(
                onDismissRequest = { vm.dismissUpdatePrompt() },
                containerColor = CardDark,
                title = {
                    Text(
                        if (upd.isFromPlayStore) "Play Store Update Available" else "Update Available (${upd.latestTag})",
                        color = AccentBlue,
                        fontWeight = FontWeight.Bold
                    )
                },
                text = {
                    Text(
                        if (upd.isFromPlayStore) {
                            "A newer version of SyncSonic (${upd.latestTag}) is available on Google Play Store."
                        } else {
                            "A newer version of SyncSonic (${upd.latestTag}) is available on GitHub."
                        },
                        color = TextPrimary,
                        fontSize = 13.sp
                    )
                },
                confirmButton = {
                    Button(
                        onClick = {
                            vm.dismissUpdatePrompt()
                            val targetUri = if (upd.isFromPlayStore) {
                                Uri.parse("market://details?id=${context.packageName}")
                            } else {
                                Uri.parse(upd.downloadUrl)
                            }
                            runCatching {
                                context.startActivity(Intent(Intent.ACTION_VIEW, targetUri))
                            }.onFailure {
                                context.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(upd.downloadUrl)))
                            }
                        },
                        colors = ButtonDefaults.buttonColors(containerColor = AccentGreen)
                    ) {
                        Text(if (upd.isFromPlayStore) "Update on Play Store" else "Update")
                    }
                },
                dismissButton = {
                    TextButton(onClick = { vm.dismissUpdatePrompt() }) {
                        Text("Later", color = TextMuted)
                    }
                }
            )
        }
    }

    if (showGuideDialog) {
        ConnectivityGuideDialog(
            windowsReleaseUrl = windowsReleaseUrl,
            onCopyWindowsLink = {
                clipboard.setText(AnnotatedString(windowsReleaseUrl))
            },
            onOpenWindowsDownload = {
                val intent = Intent(Intent.ACTION_VIEW, Uri.parse(windowsReleaseUrl))
                context.startActivity(intent)
            },
            onDismiss = { showGuideDialog = false }
        )
    }

    Surface(modifier = Modifier.fillMaxSize(), color = BgDark) {
        Column(
            modifier = Modifier
                .fillMaxSize()
                .statusBarsPadding()
                .padding(16.dp)
                .verticalScroll(rememberScrollState())
        ) {
            // Header
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Row(
                    modifier = Modifier.weight(1f),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Image(
                        painter = painterResource(id = R.drawable.syncsonic_logo),
                        contentDescription = "SyncSonic Logo",
                        contentScale = ContentScale.Crop,
                        modifier = Modifier
                            .size(42.dp)
                            .clip(RoundedCornerShape(10.dp))
                            .border(1.dp, BorderDark, RoundedCornerShape(10.dp))
                    )
                    Spacer(Modifier.width(10.dp))
                    Column {
                        Text("SyncSonic", fontSize = 24.sp, fontWeight = FontWeight.Bold, color = AccentBlue)
                        Text("ONE SOURCE. EVERY EAR.", fontSize = 10.sp, color = TextMuted, fontWeight = FontWeight.SemiBold)
                    }
                }
                Row(verticalAlignment = Alignment.CenterVertically) {
                    val hasUpd = updateInfo != null
                    Box(
                        modifier = Modifier
                            .padding(end = 6.dp)
                            .clip(RoundedCornerShape(12.dp))
                            .background(if (hasUpd) Color(0xFF3B2308) else Color(0xFF163826))
                            .border(1.dp, if (hasUpd) Color(0xFFD29922) else Color(0xFF2EA043), RoundedCornerShape(12.dp))
                            .clickable { vm.openUpdatePrompt() }
                            .padding(horizontal = 8.dp, vertical = 4.dp)
                    ) {
                        Text(
                            text = if (hasUpd) "Update" else "v${BuildConfig.VERSION_NAME}",
                            color = if (hasUpd) Color(0xFFF0883E) else Color(0xFF3FB950),
                            fontSize = 11.sp,
                            fontWeight = FontWeight.Bold
                        )
                    }
                    OutlinedButton(onClick = { vm.refreshOutputRoute() }) {
                        Text(
                            if (route.isBluetooth) "BT: ${route.deviceName}" else route.deviceName,
                            color = TextPrimary,
                            fontSize = 11.sp
                        )
                    }
                    Box {
                        IconButton(onClick = { menuExpanded = true }) {
                            Icon(
                                imageVector = Icons.Default.MoreVert,
                                contentDescription = "More options",
                                tint = TextPrimary
                            )
                        }
                        DropdownMenu(
                            expanded = menuExpanded,
                            onDismissRequest = { menuExpanded = false },
                            containerColor = CardDark
                        ) {
                            DropdownMenuItem(
                                text = {
                                    Column {
                                        Text("Download Windows App (.exe)", color = TextPrimary, fontWeight = FontWeight.SemiBold)
                                        Text("github.com/ashishpandey369/SyncSonic/releases", color = TextMuted, fontSize = 11.sp)
                                    }
                                },
                                onClick = {
                                    menuExpanded = false
                                    val intent = Intent(Intent.ACTION_VIEW, Uri.parse(windowsReleaseUrl))
                                    context.startActivity(intent)
                                }
                            )
                            HorizontalDivider(color = BorderDark)
                            DropdownMenuItem(
                                text = {
                                    Column {
                                        Text("How Connectivity Works (Guide)", color = TextPrimary, fontWeight = FontWeight.SemiBold)
                                        Text("Learn how multi-ear streaming & sync works", color = TextMuted, fontSize = 11.sp)
                                    }
                                },
                                onClick = {
                                    menuExpanded = false
                                    showGuideDialog = true
                                }
                            )
                        }
                    }
                }
            }

            Spacer(Modifier.height(8.dp))
            Text(route.osCapabilityNote, color = TextMuted, fontSize = 11.sp)
            Spacer(Modifier.height(14.dp))

            // Mode Tabs
            TabRow(selectedTabIndex = selectedTab, containerColor = CardDark, contentColor = AccentBlue) {
                Tab(selected = selectedTab == 0, onClick = { selectedTab = 0 }, text = { Text("Join Room") })
                Tab(selected = selectedTab == 1, onClick = { selectedTab = 1 }, text = { Text("Host Stream") })
                Tab(selected = selectedTab == 2, onClick = { selectedTab = 2 }, text = { Text("Calibrate") })
            }

            Spacer(Modifier.height(14.dp))

            when (selectedTab) {
                0 -> {
                    // Discovered Rooms
                    SectionCard("Nearby SyncSonic Rooms (Auto-Discovered)") {
                        if (recv.discoveredRooms.isEmpty()) {
                            Text(
                                "Listening for SyncSonic hosts on Wi-Fi / Hotspot (UDP 47200)...",
                                color = TextMuted,
                                fontSize = 12.sp
                            )
                        } else {
                            recv.discoveredRooms.forEach { room ->
                                Row(
                                    modifier = Modifier
                                        .fillMaxWidth()
                                        .padding(vertical = 6.dp)
                                        .border(1.dp, BorderDark, RoundedCornerShape(8.dp))
                                        .clickable { vm.joinRoom(room.hostIp, joinPin, room.audioPort) }
                                        .padding(12.dp),
                                    horizontalArrangement = Arrangement.SpaceBetween,
                                    verticalAlignment = Alignment.CenterVertically
                                ) {
                                    Column {
                                        Text(room.roomName, color = TextPrimary, fontWeight = FontWeight.SemiBold)
                                        Text(
                                            "${room.hostIp} • ${room.clientCount} listener(s)" +
                                                if (room.requiresPin) " • PIN required" else "",
                                            color = TextMuted,
                                            fontSize = 12.sp
                                        )
                                    }
                                    Button(
                                        onClick = { vm.joinRoom(room.hostIp, joinPin, room.audioPort) },
                                        colors = ButtonDefaults.buttonColors(containerColor = AccentBlue)
                                    ) {
                                        Text("Join")
                                    }
                                }
                            }
                        }

                        Spacer(Modifier.height(10.dp))
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            OutlinedTextField(
                                value = manualIp,
                                onValueChange = { manualIp = it },
                                label = { Text("Host IP") },
                                modifier = Modifier.weight(1.4f),
                                singleLine = true
                            )
                            Spacer(Modifier.width(8.dp))
                            OutlinedTextField(
                                value = joinPin,
                                onValueChange = { joinPin = it },
                                label = { Text("PIN") },
                                modifier = Modifier.weight(0.8f),
                                singleLine = true
                            )
                        }
                        Spacer(Modifier.height(10.dp))
                        Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                            Button(
                                onClick = {
                                    if (recv.connected) vm.leaveRoom() else vm.joinRoom(manualIp, joinPin)
                                },
                                colors = ButtonDefaults.buttonColors(
                                    containerColor = if (recv.connected) Color(0xFFDA3633) else AccentGreen
                                ),
                                modifier = Modifier.fillMaxWidth()
                            ) {
                                Text(if (recv.connected) "Disconnect" else "Connect by IP")
                            }
                        }
                    }

                    Spacer(Modifier.height(12.dp))

                    // Sync Telemetry
                    SectionCard("Live Sync Status") {
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.SpaceBetween,
                            verticalAlignment = Alignment.CenterVertically
                        ) {
                            Text(recv.statusText, color = AccentBlue, fontWeight = FontWeight.SemiBold)
                            val healthLabel = when {
                                !recv.connected -> "IDLE"
                                kotlin.math.abs(recv.driftMs) < 12.0 -> "SYNC LOCKED"
                                kotlin.math.abs(recv.driftMs) < 35.0 -> "ALIGNING"
                                else -> "RESYNCING"
                            }
                            Text(
                                healthLabel,
                                color = if (recv.connected && kotlin.math.abs(recv.driftMs) < 15.0) Color(0xFF3FB950) else TextMuted,
                                fontSize = 11.sp,
                                fontWeight = FontWeight.Bold
                            )
                        }
                        Spacer(Modifier.height(6.dp))
                        Text(
                            "RTT: %.1f ms  |  Drift: %+.1f ms  |  Buffer: %d frames  |  Packets: %d".format(
                                recv.rttMs, recv.driftMs, recv.queuedFrames, recv.packetsReceived
                            ),
                            color = TextMuted,
                            fontSize = 12.sp
                        )
                        Spacer(Modifier.height(8.dp))
                        LinearProgressIndicator(
                            progress = { recv.peakLevel.coerceIn(0f, 1f) },
                            modifier = Modifier.fillMaxWidth().height(8.dp),
                            color = AccentBlue,
                            trackColor = BgDark
                        )
                    }

                    Spacer(Modifier.height(12.dp))

                    // Per-Earphone Personal Controls
                    SectionCard("My Earphone Profile") {
                        Text("Volume: ${(prof.volume * 100).roundToInt()}%", color = TextPrimary, fontSize = 13.sp)
                        Slider(
                            value = prof.volume,
                            onValueChange = { v -> vm.updateProfile { it.copy(volume = v) } },
                            valueRange = 0f..2f
                        )

                        Text("Sync Delay Offset: ${prof.delayMs.roundToInt()} ms", color = TextPrimary, fontSize = 13.sp)
                        Slider(
                            value = prof.delayMs,
                            onValueChange = { d -> vm.updateProfile { it.copy(delayMs = d) } },
                            valueRange = 0f..500f
                        )

                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.SpaceBetween,
                            verticalAlignment = Alignment.CenterVertically
                        ) {
                            Row(verticalAlignment = Alignment.CenterVertically) {
                                Checkbox(
                                    checked = prof.monoDownmix,
                                    onCheckedChange = { m -> vm.updateProfile { it.copy(monoDownmix = m) } }
                                )
                                Text("1-Earbud Mono", color = TextPrimary, fontSize = 13.sp)
                            }
                            Row(verticalAlignment = Alignment.CenterVertically) {
                                Checkbox(
                                    checked = prof.muted,
                                    onCheckedChange = { m -> vm.updateProfile { it.copy(muted = m) } }
                                )
                                Text("Mute", color = TextPrimary, fontSize = 13.sp)
                            }
                        }

                        Spacer(Modifier.height(6.dp))
                        Text("EQ Preset", color = TextMuted, fontSize = 12.sp)
                        Spacer(Modifier.height(6.dp))
                        val presets = listOf("Flat", "Bass", "Vocal", "Treble", "Cinema")
                        Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                            presets.forEachIndexed { idx, label ->
                                FilterChip(
                                    selected = prof.eqPreset == idx,
                                    onClick = { vm.updateProfile { it.copy(eqPreset = idx) } },
                                    label = { Text(label, fontSize = 11.sp) }
                                )
                            }
                        }
                    }
                }

                1 -> {
                    SectionCard("Broadcast From This Phone") {
                        Text(
                            "Turn this Android phone into a SyncSonic Host over Wi-Fi or Portable Hotspot. " +
                                "Note: Android OS restricts capture on DRM-protected apps (like Netflix).",
                            color = TextMuted,
                            fontSize = 12.sp
                        )
                        Spacer(Modifier.height(10.dp))
                        OutlinedTextField(
                            value = hostRoomName,
                            onValueChange = { hostRoomName = it },
                            label = { Text("Room Name") },
                            modifier = Modifier.fillMaxWidth(),
                            singleLine = true
                        )
                        Spacer(Modifier.height(8.dp))
                        OutlinedTextField(
                            value = hostPin,
                            onValueChange = { hostPin = it },
                            label = { Text("PIN (Optional)") },
                            modifier = Modifier.fillMaxWidth(),
                            singleLine = true
                        )
                        Spacer(Modifier.height(12.dp))

                        if (!host.broadcasting) {
                            Button(
                                onClick = { onRequestCaptureHost(hostRoomName, hostPin) },
                                colors = ButtonDefaults.buttonColors(containerColor = AccentBlue),
                                modifier = Modifier.fillMaxWidth()
                            ) {
                                Text("Broadcast Phone Audio (Spotify / YouTube)")
                            }
                            Spacer(Modifier.height(8.dp))
                            OutlinedButton(
                                onClick = { vm.startToneHost(hostRoomName, hostPin) },
                                modifier = Modifier.fillMaxWidth()
                            ) {
                                Text("Broadcast Stereo Test Tone")
                            }
                        } else {
                            Text(host.statusText, color = AccentBlue, fontWeight = FontWeight.SemiBold)
                            Text("Connected Listeners: ${host.clientCount}", color = TextPrimary, fontSize = 13.sp)
                            Spacer(Modifier.height(10.dp))
                            Button(
                                onClick = { vm.stopHost() },
                                colors = ButtonDefaults.buttonColors(containerColor = Color(0xFFDA3633)),
                                modifier = Modifier.fillMaxWidth()
                            ) {
                                Text("Stop Broadcasting")
                            }
                        }
                    }
                }

                2 -> {
                    SectionCard("Auto-Acoustic Latency Calibration") {
                        Text(cal.message, color = TextPrimary, fontSize = 13.sp)
                        Spacer(Modifier.height(12.dp))
                        Button(
                            onClick = { vm.runAcousticCalibration() },
                            enabled = !cal.running,
                            colors = ButtonDefaults.buttonColors(containerColor = AccentPurple),
                            modifier = Modifier.fillMaxWidth()
                        ) {
                            Text(if (cal.running) "Measuring..." else "Run Acoustic Chirp Test")
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun ConnectivityGuideDialog(
    windowsReleaseUrl: String,
    onCopyWindowsLink: () -> Unit,
    onOpenWindowsDownload: () -> Unit,
    onDismiss: () -> Unit
) {
    AlertDialog(
        onDismissRequest = onDismiss,
        containerColor = CardDark,
        title = {
            Text("How SyncSonic Streams to Every Ear", color = AccentBlue, fontWeight = FontWeight.Bold)
        },
        text = {
            Column(modifier = Modifier.verticalScroll(rememberScrollState())) {
                Text("1. Why One Phone Alone Cannot Drive 2 Classic BT Earphones", color = TextPrimary, fontWeight = FontWeight.SemiBold, fontSize = 13.sp)
                Text(
                    "Standard Android (AOSP) locks Classic Bluetooth A2DP media routing to 1 headset at a time, and LE Audio Broadcast APIs require OEM system privileges. SyncSonic solves this cleanly without root:",
                    color = TextMuted, fontSize = 12.sp
                )
                Spacer(Modifier.height(10.dp))

                Text("2. Windows PC Mode (Direct Multi-Bluetooth Hub)", color = TextPrimary, fontWeight = FontWeight.SemiBold, fontSize = 13.sp)
                Text(
                    "• Install SyncSonic-Setup.exe on your Windows 10/11 PC.\n" +
                        "• Pair 2–3 Bluetooth earphones directly to Windows.\n" +
                        "• SyncSonic captures Windows system audio via WASAPI Loopback and splits it into isolated audio worker threads—one per earphone—with independent volume, 1-ear Mono, 3-band EQ, and Auto-Acoustic Delay alignment.",
                    color = TextMuted, fontSize = 12.sp
                )
                Spacer(Modifier.height(10.dp))

                Text("3. Wi-Fi / Hotspot Audio Mesh (Windows ↔ Android)", color = TextPrimary, fontWeight = FontWeight.SemiBold, fontSize = 13.sp)
                Text(
                    "• Connect your PC and Android phones to the same Wi-Fi or Phone Hotspot.\n" +
                        "• Host broadcasts a Discovery Beacon on UDP 47200 so phones find the room automatically.\n" +
                        "• Audio is encoded in ultra-low-latency 4:1 IMA-ADPCM and sent over UDP 47201.\n" +
                        "• Each phone runs NTP-style Clock Sync (ClockPing/ClockPong) + an Adaptive Jitter Buffer so every listener's Bluetooth earbuds stay locked to the exact beat.",
                    color = TextMuted, fontSize = 12.sp
                )
                Spacer(Modifier.height(10.dp))

                Text("4. Get the Windows Installer (SyncSonic-Setup.exe)", color = TextPrimary, fontWeight = FontWeight.SemiBold, fontSize = 13.sp)
                Text(windowsReleaseUrl, color = AccentBlue, fontSize = 11.sp)
            }
        },
        confirmButton = {
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                TextButton(onClick = onCopyWindowsLink) {
                    Text("Copy Link", color = TextPrimary)
                }
                Button(
                    onClick = onOpenWindowsDownload,
                    colors = ButtonDefaults.buttonColors(containerColor = AccentBlue)
                ) {
                    Text("Download")
                }
            }
        },
        dismissButton = {
            TextButton(onClick = onDismiss) {
                Text("Close", color = TextMuted)
            }
        }
    )
}

@Composable
private fun SectionCard(title: String, content: @Composable ColumnScope.() -> Unit) {
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .background(CardDark, RoundedCornerShape(12.dp))
            .border(1.dp, BorderDark, RoundedCornerShape(12.dp))
            .padding(14.dp)
    ) {
        Text(title, color = TextPrimary, fontSize = 15.sp, fontWeight = FontWeight.SemiBold)
        Spacer(Modifier.height(10.dp))
        content()
    }
}
