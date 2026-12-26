package com.syncsonic.app.music

import android.content.Context
import android.os.Environment
import android.provider.MediaStore
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.io.FileOutputStream
import java.net.HttpURLConnection
import java.net.URL
import java.net.URLEncoder

object MusicCatalogRepository {

    val supportedLanguages = listOf(
        "English", "Hindi", "Punjabi", "Spanish", "Tamil", "Telugu",
        "Korean", "Japanese", "Arabic", "French", "Portuguese", "Bhojpuri",
        "Haryanvi", "German", "Italian", "Lo-Fi / Instrumental"
    )

    val moodCategories = listOf(
        "All", "Relax", "Romance", "Feel good", "Party", "Podcasts", "Workout"
    )

    @Volatile
    private var audiusHost = "https://api.audius.co"

    private fun httpGet(url: String): String {
        val conn = (URL(url).openConnection() as HttpURLConnection).apply {
            connectTimeout = 9000
            readTimeout = 9000
            setRequestProperty("User-Agent", "SyncSonic-Android/1.3.0")
        }
        return conn.inputStream.bufferedReader().use { it.readText() }
    }

    private fun ensureAudiusHost() {
        runCatching {
            val json = JSONObject(httpGet("https://api.audius.co"))
            val arr = json.optJSONArray("data")
            if (arr != null && arr.length() > 0) {
                val first = arr.optString(0)
                if (first.isNotBlank()) audiusHost = first
            }
        }
    }

    fun fetchTrending(languages: List<String>, mood: String = "All"): List<MusicTrackItem> {
        ensureAudiusHost()
        val combined = mutableListOf<MusicTrackItem>()
        val seen = HashSet<String>()

        val baseList = if (!mood.equals("All", ignoreCase = true)) {
            val q = when (mood) {
                "Relax" -> "chill lofi relax"
                "Romance" -> "love romantic acoustic"
                "Feel good" -> "happy upbeat pop"
                "Party" -> "party dance club"
                "Podcasts" -> "podcast talk mix"
                "Workout" -> "gym workout trap"
                else -> mood
            }
            searchAudius(q, 20)
        } else {
            fetchAudiusEndpoint("$audiusHost/v1/tracks/trending?limit=20&app_name=SyncSonic")
        }
        baseList.forEach { if (seen.add(it.id)) combined += it }

        languages.filter { it.isNotBlank() && !it.startsWith("Lo-Fi") }.take(3).forEach { lang ->
            searchAudius(lang, 10).forEach {
                if (seen.add(it.id)) combined += it
            }
        }
        return combined
    }

    fun searchAudius(query: String, limit: Int = 25): List<MusicTrackItem> {
        val q = URLEncoder.encode(query.trim(), "UTF-8")
        return fetchAudiusEndpoint("$audiusHost/v1/tracks/search?query=$q&limit=$limit&app_name=SyncSonic")
    }

    private fun fetchAudiusEndpoint(url: String): List<MusicTrackItem> {
        val out = mutableListOf<MusicTrackItem>()
        runCatching {
            val root = JSONObject(httpGet(url))
            val arr = root.optJSONArray("data") ?: return out
            for (i in 0 until arr.length()) {
                val el = arr.getJSONObject(i)
                val id = el.optString("id")
                val title = el.optString("title")
                if (id.isBlank() || title.isBlank()) continue
                val artist = el.optJSONObject("user")?.optString("name")?.ifBlank { null } ?: "Unknown Artist"
                val genre = el.optString("genre", "Music").ifBlank { "Music" }
                val mood = el.optString("mood", "")
                val dur = el.optInt("duration", 0)
                val dl = el.optBoolean("is_downloadable", false)
                val artObj = el.optJSONObject("artwork")
                val art = artObj?.optString("480x480")?.ifBlank { null }
                    ?: artObj?.optString("150x150").orEmpty()

                out += MusicTrackItem(
                    id = id,
                    title = title,
                    artist = artist,
                    genre = genre,
                    mood = mood,
                    artworkUrl = art,
                    streamUrl = "$audiusHost/v1/tracks/$id/stream?app_name=SyncSonic",
                    durationSec = dur,
                    isDownloadable = dl,
                    kind = MediaItemKind.TRACK
                )
            }
        }
        return out
    }

    // All 40,000+ Radio-Browser channels paginated inside the app
    fun fetchRadioStations(
        query: String = "",
        languageFilter: String = "",
        offset: Int = 0,
        limit: Int = 80
    ): List<MusicTrackItem> {
        val out = mutableListOf<MusicTrackItem>()
        runCatching {
            val url = when {
                query.isNotBlank() -> {
                    val q = URLEncoder.encode(query.trim(), "UTF-8")
                    "https://de1.api.radio-browser.info/json/stations/search?name=$q&hidebroken=true&order=votes&reverse=true&offset=$offset&limit=$limit"
                }
                languageFilter.isNotBlank() -> {
                    val l = URLEncoder.encode(languageFilter.trim().lowercase(), "UTF-8")
                    "https://de1.api.radio-browser.info/json/stations/bylanguage/$l?hidebroken=true&order=votes&reverse=true&offset=$offset&limit=$limit"
                }
                else -> {
                    "https://de1.api.radio-browser.info/json/stations/topvote?hidebroken=true&offset=$offset&limit=$limit"
                }
            }
            val arr = JSONArray(httpGet(url))
            for (i in 0 until arr.length()) {
                val el = arr.getJSONObject(i)
                val uuid = el.optString("stationuuid")
                val name = el.optString("name").trim()
                val streamUrl = el.optString("url_resolved").ifBlank { el.optString("url") }
                if (name.isBlank() || streamUrl.isBlank()) continue

                val tags = el.optString("tags", "")
                    .split(",")
                    .map { it.trim() }
                    .filter { it.isNotEmpty() }
                    .take(2)
                    .joinToString(", ")
                val country = el.optString("countrycode", "")
                val lang = el.optString("language", "")
                val favicon = el.optString("favicon", "")
                val codec = el.optString("codec", "")
                val bitrate = el.optInt("bitrate", 0)

                val genreStr = if (tags.isNotBlank()) "$tags • $country" else "$codec ${bitrate}k"
                out += MusicTrackItem(
                    id = "radio_$uuid",
                    title = name,
                    artist = lang.ifBlank { country },
                    genre = genreStr,
                    language = lang,
                    artworkUrl = favicon,
                    streamUrl = streamUrl,
                    kind = MediaItemKind.RADIO
                )
            }
        }
        return out
    }

    fun fetchSyncedLyrics(title: String, artist: String): List<LyricLine> {
        val out = mutableListOf<LyricLine>()
        runCatching {
            val q = URLEncoder.encode("$title $artist".trim(), "UTF-8")
            val arr = JSONArray(httpGet("https://lrclib.net/api/search?q=$q"))
            for (i in 0 until arr.length()) {
                val lrc = arr.getJSONObject(i).optString("syncedLyrics", "")
                if (lrc.isBlank()) continue
                lrc.lines().forEach { line ->
                    val t = line.trim()
                    if (t.startsWith("[") && t.contains("]")) {
                        val end = t.indexOf(']')
                        val ts = t.substring(1, end)
                        val text = t.substring(end + 1).trim().ifBlank { "♪" }
                        val parts = ts.split(":")
                        if (parts.size == 2) {
                            val min = parts[0].toLongOrNull()
                            val sec = parts[1].toDoubleOrNull()
                            if (min != null && sec != null) {
                                out += LyricLine((min * 60_000L) + (sec * 1000.0).toLong(), text)
                            }
                        }
                    }
                }
                if (out.isNotEmpty()) break
            }
        }
        return out
    }

    fun downloadsDir(context: Context): File {
        val base = context.getExternalFilesDir(Environment.DIRECTORY_MUSIC) ?: context.filesDir
        return File(base, "SyncSonicDownloads").apply { mkdirs() }
    }

    fun downloadTrack(context: Context, item: MusicTrackItem, onProgress: (Int) -> Unit): File? {
        if (item.streamUrl.isBlank() || item.isRadio) return null
        val safeName = "${item.artist} - ${item.title}".replace(Regex("[^a-zA-Z0-9._ -]"), "_").trim()
            .ifBlank { item.id }
        val dest = File(downloadsDir(context), "$safeName.mp3")
        val conn = (URL(item.streamUrl).openConnection() as HttpURLConnection).apply {
            connectTimeout = 12000
            readTimeout = 30000
            instanceFollowRedirects = true
        }
        val total = conn.contentLengthLong
        conn.inputStream.use { input ->
            FileOutputStream(dest).use { output ->
                val buf = ByteArray(32768)
                var done = 0L
                while (true) {
                    val r = input.read(buf)
                    if (r <= 0) break
                    output.write(buf, 0, r)
                    done += r
                    if (total > 0) onProgress(((done * 100) / total).toInt().coerceIn(0, 100))
                }
            }
        }
        return dest
    }

    fun scanLocalLibrary(context: Context): List<MusicTrackItem> {
        val out = mutableListOf<MusicTrackItem>()
        val seen = HashSet<String>()

        downloadsDir(context).listFiles()?.forEach { f ->
            if (f.isFile && seen.add(f.absolutePath)) {
                out += MusicTrackItem(
                    id = "dl_${f.name.hashCode()}",
                    title = f.nameWithoutExtension,
                    artist = "Downloaded",
                    genre = f.extension.uppercase(),
                    localPath = f.absolutePath,
                    streamUrl = f.toURI().toString(),
                    kind = MediaItemKind.LOCAL
                )
            }
        }

        runCatching {
            val uri = MediaStore.Audio.Media.EXTERNAL_CONTENT_URI
            val proj = arrayOf(
                MediaStore.Audio.Media._ID,
                MediaStore.Audio.Media.TITLE,
                MediaStore.Audio.Media.ARTIST,
                MediaStore.Audio.Media.DURATION,
                MediaStore.Audio.Media.DATA
            )
            context.contentResolver.query(uri, proj, "${MediaStore.Audio.Media.IS_MUSIC} != 0", null, "${MediaStore.Audio.Media.DATE_ADDED} DESC")?.use { c ->
                var count = 0
                val idIdx = c.getColumnIndexOrThrow(MediaStore.Audio.Media._ID)
                val titleIdx = c.getColumnIndexOrThrow(MediaStore.Audio.Media.TITLE)
                val artIdx = c.getColumnIndexOrThrow(MediaStore.Audio.Media.ARTIST)
                val durIdx = c.getColumnIndexOrThrow(MediaStore.Audio.Media.DURATION)
                val dataIdx = c.getColumnIndexOrThrow(MediaStore.Audio.Media.DATA)
                while (c.moveToNext() && count < 150) {
                    val path = c.getString(dataIdx) ?: continue
                    if (!seen.add(path)) continue
                    out += MusicTrackItem(
                        id = "ms_${c.getLong(idIdx)}",
                        title = c.getString(titleIdx) ?: "Unknown",
                        artist = c.getString(artIdx) ?: "Local Artist",
                        genre = "Local",
                        localPath = path,
                        streamUrl = File(path).toURI().toString(),
                        durationSec = (c.getLong(durIdx) / 1000L).toInt(),
                        kind = MediaItemKind.LOCAL
                    )
                    count++
                }
            }
        }
        return out
    }
}
