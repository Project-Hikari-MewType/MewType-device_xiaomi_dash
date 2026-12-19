/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package com.xiaomi.settings.battery

import android.service.quicksettings.Tile
import android.service.quicksettings.TileService
import com.xiaomi.settings.utils.FileUtils

class ReverseChargingTileService : TileService() {

    private companion object {
        const val MODE_NODE = "/sys/class/power_supply/wireless/reverse_chg_mode"
    }

    override fun onStartListening() {
        super.onStartListening()
        refresh()
    }

    override fun onClick() {
        super.onClick()
        // The kernel stops reverse charging on its own when the battery runs
        // low or the phone overheats, so mirroring the node is enough.
        FileUtils.writeLine(MODE_NODE, if (isEnabled()) "0" else "1")
        refresh()
    }

    private fun isEnabled() = FileUtils.readOneLine(MODE_NODE)?.trim() == "1"

    private fun refresh() {
        val tile = qsTile ?: return
        tile.state = if (isEnabled()) Tile.STATE_ACTIVE else Tile.STATE_INACTIVE
        tile.updateTile()
    }
}
