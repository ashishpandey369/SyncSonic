package com.syncsonic.app.audio

import android.content.Context
import android.content.Intent
import android.net.Uri
import android.os.Build
import android.provider.Settings
import androidx.core.content.FileProvider
import com.syncsonic.app.BuildConfig
import org.json.JSONObject
import java.io.File
import java.io.FileOutputStream
import java.net.HttpURLConnection
import java.net.URL

data class AppUpdateInfo(
    val available: Boolean = false,
    val isFromPlayStore: Boolean = false,
    val latestTag: String = "",
    val downloadUrl: String = ""
)

data class UpdateDownloadState(
    val downloading: Boolean = false,
    val progress: Float = 0f,
    val downloadedBytes: Long = 0L,
    val totalBytes: Long = -1L,
    val statusMessage: String = "",
    val error: String? = null,
    val readyToInstallPath: String? = null
)

object UpdateChecker {
    private const val LATEST_API = "https://api.github.com/repos/ashishpandey369/SyncSonic/releases/latest"
    private const val PLAY_STORE_URL = "https://play.google.com/store/apps/details?id=com.syncsonic.app"

    fun isInstalledFromPlayStore(context: Context): Boolean {
        return try {
            val installer = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
                context.packageManager.getInstallSourceInfo(context.packageName).installingPackageName
            } else {
                @Suppress("DEPRECATION")
                context.packageManager.getInstallerPackageName(context.packageName)
            }
            installer == "com.android.vending"
        } catch (_: Exception) {
            false
        }
    }

    fun isNewerVersion(current: String, remote: String): Boolean {
        val curParts = current.trimStart('v', 'V').split('-', '.').mapNotNull { it.toIntOrNull() }
        val remParts = remote.trimStart('v', 'V').split('-', '.').mapNotNull { it.toIntOrNull() }
        val len = maxOf(curParts.size, remParts.size)
        for (i in 0 until len) {
            val c = curParts.getOrElse(i) { 0 }
            val r = remParts.getOrElse(i) { 0 }
            if (r > c) return true
            if (r < c) return false
        }
        return false
    }

    fun checkForUpdate(context: Context): AppUpdateInfo? {
        val fromPlay = isInstalledFromPlayStore(context)
        return try {
            val conn = (URL(LATEST_API).openConnection() as HttpURLConnection).apply {
                connectTimeout = 5000
                readTimeout = 5000
                setRequestProperty("User-Agent", "SyncSonic-Android/${BuildConfig.VERSION_NAME}")
            }
            if (conn.responseCode != 200) return null
            val body = conn.inputStream.bufferedReader().use { it.readText() }
            val json = JSONObject(body)
            val tag = json.optString("tag_name", "")
            if (tag.isBlank() || !isNewerVersion(BuildConfig.VERSION_NAME, tag)) {
                return null
            }

            var apkUrl = "https://github.com/ashishpandey369/SyncSonic/releases/latest"
            val assets = json.optJSONArray("assets")
            if (assets != null) {
                for (i in 0 until assets.length()) {
                    val obj = assets.getJSONObject(i)
                    val name = obj.optString("name", "")
                    if (name.endsWith(".apk", ignoreCase = true)) {
                        apkUrl = obj.optString("browser_download_url", apkUrl)
                        break
                    }
                }
            }

            AppUpdateInfo(
                available = true,
                isFromPlayStore = fromPlay,
                latestTag = tag,
                downloadUrl = if (fromPlay) PLAY_STORE_URL else apkUrl
            )
        } catch (_: Exception) {
            null
        }
    }

    fun downloadApk(
        context: Context,
        url: String,
        onProgress: (progress: Float, downloadedBytes: Long, totalBytes: Long) -> Unit
    ): File {
        val updatesDir = File(context.cacheDir, "updates").apply { mkdirs() }
        val outFile = File(updatesDir, "SyncSonic-update.apk")
        val tmpFile = File(updatesDir, "SyncSonic-update.apk.part")
        if (tmpFile.exists()) tmpFile.delete()

        var conn: HttpURLConnection? = null
        try {
            var currentUrl = url
            var redirects = 0
            while (redirects < 6) {
                conn = (URL(currentUrl).openConnection() as HttpURLConnection).apply {
                    instanceFollowRedirects = true
                    connectTimeout = 15000
                    readTimeout = 30000
                    setRequestProperty("User-Agent", "SyncSonic-Android/${BuildConfig.VERSION_NAME}")
                }
                val code = conn.responseCode
                if (code in 301..308) {
                    val loc = conn.getHeaderField("Location") ?: break
                    conn.disconnect()
                    currentUrl = loc
                    redirects++
                    continue
                }
                break
            }
            val activeConn = conn ?: throw IllegalStateException("Could not open connection")
            if (activeConn.responseCode !in 200..299) {
                throw IllegalStateException("HTTP ${activeConn.responseCode}")
            }

            val totalBytes = activeConn.contentLengthLong
            var downloaded = 0L
            var lastEmitTime = 0L
            var lastPercent = -1

            activeConn.inputStream.buffered(32 * 1024).use { input ->
                FileOutputStream(tmpFile).use { output ->
                    val buffer = ByteArray(32 * 1024)
                    while (true) {
                        val read = input.read(buffer)
                        if (read <= 0) break
                        output.write(buffer, 0, read)
                        downloaded += read

                        val now = System.currentTimeMillis()
                        val pct = if (totalBytes > 0L) ((downloaded * 100L) / totalBytes).toInt().coerceIn(0, 100) else -1
                        if (pct != lastPercent || now - lastEmitTime >= 80L) {
                            lastPercent = pct
                            lastEmitTime = now
                            val frac = if (totalBytes > 0L) (downloaded.toFloat() / totalBytes.toFloat()).coerceIn(0f, 1f) else -1f
                            onProgress(frac, downloaded, totalBytes)
                        }
                    }
                    output.flush()
                }
            }

            if (outFile.exists()) outFile.delete()
            if (!tmpFile.renameTo(outFile)) {
                tmpFile.copyTo(outFile, overwrite = true)
                tmpFile.delete()
            }
            onProgress(1f, downloaded, if (totalBytes > 0L) totalBytes else downloaded)
            return outFile
        } finally {
            conn?.disconnect()
        }
    }

    fun canInstallPackages(context: Context): Boolean {
        return if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            context.packageManager.canRequestPackageInstalls()
        } else {
            true
        }
    }

    fun openInstallPermissionSettings(context: Context) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            val intent = Intent(
                Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                Uri.parse("package:${context.packageName}")
            ).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
            context.startActivity(intent)
        }
    }

    fun installApk(context: Context, apkFile: File): Boolean {
        return try {
            val uri = FileProvider.getUriForFile(
                context,
                "${context.packageName}.fileprovider",
                apkFile
            )
            val intent = Intent(Intent.ACTION_VIEW).apply {
                setDataAndType(uri, "application/vnd.android.package-archive")
                addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
                addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
                addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP)
            }
            context.startActivity(intent)
            true
        } catch (_: Exception) {
            false
        }
    }
}
