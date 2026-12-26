package com.syncsonic.app.audio

import android.content.Context
import android.os.Build
import com.syncsonic.app.BuildConfig
import org.json.JSONObject
import java.net.HttpURLConnection
import java.net.URL

data class AppUpdateInfo(
    val available: Boolean = false,
    val isFromPlayStore: Boolean = false,
    val latestTag: String = "",
    val downloadUrl: String = ""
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
}
