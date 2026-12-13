/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package com.xiaomi.settings.battery

import android.os.BatteryManager
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.widget.Toast
import androidx.preference.Preference
import com.android.settingslib.widget.MainSwitchPreference
import com.android.settingslib.widget.SettingsBasePreferenceFragment
import com.xiaomi.settings.R
import com.xiaomi.settings.utils.FileUtils

class ReverseChargingFragment : SettingsBasePreferenceFragment(), Preference.OnPreferenceChangeListener {

    private companion object {
        const val MODE_NODE = "/sys/class/power_supply/wireless/reverse_chg_mode"
        const val STATE_NODE = "/sys/class/power_supply/wireless/reverse_chg_state"

        // Matches the wireless charger driver's "actively transferring power" state.
        const val STATE_ACTIVE = "4"

        const val MIN_BATTERY_LEVEL = 15
        const val POLL_INTERVAL_MS = 2000L
    }

    private var enablePref: MainSwitchPreference? = null
    private var available = true

    // The kernel can stop reverse charging by itself (low battery, thermal),
    // so keep the switch and summary in sync while the screen is visible.
    private val handler = Handler(Looper.getMainLooper())
    private val poller = object : Runnable {
        override fun run() {
            val enabled = isEnabled()
            if (enablePref?.isChecked != enabled) {
                enablePref?.isChecked = enabled
            }
            updateSummary(enabled)
            handler.postDelayed(this, POLL_INTERVAL_MS)
        }
    }

    override fun onCreatePreferences(savedInstanceState: Bundle?, rootKey: String?) {
        setPreferencesFromResource(R.xml.reverse_charging, rootKey)

        enablePref = findPreference("reverse_charging_enable")
        enablePref?.onPreferenceChangeListener = this
        available = FileUtils.fileExists(MODE_NODE)
        enablePref?.isEnabled = available
        refresh()
    }

    override fun onResume() {
        super.onResume()
        refresh()
        handler.post(poller)
    }

    override fun onPause() {
        super.onPause()
        handler.removeCallbacks(poller)
    }

    override fun onPreferenceChange(preference: Preference, newValue: Any): Boolean {
        val enabled = newValue as Boolean
        val level = batteryLevel()
        // Capacity is -1 when the property is unsupported; only guard real values.
        if (enabled && level in 1 until MIN_BATTERY_LEVEL) {
            Toast.makeText(
                requireContext(),
                getString(R.string.reverse_charging_low_battery, MIN_BATTERY_LEVEL),
                Toast.LENGTH_SHORT,
            ).show()
            return false
        }
        if (!FileUtils.writeLine(MODE_NODE, if (enabled) "1" else "0")) {
            // Leave the switch where it was if the write failed.
            return false
        }
        updateSummary(enabled)
        return true
    }

    private fun isEnabled() = FileUtils.readOneLine(MODE_NODE)?.trim() == "1"

    private fun batteryLevel(): Int = requireContext()
        .getSystemService(BatteryManager::class.java)
        .getIntProperty(BatteryManager.BATTERY_PROPERTY_CAPACITY)

    private fun refresh() {
        val enabled = isEnabled()
        enablePref?.isChecked = enabled
        updateSummary(enabled)
    }

    private fun updateSummary(enabled: Boolean) {
        if (!available) {
            enablePref?.summary = getString(R.string.reverse_charging_unavailable)
            return
        }
        val active = FileUtils.readOneLine(STATE_NODE)?.trim() == STATE_ACTIVE
        enablePref?.summary = getString(
            when {
                active -> R.string.reverse_charging_state_active
                enabled -> R.string.reverse_charging_state_enabled
                else -> R.string.reverse_charging_summary
            }
        )
    }
}
