package com.syncsonic.app

import android.Manifest
import android.app.Activity
import android.content.Context
import android.media.projection.MediaProjectionManager
import android.os.Build
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.result.contract.ActivityResultContracts
import androidx.activity.viewModels
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.darkColorScheme
import com.syncsonic.app.ui.SyncSonicScreen
import com.syncsonic.app.ui.SyncSonicViewModel

class MainActivity : ComponentActivity() {

    private val vm: SyncSonicViewModel by viewModels()
    private var pendingRoomName = "Android SyncSonic"
    private var pendingPin = ""

    private val permLauncher = registerForActivityResult(
        ActivityResultContracts.RequestMultiplePermissions()
    ) { _ ->
        vm.refreshOutputRoute()
        vm.refreshLibrary()
    }

    private val mediaProjLauncher = registerForActivityResult(
        ActivityResultContracts.StartActivityForResult()
    ) { result ->
        val data = result.data
        if (result.resultCode == Activity.RESULT_OK && data != null) {
            vm.startSystemCaptureHost(pendingRoomName, pendingPin, result.resultCode, data)
        }
    }

    override fun onSaveInstanceState(outState: Bundle) {
        super.onSaveInstanceState(outState)
        outState.putString("pending_room_name", pendingRoomName)
        outState.putString("pending_pin", pendingPin)
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        if (savedInstanceState != null) {
            pendingRoomName = savedInstanceState.getString("pending_room_name", pendingRoomName)
            pendingPin = savedInstanceState.getString("pending_pin", pendingPin)
        }

        val perms = mutableListOf(Manifest.permission.RECORD_AUDIO)
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            perms += Manifest.permission.BLUETOOTH_CONNECT
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            perms += Manifest.permission.POST_NOTIFICATIONS
            perms += Manifest.permission.READ_MEDIA_AUDIO
        } else {
            perms += Manifest.permission.READ_EXTERNAL_STORAGE
        }
        permLauncher.launch(perms.toTypedArray())

        setContent {
            MaterialTheme(colorScheme = darkColorScheme()) {
                SyncSonicScreen(
                    vm = vm,
                    onRequestCaptureHost = { room, pin ->
                        pendingRoomName = room
                        pendingPin = pin
                        val mpm = getSystemService(Context.MEDIA_PROJECTION_SERVICE) as MediaProjectionManager
                        mediaProjLauncher.launch(mpm.createScreenCaptureIntent())
                    }
                )
            }
        }
    }
}
