package com.syncsonic.app.audio

import android.content.Context
import android.media.AudioDeviceInfo
import android.media.AudioManager
import android.os.Build

data class OutputRouteSummary(
    val deviceName: String,
    val isBluetooth: Boolean,
    val isLeAudio: Boolean,
    val osCapabilityNote: String
)

object DeviceInfoHelper {
    fun inspectOutputRoute(context: Context): OutputRouteSummary {
        val am = context.getSystemService(Context.AUDIO_SERVICE) as AudioManager
        val outputs = am.getDevices(AudioManager.GET_DEVICES_OUTPUTS)

        val leAudio = outputs.firstOrNull {
            Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU &&
                it.type == AudioDeviceInfo.TYPE_BLE_HEADSET
        }
        val btA2dp = outputs.firstOrNull {
            it.type == AudioDeviceInfo.TYPE_BLUETOOTH_A2DP ||
                it.type == AudioDeviceInfo.TYPE_BLUETOOTH_SCO
        }
        val wired = outputs.firstOrNull {
            it.type == AudioDeviceInfo.TYPE_WIRED_HEADSET ||
                it.type == AudioDeviceInfo.TYPE_WIRED_HEADPHONES ||
                it.type == AudioDeviceInfo.TYPE_USB_HEADSET
        }

        val active = leAudio ?: btA2dp ?: wired
        val name = active?.productName?.toString()?.ifBlank { null }
            ?: when {
                leAudio != null -> "Bluetooth LE Audio"
                btA2dp != null -> "Bluetooth Earphones"
                wired != null -> "Wired / USB Headset"
                else -> "Phone Speaker"
            }

        val isSamsung = Build.MANUFACTURER.equals("samsung", ignoreCase = true)
        val note = when {
            isSamsung -> "Samsung Dual Audio supported in Quick Settings; SyncSonic adds Wi-Fi Mesh + per-ear DSP/EQ"
            Build.VERSION.SDK_INT >= 33 -> "Android ${Build.VERSION.RELEASE}: Standard apps limited to 1 BT sink; SyncSonic bridges unlimited phones over Wi-Fi/Hotspot"
            else -> "Android ${Build.VERSION.RELEASE}: SyncSonic Wi-Fi Mesh active"
        }

        return OutputRouteSummary(
            deviceName = name,
            isBluetooth = (leAudio != null || btA2dp != null),
            isLeAudio = (leAudio != null),
            osCapabilityNote = note
        )
    }
}
