package com.syncsonic.app.ui

import android.content.Intent
import android.net.Uri
import android.os.Build
import androidx.activity.compose.BackHandler
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.Spring
import androidx.compose.animation.core.animateDpAsState
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.spring
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.slideInVertically
import androidx.compose.animation.slideOutVertically
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectHorizontalDragGestures
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.List
import androidx.compose.material.icons.filled.*
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.platform.LocalClipboardManager
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalLifecycleOwner
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleEventObserver
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.text.AnnotatedString
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlin.math.roundToInt
import coil.compose.AsyncImage
import com.syncsonic.app.BuildConfig
import com.syncsonic.app.R
import com.syncsonic.app.music.MediaItemKind
import com.syncsonic.app.music.MusicCatalogRepository
import com.syncsonic.app.music.MusicTrackItem
import dev.chrisbanes.haze.HazeDefaults
import dev.chrisbanes.haze.HazeState
import dev.chrisbanes.haze.HazeTint
import dev.chrisbanes.haze.haze
import dev.chrisbanes.haze.hazeChild

private val BgDark = Color(0xFF090C12)
private val CardDark = Color(0xFF141923)
private val BorderDark = Color(0x28FFFFFF)
private val AccentBlue = Color(0xFF38BDF8)
private val AccentPurple = Color(0xFFA855F7)
private val AccentGreen = Color(0xFF238636)
private val TextPrimary = Color(0xFFF1F5F9)
private val TextMuted = Color(0xFF94A3B8)

@Composable
fun SyncSonicScreen(
    vm: SyncSonicViewModel,
    onRequestCaptureHost: (roomName: String, pin: String) -> Unit
) {
    val app by vm.appearance.collectAsState()
    val playerState by vm.playerState.collectAsState()
    val trending by vm.trendingTracks.collectAsState()
    val selectedMood by vm.selectedMood.collectAsState()
    val radioStations by vm.radioStations.collectAsState()
    val radioLoading by vm.radioLoading.collectAsState()
    val libraryTracks by vm.libraryTracks.collectAsState()
    val recentTracks by vm.recentTracks.collectAsState()
    val searchTracks by vm.searchTrackResults.collectAsState()
    val searchRadios by vm.searchRadioResults.collectAsState()
    val isSearching by vm.isSearching.collectAsState()
    val lyrics by vm.lyrics.collectAsState()
    val dlProgress by vm.downloadProgress.collectAsState()
    val recv by vm.receiverState.collectAsState()
    val host by vm.hostState.collectAsState()
    val updateInfo by vm.updateInfo.collectAsState()
    val showUpdateDialog by vm.showUpdateDialog.collectAsState()
    val updateDownload by vm.updateDownload.collectAsState()

    val context = LocalContext.current
    val lifecycleOwner = LocalLifecycleOwner.current
    val clipboard = LocalClipboardManager.current
    val hazeState = remember { HazeState() }

    // Automatically resume APK installation right after the user grants "Install unknown apps"
    DisposableEffect(lifecycleOwner) {
        val observer = LifecycleEventObserver { _, event ->
            if (event == Lifecycle.Event.ON_RESUME) {
                vm.onAppResumed()
            }
        }
        lifecycleOwner.lifecycle.addObserver(observer)
        onDispose { lifecycleOwner.lifecycle.removeObserver(observer) }
    }

    var selectedTab by remember { mutableIntStateOf(0) } // 0=Home,1=Explore,2=Radio,3=Library,4=Search
    var showLanguagePicker by remember { mutableStateOf(false) }
    var showNowPlaying by remember { mutableStateOf(false) }
    var showSettings by remember { mutableStateOf(false) }
    var settingsInitialTab by remember { mutableIntStateOf(1) }
    var menuExpanded by remember { mutableStateOf(false) }
    var showGuideDialog by remember { mutableStateOf(false) }
    var searchQuery by remember { mutableStateOf("") }
    var radioSearchQuery by remember { mutableStateOf("") }
    var radioLangChip by remember { mutableStateOf("") }

    val isDark = when (app.themeMode) {
        ThemeMode.DARK -> true
        ThemeMode.LIGHT -> false
        ThemeMode.SYSTEM -> isSystemInDarkTheme()
    }
    val themeBg = if (isDark) BgDark else Color(0xFFF1F5F9)
    val themeCard = if (isDark) CardDark else Color(0xFFFFFFFF)
    val themeBorder = if (isDark) BorderDark else Color(0x220F172A)
    val themeText = if (isDark) TextPrimary else Color(0xFF0F172A)
    val themeMuted = if (isDark) TextMuted else Color(0xFF475569)

    val windowsReleaseUrl = "https://github.com/ashishpandey369/SyncSonic/releases"
    val useRealGlass = app.liquidGlass && !app.reduceDynamicBlur && !app.betterGlassPerf && Build.VERSION.SDK_INT >= Build.VERSION_CODES.S

    // Intercept Android Back button so it navigates within the app instead of exiting immediately
    BackHandler(
        enabled = showLanguagePicker || showNowPlaying || showSettings || showGuideDialog ||
            (showUpdateDialog && !updateDownload.downloading) || selectedTab != 0
    ) {
        when {
            showLanguagePicker && app.hasSelectedLanguages -> showLanguagePicker = false
            showNowPlaying -> showNowPlaying = false
            showSettings -> showSettings = false
            showGuideDialog -> showGuideDialog = false
            showUpdateDialog && !updateDownload.downloading -> vm.dismissUpdatePrompt()
            selectedTab != 0 -> selectedTab = 0
        }
    }

    val glassModifier: (RoundedCornerShape) -> Modifier = { shape ->
        if (useRealGlass) {
            Modifier
                .clip(shape)
                .hazeChild(
                    state = hazeState,
                    style = HazeDefaults.style(
                        backgroundColor = themeCard,
                        tint = HazeTint(if (isDark) Color(0x66141923) else Color(0xCCFFFFFF)),
                        blurRadius = 22.dp
                    )
                )
                .border(1.dp, if (isDark) Color(0x3DFFFFFF) else Color(0x330F172A), shape)
        } else if (app.reduceDynamicBlur) {
            Modifier
                .clip(shape)
                .background(if (isDark) Color(0xF0141923) else Color(0xF5FFFFFF), shape)
                .border(1.dp, themeBorder, shape)
        } else {
            Modifier
                .clip(shape)
                .background(
                    Brush.verticalGradient(
                        if (isDark) listOf(Color(0xD91A2232), Color(0xE6101520))
                        else listOf(Color(0xE6FFFFFF), Color(0xE6E2E8F0))
                    ),
                    shape
                )
                .border(1.dp, if (isDark) Color(0x38FFFFFF) else Color(0x330F172A), shape)
        }
    }

    if (!app.hasSelectedLanguages || showLanguagePicker) {
        LanguagePickerOverlay(
            initialSelection = app.preferredLanguages,
            onConfirm = { langs ->
                vm.setLanguages(langs)
                showLanguagePicker = false
            },
            onDismiss = if (app.hasSelectedLanguages) { { showLanguagePicker = false } } else null
        )
        return
    }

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
                    Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                        Text(
                            if (upd.isFromPlayStore) "A newer version (${upd.latestTag}) is available on Google Play Store."
                            else "A newer version (${upd.latestTag}) is available on GitHub.",
                            color = TextPrimary, fontSize = 13.sp
                        )
                        if (updateDownload.downloading || updateDownload.readyToInstallPath != null) {
                            if (updateDownload.progress >= 0f) {
                                LinearProgressIndicator(
                                    progress = { updateDownload.progress.coerceIn(0f, 1f) },
                                    modifier = Modifier.fillMaxWidth().height(8.dp).clip(RoundedCornerShape(4.dp)),
                                    color = AccentGreen,
                                    trackColor = Color(0xFF0D1117)
                                )
                            } else {
                                LinearProgressIndicator(
                                    modifier = Modifier.fillMaxWidth().height(8.dp).clip(RoundedCornerShape(4.dp)),
                                    color = AccentGreen,
                                    trackColor = Color(0xFF0D1117)
                                )
                            }
                            Row(
                                modifier = Modifier.fillMaxWidth(),
                                horizontalArrangement = Arrangement.SpaceBetween
                            ) {
                                Text(
                                    updateDownload.statusMessage.ifBlank { "Downloading..." },
                                    color = TextPrimary,
                                    fontSize = 11.5.sp
                                )
                                val dlMb = updateDownload.downloadedBytes / (1024f * 1024f)
                                val sizeLabel = if (updateDownload.totalBytes > 0L) {
                                    val totMb = updateDownload.totalBytes / (1024f * 1024f)
                                    "%.1f / %.1f MB".format(dlMb, totMb)
                                } else {
                                    "%.1f MB".format(dlMb)
                                }
                                Text(sizeLabel, color = TextMuted, fontSize = 11.5.sp)
                            }
                        }
                        updateDownload.error?.let { err ->
                            Text(err, color = Color(0xFFF85149), fontSize = 12.sp)
                        }
                    }
                },
                confirmButton = {
                    Button(
                        enabled = !updateDownload.downloading,
                        onClick = {
                            if (upd.isFromPlayStore) {
                                vm.dismissUpdatePrompt()
                                val targetUri = Uri.parse("market://details?id=${context.packageName}")
                                runCatching { context.startActivity(Intent(Intent.ACTION_VIEW, targetUri)) }
                                    .onFailure { runCatching { context.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(upd.downloadUrl))) } }
                            } else if (upd.downloadUrl.endsWith(".apk", ignoreCase = true)) {
                                vm.startInAppUpdateDownload(upd)
                            } else {
                                vm.dismissUpdatePrompt()
                                runCatching { context.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(upd.downloadUrl))) }
                            }
                        },
                        colors = ButtonDefaults.buttonColors(containerColor = AccentGreen)
                    ) {
                        Text(
                            when {
                                upd.isFromPlayStore -> "Update on Play Store"
                                updateDownload.downloading -> "Downloading..."
                                updateDownload.readyToInstallPath != null -> "Install Update"
                                else -> "Update Now"
                            }
                        )
                    }
                },
                dismissButton = {
                    TextButton(
                        enabled = !updateDownload.downloading,
                        onClick = { vm.dismissUpdatePrompt() }
                    ) { Text("Later", color = TextMuted) }
                }
            )
        }
    }

    if (showGuideDialog) {
        ConnectivityGuideDialog(
            windowsReleaseUrl = windowsReleaseUrl,
            onCopyWindowsLink = { clipboard.setText(AnnotatedString(windowsReleaseUrl)) },
            onOpenWindowsDownload = { runCatching { context.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(windowsReleaseUrl))) } },
            onDismiss = { showGuideDialog = false }
        )
    }

    Box(modifier = Modifier.fillMaxSize().background(themeBg)) {
        // Main scrollable content tagged as hazeSource
        Column(
            modifier = Modifier
                .fillMaxSize()
                .haze(state = hazeState)
                .statusBarsPadding()
        ) {
            // Top Bar
            Row(
                modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 10.dp),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Image(
                        painter = painterResource(id = R.drawable.syncsonic_logo),
                        contentDescription = "SyncSonic",
                        modifier = Modifier.size(36.dp).clip(RoundedCornerShape(10.dp))
                    )
                    Spacer(Modifier.width(10.dp))
                    Column {
                        Text("SyncSonic", color = themeText, fontSize = 20.sp, fontWeight = FontWeight.Bold)
                        Text("ONE SOURCE. EVERY EAR.", color = themeMuted, fontSize = 9.5.sp, fontWeight = FontWeight.SemiBold)
                    }
                }

                Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    // Every Ear quick pill -> opens Multi-Ear Settings (Version indicator lives inside Settings)
                    Box(
                        modifier = Modifier
                            .clip(RoundedCornerShape(16.dp))
                            .background(if (host.broadcasting || recv.connected) Color(0x3338BDF8) else Color(0x1EFFFFFF))
                            .border(1.dp, if (host.broadcasting || recv.connected) AccentBlue else BorderDark, RoundedCornerShape(16.dp))
                            .clickable { settingsInitialTab = 0; showSettings = true }
                            .padding(horizontal = 10.dp, vertical = 5.dp)
                    ) {
                        Text(
                            when {
                                host.broadcasting -> "Host (${host.clientCount})"
                                recv.connected -> "Synced"
                                else -> "Every Ear"
                            },
                            color = if (host.broadcasting || recv.connected) AccentBlue else TextPrimary,
                            fontSize = 11.sp, fontWeight = FontWeight.SemiBold
                        )
                    }

                    IconButton(onClick = { settingsInitialTab = 1; showSettings = true }, modifier = Modifier.size(34.dp)) {
                        Icon(Icons.Default.Settings, contentDescription = "Settings", tint = themeText)
                    }

                    Box {
                        IconButton(onClick = { menuExpanded = true }, modifier = Modifier.size(34.dp)) {
                            Icon(Icons.Default.MoreVert, contentDescription = "Menu", tint = TextPrimary)
                        }
                        DropdownMenu(expanded = menuExpanded, onDismissRequest = { menuExpanded = false }, containerColor = CardDark) {
                            DropdownMenuItem(
                                text = { Text("Settings", color = TextPrimary) },
                                onClick = { menuExpanded = false; settingsInitialTab = 1; showSettings = true }
                            )
                            DropdownMenuItem(
                                text = { Text("Every Ear (Multi-Device)", color = TextPrimary) },
                                onClick = { menuExpanded = false; settingsInitialTab = 0; showSettings = true }
                            )
                            DropdownMenuItem(
                                text = { Text("Music Languages", color = TextPrimary) },
                                onClick = { menuExpanded = false; showLanguagePicker = true }
                            )
                            DropdownMenuItem(
                                text = { Text("Download Windows App (.exe)", color = TextPrimary) },
                                onClick = {
                                    menuExpanded = false
                                    runCatching { context.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(windowsReleaseUrl))) }
                                }
                            )
                            DropdownMenuItem(
                                text = { Text("How Connectivity Works (Guide)", color = TextPrimary) },
                                onClick = { menuExpanded = false; showGuideDialog = true }
                            )
                        }
                    }
                }
            }

            // Main Tab Body
            Box(modifier = Modifier.weight(1f)) {
                when (selectedTab) {
                    0 -> HomeTab(
                        trending = trending,
                        recents = recentTracks,
                        selectedMood = selectedMood,
                        languages = app.preferredLanguages,
                        dlProgress = dlProgress,
                        onSelectMood = { vm.selectMood(it) },
                        onPlay = { t -> vm.playTrack(t, trending) },
                        onDownload = { t -> vm.downloadTrack(t) },
                        onEditLanguages = { showLanguagePicker = true }
                    )
                    1 -> ExploreTab(
                        languages = app.preferredLanguages,
                        trending = trending,
                        dlProgress = dlProgress,
                        onExploreGenre = { g ->
                            selectedTab = 4
                            searchQuery = g
                            vm.performSearch(g)
                        },
                        onPlay = { t -> vm.playTrack(t, trending) },
                        onDownload = { t -> vm.downloadTrack(t) }
                    )
                    2 -> RadioTab(
                        stations = radioStations,
                        loading = radioLoading,
                        query = radioSearchQuery,
                        activeLangChip = radioLangChip,
                        preferredLanguages = app.preferredLanguages,
                        onQueryChange = { q ->
                            radioSearchQuery = q
                            vm.loadRadioStations(query = q, languageFilter = radioLangChip, reset = true)
                        },
                        onSelectLangChip = { l ->
                            radioLangChip = if (radioLangChip == l) "" else l
                            vm.loadRadioStations(query = radioSearchQuery, languageFilter = radioLangChip, reset = true)
                        },
                        onPlayStation = { s -> vm.playTrack(s, radioStations) },
                        onLoadMore = { vm.loadRadioStations(reset = false) }
                    )
                    3 -> LibraryTab(
                        library = libraryTracks,
                        recents = recentTracks,
                        onRefresh = { vm.refreshLibrary() },
                        onPlay = { t -> vm.playTrack(t, libraryTracks) }
                    )
                    4 -> SearchTab(
                        query = searchQuery,
                        tracks = searchTracks,
                        radios = searchRadios,
                        searching = isSearching,
                        dlProgress = dlProgress,
                        onQueryChange = { q ->
                            searchQuery = q
                            vm.performSearch(q)
                        },
                        onPlayTrack = { t -> vm.playTrack(t, searchTracks) },
                        onPlayRadio = { r -> vm.playTrack(r, searchRadios) },
                        onDownload = { t -> vm.downloadTrack(t) }
                    )
                }
            }
        }

        // Floating Mini-Player + Floating Liquid Glass Nav Bar
        Column(
            modifier = Modifier
                .align(Alignment.BottomCenter)
                .navigationBarsPadding()
                .padding(horizontal = 14.dp, vertical = 10.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            playerState.currentTrack?.let { current ->
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .then(glassModifier(RoundedCornerShape(20.dp)))
                        .clickable { showNowPlaying = true }
                        .padding(horizontal = 12.dp, vertical = 8.dp),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    if (current.artworkUrl.isNotBlank()) {
                        AsyncImage(
                            model = current.artworkUrl,
                            contentDescription = current.title,
                            contentScale = ContentScale.Crop,
                            modifier = Modifier.size(42.dp).clip(RoundedCornerShape(10.dp))
                        )
                    } else {
                        Image(
                            painter = painterResource(id = R.drawable.syncsonic_logo),
                            contentDescription = current.title,
                            modifier = Modifier.size(42.dp).clip(RoundedCornerShape(10.dp))
                        )
                    }
                    Spacer(Modifier.width(10.dp))
                    Column(modifier = Modifier.weight(1f)) {
                        Text(current.title, color = Color.White, fontSize = 13.5.sp, fontWeight = FontWeight.SemiBold, maxLines = 1, overflow = TextOverflow.Ellipsis)
                        Text(if (current.isRadio) "LIVE RADIO • ${current.genre}" else current.artist, color = TextMuted, fontSize = 11.sp, maxLines = 1, overflow = TextOverflow.Ellipsis)
                    }
                    IconButton(onClick = { vm.musicPlayer.togglePlayPause() }) {
                        if (playerState.isPlaying) {
                            Text("||", color = Color.White, fontSize = 16.sp, fontWeight = FontWeight.Bold)
                        } else {
                            Icon(Icons.Default.PlayArrow, contentDescription = "Play", tint = Color.White)
                        }
                    }
                    IconButton(onClick = { vm.playNext() }) {
                        Text(">>", color = AccentBlue, fontSize = 14.sp, fontWeight = FontWeight.Bold)
                    }
                }
            }

            // Floating Liquid Glass Bottom Nav Bar with draggable magnifying-glass lens pill
            val navItems = remember {
                listOf(
                    Triple("Home", Icons.Default.Home, 0),
                    Triple("Explore", Icons.Default.Star, 1),
                    Triple("Radio", Icons.Default.Notifications, 2),
                    Triple("Library", Icons.AutoMirrored.Filled.List, 3),
                    Triple("Search", Icons.Default.Search, 4)
                )
            }
            var barWidthPx by remember { mutableIntStateOf(1) }
            var dragging by remember { mutableStateOf(false) }
            var dragFraction by remember { mutableFloatStateOf(selectedTab.toFloat()) }
            val targetFraction = if (dragging) dragFraction else selectedTab.toFloat()
            val animatedIndex by animateFloatAsState(
                targetValue = targetFraction,
                animationSpec = spring(
                    dampingRatio = if (dragging) Spring.DampingRatioNoBouncy else Spring.DampingRatioMediumBouncy,
                    stiffness = if (dragging) Spring.StiffnessHigh else Spring.StiffnessMediumLow
                ),
                label = "navLensPos"
            )
            val lensScale by animateFloatAsState(
                targetValue = if (dragging) 1.14f else 1.0f,
                animationSpec = spring(dampingRatio = Spring.DampingRatioMediumBouncy, stiffness = Spring.StiffnessMedium),
                label = "navLensScale"
            )
            val density = LocalDensity.current

            Box(
                modifier = Modifier
                    .fillMaxWidth()
                    .height(64.dp)
                    .then(glassModifier(RoundedCornerShape(32.dp)))
                    .padding(horizontal = 6.dp)
                    .onSizeChanged { barWidthPx = it.width.coerceAtLeast(1) }
                    .pointerInput(navItems.size) {
                        detectHorizontalDragGestures(
                            onDragStart = { offset ->
                                dragging = true
                                val frac = (offset.x / barWidthPx.toFloat()) * navItems.size - 0.5f
                                dragFraction = frac.coerceIn(0f, (navItems.size - 1).toFloat())
                                selectedTab = dragFraction.roundToInt().coerceIn(0, navItems.lastIndex)
                            },
                            onDragEnd = {
                                dragging = false
                                selectedTab = dragFraction.roundToInt().coerceIn(0, navItems.lastIndex)
                            },
                            onDragCancel = {
                                dragging = false
                            },
                            onHorizontalDrag = { change, _ ->
                                change.consume()
                                val frac = (change.position.x / barWidthPx.toFloat()) * navItems.size - 0.5f
                                dragFraction = frac.coerceIn(0f, (navItems.size - 1).toFloat())
                                val nextTab = dragFraction.roundToInt().coerceIn(0, navItems.lastIndex)
                                if (nextTab != selectedTab) selectedTab = nextTab
                            }
                        )
                    },
                contentAlignment = Alignment.CenterStart
            ) {
                val itemWidthPx = barWidthPx.toFloat() / navItems.size.toFloat()
                val itemWidthDp = with(density) { itemWidthPx.toDp() }
                // Draggable / spring-animated Liquid Glass Magnifying Lens (matching specular rim)
                Box(
                    modifier = Modifier
                        .offset {
                            IntOffset(x = (animatedIndex * itemWidthPx).roundToInt(), y = 0)
                        }
                        .width(itemWidthDp)
                        .height(54.dp)
                        .graphicsLayer {
                            scaleX = lensScale
                            scaleY = lensScale
                        }
                        .padding(horizontal = 2.dp)
                        .clip(RoundedCornerShape(27.dp))
                        .background(
                            Brush.radialGradient(
                                colors = listOf(
                                    Color(if (dragging) 0x80FFFFFF else 0x52FFFFFF),
                                    Color(if (dragging) 0x4438BDF8 else 0x2638BDF8),
                                    Color(if (dragging) 0x33FFFFFF else 0x16FFFFFF)
                                )
                            )
                        )
                        .border(
                            width = if (dragging) 2.dp else 1.3.dp,
                            brush = Brush.verticalGradient(
                                listOf(Color(0xEEFFFFFF), Color(0x6638BDF8), Color(0xAAFFFFFF))
                            ),
                            shape = RoundedCornerShape(27.dp)
                        )
                )

                Row(
                    modifier = Modifier.fillMaxSize(),
                    horizontalArrangement = Arrangement.SpaceEvenly,
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    navItems.forEach { (label, icon, idx) ->
                        val dist = kotlin.math.abs(animatedIndex - idx).coerceIn(0f, 1f)
                        val magnify = 1f + (1f - dist) * (if (dragging) 0.22f else 0.08f)
                        val active = selectedTab == idx
                        Column(
                            modifier = Modifier
                                .weight(1f)
                                .fillMaxHeight()
                                .clip(RoundedCornerShape(26.dp))
                                .clickable { selectedTab = idx }
                                .graphicsLayer {
                                    scaleX = magnify
                                    scaleY = magnify
                                },
                            horizontalAlignment = Alignment.CenterHorizontally,
                            verticalArrangement = Arrangement.Center
                        ) {
                            Icon(
                                icon,
                                contentDescription = label,
                                tint = if (active || dist < 0.45f) Color.White else TextMuted,
                                modifier = Modifier.size(20.dp)
                            )
                            Text(
                                label,
                                color = if (active || dist < 0.45f) Color.White else TextMuted,
                                fontSize = 10.sp,
                                fontWeight = if (active) FontWeight.Bold else FontWeight.Normal
                            )
                        }
                    }
                }
            }
        }

        AnimatedVisibility(visible = showNowPlaying, enter = slideInVertically { it } + fadeIn(), exit = slideOutVertically { it } + fadeOut()) {
            val cur = playerState.currentTrack
            NowPlayingSheet(
                playerState = playerState,
                lyrics = lyrics,
                appearance = app,
                downloadProgress = cur?.let { dlProgress[it.id] },
                activeListenersCount = host.clientCount,
                onTogglePlayPause = { vm.musicPlayer.togglePlayPause() },
                onSeek = { vm.musicPlayer.seekTo(it) },
                onNext = { vm.playNext() },
                onPrev = { vm.playPrevious() },
                onDownload = { vm.downloadTrack(it) },
                onOpenMultiEar = { showNowPlaying = false; settingsInitialTab = 0; showSettings = true },
                onClose = { showNowPlaying = false }
            )
        }

        AnimatedVisibility(visible = showSettings, enter = slideInVertically { it } + fadeIn(), exit = slideOutVertically { it } + fadeOut()) {
            SettingsAndMultiEarSheet(
                vm = vm,
                initialSectionTab = settingsInitialTab,
                isDark = isDark,
                onEditLanguages = { showSettings = false; showLanguagePicker = true },
                onRequestCaptureHost = onRequestCaptureHost,
                onClose = { showSettings = false }
            )
        }
    }
}

@Composable
private fun HomeTab(
    trending: List<MusicTrackItem>,
    recents: List<MusicTrackItem>,
    selectedMood: String,
    languages: List<String>,
    dlProgress: Map<String, Int>,
    onSelectMood: (String) -> Unit,
    onPlay: (MusicTrackItem) -> Unit,
    onDownload: (MusicTrackItem) -> Unit,
    onEditLanguages: () -> Unit
) {
    LazyColumn(
        contentPadding = PaddingValues(start = 16.dp, end = 16.dp, bottom = 155.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        item {
            Row(modifier = Modifier.horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                MusicCatalogRepository.moodCategories.forEach { mood ->
                    val active = selectedMood == mood
                    Box(
                        modifier = Modifier
                            .clip(RoundedCornerShape(18.dp))
                            .background(if (active) Color.White else Color(0x1EFFFFFF))
                            .border(1.dp, if (active) Color.White else BorderDark, RoundedCornerShape(18.dp))
                            .clickable { onSelectMood(mood) }
                            .padding(horizontal = 14.dp, vertical = 7.dp)
                    ) {
                        Text(mood, color = if (active) Color.Black else Color.White, fontSize = 12.5.sp, fontWeight = FontWeight.SemiBold)
                    }
                }
            }
        }

        item {
            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween, verticalAlignment = Alignment.CenterVertically) {
                Text("Top Picks for You", color = Color.White, fontSize = 20.sp, fontWeight = FontWeight.Bold)
                Text(
                    languages.take(2).joinToString(" • "),
                    color = AccentBlue, fontSize = 11.5.sp, fontWeight = FontWeight.SemiBold,
                    modifier = Modifier.clickable { onEditLanguages() }
                )
            }
            Spacer(Modifier.height(8.dp))
            if (trending.isEmpty()) {
                LinearProgressIndicator(modifier = Modifier.fillMaxWidth(), color = AccentBlue)
            } else {
                LazyRow(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                    items(trending.take(8)) { item ->
                        FeaturedCard(item = item, onClick = { onPlay(item) })
                    }
                }
            }
        }

        if (recents.isNotEmpty()) {
            item { Text("Recents", color = Color.White, fontSize = 18.sp, fontWeight = FontWeight.Bold) }
            items(recents.take(4)) { item ->
                TrackRowTile(item = item, progress = dlProgress[item.id], onPlay = { onPlay(item) }, onDownload = { onDownload(item) })
            }
        }

        item { Text("Trending & Mood Mixes", color = Color.White, fontSize = 18.sp, fontWeight = FontWeight.Bold) }
        items(trending) { item ->
            TrackRowTile(item = item, progress = dlProgress[item.id], onPlay = { onPlay(item) }, onDownload = { onDownload(item) })
        }
    }
}

@Composable
private fun ExploreTab(
    languages: List<String>,
    trending: List<MusicTrackItem>,
    dlProgress: Map<String, Int>,
    onExploreGenre: (String) -> Unit,
    onPlay: (MusicTrackItem) -> Unit,
    onDownload: (MusicTrackItem) -> Unit
) {
    val genres = (languages + listOf("Electronic", "Hip-Hop", "Lo-Fi", "Pop", "Acoustic", "Rock")).distinct()
    LazyColumn(
        contentPadding = PaddingValues(start = 16.dp, end = 16.dp, bottom = 155.dp),
        verticalArrangement = Arrangement.spacedBy(10.dp)
    ) {
        item { Text("Explore Languages & Genres", color = Color.White, fontSize = 20.sp, fontWeight = FontWeight.Bold) }
        item {
            Row(modifier = Modifier.horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                genres.forEach { g ->
                    Box(
                        modifier = Modifier
                            .clip(RoundedCornerShape(14.dp))
                            .background(Brush.linearGradient(listOf(Color(0x3338BDF8), Color(0x33A855F7))))
                            .border(1.dp, Color(0x44FFFFFF), RoundedCornerShape(14.dp))
                            .clickable { onExploreGenre(g) }
                            .padding(horizontal = 18.dp, vertical = 14.dp)
                    ) {
                        Text(g, color = Color.White, fontWeight = FontWeight.Bold, fontSize = 13.sp)
                    }
                }
            }
        }
        item { Spacer(Modifier.height(6.dp)); Text("Discover New Tracks", color = Color.White, fontSize = 18.sp, fontWeight = FontWeight.Bold) }
        items(trending) { item ->
            TrackRowTile(item = item, progress = dlProgress[item.id], onPlay = { onPlay(item) }, onDownload = { onDownload(item) })
        }
    }
}

@Composable
private fun RadioTab(
    stations: List<MusicTrackItem>,
    loading: Boolean,
    query: String,
    activeLangChip: String,
    preferredLanguages: List<String>,
    onQueryChange: (String) -> Unit,
    onSelectLangChip: (String) -> Unit,
    onPlayStation: (MusicTrackItem) -> Unit,
    onLoadMore: () -> Unit
) {
    LazyColumn(
        contentPadding = PaddingValues(start = 16.dp, end = 16.dp, bottom = 155.dp),
        verticalArrangement = Arrangement.spacedBy(8.dp)
    ) {
        item {
            Text("Live Radio Directory (40,000+ Channels)", color = Color.White, fontSize = 19.sp, fontWeight = FontWeight.Bold)
            Text("Plays directly inside SyncSonic — streams to every earphone node", color = TextMuted, fontSize = 11.5.sp)
            Spacer(Modifier.height(8.dp))
            OutlinedTextField(
                value = query,
                onValueChange = onQueryChange,
                placeholder = { Text("Search 40,000+ stations (Bollywood, Lo-Fi, Jazz, Pop)...") },
                modifier = Modifier.fillMaxWidth(),
                singleLine = true
            )
            Spacer(Modifier.height(8.dp))
            Row(modifier = Modifier.horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                preferredLanguages.forEach { lang ->
                    val sel = activeLangChip == lang
                    FilterChip(selected = sel, onClick = { onSelectLangChip(lang) }, label = { Text(lang, fontSize = 11.5.sp) })
                }
            }
        }
        items(stations) { st ->
            TrackRowTile(item = st, progress = null, onPlay = { onPlayStation(st) }, onDownload = {})
        }
        item {
            if (loading) {
                CircularProgressIndicator(modifier = Modifier.padding(16.dp), color = AccentBlue)
            } else {
                OutlinedButton(onClick = onLoadMore, modifier = Modifier.fillMaxWidth()) {
                    Text("Load More Radio Channels (${stations.size} loaded)", color = AccentBlue)
                }
            }
        }
    }
}

@Composable
private fun LibraryTab(
    library: List<MusicTrackItem>,
    recents: List<MusicTrackItem>,
    onRefresh: () -> Unit,
    onPlay: (MusicTrackItem) -> Unit
) {
    LazyColumn(
        contentPadding = PaddingValues(start = 16.dp, end = 16.dp, bottom = 155.dp),
        verticalArrangement = Arrangement.spacedBy(8.dp)
    ) {
        item {
            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween, verticalAlignment = Alignment.CenterVertically) {
                Text("Downloads & Local Library", color = Color.White, fontSize = 19.sp, fontWeight = FontWeight.Bold)
                TextButton(onClick = onRefresh) { Text("Refresh", color = AccentBlue) }
            }
        }
        if (library.isEmpty()) {
            item {
                Text(
                    "No downloaded or local audio files yet. Tap Download on tracks from Home/Search or place MP3/M4A files in Music.",
                    color = TextMuted, fontSize = 13.sp
                )
            }
        } else {
            items(library) { item ->
                TrackRowTile(item = item, progress = null, onPlay = { onPlay(item) }, onDownload = {})
            }
        }
        if (recents.isNotEmpty()) {
            item { Spacer(Modifier.height(8.dp)); Text("Recently Played", color = Color.White, fontSize = 17.sp, fontWeight = FontWeight.Bold) }
            items(recents) { item ->
                TrackRowTile(item = item, progress = null, onPlay = { onPlay(item) }, onDownload = {})
            }
        }
    }
}

@Composable
private fun SearchTab(
    query: String,
    tracks: List<MusicTrackItem>,
    radios: List<MusicTrackItem>,
    searching: Boolean,
    dlProgress: Map<String, Int>,
    onQueryChange: (String) -> Unit,
    onPlayTrack: (MusicTrackItem) -> Unit,
    onPlayRadio: (MusicTrackItem) -> Unit,
    onDownload: (MusicTrackItem) -> Unit
) {
    LazyColumn(
        contentPadding = PaddingValues(start = 16.dp, end = 16.dp, bottom = 155.dp),
        verticalArrangement = Arrangement.spacedBy(8.dp)
    ) {
        item {
            OutlinedTextField(
                value = query,
                onValueChange = onQueryChange,
                placeholder = { Text("Search songs, artists, moods, or live radio...") },
                modifier = Modifier.fillMaxWidth(),
                singleLine = true
            )
        }
        if (searching) {
            item { LinearProgressIndicator(modifier = Modifier.fillMaxWidth(), color = AccentBlue) }
        }
        if (tracks.isNotEmpty()) {
            item { Text("Tracks", color = Color.White, fontSize = 16.sp, fontWeight = FontWeight.Bold) }
            items(tracks) { t ->
                TrackRowTile(item = t, progress = dlProgress[t.id], onPlay = { onPlayTrack(t) }, onDownload = { onDownload(t) })
            }
        }
        if (radios.isNotEmpty()) {
            item { Spacer(Modifier.height(6.dp)); Text("Live Radio Channels", color = Color.White, fontSize = 16.sp, fontWeight = FontWeight.Bold) }
            items(radios) { r ->
                TrackRowTile(item = r, progress = null, onPlay = { onPlayRadio(r) }, onDownload = {})
            }
        }
    }
}

@Composable
private fun FeaturedCard(item: MusicTrackItem, onClick: () -> Unit) {
    Box(
        modifier = Modifier
            .width(175.dp)
            .height(215.dp)
            .clip(RoundedCornerShape(18.dp))
            .background(CardDark)
            .border(1.dp, BorderDark, RoundedCornerShape(18.dp))
            .clickable { onClick() }
    ) {
        if (item.artworkUrl.isNotBlank()) {
            AsyncImage(
                model = item.artworkUrl,
                contentDescription = item.title,
                contentScale = ContentScale.Crop,
                modifier = Modifier.fillMaxSize()
            )
        }
        Box(
            modifier = Modifier
                .fillMaxSize()
                .background(
                    Brush.verticalGradient(
                        listOf(Color.Transparent, Color(0xCC090C12), Color(0xF5090C12))
                    )
                )
        )
        Column(
            modifier = Modifier.align(Alignment.BottomStart).padding(12.dp)
        ) {
            Text(item.genre, color = AccentBlue, fontSize = 10.sp, fontWeight = FontWeight.Bold)
            Text(item.title, color = Color.White, fontSize = 14.sp, fontWeight = FontWeight.Bold, maxLines = 2, overflow = TextOverflow.Ellipsis)
            Text(item.artist, color = TextMuted, fontSize = 11.5.sp, maxLines = 1, overflow = TextOverflow.Ellipsis)
        }
    }
}

@Composable
private fun TrackRowTile(
    item: MusicTrackItem,
    progress: Int?,
    onPlay: () -> Unit,
    onDownload: () -> Unit
) {
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(12.dp))
            .background(Color(0x14FFFFFF))
            .border(1.dp, Color(0x1EFFFFFF), RoundedCornerShape(12.dp))
            .clickable { onPlay() }
            .padding(10.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        if (item.artworkUrl.isNotBlank()) {
            AsyncImage(
                model = item.artworkUrl,
                contentDescription = item.title,
                contentScale = ContentScale.Crop,
                modifier = Modifier.size(48.dp).clip(RoundedCornerShape(10.dp))
            )
        } else {
            Image(
                painter = painterResource(id = R.drawable.syncsonic_logo),
                contentDescription = item.title,
                modifier = Modifier.size(48.dp).clip(RoundedCornerShape(10.dp))
            )
        }
        Spacer(Modifier.width(12.dp))
        Column(modifier = Modifier.weight(1f)) {
            Text(item.title, color = Color.White, fontSize = 14.sp, fontWeight = FontWeight.SemiBold, maxLines = 1, overflow = TextOverflow.Ellipsis)
            Text(
                if (item.isRadio) "LIVE • ${item.genre}" else "${item.artist} • ${item.genre}",
                color = TextMuted, fontSize = 11.5.sp, maxLines = 1, overflow = TextOverflow.Ellipsis
            )
        }
        if (item.kind == MediaItemKind.TRACK) {
            TextButton(onClick = onDownload, contentPadding = PaddingValues(horizontal = 8.dp)) {
                Text(if (progress != null) "$progress%" else "Save", color = AccentBlue, fontSize = 11.5.sp)
            }
        } else if (item.isRadio) {
            Box(
                modifier = Modifier
                    .clip(RoundedCornerShape(8.dp))
                    .background(Color(0x2838BDF8))
                    .padding(horizontal = 8.dp, vertical = 4.dp)
            ) {
                Text("LIVE", color = AccentBlue, fontSize = 10.sp, fontWeight = FontWeight.Bold)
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
        title = { Text("How SyncSonic Streams to Every Ear", color = AccentBlue, fontWeight = FontWeight.Bold) },
        text = {
            Column(modifier = Modifier.verticalScroll(rememberScrollState())) {
                Text("1. In-App Music Player + Multi-Ear Mesh", color = TextPrimary, fontWeight = FontWeight.SemiBold, fontSize = 13.sp)
                Text(
                    "Play trending tracks, 40,000+ live radio channels, or offline downloads inside SyncSonic and tap 'Every Ear' to stream synchronously to all nearby Android phones & Windows Bluetooth earphones over Wi-Fi / Hotspot.",
                    color = TextMuted, fontSize = 12.sp
                )
                Spacer(Modifier.height(10.dp))
                Text("2. Windows Multi-Bluetooth Hub", color = TextPrimary, fontWeight = FontWeight.SemiBold, fontSize = 13.sp)
                Text(
                    "Install SyncSonic-Setup.exe on Windows 10/11 to stream both in-app music and external system audio (YouTube/Spotify/Movies) to multiple Bluetooth headphones with Auto-Acoustic Delay Calibration.",
                    color = TextMuted, fontSize = 12.sp
                )
                Spacer(Modifier.height(10.dp))
                Text(windowsReleaseUrl, color = AccentBlue, fontSize = 11.sp)
            }
        },
        confirmButton = {
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                TextButton(onClick = onCopyWindowsLink) { Text("Copy Link", color = TextPrimary) }
                Button(onClick = onOpenWindowsDownload, colors = ButtonDefaults.buttonColors(containerColor = AccentBlue)) {
                    Text("Download")
                }
            }
        },
        dismissButton = {
            TextButton(onClick = onDismiss) { Text("Close", color = TextMuted) }
        }
    )
}
