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

data class OutputDeviceOption(
    val id: Int,
    val name: String,
    val badge: String,
    val isBluetooth: Boolean,
    val isSpeaker: Boolean
)

object DeviceInfoHelper {
    private val SUPPORTED_TYPES = setOf(
        AudioDeviceInfo.TYPE_BUILTIN_SPEAKER,
        AudioDeviceInfo.TYPE_WIRED_HEADSET,
        AudioDeviceInfo.TYPE_WIRED_HEADPHONES,
        AudioDeviceInfo.TYPE_USB_HEADSET,
        AudioDeviceInfo.TYPE_USB_DEVICE,
        AudioDeviceInfo.TYPE_BLUETOOTH_A2DP,
        AudioDeviceInfo.TYPE_BLUETOOTH_SCO
    )

    fun listOutputDevices(context: Context): List<OutputDeviceOption> {
        val am = context.getSystemService(Context.AUDIO_SERVICE) as AudioManager
        val outputs = am.getDevices(AudioManager.GET_DEVICES_OUTPUTS)
        val result = mutableListOf<OutputDeviceOption>()
        val seenKeys = mutableSetOf<String>()

        for (dev in outputs) {
            val isBle = Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU &&
                (dev.type == AudioDeviceInfo.TYPE_BLE_HEADSET || dev.type == AudioDeviceInfo.TYPE_BLE_SPEAKER)
            if (dev.type !in SUPPORTED_TYPES && !isBle) continue

            val isBt = isBle || dev.type == AudioDeviceInfo.TYPE_BLUETOOTH_A2DP || dev.type == AudioDeviceInfo.TYPE_BLUETOOTH_SCO
            val isSpeaker = dev.type == AudioDeviceInfo.TYPE_BUILTIN_SPEAKER
            val badge = when {
                isBle -> "LE AUDIO"
                isBt -> "BLUETOOTH"
                isSpeaker -> "SPEAKER"
                else -> "WIRED / USB"
            }
            val rawName = dev.productName?.toString()?.trim().orEmpty()
            val displayName = when {
                isSpeaker -> "Phone Speaker (Built-in)"
                rawName.isNotBlank() -> rawName
                isBle -> "Bluetooth LE Earphones"
                isBt -> "Bluetooth Earphones"
                else -> "Wired / USB Headset"
            }

            // Avoid duplicate SCO/A2DP entries for the exact same headset name
            val dedupKey = "$badge:$displayName"
            if (!seenKeys.add(dedupKey)) continue

            result.add(
                OutputDeviceOption(
                    id = dev.id,
                    name = displayName,
                    badge = badge,
                    isBluetooth = isBt,
                    isSpeaker = isSpeaker
                )
            )
        }

        // Put Bluetooth & Wired earphones first, Phone Speaker right underneath
        return result.sortedWith(compareByDescending<OutputDeviceOption> { it.isBluetooth }.thenBy { it.isSpeaker })
    }

    fun findOutputDeviceById(context: Context, id: Int): AudioDeviceInfo? {
        val am = context.getSystemService(Context.AUDIO_SERVICE) as AudioManager
        return am.getDevices(AudioManager.GET_DEVICES_OUTPUTS).firstOrNull { it.id == id }
    }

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
            Build.VERSION.SDK_INT >= 33 -> "Android ${Build.VERSION.RELEASE}: Standard apps limited to 1 local sink on some phones; Wi-Fi Mesh bridges unlimited phones/tablets"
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
