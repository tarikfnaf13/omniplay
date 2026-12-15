package com.tarikfnaf13.omniplay

import android.app.Activity
import android.content.ActivityNotFoundException
import android.content.Intent
import android.net.Uri
import android.os.Bundle
import android.provider.OpenableColumns
import android.system.Os
import org.libsdl.app.SDLActivity
import java.io.File

/**
 * OmniPlay on Android: SDLActivity runs the C++ app (libomniplay.so); this class adds what only Kotlin can do
 * on Android: tell the app where the bundled cores are, and import games picked in the system file picker
 * (content:// documents are copied into the app's games folder, where the library scan finds them).
 */
class MainActivity : SDLActivity() {

    override fun onCreate(savedInstanceState: Bundle?) {
        // The libretro cores ship as lib<core>_libretro_android.so in the APK and are extracted here.
        Os.setenv("OMNIPLAY_CORES", applicationInfo.nativeLibraryDir, true)
        super.onCreate(savedInstanceState)
    }

    override fun getLibraries(): Array<String> = arrayOf("c++_shared", "SDL3", "omniplay")

    /** Called from C++ (android_bridge.cpp) on the SDL thread when "Oyun ekle" is tapped. */
    @Suppress("unused")
    fun pickGames() {
        runOnUiThread {
            val intent = Intent(Intent.ACTION_OPEN_DOCUMENT).apply {
                addCategory(Intent.CATEGORY_OPENABLE)
                type = "*/*"  // ROM extensions have no MIME types; the app filters by extension
                putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true)
            }
            try {
                @Suppress("DEPRECATION")
                startActivityForResult(intent, REQUEST_GAMES)
            } catch (e: ActivityNotFoundException) {
                nativePickerMissing()  // many Android TVs ship without a document picker: offer "send from phone"
            }
        }
    }

    @Deprecated("SDLActivity is a plain Activity, so the classic result callback is used")
    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        @Suppress("DEPRECATION")
        super.onActivityResult(requestCode, resultCode, data)
        if (requestCode != REQUEST_GAMES || resultCode != Activity.RESULT_OK || data == null) return
        val uris = buildList {
            data.clipData?.let { clip -> for (i in 0 until clip.itemCount) add(clip.getItemAt(i).uri) }
            data.data?.let { if (isEmpty()) add(it) }
        }
        Thread {  // big PS1 images take a while: copy off the UI thread
            var copied = 0
            for (uri in uris) if (copyGame(uri)) copied++
            nativeGamesImported(copied)
        }.start()
    }

    private fun copyGame(uri: Uri): Boolean {
        val name = displayName(uri)?.replace(Regex("[\\\\/:*?\"<>|]"), "_") ?: return false
        val dir = File(gamesDir()).apply { mkdirs() }
        val target = File(dir, name)
        val part = File(dir, "$name.part")
        return try {
            contentResolver.openInputStream(uri)?.use { input -> part.outputStream().use { input.copyTo(it) } } ?: return false
            part.renameTo(target)
        } catch (e: Exception) {
            part.delete()
            false
        }
    }

    private fun displayName(uri: Uri): String? =
        contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use { c ->
            if (c.moveToFirst()) c.getString(0) else null
        }

    /** Same folder as SDL_GetPrefPath("OmniPlay", "OmniPlay Native") + "games" on Android (internal files dir). */
    private fun gamesDir(): String = File(filesDir, "games").path

    companion object {
        private const val REQUEST_GAMES = 4711

        @JvmStatic
        external fun nativeGamesImported(count: Int)

        @JvmStatic
        external fun nativePickerMissing()
    }
}
