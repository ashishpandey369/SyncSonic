package com.syncsonic.app.ui

import androidx.compose.animation.core.*
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.KeyboardArrowDown
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.blur
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import coil.compose.AsyncImage
import com.syncsonic.app.R
import com.syncsonic.app.music.LyricLine
import com.syncsonic.app.music.MusicTrackItem
import com.syncsonic.app.music.PlayerUiState

@Composable
fun NowPlayingSheet(
    playerState: PlayerUiState,
    lyrics: List<LyricLine>,
    appearance: AppearanceSettings,
    downloadProgress: Int?,
    activeListenersCount: Int,
    onTogglePlayPause: () -> Unit,
    onSeek: (Long) -> Unit,
    onNext: () -> Unit,
    onPrev: () -> Unit,
    onDownload: (MusicTrackItem) -> Unit,
    onOpenMultiEar: () -> Unit,
    onClose: () -> Unit
) {
    val track = playerState.currentTrack ?: return
    var showLyrics by remember { mutableStateOf(false) }

    val infiniteTransition = rememberInfiniteTransition(label = "bgDrift")
    val drift by if (appearance.reduceAnimation) {
        remember { mutableFloatStateOf(0f) }
    } else {
        infiniteTransition.animateFloat(
            initialValue = 0f,
            targetValue = 1f,
            animationSpec = infiniteRepeatable(
                animation = tween(8000, easing = LinearEasing),
                repeatMode = RepeatMode.Reverse
            ),
            label = "drift"
        )
    }

    val bgBrush = Brush.verticalGradient(
        colors = listOf(
            Color(0xFF1A2540).copy(alpha = 0.98f),
            Color(0xFF121826).copy(alpha = 0.99f),
            Color(0xFF090C12)
        ),
        startY = drift * 220f
    )

    Box(
        modifier = Modifier
            .fillMaxSize()
            .background(bgBrush)
            .statusBarsPadding()
            .navigationBarsPadding()
            .padding(horizontal = 20.dp, vertical = 14.dp)
    ) {
        Column(modifier = Modifier.fillMaxSize()) {
            // Top controls
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                IconButton(onClick = onClose) {
                    Icon(Icons.Default.KeyboardArrowDown, contentDescription = "Close", tint = Color.White, modifier = Modifier.size(30.dp))
                }
                Text(
                    if (track.isRadio) "LIVE RADIO" else "NOW PLAYING",
                    color = Color(0xFF94A3B8),
                    fontSize = 11.sp,
                    fontWeight = FontWeight.Bold
                )
                Row(
                    modifier = Modifier
                        .clip(RoundedCornerShape(18.dp))
                        .background(Color(0x2838BDF8))
                        .border(1.dp, Color(0x6638BDF8), RoundedCornerShape(18.dp))
                        .clickable { onOpenMultiEar() }
                        .padding(horizontal = 12.dp, vertical = 6.dp),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Text(
                        if (activeListenersCount > 0) "Every Ear ($activeListenersCount)" else "Every Ear",
                        color = Color(0xFF7DD3FC),
                        fontSize = 11.5.sp,
                        fontWeight = FontWeight.Bold
                    )
                }
            }

            Spacer(Modifier.height(14.dp))

            if (showLyrics) {
                // Synced Lyrics panel
                Box(
                    modifier = Modifier
                        .weight(1f)
                        .fillMaxWidth()
                        .clip(RoundedCornerShape(18.dp))
                        .background(Color(0x18FFFFFF))
                        .padding(16.dp)
                ) {
                    if (lyrics.isEmpty()) {
                        Text(
                            "No synced lyrics found for this track.",
                            color = Color(0xFF94A3B8),
                            modifier = Modifier.align(Alignment.Center)
                        )
                    } else {
                        val activeIndex = lyrics.indexOfLast { it.timeMs <= playerState.positionMs }.coerceAtLeast(0)
                        val listState = rememberLazyListState()
                        LaunchedEffect(activeIndex) {
                            listState.animateScrollToItem(activeIndex)
                        }
                        LazyColumn(state = listState, verticalArrangement = Arrangement.spacedBy(12.dp)) {
                            itemsIndexed(lyrics) { idx, line ->
                                val isActive = idx == activeIndex
                                val blurMod = if (!isActive && appearance.blurUnfocusedLyrics) {
                                    Modifier.blur(2.dp).alpha(0.45f)
                                } else if (!isActive) {
                                    Modifier.alpha(0.55f)
                                } else {
                                    Modifier
                                }
                                Text(
                                    text = line.text,
                                    color = if (isActive) Color.White else Color(0xFFCBD5E1),
                                    fontSize = if (isActive) 20.sp else 16.sp,
                                    fontWeight = if (isActive) FontWeight.Bold else FontWeight.Medium,
                                    modifier = Modifier
                                        .fillMaxWidth()
                                        .clickable { onSeek(line.timeMs) }
                                        .then(blurMod)
                                )
                            }
                        }
                    }
                }
            } else {
                // Cover art
                Box(
                    modifier = Modifier
                        .weight(1f)
                        .fillMaxWidth(),
                    contentAlignment = Alignment.Center
                ) {
                    val artModifier = if (appearance.fullScreenCoverArt) {
                        Modifier.fillMaxWidth().aspectRatio(1f).clip(RoundedCornerShape(22.dp))
                    } else {
                        Modifier.size(270.dp).clip(RoundedCornerShape(18.dp))
                    }
                    if (track.artworkUrl.isNotBlank()) {
                        AsyncImage(
                            model = track.artworkUrl,
                            contentDescription = track.title,
                            contentScale = ContentScale.Crop,
                            modifier = artModifier.border(1.dp, Color(0x33FFFFFF), RoundedCornerShape(22.dp))
                        )
                    } else {
                        Image(
                            painter = painterResource(id = R.drawable.syncsonic_logo),
                            contentDescription = track.title,
                            contentScale = ContentScale.Crop,
                            modifier = artModifier.border(1.dp, Color(0x33FFFFFF), RoundedCornerShape(22.dp))
                        )
                    }
                }
            }

            Spacer(Modifier.height(16.dp))

            // Track Info + Download + Lyrics toggle
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Column(modifier = Modifier.weight(1f)) {
                    Text(
                        track.title,
                        color = Color.White,
                        fontSize = 20.sp,
                        fontWeight = FontWeight.Bold,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis
                    )
                    Text(
                        track.artist,
                        color = Color(0xFF94A3B8),
                        fontSize = 14.sp,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis
                    )
                }
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    if (!track.isRadio && track.localPath.isBlank()) {
                        OutlinedButton(
                            onClick = { onDownload(track) },
                            shape = RoundedCornerShape(16.dp),
                            contentPadding = PaddingValues(horizontal = 12.dp, vertical = 6.dp)
                        ) {
                            Text(
                                if (downloadProgress != null) "${downloadProgress}%" else "Download",
                                color = Color(0xFF38BDF8),
                                fontSize = 12.sp
                            )
                        }
                    }
                    OutlinedButton(
                        onClick = { showLyrics = !showLyrics },
                        shape = RoundedCornerShape(16.dp),
                        contentPadding = PaddingValues(horizontal = 12.dp, vertical = 6.dp)
                    ) {
                        Text(
                            if (showLyrics) "Artwork" else "Lyrics",
                            color = Color.White,
                            fontSize = 12.sp
                        )
                    }
                }
            }

            Spacer(Modifier.height(10.dp))

            // Seek Slider (seek on drag finish to avoid audio buffering stutter while scrubbing)
            if (!track.isRadio && playerState.durationMs > 0) {
                val maxDur = playerState.durationMs.toFloat().coerceAtLeast(1f)
                var isScrubbing by remember(track.id) { mutableStateOf(false) }
                var scrubPos by remember(track.id) { mutableFloatStateOf(0f) }
                val shownPos = if (isScrubbing) scrubPos else playerState.positionMs.toFloat().coerceIn(0f, maxDur)
                Slider(
                    value = shownPos,
                    onValueChange = {
                        isScrubbing = true
                        scrubPos = it
                    },
                    onValueChangeFinished = {
                        isScrubbing = false
                        onSeek(scrubPos.toLong())
                    },
                    valueRange = 0f..maxDur
                )
                Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                    Text(formatMs(shownPos.toLong()), color = Color(0xFF94A3B8), fontSize = 11.sp)
                    Text(formatMs(playerState.durationMs), color = Color(0xFF94A3B8), fontSize = 11.sp)
                }
            }

            Spacer(Modifier.height(12.dp))

            // Transport controls
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceEvenly,
                verticalAlignment = Alignment.CenterVertically
            ) {
                TextButton(onClick = onPrev) {
                    Text("Prev", color = Color.White, fontSize = 15.sp, fontWeight = FontWeight.SemiBold)
                }
                Box(
                    modifier = Modifier
                        .size(66.dp)
                        .clip(CircleShape)
                        .background(
                            Brush.linearGradient(listOf(Color(0xFF38BDF8), Color(0xFFA855F7)))
                        )
                        .clickable { onTogglePlayPause() },
                    contentAlignment = Alignment.Center
                ) {
                    if (playerState.isLoading) {
                        CircularProgressIndicator(color = Color.White, modifier = Modifier.size(26.dp), strokeWidth = 2.5.dp)
                    } else if (playerState.isPlaying) {
                        Text("||", color = Color.White, fontSize = 20.sp, fontWeight = FontWeight.Bold)
                    } else {
                        Icon(Icons.Default.PlayArrow, contentDescription = "Play", tint = Color.White, modifier = Modifier.size(34.dp))
                    }
                }
                TextButton(onClick = onNext) {
                    Text("Next", color = Color.White, fontSize = 15.sp, fontWeight = FontWeight.SemiBold)
                }
            }
        }
    }
}

private fun formatMs(ms: Long): String {
    val totalSec = (ms / 1000L).coerceAtLeast(0L)
    val m = totalSec / 60L
    val s = totalSec % 60L
    return "%d:%02d".format(m, s)
}
